using BepInEx;
using Newtonsoft.Json;
using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using UnityEngine;
using Device = BazaarSpectate.SpectateDevice;

namespace BazaarSpectate
{
    [BepInPlugin("spectate.bazzar.ingame", "Bazaar Spectate", "0.3.0")]
    public sealed partial class SpectatePlugin : BaseUnityPlugin
    {
        private const string DefaultApi = "https://api.zhanghaoyang.cn/spectate";
        private const string RoomAlphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
        private const string RoomInput = "SpectateRoomCode";
        [DllImport("user32.dll")]
        private static extern bool AllowSetForegroundWindow(uint processId);
        [DllImport("user32.dll")]
        private static extern short GetAsyncKeyState(int key);
        private GameMenu menu;
        private Process companion;
        private string directory;
        private SpectateGameState state = new SpectateGameState();
        private bool confirmUninstall;
        private string snapshot = "", invite = "", nickname = "", notice = "";
        private string inviteValidation = "";
        private string headerHint = "";
        private string deviceMenu = "", layoutDeviceMenu = "";
        private bool choosingRoomLimit;
        private Rect roomLimitAnchor;
        private Rect deviceAnchor, deviceViewport;
        private bool forcedBackgroundUpdates;
        private float? localVolumeBeforeWatching;
        private FMOD.Studio.Bus gameMasterBus;
        private bool gameMasterWasMuted;
        private float nextCards;
        private bool cardReadInBackoff;
        private int lastVisibleCardCount = -1;
        private Device[] menuDevices;
        private string selectedDevice;
        private Vector2 deviceScroll;
        private bool open, settings, gameFocused = true;
        private int commandNumber, hostLaunchFrame = -1;
        private bool hostPending, focusInvite, inviteError, joinPending;
        private float operationAt;
        private float pollAt;
        private int gameFrameStart;
        private float gameFrameSampleAt;
        private bool sampledHosting;
        private Vector2 settingsScroll;
        private float requestedVolume = -1, volumeSentAt;
        private float requestedVoiceVolume = -1, voiceVolumeSentAt;
        [Serializable]
        private sealed class Command
        {
            public string action, value;
        }

        private void Awake()
        {
            menu = new GameMenu(Open);
            try
            {
                if (menu.Install()) Logger.LogInfo("Spectate entry registered with the game menu.");
                else Logger.LogWarning("This game version does not expose the supported navigation menu.");
            }
            catch (Exception error)
            {
                menu.Dispose();
                menu = null;
                Logger.LogWarning("Could not attach the Spectate menu: " + error.Message);
            }
        }

        private void Open()
        {
            if (state.hosting || state.joined) return;
            if (!open && !state.joined) focusInvite = true;
            open = true;
            if (companion != null && !companion.HasExited) return;
            StopLocal();
            notice = "正在启动观战…";
            var key = Guid.NewGuid().ToString("N");
            try
            {
                directory = Path.Combine(Path.GetTempPath(), "BazzarSpectate-" + key);
                Directory.CreateDirectory(directory);
                string plugin = Path.GetDirectoryName(Info.Location);
                string folder = Path.Combine(plugin, "companion");
                string launcher = Path.Combine(plugin, "media", "spectate-game-bridge.exe");
                using (var game = Process.GetCurrentProcess())
                {
                    var launch = new ProcessStartInfo(launcher,
                        "--launch-companion \"" + Path.Combine(folder, "ratcast.exe") + "\" " +
                        game.MainWindowHandle.ToInt64() + " " + key)
                    {
                        WorkingDirectory = folder,
                        UseShellExecute = false,
                        RedirectStandardError = true,
                        CreateNoWindow = true
                    };
                    launch.EnvironmentVariables["SPECTATE_ROOM_API"] = Config.Bind("Room", "Api", DefaultApi).Value.TrimEnd('/');
                    string art = Path.Combine(directory, "card-art");
                    Directory.CreateDirectory(art);
                    launch.EnvironmentVariables["SPECTATE_NATIVE_CARD_ART"] = art;
                    launch.EnvironmentVariables["QT_QPA_PLATFORM"] = "windows";
                    launch.EnvironmentVariables.Remove("QT_PLUGIN_PATH");
                    launch.EnvironmentVariables.Remove("QT_QPA_PLATFORM_PLUGIN_PATH");
                    companion = Process.Start(launch);
                    companion.ErrorDataReceived += (_, entry) =>
                    {
                        if (!string.IsNullOrEmpty(entry.Data))
                            Logger.LogInfo("Spectate bridge: " + entry.Data);
                    };
                    companion.BeginErrorReadLine();
                    StartCoroutine(NativeCardArt.Load(art, message => Logger.LogDebug("Spectate card art: " + message)));
                    StartCoroutine(NativeCardArt.LoadRequestedPortraits(art,
                        message => Logger.LogWarning("Spectate board art: " + message)));
                }
            }
            catch (Exception error)
            {
                StopLocal();
                notice = "观战组件启动失败";
                Logger.LogWarning(error.Message);
            }
        }

        private void Update()
        {
            if (companion == null) return;
            if (companion.HasExited)
            {
                notice = "观战组件已退出，重新打开观战可重试";
                Logger.LogWarning("Spectate companion exited with code " + companion.ExitCode);
                StopLocal();
                return;
            }
            float now = Time.unscaledTime;
            SampleGameFrames(now);
            if (hostLaunchFrame >= 0 && Time.frameCount >= hostLaunchFrame)
            {
                hostLaunchFrame = -1;
                if (hostPending) Send("startShare");
            }
            if (now >= pollAt)
            {
                pollAt = now + .1f;
                ReadState();
                UpdateLocalGameAudio(state.watching);
            }
            if (state.laserAvailable && gameFocused && state.companionPid != 0)
            {
                if (state.laserKeys != null && state.laserKeys.Length > 0 &&
                    Array.TrueForAll(state.laserKeys, key => (GetAsyncKeyState(key) & 0x8000) != 0))
                    AllowSetForegroundWindow(state.companionPid);
            }
            if (state.joined && !Application.runInBackground)
            {
                Application.runInBackground = true;
                forcedBackgroundUpdates = true;
            }
            else if (!state.joined) RestoreBackgroundUpdates();
            if (state.hosting && now >= nextCards)
            {
                nextCards = now + .35f;
                PublishVisibleCards();
            }
            if ((hostPending || joinPending) && now - operationAt >= 18)
            {
                Send("leave");
                hostPending = joinPending = false;
                open = true;
                notice = "连接超时，请重试。";
            }
            if (open && !GameMenu.AtMainMenu() && !state.joined && !state.hosting && !hostPending && !joinPending)
                CloseView();
        }

        private void PublishVisibleCards()
        {
            try
            {
                var snapshot = VisibleCards.Read();
                if (snapshot.cards.Length != lastVisibleCardCount)
                {
                    lastVisibleCardCount = snapshot.cards.Length;
                    Logger.LogInfo("Spectate visible cards: " + lastVisibleCardCount);
                }
                string command = EncodeCards(snapshot);
                if (command == null)
                {
                    foreach (var card in snapshot.cards) card.enchantments = null;
                    command = EncodeCards(snapshot);
                    if (command == null)
                    {
                        foreach (var card in snapshot.cards)
                            if (card.lineup != null)
                                foreach (var member in card.lineup) member.active = member.passive = null;
                        command = EncodeCards(snapshot);
                    }
                    for (int index = snapshot.cards.Length - 1; index >= 0 && command == null; --index)
                    {
                        var card = snapshot.cards[index];
                        card.active = card.passive = card.cooldownComparison = null;
                        card.types = card.heroes = card.heroKeys = null;
                        card.lineup = null;
                        command = EncodeCards(snapshot);
                    }
                    while (command == null && snapshot.cards.Length > 0)
                    {
                        Array.Resize(ref snapshot.cards, snapshot.cards.Length - 1);
                        command = EncodeCards(snapshot);
                    }
                }
                if (command == null) throw new InvalidOperationException("Visible card metadata exceeds the IPC limit.");
                SendCommand(command);
                cardReadInBackoff = false;
            }
            catch (Exception error)
            {
                if (!cardReadInBackoff)
                    Logger.LogWarning("Could not read visible cards; retrying: " + error.GetType().Name);
                cardReadInBackoff = true;
                nextCards = Time.unscaledTime + 2;
            }
        }

        private void SampleGameFrames(float now)
        {
            if (!gameFocused || state.joined && !state.hosting || gameFrameSampleAt == 0 || sampledHosting != state.hosting)
            {
                gameFrameStart = Time.frameCount;
                gameFrameSampleAt = now;
                sampledHosting = state.hosting;
                return;
            }
            float elapsed = now - gameFrameSampleAt;
            if (elapsed < (state.hosting ? 5f : 10f)) return;
            float rendered = (Time.frameCount - gameFrameStart) / elapsed;
            Logger.LogInfo($"Spectate game frames: {rendered:F1} FPS, sharing={state.hosting}, target={Application.targetFrameRate}, vSync={QualitySettings.vSyncCount}.");
            gameFrameStart = Time.frameCount;
            gameFrameSampleAt = now;
        }


        private void ReadState()
        {
            string path = Path.Combine(directory, "state.json");
            if (!File.Exists(path)) return;
            try
            {
                string latest;
                using (var file = new FileStream(path, FileMode.Open, FileAccess.Read,
                                                 FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(file))
                    latest = reader.ReadToEnd();
                if (latest == snapshot) return;
                var next = SpectateGameState.Read(latest);
                if (next == null) return;
                if (!settings) nickname = next.name ?? "";
                if (next.hostReady && hostPending && open)
                {
                    open = false;
                    hostLaunchFrame = Time.frameCount + 2;
                }
                if (next.hosting || next.joined)
                    open = false;
                else if (state.joined && !state.hosting && GameMenu.AtMainMenu())
                    open = true;
                if (hostPending && (next.hosting || (!next.joining && next.status.Length > 0)))
                {
                    hostPending = false;
                    if (!next.hosting) open = true;
                }
                if (joinPending && (next.joined || (!next.joining && next.status.Length != 0)))
                {
                    joinPending = false;
                    inviteError = !next.joined;
                }
                snapshot = latest;
                if (state.hosting != next.hosting)
                {
                    cardReadInBackoff = false;
                    nextCards = 0;
                }
                state = next;
                notice = "";
            }
            catch (IOException) { }
            catch (ArgumentException) { }
            catch (JsonException) { }
        }

        private static string EncodeCards(VisibleCards.Snapshot snapshot) =>
            CardSnapshotWire.Encode(JsonConvert.SerializeObject(snapshot), EncodeCommand);

        private static string EncodeCommand(string action, string value) =>
            JsonUtility.ToJson(new Command { action = action, value = value });

        private void Send(string action, string value = "") => SendCommand(EncodeCommand(action, value));

        private void SendCommand(string command)
        {
            if (companion == null || snapshot.Length == 0) return;
            string path = Path.Combine(directory,
                "command-" + (++commandNumber).ToString("D9", CultureInfo.InvariantCulture) + ".json");
            try
            {
                File.WriteAllText(path + ".pending", command);
                File.Move(path + ".pending", path);
            }
            catch (IOException error) { Logger.LogWarning("Spectate command failed: " + error.Message); }
        }

        private void CloseView()
        {
            if (state.joined || state.joining || hostPending || joinPending) Send("leave");
            hostPending = joinPending = false;
            choosingRoomLimit = false;
            hostLaunchFrame = -1;
            open = settings = false;
        }

        private void OnApplicationFocus(bool focused)
        {
            gameFocused = focused;
        }

        private void StopLocal()
        {
            UpdateLocalGameAudio(false);
            RestoreBackgroundUpdates();
            lastVisibleCardCount = -1;
            companion?.Dispose();
            companion = null;
            if (directory != null)
            {
                try { Directory.Delete(directory, true); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
                directory = null;
            }
            snapshot = "";
            hostPending = joinPending = false;
            hostLaunchFrame = -1;
            state = new SpectateGameState();
        }

        private void RestoreBackgroundUpdates()
        {
            if (!forcedBackgroundUpdates) return;
            forcedBackgroundUpdates = false;
            Application.runInBackground = false;
        }

        private void UpdateLocalGameAudio(bool watching)
        {
            if (watching)
            {
                if (!localVolumeBeforeWatching.HasValue)
                {
                    localVolumeBeforeWatching = AudioListener.volume;
                    AudioListener.volume = 0;
                }
                if (!gameMasterBus.isValid() && FMODUnity.RuntimeManager.IsInitialized &&
                    FMODUnity.RuntimeManager.StudioSystem.getBus("bus:/", out var bus) == FMOD.RESULT.OK &&
                    bus.getMute(out var muted) == FMOD.RESULT.OK && bus.setMute(true) == FMOD.RESULT.OK)
                {
                    gameMasterBus = bus;
                    gameMasterWasMuted = muted;
                    Logger.LogInfo("Muted local game audio while spectating.");
                }
                return;
            }
            if (!localVolumeBeforeWatching.HasValue) return;
            if (gameMasterBus.isValid())
            {
                gameMasterBus.setMute(gameMasterWasMuted);
                Logger.LogInfo("Restored local game audio after spectating.");
            }
            gameMasterBus = default(FMOD.Studio.Bus);
            if (AudioListener.volume == 0)
                AudioListener.volume = localVolumeBeforeWatching.Value;
            localVolumeBeforeWatching = null;
        }

        private void OnDisable()
        {
            UpdateLocalGameAudio(false);
        }

        private void OnDestroy()
        {
            UpdateLocalGameAudio(false);
            RestoreBackgroundUpdates();
            Send("close");
            if (companion == null || companion.HasExited) StopLocal();
            else companion.Dispose();
            menu?.Dispose();
            foreach (var texture in new[] { panelBackground, backdrop, control, hover, primary, primaryHover,
                uninstallPlate, uninstallHover, field, pickerHighlight, rail, knob })
                if (texture != null) Destroy(texture);
            if (stageBadge != null) Destroy(stageBadge);
            if (toolbarIcons != null) foreach (var icon in toolbarIcons) Destroy(icon);
            if (settingsSkin != null) Destroy(settingsSkin);
            if (settingsScrollTrack != null) Destroy(settingsScrollTrack);
            if (settingsScrollThumb != null) Destroy(settingsScrollThumb);
            if (panelFont != null) Destroy(panelFont);
        }
    }
}
