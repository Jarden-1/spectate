using BepInEx;
using System;
using System.Collections;
using System.Diagnostics;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Text.RegularExpressions;
using System.Threading;
using UnityEngine;
using UnityEngine.Networking;

namespace BazzarSpectate
{
    [BepInPlugin("spectate.bazzar.ingame", "Bazzar spectate", "0.2.0")]
    public sealed class SpectatePlugin : BaseUnityPlugin
    {
        private const string DefaultApi = "https://api.zhanghaoyang.cn/spectate";
        private static readonly Regex RoomCode = new Regex("^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$");
        private static readonly Regex MediaLink = new Regex(@"^rats://r/[A-Za-z0-9_-]{22}\?via=[A-Za-z0-9.-]+:[0-9]{1,5}$");
        private string api;
        private string bridgePath;
        private string roomCode = "";
        private string ownerToken = "";
        private string input = "";
        private string status = "";
        private bool open;
        private bool busy;
        private bool reportedVideo;
        private Process bridge;
        private FrameReader frames;
        private Process previewBridge;
        private FrameReader preview;
        private string activeLink;
        private float previewDeadline;
        private int previewFrames;
        private float nextPreviewReport;
        private float gameSampleStart;
        private int gameSampleFrames;
        private string gameSampleMode;
        private string previewStatus = "";
        private GameMenu menu;
        private GUIStyle heading;
        private GUIStyle button;
        private GUIStyle primaryButton;
        private GUIStyle panel;
        private GUIStyle body;
        private GUIStyle roomNumber;
        private GUIStyle inputStyle;
        private Font panelFont;
        private Texture2D panelBackground;
        private Texture2D backdrop;
        private Texture2D control;
        private Texture2D hover;
        private Texture2D primary;
        private Texture2D primaryHover;
        private Texture2D field;

        [Serializable]
        private sealed class Room
        {
            public string code = "";
            public string link = "";
            public string ownerToken = "";
        }

        private void Awake()
        {
            api = Config.Bind("Room", "Api", DefaultApi).Value.TrimEnd('/');
            bridgePath = Path.Combine(Path.GetDirectoryName(Info.Location), "media", "spectate-game-bridge.exe");
            menu = new GameMenu(OpenSpectate);
            try
            {
                if (menu.Install()) Logger.LogInfo("Spectate entry registered with the game menu.");
                else Logger.LogWarning("This build of the game does not expose the supported navigation menu.");
            }
            catch (Exception error)
            {
                menu.Dispose();
                menu = null;
                Logger.LogWarning("Could not attach the spectate menu: " + error.Message);
            }
        }

        private void OpenSpectate()
        {
            string directory = Path.Combine(Path.GetDirectoryName(Info.Location), "companion");
            string executable = Path.Combine(directory, "ratcast.exe");
            if (!File.Exists(executable))
            {
                open = true;
                return;
            }
            try
            {
                using (var game = Process.GetCurrentProcess())
                {
                    var launch = new ProcessStartInfo(executable,
                        "--profile game --game-window " + game.MainWindowHandle.ToInt64())
                    {
                        WorkingDirectory = directory,
                        UseShellExecute = false
                    };
                    launch.EnvironmentVariables["SPECTATE_ROOM_API"] = api;
                    launch.EnvironmentVariables["QT_QPA_PLATFORM"] = "windows";
                    launch.EnvironmentVariables.Remove("QT_PLUGIN_PATH");
                    launch.EnvironmentVariables.Remove("QT_QPA_PLATFORM_PLUGIN_PATH");
                    using (Process.Start(launch)) { }
                    Logger.LogInfo("Opened the Spectate room controls.");
                }
            }
            catch (Exception error)
            {
                Logger.LogWarning("Could not open the Spectate room controls: " + error.Message);
                open = true;
            }
        }

        private void Update()
        {
            if (open && !GameMenu.AtMainMenu()) open = false;
            if (!open && previewBridge != null) StopPreview();
            RecordGameFrame();
            if (bridge == null) return;
            if (bridge.HasExited)
            {
                string detail = mediaStatus;
                ResetMedia();
                if (ownerToken.Length != 0) StartCoroutine(CloseRoom());
                if (detail.StartsWith("ERROR ")) Logger.LogWarning(detail);
                status = detail.StartsWith("ERROR ") ? "观战启动失败，请查看日志" : "观战连接已结束";
                return;
            }
            if (frames != null && frames.Update())
            {
                status = frames.Texture == null ? "正在等待房主画面…" : "";
                if (!reportedVideo && frames.Texture != null)
                    Logger.LogInfo($"Viewer received first frame ({frames.Texture.width}×{frames.Texture.height}).");
                else if (reportedVideo && frames.Texture == null)
                    Logger.LogInfo("Viewer video ended.");
                reportedVideo = frames.Texture != null;
            }
            if (previewBridge != null && preview.Update() && preview.Texture != null)
            {
                if (previewFrames++ == 0)
                {
                    Logger.LogInfo($"Local live preview started ({preview.Texture.width}×{preview.Texture.height}).");
                    nextPreviewReport = Time.unscaledTime + 5;
                }
                previewDeadline = Time.unscaledTime + 15;
                previewStatus = "";
            }
            else if (previewBridge != null && (previewBridge.HasExited || Time.unscaledTime >= previewDeadline))
            {
                StopPreview();
                previewStatus = "预览已断开，可重新开启";
                Logger.LogWarning("Local live preview disconnected or stopped receiving frames.");
            }
            if (preview?.Texture != null && Time.unscaledTime >= nextPreviewReport)
            {
                nextPreviewReport = Time.unscaledTime + 5;
                string view = open ? "panel open" : "panel closed";
                Logger.LogInfo($"Local preview ({view}): {preview.BridgeFramesPerSecond:F1} FPS from bridge, " +
                               $"{preview.FramesPerSecond:F1} FPS applied to texture.");
            }
        }

        private void RecordGameFrame()
        {
            string mode = ownerToken.Length == 0 || bridge == null ? "sharing off"
                : previewBridge != null ? "sharing with preview" : "sharing only";
            float now = Time.unscaledTime;
            if (gameSampleMode != mode || !Application.isFocused)
            {
                gameSampleMode = mode;
                gameSampleStart = now;
                gameSampleFrames = 0;
                return;
            }
            gameSampleFrames++;
            float elapsed = now - gameSampleStart;
            if (elapsed < 5f) return;
            Logger.LogInfo($"Game update rate ({mode}): {gameSampleFrames / elapsed:F1} FPS.");
            gameSampleStart = now;
            gameSampleFrames = 0;
        }

        private void OnGUI()
        {
            if (!open || !GameMenu.AtMainMenu()) return;
            InitStyles();
            if (Event.current.type == EventType.KeyDown && Event.current.keyCode == KeyCode.Escape)
            {
                open = false;
                Event.current.Use();
                return;
            }

            Texture2D picture = frames?.Texture ?? preview?.Texture;
            bool playing = picture != null;
            bool hosting = bridge != null && ownerToken.Length != 0;
            float scale = Mathf.Clamp(Screen.height / 1080f, .7f, 1.6f);
            float screenWidth = Screen.width / scale;
            float screenHeight = Screen.height / scale;
            float width = Mathf.Min(screenWidth - 48, playing ? 1040 : 520);
            float chromeHeight = hosting ? 182 : 108;
            float height = Mathf.Min(screenHeight - 64, playing
                ? (width - 48) * picture.height / picture.width + chromeHeight
                : hosting ? 182 : busy ? 122 : bridge != null ? 132 : 237);
            var area = new Rect((screenWidth - width) / 2, (screenHeight - height) / 2, width, height);
            Matrix4x4 previous = GUI.matrix;
            GUI.matrix = Matrix4x4.Scale(new Vector3(scale, scale, 1));
            GUI.DrawTexture(new Rect(0, 0, screenWidth, screenHeight), backdrop);
            GUI.Box(area, GUIContent.none, panel);
            GUILayout.BeginArea(new Rect(area.x + 24, area.y + 18, area.width - 48, area.height - 36));
            GUILayout.BeginHorizontal();
            GUILayout.Label("观战", heading);
            GUILayout.FlexibleSpace();
            if (GUILayout.Button("关闭", button, GUILayout.Width(75))) open = false;
            GUILayout.EndHorizontal();
            GUILayout.Space(15);

            if (bridge == null && !busy)
            {
                GUILayout.BeginHorizontal();
                GUILayout.Label("共享当前游戏", body);
                if (GUILayout.Button("创建房间", primaryButton, GUILayout.Width(134), GUILayout.Height(40)))
                    StartCoroutine(OpenRoom(true));
                GUILayout.EndHorizontal();
                GUILayout.Space(16);
                GUILayout.Label("朋友的房间号", body);
                GUILayout.BeginHorizontal();
                input = GUILayout.TextField(input, 8, inputStyle, GUILayout.Height(36));
                if (GUILayout.Button("加入房间", primaryButton, GUILayout.Width(134), GUILayout.Height(40)))
                    StartCoroutine(OpenRoom(false));
                GUILayout.EndHorizontal();
            }
            else if (bridge != null)
            {
                GUILayout.BeginHorizontal();
                GUILayout.Label(roomCode, roomNumber);
                if (GUILayout.Button("复制房间号", button, GUILayout.Width(130)))
                    GUIUtility.systemCopyBuffer = roomCode;
                GUILayout.FlexibleSpace();
                if (!hosting && playing)
                    GUILayout.Label($"{frames.FramesPerSecond:F0} FPS", body);
                if (GUILayout.Button(ownerToken.Length != 0 ? "停止共享" : "离开", button, GUILayout.Width(100)))
                {
                    ResetMedia();
                    StartCoroutine(CloseRoom());
                    status = "";
                }
                GUILayout.EndHorizontal();
            }
            if (hosting)
            {
                GUILayout.Space(8);
                GUILayout.BeginHorizontal();
                bool previewing = previewBridge != null;
                if (preview?.Texture != null)
                    GUILayout.Label($"{preview.FramesPerSecond:F0} FPS · {preview.Texture.width} × {preview.Texture.height}", body);
                else
                    GUILayout.Label(previewStatus.Length == 0 ? status : previewStatus, body);
                GUILayout.FlexibleSpace();
                bool previousEnabled = GUI.enabled;
                GUI.enabled = previousEnabled && reportedVideo && bridge != null;
                if (GUILayout.Button(previewing ? "停止预览" : "实时预览", button,
                    GUILayout.Width(120), GUILayout.Height(33)))
                {
                    if (previewing) StopPreview();
                    else StartPreview();
                }
                GUI.enabled = previousEnabled;
                GUILayout.EndHorizontal();
            }
            else if (status.Length != 0) GUILayout.Label(status, body);
            if (playing)
            {
                GUILayout.Space(6);
                float videoHeight = Mathf.Max(1, area.height - chromeHeight);
                Rect video = GUILayoutUtility.GetRect(area.width - 48, videoHeight);
                float fit = Mathf.Min(video.width / picture.width, video.height / picture.height);
                float w = picture.width * fit;
                float h = picture.height * fit;
                GUI.DrawTextureWithTexCoords(new Rect(video.x + (video.width - w) / 2, video.y, w, h),
                                              picture, new Rect(0, 1, 1, -1), false);
            }
            GUILayout.EndArea();
            GUI.matrix = previous;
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
            primaryButton = new GUIStyle(button);
            primaryButton.normal.background = primary;
            primaryButton.active.background = primary;
            primaryButton.hover.background = primaryHover;
            primaryButton.focused.background = primaryHover;
            body = new GUIStyle(GUI.skin.label) { font = panelFont, fontSize = 16, wordWrap = true };
            body.normal.textColor = new Color(.93f, .85f, .73f);
            roomNumber = new GUIStyle(body) { fontSize = 23, fontStyle = FontStyle.Bold };
            roomNumber.normal.textColor = gold;
            field = PanelArt.Plate(new Color(.18f, .12f, .08f), new Color(.075f, .047f, .032f), false, 5);
            inputStyle = new GUIStyle(GUI.skin.textField)
                { font = panelFont, fontSize = 18, alignment = TextAnchor.MiddleLeft, border = new RectOffset(10, 10, 10, 10),
                  padding = new RectOffset(14, 10, 5, 5) };
            inputStyle.normal.background = field;
            inputStyle.focused.background = field;
            inputStyle.normal.textColor = gold;
            inputStyle.focused.textColor = gold;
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

        private IEnumerator OpenRoom(bool host)
        {
            string code = input.Trim().ToUpperInvariant();
            if (!host && !RoomCode.IsMatch(code)) { status = "请输入八位房间号"; yield break; }
            if (!File.Exists(bridgePath)) { status = "缺少观战媒体组件"; yield break; }
            busy = true;
            status = host ? "正在创建房间…" : "正在加入房间…";
            using (var request = new UnityWebRequest(api + "/rooms" + (host ? "" : "/" + code), host ? "POST" : "GET"))
            {
                request.downloadHandler = new DownloadHandlerBuffer();
                request.timeout = 10;
                yield return request.SendWebRequest();
                if (request.result != UnityWebRequest.Result.Success)
                {
                    status = request.responseCode == 404 ? "房间不存在或已关闭" : "暂时无法连接房间服务";
                    busy = false;
                    yield break;
                }
                Room room = null;
                try { room = JsonUtility.FromJson<Room>(request.downloadHandler.text); }
                catch (ArgumentException) { }
                roomCode = host ? (room == null ? "" : room.code ?? "") : code;
                ownerToken = host && room != null ? room.ownerToken ?? "" : "";
                if (room == null || !RoomCode.IsMatch(roomCode) || !MediaLink.IsMatch(room.link ?? ""))
                {
                    status = "房间服务返回了无效的房间";
                    yield return CloseRoom();
                    yield break;
                }
                if (!StartMedia(room.link, host))
                {
                    yield return CloseRoom();
                    yield break;
                }
                Logger.LogInfo(host ? "Created room and starting game capture." : "Joined room and waiting for video.");
            }
            busy = false;
        }

        private bool StartMedia(string link, bool host)
        {
            try
            {
                var key = Guid.NewGuid().ToString("N");
                bridge = StartBridge(link, host, key);
                activeLink = link;
                mediaStatus = "";
                bridge.OutputDataReceived += (_, line) =>
                {
                    if (line.Data == "READY" || (line.Data != null && line.Data.StartsWith("ERROR ")))
                        mediaStatus = line.Data;
                };
                bridge.BeginOutputReadLine();
                frames = host ? null : new FrameReader(key);
                status = host ? "正在采集游戏窗口…" : "正在等待房主画面…";
                return true;
            }
            catch (Exception error)
            {
                Logger.LogWarning(error.Message);
                ResetMedia();
                status = "无法启动观战媒体组件";
                return false;
            }
        }

        private Process StartBridge(string link, bool host, string key)
        {
            using (var game = Process.GetCurrentProcess())
            {
                var child = Process.Start(new ProcessStartInfo
                {
                    FileName = bridgePath,
                    WorkingDirectory = Path.GetDirectoryName(bridgePath),
                    Arguments = (host ? "host " : "viewer ") + "\"" + link + "\" " +
                                game.Id + " " + game.MainWindowHandle.ToInt64() + " " + key,
                    CreateNoWindow = true,
                    UseShellExecute = false,
                    RedirectStandardOutput = true
                });
                return child ?? throw new InvalidOperationException("Bridge was not started.");
            }
        }

        private void StartPreview()
        {
            StopPreview();
            try
            {
                var key = Guid.NewGuid().ToString("N");
                preview = new FrameReader(key);
                previewBridge = StartBridge(activeLink, false, key);
                previewBridge.BeginOutputReadLine();
                previewDeadline = Time.unscaledTime + 15;
                previewStatus = "正在连接预览…";
            }
            catch (Exception error)
            {
                StopPreview();
                previewStatus = "无法启动实时预览";
                Logger.LogWarning(error.Message);
            }
        }

        private void StopPreview()
        {
            if (previewBridge != null)
                Logger.LogInfo($"Local live preview stopped after receiving {previewFrames} frames.");
            StopProcess(ref previewBridge);
            if (preview != null) { preview.Dispose(); preview = null; }
            previewFrames = 0;
            previewStatus = "";
        }

        private volatile string mediaStatus = "";

        private void LateUpdate()
        {
            if (bridge != null && frames == null && mediaStatus == "READY" && !reportedVideo)
            {
                reportedVideo = true;
                status = "正在共享当前游戏窗口";
                Logger.LogInfo("Host game capture and publishing started.");
            }
        }

        private IEnumerator CloseRoom()
        {
            string code = roomCode;
            string token = ownerToken;
            roomCode = ownerToken = "";
            busy = token.Length != 0;
            if (busy)
            {
                using (var request = UnityWebRequest.Delete(api + "/rooms/" + code))
                {
                    request.timeout = 5;
                    request.SetRequestHeader("Authorization", "Bearer " + token);
                    yield return request.SendWebRequest();
                    if (request.result == UnityWebRequest.Result.Success) Logger.LogInfo("Room closed.");
                    else Logger.LogWarning($"Room close request failed (HTTP {request.responseCode}).");
                }
            }
            busy = false;
        }

        private void ResetMedia()
        {
            StopPreview();
            reportedVideo = false;
            activeLink = null;
            if (frames != null) { frames.Dispose(); frames = null; }
            StopProcess(ref bridge);
        }

        private static void StopProcess(ref Process process)
        {
            if (process == null) return;
            try { if (!process.HasExited) process.Kill(); }
            catch (InvalidOperationException) { }
            process.Dispose();
            process = null;
        }

        private void OnDestroy()
        {
            ResetMedia();
            if (menu != null) menu.Dispose();
            if (panelBackground != null) Destroy(panelBackground);
            if (backdrop != null) Destroy(backdrop);
            if (control != null) Destroy(control);
            if (hover != null) Destroy(hover);
            if (primary != null) Destroy(primary);
            if (primaryHover != null) Destroy(primaryHover);
            if (field != null) Destroy(field);
            if (panelFont != null) Destroy(panelFont);
        }
    }

    internal sealed class FrameReader : IDisposable
    {
        private readonly string key;
        private MemoryMappedFile map;
        private MemoryMappedViewAccessor view;
        private Mutex mutex;
        private byte[] pixels;
        private uint sequence;
        private float nextAttach;
        private float sampleStart = Time.unscaledTime;
        private int sampleFrames;
        private uint sampleBridgeFrames;
        public Texture2D Texture { get; private set; }
        public float FramesPerSecond { get; private set; }
        public float BridgeFramesPerSecond { get; private set; }

        public FrameReader(string key) { this.key = key; }

        public bool Update()
        {
            float now = Time.unscaledTime;
            float elapsed = now - sampleStart;
            if (elapsed >= 1f)
            {
                FramesPerSecond = sampleFrames / elapsed;
                BridgeFramesPerSecond = sampleBridgeFrames / elapsed;
                sampleFrames = 0;
                sampleBridgeFrames = 0;
                sampleStart = now;
            }
            if (view == null)
            {
                if (Time.unscaledTime < nextAttach) return false;
                nextAttach = Time.unscaledTime + .25f;
                try
                {
                    mutex = Mutex.OpenExisting(@"Local\BazzarSpectate-lock-" + key);
                    map = MemoryMappedFile.OpenExisting(@"Local\BazzarSpectate-" + key, MemoryMappedFileRights.Read);
                    view = map.CreateViewAccessor(0, 0, MemoryMappedFileAccess.Read);
                }
                catch (WaitHandleCannotBeOpenedException) { Dispose(); return false; }
                catch (FileNotFoundException) { Dispose(); return false; }
            }
            bool locked;
            try { locked = mutex.WaitOne(0); }
            catch (AbandonedMutexException) { locked = true; }
            if (!locked) return false;
            int width;
            int height;
            try
            {
                uint latest = view.ReadUInt32(0);
                if (latest == sequence) return false;
                width = view.ReadInt32(4);
                height = view.ReadInt32(8);
                if (width == 0 && height == 0)
                {
                    sequence = latest;
                    if (Texture != null) UnityEngine.Object.Destroy(Texture);
                    Texture = null;
                    return true;
                }
                if (width <= 0 || width > 2560 || height <= 0 || height > 1440) return false;
                int bytes = width * height * 4;
                if (pixels == null || pixels.Length != bytes) pixels = new byte[bytes];
                if (view.ReadArray(16, pixels, 0, bytes) != bytes) return false;
                sampleBridgeFrames += unchecked(latest - sequence);
                sequence = latest;
            }
            finally { mutex.ReleaseMutex(); }
            if (Texture == null || Texture.width != width || Texture.height != height)
            {
                if (Texture != null) UnityEngine.Object.Destroy(Texture);
                Texture = new Texture2D(width, height, TextureFormat.RGBA32, false);
            }
            Texture.LoadRawTextureData(pixels);
            Texture.Apply(false);
            sampleFrames++;
            return true;
        }

        public void Dispose()
        {
            if (Texture != null) UnityEngine.Object.Destroy(Texture);
            Texture = null;
            if (view != null) view.Dispose();
            if (map != null) map.Dispose();
            if (mutex != null) mutex.Dispose();
            view = null;
            map = null;
            mutex = null;
        }
    }
}
