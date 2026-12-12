using System;
using System.Globalization;
using UnityEngine;
using Device = BazaarSpectate.SpectateDevice;

namespace BazaarSpectate
{
    public sealed partial class SpectatePlugin
    {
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
                if (state.shareFrameRates.Length > 0)
                    PickerRow("共享帧率", state.shareFrameRates, state.sharingFrameRate,
                              "sharingFrameRate", false);
                if (state.shareBitrates.Length > 0)
                    PickerRow("下次 2K 码率上限", state.shareBitrates, state.sharingBitrate,
                              "sharingBitrate", false);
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
            if (state.updateAvailable && GUILayout.Button("后台静默下载", primaryButton, GUILayout.Width(132), GUILayout.Height(38)))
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
    }
}
