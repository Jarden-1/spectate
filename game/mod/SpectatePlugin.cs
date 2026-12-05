using BepInEx;
using Newtonsoft.Json;
using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using UnityEngine;

namespace BazzarSpectate
{
    [BepInPlugin("spectate.bazzar.ingame", "Bazzar spectate", "0.3.0")]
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
        private FrameReader video, own, remote;
        private State state = new State();
        private string snapshot = "", invite = "", nickname = "", message = "", notice = "", viewedPeer = "";
        private string pendingMessage = "", messageError = "", inviteValidation = "";
        private string headerHint = "";
        private string deviceMenu = "", layoutDeviceMenu = "";
        private bool choosingRoomLimit;
        private Rect roomLimitAnchor;
        private Rect deviceAnchor, deviceViewport;
        private Rect lastStage;
        private Rect laserViewport;
        private long paintedCaptureFrame;
        private bool pointerOverViewerControls, forcedBackgroundUpdates;
        private float nextLaserFrame, nextCards;
        private bool cardReadFailed;
        private int lastVisibleCardCount = -1;
        private Device[] menuDevices;
        private string selectedDevice;
        private Vector2 deviceScroll;
        private bool open, settings, members, chat, selfHidden, chatFollowing = true, gameFocused = true;
        private int commandNumber, paintedFrames, fps, lastPaint = -1, hostLaunchFrame = -1;
        private int selfCorner = 3, remoteCorner = 2;
        private float selfCameraWidth = 160, remoteCameraWidth = 160;
        private float cameraDragWidth;
        private Vector2 cameraDragStart;
        private bool hostPending, focusInvite, inviteError, joinPending;
        private float operationAt;
        private float cameraRequestedAt, chatSentAt;
        private bool cameraRequested;
        private float chatContentHeight;
        private uint displayedSequence;
        private float pollAt, lastNewFrame, fpsAt, reportAt;
        private int gameFrameStart;
        private float gameFrameSampleAt;
        private bool sampledHosting;
        private Vector2 chatScroll, memberScroll, settingsScroll;
        private float requestedVolume = -1, volumeSentAt;
        private GUIStyle heading, button, primaryButton, panel, body, inputStyle, textButton, slider, thumb, errorText;
        private GUIStyle rowLabel, sectionLabel, deviceButton, pickerOption, selectedPickerOption, videoLabel, headerButton;
        private Font panelFont;
        private Texture2D panelBackground, backdrop, control, hover, primary, primaryHover, field;
        private Texture2D rail, knob, stageBadge, micFill, pickerHighlight;
        private GUISkin settingsSkin;
        private Texture2D settingsScrollTrack, settingsScrollThumb;
        private Texture2D[] toolbarIcons;

        [Serializable]
        private sealed class Command
        {
            public string action, value;
        }

        [Serializable]
        private sealed class State
        {
            public bool hosting, hostReady, joining, joined, muted = true, camera, mirror = true, showFps = true, recording, recordSound, devicesListed;
            public string status = "", name = "", version = "", roomCode = "", micId = "", speakerId = "", cameraId = "";
            public string recordingFolder = "", recorded = "", recordFileType = "mp4";
            public float volume = 1, microphoneLevel;
            public int unread, chatReply, deviceFailures;
            public int roomCount, roomLimit = 4;
            public bool chatSent, copied, recordVoice = true;
            public bool settingsOpen, settingsProtected, updateAvailable;
            public bool laserActive, laserAvailable;
            public uint companionPid;
            public int[] laserKeys = new[] { 0x12 };
            public string updateMessage = "";
            public Member[] members = new Member[0];
            public Message[] messages = new Message[0];
            public Device[] mics = new Device[0], speakers = new Device[0], cameras = new Device[0];
        }

        [Serializable]
        private sealed class Member
        {
            public string id, name;
            public bool muted, speaking, camera, reconnecting, sharing;
        }

        [Serializable]
        private sealed class PlaybackGeometry
        {
            public long frame;
            public float x, y, w, h;
            public bool overControls;
        }

        [Serializable]
        private sealed class Message
        {
            public string name, text, time;
            public bool mine;
        }

        [Serializable]
        private sealed class Device
        {
            public string id, name;
            public bool missing;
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
            if (state.hosting) return;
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
                    launch.EnvironmentVariables["QT_QPA_PLATFORM"] = "windows";
                    launch.EnvironmentVariables.Remove("QT_PLUGIN_PATH");
                    launch.EnvironmentVariables.Remove("QT_QPA_PLATFORM_PLUGIN_PATH");
                    companion = Process.Start(launch);
                }
                video = new FrameReader(key);
                own = new FrameReader(key + "-own");
                remote = new FrameReader(key + "-camera");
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
            if (pendingMessage.Length != 0 && now - chatSentAt > 5)
            {
                pendingMessage = "";
                messageError = "发送未确认，请检查连接后重试。";
            }
            if (open && !GameMenu.AtMainMenu() && !state.joined && !state.hosting && !hostPending)
                CloseView();
            if (!open || !state.joined || state.hosting) return;
            if (video.Update() && video.Texture != null) lastNewFrame = now;
            if (now >= nextLaserFrame)
            {
                nextLaserFrame = now + .10f;
                float scale = Mathf.Clamp(Screen.height / 1080f, .58f, 1.6f);
                bool valid = !state.settingsOpen && !settings && (gameFocused || state.laserActive) && video.Texture != null &&
                    now - lastNewFrame < .45f && laserViewport.width > 0;
                Send("viewFrame", JsonUtility.ToJson(new PlaybackGeometry
                {
                    frame = valid ? paintedCaptureFrame : 0,
                    x = laserViewport.x * scale / Screen.width, y = laserViewport.y * scale / Screen.height,
                    w = laserViewport.width * scale / Screen.width, h = laserViewport.height * scale / Screen.height,
                    overControls = pointerOverViewerControls
                }));
            }
            if (state.camera && !selfHidden && own.Update() && own.Texture != null)
                cameraRequested = false;
            if (viewedPeer.Length != 0) remote.Update();
            if (now - fpsAt >= 1f)
            {
                fps = Mathf.RoundToInt(paintedFrames / (now - fpsAt));
                fpsAt = now;
                paintedFrames = 0;
            }
            if (now >= reportAt && video.Texture != null)
            {
                reportAt = now + 5f;
                Logger.LogInfo($"Spectate playback: {fps} new frames/s at {video.Texture.width}×{video.Texture.height}.");
            }
        }

        private void PublishVisibleCards()
        {
            if (cardReadFailed) return;
            try
            {
                var snapshot = VisibleCards.Read();
                if (snapshot.cards.Length != lastVisibleCardCount)
                {
                    lastVisibleCardCount = snapshot.cards.Length;
                    Logger.LogInfo("Spectate visible cards: " + lastVisibleCardCount);
                }
                Send("visibleCards", JsonConvert.SerializeObject(snapshot));
            }
            catch (Exception error)
            {
                cardReadFailed = true;
                Logger.LogWarning("Could not read visible cards: " + error.GetType().Name);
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
                var next = JsonUtility.FromJson<State>(latest);
                if (next == null) return;
                if (!settings) nickname = next.name ?? "";
                if (!state.joined && next.joined) fpsAt = Time.unscaledTime;
                if (!state.camera && next.camera)
                {
                    selfHidden = false;
                    if (viewedPeer.Length != 0 && selfCorner == remoteCorner) selfCorner = NextCorner(selfCorner, remoteCorner);
                }
                if (next.chatReply != state.chatReply && pendingMessage.Length != 0)
                {
                    if (next.chatSent && message.Trim() == pendingMessage) message = "";
                    messageError = next.chatSent ? "" : "消息未发送，请重试。";
                    pendingMessage = "";
                }
                if (state.joined && !next.joined)
                {
                    viewedPeer = "";
                    selfHidden = false;
                    chat = members = false;
                    pendingMessage = message = messageError = "";
                    video.ClearTexture();
                    own.ClearTexture();
                }
                if (next.hostReady && hostPending && open)
                {
                    open = false;
                    hostLaunchFrame = Time.frameCount + 2;
                }
                if (next.hosting) open = false;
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
                if (viewedPeer.Length != 0 && !Array.Exists(next.members, member => member.id == viewedPeer && member.camera))
                    SelectCamera("");
                snapshot = latest;
                state = next;
                notice = "";
            }
            catch (IOException) { }
            catch (ArgumentException) { }
        }

        private void Send(string action, string value = "")
        {
            if (companion == null || snapshot.Length == 0) return;
            string path = Path.Combine(directory,
                "command-" + (++commandNumber).ToString("D9", CultureInfo.InvariantCulture) + ".json");
            try
            {
                File.WriteAllText(path + ".pending", JsonUtility.ToJson(new Command { action = action, value = value }));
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
            UpdateChatReading();
        }

        private void UpdateChatReading()
        {
            if (state.joined && !state.hosting)
                Send("reading", chat && !settings && gameFocused && chatFollowing ? "true" : "false");
        }

        private void SelectCamera(string id)
        {
            viewedPeer = id;
            if (id.Length != 0 && state.camera && !selfHidden && selfCorner == remoteCorner)
                remoteCorner = NextCorner(remoteCorner, selfCorner);
            remote?.ClearTexture();
            Send("cameraPeer", id);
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
            if (state.settingsOpen || !open || state.hosting || (!state.joined && !GameMenu.AtMainMenu())) return;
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
            bool viewing = state.joined && !settings;
            float width = Mathf.Min(w - 42, viewing ? 1320 : 560);
            float height = Mathf.Min(h - 46, settings ? 640 : viewing ? 804 : 308);
            var area = new Rect((w - width) / 2, (h - height) / 2, width, height);
            GUI.DrawTexture(new Rect(0, 0, w, h), backdrop);
            GUI.Box(area, GUIContent.none, panel);
            GUILayout.BeginArea(new Rect(area.x + 22, area.y + 16, width - 44, height - 32));
            GUILayout.BeginHorizontal();
            GUILayout.Label(settings ? "观战设置" : viewing ? "观战  " + state.roomCode : "观战", heading);
            GUILayout.FlexibleSpace();
            if (!settings && snapshot.Length != 0 && HeaderControl(new GUIContent(toolbarIcons[7], "观战设置"), 39))
            {
                choosingRoomLimit = false;
                if (state.settingsProtected) Send("openSettings");
                else
                {
                    settings = true;
                    UpdateChatReading();
                    settingsScroll = Vector2.zero;
                    Send("devices");
                }
            }
            if (viewing && HeaderControl(new GUIContent(state.copied ? "已复制" : "复制房间号"), 108))
                Send("copyRoom");
            string closeLabel = settings ? "返回" : state.joined ? "离开房间" : hostPending || joinPending ? "取消" : "";
            var closeControl = closeLabel.Length > 0 ? new GUIContent(closeLabel) : new GUIContent(toolbarIcons[8], "关闭");
            if (HeaderControl(closeControl, viewing ? 86 : closeLabel.Length > 0 ? 54 : 39))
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
            else if (viewing) DrawRoom(width - 44, height - 102);
            else DrawEntry();
            GUILayout.EndArea();
            if (settings && deviceMenu.Length != 0 && deviceMenu == layoutDeviceMenu) DrawDeviceMenu(area);
            if (!settings && !viewing && choosingRoomLimit) DrawRoomLimitMenu(area, h);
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
            Send("join", code);
        }

        private void DrawRoom(float width, float height)
        {
            GUILayout.BeginHorizontal();
            if (RoomButton(state.muted ? 1 : 0, state.muted ? "开麦" : "静音", !state.muted)) Send("mic");
            if (RoomButton(state.camera ? 2 : 3, state.camera ? "关摄像头" : "开摄像头", state.camera))
            {
                cameraRequested = !state.camera;
                cameraRequestedAt = Time.unscaledTime;
                if (!state.camera) own.ClearTexture();
                Send("camera");
            }
            if (RoomButton(4, "成员 " + state.roomCount + "/" + state.roomLimit, members)) members = !members;
            if (RoomButton(5, "聊天" + (state.unread > 0 ? " " + state.unread : ""), chat))
            {
                chat = !chat;
                if (chat)
                {
                    chatFollowing = true;
                    chatScroll.y = float.MaxValue;
                }
                UpdateChatReading();
            }
            bool enabled = GUI.enabled;
            GUI.enabled = enabled && (video.Texture != null || state.recording);
            if (RoomButton(6, state.recording ? "停止录制" : "录制", state.recording)) Send("record");
            GUI.enabled = enabled;
            if (state.laserAvailable && GUILayout.Button(new GUIContent(toolbarIcons[9], "激光笔"),
                state.laserActive ? primaryButton : button, GUILayout.Width(46), GUILayout.Height(46)))
            {
                if (state.companionPid != 0) AllowSetForegroundWindow(state.companionPid);
                Send("toggleLaser");
            }
            GUILayout.EndHorizontal();

            var stage = GUILayoutUtility.GetRect(width, Mathf.Max(80, height - 61),
                GUILayout.Width(width), GUILayout.Height(Mathf.Max(80, height - 61)));
            if (Event.current.type == EventType.Repaint) lastStage = stage;
            float side = Mathf.Min(290, width * .48f);
            var sidebar = new Rect(lastStage.xMax - side - 8, lastStage.y + 38, side,
                Mathf.Max(60, height - 110));
            if (Event.current.type == EventType.Repaint)
                pointerOverViewerControls = (chat || members) && sidebar.Contains(Event.current.mousePosition);
            enabled = GUI.enabled;
            if ((chat || members) && sidebar.Contains(Event.current.mousePosition)) GUI.enabled = false;
            DrawVideo(lastStage);
            GUI.enabled = enabled;
            if (chat || members)
            {
                GUI.Box(sidebar, GUIContent.none, panel);
                GUILayout.BeginArea(new Rect(sidebar.x + 9, sidebar.y + 9, sidebar.width - 18, sidebar.height - 18));
                DrawSidebar(sidebar.width - 18, sidebar.height - 18);
                GUILayout.EndArea();
            }
        }

        private bool RoomButton(int icon, string label, bool selected)
        {
            var style = selected ? primaryButton : button;
            if (icon != 0)
                return GUILayout.Button(new GUIContent(label, toolbarIcons[icon]), style, GUILayout.MinWidth(47), GUILayout.Height(46));
            var text = new GUIContent(label);
            float captionWidth = button.CalcSize(text).x;
            var rect = GUILayoutUtility.GetRect(captionWidth + 25, 46, GUILayout.ExpandWidth(true));
            bool pressed = GUI.Button(rect, GUIContent.none, style);
            var glyph = new Rect(rect.center.x - (captionWidth + 25) / 2, rect.center.y - 10, 20, 20);
            if (Event.current.type == EventType.Repaint)
            {
                float level = Mathf.Clamp01(state.microphoneLevel);
                if (level > 0)
                {
                    var fill = new Rect(glyph.x + 8, glyph.y + 2, 4, 7);
                    GUI.BeginGroup(new Rect(fill.x, fill.yMax - fill.height * level, fill.width, fill.height * level));
                    GUI.DrawTexture(new Rect(0, -fill.height * (1 - level), fill.width, fill.height), micFill);
                    GUI.EndGroup();
                }
                GUI.DrawTexture(glyph, toolbarIcons[icon]);
                GUI.Label(new Rect(glyph.xMax + 5, rect.y, captionWidth, rect.height), text, rowLabel);
            }
            return pressed;
        }

        private void DrawVideo(Rect stage)
        {
            GUI.Box(stage, GUIContent.none, panel);
            var picture = video.Texture;
            if (picture != null)
            {
                DrawPicture(stage, picture, false);
                if (Event.current.type == EventType.Repaint && lastPaint != Time.frameCount)
                {
                    laserViewport = FitPicture(stage, picture);
                    paintedCaptureFrame = video.CaptureFrame;
                    lastPaint = Time.frameCount;
                    if (displayedSequence != video.Sequence)
                    {
                        paintedFrames++;
                        displayedSequence = video.Sequence;
                    }
                }
            }
            else if (Event.current.type == EventType.Repaint) laserViewport = default;
            string playback = Array.Exists(state.members, member => member.sharing && member.reconnecting) ? "正在重连…"
                : picture == null ? "等待房主画面…" : Time.unscaledTime - lastNewFrame > 2.5f ? "画面停滞"
                : state.showFps ? fps + " FPS" : "";
            if (playback.Length != 0) GUI.Label(new Rect(stage.xMax - 137, stage.y + 7, 130, 28), playback, videoLabel);

            var speakers = Array.FindAll(state.members, member => member.speaking);
            if (speakers.Length > 0)
                GUI.Label(new Rect(stage.x + 12, stage.y + 7, stage.width - 160, 28),
                    "正在说话 · " + string.Join("、", Array.ConvertAll(speakers, member => member.name)), videoLabel);
            if ((state.camera || cameraRequested) && !selfHidden)
            {
                Rect self = DrawCameraGrip(stage, selfCorner, ref selfCameraWidth, 1);
                if (Event.current.type == EventType.Repaint && self.Contains(Event.current.mousePosition))
                    pointerOverViewerControls = true;
                GUI.Box(self, GUIContent.none, panel);
                if (own.Texture != null) DrawPicture(self, own.Texture, state.mirror);
                if (own.Texture == null)
                    GUI.Label(new Rect(self.x + 6, self.yMax - 30, self.width - 12, 24),
                        Time.unscaledTime - cameraRequestedAt > 6 ? "摄像头暂无画面" : "正在开启…", videoLabel);
                if (GUI.Button(new Rect(self.xMax - 38, self.y, 38, 38), "−", button))
                {
                    selfHidden = true;
                    cameraRequested = false;
                }
                if (GUI.Button(new Rect(self.x, self.y, 38, 38), "↗", button))
                    selfCorner = NextCorner(selfCorner, viewedPeer.Length == 0 ? -1 : remoteCorner);
                PaintCameraGrip(self, selfCorner);
            }
            else if (state.camera && GUI.Button(new Rect(stage.xMax - 94, stage.yMax - 48, 84, 44), "看自己", button))
            {
                if (viewedPeer.Length != 0 && selfCorner == remoteCorner) selfCorner = NextCorner(selfCorner, remoteCorner);
                selfHidden = false;
            }
            if (viewedPeer.Length != 0)
            {
                Rect face = DrawCameraGrip(stage, remoteCorner, ref remoteCameraWidth, 2);
                if (Event.current.type == EventType.Repaint && face.Contains(Event.current.mousePosition))
                    pointerOverViewerControls = true;
                GUI.Box(face, GUIContent.none, panel);
                if (remote.Texture != null) DrawPicture(face, remote.Texture, false);
                var member = Array.Find(state.members, entry => entry.id == viewedPeer);
                GUI.Label(new Rect(face.x + 6, face.yMax - 30, face.width - 12, 24), member?.name ?? "摄像头", videoLabel);
                if (GUI.Button(new Rect(face.xMax - 38, face.y, 38, 38), "×", button)) SelectCamera("");
                if (GUI.Button(new Rect(face.x, face.y, 38, 38), "↗", button))
                    remoteCorner = NextCorner(remoteCorner, state.camera && !selfHidden ? selfCorner : -1);
                PaintCameraGrip(face, remoteCorner);
            }
        }

        private static int NextCorner(int corner, int occupied)
        {
            int next = (corner + 1) % 4;
            return next == occupied ? (next + 1) % 4 : next;
        }

        private static Rect CameraCorner(Rect stage, int corner, float width)
        {
            const float margin = 10;
            float height = width * 9 / 16;
            return new Rect(corner % 2 == 0 ? stage.x + margin : stage.xMax - width - margin,
                corner < 2 ? stage.y + 37 : stage.yMax - height - margin, width, height);
        }

        private Rect DrawCameraGrip(Rect stage, int corner, ref float preferred, int hint)
        {
            float maximum = Mathf.Max(60, Mathf.Min(360, stage.width / 2 - 18, (stage.height / 2 - 30) * 16 / 9));
            float minimum = Mathf.Min(112, maximum);
            var rect = CameraCorner(stage, corner, Mathf.Clamp(preferred, minimum, maximum));
            var input = Event.current;
            int key = GUIUtility.GetControlID(hint, FocusType.Passive);
            if (input.type == EventType.MouseDown && input.button == 0 && GUI.enabled && CameraGrip(rect, corner).Contains(input.mousePosition))
            {
                GUIUtility.hotControl = key;
                cameraDragStart = input.mousePosition;
                cameraDragWidth = rect.width;
                input.Use();
            }
            else if (GUIUtility.hotControl == key && input.type == EventType.MouseDrag)
            {
                float direction = corner % 2 == 0 ? 1 : -1;
                preferred = Mathf.Clamp(cameraDragWidth + (input.mousePosition.x - cameraDragStart.x) * direction, minimum, maximum);
                input.Use();
            }
            else if (GUIUtility.hotControl == key && input.type == EventType.MouseUp)
            {
                GUIUtility.hotControl = 0;
                input.Use();
            }
            return rect;
        }

        private static Rect CameraGrip(Rect rect, int corner)
        {
            return new Rect(corner % 2 == 0 ? rect.xMax - 24 : rect.x, rect.yMax - 24, 24, 24);
        }

        private void PaintCameraGrip(Rect rect, int corner)
        {
            if (rect.Contains(Event.current.mousePosition))
                GUI.Label(CameraGrip(rect, corner), corner % 2 == 0 ? "↘" : "↙", videoLabel);
        }

        private static Rect FitPicture(Rect available, Texture2D picture)
        {
            float ratio = Mathf.Min(available.width / picture.width, available.height / picture.height);
            float width = picture.width * ratio, height = picture.height * ratio;
            return new Rect(available.center.x - width / 2, available.center.y - height / 2, width, height);
        }

        private static void DrawPicture(Rect available, Texture2D picture, bool mirror)
        {
            GUI.DrawTextureWithTexCoords(FitPicture(available, picture),
                picture, new Rect(mirror ? 1 : 0, 1, mirror ? -1 : 1, -1), false);
        }

        private void DrawSidebar(float width, float height)
        {
            GUILayout.BeginVertical(GUILayout.Width(width));
            if (members)
            {
                GUILayout.Label("房间成员 " + state.roomCount + " / " + state.roomLimit, body);
                memberScroll = GUILayout.BeginScrollView(memberScroll, GUILayout.Height(chat ? 133 : height - 28));
                foreach (var member in state.members)
                {
                    GUILayout.BeginHorizontal();
                    GUILayout.Label(member.name + (member.sharing ? " · 房主" : "") +
                        (member.reconnecting ? " · 重连中" : member.speaking ? " · 发言" : member.muted ? " · 静音" : ""), body);
                    if (member.camera && GUILayout.Button(viewedPeer == member.id ? "收起" : "视频",
                        button, GUILayout.Width(63), GUILayout.Height(40)))
                        SelectCamera(viewedPeer == member.id ? "" : member.id);
                    GUILayout.EndHorizontal();
                }
                GUILayout.EndScrollView();
            }
            if (chat)
            {
                GUILayout.Label("房间聊天", body);
                float scrollHeight = Mathf.Max(56, height - (members ? 235 : 100));
                if (chatFollowing && Event.current.type == EventType.Layout) chatScroll.y = float.MaxValue;
                float previousScroll = chatScroll.y;
                chatScroll = GUILayout.BeginScrollView(chatScroll, GUILayout.Height(scrollHeight));
                GUILayout.BeginVertical();
                foreach (var line in state.messages)
                {
                    GUILayout.Label((line.mine ? "自己" : line.name) + "  " + line.time, sectionLabel);
                    GUILayout.Label(line.text, body);
                    GUILayout.Space(6);
                }
                GUILayout.EndVertical();
                if (Event.current.type == EventType.Repaint)
                    chatContentHeight = GUILayoutUtility.GetLastRect().height;
                GUILayout.EndScrollView();
                if (previousScroll != float.MaxValue && Mathf.Abs(chatScroll.y - previousScroll) > 1)
                {
                    bool atEnd = chatScroll.y + scrollHeight >= chatContentHeight - 10;
                    if (atEnd != chatFollowing)
                    {
                        chatFollowing = atEnd;
                        UpdateChatReading();
                    }
                }
                if (messageError.Length != 0 || message.Length >= 450)
                    GUILayout.Label(messageError.Length != 0 ? messageError : message.Length + " / 500 字",
                        messageError.Length != 0 || message.Length > 500 ? errorText : body);
                GUILayout.BeginHorizontal();
                string updated = GUILayout.TextField(message, inputStyle, GUILayout.Height(44));
                if (updated != message)
                {
                    message = updated;
                    messageError = "";
                }
                bool enabled = GUI.enabled;
                GUI.enabled = enabled && message.Length <= 500 && message.Trim().Length != 0 && pendingMessage.Length == 0;
                if (GUILayout.Button(pendingMessage.Length != 0 ? "发送中" : "发送", button,
                    GUILayout.Width(67), GUILayout.Height(44)))
                {
                    pendingMessage = message.Trim();
                    chatSentAt = Time.unscaledTime;
                    Send("chat", pendingMessage);
                }
                GUI.enabled = enabled;
                GUILayout.EndHorizontal();
            }
            GUILayout.EndVertical();
        }

        private void DrawSettings()
        {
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
            GUILayout.BeginHorizontal();
            GUILayout.Label("游戏播放音量", rowLabel, GUILayout.Width(125), GUILayout.Height(30));
            if (requestedVolume >= 0 && (Mathf.Abs(state.volume - requestedVolume) < .012f ||
                    Time.unscaledTime > volumeSentAt + 1)) requestedVolume = -1;
            float shown = requestedVolume < 0 ? Mathf.Clamp01(state.volume) : requestedVolume;
            var track = GUILayoutUtility.GetRect(90, 30, GUILayout.ExpandWidth(true));
            float requested = GUI.HorizontalSlider(track, shown, 0, 1, slider, thumb);
            if (Event.current.type == EventType.Repaint)
            {
                const float diameter = 16;
                GUI.DrawTexture(new Rect(track.x + 2, track.center.y - 2, track.width - 4, 4), rail);
                GUI.DrawTexture(new Rect(track.x + (track.width - diameter) * shown,
                    track.center.y - diameter / 2, diameter, diameter), knob);
            }
            if (Mathf.Abs(requested - shown) > .001f)
            {
                float snapped = Mathf.Round(requested * 20) / 20;
                if (Mathf.Abs(snapped - shown) > .001f)
                {
                    requestedVolume = snapped;
                    volumeSentAt = Time.unscaledTime;
                    Send("gameVolume", snapped.ToString(CultureInfo.InvariantCulture));
                }
            }
            GUILayout.Label(Mathf.RoundToInt(shown * 100) + "%", rowLabel, GUILayout.Width(50), GUILayout.Height(30));
            GUILayout.EndHorizontal();
            SettingSwitch("显示播放帧率", state.showFps, "fps");
            SettingSwitch("镜像本地摄像头", state.mirror, "mirror");
            GUILayout.Space(8);
            GUILayout.Label("录制", sectionLabel);
            GUILayout.BeginHorizontal();
            GUILayout.Label("录像格式", rowLabel, GUILayout.Height(34));
            GUILayout.FlexibleSpace();
            bool recordingOptionsEnabled = GUI.enabled;
            GUI.enabled = recordingOptionsEnabled && !state.recording;
            if (GUILayout.Button(state.recordFileType == "mp4" ? "MP4" : "MKV", button,
                GUILayout.Width(85), GUILayout.Height(34)))
                Send("recordingFileType", state.recordFileType == "mp4" ? "mkv" : "mp4");
            GUI.enabled = recordingOptionsEnabled;
            GUILayout.EndHorizontal();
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
        }

        private void CloseSettings()
        {
            Send("name", nickname);
            settings = false;
            deviceMenu = "";
            if (!state.joined) focusInvite = true;
            UpdateChatReading();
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
            int index = Array.FindIndex(devices, item => item.id == current);
            GUILayout.BeginHorizontal();
            GUILayout.Label(caption, rowLabel, GUILayout.Width(125), GUILayout.Height(36));
            string name = index < 0 ? (current.Length == 0 ? "系统默认" : "所选设备不可用")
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
            int failure = deviceMenu == "micDevice" ? 1 : deviceMenu == "speakerDevice" ? 2 : 4;
            bool failed = (state.deviceFailures & failure) != 0;
            float height = Mathf.Min(224, 15 + 40 * (menuDevices.Length + 1) + (failed || menuDevices.Length == 0 ? 31 : 0));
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
            ChooseDevice("", "系统默认");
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
            micFill = PanelArt.Disc(new Color(.46f, .91f, .69f));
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
            RestoreBackgroundUpdates();
            lastVisibleCardCount = -1;
            companion?.Dispose();
            companion = null;
            video?.Dispose();
            own?.Dispose();
            remote?.Dispose();
            video = own = remote = null;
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
            state = new State();
        }

        private void RestoreBackgroundUpdates()
        {
            if (!forcedBackgroundUpdates) return;
            forcedBackgroundUpdates = false;
            Application.runInBackground = false;
        }

        private void OnDestroy()
        {
            RestoreBackgroundUpdates();
            Send("close");
            if (companion == null || companion.HasExited) StopLocal();
            else
            {
                companion.Dispose();
                video?.Dispose();
                own?.Dispose();
                remote?.Dispose();
            }
            menu?.Dispose();
            foreach (var texture in new[] { panelBackground, backdrop, control, hover, primary, primaryHover, field, pickerHighlight, rail, knob })
                if (texture != null) Destroy(texture);
            if (stageBadge != null) Destroy(stageBadge);
            if (micFill != null) Destroy(micFill);
            if (toolbarIcons != null) foreach (var icon in toolbarIcons) Destroy(icon);
            if (settingsSkin != null) Destroy(settingsSkin);
            if (settingsScrollTrack != null) Destroy(settingsScrollTrack);
            if (settingsScrollThumb != null) Destroy(settingsScrollThumb);
            if (panelFont != null) Destroy(panelFont);
        }
    }
}
