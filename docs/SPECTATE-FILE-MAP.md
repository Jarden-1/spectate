# Bazaar Spectate 文件清册

以 2026 年 12 月 5 日审查的 `05469d5` 为基准。正文逐项说明 Git 跟踪的 692 个路径，子模块本体列为一个指针。
目录说明可以先看概览，具体修改入口请在各节按文件名查找。

## 当前代码按职责定位

| 查找内容 | 入口和目录 |
| --- | --- |
| 桌面客户端 | [Main.qml](../app/qml/Main.qml) 装配 [桌面组件](../app/qml/desktop)。 |
| 游戏内观战 | [SpectateRoom.qml](../app/qml/SpectateRoom.qml) 装配 [房间会话与成员](../app/qml/spectate/room)、[聊天](../app/qml/spectate/chat)、[批注与卡牌](../app/qml/spectate/annotations)、[浮层窗口](../app/qml/spectate/overlays)、[设置与维护](../app/qml/spectate/settings)和[共用控件](../app/qml/spectate/controls)。 |
| Qt 通话 | [CallController](../app/call/call_controller.cpp) 持有通话状态，[媒体](../app/call/media)聚合设备、共享、录制、音量和统计，[聊天](../app/call/chat)聚合消息、附件和 Qt 模型。 |
| 客户端通话与联系人 | [通话与播放](../client/src/call)和[联系人、群组与设备配对](../client/src/people)分别保存各自的实现。 |
| 媒体会话 | [会话与流状态](../libratcast/src/session/media)聚合解析、接收、转发、密封、播放同步、聊天和在线状态。 |
| Unity 回退界面 | [插件入口](../game/mod/SpectatePlugin.cs)和 [Unity 菜单及回退界面](../game/mod/ui) 同属插件构建。 |
| 回归测试 | [Qt Quick](../app/tests/qml)、[Qt 通话控制器](../app/call/tests/controller)、[客户端通话](../client/tests/call)和[媒体会话](../libratcast/tests/media_session)。跨端 JSON 夹具仍从 [app/tests](../app/tests) 读取。 |

## dev.31 观战模块调整

| 路径 | 职责 |
| --- | --- |
| `app/src/spectate_window.{h,cpp}` | Windows 伴随进程与本机观战入口，负责游戏窗口跟随、浮层、光标、输入和保护截图。 |
| `app/call/spectate_call.cpp`、`app/call/media/call_recording.cpp` | 观战房间和共享动作、更新与批注时间，以及通话和游戏录制入口。 |
| `app/qml/spectate/room/SpectateRoomSession.qml` | 房间续租和成员权限变更请求的生命周期。 |
| `app/qml/spectate/chat/SpectateChatBody.qml`、`SpectateSettingsPane.qml` | 房间聊天和共享的设置内容。 |
| `app/qml/spectate/controls/SpectatePlate.qml`、`SpectateActionButton.qml`、`SpectateSettingsPicker.qml` | 房间与设置共用的底板、操作按钮及选择器。 |
| `app/qml/spectate/annotations/SpectateLaserTrace.qml`、`SpectateMonsterBoard.qml`、`SpectateCardNote.qml` | 激光轨迹、怪物阵容和共用说明卡。 |
| `app/qml/spectate/annotations/SpectateCardSnapshot.js`、`game/mod/CardSnapshotWire.cs` | Qt 命令解析与 Unity 快照大小校验。 |
| `app/tests/spectate-wire.json`、`tst_spectate_wire.qml`、`game/tests/CardSnapshotWireTests.cs` | 跨端协议夹具和测试。 |
| `tools/release-spectate.ps1`、`tools/publish-spectate-site.py`、`tools/tests/test-spectate-install.ps1` | 完整打包发布、服务器校验安装文件，以及安装更新回归。 |
| `game/mod/FrameReader.cs`、`game/bridge/shared_frames.h` | 已随无调用者的旧帧传输路径移除。 |

## 基准目录概览

| 目录 | 条目数 | 主要职责 |
| --- | ---: | --- |
| `.` | 10 | 根目录和项目约定 |
| `.github` | 4 | 自动化、构建和发布工作流 |
| `game` | 14 | 游戏内插件、观战桥与 Windows 安装更新 |
| `app` | 154 | Qt 用户界面、渲染、伴随进程和平台入口 |
| `server` | 15 | 房间 HTTP 控制面、媒体服务器与部署配置 |
| `client` | 97 | 客户端媒体和会话应用层 |
| `engine` | 209 | 跨平台媒体采集、处理与编解码 |
| `libratcast` | 77 | 实时媒体传输、控制消息、同步与转发 |
| `website` | 41 | 观战下载静态页与上游官网 |
| `tools` | 23 | 开发构建、更新对象和媒体联调工具 |
| `bench` | 8 | 媒体、网络与核心性能基准 |
| `cmake` | 23 | 构建配置、依赖和平台打包规则 |
| `external` | 8 | 第三方源码与子模块 |
| `docs` | 9 | 设计、反馈记录和配图 |

`build/` 为本地编译目录，`out/` 为打包、测试和截图产物，`website/node_modules/` 为网页依赖，`.codex-attachments/` 为会话附件。以上路径属于工作区产生内容。

## 根目录和项目约定

| 文件 | 职责 |
| --- | --- |
| [.clang-format](../.clang-format) | C++ 和 Objective-C++ 格式规则 |
| [.gitignore](../.gitignore) | 忽略构建、打包和本机工作产物 |
| [.gitmodules](../.gitmodules) | 声明 librats 子模块及其来源 |
| [AGENTS.md](../AGENTS.md) | 项目反馈记录、分支与合并规则 |
| [CMakeLists.txt](../CMakeLists.txt) | 顶层构建入口，定义 C++20、模块顺序和构建开关 |
| [CMakePresets.json](../CMakePresets.json) | 定义各平台和验证构建预设 |
| [LICENSE](../LICENSE) | 项目 MIT 许可证 |
| [README.md](../README.md) | 项目入口及保留的上游说明 |
| [SPECTATE.md](../SPECTATE.md) | 游戏安装、测试更新、本地与云端联调手册 |
| [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md) | 第三方组件和素材的许可声明 |

## 自动化、构建和发布工作流

### `.github/scripts/`

| 文件 | 职责 |
| --- | --- |
| [allow-audio-capture.sh](../.github/scripts/allow-audio-capture.sh) | 为 CI 测试准备系统音频采集权限 |

### `.github/workflows/`

| 文件 | 职责 |
| --- | --- |
| [ci.yml](../.github/workflows/ci.yml) | 多系统编译、测试、格式和部分媒体回归 |
| [release.yml](../.github/workflows/release.yml) | 上游桌面、移动端打包与发行工作流 |
| [website.yml](../.github/workflows/website.yml) | 上游 React 站点的 CI 构建与 Pages 发布 |

## 游戏内插件、观战桥与 Windows 安装更新

### `game/bridge/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../game/bridge/CMakeLists.txt) | 定义 Windows 观战桥接器目标和依赖 |
| [main.cpp](../game/bridge/main.cpp) | 启动 Qt 伴随客户端，并提供原型 host/viewer 的采集与播放命令 |

### `game/installer/`

| 文件 | 职责 |
| --- | --- |
| [GameProcess.cs](../game/installer/GameProcess.cs) | 判断游戏仍在运行，供安装器和更新器共用 |
| [Installer.cs](../game/installer/Installer.cs) | 完整 ZIP 安装器，发现 Steam、安装加载器与写入插件 |
| [TestUpdater.cs](../game/installer/TestUpdater.cs) | 测试更新器，检查版本、拉取对象、验证哈希与替换目录 |

### `game/mod/`

| 文件 | 职责 |
| --- | --- |
| [GameMenu.cs](../game/mod/ui/GameMenu.cs) | 接入大巴扎主菜单观战按钮 |
| [NativeCardArt.cs](../game/mod/NativeCardArt.cs) | 在运行中的游戏导出牌面与原生装饰素材 |
| [PanelArt.cs](../game/mod/ui/PanelArt.cs) | 为 Unity 回退面板绘制材质、滑块和背景 |
| [SpectatePlugin.cs](../game/mod/SpectatePlugin.cs) | BepInEx 生命周期、伴随进程与卡牌快照 |
| [SpectatePluginGui.cs](../game/mod/ui/SpectatePluginGui.cs) | 同一插件的 Unity 回退界面和样式资源 |
| [TierTooltipText.cs](../game/mod/TierTooltipText.cs) | 合并不同品质的效果文本并找出真正变化的数值 |
| [VisibleCards.cs](../game/mod/VisibleCards.cs) | 读取屏幕上物品、技能、事件和怪物的说明、位置与品质 |

### `game/tests/`

| 文件 | 职责 |
| --- | --- |
| [TierTooltipTextTests.cs](../game/tests/TierTooltipTextTests.cs) | 验证品质文本和数值合并的 C# 用例 |

## Qt 用户界面、渲染、伴随进程和平台入口

### `app/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/CMakeLists.txt) | 定义 Qt 应用、QML 模块、资源与安装规则 |

### `app/android/`

| 文件 | 职责 |
| --- | --- |
| [AndroidManifest.xml](../app/android/AndroidManifest.xml) | Android 应用清单、权限和组件注册 |
| [release-aab.ps1](../app/android/release-aab.ps1) | Android App Bundle 发布构建脚本 |

### `app/android/res/values/`

| 文件 | 职责 |
| --- | --- |
| [styles.xml](../app/android/res/values/styles.xml) | Android 应用主题资源 |

### `app/call/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/call/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [attachments.cpp](../app/call/chat/attachments.cpp) | Qt 聊天附件的文件或图像处理 |
| [attachments.h](../app/call/chat/attachments.h) | Qt 聊天附件的文件或图像处理相关声明与类型 |
| [call_chat.cpp](../app/call/chat/call_chat.cpp) | Qt 通话的聊天和附件操作 |
| [call_sharing.cpp](../app/call/media/call_sharing.cpp) | Qt 桌面共享的选择、切换、预览和画质设置 |
| [call_controller.cpp](../app/call/call_controller.cpp) | 把通话、设备、录制、观战与状态暴露给 Qt 界面 |
| [call_devices.cpp](../app/call/media/call_devices.cpp) | 设备列表、权限处理、切换与重开 |
| [call_hearing.cpp](../app/call/media/call_hearing.cpp) | 成员音量、静音和相关偏好 |
| [call_pictures.h](../app/call/media/call_pictures.h) | 设备选择与 Qt 画面输出共用的私有视频接收适配 |
| [call_statistics.cpp](../app/call/media/call_statistics.cpp) | 媒体统计、监测与通话质量日志 |
| [call_controller.h](../app/call/call_controller.h) | 把通话、设备、录制、观战与状态暴露给 Qt 界面相关声明与类型 |
| [chat_model.cpp](../app/call/chat/chat_model.cpp) | Qt 聊天消息列表模型 |
| [chat_model.h](../app/call/chat/chat_model.h) | Qt 聊天消息列表模型相关声明与类型 |
| [members_model.cpp](../app/call/members_model.cpp) | Qt 房间成员列表模型 |
| [members_model.h](../app/call/members_model.h) | Qt 房间成员列表模型相关声明与类型 |
| [people_controller.cpp](../app/call/people_controller.cpp) | Qt 联系人、邀请和群组控制接口 |
| [people_controller.h](../app/call/people_controller.h) | Qt 联系人、邀请和群组控制接口相关声明与类型 |
| [qr_code.cpp](../app/call/qr_code.cpp) | Qt 二维码生成和显示辅助 |
| [qr_code.h](../app/call/qr_code.h) | Qt 二维码生成和显示辅助相关声明与类型 |

### `app/call/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/call/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [test_call_controller.cpp](../app/call/tests/controller/test_call_controller.cpp) | 测试把通话、设备、录制、观战与状态暴露给 Qt 界面 |
| [call_controller_fixture.h](../app/call/tests/controller/call_controller_fixture.h) | Qt 通话测试夹具及可控设备 |
| [test_call_controller_media.cpp](../app/call/tests/controller/test_call_controller_media.cpp) | Qt 通话媒体设备、共享与切换测试 |
| [test_call_controller_people.cpp](../app/call/tests/controller/test_call_controller_people.cpp) | 经本地会合服务验证联系人身份、好友和群组房间 |
| [test_chat_model.cpp](../app/call/tests/test_chat_model.cpp) | 测试Qt 聊天消息列表模型 |
| [test_members_model.cpp](../app/call/tests/test_members_model.cpp) | 测试Qt 房间成员列表模型 |

### `app/i18n/`

| 文件 | 职责 |
| --- | --- |
| [ratcast_ar.ts](../app/i18n/ratcast_ar.ts) | Qt 的阿拉伯语翻译目录 |
| [ratcast_de.ts](../app/i18n/ratcast_de.ts) | Qt 的德语翻译目录 |
| [ratcast_es.ts](../app/i18n/ratcast_es.ts) | Qt 的西班牙语翻译目录 |
| [ratcast_fr.ts](../app/i18n/ratcast_fr.ts) | Qt 的法语翻译目录 |
| [ratcast_hi.ts](../app/i18n/ratcast_hi.ts) | Qt 的印地语翻译目录 |
| [ratcast_ja.ts](../app/i18n/ratcast_ja.ts) | Qt 的日语翻译目录 |
| [ratcast_ko.ts](../app/i18n/ratcast_ko.ts) | Qt 的韩语翻译目录 |
| [ratcast_pt.ts](../app/i18n/ratcast_pt.ts) | Qt 的葡萄牙语翻译目录 |
| [ratcast_ru.ts](../app/i18n/ratcast_ru.ts) | Qt 的俄语翻译目录 |
| [ratcast_tr.ts](../app/i18n/ratcast_tr.ts) | Qt 的土耳其语翻译目录 |
| [ratcast_zh_CN.ts](../app/i18n/ratcast_zh_CN.ts) | Qt 的简体中文翻译目录 |

### `app/installer/`

| 文件 | 职责 |
| --- | --- |
| [windows.iss](../app/installer/windows.iss) | 上游桌面版 Windows Inno Setup 安装脚本 |

### `app/language/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/language/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [language.cpp](../app/language/language.cpp) | 应用语言选择和翻译加载 |
| [language.h](../app/language/language.h) | 应用语言选择和翻译加载相关声明与类型 |

### `app/language/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/language/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [test_language.cpp](../app/language/tests/test_language.cpp) | 测试应用语言选择和翻译加载 |

### `app/qml/`

| 文件 | 职责 |
| --- | --- |
| [AboutDialog.qml](../app/qml/AboutDialog.qml) | 关于、版本和组件信息界面 |
| [Avatar.qml](../app/qml/Avatar.qml) | 用户头像显示组件 |
| [ButtonMenu.qml](../app/qml/ButtonMenu.qml) | 按钮锚定的弹出菜单 |
| [ConfirmDialog.qml](../app/qml/ConfirmDialog.qml) | 通用操作确认对话框 |
| [FileView.qml](../app/qml/FileView.qml) | 聊天附件和文件下载界面 |
| [FriendsPanel.qml](../app/qml/FriendsPanel.qml) | 好友列表和操作面板 |
| [GroupsPanel.qml](../app/qml/GroupsPanel.qml) | 群组及群组操作面板 |
| [ImageViewer.qml](../app/qml/ImageViewer.qml) | 聊天图片的预览界面 |
| [Main.qml](../app/qml/Main.qml) | 通用桌面客户端的窗口和功能布局 |
| [DesktopIdentityDialogs.qml](../app/qml/desktop/DesktopIdentityDialogs.qml) | 通用桌面客户端的设备授权与来电弹窗 |
| [DesktopCallStage.qml](../app/qml/desktop/DesktopCallStage.qml) | 桌面通话舞台、摄像头挂接和共享预览 |
| [DesktopRoomSidebar.qml](../app/qml/desktop/DesktopRoomSidebar.qml) | 桌面邀请、成员列表和成员操作 |
| [DesktopCallControls.qml](../app/qml/desktop/DesktopCallControls.qml) · [DesktopFullscreenControls.qml](../app/qml/desktop/DesktopFullscreenControls.qml) | 普通通话和全屏控制栏 |
| [DesktopChatPane.qml](../app/qml/desktop/DesktopChatPane.qml) | 桌面聊天侧栏、附件草稿、已读状态和输入键盘交互 |
| [DesktopStartPage.qml](../app/qml/desktop/DesktopStartPage.qml) | 桌面首页的个人名称、房间码、近期房间与版本提示 |
| [DesktopScreenChooser.qml](../app/qml/desktop/DesktopScreenChooser.qml) | 桌面共享的屏幕预览、窗口选择和取消回执 |
| [DesktopQualityPane.qml](../app/qml/desktop/DesktopQualityPane.qml) | 通话质量、诊断数据和打开日志入口 |
| [DesktopNotices.qml](../app/qml/desktop/DesktopNotices.qml) | 共用顶部堆叠位置的共享、好友和录制提示 |
| [DesktopGlyph.qml](../app/qml/desktop/DesktopGlyph.qml) · [DesktopStatusDot.qml](../app/qml/desktop/DesktopStatusDot.qml) | 桌面区域共用的图标与状态圆点 |
| [MessageView.qml](../app/qml/MessageView.qml) | 聊天消息表现和列表交互 |
| [PeoplePanel.qml](../app/qml/PeoplePanel.qml) | 人员、联系人和相关入口面板 |
| [RatLogo.qml](../app/qml/RatLogo.qml) | 应用标志的 QML 绘制 |
| [SettingsDialog.qml](../app/qml/SettingsDialog.qml) | 上游通用客户端设置对话框 |
| [SpectateMarkLayer.qml](../app/qml/spectate/annotations/SpectateMarkLayer.qml) | 视频坐标上的激光绘制、怪物阵容与悬停说明 |
| [SpectateMarks.qml](../app/qml/spectate/annotations/SpectateMarks.qml) | 互动标记请求、长轮询、过期过滤和可见卡快照 |
| [SpectateRoom.qml](../app/qml/SpectateRoom.qml) | 游戏内房间、工具栏、聊天、设置和观众窗口的装配入口 |
| [SpectateRoomMaintenance.qml](../app/qml/spectate/settings/SpectateRoomMaintenance.qml) | 游戏内检查更新、版本提醒、更新进度和卸载状态 |
| [SpectateRoomEntry.qml](../app/qml/spectate/room/SpectateRoomEntry.qml) | 昵称、房号、人数上限和创建／加入房间表单 |
| [SpectateNicknameValidation.qml](../app/qml/spectate/room/SpectateNicknameValidation.qml) | 个人昵称草稿防抖、成员入口优先级及回包校验 |
| [SpectateAnnotationSurface.qml](../app/qml/spectate/annotations/SpectateAnnotationSurface.qml) | 房主原生批注窗口与轨迹可见性 |
| [SpectateRoomActions.qml](../app/qml/spectate/room/SpectateRoomActions.qml) | 游戏内工具栏的通话、共享音频与录制操作 |
| [SpectateToolbarHint.qml](../app/qml/spectate/overlays/SpectateToolbarHint.qml) | 工具栏悬停延时与提示窗口 |
| [SpectateRoomToast.qml](../app/qml/spectate/overlays/SpectateRoomToast.qml) | 复制反馈与房间消息提示窗口 |
| [SpectateMemberRoster.qml](../app/qml/spectate/room/SpectateMemberRoster.qml) · [SpectateRoomLimitPicker.qml](../app/qml/spectate/room/SpectateRoomLimitPicker.qml) | 游戏内成员操作面板及可复用的房间人数选择 |
| [SpectateAuxiliarySettings.qml](../app/qml/spectate/settings/SpectateAuxiliarySettings.qml) | 游戏内昵称、更新和卸载确认界面 |
| [SpectateGameBridge.qml](../app/qml/spectate/room/SpectateGameBridge.qml) | 游戏通信命令顺序分发与完整快照发布 |
| [SpectateViewerWindow.qml](../app/qml/spectate/overlays/SpectateViewerWindow.qml) | 观众视频、媒体帧时钟、观众批注与关闭委托 |
| [SpectateChatWindow.qml](../app/qml/spectate/chat/SpectateChatWindow.qml) | 游戏内完整聊天窗、关闭行为和消息定位入口 |
| [SpectateQuickChat.qml](../app/qml/spectate/chat/SpectateQuickChat.qml) | 游戏内快捷聊天浮窗、消息预览、拖动和收起行为 |
| [SpectateSpeakerDock.qml](../app/qml/spectate/overlays/SpectateSpeakerDock.qml) | 通话浮层、发言者列表、摄像头显示与选中状态 |
| [SpectatePanelGrip.qml](../app/qml/spectate/controls/SpectatePanelGrip.qml) | 通话和快捷聊天浮层共用的拖动手柄 |
| [SpectateRoomIcon.qml](../app/qml/spectate/controls/SpectateRoomIcon.qml) | 房间工具栏和通话浮层共用的图标按钮 |
| [UpdatePanel.qml](../app/qml/UpdatePanel.qml) | 上游通用客户端更新提示界面 |
| [logo.js](../app/qml/logo.js) | 应用标志的路径数据 |
| [trace_logo.py](../app/qml/trace_logo.py) | 生成标志路径的素材辅助脚本 |

### `app/qml/art/`

| 文件 | 职责 |
| --- | --- |
| [hover-metal.png](../app/qml/art/hover-metal.png) | 游戏按钮悬停使用的金属细纹理 |

### `app/qml/icons/`

| 文件 | 职责 |
| --- | --- |
| [LICENSE](../app/qml/icons/LICENSE) | 图标集合的第三方许可 |
| [activity.svg](../app/qml/icons/activity.svg) | 活动或性能图标 |
| [app-window.svg](../app/qml/icons/app-window.svg) | 应用窗口图标 |
| [audio-lines.svg](../app/qml/icons/audio-lines.svg) | 音频波形图标 |
| [bug.svg](../app/qml/icons/bug.svg) | 问题反馈图标 |
| [check.svg](../app/qml/icons/check.svg) | 确认或完成图标 |
| [chevron.svg](../app/qml/icons/chevron.svg) | 展开与返回箭头图标 |
| [circle-dot.svg](../app/qml/icons/circle-dot.svg) | 录制图标 |
| [copy.svg](../app/qml/icons/copy.svg) | 复制内容图标 |
| [download.svg](../app/qml/icons/download.svg) | 下载图标 |
| [ellipsis.svg](../app/qml/icons/ellipsis.svg) | 更多操作图标 |
| [external-link.svg](../app/qml/icons/external-link.svg) | 外部链接图标 |
| [eye-off.svg](../app/qml/icons/eye-off.svg) | 隐藏图标 |
| [eye.svg](../app/qml/icons/eye.svg) | 查看图标 |
| [file.svg](../app/qml/icons/file.svg) | 文件图标 |
| [folder-open.svg](../app/qml/icons/folder-open.svg) | 打开目录图标 |
| [globe.svg](../app/qml/icons/globe.svg) | 网络或网址图标 |
| [headphone-off.svg](../app/qml/icons/headphone-off.svg) | 耳机关闭图标 |
| [headphones.svg](../app/qml/icons/headphones.svg) | 耳机图标 |
| [history.svg](../app/qml/icons/history.svg) | 历史图标 |
| [info.svg](../app/qml/icons/info.svg) | 信息图标 |
| [languages.svg](../app/qml/icons/languages.svg) | 语言图标 |
| [laser.svg](../app/qml/icons/laser.svg) | 激光笔图标 |
| [lightbulb.svg](../app/qml/icons/lightbulb.svg) | 提示图标 |
| [loader-circle.svg](../app/qml/icons/loader-circle.svg) | 加载中图标 |
| [log-in.svg](../app/qml/icons/log-in.svg) | 加入图标 |
| [maximize.svg](../app/qml/icons/maximize.svg) | 最大化图标 |
| [menu.svg](../app/qml/icons/menu.svg) | 菜单图标 |
| [message-square.svg](../app/qml/icons/message-square.svg) | 聊天图标 |
| [mic-off.svg](../app/qml/icons/mic-off.svg) | 麦克风静音图标 |
| [mic.svg](../app/qml/icons/mic.svg) | 麦克风图标 |
| [minimize.svg](../app/qml/icons/minimize.svg) | 最小化图标 |
| [monitor.svg](../app/qml/icons/monitor.svg) | 屏幕图标 |
| [paperclip.svg](../app/qml/icons/paperclip.svg) | 附件图标 |
| [pencil.svg](../app/qml/icons/pencil.svg) | 编辑图标 |
| [phone-off.svg](../app/qml/icons/phone-off.svg) | 挂断图标 |
| [phone.svg](../app/qml/icons/phone.svg) | 通话图标 |
| [plus.svg](../app/qml/icons/plus.svg) | 新增图标 |
| [qr-code.svg](../app/qml/icons/qr-code.svg) | 二维码图标 |
| [refresh-cw.svg](../app/qml/icons/refresh-cw.svg) | 刷新图标 |
| [resize-diagonal.svg](../app/qml/icons/resize-diagonal.svg) | 斜向缩放图标 |
| [rotate-ccw.svg](../app/qml/icons/rotate-ccw.svg) | 撤销或恢复图标 |
| [save.svg](../app/qml/icons/save.svg) | 保存图标 |
| [screen-share-off.svg](../app/qml/icons/screen-share-off.svg) | 停止共享图标 |
| [screen-share.svg](../app/qml/icons/screen-share.svg) | 共享屏幕图标 |
| [send.svg](../app/qml/icons/send.svg) | 发送图标 |
| [settings.svg](../app/qml/icons/settings.svg) | 设置图标 |
| [smartphone.svg](../app/qml/icons/smartphone.svg) | 手机图标 |
| [square.svg](../app/qml/icons/square.svg) | 停止图标 |
| [switch-camera.svg](../app/qml/icons/switch-camera.svg) | 切换摄像头图标 |
| [tv-minimal-play.svg](../app/qml/icons/tv-minimal-play.svg) | 播放或观看图标 |
| [upload.svg](../app/qml/icons/upload.svg) | 上传图标 |
| [user-plus.svg](../app/qml/icons/user-plus.svg) | 添加成员图标 |
| [user.svg](../app/qml/icons/user.svg) | 用户图标 |
| [users.svg](../app/qml/icons/users.svg) | 成员图标 |
| [video-off.svg](../app/qml/icons/video-off.svg) | 关闭摄像头图标 |
| [video.svg](../app/qml/icons/video.svg) | 摄像头图标 |
| [volume-2.svg](../app/qml/icons/volume-2.svg) | 声音开启图标 |
| [volume-x.svg](../app/qml/icons/volume-x.svg) | 声音关闭图标 |
| [x.svg](../app/qml/icons/x.svg) | 关闭图标 |

### `app/resources/`

| 文件 | 职责 |
| --- | --- |
| [Info.plist.in](../app/resources/Info.plist.in) | macOS 应用包元数据模板 |
| [ratcast.desktop](../app/resources/ratcast.desktop) | Linux 桌面入口及 URL 协议声明 |
| [ratcast.icns](../app/resources/ratcast.icns) | macOS 应用图标 |
| [ratcast.ico](../app/resources/ratcast.ico) | Windows 应用图标 |
| [ratcast.png](../app/resources/ratcast.png) | 应用 PNG 图标 |
| [ratcast.rc.in](../app/resources/ratcast.rc.in) | Windows 可执行文件资源模板 |

### `app/src/`

| 文件 | 职责 |
| --- | --- |
| [card_art.cpp](../app/src/card_art.cpp) | 解析本机游戏与缓存里的卡图、表盘和图标 |
| [card_art.h](../app/src/card_art.h) | 解析本机游戏与缓存里的卡图、表盘和图标相关声明与类型 |
| [game_channel.h](../app/src/game_channel.h) | Qt 和 Unity 之间的命令、状态与素材请求文件 IPC相关声明与类型 |
| [links.cpp](../app/src/links.cpp) | 客户端协议链接注册或转交 |
| [links.h](../app/src/links.h) | 客户端协议链接注册或转交相关声明与类型 |
| [main.cpp](../app/src/main.cpp) | Qt 应用入口、模式选择、Win32 游戏窗口附着、快捷键、浮层与虚拟观众 |
| [system_log.cpp](../app/src/system_log.cpp) | 应用把日志接入本机日志系统 |
| [system_log.h](../app/src/system_log.h) | 应用把日志接入本机日志系统相关声明与类型 |

### `app/tests/`

| 文件 | 职责 |
| --- | --- |
| [tst_spectate_marks.qml](../app/tests/qml/spectate/tst_spectate_marks.qml) | Spectate 激光、查卡、阵容和视频区域的 Qt Quick 回归 |
| [spectate_game_channel_test.cpp](../app/tests/spectate_game_channel_test.cpp) | 通过实际 Qt IPC 写盘路径复核新版与旧版的状态快照 |
| [tst_spectate_native_surfaces.qml](../app/tests/qml/spectate/tst_spectate_native_surfaces.qml) | 复核工具栏提示延时、复制反馈和房主批注窗显示 |
| [tst_spectate_room_entry.qml](../app/tests/qml/spectate/tst_spectate_room_entry.qml) | 复核入房表单信号、昵称防抖、请求优先级、超时及失效回包 |
| [tst_spectate_room_maintenance.qml](../app/tests/qml/spectate/tst_spectate_room_maintenance.qml) | 复核版本提示、回退入口、延迟安装以及卸载错误和超时 |
| [CMakeLists.txt](../app/tests/CMakeLists.txt) | 注册 Qt 状态快照写入测试 |

### `app/update/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/update/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [install.cpp](../app/update/install.cpp) | 上游桌面应用的更新安装流程 |
| [install.h](../app/update/install.h) | 上游桌面应用的更新安装流程相关声明与类型 |
| [release.cpp](../app/update/release.cpp) | 上游 Qt 更新器读取和选择发布资产的实现 |
| [release.h](../app/update/release.h) | 上游 Qt 更新器的发布资产数据和查询接口 |
| [updater.cpp](../app/update/updater.cpp) | 上游桌面应用检查并拉取更新 |
| [updater.h](../app/update/updater.h) | 上游桌面应用检查并拉取更新相关声明与类型 |

### `app/update/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/update/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [test_install.cpp](../app/update/tests/test_install.cpp) | 测试上游桌面应用的更新安装流程 |
| [test_release.cpp](../app/update/tests/test_release.cpp) | 测试上游 Qt 更新器的发布资产选择与版本解析 |

### `app/video/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/video/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [video_node.cpp](../app/video/video_node.cpp) | Qt 场景图视频渲染节点 |
| [video_node.h](../app/video/video_node.h) | Qt 场景图视频渲染节点相关声明与类型 |
| [video_view.cpp](../app/video/video_view.cpp) | Qt 视频画面接收与呈现项 |
| [video_view.h](../app/video/video_view.h) | Qt 视频画面接收与呈现项相关声明与类型 |

### `app/video/shaders/`

| 文件 | 职责 |
| --- | --- |
| [external.frag](../app/video/shaders/external.frag) | 外部纹理采样的通用片元着色器 |
| [external_gles.frag](../app/video/shaders/external_gles.frag) | OpenGL ES 外部纹理采样片元着色器 |
| [video.frag](../app/video/shaders/video.frag) | 视频像素采样和颜色转换片元着色器 |
| [video.vert](../app/video/shaders/video.vert) | 视频四边形顶点着色器 |

### `app/video/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../app/video/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [test_video_view.cpp](../app/video/tests/test_video_view.cpp) | 测试Qt 视频画面接收与呈现项 |

## 房间 HTTP 控制面、媒体服务器与部署配置

### `server/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../server/CMakeLists.txt) | 定义媒体服务库、程序与测试 |
| [ratcast-server.service](../server/ratcast-server.service) | 上游媒体服务器 systemd 服务模板 |

### `server/deploy/`

| 文件 | 职责 |
| --- | --- |
| [nginx-location.conf](../server/deploy/nginx-location.conf) | Spectate API 的反向代理路径配置 |
| [nginx-rate.conf](../server/deploy/nginx-rate.conf) | 房间 API 的反向代理请求限流配置 |
| [spectate-download.nginx](../server/deploy/spectate-download.nginx) | 观战下载、安装包和更新对象的 Nginx 配置 |
| [spectate-media.service](../server/deploy/spectate-media.service) | Spectate 生产媒体转发的 systemd 单元 |
| [spectate-rooms.service](../server/deploy/spectate-rooms.service) | Spectate 房号服务的 systemd 单元 |

### `server/include/ratcast/server/`

| 文件 | 职责 |
| --- | --- |
| [server.h](../server/include/ratcast/server/server.h) | 媒体会话服务端转发和连接逻辑相关声明与类型 |

### `server/rooms/`

| 文件 | 职责 |
| --- | --- |
| [annotations.mjs](../server/rooms/annotations.mjs) | 房间互动标记、卡牌快照和长轮询 |
| [annotations.test.mjs](../server/rooms/annotations.test.mjs) | 房间批注、查卡权限及退出清理的 Node 回归 |
| [index.mjs](../server/rooms/index.mjs) | 房号、成员租约、加入退出与权限的 HTTP 服务入口 |

### `server/src/`

| 文件 | 职责 |
| --- | --- |
| [main.cpp](../server/src/main.cpp) | 媒体服务程序启动和参数配置 |
| [server.cpp](../server/src/server.cpp) | 媒体会话服务端转发和连接逻辑 |

### `server/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../server/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [test_server.cpp](../server/tests/test_server.cpp) | 测试媒体会话服务端转发和连接逻辑 |

## 客户端媒体和会话应用层

### `client/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../client/CMakeLists.txt) | 定义客户端媒体管道库、依赖和测试 |

### `client/include/ratcast/client/`

| 文件 | 职责 |
| --- | --- |
| [audio_player.h](../client/include/ratcast/client/audio_player.h) | 接收端的音频播放管道相关声明与类型 |
| [audio_publisher.h](../client/include/ratcast/client/audio_publisher.h) | 采集音频的发布管道相关声明与类型 |
| [call.h](../client/include/ratcast/client/call.h) | 负责通话、轨道和媒体发布／订阅生命周期相关声明与类型 |
| [call_monitor.h](../client/include/ratcast/client/call_monitor.h) | 汇总通话质量和媒体状态相关声明与类型 |
| [camera.h](../client/include/ratcast/client/camera.h) | 组织摄像头采集及发布相关声明与类型 |
| [camera_choice.h](../client/include/ratcast/client/camera_choice.h) | 摄像设备和采集模式选择相关声明与类型 |
| [chat_files.h](../client/include/ratcast/client/chat_files.h) | 聊天附件与本地文件的管理相关声明与类型 |
| [cpu_meter.h](../client/include/ratcast/client/cpu_meter.h) | 进程 CPU 指标采样相关声明与类型 |
| [data_player.h](../client/include/ratcast/client/data_player.h) | 接收并消费数据轨道相关声明与类型 |
| [data_publisher.h](../client/include/ratcast/client/data_publisher.h) | 发布数据轨道相关声明与类型 |
| [group.h](../client/include/ratcast/client/group.h) | 上游群组状态及邀请相关声明与类型 |
| [identity.h](../client/include/ratcast/client/identity.h) | 客户端身份密钥及持久化相关声明与类型 |
| [known_servers.h](../client/include/ratcast/client/known_servers.h) | 已知服务器列表及更新相关声明与类型 |
| [log_file.h](../client/include/ratcast/client/log_file.h) | 本地日志文件读写管理相关声明与类型 |
| [people.h](../client/include/ratcast/client/people.h) | 联系人、设备与在线状态相关声明与类型 |
| [playback_meter.h](../client/include/ratcast/client/playback_meter.h) | 播放吞吐和帧率度量相关声明与类型 |
| [playout_clock.h](../client/include/ratcast/client/playout_clock.h) | 播放时间基准和校准相关声明与类型 |
| [playout_schedule.h](../client/include/ratcast/client/playout_schedule.h) | 构造同步播放计划相关声明与类型 |
| [preview.h](../client/include/ratcast/client/preview.h) | 本机采集预览相关声明与类型 |
| [quality_log.h](../client/include/ratcast/client/quality_log.h) | 生成媒体质量日志相关声明与类型 |
| [rats_url.h](../client/include/ratcast/client/rats_url.h) | 解析和构建 rats 协议链接相关声明与类型 |
| [recorder.h](../client/include/ratcast/client/recorder.h) | 组织接收或本地产生的媒体录制相关声明与类型 |
| [screen_share.h](../client/include/ratcast/client/screen_share.h) | 屏幕或应用窗口的捕获与发布会话相关声明与类型 |
| [size_adapter.h](../client/include/ratcast/client/size_adapter.h) | 根据传输和配置适配视频尺寸相关声明与类型 |
| [system_info.h](../client/include/ratcast/client/system_info.h) | 平台和系统信息采集相关声明与类型 |
| [ts_probe.h](../client/include/ratcast/client/ts_probe.h) | 探测传输流媒体时间和轨道信息相关声明与类型 |
| [video_player.h](../client/include/ratcast/client/video_player.h) | 接收视频、解码并送去显示相关声明与类型 |
| [video_publisher.h](../client/include/ratcast/client/video_publisher.h) | 将视频编码并发布到媒体会话相关声明与类型 |
| [voice.h](../client/include/ratcast/client/voice.h) | 组织语音设备、发言和播放流相关声明与类型 |
| [voice_meter.h](../client/include/ratcast/client/voice_meter.h) | 语音音量、电平及发言检测相关声明与类型 |

### `client/src/`

| 文件 | 职责 |
| --- | --- |
| [audible.h](../client/src/audible.h) | 通话中音频可听状态的辅助逻辑相关声明与类型 |
| [audio_player.cpp](../client/src/audio_player.cpp) | 接收端的音频播放管道 |
| [audio_publisher.cpp](../client/src/audio_publisher.cpp) | 采集音频的发布管道 |
| [book.cpp](../client/src/people/book.cpp) | 联系人和群组记录的内部管理 |
| [book.h](../client/src/people/book.h) | 联系人和群组记录的内部管理相关声明与类型 |
| [bytes.h](../client/src/bytes.h) | 二进制字节读写辅助相关声明与类型 |
| [call.cpp](../client/src/call/call.cpp) | 负责通话、轨道和媒体发布／订阅生命周期 |
| [call_playback.cpp](../client/src/call/call_playback.cpp) | 收流订阅、观看选择、声音混合和播放统计 |
| [call_monitor.cpp](../client/src/call_monitor.cpp) | 汇总通话质量和媒体状态 |
| [camera.cpp](../client/src/camera.cpp) | 组织摄像头采集及发布 |
| [camera_choice.cpp](../client/src/camera_choice.cpp) | 摄像设备和采集模式选择 |
| [chat_files.cpp](../client/src/chat_files.cpp) | 聊天附件与本地文件的管理 |
| [cpu_meter.cpp](../client/src/cpu_meter.cpp) | 进程 CPU 指标采样 |
| [data_player.cpp](../client/src/data_player.cpp) | 接收并消费数据轨道 |
| [data_publisher.cpp](../client/src/data_publisher.cpp) | 发布数据轨道 |
| [file_exchange.cpp](../client/src/file_exchange.cpp) | 附件交换会话和传输 |
| [file_exchange.h](../client/src/file_exchange.h) | 附件交换会话和传输相关声明与类型 |
| [group.cpp](../client/src/people/group.cpp) | 上游群组状态及邀请 |
| [identity.cpp](../client/src/people/identity.cpp) | 客户端身份密钥及持久化 |
| [key_link.cpp](../client/src/key_link.cpp) | 设备或身份通过链接配对 |
| [key_link.h](../client/src/key_link.h) | 设备或身份通过链接配对相关声明与类型 |
| [known_servers.cpp](../client/src/known_servers.cpp) | 已知服务器列表及更新 |
| [log_file.cpp](../client/src/log_file.cpp) | 本地日志文件读写管理 |
| [people.cpp](../client/src/people/people.cpp) | 联系人、设备与在线状态 |
| [people_groups.cpp](../client/src/people/people_groups.cpp) | 群组生命周期、群组消息、密钥轮转和群组房间出席 |
| [people_pairing.cpp](../client/src/people/people_pairing.cpp) | 设备配对、授权、拒绝、恢复身份与会合键协作 |
| [people_state.h](../client/src/people/people_state.h) | 联系人和群组共用的私有状态、锁及锁外回调数据 |
| [people_protocol.h](../client/src/people/people_protocol.h) | 联系人协议的消息标记、字段及定宽读写 |
| [people_protocol.cpp](../client/src/people/people_protocol.cpp) | 成员链接、证明及会合密钥派生 |
| [playback_meter.cpp](../client/src/playback_meter.cpp) | 播放吞吐和帧率度量 |
| [playout_clock.cpp](../client/src/playout_clock.cpp) | 播放时间基准和校准 |
| [playout_schedule.cpp](../client/src/playout_schedule.cpp) | 构造同步播放计划 |
| [preview.cpp](../client/src/preview.cpp) | 本机采集预览 |
| [quality_log.cpp](../client/src/quality_log.cpp) | 生成媒体质量日志 |
| [rats_url.cpp](../client/src/rats_url.cpp) | 解析和构建 rats 协议链接 |
| [recorder.cpp](../client/src/recorder.cpp) | 组织接收或本地产生的媒体录制 |
| [screen_share.cpp](../client/src/screen_share.cpp) | 屏幕或应用窗口的捕获与发布会话 |
| [size_adapter.cpp](../client/src/size_adapter.cpp) | 根据传输和配置适配视频尺寸 |
| [system_info.cpp](../client/src/system_info.cpp) | 平台和系统信息采集 |
| [ts_probe.cpp](../client/src/ts_probe.cpp) | 探测传输流媒体时间和轨道信息 |
| [video_player.cpp](../client/src/video_player.cpp) | 接收视频、解码并送去显示 |
| [video_publisher.cpp](../client/src/video_publisher.cpp) | 将视频编码并发布到媒体会话 |
| [voice.cpp](../client/src/voice.cpp) | 组织语音设备、发言和播放流 |
| [voice_meter.cpp](../client/src/voice_meter.cpp) | 语音音量、电平及发言检测 |

### `client/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../client/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [loopback.h](../client/tests/loopback.h) | 客户端测试中构建本地回环设备／会话相关声明与类型 |
| [test_audio_pipeline.cpp](../client/tests/test_audio_pipeline.cpp) | 测试音频采集、编解码和播放的串联行为 |
| [test_call.cpp](../client/tests/call/test_call.cpp) | 测试负责通话、轨道和媒体发布／订阅生命周期 |
| [call_fixture.h](../client/tests/call/call_fixture.h) | 共享通话夹具与测试数据源 |
| [test_call_media.cpp](../client/tests/call/test_call_media.cpp) | 适用于通话的共享、摄像头、声音和播放回归 |
| [test_call_monitor.cpp](../client/tests/test_call_monitor.cpp) | 测试汇总通话质量和媒体状态 |
| [test_camera_choice.cpp](../client/tests/test_camera_choice.cpp) | 测试摄像设备和采集模式选择 |
| [test_chat_files.cpp](../client/tests/test_chat_files.cpp) | 测试聊天附件与本地文件的管理 |
| [test_data_pipeline.cpp](../client/tests/test_data_pipeline.cpp) | 测试数据轨道发布与接收的串联行为 |
| [test_group.cpp](../client/tests/test_group.cpp) | 测试上游群组状态及邀请 |
| [test_identity.cpp](../client/tests/test_identity.cpp) | 测试客户端身份密钥及持久化 |
| [test_known_servers.cpp](../client/tests/test_known_servers.cpp) | 测试已知服务器列表及更新 |
| [test_log_file.cpp](../client/tests/test_log_file.cpp) | 测试本地日志文件读写管理 |
| [test_over_librats.cpp](../client/tests/test_over_librats.cpp) | 测试客户端使用 librats 传输时的端到端联接 |
| [test_people.cpp](../client/tests/test_people.cpp) | 测试联系人、设备与在线状态 |
| [test_playback_meter.cpp](../client/tests/test_playback_meter.cpp) | 测试播放吞吐和帧率度量 |
| [test_playout_clock.cpp](../client/tests/test_playout_clock.cpp) | 测试播放时间基准和校准 |
| [test_playout_schedule.cpp](../client/tests/test_playout_schedule.cpp) | 测试构造同步播放计划 |
| [test_preview.cpp](../client/tests/test_preview.cpp) | 测试本机采集预览 |
| [test_quality_log.cpp](../client/tests/test_quality_log.cpp) | 测试生成媒体质量日志 |
| [test_rats_url.cpp](../client/tests/test_rats_url.cpp) | 测试解析和构建 rats 协议链接 |
| [test_recorder.cpp](../client/tests/test_recorder.cpp) | 测试组织接收或本地产生的媒体录制 |
| [test_size_adapter.cpp](../client/tests/test_size_adapter.cpp) | 测试根据传输和配置适配视频尺寸 |
| [test_system_info.cpp](../client/tests/test_system_info.cpp) | 测试平台和系统信息采集 |
| [test_ts_probe.cpp](../client/tests/test_ts_probe.cpp) | 测试探测传输流媒体时间和轨道信息 |
| [test_video_pipeline.cpp](../client/tests/test_video_pipeline.cpp) | 测试视频采集、编解码和播放的串联行为 |
| [test_voice.cpp](../client/tests/test_voice.cpp) | 测试组织语音设备、发言和播放流 |
| [test_voice_meter.cpp](../client/tests/test_voice_meter.cpp) | 测试语音音量、电平及发言检测 |
| [udp_path.h](../client/tests/udp_path.h) | 客户端测试中的本机 UDP 传输辅助相关声明与类型 |

## 跨平台媒体采集、处理与编解码

### `engine/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../engine/CMakeLists.txt) | 选择平台采集后端、编解码器和测试 |

### `engine/include/ratcast/engine/`

| 文件 | 职责 |
| --- | --- |
| [android.h](../engine/include/ratcast/engine/android.h) | Android 原生入口和平台接口相关声明与类型 |
| [audio_codec.h](../engine/include/ratcast/engine/audio_codec.h) | 音频编码解码抽象相关声明与类型 |
| [audio_device.h](../engine/include/ratcast/engine/audio_device.h) | 平台音频设备发现及打开相关声明与类型 |
| [audio_frame.h](../engine/include/ratcast/engine/audio_frame.h) | 音频样本和帧表示相关声明与类型 |
| [audio_mixer.h](../engine/include/ratcast/engine/audio_mixer.h) | 混合多路音频相关声明与类型 |
| [audio_processing.h](../engine/include/ratcast/engine/audio_processing.h) | 音频处理接口相关声明与类型 |
| [audio_source.h](../engine/include/ratcast/engine/audio_source.h) | 音频采集源的公共接口相关声明与类型 |
| [camera_capture.h](../engine/include/ratcast/engine/camera_capture.h) | 平台摄像头采集和能力相关声明与类型 |
| [cursor_source.h](../engine/include/ratcast/engine/cursor_source.h) | 捕获与呈现鼠标指针相关声明与类型 |
| [file_source.h](../engine/include/ratcast/engine/file_source.h) | 从本地媒体文件取得媒体帧相关声明与类型 |
| [in_call.h](../engine/include/ratcast/engine/in_call.h) | 平台通话状态与系统集成相关声明与类型 |
| [libraries.h](../engine/include/ratcast/engine/libraries.h) | 运行依赖和平台库信息相关声明与类型 |
| [media_writer.h](../engine/include/ratcast/engine/media_writer.h) | 音视频写入容器和文件相关声明与类型 |
| [pattern_source.h](../engine/include/ratcast/engine/pattern_source.h) | 生成用于测试的动态图案画面相关声明与类型 |
| [real_time.h](../engine/include/ratcast/engine/real_time.h) | 线程计时与实时调度辅助相关声明与类型 |
| [screen_awake.h](../engine/include/ratcast/engine/screen_awake.h) | 系统屏幕保持唤醒相关声明与类型 |
| [screen_capture.h](../engine/include/ratcast/engine/screen_capture.h) | 屏幕和窗口捕获相关声明与类型 |
| [switchable_output.h](../engine/include/ratcast/engine/switchable_output.h) | 允许动态切换音频输出相关声明与类型 |
| [tone_source.h](../engine/include/ratcast/engine/tone_source.h) | 生成测试音频相关声明与类型 |
| [ts_io.h](../engine/include/ratcast/engine/ts_io.h) | MPEG 传输流 I/O相关声明与类型 |
| [video_codec.h](../engine/include/ratcast/engine/video_codec.h) | 视频编码解码的公共接口和分发相关声明与类型 |
| [video_convert.h](../engine/include/ratcast/engine/video_convert.h) | 像素格式转换与缩放相关声明与类型 |
| [video_frame.h](../engine/include/ratcast/engine/video_frame.h) | 视频帧格式、元数据和所有权相关声明与类型 |
| [video_source.h](../engine/include/ratcast/engine/video_source.h) | 视频采集源的公共接口相关声明与类型 |
| [virtual_output.h](../engine/include/ratcast/engine/virtual_output.h) | 测试用音视频输出相关声明与类型 |

### `engine/src/about/`

| 文件 | 职责 |
| --- | --- |
| [libraries.cpp](../engine/src/about/libraries.cpp) | 运行依赖和平台库信息 |
| [libraries_backend.h](../engine/src/about/libraries_backend.h) | 按平台取得动态库信息的契约相关声明与类型 |
| [platform_library_none.cpp](../engine/src/about/platform_library_none.cpp) | 无可用平台库探测时的回退 |

### `engine/src/android/`

| 文件 | 职责 |
| --- | --- |
| [aaudio.cpp](../engine/src/android/aaudio.cpp) | Android AAudio 音频流适配 |
| [aaudio.h](../engine/src/android/aaudio.h) | Android AAudio 音频流适配相关声明与类型 |
| [audio_device.cpp](../engine/src/android/audio_device.cpp) | Android后端 · 平台音频设备发现及打开 |
| [camera_capture.cpp](../engine/src/android/camera_capture.cpp) | Android后端 · 平台摄像头采集和能力 |
| [camera_picture.cpp](../engine/src/android/camera_picture.cpp) | Android 相机图像内容和缓冲访问 |
| [camera_picture.h](../engine/src/android/camera_picture.h) | Android 相机图像内容和缓冲访问相关声明与类型 |
| [hardware_picture.cpp](../engine/src/android/hardware_picture.cpp) | Android 硬件帧封装 |
| [hardware_picture.h](../engine/src/android/hardware_picture.h) | Android 硬件帧封装相关声明与类型 |
| [in_call.cpp](../engine/src/android/in_call.cpp) | Android后端 · 平台通话状态与系统集成 |
| [java.cpp](../engine/src/android/java.cpp) | Android后端 · 本机代码调用 Android Java 的 JNI 辅助 |
| [java.h](../engine/src/android/java.h) | 本机代码调用 Android Java 的 JNI 辅助相关声明与类型 |
| [mediacodec.cpp](../engine/src/android/mediacodec.cpp) | Android MediaCodec 能力和通用适配 |
| [mediacodec.h](../engine/src/android/mediacodec.h) | Android MediaCodec 能力和通用适配相关声明与类型 |
| [mediacodec_decoder.cpp](../engine/src/android/mediacodec_decoder.cpp) | Android 硬件视频解码 |
| [mediacodec_decoder.h](../engine/src/android/mediacodec_decoder.h) | Android 硬件视频解码相关声明与类型 |
| [mediacodec_encoder.cpp](../engine/src/android/mediacodec_encoder.cpp) | Android 硬件视频编码 |
| [mediacodec_encoder.h](../engine/src/android/mediacodec_encoder.h) | Android 硬件视频编码相关声明与类型 |
| [playback_capture.cpp](../engine/src/android/playback_capture.cpp) | Android 应用播放音频采集 |
| [playback_capture.h](../engine/src/android/playback_capture.h) | Android 应用播放音频采集相关声明与类型 |
| [projection.cpp](../engine/src/android/projection.cpp) | Android MediaProjection 状态与系统对接 |
| [projection.h](../engine/src/android/projection.h) | Android MediaProjection 状态与系统对接相关声明与类型 |
| [screen_awake.cpp](../engine/src/android/screen_awake.cpp) | Android后端 · 系统屏幕保持唤醒 |
| [screen_capture.cpp](../engine/src/android/screen_capture.cpp) | Android后端 · 屏幕和窗口捕获 |
| [surface_drawer.cpp](../engine/src/android/surface_drawer.cpp) | Android Surface 写入和图像绘制 |
| [surface_drawer.h](../engine/src/android/surface_drawer.h) | Android Surface 写入和图像绘制相关声明与类型 |

### `engine/src/android/java/ratcast/engine/`

| 文件 | 职责 |
| --- | --- |
| [CallService.java](../engine/src/android/java/ratcast/engine/CallService.java) | Android 通话前台服务 |
| [InCall.java](../engine/src/android/java/ratcast/engine/InCall.java) | Android Java 侧通话系统操作 |
| [ScreenConsent.java](../engine/src/android/java/ratcast/engine/ScreenConsent.java) | Android后端 · 请求 Android 屏幕共享权限的活动 |
| [ScreenShare.java](../engine/src/android/java/ratcast/engine/ScreenShare.java) | Android Java 屏幕共享服务对接 |

### `engine/src/audio/`

| 文件 | 职责 |
| --- | --- |
| [audio_backend.h](../engine/src/audio/audio_backend.h) | 公共音频编解码后端契约相关声明与类型 |
| [audio_codec.cpp](../engine/src/audio/audio_codec.cpp) | 音频编码解码抽象 |
| [audio_device.cpp](../engine/src/audio/audio_device.cpp) | 平台音频设备发现及打开 |
| [audio_device_unavailable.cpp](../engine/src/audio/audio_device_unavailable.cpp) | 环境缺少平台音频设备发现及打开时的回退实现 |
| [audio_frame.cpp](../engine/src/audio/audio_frame.cpp) | 音频样本和帧表示 |
| [audio_mixer.cpp](../engine/src/audio/audio_mixer.cpp) | 混合多路音频 |
| [device_backend.h](../engine/src/audio/device_backend.h) | 平台音频设备后端契约相关声明与类型 |
| [sample_clock.h](../engine/src/audio/sample_clock.h) | 音频采样时间推进相关声明与类型 |
| [switchable_output.cpp](../engine/src/audio/switchable_output.cpp) | 允许动态切换音频输出 |

### `engine/src/capture/`

| 文件 | 职责 |
| --- | --- |
| [camera_backend.h](../engine/src/capture/camera_backend.h) | 平台摄像头实现的适配契约相关声明与类型 |
| [camera_capture.cpp](../engine/src/capture/camera_capture.cpp) | 平台摄像头采集和能力 |
| [camera_capture_unavailable.cpp](../engine/src/capture/camera_capture_unavailable.cpp) | 环境缺少平台摄像头采集和能力时的回退实现 |
| [cursor_source_unavailable.cpp](../engine/src/capture/cursor_source_unavailable.cpp) | 环境缺少捕获与呈现鼠标指针时的回退实现 |
| [frame_pacer.h](../engine/src/capture/frame_pacer.h) | 采集帧的时间节拍控制相关声明与类型 |
| [screen_capture_unavailable.cpp](../engine/src/capture/screen_capture_unavailable.cpp) | 环境缺少屏幕和窗口捕获时的回退实现 |

### `engine/src/ffmpeg/`

| 文件 | 职责 |
| --- | --- |
| [av.cpp](../engine/src/ffmpeg/av.cpp) | FFmpeg 调用、资源管理和诊断辅助 |
| [av.h](../engine/src/ffmpeg/av.h) | FFmpeg 调用、资源管理和诊断辅助相关声明与类型 |
| [file_source.cpp](../engine/src/ffmpeg/file_source.cpp) | 从本地媒体文件取得媒体帧 |
| [frame_scaler.cpp](../engine/src/ffmpeg/frame_scaler.cpp) | FFmpeg 画面缩放适配 |
| [hw_frames.h](../engine/src/ffmpeg/hw_frames.h) | FFmpeg 硬件帧的接口相关声明与类型 |
| [hw_frames_d3d11.cpp](../engine/src/ffmpeg/hw_frames_d3d11.cpp) | FFmpeg 和 Windows D3D11 硬件帧交接 |
| [hw_frames_none.cpp](../engine/src/ffmpeg/hw_frames_none.cpp) | 无相关平台支持时的回退，用于FFmpeg 硬件帧的接口 |
| [media_writer.cpp](../engine/src/ffmpeg/media_writer.cpp) | 音视频写入容器和文件 |
| [video_decoder.cpp](../engine/src/ffmpeg/video_decoder.cpp) | FFmpeg 视频解码 |
| [video_encoder.cpp](../engine/src/ffmpeg/video_encoder.cpp) | FFmpeg 视频编码 |

### `engine/src/`

| 文件 | 职责 |
| --- | --- |
| [ffmpeg_unavailable.cpp](../engine/src/ffmpeg_unavailable.cpp) | 环境缺少FFmpeg 编解码时的回退实现 |
| [in_call_none.cpp](../engine/src/in_call_none.cpp) | 无相关平台支持时的回退，用于平台通话状态与系统集成 |
| [opus_unavailable.cpp](../engine/src/opus_unavailable.cpp) | 环境缺少Opus 音频编解码时的回退实现 |
| [real_time.cpp](../engine/src/real_time.cpp) | 线程计时与实时调度辅助 |
| [screen_awake_unavailable.cpp](../engine/src/screen_awake_unavailable.cpp) | 环境缺少系统屏幕保持唤醒时的回退实现 |
| [sleeper.cpp](../engine/src/sleeper.cpp) | 高精度睡眠和节拍辅助 |
| [sleeper.h](../engine/src/sleeper.h) | 高精度睡眠和节拍辅助相关声明与类型 |
| [webrtc_apm_unavailable.cpp](../engine/src/webrtc_apm_unavailable.cpp) | 环境缺少WebRTC 音频处理时的回退实现 |

### `engine/src/linux/`

| 文件 | 职责 |
| --- | --- |
| [audio_device.cpp](../engine/src/linux/audio_device.cpp) | Linux后端 · 平台音频设备发现及打开 |
| [camera_capture.cpp](../engine/src/linux/camera_capture.cpp) | Linux后端 · 平台摄像头采集和能力 |
| [pipewire_applications.cpp](../engine/src/linux/pipewire_applications.cpp) | Linux后端 · 通过 PipeWire 追踪可采集的应用 |
| [pipewire_applications.h](../engine/src/linux/pipewire_applications.h) | 通过 PipeWire 追踪可采集的应用相关声明与类型 |
| [pipewire_audio.cpp](../engine/src/linux/pipewire_audio.cpp) | Linux后端 · PipeWire 音频录制和播放实现 |
| [pipewire_audio.h](../engine/src/linux/pipewire_audio.h) | PipeWire 音频录制和播放实现相关声明与类型 |
| [pipewire_capture.cpp](../engine/src/linux/pipewire_capture.cpp) | Linux后端 · PipeWire 屏幕与窗口采集 |
| [pipewire_capture.h](../engine/src/linux/pipewire_capture.h) | PipeWire 屏幕与窗口采集相关声明与类型 |
| [pipewire_registry.cpp](../engine/src/linux/pipewire_registry.cpp) | Linux后端 · 发现并管理 PipeWire 节点和对象 |
| [pipewire_registry.h](../engine/src/linux/pipewire_registry.h) | 发现并管理 PipeWire 节点和对象相关声明与类型 |
| [pipewire_stream.cpp](../engine/src/linux/pipewire_stream.cpp) | Linux后端 · PipeWire 数据流的连接和读写 |
| [pipewire_stream.h](../engine/src/linux/pipewire_stream.h) | PipeWire 数据流的连接和读写相关声明与类型 |
| [portal.cpp](../engine/src/linux/portal.cpp) | Linux Desktop Portal 会话与权限 |
| [portal.h](../engine/src/linux/portal.h) | Linux Desktop Portal 会话与权限相关声明与类型 |
| [screen_awake.cpp](../engine/src/linux/screen_awake.cpp) | Linux后端 · 系统屏幕保持唤醒 |
| [screen_capture.cpp](../engine/src/linux/screen_capture.cpp) | Linux后端 · 屏幕和窗口捕获 |
| [x11_capture.cpp](../engine/src/linux/x11_capture.cpp) | Linux X11 画面采集 |
| [x11_capture.h](../engine/src/linux/x11_capture.h) | Linux X11 画面采集相关声明与类型 |
| [x11_capture_unavailable.cpp](../engine/src/linux/x11_capture_unavailable.cpp) | 环境缺少Linux X11 画面采集时的回退实现 |
| [x11_windows.cpp](../engine/src/linux/x11_windows.cpp) | Linux后端 · 枚举与识别 X11 窗口 |
| [x11_windows.h](../engine/src/linux/x11_windows.h) | 枚举与识别 X11 窗口相关声明与类型 |
| [xcb.cpp](../engine/src/linux/xcb.cpp) | Linux后端 · XCB 连接和对象辅助 |
| [xcb.h](../engine/src/linux/xcb.h) | XCB 连接和对象辅助相关声明与类型 |

### `engine/src/macos/`

| 文件 | 职责 |
| --- | --- |
| [audio_device.cpp](../engine/src/macos/audio_device.cpp) | macOS后端 · 平台音频设备发现及打开 |
| [camera_capture.mm](../engine/src/macos/camera_capture.mm) | macOS后端 · 平台摄像头采集和能力 |
| [core_audio.h](../engine/src/macos/core_audio.h) | macOS CoreAudio 设备访问相关声明与类型 |
| [core_audio.mm](../engine/src/macos/core_audio.mm) | macOS CoreAudio 设备访问 |
| [host_time.h](../engine/src/macos/host_time.h) | macOS 系统时钟转换辅助相关声明与类型 |
| [pixel_buffer.cpp](../engine/src/macos/pixel_buffer.cpp) | macOS 像素缓冲区和原生帧交接 |
| [pixel_buffer.h](../engine/src/macos/pixel_buffer.h) | macOS 像素缓冲区和原生帧交接相关声明与类型 |
| [real_time.cpp](../engine/src/macos/real_time.cpp) | macOS后端 · 线程计时与实时调度辅助 |
| [screen_awake.cpp](../engine/src/macos/screen_awake.cpp) | macOS后端 · 系统屏幕保持唤醒 |
| [screen_capture.mm](../engine/src/macos/screen_capture.mm) | macOS后端 · 屏幕和窗口捕获 |
| [videotoolbox_encoder.cpp](../engine/src/macos/videotoolbox_encoder.cpp) | macOS VideoToolbox 硬件编码 |
| [videotoolbox_encoder.h](../engine/src/macos/videotoolbox_encoder.h) | macOS VideoToolbox 硬件编码相关声明与类型 |

### `engine/src/opus/`

| 文件 | 职责 |
| --- | --- |
| [audio_decoder.cpp](../engine/src/opus/audio_decoder.cpp) | Opus 音频解码 |
| [audio_encoder.cpp](../engine/src/opus/audio_encoder.cpp) | Opus 音频编码 |

### `engine/src/pattern/`

| 文件 | 职责 |
| --- | --- |
| [pattern.cpp](../engine/src/pattern/pattern.cpp) | 测试图案的生成逻辑 |
| [pattern_source.cpp](../engine/src/pattern/pattern_source.cpp) | 生成用于测试的动态图案画面 |
| [tone_source.cpp](../engine/src/pattern/tone_source.cpp) | 生成测试音频 |
| [virtual_output.cpp](../engine/src/pattern/virtual_output.cpp) | 测试用音视频输出 |

### `engine/src/posix/`

| 文件 | 职责 |
| --- | --- |
| [ts_io.cpp](../engine/src/posix/ts_io.cpp) | MPEG 传输流 I/O |

### `engine/src/ts/`

| 文件 | 职责 |
| --- | --- |
| [pcr_pacer.h](../engine/src/ts/pcr_pacer.h) | 按传输流 PCR 时钟限速相关声明与类型 |
| [ts_io_unavailable.cpp](../engine/src/ts/ts_io_unavailable.cpp) | 环境缺少MPEG 传输流 I/O时的回退实现 |
| [ts_url.h](../engine/src/ts/ts_url.h) | 解析传输流输入和输出地址相关声明与类型 |

### `engine/src/openh264/`

| 文件 | 职责 |
| --- | --- |
| [video_encoder.cpp](../engine/src/openh264/video_encoder.cpp) | 软件 H.264 回退，使用 OpenH264 原生接口按帧间隔调节码率、按观战需要生成关键帧，并输出同一媒体帧格式 |
| [video_encoder.h](../engine/src/openh264/video_encoder.h) | 提供给现有编码器候选表的软件 H.264 打开入口 |

### `engine/src/video/`

| 文件 | 职责 |
| --- | --- |
| [codec_backend.h](../engine/src/video/codec_backend.h) | 视频编解码后端的公共契约相关声明与类型 |
| [picture_spacing.h](../engine/src/video/picture_spacing.h) | 视频时间间隔与呈现辅助相关声明与类型 |
| [video_codec.cpp](../engine/src/video/video_codec.cpp) | 视频编码解码的公共接口和分发 |
| [video_convert.cpp](../engine/src/video/video_convert.cpp) | 像素格式转换与缩放 |
| [video_frame.cpp](../engine/src/video/video_frame.cpp) | 视频帧格式、元数据和所有权 |

### `engine/src/webrtc/`

| 文件 | 职责 |
| --- | --- |
| [audio_processor.cpp](../engine/src/webrtc/audio_processor.cpp) | WebRTC APM 音频前处理 |

### `engine/src/windows/`

| 文件 | 职责 |
| --- | --- |
| [audio_device.cpp](../engine/src/windows/audio_device.cpp) | Windows后端 · 平台音频设备发现及打开 |
| [camera_capture.cpp](../engine/src/windows/camera_capture.cpp) | Windows后端 · 平台摄像头采集和能力 |
| [com.h](../engine/src/windows/com.h) | Windows COM 资源与初始化管理相关声明与类型 |
| [cursor_image.h](../engine/src/windows/cursor_image.h) | 鼠标贴图及指针坐标辅助相关声明与类型 |
| [cursor_source.cpp](../engine/src/windows/cursor_source.cpp) | Windows后端 · 捕获与呈现鼠标指针 |
| [d3d11.cpp](../engine/src/windows/d3d11.cpp) | Windows D3D11 设备、资源与上下文管理 |
| [d3d11.h](../engine/src/windows/d3d11.h) | Windows D3D11 设备、资源与上下文管理相关声明与类型 |
| [desktop_duplication.cpp](../engine/src/windows/desktop_duplication.cpp) | Windows DXGI 桌面复制采集 |
| [desktop_duplication.h](../engine/src/windows/desktop_duplication.h) | Windows DXGI 桌面复制采集相关声明与类型 |
| [graphics_capture.cpp](../engine/src/windows/graphics_capture.cpp) | Windows Graphics Capture 实现 |
| [graphics_capture.h](../engine/src/windows/graphics_capture.h) | Windows Graphics Capture 实现相关声明与类型 |
| [input_desktop.h](../engine/src/windows/input_desktop.h) | Windows 输入桌面判断相关声明与类型 |
| [media_foundation_camera.h](../engine/src/windows/media_foundation_camera.h) | Media Foundation 摄像头格式和数据适配相关声明与类型 |
| [nv12_converter.cpp](../engine/src/windows/nv12_converter.cpp) | Windows GPU 像素向 NV12 转换 |
| [nv12_converter.h](../engine/src/windows/nv12_converter.h) | Windows GPU 像素向 NV12 转换相关声明与类型 |
| [qpc.h](../engine/src/windows/qpc.h) | Windows 性能计数器时间转换相关声明与类型 |
| [screen_awake.cpp](../engine/src/windows/screen_awake.cpp) | Windows后端 · 系统屏幕保持唤醒 |
| [screen_capture.cpp](../engine/src/windows/screen_capture.cpp) | Windows后端 · 屏幕和窗口捕获 |
| [sleeper.cpp](../engine/src/windows/sleeper.cpp) | Windows后端 · 高精度睡眠和节拍辅助 |
| [texture_reader.cpp](../engine/src/windows/texture_reader.cpp) | Windows GPU 纹理读回 |
| [texture_reader.h](../engine/src/windows/texture_reader.h) | Windows GPU 纹理读回相关声明与类型 |
| [ts_io.cpp](../engine/src/windows/ts_io.cpp) | Windows后端 · MPEG 传输流 I/O |
| [wasapi_audio.cpp](../engine/src/windows/wasapi_audio.cpp) | Windows WASAPI 录音和播放 |
| [wasapi_audio.h](../engine/src/windows/wasapi_audio.h) | Windows WASAPI 录音和播放相关声明与类型 |

### `engine/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../engine/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [hand_output.h](../engine/tests/hand_output.h) | 媒体测试中的手动音频输出桩相关声明与类型 |
| [heard_sound.h](../engine/tests/heard_sound.h) | 媒体测试中的音频输出验证辅助相关声明与类型 |
| [test_audio_codec.cpp](../engine/tests/test_audio_codec.cpp) | 测试音频编码解码抽象 |
| [test_audio_mixer.cpp](../engine/tests/test_audio_mixer.cpp) | 测试混合多路音频 |
| [test_audio_processing.cpp](../engine/tests/test_audio_processing.cpp) | 测试音频处理接口 |
| [test_audio_source.cpp](../engine/tests/test_audio_source.cpp) | 测试音频采集源的公共接口 |
| [test_file_source.cpp](../engine/tests/test_file_source.cpp) | 测试从本地媒体文件取得媒体帧 |
| [test_frame_pacer.cpp](../engine/tests/test_frame_pacer.cpp) | 测试采集帧的时间节拍控制 |
| [test_media_writer.cpp](../engine/tests/test_media_writer.cpp) | 测试音视频写入容器和文件 |
| [test_pattern.cpp](../engine/tests/test_pattern.cpp) | 测试测试图案的生成逻辑 |
| [test_switchable_output.cpp](../engine/tests/test_switchable_output.cpp) | 测试允许动态切换音频输出 |
| [test_ts_io.cpp](../engine/tests/test_ts_io.cpp) | 测试MPEG 传输流 I/O |
| [test_video_codec.cpp](../engine/tests/test_video_codec.cpp) | 测试视频编码解码的公共接口和分发 |
| [test_video_convert.cpp](../engine/tests/test_video_convert.cpp) | 测试像素格式转换与缩放 |
| [test_video_frame.cpp](../engine/tests/test_video_frame.cpp) | 测试视频帧格式、元数据和所有权 |

### `engine/tests/android/`

| 文件 | 职责 |
| --- | --- |
| [test_aaudio.cpp](../engine/tests/android/test_aaudio.cpp) | 测试Android AAudio 音频流适配 |
| [test_camera_capture.cpp](../engine/tests/android/test_camera_capture.cpp) | 测试平台摄像头采集和能力 |
| [test_gpu_encoding.cpp](../engine/tests/android/test_gpu_encoding.cpp) | 测试平台硬件视频编码路径 |
| [test_screen_capture.cpp](../engine/tests/android/test_screen_capture.cpp) | 测试屏幕和窗口捕获 |

### `engine/tests/linux/`

| 文件 | 职责 |
| --- | --- |
| [fake_portal.cpp](../engine/tests/linux/fake_portal.cpp) | Linux Portal 测试替身 |
| [fake_portal.h](../engine/tests/linux/fake_portal.h) | Linux Portal 测试替身相关声明与类型 |
| [test_audio_devices.cpp](../engine/tests/linux/test_audio_devices.cpp) | Linux 音频设备发现和选择回归 |
| [test_audio_node.cpp](../engine/tests/linux/test_audio_node.cpp) | PipeWire 音频测试节点的实现 |
| [test_audio_node.h](../engine/tests/linux/test_audio_node.h) | PipeWire 音频测试节点的接口 |
| [test_camera_capture.cpp](../engine/tests/linux/test_camera_capture.cpp) | 测试平台摄像头采集和能力 |
| [test_pipewire_audio.cpp](../engine/tests/linux/test_pipewire_audio.cpp) | 测试PipeWire 音频录制和播放实现 |
| [test_pipewire_capture.cpp](../engine/tests/linux/test_pipewire_capture.cpp) | 测试PipeWire 屏幕与窗口采集 |
| [test_portal.cpp](../engine/tests/linux/test_portal.cpp) | 测试Linux Desktop Portal 会话与权限 |
| [test_video_node.cpp](../engine/tests/linux/test_video_node.cpp) | PipeWire 视频测试节点的实现 |
| [test_video_node.h](../engine/tests/linux/test_video_node.h) | PipeWire 视频测试节点的接口 |
| [test_x11_capture.cpp](../engine/tests/linux/test_x11_capture.cpp) | 测试Linux X11 画面采集 |

### `engine/tests/macos/`

| 文件 | 职责 |
| --- | --- |
| [test_camera_capture.cpp](../engine/tests/macos/test_camera_capture.cpp) | 测试平台摄像头采集和能力 |
| [test_core_audio.cpp](../engine/tests/macos/test_core_audio.cpp) | 测试macOS CoreAudio 设备访问 |
| [test_gpu_pictures.cpp](../engine/tests/macos/test_gpu_pictures.cpp) | 测试平台 GPU 帧交接路径 |
| [test_screen_capture.cpp](../engine/tests/macos/test_screen_capture.cpp) | 测试屏幕和窗口捕获 |

### `engine/tests/windows/`

| 文件 | 职责 |
| --- | --- |
| [test_camera_capture.cpp](../engine/tests/windows/test_camera_capture.cpp) | 测试平台摄像头采集和能力 |
| [test_cursor_source.cpp](../engine/tests/windows/test_cursor_source.cpp) | 测试捕获与呈现鼠标指针 |
| [test_d3d11.cpp](../engine/tests/windows/test_d3d11.cpp) | 测试Windows D3D11 设备、资源与上下文管理 |
| [test_desktop_duplication.cpp](../engine/tests/windows/test_desktop_duplication.cpp) | 测试Windows DXGI 桌面复制采集 |
| [test_gpu_encoding.cpp](../engine/tests/windows/test_gpu_encoding.cpp) | 测试平台硬件视频编码路径 |
| [test_graphics_capture.cpp](../engine/tests/windows/test_graphics_capture.cpp) | 测试Windows Graphics Capture 实现 |
| [test_wasapi_audio.cpp](../engine/tests/windows/test_wasapi_audio.cpp) | 测试Windows WASAPI 录音和播放 |

## 实时媒体传输、控制消息、同步与转发

### `libratcast/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../libratcast/CMakeLists.txt) | 定义底层传输库、公开接口和测试 |

### `libratcast/include/ratcast/core/`

| 文件 | 职责 |
| --- | --- |
| [buffer.h](../libratcast/include/ratcast/core/buffer.h) | 媒体缓冲区及所有权相关声明与类型 |
| [function_ref.h](../libratcast/include/ratcast/core/function_ref.h) | 低开销非拥有式可调用对象引用相关声明与类型 |
| [result.h](../libratcast/include/ratcast/core/result.h) | 类型化结果与错误相关声明与类型 |
| [time.h](../libratcast/include/ratcast/core/time.h) | 底层传输时间类型和转换相关声明与类型 |

### `libratcast/include/ratcast/`

| 文件 | 职责 |
| --- | --- |
| [ratcast.h](../libratcast/include/ratcast/ratcast.h) | 底层传输 C API 公开入口 |
| [version.h.in](../libratcast/include/ratcast/version.h.in) | 构建生成版本头的模板 |

### `libratcast/include/ratcast/session/`

| 文件 | 职责 |
| --- | --- |
| [chat.h](../libratcast/include/ratcast/session/chat.h) | 传输会话的聊天消息与事件相关声明与类型 |
| [common_delay.h](../libratcast/include/ratcast/session/common_delay.h) | 房间播放的共享延迟估算相关声明与类型 |
| [media_network.h](../libratcast/include/ratcast/session/media_network.h) | 媒体会话与网络的适配接口相关声明与类型 |
| [media_service.h](../libratcast/include/ratcast/session/media_service.h) | 创建和管理网络上的媒体会话及转发相关声明与类型 |
| [media_session.h](../libratcast/include/ratcast/session/media_session.h) | 媒体会话订阅、传输、码率与拥塞协调相关声明与类型 |
| [peer_clock.h](../libratcast/include/ratcast/session/peer_clock.h) | 对端时钟差估计相关声明与类型 |
| [presence.h](../libratcast/include/ratcast/session/presence.h) | 对端在场和状态同步相关声明与类型 |
| [rate_controller.h](../libratcast/include/ratcast/session/rate_controller.h) | 网络反馈驱动的码率控制相关声明与类型 |
| [shared_uplink.h](../libratcast/include/ratcast/session/shared_uplink.h) | 共享媒体上行状态和带宽分配相关声明与类型 |

### `libratcast/include/ratcast/stream/`

| 文件 | 职责 |
| --- | --- |
| [delivery_buffer.h](../libratcast/include/ratcast/stream/delivery_buffer.h) | 待交付媒体数据排列与提取相关声明与类型 |
| [delivery_thread.h](../libratcast/include/ratcast/stream/delivery_thread.h) | 调度媒体数据交付的线程相关声明与类型 |
| [fastest_transit.h](../libratcast/include/ratcast/stream/fastest_transit.h) | 估计最快传输时间以辅助延迟判断相关声明与类型 |
| [frame.h](../libratcast/include/ratcast/stream/frame.h) | 传输媒体帧的数据结构相关声明与类型 |
| [frame_tracker.h](../libratcast/include/ratcast/stream/frame_tracker.h) | 跟踪帧到达和缺失相关声明与类型 |
| [jitter_buffer.h](../libratcast/include/ratcast/stream/jitter_buffer.h) | 网络抖动缓冲和输出重排相关声明与类型 |
| [stream_description.h](../libratcast/include/ratcast/stream/stream_description.h) | 媒体流描述和格式元数据相关声明与类型 |

### `libratcast/src/capi/`

| 文件 | 职责 |
| --- | --- |
| [ratcast.cpp](../libratcast/src/capi/ratcast.cpp) | 底层传输 C API 实现 |

### `libratcast/src/core/`

| 文件 | 职责 |
| --- | --- |
| [buffer.cpp](../libratcast/src/core/buffer.cpp) | 媒体缓冲区及所有权 |
| [result.cpp](../libratcast/src/core/result.cpp) | 类型化结果与错误 |
| [time.cpp](../libratcast/src/core/time.cpp) | 底层传输时间类型和转换 |
| [version.cpp](../libratcast/src/core/version.cpp) | 底层库版本查询 |

### `libratcast/src/session/`

| 文件 | 职责 |
| --- | --- |
| [chat.cpp](../libratcast/src/session/chat.cpp) | 传输会话的聊天消息与事件 |
| [common_delay.cpp](../libratcast/src/session/common_delay.cpp) | 房间播放的共享延迟估算 |
| [media_service.cpp](../libratcast/src/session/media_service.cpp) | 创建和管理网络上的媒体会话及转发 |
| [media_session_chat.cpp](../libratcast/src/session/media/media_session_chat.cpp) | 媒体会话内的聊天和附件控制消息 |
| [media_session_presence.cpp](../libratcast/src/session/media/media_session_presence.cpp) | 成员在线状态和能力通告的读写与通知 |
| [media_session.cpp](../libratcast/src/session/media/media_session.cpp) | 媒体会话订阅、传输、码率与拥塞协调 |
| [media_session_fanout.h](../libratcast/src/session/media/media_session_fanout.h) | 同一媒体流的多副本状态、排队与首关键帧调度 |
| [media_session_stream.h](../libratcast/src/session/media/media_session_stream.h) | 接收与发送流的私有状态和锁 |
| [media_session_peer.h](../libratcast/src/session/media/media_session_peer.h) | 会话中节点的私有状态 |
| [media_session_wire.cpp](../libratcast/src/session/media/media_session_wire.cpp) | 会话协议消息解析与分发 |
| [media_session_receive.cpp](../libratcast/src/session/media/media_session_receive.cpp) | 媒体收帧、顺序交付和流公告 |
| [media_session_relay.cpp](../libratcast/src/session/media/media_session_relay.cpp) | 会话转发、路径分配及反馈 |
| [media_session_sealing.cpp](../libratcast/src/session/media/media_session_sealing.cpp) | 帧密封与会话密钥生命周期 |
| [media_session_sealing.h](../libratcast/src/session/media/media_session_sealing.h) | 会话密封私有状态 |
| [media_session_playout.cpp](../libratcast/src/session/media/media_session_playout.cpp) | 播放同步、时钟和进度反馈 |
| [peer_clock.cpp](../libratcast/src/session/peer_clock.cpp) | 对端时钟差估计 |
| [plain_text.cpp](../libratcast/src/session/plain_text.cpp) | 传输文本的规范化辅助 |
| [plain_text.h](../libratcast/src/session/plain_text.h) | 传输文本的规范化辅助相关声明与类型 |
| [presence.cpp](../libratcast/src/session/presence.cpp) | 对端在场和状态同步 |
| [rate_controller.cpp](../libratcast/src/session/rate_controller.cpp) | 网络反馈驱动的码率控制 |
| [sframe.cpp](../libratcast/src/session/sframe.cpp) | 媒体帧封装和加密实现 |
| [sframe.h](../libratcast/src/session/sframe.h) | 媒体帧封装和加密实现相关声明与类型 |
| [shared_uplink.cpp](../libratcast/src/session/shared_uplink.cpp) | 共享媒体上行状态和带宽分配 |

### `libratcast/src/stream/`

| 文件 | 职责 |
| --- | --- |
| [delivery_buffer.cpp](../libratcast/src/stream/delivery_buffer.cpp) | 待交付媒体数据排列与提取 |
| [delivery_thread.cpp](../libratcast/src/stream/delivery_thread.cpp) | 调度媒体数据交付的线程 |
| [fastest_transit.cpp](../libratcast/src/stream/fastest_transit.cpp) | 估计最快传输时间以辅助延迟判断 |
| [frame_tracker.cpp](../libratcast/src/stream/frame_tracker.cpp) | 跟踪帧到达和缺失 |
| [jitter_buffer.cpp](../libratcast/src/stream/jitter_buffer.cpp) | 网络抖动缓冲和输出重排 |
| [stream_description.cpp](../libratcast/src/stream/stream_description.cpp) | 媒体流描述和格式元数据 |

### `libratcast/src/wire/`

| 文件 | 职责 |
| --- | --- |
| [bytes.h](../libratcast/src/wire/bytes.h) | 二进制字节读写辅助相关声明与类型 |
| [control_codec.cpp](../libratcast/src/wire/control_codec.cpp) | 控制消息编解码 |
| [control_codec.h](../libratcast/src/wire/control_codec.h) | 控制消息编解码相关声明与类型 |
| [frame_codec.cpp](../libratcast/src/wire/frame_codec.cpp) | 媒体帧线路编解码 |
| [frame_codec.h](../libratcast/src/wire/frame_codec.h) | 媒体帧线路编解码相关声明与类型 |
| [message.h](../libratcast/src/wire/message.h) | 网络消息类型与布局相关声明与类型 |

### `libratcast/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../libratcast/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [test_buffer.cpp](../libratcast/tests/test_buffer.cpp) | 测试媒体缓冲区及所有权 |
| [test_capi.cpp](../libratcast/tests/test_capi.cpp) | 测试C API 的调用和兼容行为 |
| [test_capi_c.c](../libratcast/tests/test_capi_c.c) | 测试从 C 语言编译调用 C API 的烟雾测试 |
| [test_chat.cpp](../libratcast/tests/test_chat.cpp) | 测试传输会话的聊天消息与事件 |
| [test_common_delay.cpp](../libratcast/tests/test_common_delay.cpp) | 测试房间播放的共享延迟估算 |
| [test_control_codec.cpp](../libratcast/tests/test_control_codec.cpp) | 测试控制消息编解码 |
| [test_delivery_buffer.cpp](../libratcast/tests/test_delivery_buffer.cpp) | 测试待交付媒体数据排列与提取 |
| [test_delivery_thread.cpp](../libratcast/tests/test_delivery_thread.cpp) | 测试调度媒体数据交付的线程 |
| [test_fastest_transit.cpp](../libratcast/tests/test_fastest_transit.cpp) | 测试估计最快传输时间以辅助延迟判断 |
| [test_frame_codec.cpp](../libratcast/tests/test_frame_codec.cpp) | 测试媒体帧线路编解码 |
| [test_frame_tracker.cpp](../libratcast/tests/test_frame_tracker.cpp) | 测试跟踪帧到达和缺失 |
| [test_jitter_buffer.cpp](../libratcast/tests/test_jitter_buffer.cpp) | 测试网络抖动缓冲和输出重排 |
| [test_media_service.cpp](../libratcast/tests/test_media_service.cpp) | 测试创建和管理网络上的媒体会话及转发 |
| [test_media_session.cpp](../libratcast/tests/media_session/test_media_session.cpp) | 测试媒体会话订阅、传输、码率与拥塞协调 |
| [media_session_test_case.h](../libratcast/tests/media_session/media_session_test_case.h) | 聊天和基础会话场景共用的测试会话 |
| [test_media_session_chat.cpp](../libratcast/tests/media_session/test_media_session_chat.cpp) | 媒体聊天、历史及附件测试 |
| [media_session_fixture.h](../libratcast/tests/media_session/media_session_fixture.h) | 测试会话的内存网络、虚拟时钟输入和媒体样本 |
| [test_media_session_forwarding.cpp](../libratcast/tests/media_session/test_media_session_forwarding.cpp) | 逐跳中继、转发树、SFU 与路由恢复 |
| [test_media_session_playout.cpp](../libratcast/tests/media_session/test_media_session_playout.cpp) | 播放延迟协商与时钟探测 |
| [test_media_session_sealing.cpp](../libratcast/tests/media_session/test_media_session_sealing.cpp) | 媒体密封、重发、密钥权限和退房后的密钥变化 |
| [test_peer_clock.cpp](../libratcast/tests/test_peer_clock.cpp) | 测试对端时钟差估计 |
| [test_presence.cpp](../libratcast/tests/test_presence.cpp) | 测试对端在场和状态同步 |
| [test_rate_controller.cpp](../libratcast/tests/test_rate_controller.cpp) | 测试网络反馈驱动的码率控制 |
| [test_result.cpp](../libratcast/tests/test_result.cpp) | 测试类型化结果与错误 |
| [test_sframe.cpp](../libratcast/tests/test_sframe.cpp) | 测试媒体帧封装和加密实现 |
| [test_shared_uplink.cpp](../libratcast/tests/test_shared_uplink.cpp) | 测试共享媒体上行状态和带宽分配 |
| [test_stream_description.cpp](../libratcast/tests/test_stream_description.cpp) | 测试媒体流描述和格式元数据 |
| [test_time.cpp](../libratcast/tests/test_time.cpp) | 测试底层传输时间类型和转换 |
| [test_version.cpp](../libratcast/tests/test_version.cpp) | 测试底层库版本查询 |
| [test_wire_bytes.cpp](../libratcast/tests/test_wire_bytes.cpp) | 测试底层线路字节操作 |

## 观战下载静态页与上游官网

### `website/`

| 文件 | 职责 |
| --- | --- |
| [.gitignore](../website/.gitignore) | 忽略 Vite 构建产物和网页依赖 |
| [index.html](../website/index.html) | 上游站首页 HTML 壳 |
| [package-lock.json](../website/package-lock.json) | 上游网页依赖锁文件 |
| [package.json](../website/package.json) | 上游网页依赖、工具版本要求和运行命令 |
| [tsconfig.json](../website/tsconfig.json) | 网页 TypeScript 类型检查设定 |
| [vite.config.ts](../website/vite.config.ts) | 网页构建入口和 Vite 配置 |

### `website/d/`

| 文件 | 职责 |
| --- | --- |
| [index.html](../website/d/index.html) | 上游设备配对协议链接打开页的 HTML 壳 |

### `website/g/`

| 文件 | 职责 |
| --- | --- |
| [index.html](../website/g/index.html) | 上游群组协议链接打开页的 HTML 壳 |

### `website/privacy/`

| 文件 | 职责 |
| --- | --- |
| [index.html](../website/privacy/index.html) | 上游隐私页的 HTML 壳 |

### `website/public/.well-known/`

| 文件 | 职责 |
| --- | --- |
| [assetlinks.json](../website/public/.well-known/assetlinks.json) | Android App Links 与网站关联声明 |

### `website/public/`

| 文件 | 职责 |
| --- | --- |
| [apple-touch-icon.png](../website/public/apple-touch-icon.png) | 网页的 Apple 设备图标 |
| [favicon.svg](../website/public/favicon.svg) | 上游网站图标 |
| [og.png](../website/public/og.png) | 上游站链接分享缩略图 |
| [robots.txt](../website/public/robots.txt) | 搜索引擎抓取规则 |
| [sitemap.xml](../website/public/sitemap.xml) | 上游站索引列表 |

### `website/r/`

| 文件 | 职责 |
| --- | --- |
| [index.html](../website/r/index.html) | 上游房间协议链接打开页的 HTML 壳 |

### `website/scripts/`

| 文件 | 职责 |
| --- | --- |
| [og.html](../website/scripts/og.html) | 上游网页分享卡片素材页面 |
| [prerender.mjs](../website/scripts/prerender.mjs) | 构建后预渲染静态 HTML |

### `website/spectate/`

| 文件 | 职责 |
| --- | --- |
| [index.html](../website/spectate/index.html) | Bazaar Spectate 独立下载页、样式和发布版本标签 |
| [media/](../website/spectate/media) | 下载页的压缩演示视频和封面，按各自 SHA-256 前 16 位命名 |

### `website/src/`

| 文件 | 职责 |
| --- | --- |
| [App.tsx](../website/src/App.tsx) | 组装上游官网的介绍、下载和功能段落 |
| [entry-server.tsx](../website/src/entry-server.tsx) | 上游网页服务端渲染入口 |
| [index.css](../website/src/index.css) | 上游网站的基础样式、色彩和排版 |
| [main.tsx](../website/src/main.tsx) | 上游站的浏览器客户端启动入口 |
| [opener.tsx](../website/src/opener.tsx) | 上游协议链接打开页的客户端入口 |
| [privacy.tsx](../website/src/privacy.tsx) | 上游隐私页的客户端入口 |

### `website/src/components/`

| 文件 | 职责 |
| --- | --- |
| [AppMock.tsx](../website/src/components/AppMock.tsx) | 上游站产品界面的交互示意 |
| [Developers.tsx](../website/src/components/Developers.tsx) | 上游站开发者与开源信息区 |
| [Download.tsx](../website/src/components/Download.tsx) | 上游站多平台下载区域 |
| [DownloadButton.tsx](../website/src/components/DownloadButton.tsx) | 上游站共用下载按钮 |
| [Features.tsx](../website/src/components/Features.tsx) | 上游站功能说明区 |
| [Footer.tsx](../website/src/components/Footer.tsx) | 上游站页脚 |
| [Hero.tsx](../website/src/components/Hero.tsx) | 上游站首页主视觉区 |
| [HowItWorks.tsx](../website/src/components/HowItWorks.tsx) | 上游站工作方式说明 |
| [Marquee.tsx](../website/src/components/Marquee.tsx) | 上游站滚动展示组件 |
| [Nav.tsx](../website/src/components/Nav.tsx) | 上游站导航栏 |
| [Opener.tsx](../website/src/components/Opener.tsx) | 上游站打开应用协议的交互组件 |
| [Privacy.tsx](../website/src/components/Privacy.tsx) | 上游隐私页内容组件 |
| [Topology.tsx](../website/src/components/Topology.tsx) | 上游站网络拓扑说明组件 |
| [ui.tsx](../website/src/components/ui.tsx) | 上游站共用界面基础组件 |

### `website/src/lib/`

| 文件 | 职责 |
| --- | --- |
| [release.ts](../website/src/lib/release.ts) | 查询上游 GitHub 发行数据、识别平台和格式化下载大小 |

### `website/u/`

| 文件 | 职责 |
| --- | --- |
| [index.html](../website/u/index.html) | 上游用户协议链接打开页的 HTML 壳 |

## 开发构建、更新对象和媒体联调工具

### `tools/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../tools/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [build-game-mod.ps1](../tools/build-game-mod.ps1) | 编译 C# 插件和 Windows 媒体助手，生成完整安装包 |
| [build-windows-test.ps1](../tools/build-windows-test.ps1) | 安装本机构建依赖并生成 Windows 联调包 |
| [publish-test-update.ps1](../tools/publish-test-update.ps1) | 将已打包文件转换为哈希对象与测试版清单 |

### `tools/common/`

| 文件 | 职责 |
| --- | --- |
| [arguments.cpp](../tools/common/arguments.cpp) | 诊断工具的公共命令行参数解析 |
| [arguments.h](../tools/common/arguments.h) | 诊断工具的公共命令行参数解析相关声明与类型 |
| [tool.cpp](../tools/common/tool.cpp) | 诊断工具的通用运行辅助 |
| [tool.h](../tools/common/tool.h) | 诊断工具的通用运行辅助相关声明与类型 |

### `tools/netsim/`

| 文件 | 职责 |
| --- | --- |
| [link.cpp](../tools/netsim/link.cpp) | 网络模拟中实现带宽、延迟和丢包链路 |
| [link.h](../tools/netsim/link.h) | 网络模拟中实现带宽、延迟和丢包链路相关声明与类型 |
| [main.cpp](../tools/netsim/main.cpp) | 启动本地可控网络代理 |
| [proxy.cpp](../tools/netsim/proxy.cpp) | 网络模拟中的本地代理转发 |
| [proxy.h](../tools/netsim/proxy.h) | 网络模拟中的本地代理转发相关声明与类型 |

### `tools/probe/`

| 文件 | 职责 |
| --- | --- |
| [main.cpp](../tools/probe/main.cpp) | 生成和测量带时间标记的 MPEG-TS 探测流 |

### `tools/recv/`

| 文件 | 职责 |
| --- | --- |
| [main.cpp](../tools/recv/main.cpp) | 接收媒体和呈现视频的 CLI 入口 |
| [video_window.cpp](../tools/recv/video_window.cpp) | 独立诊断接收器的视频窗口 |
| [video_window.h](../tools/recv/video_window.h) | 独立诊断接收器的视频窗口相关声明与类型 |

### `tools/room/`

| 文件 | 职责 |
| --- | --- |
| [main.cpp](../tools/room/main.cpp) | 诊断媒体房间和会话的 CLI 入口 |

### `tools/send/`

| 文件 | 职责 |
| --- | --- |
| [main.cpp](../tools/send/main.cpp) | 发布音视频用于联调的 CLI 入口 |

### `tools/tests/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../tools/tests/CMakeLists.txt) | 定义本目录的测试目标与依赖 |
| [test_arguments.cpp](../tools/tests/test_arguments.cpp) | 测试诊断工具的公共命令行参数解析 |
| [test_netsim_link.cpp](../tools/tests/test_netsim_link.cpp) | 测试网络模拟链路的行为 |
| [test_netsim_proxy.cpp](../tools/tests/test_netsim_proxy.cpp) | 测试网络模拟代理的行为 |

## 媒体、网络与核心性能基准

### `bench/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../bench/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [bench_codec.cpp](../bench/bench_codec.cpp) | 视频编解码性能基准 |
| [bench_convert.cpp](../bench/bench_convert.cpp) | 视频像素转换性能基准 |
| [bench_core.cpp](../bench/bench_core.cpp) | 传输核心操作性能基准 |
| [bench_session.cpp](../bench/bench_session.cpp) | 媒体会话和发送路径性能基准 |
| [nat.py](../bench/nat.py) | NAT 场景的联调辅助脚本 |
| [netem.py](../bench/netem.py) | 模拟传输条件和带宽延迟的基准脚本 |
| [peers.sh](../bench/peers.sh) | 本地多端基准启动脚本 |

## 构建配置、依赖和平台打包规则

### `cmake/`

| 文件 | 职责 |
| --- | --- |
| [RatcastCompiler.cmake](../cmake/RatcastCompiler.cmake) | 跨平台编译器警告和诊断配置 |
| [RatcastFFmpeg.cmake](../cmake/RatcastFFmpeg.cmake) | 查找和配置 FFmpeg 依赖 |
| [RatcastInstall.cmake](../cmake/RatcastInstall.cmake) | 运行库和程序安装规则 |
| [RatcastLibrats.cmake](../cmake/RatcastLibrats.cmake) | librats 子模块集成 |
| [RatcastOpus.cmake](../cmake/RatcastOpus.cmake) | 查找和配置 Opus 依赖 |
| [RatcastPipeWire.cmake](../cmake/RatcastPipeWire.cmake) | 配置 Linux PipeWire 依赖 |
| [RatcastPkgConfig.cmake](../cmake/RatcastPkgConfig.cmake) | pkg-config 和依赖查找辅助 |
| [RatcastTesting.cmake](../cmake/RatcastTesting.cmake) | 原生测试目标和测试依赖 |
| [RatcastWebRtcApm.cmake](../cmake/RatcastWebRtcApm.cmake) | 配置 WebRTC 音频处理依赖 |
| [RatcastX11.cmake](../cmake/RatcastX11.cmake) | 配置 Linux X11 所需依赖 |
| [android-run.cmake](../cmake/android-run.cmake) | 将测试或程序推送到 Android 设备运行的 CMake 脚本 |
| [lsan.supp](../cmake/lsan.supp) | LeakSanitizer 例外条目 |
| [program.plist.in](../cmake/program.plist.in) | macOS 目标程序的包描述模板 |
| [tsan.supp](../cmake/tsan.supp) | ThreadSanitizer 例外条目 |
| [utf8.manifest](../cmake/utf8.manifest) | Windows 程序的 UTF-8 代码页清单 |

### `cmake/vcpkg-ports/amd-amf/`

| 文件 | 职责 |
| --- | --- |
| [portfile.cmake](../cmake/vcpkg-ports/amd-amf/portfile.cmake) | vcpkg 覆盖 port 的获取、构建或安装规则 |
| [vcpkg.json](../cmake/vcpkg-ports/amd-amf/vcpkg.json) | vcpkg 覆盖 port 的依赖与版本元数据 |

### `cmake/vcpkg-ports/webrtc-audio-processing/`

| 文件 | 职责 |
| --- | --- |
| [portfile.cmake](../cmake/vcpkg-ports/webrtc-audio-processing/portfile.cmake) | vcpkg 覆盖 port 的获取、构建或安装规则 |
| [vcpkg.json](../cmake/vcpkg-ports/webrtc-audio-processing/vcpkg.json) | vcpkg 覆盖 port 的依赖与版本元数据 |

### `cmake/vcpkg-triplets/`

| 文件 | 职责 |
| --- | --- |
| [arm64-android-release.cmake](../cmake/vcpkg-triplets/arm64-android-release.cmake) | Android ARM64 发布依赖配置 |
| [arm64-osx-dynamic-release.cmake](../cmake/vcpkg-triplets/arm64-osx-dynamic-release.cmake) | macOS ARM64 动态库发布依赖配置 |
| [x64-linux-dynamic-release.cmake](../cmake/vcpkg-triplets/x64-linux-dynamic-release.cmake) | Linux x64 动态库发布依赖配置 |
| [x64-windows-release.cmake](../cmake/vcpkg-triplets/x64-windows-release.cmake) | Windows x64 发布依赖配置 |

## 第三方源码与子模块

### `external/`

| 文件 | 职责 |
| --- | --- |
| [librats](../external/librats) | 网络传输基座的 Git 子模块指针 |

### `external/monocypher/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../external/monocypher/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [LICENCE.md](../external/monocypher/LICENCE.md) | Monocypher 第三方许可证 |
| [monocypher.c](../external/monocypher/monocypher.c) | Monocypher 密码算法的第三方源码或接口 |
| [monocypher.h](../external/monocypher/monocypher.h) | Monocypher 密码算法的第三方源码或接口相关声明与类型 |

### `external/qrcodegen/`

| 文件 | 职责 |
| --- | --- |
| [CMakeLists.txt](../external/qrcodegen/CMakeLists.txt) | 定义本模块的 CMake 目标、源文件和依赖关系 |
| [qrcodegen.cpp](../external/qrcodegen/qrcodegen.cpp) | 二维码生成的第三方实现或接口 |
| [qrcodegen.hpp](../external/qrcodegen/qrcodegen.hpp) | 二维码生成的第三方实现或接口相关声明与类型 |

## 设计、反馈记录和配图

### `docs/`

| 文件 | 职责 |
| --- | --- |
| [PLAN.md](../docs/PLAN.md) | 上游 ratcast 的架构和实施计划 |
| [SPECTATE-ANNOTATION-PLAN.md](../docs/SPECTATE-ANNOTATION-PLAN.md) | 观战激光及独立查卡方案和阶段复核 |
| [SPECTATE-DESIGN.md](../docs/SPECTATE-DESIGN.md) | 观战早期体验与技术设计方案 |
| [SPECTATE-ISSUES.md](../docs/SPECTATE-ISSUES.md) | 用户反馈、修复版本及验证记录 |
| [bench.md](../docs/bench.md) | 性能基准说明 |
| [logo-dark.png](../docs/logo-dark.png) | 上游文档深色背景标志 |
| [logo.png](../docs/logo.png) | 上游文档标志 |
| [network-topology.png](../docs/network-topology.png) | 上游网络拓扑插图 |
| [ratcast-screen.png](../docs/ratcast-screen.png) | 上游桌面应用截图 |

## 本次新增文档

| 文件 | 职责 |
| --- | --- |
| [SPECTATE-CODE-REVIEW.md](SPECTATE-CODE-REVIEW.md) | 本次代码审查、历史反馈对照和优先级 |
| [SPECTATE-DEVELOPMENT-STANDARDS.md](SPECTATE-DEVELOPMENT-STANDARDS.md) | 后续编码、复核、分支和发布规范 |
| SPECTATE-FILE-MAP.md | 当前文档，按目录逐文件定位 |

基准之后确认问题的修复新增了 [SpectateRoomRequest.qml](../app/qml/spectate/room/SpectateRoomRequest.qml) 处理房间请求截止时间、取消与快照校验，[tst_spectate_room_request.qml](../app/tests/qml/spectate/tst_spectate_room_request.qml) 验证等待状态与回包，[PluginInstall.cs](../game/installer/PluginInstall.cs) 提供安装器和更新器共用的校验与替换逻辑，[PluginInstallTests.cs](../game/tests/PluginInstallTests.cs) 验证隔离安装、版本保护和失败恢复。

[SpectateGameState.cs](../game/mod/SpectateGameState.cs) 定义 Unity 接收的伴随进程状态、旧版默认值和反序列化规则。
