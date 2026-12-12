# Bazaar Spectate 开发规范

2026 年 12 月 5 日核对，代码和发布入口以 `0.3.0-dev.32` 对应的仓库实现为基线。历史反馈及实际验收见 [问题记录](SPECTATE-ISSUES.md)，结构变更和未完成的验证见 [项目审查报告](SPECTATE-CODE-REVIEW.md)。

规范采用 Google 的小改动与代码评审实践、VS Code 的源码分层实践，以及 Kubernetes 的模块评审责任和分层测试实践。涉及 Spectate 的角色、协议、运行平台和发版行为，以对应实现、项目设计和问题验收记录为依据。

## 如何使用这本手册

日常修改先查第 2 节的目录和编码要求，再按第 5 节选择验证。跨模块、协议、配置迁移或安装更新先写设计记录。发布按第 6 节核对实际产物。已有实现由 [设计文档](SPECTATE-DESIGN.md) 和 [文件地图](SPECTATE-FILE-MAP.md) 描述，协议细节以 [协议说明](SPECTATE-WIRE.md) 为入口。

项目规则由不同证据落实。C++ 格式和已有自动回归以 [CI 配置](../.github/workflows/ci.yml) 为准。依赖方向、状态归属和兼容性由代码评审确认。Windows 游戏内窗口行为和双机媒体链路由实机验证确认。选择适用检查时，在 PR 里写出对应命令和结果。

### 随代码更新手册

每次修改代码后，通过 [项目审查 skill](../.agents/skills/spectate-review/SKILL.md) 判断是否需要维护本手册。新增可复用组件、改变模块职责或入口、变更协议和兼容约定、调整 CI 命令或发布路径，都会影响后续开发者的选择，应同步更新对应章节。只修实现细节、文字或测试数据时，审查结论写明判断即可。

可复用组件写清文件入口、职责、典型调用点、属性或信号约定、适用角色及适用边界。已有多个实际调用者，或新组件被明确设计为同一类场景的公共入口时，再纳入复用指南。当前例子是 `SpectateRoomRequest.qml`，房间会话用于管理请求生命周期，复用时仍由会话处理房间状态和业务结果。文件清单、协议字段和单次验收结论分别维护在 [文件地图](SPECTATE-FILE-MAP.md)、[协议说明](SPECTATE-WIRE.md) 和 [问题记录](SPECTATE-ISSUES.md)，手册引用这些入口。

## 1. 从反馈到合并

1. 收到问题先更新问题记录，填编号、发现版本、现象、预期、状态和验收方式。版本未知写「待确认」。图片、日志或视频用能打开的本地路径或链接引用。
2. 再从 `main` 开 `codex/` 分支，一批围绕一个可验收目的。遇到同一问题的新反馈，优先更新已有编号或明确关联编号。
3. 开工前查同类组件、入口和历史修法。反馈有变化时记录被更新的验收条件，例如 SP-119 更新了 SP-113 的品质文字要求。
4. 改完逐项填修复版本与证据。用「自动验证通过」「本机实机通过」「跨设备待复核」区分证据。完整状态见 [SP-106 和 SP-109](SPECTATE-ISSUES.md#L398)。
5. 复核差异与相关结果后推送分支并合并到 `main`。涉及发行时按第 6 节核验。用户要求先讨论或只审查时，对应回合交付讨论或文档。

### 设计记录与变更拆分

改动公共接口、跨进程协议、模块依赖方向、安装事务，或者改变房主与观众的状态语义时，在动手前把设计写进关联问题或 PR。要长期维护的决定同步到设计文档或协议说明。记录应能回答以下问题。

1. 当前行为是什么，用户遇到了什么问题，怎样判定修复完成。
2. 哪个模块拥有状态，哪些入口读写它，是否能用现有接口完成。
3. 旧插件、新 Qt、旧用户配置或旧服务端混用时能继续做什么，遇到不支持的行为怎么提示或回退。
4. 网络超时、退出、重复请求、文件占用或中途重启时，哪个状态与版本应继续可用。
5. 从哪一层补回归测试，发版后依据什么信号暂停发布或恢复。

拆分时按可独立评审、可独立验证的目的划分。重命名、格式化和依赖升级单独提交。需要同时发布的协议生产者、消费端和契约夹具作为一组交付，或先提交兼容读取再开启新写入。每个中间提交都应能按该阶段声称的兼容范围构建和运行。

## 2. 代码分工与复用

| 模块 | 职责和实现要求 |
| --- | --- |
| Unity / BepInEx | 接游戏菜单、生命周期、原生数据和绘制兼容。游戏数据从已有原生 API 取得。Unity 回退设置与 Qt 使用同一组字段、单位、默认值和有效范围。 |
| Qt / QML | 渲染房间、工具条、聊天、设置、卡牌和观众画面。房主、普通观众和虚拟观众共用通过相同入口验证的组件，用角色或能力控制权限和按键。 |
| Qt C++ 与 Win32 | 生命周期、原生窗口附着与采集、媒体控制和 QML 接口。Windows API 行为集中管理，调用点明确处理句柄失效和焦点恢复。 |
| 房间服务 | 房号、房主和成员身份、人数上限、状态租约、移出和批注数据。权限由服务端确认，客户端根据服务端结果更新。 |
| 媒体层 | `client` 组织采集后的发布、接收后的播放和录制；`engine` 负责平台采集、编解码和画面／音频处理；`libratcast` 负责传输、时钟、缓冲和转发。 |
| Spectate 安卓端 | 从 [mobile/android](../mobile/android/PROJECT-LOG.md) 配置独立应用和 APK。Windows 联调使用现有版本。联动若必须更改桌面或可能影响桌面的依赖，先记录影响和回归方案并通知用户，按 [安卓端协作规则](../mobile/android/AGENTS.md) 单独处理。 |
| 官网与发行 | 上游站点和观战下载页按各自入口维护。发布版本从构建产物确定，页面、完整安装包和在线更新清单经同一次发布验证。 |

- 新界面先查房间内的 `RoomActions`、`RoomIcon`，以及共用的 `SpectatePlate`、`SpectateActionButton`、`SpectateSettingsPicker`、`SpectateChatBody` 和 `SpectateCardNote`。可复用的控件通过属性接数据、通过信号报告意图。只有职责和调用者的真实需求稳定后再提取组件。
- 同一设置的标签、默认值、候选、上下界和状态转换维护在明确的归属处。录制参数在开始录制时从设置读取。旧用户自选配置按兼容逻辑处理。
- 文件拆分按用户流程和生命周期。评审时检查是否新增独立职责、状态来源是否集中、改动能否局部验证。发现职责混杂或修改需要跨多个无关文件时，再据此调整边界。
- 复用已经工作的输入校验、序列化、时钟及路径操作。跨语言共享约定用可比较的夹具或契约，避免靠逐版本人工抄字段。
- C++ 遵循项目 [.clang-format](../.clang-format) 和 C++20；QML、C#、JavaScript／TypeScript 沿用各自目录的一致命名与缩进。代码评审针对本次修改的可读性，自动格式化限定在有实质变更的片段或独立整理提交。
- 命名说明单位和状态，例如 `leaseMs`、`captureRect`、`displayedFrameTimestamp`。注释解释约束来源及原因，例如采集隔离、降级防护、帧裁切。可从代码直接读出的动作由命名表达。

### 模块边界和修改入口

| 改动 | 从哪里入手 | 依赖约定 |
| --- | --- | --- |
| 游戏菜单、原生卡牌、伴随进程 | [game/mod](../game/mod)、[game/bridge](../game/bridge)、[GameChannel](../app/src/game_channel.h) | 游戏插件与 Qt 通过 IPC 交换命令和状态。原生游戏对象留在插件内，跨进程传可序列化的数据。 |
| 房间操作、请求和会话 | [SpectateRoom.qml](../app/qml/SpectateRoom.qml)、[SpectateRoomSession.qml](../app/qml/spectate/room/SpectateRoomSession.qml)、[SpectateRoomRequest.qml](../app/qml/spectate/room/SpectateRoomRequest.qml)、[server/rooms](../server/rooms) | 界面发出用户操作，房间会话处理请求结果和成员状态，房间服务负责身份与权限判定。新增房间规则时先明确服务端权威状态，再处理界面反馈。 |
| 媒体和平台能力 | [app](../app)、[client](../client)、[engine](../engine)、[libratcast](../libratcast)、[server](../server) | CMake 的主要依赖方向为 app 使用 client，client 使用 engine 和 libratcast，engine 使用 libratcast，媒体服务也使用 libratcast。游戏房间号、Qt 控件和 Unity 类型留在各自的业务层。 |
| Windows 安装、测试更新和网站 | [game/installer](../game/installer)、[tools](../tools)、[website/spectate](../website/spectate)、[website/src](../website/src) | 安装器负责本机文件与进程，发布脚本生成发行产物，下载页消费发布信息。上游 React 站点和观战静态页分别验证。 |

完整文件清单见 [文件地图](SPECTATE-FILE-MAP.md)。新增目标或依赖时，先对照各目录的 `CMakeLists.txt`，通过已有目标和公开接口接入。平台调用按现有平台目录或适配入口放置，避免把 Windows 假设带进跨平台实现。

新增实现时沿用文件地图的职责目录。入口与装配保留在其模块入口附近，配套实现和测试夹具放到已有的通话、联系人、媒体或 QML 组件目录。QML 使用相对目录导入和资源路径，桌面与游戏内入口继续由 `Ratcast` 模块注册。移动文件时同时检查 CMake 源文件清单、打包脚本、测试入口和文档链接。验证 QML 时运行从 `app/tests` 递归发现的测试，再从构建产物启动桌面和观战入口。

### 共同仓库与 Spectate 专项

- 顶层 [CMakeLists.txt](../CMakeLists.txt) 控制 app、tests、bench 和 tools 等目标。[CMakePresets.json](../CMakePresets.json) 提供桌面、core、sanitizer 和 Android 配置。改默认值或新增目标时，核对选项关闭后哪些平台仍要构建。
- [external/librats](../external/librats) 是由 [.gitmodules](../.gitmodules) 声明的依赖。更新 gitlink 时在提交说明里写出依赖版本、API 影响、授权及相关构建证据。
- Windows 游戏内观战从 `game/mod`、`game/bridge` 进入 `app/src/spectate_window.cpp`。Qt 通用应用入口、媒体核心和跨平台打包仍与 ratcast 共用。改共享层时评估普通 ratcast 客户端、Spectate 伴随进程和服务端的已有调用者。

### 浮层组件之间的接口

房间根组件提供通话控制器、成员展示名和各角色的可见条件。通话浮层负责本地预览、远端摄像头、选中状态和切换计时，通过信号请求持久化位置、重新摆放或刷新成员。[通话浮层](../app/qml/spectate/overlays/SpectateSpeakerDock.qml)

通话和快捷聊天共用拖动手柄，房间工具栏、通话浮层与聊天窗共用图标按钮，工具栏提示由房间负责定位。[拖动手柄](../app/qml/spectate/controls/SpectatePanelGrip.qml) · [图标按钮](../app/qml/spectate/controls/SpectateRoomIcon.qml)

Windows 通过各窗口的 `objectName` 挂接，入口显式声明窗口角色和原生挂接策略。[Windows 入口](../app/src/spectate_window.cpp)

工具栏操作组接收原有通话控制器与房间角色，向房间回传悬停和录制请求。提示窗负责悬停延时，复制提示窗负责文案、宽度和退出动画，房间接收显示或尺寸反馈后更新原生窗口位置。房主批注窗接收批注模型及取帧时间的函数，将轨迹可见性反馈给房间快照。保留其原生窗口名和附着关系。[工具栏操作](../app/qml/spectate/room/SpectateRoomActions.qml) · [工具栏提示](../app/qml/spectate/overlays/SpectateToolbarHint.qml) · [房间提示](../app/qml/spectate/overlays/SpectateRoomToast.qml) · [房主批注窗](../app/qml/spectate/annotations/SpectateAnnotationSurface.qml) · [浮层组件测试](../app/tests/qml/spectate/tst_spectate_native_surfaces.qml)

游戏内完整聊天和快捷聊天接收同一个模型、草稿和错误。输入和发送通过信号交给房间根组件。快捷聊天自己维护预览队列和收起计时，点击预览时发出消息键。房间负责切换窗口和设定跳转目标，再调用完整聊天窗定位消息。[完整聊天](../app/qml/spectate/chat/SpectateChatWindow.qml) · [快捷聊天](../app/qml/spectate/chat/SpectateQuickChat.qml)

桌面客户端负责聊天侧栏的摆放、全屏与进房条件。侧栏根据自身可见性和主窗口激活状态设置已读，管理消息滚动、草稿输入和附件，并通过信号请求主窗口打开图片。原有译文继续使用 `Main` 上下文。[桌面聊天侧栏](../app/qml/desktop/DesktopChatPane.qml)

设备授权与来电弹窗共用桌面窗口的 Overlay，调用成员和通话控制器提交决定，通过信号请求主窗口提醒。移动这两类弹窗时沿用 `Main` 翻译上下文，并核对弹窗模态、首个待接来电和允许／拒绝的入口。[桌面身份弹窗](../app/qml/desktop/DesktopIdentityDialogs.qml)

桌面共享的选屏、切换、预览和画质设置使用通话控制器的原接口。实现集中后仍由同一个控制器管理共享请求的代次和取消，观战捕获通过原入口接入。[桌面共享实现](../app/call/media/call_sharing.cpp)

观众播放器为通话控制器提供视频输出，内部管理提交帧率、停滞检测和视频内容矩形。观众批注沿用同一个提交时间，房主批注仍由房间取共享时钟。房间决定可见条件、离房和虚拟观众返回，并转发图像资源请求。Windows 通过 `spectateViewerSurface` 找到这个窗口。[观众播放器](../app/qml/spectate/overlays/SpectateViewerWindow.qml) · [房间入口](../app/qml/SpectateRoom.qml)

主窗口管理导航、托盘、房间连接和窗口布局。首页自己管理房间码与昵称输入。共享目标选择器接收待选项并回传索引。质量面板渲染控制器的统计读数。三个顶端提示由一个组件统一管理叠放与超时，通过信号请求托盘提醒或入房。移动桌面 QML 字符串时保留 `Main` 翻译上下文。[首页](../app/qml/desktop/DesktopStartPage.qml) · [共享目标选择器](../app/qml/desktop/DesktopScreenChooser.qml) · [质量面板](../app/qml/desktop/DesktopQualityPane.qml) · [通知](../app/qml/desktop/DesktopNotices.qml)

桌面通话舞台管理画面、镜像、摄像头视图重挂接和共享预览。主窗口保留全屏状态和持久化的预览位置。普通／全屏控制栏通过信号请求主窗口开关侧栏、进入设置与退出全屏。邀请链接、成员静音和音量在房间侧栏维护。[通话舞台](../app/qml/desktop/DesktopCallStage.qml) · [房间侧栏](../app/qml/desktop/DesktopRoomSidebar.qml) · [普通控制](../app/qml/desktop/DesktopCallControls.qml) · [全屏控制](../app/qml/desktop/DesktopFullscreenControls.qml)

游戏内成员面板只展示成员和发出限制人数、昵称、摄像头和移出请求，房间仍负责鉴权和请求。辅助设置页负责自己的草稿和提醒勾选，房间负责保存状态和执行更新动作。IPC 轮询先按顺序分发命令，再发布房间生成的完整快照。[成员面板](../app/qml/spectate/room/SpectateMemberRoster.qml) · [辅助设置](../app/qml/spectate/settings/SpectateAuxiliarySettings.qml) · [游戏通信](../app/qml/spectate/room/SpectateGameBridge.qml)

入房表单接收当前昵称、人数和请求状态，发出加入、开房、昵称确认和人数变更信号。房间根组件负责房号规范化、可用性检查和会话生命周期。个人昵称校验由桌面表单、游戏 IPC 和成员面板的个人名字入口共用，负责草稿防抖、回包有效性和错误提示。成员面板提交的个人校验优先于普通草稿，离房时取消属于该面板的请求。房内昵称仍走房间会话并独立记录进行状态，避免其他房间操作的回包完成个人校验。[入房表单](../app/qml/spectate/room/SpectateRoomEntry.qml) · [昵称校验](../app/qml/spectate/room/SpectateNicknameValidation.qml) · [回归测试](../app/tests/qml/spectate/tst_spectate_room_entry.qml)

房间维护组件统一处理自动与手动检查、版本提示、进度轮询和卸载互斥。仅在更新进度页且下载任务进行中显示「后台静默下载」，点击后关闭设置，保持轮询。卸载、失败或下载结束保留「返回」。通过信号向房间请求打开提示或进度页、保存或清除跳过提醒。设置页和游戏 IPC 共用同一流程；安装器仍通过通话控制器启动，并在游戏退出后应用。修改这条路径时用模拟更新器验证页面状态、过期状态和启动失败，再用隔离安装事务验证实际文件替换和退出时机。[房间维护](../app/qml/spectate/settings/SpectateRoomMaintenance.qml) · [通话控制器的更新入口](../app/call/spectate_call.cpp) · [维护组件测试](../app/tests/qml/spectate/tst_spectate_room_maintenance.qml)

媒体会话持有流、节点和计时器。消息入口负责解析和分发，密封负责密钥的分发、轮转与开封，收帧负责帧处理与顺序交付，转发负责中继分配及路径反馈，播放同步负责汇合时钟和进度。流私有定义标明各对象的锁范围。修改共享状态时，沿所有使用者核对加锁顺序、时间基准和锁外回调。媒体测试共用内存网络与虚拟时钟，按基础会话、聊天与附件、转发、播放同步和密封组织。[消息入口](../libratcast/src/session/media/media_session_wire.cpp) · [密封](../libratcast/src/session/media/media_session_sealing.cpp) · [收帧](../libratcast/src/session/media/media_session_receive.cpp) · [转发](../libratcast/src/session/media/media_session_relay.cpp) · [播放同步](../libratcast/src/session/media/media_session_playout.cpp) · [流状态](../libratcast/src/session/media/media_session_stream.h) · [媒体测试夹具](../libratcast/tests/media_session/media_session_fixture.h)

客户端通话的连接和发布仍从 `Call` 进入，观看选择、接收订阅和声音混合在播放实现处理。Qt 控制器持有通话状态，通过同一接口提供设备、成员音量和统计。联系人协议实现集中编码、链接和密钥派生，成员状态由 `People` 管理。通话测试按连接与媒体场景分文件，共用夹具和现有用例名。[客户端播放](../client/src/call/call_playback.cpp) · [Qt 设备](../app/call/media/call_devices.cpp) · [Qt 成员音量](../app/call/media/call_hearing.cpp) · [Qt 统计](../app/call/media/call_statistics.cpp) · [联系人协议](../client/src/people/people_protocol.cpp)

群组的公开操作、群组消息和出席状态集中在群组实现里，继续使用 `People::State` 中的同一份账本和同一把锁。调整群组协议或状态时同时检查重置前后密钥、成员记录、跨设备同步及会合键更新。网络消息在锁内积累回调结果，释放锁后通知应用。[群组实现](../client/src/people/people_groups.cpp) · [联系人私有状态](../client/src/people/people_state.h) · [成员与群组回归](../client/tests/test_people.cpp)

设备配对实现集中管理设备链接、等待授权、身份接收和拒绝。它与联系人及群组共用账本、锁和锁外回调，主文件在刷新会合键、收到节点问候和断开时调用配对入口。配对的回归范围包括已请求后取消、迟到的授权、授权设备重新连接后的身份确认及落盘恢复。[设备配对](../client/src/people/people_pairing.cpp) · [配对回归](../client/tests/test_people.cpp)

### 各层的编码要求

| 层 | 开发要求 | 评审关注 |
| --- | --- | --- |
| C++ / Qt | 使用现有 CMake 目标和项目的 C++20、clang-format 配置。把资源所有权体现在对象生命周期里，说明 QObject 的父对象或明确持有者。异步回调要能随所属对象或会话结束而失效，跨线程访问按对象的线程归属处理。 | 关闭窗口、切换房间、进程退出时，定时器、窗口句柄和回调能否安全收尾。 |
| QML | 用属性表示可观察状态，用信号表达用户意图。请求生命周期沿用 `SpectateRoomRequest`，房间状态转换由会话层归并。界面派生状态随同一来源更新。 | 快速双击、加载中切页、超时后迟到响应、重复进房时，按钮和实际房间状态是否一致。 |
| C# / Unity | 在现有 BepInEx、Roslyn 和游戏运行环境约束下开发。把与 Unity 对象无关的序列化、数值和安装判定留在可独立测试的实现里。按原有游戏生命周期注册和释放事件。 | 游戏对象不可用、切场景、插件重载时能否恢复。新增依赖是否能随现有安装包加载。 |
| Node 房间服务 | 在 HTTP 边界校验输入与身份，在状态拥有者处统一执行容量、角色和租约规则。修改多步状态时明确每一步失败后可观察到的结果。 | 请求重放或并发时有无重复成员、错误授权或退出旧房间后继续收到旧状态。 |
| 构建和发布脚本 | 使用项目现有入口和锁定依赖。传入路径按字面路径处理，外部命令失败时保留错误并终止相关步骤。复用已有版本和校验值生成逻辑。 | 重试会写哪些目标，失败后保留哪个可用版本，哪些产物来自同一次构建。 |

新增依赖时在 PR 说明用途、现有实现为何无法满足、许可证和各发行目标的影响。第三方子模块调整单独说明来源和版本。新增持久化字段或公共接口时，同时说明缺省值、迁移和调用方影响。

### 新增依赖时怎么判断

- C++ 新头文件应能独立被包含，直接引入自己用到的类型声明。私有实现依赖放在实现文件或目标的私有链接集合。只有公开头文件或调用者需要的依赖才进入公开接口。
- 若 QML 需要原生能力，从现有 Qt 对象或信号接口入手。媒体库对应用层提供媒体接口，业务规则和游戏类型由应用或插件适配。评审中说明新增 CMake 链接的方向和对 Windows 之外构建的影响。
- 若发现必须调整当前边界，把调用者、替代放置位置、受影响平台和测试入口写入设计记录。规则能由目标声明或现有工具表达时，优先用代码和自动检查固化。

## 3. 交互与画面

- 安卓反馈先写入 [安卓问题记录](../mobile/android/ISSUES.md) 与 [仓库总表](SPECTATE-ISSUES.md)，两处使用同一编号。按 [安卓协作说明](../mobile/android/AGENTS.md) 登记首次失败和复测结果，实施过程与验证命令写入 [项目记录](../mobile/android/PROJECT-LOG.md)。
- 安卓观众默认以原比例完整显示。裁边铺满用场景缩放，保持视频组件尺寸和播放绑定。菜单和激光浮标可拖动，按安全区吸附并保存边和相对高度。物品和激光以当前变换后的视频矩形换算坐标。录音和摄像头入房后依次申请，由用户手动开启。房主经系统授权后由独立录屏前台服务维持共享，并通过系统回调调整实际尺寸。验证返回手势、切到游戏至少 120 秒、通知停止和电脑首帧。 [安卓项目记录](../mobile/android/PROJECT-LOG.md)
- 安卓观众的操作面板留在视频上层，默认接收房间语音和房主共享的音频。观战时点按定位物品，没有物品资料的位置保持安静。开启激光后拖动才画线。安卓房主游戏悬浮窗由当前共享生命周期管理，录音与摄像头从悬浮菜单操作，开启设备仍依赖安卓权限。录音硬件在安卓工作线程启动和停止，切麦不得等待硬件结束。 麦克风切换需等当前录音请求收到首批采样才显示开启。处理系统静音、无采样、权限失败和旧请求迟到。物品归属显示房主提供的角色名称，旧数据用角色键回退，效果按名称和颜色区分。验收须覆盖 Windows 与安卓、安卓两台手机、连续切麦和双向标注。
- 安卓房主游戏上的菜单和激光笔与安卓观众保持一致的图标和贴边手势，房主位置在安卓悬浮窗侧保存。浮标使用实际可显示的左右边缘，纵向位置保留系统安全区。每次创建房间默认高清，手选标准或超清仅在当前房间生效。息屏时隐藏浮窗、暂停房主帧与查卡。授权仍有效则解锁恢复，系统已撤销时保留房间、提供可关闭的恢复入口，由用户再次确认。观众隐藏或息屏时暂停可视渲染，保持最近一帧和播放器输入。仅在屏幕解锁且应用回前台时恢复显示。快速退出、回到前台和反复锁屏应覆盖实机。
- 安卓房主在开始共享前选择清晰度。Main.qml 持有当前房间的长边上限，标准 1800、高清 1920、超清试用 2560。三个档位最多 30 帧，原图较小不放大。授权和共享期间禁止切换。沿 [尺寸计算](../mobile/android/android/src/spectate/mobile/CaptureSize.java) 和 [安卓采集副本](../mobile/android/src/mobile_screen_capture.cpp) 检查横竖屏与旋转。副本基线 cbea99f，只由 mobile/android 的 CMake 构建，不能连带改变共用引擎。后续底层修复需评估同步。验证 [尺寸用例](../mobile/android/tests/CaptureSizeTest.java) 和安卓 Qt 夹具，再在真机核对画面诊断的输出尺寸、编码耗时、帧率和掉帧。超清异常停止时核对高清重试提示。
- [CaptureTransition](../mobile/android/android/src/spectate/mobile/CaptureTransition.java) 接收 ScreenShare 的尺寸、可见性和屏幕状态。横屏游戏进入竖屏桌面、隐藏或锁屏时，采集线程读到空尺寸即暂停，恢复时即使尺寸不变也重接新的读取器。授权撤销后仍须由用户确认新的系统授权。房主锁屏时给房间续租最多两分钟的额外 CPU 唤醒时间，解锁或离房就释放。用 javac 编译 CaptureSize、CaptureTransition、OverlayMenuLayout 和 [CaptureTransitionTest](../mobile/android/tests/CaptureTransitionTest.java)，运行 spectate.mobile.CaptureTransitionTest。真机核对原房间、授权、同尺寸回切和退出诊断。
- 安卓房间开始共享时可选择游戏声音。ScreenShare 只匹配 GameLauncher.GAME_PACKAGE 的 UID。与语音录制分开，共用异步音频适配器，设备无权限时仍可传画面。实测应在关麦、开麦和停止共享时分别对照游戏音、麦克风和其他应用的声音。
- 安卓房主 [GameOverlay](../mobile/android/android/src/spectate/mobile/GameOverlay.java) 只在共享中的当前房间显示房间号与复制操作。[OverlayChat](../mobile/android/android/src/spectate/mobile/OverlayChat.java) 通过 MobileActions 接收 ChatModel 新行，用原绘制层播放最多三行弹幕。输入时才创建可获得焦点的窗口，输入法候选区触摸不取消草稿。发送键和输入法共用单次请求号，MobileActions 在当前房间等待已连接的观众，最多 5 秒。CallController.say 接受后关闭输入框，失败可重试。该返回值仅代表本地提交。取消、锁屏和退房使旧请求失效。验证电脑发中文、手机回发、取消输入和跨房清理。
- [安卓大厅](../mobile/android/RoomLobby.qml) 持有输入草稿，page 来自 Main.qml，editName、checkUpdates 回传请求。连接、退房和房内禁止发起更新。安卓房主从 Main.qml 的 onHostDetailChanged 进入 [RoomSession](../mobile/android/src/room_session.cpp) 的 sendCards，房间线程用视频毫秒时间戳上传。限 64 KiB、间隔至少 205 毫秒，一个请求在途，只留最新替换。超时、429 和服务异常可补发一次，退出中止，停流清空。独立于 [SpectateMarks](../mobile/android/SpectateMarks.qml) 的激光轮询和动画时钟。验证运行 `qmltestrunner -platform offscreen -import mobile/android/tests/imports -input mobile/android/tests/tst_mobile_lifecycle.qml` 和 `node mobile/android/tests/check-card-route.mjs <识别结果数组.json>`。仅用测试导入路径运行夹具，真实包加载生产模块。
- 安卓房主恢复由 [RoomSession](../mobile/android/src/room_session.cpp) 持有。应用私有目录仅给当前房主保存临时媒体身份，私有设置保存租约、房间链接、原身份、服务和时间，禁止写到日志或提交。安卓 [CMake](../mobile/android/CMakeLists.txt) 在构建目录生成独立控制器，配置时核对共享控制器的身份初始化语句。新房间和观众不能继承上间房的身份。启动时 restoreHost 只对同服务且 35 秒内的记录尝试续租，服务端确认后才打开原房，核对新旧 peer 一致。正常关房、过期和拒绝清理记录。解锁立即刷新连接。恢复需用户再次授权录屏。
- [硬件编码器包装](../mobile/android/src/mobile_encoder.cpp) 将 GPU 输入编码、刷新和销毁串行交给专用线程。仅提交有所有权的 GPU 画面，输出按值返回发布线程。首帧允许 1600 毫秒，后续 900 毫秒，超时后禁止迟到回调。Main.qml 响应 encoderStalled，停共享保留房间，底层尚未完成释放时禁止抢占。使用桌面 Qt 配置 `cmake -S mobile/android/tests -B <测试目录> -DRATCAST_GENERATED_INCLUDE=<安卓构建目录>/ratcast/libratcast/include`，构建后运行 `ctest --test-dir <测试目录> -C Release --output-on-failure`，需要 Node。回归覆盖正常首帧、阻塞、异常退出、同房恢复、续租、快照合并及显式关房。实际设备仍要验证 GPU、系统回收、重新授权和首帧。
- 安卓自动查卡由 [画面读取](../mobile/android/src/mobile_capture_image.cpp)、[卡框及图鉴匹配](../mobile/android/src/mobile_card_recognizer.cpp) 和 [房主采集适配](../mobile/android/src/mobile_card_capture.cpp) 负责。用当前视频帧自动定位，并且沿用既有卡片快照和视频时间。识别使用单个低优先级后台任务，忙时跳过旧帧，保持采集与编码线程独立。仅在测试包显式提供本地索引时启用。两档图像的结果按位置合并，允许多个位置出现相同卡牌。用未点开的多牌画面验证，运行 mobile/android/tests/check-card-route.mjs 逐张检查悬停和点按。回归应同时验证横竖屏、小技能图标、压缩样本、误识别、切场清理及目标安卓设备端到端耗时。索引生成器见 [Android 工具](../mobile/android/tools/make-card-index.py)。受限内测可加 `--game-cache <游戏缓存> --title-font <中文字体>`，本地只读获取事件与怪物说明、立绘特征和中文名特征。商店和怪物分别沿用 event 与 monster，提供基础说明，不能据此推断当局加成。同名不同效果应拒绝猜测。构建后逐字节核对 APK 内索引，原图、字体和数据库不打包。
- 安卓悬浮控件的触发、拖动吸附、闲置收边和活动时展开由 [观众悬浮控件](../mobile/android/DockedTool.qml) 和 [房主悬浮窗](../mobile/android/android/src/spectate/mobile/GameOverlay.java) 分别维护。修改房主菜单尺寸时复用 [逻辑尺寸计算](../mobile/android/android/src/spectate/mobile/OverlayMenuLayout.java)，检查横屏、竖屏、大字号与滚动。停止共享只结束录屏，关闭房间另走退房。录屏资源在后台释放，清理完成前延后新一次授权。切换麦克风时保留房间混音和订阅，由 [安卓播放设备包装器](../mobile/android/src/mobile_speaker.h) 在音频工作线程启动、停止和恢复硬件。界面侧停止先撤销旧回调，房间关闭无需等待硬件关闭。用 [卡顿采样](../mobile/android/android/src/spectate/mobile/StallDiagnostics.java) 核对从 Android 主线程或 Qt 界面开始阻塞的时点，现场仅保留在本机后台诊断。
- 安卓房主在房间内按系统返回时，由 [SpectateActivity](../mobile/android/android/src/spectate/mobile/SpectateActivity.java) 把任务退到后台。Qt 窗口关闭事件也沿用该行为，包含尚未录屏、等待授权、共享中和停流后的状态。去游戏使用独立任务，关闭房间走明确的退出入口。验证开房后立即切换、回到同一房间、重新共享和显式关房。

- 房主和观众使用同一视觉语言。房主的结束共享和主持权限、观众的离开、虚拟观众的切回房主分别由角色决定。对照 [SP-069、SP-085、SP-091、SP-105](SPECTATE-ISSUES.md#L328)。
- 普通观众和虚拟观众通过 `SpectateRoom.qml` 显示同一套顶部工具栏、发言／摄像头和弹幕浮层。Windows 将观众的视频窗口铺到游戏所在显示器，按源画面比例显示。打开设置、聊天和摄像头时，观战视频窗口与其接收目标保持独立。查卡和激光笔的坐标使用实际视频内容区。
- 浮层检验贴边、收展、拖动吸附、鼠标移入移出、键盘退出及 Windows 减弱动效。图标、文字在实际卡框里看光学中心。图标用一个明确位置的悬停提示，按键可用时保留键盘焦点提示。[SP-050、SP-059、SP-065](SPECTATE-ISSUES.md#L274)
- Windows 观战工具栏的动效作用于控件内容，浮层收展时原生窗口一次更新尺寸。只有共享画面区域实际变化时才调整全屏视频窗口的位置和尺寸，层级更新由前台状态、游戏内原生窗口间的焦点切换和浮层可见性驱动。观众落笔时播放窗继续接收鼠标事件，三个浮层应保持在全屏播放窗上方。
- 通话浮层的展开状态归用户，发言只刷新内容。聊天保留中央对话和左下快捷入口，检查输入、焦点、短消息宽度和收到新消息时的显示。[SP-008](SPECTATE-ISSUES.md#L14) · [SP-065](SPECTATE-ISSUES.md#L310)
- 摄像昵称锚定实际视频内容的右上角，跟随当前选中的成员。游戏播放音量控制共享游戏声，房间人声在设置中统一调节。验收时从房主、普通观众两端检查音量和画面切换。成员列表内修改自身昵称沿用个人设置保存入口。房主修改别人的房内昵称须由房间服务检查房主身份，房内覆盖随成员租约释放。
- 物品、技能、遭遇查阅共用提示卡及数据结构。品质主要用框和数值颜色，悬停直接展示适用的升阶数列，当前冷却保留真实精度。怪物阵容悬停保持卡面原框，支持 Esc 或点击外部关闭。血条填充裁在金饰内槽，技能行居中。[SP-099](SPECTATE-ISSUES.md#L391) · [SP-110～122](SPECTATE-ISSUES.md#L402)
- 怪物详情随观战可用尺寸调整，窄窗可滚动。物品宽度由卡牌占格数与统一卡高决定，拥挤时先统一缩小再滚动。外框等比显示，插画按实际绘出的框内开口等比裁切。普通鼠标在视频、详情和浮层复用同一 Windows 指针路径，优先接受游戏暴露的原生系统指针，再使用本机游戏素材。核对全屏和窄窗中的卡面比例、悬停及点击尖端。
- 观战设置优先显示声音、个人与设备，再显示观看、共享和录制。更新、本机测试与诊断靠后，卸载在末行。声音区复用同一音量滑块样式。房间人声音量以播放器为单位保存，默认 100%，影响已有和后续语音流。首次使用新版会把旧设置里的 125% 迁移为 100%，其他已保存的音量照常读取，此后用户可再次手动选择 125%。游戏播放音量单独调节。通用 Ratcast 的成员音量设置独立保留。
- 顶部浮层的操作区保持固定布局。入房前的连接错误留在入口页面，通话状态放在右侧发言浮层，临时通知由独立浮层呈现。录制目录选择器使用同窗口 Qt Quick 弹层，以便与 Windows 观战置顶规则一起保持可见和可操作。
- 素材和效果优先使用可验证的游戏数据。核对来源、可用发行范围、缺失时的行为及没有 Bazaar++ 的设备。观众播放嵌入游戏客户区。工具栏、语音与摄像头窗、弹幕入口及其附属弹窗使用游戏拥有的顶层窗口，因此整屏采集包含它们，游戏窗口采集排除它们。窗口层级在初始化时固定，切换房间角色时复用现有窗口。房主的激光批注使用游戏拥有的顶层窗口，按住快捷键时由窗口同步逻辑定位本机笔尖，游戏保留键盘焦点。WGC 只采游戏窗，DXGI 兼容模式通过 Windows 采集排除隐藏批注浮层。同机虚拟观众的窗口排除屏幕采集，避免把播放画面重新采进房主的游戏流。[SP-001、009](SPECTATE-ISSUES.md#L7) · [SP-106](SPECTATE-ISSUES.md#L398)

### Windows 界面验收的顺序

在受影响的角色下从游戏菜单打开，对照 [Windows 窗口入口](../app/src/spectate_window.cpp) 确认浮层附着。依次检查显示、鼠标和键盘操作、窗口失焦／切回、关闭后的焦点，以及房间状态是否还与服务端一致。同时确认本机屏幕和房主游戏窗口采集的结果。检查房主控件是否在本机可操作且未进入共享，观众的视频是否填满游戏客户区，以及自己的工具栏与聊天是否叠在视频上。还要检查退出共享后再次打开设置和重新开房。缩小游戏窗口时，设置允许滚动。快捷键、主题、减弱动效或混合 DPI 只有在影响这些行为时加入当前验收，分别记录实际设备和配置。

真实观众入房时自动创建「大巴扎观战直播画面」。OBS 使用 Windows Graphics Capture 采集这个窗口。游戏内播放器和直播输出消费同一次解码，并复用同一条本地笔迹的点、颜色和淡出状态，以及当前悬停的物品详情。验收两种角色的笔迹、悬停进入和离开、切到 OBS 后视频继续更新、离房后窗口关闭。顶部工具栏、聊天和发言浮层使用各自的原生窗口。需要转播这些浮层时，用显示器采集验证观战游戏处于前台时的完整桌面合成。旧直播场景如按标题绑定窗口，需要重新选择改名后的窗口。

Windows 普通观众在游戏前台时检测同一登录会话中的抖音直播伴侣或 OBS 进程。它表示直播软件运行状态。房间控制提示的出现和保留设置，[直播提示面板](../app/qml/spectate/overlays/SpectateStreamHint.qml) 负责展示并发出关闭或停用信号。检查先开直播软件和先入房的两种顺序。「关闭」在本次观战内生效，「不再提示」保存在本机设置。验证离房、重新入房和重启后的行为。

## 4. 接口、错误与兼容

| 涉及的行为 | 实现和审查标准 |
| --- | --- |
| 网络请求 | 逐请求截止时间、区分连接失败和服务端拒绝、解析和字段校验、关闭时取消请求。网络恢复前后的旧回复、重复请求和并发操作都有明确结果。 |
| 房间状态 | 默认和硬上限为 4 人，包含房主。以服务端结果确认人数、移出及关房。只在需要的组件保留认证状态，日志保留匿名标识和阶段信息。 |
| 游戏与 Qt IPC | 明确动作、状态、必选字段、默认值、未知字段和消息大小。写入用现有原子替换模式，UTF-8 字节按最终编码测。跨版本测试覆盖缺字段、重复和较大的合法阵容。 |
| 卡牌和激光 | 使用同一实际视频内容区及媒体时间基线。切分辨率和画面布局后清理过期信息。一次临时取数失败可恢复，使用受控频率的诊断。 |
| 音视频 | 游戏本体 FPS、编码输出 FPS 和观众新帧 FPS 分开记录。直连与同一房间内的服务器兜底、迟到的观众首帧、转发拥塞恢复和被移出后的停流是核心回归。 |

Windows 游戏共享从 [画质配置](../app/call/media/spectate_stream_quality.cpp) 显式开启 protect_single_viewer_loss，经过 ScreenShareConfig、VideoPublisherConfig 传给本机 BitrateLimits。其他共享默认关闭。[发送流](../libratcast/src/session/media/media_session_stream.h) 在流锁内按订阅者保存压力与健康时间，换路即清除。仅多路直连且另一路最近 400 毫秒内有至少 1.5 Mbit/s 的正常吞吐样本时，单路受阻前 1.2 秒暂缓降速，随后到第 6 秒限制单次降速后的目标不低于 1.8 Mbit/s，当前更低时不会提速。已知上行瓶颈、转发、多路压力或持续拥塞仍可降速。用 MediaSessionTest 的 LegacySharing 和 GameShare 用例对照，再用两位观众分别验证单路限速和房主限速。共享仍使用一个编码器。

[观战窗口](../app/qml/spectate/overlays/SpectateViewerWindow.qml) 再次可见时，若提交计数不变，每 180 毫秒最多检查四次。每秒采样也会检查可见但未提交的窗口。[VideoView](../app/video/video_view.cpp) 的 refreshPendingFrame 仅在有新帧积压时唤醒渲染，不主动消费或重复计数。查日志时区分 spectateViewerSurface 与 spectateObsOutput，隐藏窗口 0 FPS 正常。Windows 固定像素读回测试应在 100% 缩放进程下验证，实际游戏另查高 DPI、反复切窗、直播窗口连续性。

批注发送在 [SpectateMarks](../app/qml/spectate/annotations/SpectateMarks.qml) 复用三个 SpectateRoomRequest，最多四段待发，按房间重置。sessionReset 通知输入层取消尾段。诊断对照发送接受、限速、失败、跳过和接收布局、时序丢弃计数。用 [协议](SPECTATE-WIRE.md) 对照新旧服务，不能把房间 HTTP 延时等同于视频丢帧。

Windows 游戏共享对采集与编码使用同一个帧率上限。低码率持续时复用 `SizeAdapter` 降分辨率，带宽恢复并稳定后逐级回升。验证同时检查真实出帧情况、接收尺寸、观众呈现帧率，以及摄像头开关期间游戏流是否连续。

Windows 房主共享先用 WGC 采集游戏窗口。接口报告可用仍需实测创建对象和首帧。WGC 创建失败时自动尝试通过 DXGI 从屏幕帧裁取游戏客户区，两种采集共用房主选择的帧率。成功切换后向房主短暂显示正在使用兼容采集。保持游戏完整位于启动采集时的横向显示器中。切后台、最小化、其他应用遮挡或切换输入桌面期间停止送出新游戏帧，恢复到可采集状态后继续。窗口局部采集的激光和查卡坐标以客户区为准。观众端沿用播放器的停帧检测显示「等待房主画面恢复…」，新帧到达后自动清除。录制仅游戏时使用同一类采集方式。[房主入口](../app/call/spectate_call.cpp) · [DXGI 实现](../engine/src/windows/desktop_duplication.cpp) · [观众播放器](../app/qml/spectate/overlays/SpectateViewerWindow.qml)

修改兼容采集时，分别检查故障系统的自动切换与实际出帧、本机 WGC 正常路径、不同窗口遮挡和恢复、显示器或桌面切换、游戏关闭、采集期间录制和观众的提示。DXGI 的窗口检查与显示器取帧由两个系统接口完成，遮挡检查并非原子操作。兼容方式启动时只在可确认的游戏客户区通过检查后送出画面。

Windows 游戏流关闭周期关键帧，使用加入、丢帧和解码失败触发的按需关键帧。接收方在参考链损坏时持续重试，发送方合并重复请求。AMF 的恢复关键帧必须能独立解码，AV1 需带序列头。回归验证新解码器能从请求的帧接起，并验证观众在一张参考帧及随后两张恢复帧丢失时仍能自行恢复。游戏播放队列保留一个传输修复窗口内成批到达的余量，兼容旧版高刷房主。排查时对比观众请求数、房主接收和转达数、实际发送关键帧数。

「下次共享画质」在开启共享时读取，默认 1440 行，可选 1080、720 行，源窗口更小则保持源尺寸。「共享帧率」默认 60 FPS，可选 30 FPS。房主开播后可以切换，复用 `spectate_game_share_config` 计算当前分辨率的码率档和尺寸自适应参数。编码线程先试开新编码器，再更新原视频流描述、码率上限和采集节奏，并发送关键帧。切换失败时保留当前设置。游戏本体、桌面共享、房间音频和游戏录像使用各自的配置。

| 观战帧率 | 1440p 上限 | 1080p 上限 | 720p 上限 | 高于 1080 行的码率下限与回升门槛 |
| --- | ---: | ---: | ---: | --- |
| 60 FPS | 默认 8 Mbit/s，可选 12 或 16 Mbit/s | 4 Mbit/s | 2.5 Mbit/s | 5／6 Mbit/s |
| 30 FPS | 4.5 Mbit/s | 2.8 Mbit/s | 1.8 Mbit/s | 3／3.6 Mbit/s |

「下次 2K 码率上限」仅在设置为 1440p、60 FPS 时显示。偏好保存在本机，开播时读取，已开播的房间在 30 和 60 FPS 之间切换时仍以开播时的偏好为准。切到 30 FPS 用该档原有码率，返回 60 FPS 时恢复房间的 2K 上限。日志分别记录配置的码率上限和实际发出的码率。

房间共用同一路编码，实际码率随链路调节。房主提示使用游戏视频的发送背压与观众路径的积压或过期，也采用现有媒体转发反馈中对应观众的背压与过期。多个观众时要求至少两人受影响，同一媒体服务器可承载其中多人。已选择 30 FPS 时停止提示。观众连续出现视频帧缺失或迟到时，在自己的界面看到提示。收发两侧分别等 5 秒稳定期，再累计 5 秒连续异常，每次共享或观看最多提示一次。测试应控制链路条件和画面内容，记录 60／30 FPS 的发送码率、呈现帧率和卡顿次数，并复核单一观众异常、多人走相同中继和捕获或解码变慢的情况。

公网媒体转发服务使用 `--forward-kbps 4000`，在约 5 Mbit/s 的实测出网上给音频、协议和重传留出余量。该参数为所有受码率控制的转发副本设置总有效载荷预算。每路份额按所有活跃转发副本的码率权重分配，房主还会根据实际各段的网络信号继续降码率。调整部署带宽时分别复核单观众、满房、以及人数变化后的画质恢复。通用 `ratcast-server` 省略参数时沿用随链路测量调节的行为。

Windows 真实房主优先向能直连的观众发送游戏画面。连接已经由服务器中转的观众经同一个指定媒体服务器获取视频。房主上行无法承担多份副本时，可以把更多观众交给该服务器，服务器为其复制同一路视频。房主恢复直连并且上行可用时回到直传。只使用房间指定的服务器作为游戏视频转发者。已有的密钥、入房权限和订阅不因媒体路由变化而放宽。

双栈房间在原邀请之外提供同一媒体进程的 IPv6 入口。房间服务只在配置 `SPECTATE_MEDIA_IPV6_ENDPOINT` 时下发双栈邀请。IPv4 和 IPv6 须绑定同一个媒体节点、同一个端口，并可分别从公网到达。任何启用该配置的发布先验证 IPv4-only、IPv6-only、双栈和两端地址族不相交四种连接，复核旧包仍能拿到单地址邀请。此配置还需要房间 HTTPS 服务对 IPv6 用户可用。

观战房间可独立使用现有 UPnP／NAT-PMP 临时端口映射。正常直连继续由 librats 会合探测。连接仍走中继时，只向经房间目录批准的同房成员交换少量可达候选地址，并由客户端重新试连。候选只接受数字形式的公共端点，按成员限频，尝试成功后由现有加密节点身份和媒体选路确认。关闭房间随节点停止端口映射。记录直连、转发、连接切换和画质时，分别观察连接路径与视频转发副本。

转发服务器恢复时，房主可响应仍在订阅的观众的关键帧请求，向当前服务器限频重发完整转发列表。复用已有转发与关键帧控制消息。复核混合直连和转发、转发连接先于控制链路断开、房主上行受限、以及同房其他观众继续播放。

观众进入房间后，Unity 暂时关闭本机游戏音频，伴随进程继续播放房主的游戏声和房间语音。离房、被移出、伴随进程退出或插件卸载时恢复入房前的本机音量。游戏声音与房间语音分别选择是否录制，新配置默认两者均包含，已保存的选择由用户设置保持。

游戏内房间人声的播放默认音量为 100%，以已保存的房间人声设置为准。仅游戏内通话的人声使用 40 毫秒接收缓冲下限，仍由播放器按到达时间自适应。回声消除优先参考系统播放。通话确实在播声音且回采超时或持续静音时，切到播放器实际送出的混音，直到下次打开麦克风再选择系统参考。人声复核分别比较按时与迟到的音频帧、补音及播放延迟，共享游戏声音另行核对音画同步。

人声缓冲对照复用 [ratcast-room](bench.md#how-to-measure) 和 `ratcast-netsim`。接收端使用 `--voice-min-delay 0` 复现原默认，使用 `--voice-min-delay 40` 复现游戏内候选下限。保持发送端音源、编解码和代理参数一致，记录 `voice_late`、`voice_concealed_ms` 和 `voice_latency_p50_ms`，并核对代理实际转发了音频。合成音源和单机网络模拟用于测断续与延迟，真实跨网双机用于复核听感。

房主和观众从同一「观战设置」入口复制诊断日志，复制时间使用 UTC，保留当前角色和版本。由 `CallController::copySpectateDiagnostics` 刷新媒体采样、读取当前进程的日志并写入剪贴板，`spectate_diagnostic_tail` 使用白名单挑选排查所需的媒体行。新增日志类别时先检查其是否可能包含房间链接、昵称、聊天、设备名或用户路径；回归分别检查导出信息和隐私过滤。

观战全屏层可用 `VideoView.upscaleClarity` 在放大时增强亮度边缘。它是观众端渲染选项，复核时用同一视频和显示区域比较开关，分别记录渲染帧率与转发丢帧。Windows 共享视频及游戏声音使用相同的 300 ms 投递期限。测试时把投递期限、实际播放缓冲和观察到的卡顿分开记录。
| 编码器 | 分别验证单位时间的码率、帧间隔变化后的关键帧数，以及高复杂度输入能否逐帧解码。码率用例需要给量化留出可调空间，高噪素材继续用于无丢帧和解码验证。 |
| 增量与旧配置 | 明确已保存的视频参数、设备、快捷键、旧版本和空值。操作失败时保留可用的旧状态，重试路径带有结束条件。 |

### 跨进程改动的验收

- 修改游戏与 Qt 之间的消息时，沿发送端、IPC 适配层、消费端核对字段、字节限制和失败回退。卡牌快照从 [C# 编码](../game/mod/CardSnapshotWire.cs) 查到 [Qt IPC](../app/src/game_channel.h) 和 QML 消费入口。涉及双方共同解释的行为时，更新 [共享夹具](../app/tests/spectate-wire.json) 及相关 C#、C++、QML 测试。
- 改房间 HTTP 状态时，检查服务端响应与 QML 的成功、拒绝、超时和退出路径。回归用例至少覆盖本次改变的权限或状态转换。
- 改协议、配置字段或升级行为时，在 PR 写明旧版本读取新数据、新版本读取旧数据的预期，以及实际验证过的版本组合。

Windows 游戏内助手的桥接需同时满足窗口权限和游戏音频隔离。用其他进程作为启动父进程时，先核对与桥接的登录会话、完整性级别和权限提升状态，避免助手继承不同权限。直接由桥接启动时，保留游戏进程树的音频检查，避免采集到助手自己的播放。排查启动问题时从 BepInEx 核对桥接选用的父进程路径、进程创建错误和助手退出码，再检查窗口挂接。

### 混合版本与恢复矩阵

| 链路 | 每次涉及兼容变更时列出的数据组合 | 保留的结果 |
| --- | --- | --- |
| Unity 与 Qt | 当前写端→当前读端，旧快照→当前读端，新增可选字段→旧读端。 | 旧字段和默认值保持预期。畸形快照保留最近有效状态，UTF-8 大小按最终载荷判断。 |
| Qt 与房间服务 | 旧客户端与新服务，新客户端与旧服务，双方新版。只填受影响与项目拟支持的组合。 | 在 PR 写明允许、降级或明确拒绝的结果。保留退出、租约和成员权限的证据。 |
| 安装器与更新器 | 干净目录、旧版应用新版、同版、已有新版、替换时文件占用。 | 阶段区分下载、替换和启动。防降级生效，替换失败保留旧安装，后续可重试。 |

共享夹具通过只说明已覆盖的契约。记录旧版二进制或双机实测时，另外写出受测版本和部署顺序。现行兼容细节对照 [跨进程协议](SPECTATE-WIRE.md)、[安装事务](../game/installer/PluginInstall.cs) 和 [测试更新器](../game/installer/TestUpdater.cs)。

房主手动开启游戏声音共享。支持按进程环回的 Windows 继续使用游戏进程树隔离。内部版本低于 20348 时，经房主确认后采集 Windows 默认播放设备；该设备上的其他应用声音也会进入游戏音轨。兼容采集期间暂停观战助手本地播放，房主麦克风按原状态运行。关闭、发布失败、音源结束或离房时恢复本地播放。「检测游戏声音」探测同一条采集路径，诊断白名单保留阶段、系统内部版本和可用的 HRESULT。

### 状态、性能和诊断

- 异步操作从发起时就确定所属会话，处理结果前确认它仍然有效。参考 `SpectateRoomRequest` 对当前请求对象的比对和取消逻辑。关闭房间、切换角色和重连时，逐项确认哪些状态随旧会话销毁，哪些用户偏好需要保留。
- 持久化和跨进程变更按读者、写者、失败恢复三个方面验收。记录谁写入、谁读取、何时生效，检查旧字段、部分写入、重复命令和未知值。协议字段以 [协议说明](SPECTATE-WIRE.md) 为维护入口。
- 采集、编码、传输或渲染的高频路径增加工作时，记录相同场景下的修改前后数据。按受影响入口检查帧率、耗时、队列积压或内存。把采样场景、分辨率、角色和设备一并写入证据。
- 日志记录动作、阶段和可关联的匿名标识。对重复异常限制日志频率。令牌、私聊正文和用户本地路径按诊断需要控制记录范围，提交公开证据前清理敏感内容。
- 排查观战卡住时，将播放器输出和窗口场景提交分开采样，结合前台可见性判断窗口计数。激光测试记录激活来源、摄像头状态和按住／松开的实际覆盖。播放队列超限时，优先保留当前已收到的关键帧，按最少操作恢复解码。

## 5. 最小验证矩阵

先用单元测试验证可独立运行的逻辑，再按改动范围补契约或集成测试。涉及真实窗口、游戏原生对象或跨设备媒体链路时，用实机覆盖该入口。修复可稳定复现的回归时，在能捕获问题的最低测试层保留用例。

按受影响入口选择检查，发布说明标注执行结果与待验收项。截图区分真实对局、单机多个身份和测试夹具。

| 修改范围 | 基础检查 | 需要时补充 |
| --- | --- | --- |
| Qt 浮层、悬停和布局 | 在测试进程中设 `QML_XHR_ALLOW_FILE_READ=1`，运行 `qmltestrunner -input app/tests`，覆盖组件加载、激光、查卡和房间请求。 | Steam 游戏内点击观战，检查窗口化与无边框、宽窄窗口、DPI 和切回游戏。房主、普通观众、虚拟观众至少查受影响的两类。 |
| Node 房间、权限和批注 | `node --test server/rooms/annotations.test.mjs`，在临时端口跑权限与房间状态变化。 | 弱网、退出再入房、满员、踢出及其他观众连续播放。 |
| 卡牌数值与素材 | 品质对比 C# 测试以及 QML 说明渲染。实时数据回归以可核对的游戏版本与场景为准。 | 对照至少一个物品、一个技能和一套怪物阵容。检查无变化的冷却、升级箭头、附魔快捷键、无缓存设备。 |
| 采集、声音和录制 | 构建受影响的 C++ 目标，跑相关 CTest。录像检查容器、分辨率、音轨组合、停止后是否可播放。 | 新配置 1080p／MP4，用户自选 720p／MKV 等仍可恢复，默认录制双方房间语音。实际游戏窗口和双设备复核。 |
| 安卓独立 APK | 从 `mobile/android` 配置和打包，核对包名、签名、SDK、ABI，以及当前差异范围。 | 按 [安卓验证表](../mobile/android/PROJECT-LOG.md#3-验证表) 验证启动、双向出画、切回游戏后的续租和停止共享。 |
| 官网与更新 | 在 `website/` 运行 `npm ci` 和 `npm run build`。观战下载页复核宽窄屏和真实下包，比较页面版本、ZIP 内版本、更新清单及哈希。 | 核对低版提示、默认不勾选的「不再提示」、手动检查、正常退出后替换、旧渠道和损坏包。 |

### CI 与实机证据

| 门禁 | 触发及验收 |
| --- | --- |
| Windows 安装产物 | [CI 工作流](../.github/workflows/ci.yml)的 `Spectate Windows package` 检查 PR 和主分支变更。涉及界面、应用依赖、构建、部署脚本或 CI 时，构建轻量 Windows 应用并执行 `cmake --install`，用隔离配置分别启动桌面和观战入口。缺失运行库、QML 组件、图像资源和绑定错误会使检查失败。发布工作流复用同一脚本检查带完整编解码器的产物。 |
| 文件迁移与文档 | 复核 CMake 注册、QML 导入、资源路径与测试发现。[`check-spectate-links.py`](../tools/tests/check-spectate-links.py) 比较基线和 `HEAD`，检查新增的坏链接和被文件移动或删除影响的相对链接。 |

已有 Windows 临时安装目录时，可执行 `pwsh -NoProfile -Sta -File tools/tests/test-spectate-windows-package.ps1 -InstallDir <安装目录> -LogDir <诊断目录>`。观战入口使用空白 WinForms 窗口和真实 IPC 快照判定已启动。游戏内焦点、采集、播放和多机仍按各自的验证范围记录。

[CI 工作流](../.github/workflows/ci.yml)提供 CMake／CTest、Linux Qt 和 QML、Windows 房间与安装契约，以及 clang-format 检查的命令。C# 测试跟随 CI 使用 Roslyn `csc.exe`。改安装和更新事务时，对照 CI 的参数运行 [安装事务测试](../tools/tests/test-spectate-install.ps1)。Windows 游戏内焦点、采集排除和跨设备音视频需单独记录实机结果。

### 按当前工作流选择证据

| 工作流或 job | 触发与验证范围 | 评审时怎么用 |
| --- | --- | --- |
| `ci.yml` 的 `libraries`、`windows-media`、`macos-media`、`sanitizers` | 多平台库、Windows vcpkg 媒体构建、macOS 媒体应用及 sanitizer。 | 核对受影响目标在对应平台的构建与 CTest。失败需比对相同环境的基线。 |
| `ci.yml` 的 `app`、`spectate-contracts` | Linux 的视频绘制、Qt IPC 和 Qt Quick，以及 Windows 的 Node 房间、Roslyn 契约和隔离安装事务。 | 查日志里实际执行的子项。Qt Quick 读取共享夹具所用的 `QML_XHR_ALLOW_FILE_READ=1` 只在测试进程内设置。 |
| `ci.yml` 的 `format` | 对仓库跟踪且属于指定 C/C++ 扩展名的文件执行 clang-format 检查，排除 `external/`。 | 本地有相同版本时按工作流复现。报告实际格式检查的结果。 |
| [website.yml](../.github/workflows/website.yml) | React 站点用锁文件构建，符合部署条件时由 `main` 发布到 GitHub Pages。 | 记录对应 PR 的构建结果。观战下载和在线更新链路按第 6 节单独验收。 |

本地跑 Node 房间契约时，测试在回环地址的临时端口启动，使用独立状态和可注入时钟。Qt 测试命令从 CI 的工具链和工作目录复现。Windows 游戏依赖、GPU 编码、实机窗口或双机音频缺失时，写出具体条件。红色检查先分辨环境、已有失败和新回归。仅在相同测试与环境下有基线证据时，记录为已知失败并关联问题。例如 [问题记录](SPECTATE-ISSUES.md) 中 SP-139 的编码失败有独立结论。

### PR 合并前检查

每次评审以改动能否改善代码库质量为准。正确性、权限、兼容、依赖违规和关键验证缺失是阻塞项。已有规则覆盖的格式问题交给自动检查，个人风格偏好作为可选建议。跨房间服务、IPC 或媒体层的改动请熟悉相关模块的维护者复核受影响的边界。

- **范围**　说明改动目标、涉及入口和关联问题编号。跨模块变更按能独立理解和验证的范围拆分。
- **设计**　指出状态归属、依赖方向和兼容约定。评审检查旧回复、重复操作、窗口关闭或进程退出后的状态收尾。
- **证据**　记录实际执行的命令和结果。实机验证写出版本、场景和受测角色，未跑或未通过的项保留原因。
- **交付**　核对问题记录、设计或文件地图是否需要同步。发行改动附版本和校验证据。

### 测试应该证明什么

| 测试层 | 要证明的行为 | 典型证据 |
| --- | --- | --- |
| 单元与组件 | 最小逻辑在正常值、边界值和错误输入下都可预期。 | 一条具体断言对应一个可观察结果，修复前用例能复现问题。 |
| 契约与集成 | 不同进程或语言对同一字段、状态和错误的解释一致。 | 同一份夹具通过相关 C#、Qt 和 QML 测试。HTTP 用例通过真实路由验证授权和状态转换。 |
| 包级冒烟 | 从实际生成的安装包能完成首次启动和核心路径。 | 记录包版本、提交或哈希，安装后通过游戏菜单打开观战，再完成开房、观看和退出。 |
| 实机回归 | 窗口、采集、输入设备和跨设备传输符合预期。 | 记录游戏与客户端版本、房间角色、窗口模式和设备组合，附现象或日志。 |

修复超时、并发和乱序问题时，用可控的回调、时钟或测试输入驱动顺序。优先断言最终状态和副作用次数。测试应能定位是哪一步失败，重试结果仍需保留首次失败的证据。发布冒烟的测试记录应与实际分发版本对应。

### 按改动类型准备 PR

| 改动示例 | 评审材料 | 最低验证证据 |
| --- | --- | --- |
| 修改踢出成员后的界面 | 说明服务端什么时候确认移出、观众什么时候停流以及超时怎么显示。 | 房间 HTTP 测试覆盖权限与状态变化，QML 测试覆盖旧响应，实机记录被移出和其他观众继续播放。 |
| 给卡牌快照添加字段 | 列出生产者、消费方、字段缺省值和旧版本组合。 | 更新适用的共享夹具，核对 C# 编码、Qt 读取和 QML 展示，记录至少一种真实卡牌场景。 |
| 修改 Windows 浮层或采集排除 | 说明窗口创建、焦点恢复和窗口句柄失效时的处理。 | 组件回归加 Windows 游戏内验证，注明窗口模式、缩放、共享角色和观察到的采集结果。 |
| 调整安装路径或升级流程 | 说明替换顺序、已有版本判定和失败恢复。 | 运行安装事务测试，核对旧版升级、文件占用和包校验。发行时另记录实际下载与启动版本。 |

PR 描述可用以下结构。验证结果按实际填写，保留未执行和未通过的项目。

```markdown
## 变更与关联问题
- 用户可观察的行为
- 问题编号及受影响入口

## 设计与兼容
- 状态由谁维护，变更跨过哪些边界
- 旧版本、失败、退出和重试时的行为

## 验证结果
- 自动检查命令及结果
- 实机版本、设备、角色、场景及结果
- 待复核项及原因
```

合并前确认本次改动的阻塞项已处理。必需实机项未通过时保留未通过状态。仅在无法取得环境时，将对应项记为待复核，并在问题记录与 PR 中写明仍缺少的证据。

## 6. 发布和交接

- 从已验收的提交打包，为有内容变化的测试包分配递增版本。用 [统一发布脚本](../tools/release-spectate.ps1) 从一个版本生成独立 EXE、备用 ZIP、下载页和更新清单。每次执行使用独立候选目录，ZIP 内的 `source-commit.txt` 须匹配源码提交。EXE 包含同一个 ZIP，`release.json` 记录提交和两份安装包的 SHA-256。验收完成后可用 `-UseStagedBuild -StagedArchive` 发布同一个 ZIP，并重新生成相同的 EXE。更改这段流程时运行 [并行发布回归](../tools/tests/test-spectate-release.ps1)，实际安装验证传入 `-Archive` 和 `-StandaloneInstaller`。
- 只更新观战下载页时，用 `tools/release-spectate.ps1 -Version <公网当前版本> -PageOnly -PublishHost <SSH 主机>`。省略发布主机可在本地生成候选。发布器在锁内核对现行清单版本，先提交带哈希的演示视频和封面，再替换页面。首发新媒体路由时先验证 Nginx 的 MIME 类型、分段响应及缓存，随后回查页面和媒体哈希，以及现行清单与安装包。
- 安装和更新阶段先检查现有版本、安装目标、依赖加载器和完整哈希。退出游戏和相关助手后应用，失败可恢复。测试至少覆盖干净安装、已有新版、旧版升级和中途文件占用。[SP-030、SP-082](SPECTATE-ISSUES.md#L238)
- 对公网先核查对象和完整包可访问，再更新公开版本指针。用旧版检查发现新版、同版本检查无升级、本机安装结果与发布清单一致三条证据收尾。
- 面向用户交付的插件版本在合并后同步上线官网、EXE、ZIP 和游戏内检查更新。检查公网下载页、安装包及更新清单是否引用同一版本，完成后在问题记录中注明发布日期与验证结果。涉及服务端的版本同时验证部署和兼容性。
- 官网域名、下载文件名和更新地址改动时，核对现有客户端保存的地址、HTTP 跳转、DNS 与证书。安装目录和设置标识关乎覆盖安装与旧配置读取，变更时需要独立验证迁移。
- 用户正在开房时按现有更新器的等待流程处理。安装状态区分已下载待应用、已写入磁盘和新版已启动。
- 开发产物放在忽略目录或临时目录。仓库保留必要的源码、可复现脚本、测试小样、授权素材和文档。审查报告和截图链接标明来源及复核范围，历史问题记录保留原结论与后续变化。

安装器和实际更新入口在持有安装互斥锁时先检查中断状态。旧插件目录的恢复副本放在 BepInEx 目录下、插件扫描路径之外。若活动目录缺失且游戏已退出，先恢复旧目录，再检查新包或渠道版本。若新目录已完成原子换入，继续以活动目录为准。回归需要分别覆盖这两个磁盘状态，以及恢复后拒绝损坏包和降级。只检查更新的入口保持只读。

设置内卸载需要二次确认。由 BepInEx 根目录的更新器持有安装互斥锁，等待游戏与观战助手退出，再移除 `plugins/BazzarSpectate` 及其回滚副本。保留加载器、其他插件和目录外的用户文件。卸载前检查目录链接，测试夹具确认退出前文件仍在、退出后能重新安装，且外部文件未被删除。

### 三条发布路径

| 路径 | 现有入口 | 验收及失败处置 |
| --- | --- | --- |
| ratcast 多平台产物 | [release.yml](../.github/workflows/release.yml) 构建 Windows、Linux、macOS 和 Android。主分支执行保留构建产物，`v*` 标签发布 GitHub Release。 | 逐个平台核对日志、产物与版本。标签发布前确认关联提交和所有打包检查。 |
| React 站点 | [website.yml](../.github/workflows/website.yml) 打包 `website/dist`，GitHub Pages 部署消费该产物。 | 验证受影响的站点路由和构建产物，确认对应部署状态。 |
| Spectate 游戏插件、官网与在线更新 | [统一入口](../tools/release-spectate.ps1) 调用 [构建脚本](../tools/build-game-mod.ps1) 和 [测试清单脚本](../tools/publish-test-update.ps1)，输出版本化本地候选目录。显式提供发布主机后，由 [站点发布器](../tools/publish-spectate-site.py) 在远端验包、替换对象与公开文件，再由入口回查公网版本和哈希。 | 候选包先独立装机。发布后比对同一版本的页面、ZIP、清单和 SHA-256，实际执行旧版发现新版与同版不更新。旧域名的下载页面可以重定向，依赖旧地址的更新器需要清单与对象直接响应，按 [Nginx 配置](../server/deploy/spectate-download.nginx) 单独核查。远端依次替换多个公开文件，清单最后切换。中途失败时分别查公网三个端点，再判断重试或恢复。 |

发布器拒绝用更低版本替换在线清单，也拒绝同版本换成不同清单。客户端同样校验版本并防降级。用户已装入有问题的新版本时，按现有递增版本机制出修复包并验证升级；单纯将网站指针改回旧清单无法让这些客户端自动降级。研究或代码审查可先验证本地产物和历史证据，公网动作取决于本次任务的发布范围。

### 安卓内测更新

安卓通道与 Windows 独立。[AppUpdates](../mobile/android/android/src/spectate/mobile/AppUpdates.java) 管理前台大厅提示，启动时检查一次，允许手查。离开大厅只取消检查和界面回调。用户点「后台下载」后，[下载服务](../mobile/android/android/src/spectate/mobile/UpdateDownloadService.java) 使用 dataSync 前台服务，和检查任务共用串行线程，避免清理正在写入的文件。[下载状态](../mobile/android/android/src/spectate/mobile/UpdateTransfer.java) 只在主线程访问，按任务编号丢弃取消后的旧回调。大厅可手查进度、隐藏或明确取消，完成后只在前台大厅请求安装确认。进程终止后重新检查会复核完整缓存，未完成的下载需重试。用 [下载状态测试](../mobile/android/tests/UpdateTransferTest.java) 和 UpdateReleaseTest 核验任务切换与包完整性。[清单](../mobile/android/android/src/spectate/mobile/UpdateRelease.java) 限定 HTTPS 同源，只有版本码、版本名、字节数、SHA-256。用 [UpdatePackage](../mobile/android/android/src/spectate/mobile/UpdatePackage.java) 复核签名、包名和版本，私有缓存经 FileProvider 只读交给系统。拒绝授权或取消安装可手查继续。0.1.15 及以下须手动覆盖一次。权限设置参考 [Android PackageManager](https://developer.android.com/reference/android/content/pm/PackageManager#canRequestPackageInstalls())。

- 递增 CMake 项目版本与安卓版本码，配置 `SPECTATE_ANDROID_UPDATE_KEY_FILE` 指向仓库外 64 位小写十六进制内测访问码。未提供时禁用检查。保管原签名证书和密钥，禁止提交。嵌入 APK 的访问码可提取，不等于用户身份认证，含图鉴索引的内测包不开放匿名下载。
- 首次开通经授权后在部署机运行 [enable-preview.py](../mobile/android/tools/enable-preview.py)，标准输入提供访问码。只给正式域名加独立 include，若重装官网配置需保留该 include。备份原站点并通过 nginx -t 后平滑重载。核对免凭据 403、原页面和桌面清单哈希。
- 配置 ANDROID_HOME 和 JDK。`python mobile/android/tools/publish-preview.py <已签名APK> <访问码文件>` 只检查。经授权加 `--host <SSH主机>` 发布，`--stage-only` 仅上传验包。服务端锁内拒绝降级和同号换包，HTTPS 回读完整 APK 后再切清单。出现异常先停更，再发更高版本。用生成的 UpdateChannel.java、UpdateRelease.java 和 [JVM 测试](../mobile/android/tests/UpdateReleaseTest.java) 编译后运行 `spectate.mobile.UpdateReleaseTest --online <版本码>`，再用真机验证取消、授权、覆盖和保留配置。

### 发布前按顺序核对

1. **构建可追溯**　记录提交、发行版本和产物哈希。核对 ZIP、下载页和测试更新清单引用同一个版本。
2. **安装可恢复**　验证已有新版、干净安装、旧版升级和文件占用。更新失败时核对旧版本能否启动、配置能否继续读取。
3. **真实包能运行**　从将要分发的包安装，经游戏菜单启动，完成受影响的核心场景。涉及服务端兼容时，按设计记录覆盖旧客户端仍在使用的组合。
4. **公开指针最后切换**　先验证上传对象的可访问性和哈希，再切换下载或更新清单。切换后用旧版和同版分别验证升级判定。
5. **回退依据可查**　保留上一个可用包及其校验证据。发现安装失败、核心链路中断或兼容性回归时，先暂停扩大分发，按设计记录检查旧包、服务端和现有用户配置能否组合恢复。

## 7. 上游实践与在本项目的落点

### 从上游入口追到执行记录

| 上游 | 贡献到发布的核查路径 | 对本项目的补充 |
| --- | --- | --- |
| VS Code | [贡献入口](https://github.com/microsoft/vscode/blob/main/CONTRIBUTING.md) → [构建与贡献说明](https://github.com/microsoft/vscode/wiki/How-to-Contribute) → [目录与环境](https://github.com/microsoft/vscode/wiki/Source-Code-Organization)及[导入检查实现](https://github.com/microsoft/vscode/blob/main/.eslint-plugin-local/code-import-patterns.ts) → [测试分层](https://github.com/microsoft/vscode/wiki/Writing-Tests) → [PR 工作流](https://github.com/microsoft/vscode/blob/main/.github/workflows/pr.yml)与 [Linux 测试 job](https://raw.githubusercontent.com/microsoft/vscode/main/.github/workflows/pr-linux-test.yml) → [候选版验收](https://github.com/microsoft/vscode/wiki/Endgame-testing-and-verification)与[发布分支和 tag](https://github.com/microsoft/vscode/wiki/Release-Process)与[产品发行流水线](https://github.com/microsoft/vscode/blob/main/build/azure-pipelines/product-release.yml)。 | 写清运行环境、测试证据和成品冒烟的对应关系。把候选包的验收步骤写到其他维护者能复现。 |
| Kubernetes | [贡献入口](https://github.com/kubernetes/kubernetes/blob/master/CONTRIBUTING.md) → [PR 流程](https://www.kubernetes.dev/docs/guide/pull-requests/)与 [OWNERS](https://www.kubernetes.dev/docs/guide/owners/) → [staging 边界](https://github.com/kubernetes/kubernetes/blob/master/staging/README.md) → [Makefile](https://github.com/kubernetes/kubernetes/blob/master/build/root/Makefile)与[测试分层](https://www.kubernetes.dev/docs/guide/contributing/) → [集成](https://github.com/kubernetes/test-infra/blob/master/config/jobs/kubernetes/sig-testing/integration.yaml)与[一致性 job](https://github.com/kubernetes/test-infra/blob/master/config/jobs/kubernetes/sig-testing/conformance-e2e.yaml)与 [Prow/Tide](https://github.com/kubernetes/test-infra/blob/master/config/prow/config.yaml) → [发行周期](https://github.com/kubernetes/sig-release/blob/master/releases/release_phases.md)、[发布基础设施](https://github.com/kubernetes/release)和[混合版本政策](https://kubernetes.io/releases/version-skew-policy/)。 | 将模块复核、契约测试、自动检查和发布阻塞项连起来。写明跨版本组合与恢复条件，保留失败证据。 |
| Airbnb JavaScript | [规则、团队改编方式和包目录](https://github.com/airbnb/javascript) → [包入口及测试脚本](https://github.com/airbnb/javascript/blob/master/packages/eslint-config-airbnb/package.json)与[规则用例](https://github.com/airbnb/javascript/blob/master/packages/eslint-config-airbnb/test/test-base.js) → [Node 与 ESLint CI 矩阵](https://github.com/airbnb/javascript/blob/master/.github/workflows/node.yml) → 同一包的发布前检查与[版本变更记录](https://github.com/airbnb/javascript/blob/master/packages/eslint-config-airbnb/CHANGELOG.md)。 | 成熟约定要落到可运行的检查，同时让文档、规则、测试和发布记录能相互核对。 |
| Google Engineering Practices 与 Style Guides | [作者指南](https://google.github.io/eng-practices/review/developer/)和[评审指南](https://google.github.io/eng-practices/review/reviewer/)分别面向提交和审批。[C++ 指南](https://google.github.io/styleguide/cppguide.html)补充头文件和直接依赖规则。公开 [Style Guides](https://github.com/google/styleguide) 按语言组织，提供 [PR 模板](https://github.com/google/styleguide/blob/gh-pages/.github/PULL_REQUEST_TEMPLATE.md)和 [Jekyll 配置](https://github.com/google/styleguide/blob/gh-pages/_config.yml)。Engineering Practices 另外公开 [Pages 发布工作流](https://github.com/google/eng-practices/blob/master/.github/workflows/jekyll-gh-pages.yml)。公开资料适用于贡献评审和编码规范，产品级 CI 与发布流程由 VS Code 和 Kubernetes 的公开实现提供参照。 | 把变更拆分、评审意见和语言习惯落实在本仓库的实际调用路径与工具配置，发布规则引用可核查的产品仓库。 |

核对目录时记录的上游源码基线为 VS Code `d70ca378e048`，Kubernetes `2e9613925f74`，test-infra `47dbd02e6000`，sig-release `c82397f4a12c`，Airbnb JavaScript `8ed19247bef1`，Google Engineering Practices `3bb3ec25b3b0` 和 Style Guides `d565ff3b40f1`。Wiki 和官网指南使用核对当日的公开内容。

### Spectate 逐章核对索引

| 手册章节 | 本轮检查的仓库证据 | 以后遇到哪类变化时更新 |
| --- | --- | --- |
| 1 反馈到合并 | [AGENTS.md](../AGENTS.md) 和 [问题记录](SPECTATE-ISSUES.md) 的编号、版本、验证字段。 | 反馈、分支、复核或证据要求变化。 |
| 2 代码分工 | 顶层与 app、client、engine、server 的 CMake 目标，游戏插件和房间会话入口。 | 新模块或公共组件、目标依赖、平台职责或装配入口变化。 |
| 3 交互与画面 | [Windows 浮层](../app/src/spectate_window.cpp)、[房间界面](../app/qml/SpectateRoom.qml) 与 [QML 测试](../app/tests)。 | 角色、焦点、采集或可复用控件的行为变化。 |
| 4 接口与兼容 | [Qt IPC](../app/src/game_channel.h)、[C# 解码](../game/mod/SpectateGameState.cs)、[Node 房间入口](../server/rooms/index.mjs) 与安装事务。 | 写读端、字段、版本、授权状态或恢复承诺变化。 |
| 5 验证 | Actions job、测试文件、[共享夹具](../app/tests/spectate-wire.json) 与 [安装事务测试](../tools/tests/test-spectate-install.ps1)。 | 检查命令、环境、触发条件或验证证据要求变化。 |
| 6 发布 | `release.yml`、`website.yml`、游戏插件打包和站点发布脚本。 | 产物、版本来源、发布顺序、公开入口或回退方式变化。 |
