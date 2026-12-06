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
    public sealed class SpectatePlugin : BaseUnityPlugin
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
        private GUIStyle heading, button, primaryButton, panel, body, inputStyle, textButton, slider, thumb, errorText;
        private GUIStyle uninstallButton;
        private GUIStyle rowLabel, sectionLabel, deviceButton, pickerOption, selectedPickerOption, videoLabel, headerButton;
        private Font panelFont;
        private Texture2D panelBackground, backdrop, control, hover, primary, primaryHover, field;
        private Texture2D uninstallPlate, uninstallHover;
        private Texture2D rail, knob, stageBadge, pickerHighlight;
        private GUISkin settingsSkin;
        private Texture2D settingsScrollTrack, settingsScrollThumb;
        private Texture2D[] toolbarIcons;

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

        private void OnGUI()
        {
            if (state.hosting && Event.current.type == EventType.KeyDown &&
                Event.current.alt && Event.current.shift)
            {
                if (Event.current.keyCode == KeyCode.S)
                {
                    Send("focusToolbar");
                    Event.current.Use();
                }
                else if (Event.current.keyCode == KeyCode.D)
                {
                    Send("focusSpeaker");
                    Event.current.Use();
                }
                else if (Event.current.keyCode == KeyCode.P)
                {
                    Send("copyPanel");
                    Event.current.Use();
                }
            }
            if (state.settingsOpen || !open || state.hosting || state.joined || !GameMenu.AtMainMenu()) return;
            InitStyles();
            headerHint = "";
            if (Event.current.type == EventType.Layout)
            {
                layoutDeviceMenu = deviceMenu;
            }
            if (Event.current.type == EventType.KeyDown && Event.current.keyCode == KeyCode.Escape)
            {
                if (settings && deviceMenu.Length != 0) deviceMenu = "";
                else if (choosingRoomLimit) choosingRoomLimit = false;
                else if (settings) CloseSettings();
                else CloseView();
                Event.current.Use();
                return;
            }
            var old = GUI.matrix;
            float scale = Mathf.Clamp(Screen.height / 1080f, .58f, 1.6f);
            GUI.matrix = Matrix4x4.Scale(new Vector3(scale, scale, 1));
            float w = Screen.width / scale;
            float h = Screen.height / scale;
            float width = Mathf.Min(w - 42, 560);
            float height = Mathf.Min(h - 46, settings ? 640 : 308);
            var area = new Rect((w - width) / 2, (h - height) / 2, width, height);
            GUI.DrawTexture(new Rect(0, 0, w, h), backdrop);
            GUI.Box(area, GUIContent.none, panel);
            GUILayout.BeginArea(new Rect(area.x + 22, area.y + 16, width - 44, height - 32));
            GUILayout.BeginHorizontal();
            GUILayout.Label(settings ? "观战设置" : "观战", heading);
            GUILayout.FlexibleSpace();
            if (!settings && snapshot.Length != 0 && HeaderControl(new GUIContent(toolbarIcons[7], "观战设置"), 39))
            {
                choosingRoomLimit = false;
                if (state.settingsProtected) Send("openSettings");
                else
                {
                    settings = true;
                    settingsScroll = Vector2.zero;
                    Send("devices");
                }
            }
            string closeLabel = settings ? "返回" : hostPending || joinPending ? "取消" : "";
            var closeControl = closeLabel.Length > 0 ? new GUIContent(closeLabel) : new GUIContent(toolbarIcons[8], "关闭");
            if (HeaderControl(closeControl, closeLabel.Length > 0 ? 54 : 39))
            {
                if (settings) CloseSettings();
                else CloseView();
            }
            GUILayout.EndHorizontal();
            GUILayout.Space(8);
            if (settings)
            {
                bool enabled = GUI.enabled;
                GUI.enabled = enabled && deviceMenu.Length == 0;
                var skin = GUI.skin;
                GUI.skin = settingsSkin;
                try
                {
                    settingsScroll = GUILayout.BeginScrollView(settingsScroll, false, true);
                    DrawSettings();
                    GUILayout.EndScrollView();
                }
                finally { GUI.skin = skin; }
                if (Event.current.type == EventType.Repaint) deviceViewport = GUILayoutUtility.GetLastRect();
                GUI.enabled = enabled;
            }
            else DrawEntry();
            GUILayout.EndArea();
            if (settings && deviceMenu.Length != 0 && deviceMenu == layoutDeviceMenu) DrawDeviceMenu(area);
            if (!settings && choosingRoomLimit) DrawRoomLimitMenu(area, h);
            if (Event.current.type == EventType.Repaint && headerHint.Length != 0)
            {
                Vector2 pointer = Event.current.mousePosition;
                GUI.Label(new Rect(pointer.x - 95, pointer.y + 17, 95, 25), headerHint, videoLabel);
            }
            GUI.matrix = old;
        }

        private bool HeaderControl(GUIContent label, float width)
        {
            var rect = GUILayoutUtility.GetRect(width, 36, GUILayout.Width(width), GUILayout.Height(36));
            if (Event.current.type == EventType.Repaint && rect.Contains(Event.current.mousePosition))
                headerHint = label.tooltip;
            return GUI.Button(rect, label, headerButton);
        }

        private void DrawEntry()
        {
            bool busy = state.joining || hostPending || joinPending;
            bool ready = snapshot.Length > 0;
            var enabled = GUI.enabled;
            GUILayout.Label("朋友的房间号", body);
            GUILayout.BeginHorizontal();
            GUI.enabled = enabled && !busy;
            bool submit = Event.current.type == EventType.KeyDown &&
                (Event.current.keyCode == KeyCode.Return || Event.current.keyCode == KeyCode.KeypadEnter);
            if (submit) Event.current.Use();
            GUI.SetNextControlName(RoomInput);
            string entered = GUILayout.TextField(invite, inputStyle, GUILayout.Height(44));
            if (entered != invite)
            {
                invite = entered.Length > 32 ? entered.Substring(0, 32) : entered;
                inviteError = false;
                inviteValidation = "";
            }
            if (focusInvite && Event.current.type == EventType.Repaint)
            {
                focusInvite = false;
                GUI.FocusControl(RoomInput);
            }
            GUI.enabled = enabled && !busy && ready;
            if (GUILayout.Button(joinPending ? "加入中…" : "加入房间", primaryButton, GUILayout.Width(112), GUILayout.Height(44)) ||
                (submit && GUI.enabled))
                JoinRoom();
            GUILayout.EndHorizontal();
            GUI.enabled = enabled;
            var hint = inviteError ? (inviteValidation.Length != 0 ? inviteValidation : state.status) : "输入朋友分享的 8 位房间号";
            GUILayout.Label(hint, inviteError ? errorText : body);
            GUILayout.Space(12);
            var divider = GUILayoutUtility.GetRect(0, 1, GUILayout.ExpandWidth(true));
            if (Event.current.type == EventType.Repaint) GUI.DrawTexture(divider, rail);
            GUILayout.Space(16);
            GUILayout.BeginHorizontal();
            GUILayout.Label("自动共享当前游戏窗口", rowLabel, GUILayout.Height(44));
            GUILayout.FlexibleSpace();
            GUI.enabled = enabled && !busy && ready;
            const float actionHeight = 44;
            const float createWidth = 112;
            const float gap = 8;
            var limitLabel = new GUIContent("上限 " + Mathf.Clamp(state.roomLimit, 1, 4) + " 人 ▾");
            float limitWidth = Mathf.Ceil(button.CalcSize(limitLabel).x) + 8;
            float controlsWidth = limitWidth + gap + createWidth;
            var controls = GUILayoutUtility.GetRect(controlsWidth, actionHeight,
                GUILayout.Width(controlsWidth), GUILayout.Height(actionHeight));
            var limitRect = new Rect(controls.x, controls.y, limitWidth, actionHeight);
            var createRect = new Rect(limitRect.xMax + gap, controls.y, createWidth, actionHeight);
            if (Event.current.type == EventType.Repaint) roomLimitAnchor = limitRect;
            if (GUI.Button(limitRect, limitLabel, button))
                choosingRoomLimit = !choosingRoomLimit;
            if (GUI.Button(createRect, hostPending ? "开房中…" : "创建房间", button))
            {
                choosingRoomLimit = false;
                hostPending = true;
                inviteError = false;
                inviteValidation = "";
                notice = "";
                operationAt = Time.unscaledTime;
                Send("host");
            }
            GUI.enabled = enabled;
            GUILayout.EndHorizontal();
            var feedback = notice.Length != 0 ? notice : state.status;
            if (!inviteError && (busy || !ready || feedback.Length != 0))
                GUILayout.Label(feedback.Length != 0 ? feedback : "正在连接房间…", body);
        }

        private void DrawRoomLimitMenu(Rect area, float screenHeight)
        {
            if (roomLimitAnchor.width <= 0) return;
            const int rowHeight = 34;
            const int padding = 3;
            const int menuHeight = rowHeight * 4 + padding * 2;
            var anchor = roomLimitAnchor;
            anchor.position += new Vector2(area.x + 22, area.y + 16);
            float top = anchor.yMax + menuHeight <= screenHeight - 4 ? anchor.yMax : anchor.y - menuHeight;
            var popup = new Rect(anchor.x, top, anchor.width, menuHeight);
            if (Event.current.type == EventType.MouseDown && !popup.Contains(Event.current.mousePosition))
            {
                if (anchor.Contains(Event.current.mousePosition)) return;
                choosingRoomLimit = false;
                Event.current.Use();
                return;
            }
            GUI.Box(popup, GUIContent.none, panel);
            for (int limit = 1; limit <= 4; ++limit)
            {
                var row = new Rect(popup.x + padding, popup.y + padding + (limit - 1) * rowHeight,
                    popup.width - padding * 2, rowHeight);
                if (!GUI.Button(row, "上限 " + limit + " 人", limit == state.roomLimit ? selectedPickerOption : pickerOption))
                    continue;
                Send("roomLimit", limit.ToString(CultureInfo.InvariantCulture));
                choosingRoomLimit = false;
            }
        }

        private void JoinRoom()
        {
            choosingRoomLimit = false;
            string code = invite.Trim().ToUpperInvariant();
            if (code.Length != 8 || Array.Exists(code.ToCharArray(), letter => RoomAlphabet.IndexOf(letter) < 0))
            {
                inviteError = true;
                inviteValidation = code.Length != 8 ? "房间号应为 8 位。" : "房间号不含 0、1、I、O 或其他符号。";
                GUI.FocusControl(RoomInput);
                return;
            }
            inviteError = false;
            inviteValidation = "";
            notice = "";
            joinPending = true;
            operationAt = Time.unscaledTime;
            if (state.companionPid != 0) AllowSetForegroundWindow(state.companionPid);
            Send("join", code);
        }

        private void DrawPlaybackVolume(string label, string command, float level, float maxVolume,
            ref float requestedVolume, ref float volumeSentAt)
        {
            GUILayout.BeginHorizontal();
            GUILayout.Label(label, rowLabel, GUILayout.Width(125), GUILayout.Height(30));
            if (requestedVolume >= 0 && (Mathf.Abs(level - requestedVolume) < .012f ||
                    Time.unscaledTime > volumeSentAt + 1)) requestedVolume = -1;
            float shown = requestedVolume < 0 ? Mathf.Clamp(level, 0, maxVolume) : requestedVolume;
            var track = GUILayoutUtility.GetRect(90, 30, GUILayout.ExpandWidth(true));
            float requested = GUI.HorizontalSlider(track, shown, 0, maxVolume, slider, thumb);
            if (Event.current.type == EventType.Repaint)
            {
                const float diameter = 16;
                GUI.DrawTexture(new Rect(track.x + 2, track.center.y - 2, track.width - 4, 4), rail);
                GUI.DrawTexture(new Rect(track.x + (track.width - diameter) * (shown / maxVolume),
                    track.center.y - diameter / 2, diameter, diameter), knob);
            }
            if (Mathf.Abs(requested - shown) > .001f)
            {
                float snapped = Mathf.Round(requested * 20) / 20;
                if (Mathf.Abs(snapped - shown) > .001f)
                {
                    requestedVolume = snapped;
                    volumeSentAt = Time.unscaledTime;
                    Send(command, snapped.ToString(CultureInfo.InvariantCulture));
                }
            }
            GUILayout.Label(Mathf.RoundToInt(shown * 100) + "%", rowLabel, GUILayout.Width(50), GUILayout.Height(30));
            GUILayout.EndHorizontal();
        }

        private void DrawSettings()
        {
            GUILayout.Label("声音", sectionLabel);
            DrawPlaybackVolume("房间人声音量", "roomVoiceVolume", state.roomVoiceVolume, 2f,
                ref requestedVoiceVolume, ref voiceVolumeSentAt);
            DrawPlaybackVolume("游戏播放音量", "gameVolume", state.volume,
                state.maxGameVolume > 0 ? state.maxGameVolume : 1f, ref requestedVolume, ref volumeSentAt);
            GUILayout.Space(8);
            GUILayout.Label("个人与设备", sectionLabel);
            GUILayout.BeginHorizontal();
            GUILayout.Label("你的昵称", rowLabel, GUILayout.Width(125), GUILayout.Height(36));
            string draft = GUILayout.TextField(nickname, 32, inputStyle, GUILayout.Height(36));
            if (draft != nickname)
            {
                nickname = draft;
                Send("nameDraft", draft);
            }
            GUILayout.EndHorizontal();
            GUILayout.Space(8);
            DeviceRow("麦克风", state.mics, state.micId, "micDevice");
            GUILayout.Space(8);
            DeviceRow("耳机／扬声器", state.speakers, state.speakerId, "speakerDevice");
            GUILayout.Space(8);
            DeviceRow("摄像头", state.cameras, state.cameraId, "cameraDevice");
            GUILayout.Space(8);
            GUILayout.Label("观看", sectionLabel);
            SettingSwitch("显示播放帧率", state.showFps, "fps");
            SettingSwitch("镜像本地摄像头", state.mirror, "mirror");
            GUILayout.Space(8);
            if (state.shareResolutions.Length > 0)
            {
                GUILayout.Label("共享", sectionLabel);
                PickerRow("下次共享画质", state.shareResolutions, state.sharingResolution, "sharingResolution", false);
                GUILayout.Space(8);
            }
            GUILayout.Label("录制", sectionLabel);
            RecordPicker("房主录制分辨率", state.recordResolution, "recordingResolution", state.recordResolutions);
            GUILayout.Space(8);
            RecordPicker("录像格式", state.recordFileType, "recordingFileType", state.recordFormats);
            SettingSwitch("录制房间语音", state.recordVoice, "recordVoice");
            SettingSwitch("录制游戏声音", state.recordSound, "recordSound");
            GUILayout.BeginHorizontal();
            GUILayout.Label(state.recordingFolder.Length == 0 ? "Windows 视频" : state.recordingFolder, rowLabel, GUILayout.Height(36));
            GUILayout.FlexibleSpace();
            if (GUILayout.Button("更改目录", textButton, GUILayout.Width(86), GUILayout.Height(36))) Send("folder");
            if (state.recorded.Length > 0 && GUILayout.Button("打开录像目录", textButton, GUILayout.Width(115), GUILayout.Height(36))) Send("recordFolder");
            GUILayout.EndHorizontal();
            GUILayout.Space(8);
            GUILayout.Label("更新", sectionLabel);
            GUILayout.BeginHorizontal();
            GUILayout.Label(state.version, rowLabel, GUILayout.Height(38));
            GUILayout.FlexibleSpace();
            if (state.updateAvailable && GUILayout.Button("下载更新", primaryButton, GUILayout.Width(108), GUILayout.Height(38)))
                Send("applyUpdate");
            if (GUILayout.Button("检查更新", textButton, GUILayout.Width(94), GUILayout.Height(38)))
            {
                Send("update");
            }
            GUILayout.EndHorizontal();
            if (state.updateMessage.Length != 0) GUILayout.Label(state.updateMessage, body);
            GUILayout.Space(12);
            if (confirmUninstall)
            {
                GUILayout.Label("退出游戏后将删除观战插件目录。请先移出保存在该目录里的个人文件。", body);
                GUILayout.BeginHorizontal();
                GUILayout.FlexibleSpace();
                if (GUILayout.Button("取消", textButton, GUILayout.Width(86), GUILayout.Height(38)))
                    confirmUninstall = false;
                if (GUILayout.Button("确认卸载", uninstallButton, GUILayout.Width(108), GUILayout.Height(40)))
                {
                    confirmUninstall = false;
                    Send("uninstall");
                }
                GUILayout.EndHorizontal();
            }
            else
            {
                if (GUILayout.Button("卸载插件", uninstallButton, GUILayout.ExpandWidth(true), GUILayout.Height(44)))
                    confirmUninstall = true;
            }
        }

        private void CloseSettings()
        {
            Send("name", nickname);
            settings = false;
            confirmUninstall = false;
            deviceMenu = "";
            if (!state.joined) focusInvite = true;
        }

        private void SettingSwitch(string caption, bool on, string action)
        {
            GUILayout.BeginHorizontal();
            GUILayout.Label(caption, rowLabel, GUILayout.Height(34));
            GUILayout.FlexibleSpace();
            if (GUILayout.Button(on ? "开" : "关", on ? primaryButton : button,
                GUILayout.Width(68), GUILayout.Height(34))) Send(action);
            GUILayout.EndHorizontal();
        }

        private void DeviceRow(string caption, Device[] devices, string current, string action)
        {
            PickerRow(caption, devices, current, action, true);
        }

        private void RecordPicker(string caption, string selected, string action, Device[] choices)
        {
            if (choices == null || choices.Length == 0) return;
            bool enabled = GUI.enabled;
            GUI.enabled = enabled && !state.recording;
            PickerRow(caption, choices, selected, action, false);
            GUI.enabled = enabled;
        }

        private void PickerRow(string caption, Device[] devices, string current, string action, bool usesDevices)
        {
            int index = Array.FindIndex(devices, item => item.id == current);
            GUILayout.BeginHorizontal();
            GUILayout.Label(caption, rowLabel, GUILayout.Width(125), GUILayout.Height(36));
            string name = index < 0 ? (usesDevices ? (current.Length == 0 ? "系统默认" : "所选设备不可用") : "")
                : devices[index].name + (devices[index].missing ? "（不可用）" : "");
            var rect = GUILayoutUtility.GetRect(100, 36, GUILayout.ExpandWidth(true));
            if (GUI.Button(rect, name + (deviceMenu == action ? "  ▴" : "  ▾"), deviceButton))
            {
                deviceMenu = deviceMenu == action ? "" : action;
                deviceScroll = Vector2.zero;
            }
            if (deviceMenu == action)
            {
                menuDevices = devices;
                selectedDevice = current;
                if (Event.current.type != EventType.Layout)
                {
                    deviceAnchor = rect;
                }
            }
            GUILayout.EndHorizontal();
        }

        private void DrawDeviceMenu(Rect area)
        {
            if (menuDevices == null || deviceAnchor.width <= 0) return;
            Vector2 anchor = new Vector2(area.x + 22, area.y + 16) + deviceViewport.position +
                deviceAnchor.position - settingsScroll;
            int failure = deviceMenu == "micDevice" ? 1 : deviceMenu == "speakerDevice" ? 2 :
                deviceMenu == "cameraDevice" ? 4 : 0;
            bool failed = (state.deviceFailures & failure) != 0;
            bool usesDevices = failure != 0;
            float height = Mathf.Min(224, 15 + 40 * (menuDevices.Length + (usesDevices ? 1 : 0)) +
                (failed || menuDevices.Length == 0 ? 31 : 0));
            float below = anchor.y + deviceAnchor.height + 3;
            var popup = new Rect(anchor.x, below + height <= area.yMax ? below : anchor.y - height - 3,
                deviceAnchor.width, height);
            if (Event.current.type == EventType.MouseDown && !popup.Contains(Event.current.mousePosition))
            {
                deviceMenu = "";
                Event.current.Use();
                return;
            }
            GUI.Box(popup, GUIContent.none, panel);
            GUILayout.BeginArea(new Rect(popup.x + 7, popup.y + 5, popup.width - 14, popup.height - 10));
            deviceScroll = GUILayout.BeginScrollView(deviceScroll, GUIStyle.none, settingsSkin.verticalScrollbar);
            if (usesDevices) ChooseDevice("", "系统默认");
            foreach (var device in menuDevices) ChooseDevice(device.id, device.name + (device.missing ? "（不可用）" : ""));
            if (failed && GUILayout.Button("设备检测失败，重新检测", textButton, GUILayout.Height(29))) Send("devices");
            else if (!failed && menuDevices.Length == 0)
                GUILayout.Label(state.devicesListed ? "未发现其他设备" : "正在检测设备…", body);
            GUILayout.EndScrollView();
            GUILayout.EndArea();
        }

        private void ChooseDevice(string id, string name)
        {
            var rect = GUILayoutUtility.GetRect(100, 36, GUILayout.ExpandWidth(true));
            if (GUI.Button(rect, name, id == selectedDevice ? selectedPickerOption : pickerOption))
            {
                if (id != selectedDevice) Send(deviceMenu, id);
                deviceMenu = "";
            }
        }

        private void InitStyles()
        {
            if (heading != null) return;
            var gold = new Color(1f, .81f, .51f);
            panelFont = Font.CreateDynamicFontFromOSFont(new[] { "Microsoft YaHei UI", "Microsoft YaHei", "Segoe UI" }, 20);
            heading = new GUIStyle(GUI.skin.label) { font = panelFont, fontSize = 29, fontStyle = FontStyle.Bold };
            heading.normal.textColor = gold;
            control = PanelArt.Plate(new Color(.33f, .22f, .13f), new Color(.12f, .075f, .05f), false, 6);
            hover = PanelArt.Plate(new Color(.35f, .23f, .14f), new Color(.12f, .075f, .05f), true, 6);
            primary = PanelArt.Plate(new Color(.15f, .50f, .74f), new Color(.085f, .30f, .51f), false, 7, enamel: true);
            primaryHover = PanelArt.Plate(new Color(.20f, .58f, .79f), new Color(.098f, .36f, .60f), true, 7, enamel: true);
            button = new GUIStyle(GUI.skin.button)
                { font = panelFont, fontSize = 16, fontStyle = FontStyle.Bold, border = new RectOffset(11, 11, 11, 11) };
            button.normal.textColor = gold;
            button.normal.background = control;
            button.hover.background = hover;
            button.active.background = control;
            button.focused.background = hover;
            button.hover.textColor = gold;
            button.active.textColor = gold;
            button.focused.textColor = gold;
            textButton = new GUIStyle(button) { border = new RectOffset() };
            textButton.normal.background = null;
            textButton.hover.background = null;
            textButton.active.background = null;
            textButton.focused.background = null;
            textButton.hover.textColor = Color.white;
            headerButton = new GUIStyle(textButton) { imagePosition = ImagePosition.ImageLeft, border = button.border };
            headerButton.hover.background = hover;
            headerButton.active.background = control;
            headerButton.focused.background = hover;
            primaryButton = new GUIStyle(button);
            primaryButton.normal.background = primary;
            primaryButton.active.background = primary;
            primaryButton.hover.background = primaryHover;
            primaryButton.focused.background = primaryHover;
            uninstallPlate = PanelArt.Plate(new Color(.51f, .18f, .18f), new Color(.32f, .11f, .13f), false, 6);
            uninstallHover = PanelArt.Plate(new Color(.65f, .22f, .20f), new Color(.32f, .11f, .13f), true, 6);
            uninstallButton = new GUIStyle(button);
            uninstallButton.normal.background = uninstallPlate;
            uninstallButton.active.background = uninstallPlate;
            uninstallButton.hover.background = uninstallHover;
            uninstallButton.focused.background = uninstallHover;
            body = new GUIStyle(GUI.skin.label) { font = panelFont, fontSize = 16, wordWrap = true };
            body.normal.textColor = new Color(.93f, .85f, .73f);
            errorText = new GUIStyle(body);
            errorText.normal.textColor = new Color(1f, .66f, .48f);
            stageBadge = Solid(new Color(.10f, .065f, .045f, .94f));
            videoLabel = new GUIStyle(body) { alignment = TextAnchor.MiddleLeft, clipping = TextClipping.Clip,
                wordWrap = false, padding = new RectOffset(7, 6, 0, 0) };
            videoLabel.normal.background = stageBadge;
            toolbarIcons = PanelArt.ToolbarIcons(gold);
            rowLabel = new GUIStyle(body) { alignment = TextAnchor.MiddleLeft, wordWrap = false, clipping = TextClipping.Clip };
            sectionLabel = new GUIStyle(rowLabel) { fontStyle = FontStyle.Bold };
            sectionLabel.normal.textColor = gold;
            deviceButton = new GUIStyle(button) { alignment = TextAnchor.MiddleLeft, padding = new RectOffset(14, 10, 0, 0),
                clipping = TextClipping.Clip };
            field = PanelArt.Plate(new Color(.23f, .15f, .09f), new Color(.105f, .066f, .04f), false, 5);
            pickerHighlight = PanelArt.Plate(new Color(.53f, .30f, .115f), new Color(.29f, .14f, .065f), true, 5);
            pickerOption = new GUIStyle(deviceButton) { padding = new RectOffset(9, 8, 0, 0) };
            pickerOption.normal.background = field;
            pickerOption.normal.textColor = new Color32(244, 189, 135, 255);
            pickerOption.hover.background = pickerHighlight;
            pickerOption.active.background = pickerHighlight;
            pickerOption.focused.background = pickerHighlight;
            selectedPickerOption = new GUIStyle(pickerOption);
            selectedPickerOption.normal.background = pickerHighlight;
            selectedPickerOption.normal.textColor = gold;
            inputStyle = new GUIStyle(GUI.skin.textField)
                { font = panelFont, fontSize = 18, alignment = TextAnchor.MiddleLeft, border = new RectOffset(10, 10, 10, 10),
                  padding = new RectOffset(14, 10, 5, 5) };
            inputStyle.normal.background = field;
            inputStyle.focused.background = field;
            inputStyle.hover.background = field;
            inputStyle.active.background = field;
            inputStyle.normal.textColor = gold;
            inputStyle.focused.textColor = gold;
            inputStyle.hover.textColor = gold;
            inputStyle.active.textColor = gold;
            rail = Solid(new Color(.31f, .21f, .12f));
            knob = PanelArt.Disc(new Color(.82f, .57f, .27f));
            slider = new GUIStyle { fixedHeight = 16 };
            thumb = new GUIStyle { fixedWidth = 16, fixedHeight = 16 };
            settingsScrollTrack = Solid(new Color32(64, 41, 25, 255));
            settingsScrollThumb = Solid(new Color32(209, 139, 67, 255));
            settingsSkin = Instantiate(GUI.skin);
            settingsSkin.verticalScrollbar = new GUIStyle { fixedWidth = 10, margin = new RectOffset(10, 0, 0, 0) };
            settingsSkin.verticalScrollbarThumb = new GUIStyle { fixedWidth = 10 };
            settingsSkin.verticalScrollbar.normal.background = settingsScrollTrack;
            settingsSkin.verticalScrollbarThumb.normal.background = settingsScrollThumb;
            settingsSkin.verticalScrollbarThumb.hover.background = settingsScrollThumb;
            settingsSkin.verticalScrollbarThumb.active.background = settingsScrollThumb;
            settingsSkin.verticalScrollbarUpButton = GUIStyle.none;
            settingsSkin.verticalScrollbarDownButton = GUIStyle.none;
            panelBackground = PanelArt.Plate(new Color(.22f, .14f, .09f), new Color(.12f, .075f, .05f), false, 9);
            backdrop = Solid(new Color(.036f, .025f, .017f, .55f));
            panel = new GUIStyle(GUI.skin.box);
            panel.normal.background = panelBackground;
            panel.border = new RectOffset(18, 18, 18, 18);
        }

        private static Texture2D Solid(Color color)
        {
            var texture = new Texture2D(1, 1);
            texture.SetPixel(0, 0, color);
            texture.Apply();
            return texture;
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
