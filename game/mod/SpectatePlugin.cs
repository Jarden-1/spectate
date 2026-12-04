using BepInEx;
using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using UnityEngine;

namespace BazzarSpectate
{
    [BepInPlugin("spectate.bazzar.ingame", "Bazzar spectate", "0.3.0")]
    public sealed class SpectatePlugin : BaseUnityPlugin
    {
        private const string DefaultApi = "https://api.zhanghaoyang.cn/spectate";
        private GameMenu menu;
        private Process companion;
        private string directory;
        private FrameReader video, own, remote;
        private State state = new State();
        private string snapshot = "", invite = "", nickname = "", message = "", notice = "", viewedPeer = "";
        private string deviceMenu = "", updateStatusPath, updateNotice = "";
        private bool open, settings, members, chat, selfHidden;
        private int commandNumber, paintedFrames, fps, lastPaint = -1, hostLaunchFrame = -1;
        private int selfCorner = 3, remoteCorner = 2;
        private bool hostPending;
        private uint displayedSequence;
        private float pollAt, lastNewFrame, fpsAt, reportAt;
        private Vector2 chatScroll, memberScroll, settingsScroll;
        private float requestedVolume = -1, volumeSentAt;
        private GUIStyle heading, button, primaryButton, panel, body, inputStyle, textButton, slider, thumb;
        private Font panelFont;
        private Texture2D panelBackground, backdrop, control, hover, primary, primaryHover, field;
        private Texture2D rail, knob;

        [Serializable]
        private sealed class Command
        {
            public string action, value;
        }

        [Serializable]
        private sealed class State
        {
            public bool hosting, joining, joined, muted = true, camera, mirror = true, showFps = true, recording, recordSound;
            public string status = "", name = "", version = "", roomCode = "", micId = "", speakerId = "", cameraId = "";
            public string recordingFolder = "", recorded = "";
            public float volume = 1;
            public int unread;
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
        private sealed class Message
        {
            public string name, text;
            public bool mine;
        }

        [Serializable]
        private sealed class Device
        {
            public string id, name;
        }

        private void Awake()
        {
            updateStatusPath = Path.GetFullPath(Path.Combine(Path.GetDirectoryName(Info.Location),
                "..", "..", "BazzarSpectate.update-status.txt"));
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
            if (state.hosting || hostPending) return;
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
            if (hostLaunchFrame >= 0 && Time.frameCount >= hostLaunchFrame)
            {
                hostLaunchFrame = -1;
                Send("host");
            }
            if (now >= pollAt)
            {
                pollAt = now + .1f;
                ReadState();
                if (settings) ReadUpdateStatus();
            }
            if (open && !GameMenu.AtMainMenu() && !state.hosting)
                CloseView();
            if (!open || !state.joined || state.hosting) return;
            if (video.Update() && video.Texture != null) lastNewFrame = now;
            if (state.camera && !selfHidden) own.Update();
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

        private void ReadUpdateStatus()
        {
            if (!File.Exists(updateStatusPath)) return;
            try
            {
                using (var file = new FileStream(updateStatusPath, FileMode.Open, FileAccess.Read,
                                                 FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(file))
                    updateNotice = reader.ReadToEnd();
            }
            catch (IOException) { }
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
                if (snapshot.Length == 0) nickname = next.name ?? "";
                if (!state.joined && next.joined) fpsAt = Time.unscaledTime;
                if (!state.camera && next.camera) selfHidden = false;
                if (state.joined && !next.joined)
                {
                    viewedPeer = "";
                    selfHidden = false;
                    chat = members = false;
                }
                if (next.hosting) open = false;
                if (hostPending && (next.hosting || (!next.joining && next.status.Length > 0)))
                {
                    hostPending = false;
                    if (!next.hosting) open = true;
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
            if (state.joined || state.joining) Send("leave");
            open = settings = false;
        }

        private void SelectCamera(string id)
        {
            viewedPeer = id;
            remote?.ClearTexture();
            Send("cameraPeer", id);
        }

        private void OnGUI()
        {
            if (!open || state.hosting || !GameMenu.AtMainMenu()) return;
            InitStyles();
            if (Event.current.type == EventType.KeyDown && Event.current.keyCode == KeyCode.Escape)
            {
                if (settings) CloseSettings();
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
            float height = Mathf.Min(h - 46, settings ? 640 : viewing ? 804 : 243);
            var area = new Rect((w - width) / 2, (h - height) / 2, width, height);
            GUI.DrawTexture(new Rect(0, 0, w, h), backdrop);
            GUI.Box(area, GUIContent.none, panel);
            GUILayout.BeginArea(new Rect(area.x + 22, area.y + 16, width - 44, height - 32));
            GUILayout.BeginHorizontal();
            GUILayout.Label(settings ? "观战设置" : viewing ? "观战  " + state.roomCode : "观战", heading);
            GUILayout.FlexibleSpace();
            if (!settings && GUILayout.Button("设置", textButton, GUILayout.Width(56), GUILayout.Height(44)))
            {
                settings = true;
                settingsScroll = Vector2.zero;
                Send("devices");
            }
            if (GUILayout.Button(settings ? "返回" : state.joined ? "离开" : "关闭",
                textButton, GUILayout.Width(56), GUILayout.Height(44)))
            {
                if (settings) CloseSettings();
                else CloseView();
            }
            GUILayout.EndHorizontal();
            GUILayout.Space(8);
            if (settings)
            {
                settingsScroll = GUILayout.BeginScrollView(settingsScroll);
                DrawSettings();
                GUILayout.EndScrollView();
            }
            else if (viewing) DrawRoom(width - 44, height - 102);
            else DrawEntry();
            GUILayout.EndArea();
            GUI.matrix = old;
        }

        private void DrawEntry()
        {
            GUILayout.Label("朋友的房间号", body);
            GUILayout.BeginHorizontal();
            invite = GUILayout.TextField(invite, 8, inputStyle, GUILayout.Height(44));
            var enabled = GUI.enabled;
            GUI.enabled = enabled && !state.joining && snapshot.Length > 0;
            if (GUILayout.Button("加入", primaryButton, GUILayout.Width(94), GUILayout.Height(44)))
            {
                Send("name", nickname);
                Send("join", invite);
            }
            GUILayout.EndHorizontal();
            GUILayout.Space(6);
            if (GUILayout.Button("创建房间", textButton, GUILayout.Width(112), GUILayout.Height(42)))
            {
                Send("name", nickname);
                hostPending = true;
                hostLaunchFrame = Time.frameCount + 2;
                open = false;
            }
            GUI.enabled = enabled;
            string hint = notice.Length != 0 ? notice : state.status;
            if (hint.Length != 0) GUILayout.Label(hint, body);
        }

        private void DrawRoom(float width, float height)
        {
            GUILayout.BeginHorizontal();
            if (GUILayout.Button(state.muted ? "♩  开麦" : "♩  闭麦", button, GUILayout.Height(46))) Send("mic");
            if (GUILayout.Button(state.camera ? "▣  关摄像头" : "▣  开摄像头", button, GUILayout.Height(46))) Send("camera");
            if (GUILayout.Button("♙  成员 " + state.members.Length, button, GUILayout.Height(46))) members = !members;
            if (GUILayout.Button("▤  聊天" + (state.unread > 0 ? " " + state.unread : ""), button, GUILayout.Height(46)))
            {
                chat = !chat;
                Send("reading", chat ? "true" : "false");
                if (chat) chatScroll.y = float.MaxValue;
            }
            bool enabled = GUI.enabled;
            GUI.enabled = enabled && (video.Texture != null || state.recording);
            if (GUILayout.Button(state.recording ? "■  停止录制" : "●  录制", button, GUILayout.Height(46))) Send("record");
            GUI.enabled = enabled;
            GUILayout.EndHorizontal();

            GUILayout.BeginHorizontal();
            float side = chat || members ? Mathf.Min(250, width / 3) : 0;
            float videoWidth = width - side - (side > 0 ? 6 : 0);
            var stage = GUILayoutUtility.GetRect(videoWidth, Mathf.Max(80, height - 61),
                GUILayout.Width(videoWidth), GUILayout.Height(Mathf.Max(80, height - 61)));
            DrawVideo(stage);
            if (side > 0) DrawSidebar(side, height - 61);
            GUILayout.EndHorizontal();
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
                    lastPaint = Time.frameCount;
                    if (displayedSequence != video.Sequence)
                    {
                        paintedFrames++;
                        displayedSequence = video.Sequence;
                    }
                }
            }
            string playback = Array.Exists(state.members, member => member.sharing && member.reconnecting) ? "正在重连…"
                : picture == null ? "等待房主画面…" : Time.unscaledTime - lastNewFrame > 2.5f ? "画面停滞"
                : state.showFps ? fps + " FPS" : "";
            if (playback.Length != 0) GUI.Label(new Rect(stage.xMax - 130, stage.y + 7, 124, 28), playback, body);

            var speakers = Array.FindAll(state.members, member => member.speaking);
            if (speakers.Length > 0)
                GUI.Label(new Rect(stage.x + 12, stage.y + 7, stage.width - 160, 28),
                    "正在说话 · " + string.Join("、", Array.ConvertAll(speakers, member => member.name)), body);
            if (state.camera && !selfHidden)
            {
                Rect self = CameraCorner(stage, selfCorner);
                GUI.Box(self, GUIContent.none, panel);
                if (own.Texture != null) DrawPicture(self, own.Texture, state.mirror);
                GUI.Label(new Rect(self.x + 6, self.yMax - 25, 65, 25), "自己", body);
                if (GUI.Button(new Rect(self.xMax - 38, self.y, 38, 38), "−", button)) selfHidden = true;
                if (GUI.Button(new Rect(self.x, self.y, 38, 38), "↗", button)) selfCorner = (selfCorner + 1) % 4;
            }
            else if (state.camera && GUI.Button(new Rect(stage.xMax - 94, stage.yMax - 48, 84, 44), "看自己", button))
                selfHidden = false;
            if (viewedPeer.Length != 0)
            {
                Rect face = CameraCorner(stage, remoteCorner);
                GUI.Box(face, GUIContent.none, panel);
                if (remote.Texture != null) DrawPicture(face, remote.Texture, false);
                var member = Array.Find(state.members, entry => entry.id == viewedPeer);
                GUI.Label(new Rect(face.x + 6, face.yMax - 25, face.width - 32, 25), member?.name ?? "摄像头", body);
                if (GUI.Button(new Rect(face.xMax - 38, face.y, 38, 38), "×", button)) SelectCamera("");
                if (GUI.Button(new Rect(face.x, face.y, 38, 38), "↗", button)) remoteCorner = (remoteCorner + 1) % 4;
            }
        }

        private static Rect CameraCorner(Rect stage, int corner)
        {
            const float width = 146, height = 98, margin = 10;
            return new Rect(corner % 2 == 0 ? stage.x + margin : stage.xMax - width - margin,
                corner < 2 ? stage.y + 37 : stage.yMax - height - margin, width, height);
        }

        private static void DrawPicture(Rect available, Texture2D picture, bool mirror)
        {
            float ratio = Mathf.Min(available.width / picture.width, available.height / picture.height);
            float width = picture.width * ratio, height = picture.height * ratio;
            var target = new Rect(available.center.x - width / 2, available.center.y - height / 2, width, height);
            GUI.DrawTextureWithTexCoords(target, picture, new Rect(mirror ? 1 : 0, 1, mirror ? -1 : 1, -1), false);
        }

        private void DrawSidebar(float width, float height)
        {
            GUILayout.BeginVertical(GUILayout.Width(width));
            if (members)
            {
                GUILayout.Label("房间成员", body);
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
                chatScroll = GUILayout.BeginScrollView(chatScroll, GUILayout.Height(Mathf.Max(56, height - (members ? 231 : 86))));
                foreach (var line in state.messages)
                    GUILayout.Label((line.mine ? "自己" : line.name) + "  " + line.text, body);
                GUILayout.EndScrollView();
                GUILayout.BeginHorizontal();
                message = GUILayout.TextField(message, 500, inputStyle, GUILayout.Height(44));
                if (GUILayout.Button("发送", button, GUILayout.Width(67), GUILayout.Height(44)) && message.Trim().Length != 0)
                {
                    Send("chat", message);
                    message = "";
                    chatScroll.y = float.MaxValue;
                }
                GUILayout.EndHorizontal();
            }
            GUILayout.EndVertical();
        }

        private void DrawSettings()
        {
            GUILayout.BeginHorizontal();
            GUILayout.Label("你的昵称", body, GUILayout.Width(125));
            nickname = GUILayout.TextField(nickname, 32, inputStyle, GUILayout.Height(39));
            GUILayout.EndHorizontal();
            DeviceRow("麦克风", state.mics, state.micId, "micDevice");
            DeviceRow("耳机／扬声器", state.speakers, state.speakerId, "speakerDevice");
            DeviceRow("摄像头", state.cameras, state.cameraId, "cameraDevice");
            GUILayout.BeginHorizontal();
            GUILayout.Label("游戏声音", body, GUILayout.Width(125));
            if (requestedVolume >= 0 && (Mathf.Abs(state.volume - requestedVolume) < .012f ||
                    Time.unscaledTime > volumeSentAt + 1)) requestedVolume = -1;
            float shown = requestedVolume < 0 ? Mathf.Clamp01(state.volume) : requestedVolume;
            float requested = GUILayout.HorizontalSlider(shown, 0, 1, slider, thumb, GUILayout.Height(30));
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
            GUILayout.Label(Mathf.RoundToInt(shown * 100) + "%", body, GUILayout.Width(64));
            GUILayout.EndHorizontal();
            SettingSwitch("显示播放帧率", state.showFps, "fps");
            SettingSwitch("镜像本地摄像头", state.mirror, "mirror");
            SettingSwitch("录制包含游戏声音", state.recordSound, "recordSound");
            GUILayout.Label(state.recordingFolder.Length == 0 ? "录制目录：Windows 视频" : state.recordingFolder, body);
            GUILayout.BeginHorizontal();
            if (GUILayout.Button("更改目录", textButton, GUILayout.Width(86), GUILayout.Height(36))) Send("folder");
            if (state.recorded.Length > 0 && GUILayout.Button("打开录像目录", textButton, GUILayout.Width(115), GUILayout.Height(36))) Send("recordFolder");
            GUILayout.EndHorizontal();
            GUILayout.BeginHorizontal();
            GUILayout.Label(state.version, body);
            if (GUILayout.Button("检查更新", textButton, GUILayout.Width(94), GUILayout.Height(38))) Send("update");
            GUILayout.EndHorizontal();
            if (updateNotice.Length != 0) GUILayout.Label(updateNotice, body);
        }

        private void CloseSettings()
        {
            Send("name", nickname);
            settings = false;
            deviceMenu = "";
        }

        private void SettingSwitch(string caption, bool on, string action)
        {
            GUILayout.BeginHorizontal();
            GUILayout.Label(caption, body);
            GUILayout.FlexibleSpace();
            if (GUILayout.Button(on ? "● 开" : "○ 关", on ? primaryButton : textButton,
                GUILayout.Width(68), GUILayout.Height(34))) Send(action);
            GUILayout.EndHorizontal();
        }

        private void DeviceRow(string caption, Device[] devices, string current, string action)
        {
            int index = Array.FindIndex(devices, item => item.id == current);
            GUILayout.BeginHorizontal();
            GUILayout.Label(caption, body, GUILayout.Width(125));
            string name = index < 0 ? "系统默认" : devices[index].name;
            if (GUILayout.Button(name + (deviceMenu == action ? "  ▴" : "  ▾"), textButton, GUILayout.Height(40)))
            {
                deviceMenu = deviceMenu == action ? "" : action;
            }
            GUILayout.EndHorizontal();
            if (deviceMenu != action) return;
            if (GUILayout.Button("系统默认", textButton, GUILayout.Height(36)))
            {
                Send(action, "");
                deviceMenu = "";
            }
            foreach (var device in devices)
                if (GUILayout.Button(device.name, device.id == current ? primaryButton : textButton, GUILayout.Height(36)))
                {
                    Send(action, device.id);
                    deviceMenu = "";
                }
        }

        private void InitStyles()
        {
            if (heading != null) return;
            var gold = new Color(1f, .81f, .51f);
            panelFont = Font.CreateDynamicFontFromOSFont(new[] { "Microsoft YaHei", "Segoe UI" }, 20);
            heading = new GUIStyle(GUI.skin.label) { font = panelFont, fontSize = 29, fontStyle = FontStyle.Bold };
            heading.normal.textColor = gold;
            control = PanelArt.Plate(new Color(.34f, .23f, .14f), new Color(.12f, .075f, .05f), false, 7);
            hover = PanelArt.Plate(new Color(.47f, .33f, .19f), new Color(.19f, .11f, .06f), true, 7);
            primary = PanelArt.Plate(new Color(.49f, .32f, .15f), new Color(.22f, .12f, .06f), false, 8);
            primaryHover = PanelArt.Plate(new Color(.60f, .41f, .21f), new Color(.30f, .17f, .08f), true, 8);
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
            primaryButton = new GUIStyle(button);
            primaryButton.normal.background = primary;
            primaryButton.active.background = primary;
            primaryButton.hover.background = primaryHover;
            primaryButton.focused.background = primaryHover;
            body = new GUIStyle(GUI.skin.label) { font = panelFont, fontSize = 16, wordWrap = true };
            body.normal.textColor = new Color(.93f, .85f, .73f);
            field = PanelArt.Plate(new Color(.18f, .12f, .08f), new Color(.075f, .047f, .032f), false, 5);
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
            knob = Solid(new Color(.82f, .57f, .27f));
            slider = new GUIStyle { fixedHeight = 5 };
            slider.normal.background = rail;
            thumb = new GUIStyle { fixedWidth = 16, fixedHeight = 20 };
            thumb.normal.background = knob;
            thumb.hover.background = knob;
            thumb.active.background = knob;
            panelBackground = PanelArt.Plate(new Color(.24f, .15f, .10f), new Color(.10f, .063f, .044f), false, 13);
            backdrop = Solid(new Color(.035f, .023f, .018f, .55f));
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
            hostPending = false;
            hostLaunchFrame = -1;
            state = new State();
        }

        private void OnDestroy()
        {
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
            foreach (var texture in new[] { panelBackground, backdrop, control, hover, primary, primaryHover, field, rail, knob })
                if (texture != null) Destroy(texture);
            if (panelFont != null) Destroy(panelFont);
        }
    }
}
