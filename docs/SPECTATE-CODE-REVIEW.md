# Bazaar Spectate 项目代码审查报告

审查日期为 2026 年 12 月 5 日。基准为 `main` 的 `05469d5`，对应测试版 `0.3.0-dev.29`。对照的 ratcast 起点是 `19d3897`。本次只交付文档。

## 结论

当前最需要整理的是观战产品层和发布链。房主、真实观众和虚拟观众已经共享不少界面和逻辑。大型文件的问题主要来自多个职责挤在同一个修改点，最明显的是 `SpectateRoom.qml`。全量安装、测试更新和打包应优先解决一致性问题，其次再分批拆界面和原生适配层。

| 范围 | 核对结果 |
| --- | --- |
| 项目规模 | Git 跟踪 692 个条目，含一个子模块指针。按上游基准比较有 76 个变更文件，新增 11,868 行，删除 98 行。 |
| 代码体量 | 统计项目内 503 个常见语言的跟踪文件，包含测试，排除 `external/` 和翻译目录。共 102,698 物理行，38 个文件至少 500 行。物理行含空行和注释。 |
| 审查深度 | 对全部路径完成归档。观战 UI、游戏插件、房间 API、安装更新、官网发布和修改过的媒体边界做源码走查。上游媒体与第三方目录做模块级抽查。 |
| 工具方法 | 用本地文件清单和物理行统计定位候选，再顺着调用入口复核。verify-quality 在 `client/src/` 扫描了 33 个受支持文件，得到 4 个预警、0 个错误。该脚本不解析 QML、C# 或 MJS，报告对这几类使用手工走查。 |
| 风险等级 | P1 影响安装可靠性或发布把关。P2 影响运行恢复、功能一致性或改动范围。P3 主要是文档、可读性和清理。证据来自源码的条目标为静态确认或静态风险。 |

## 主要运行路径

```mermaid
flowchart LR
    Game["游戏内菜单和原生数据"] --> Plugin["Unity 插件"]
    Plugin -->|"本地消息与素材"| Qt["Qt 伴随进程和观战界面"]
    Qt -->|"房号、成员和标记"| Rooms["Node 房间服务"]
    Qt --> Client["客户端音视频管道"]
    Client --> Engine["平台采集和编解码"]
    Client --> Transport["libratcast 媒体传输"]
    Transport --> Relay["媒体服务器"]
    Build["Windows 打包"] --> Site["官网下载和测试更新"]
```

## 大文件判断

| 文件 | 行数 | 处理建议 |
| --- | ---: | --- |
| [SpectateRoom.qml](../app/qml/SpectateRoom.qml) | 3,392 | 自有产品最先拆的文件。网络会话、设置和多块 UI 有清楚的独立生命周期。 |
| [SpectateMarkLayer.qml](../app/qml/spectate/annotations/SpectateMarkLayer.qml) | 1,081 | 按激光、阵容和共用说明拆。保住当前的一套提示卡。 |
| [main.cpp](../app/src/main.cpp) | 933 | 从应用启动中抽出 Windows 游戏窗口与浮层协调。 |
| [SpectatePlugin.cs](../game/mod/SpectatePlugin.cs) | 869 | 将生命周期、IPC／快照发布和 Unity 回退绘制辨出接口，优先处理快照恢复和设置差异。 |
| [call_controller.cpp](../app/call/call_controller.cpp) | 2,274 | 自有改动主要集中在观战桥接和产品策略，适合先提取这些部分。 |
| [Main.qml](../app/qml/Main.qml) | 3,617 | 主要是上游通用界面，相对上游增加 74 行、删除 13 行。等有具体变更需求时再动相关区块。 |
| [media_session.cpp](../libratcast/src/session/media/media_session.cpp) | 2,404 | 会话时序与转发行为集中，已有大规模验证。优先用测试保护路由和拥塞边界。 |
| [test_media_session.cpp](../libratcast/tests/media_session/test_media_session.cpp) | 2,429 | 主要体量来自测试场景。继续按行为组织测试即可，拆分取决于复用或定位错误的需要。 |

## 审查发现

| 编号 | 优先级 | 发现与证据 | 建议和验收方式 |
| --- | --- | --- | --- |
| R01 | P1 | **完整安装和自动更新对同一个插件目录采取不同策略。** 安装器把文件逐个覆盖进现有目录，随后替换更新器，缺少对现有版本和整套插件的事务保护。测试更新器先验哈希，再用目录交换并尝试回滚。静态确认。 [安装器](../game/installer/Installer.cs#L34) · [目录复制](../game/installer/Installer.cs#L142) · [测试更新器](../game/installer/TestUpdater.cs#L333) | 提取两条入口共用的目标版本检查、暂存校验和提交步骤。首次安装、覆盖安装、旧版包误覆盖和中断恢复可分开测，报错后原版本应可启动。 |
| R02 | P1 | **构建目录会把上次的文件带进下一版。** 打包脚本反复向固定的桌面包和插件暂存目录复制；发布脚本再遍历整个暂存目录生成清单。源码中删掉的资源，如果仍在增量暂存目录中，会跟着出包。静态风险。 [固定路径](../tools/build-game-mod.ps1#L17) · [复制](../tools/build-game-mod.ps1#L40) · [生成清单](../tools/publish-test-update.ps1#L30) | 每次发布用新暂存目录、显式清单和整包核验。在临时目录种入旧文件，确认新包和更新清单中都没有该文件。 |
| R03 | P1 | **观战专属回归检查没有接入现有 CI。** 上游工作流跑 CTest 和 Vite 构建，本批运行的 Qt Quick 观战用例、Node 房间用例和 C# 品质比较在仓库中各自独立。当前构建的 CI 配置未找到三者的入口。静态确认。 [CI](../.github/workflows/ci.yml#L55) · [Qt 用例](../app/tests/qml/spectate/tst_spectate_marks.qml) · [房间用例](../server/rooms/annotations.test.mjs) · [品质用例](../game/tests/TierTooltipTextTests.cs) | 先把现有三套基础检查接入，再新增安装和退出后应用的回归。涉及自有游戏二进制文件的检查保留在本地或授权构建机。 |
| R04 | P2 | **一次查卡异常可能持续禁用后续快照。** `PublishVisibleCards` 捕获异常后设置 `cardReadFailed`，以后直接返回。当前文件中没有重置该标记的路径，房间变化也不会恢复。静态确认，触发频率待实机确认。 [读取与限制](../game/mod/SpectatePlugin.cs#L204) · [捕获异常](../game/mod/SpectatePlugin.cs#L239) | 区分过渡场景异常与持续不兼容，按场景或会话重新尝试，日志限流。用一次失败后恢复和持续失败两种场景复核。 |
| R05 | P2 | **Qt 主设置与 Unity 回退设置已出现功能差异。** 两端共用设置值和动作，但各自绘制。Qt 游戏音量滑块最高为 2，Unity 回退只能显示和选择 0–1。Qt 有录像分辨率和下拉格式，回退格式用按钮切换，回退没有分辨率行。静态确认。 [Unity 设置](../game/mod/SpectatePlugin.cs#L559) · [Qt 音量](../app/qml/SpectateRoom.qml#L3244) · [Qt 录制选项](../app/qml/SpectateRoom.qml#L3315) | 共用设置键、默认值、取值范围和能力定义，继续允许两种渲染路径。增加主面板与回退的字段对照和同一值往返验证。 |
| R06 | P2 | **房间控制的超时和解析散落。** 创建／加入有请求计时器，续租和房间变更直接持有 XHR；待完成的请求会阻止后续轮询。缺少逐请求截止时间时，最终会走 30 秒的房间失联路径。两个成功回调直接解析 JSON。静态确认，网络发生频率待实测。 [加入](../app/qml/SpectateRoom.qml#L339) · [续租和变更](../app/qml/SpectateRoom.qml#L427) · [失联收尾](../app/qml/SpectateRoom.qml#L804) | 在房间会话中统一截止时间、返回值校验和关闭时取消，区分暂时断线与被踢出。验收包含超时后恢复、非 JSON 响应和过期回复。 |
| R07 | P2 | **`SpectateRoom.qml` 有 3,392 行且状态、请求与布局互相引用。** 根组件同时负责开房、成员续租、C# 命令、设置、更新提示、浮层定位、聊天、摄像头和观众播放。它已抽出了常用控件，但内部组件仍可直接读取大量外层 ID。 [状态](../app/qml/SpectateRoom.qml#L63) · [命令](../app/qml/SpectateRoom.qml#L516) · [布局](../app/qml/SpectateRoom.qml#L817) | 先抽房间会话和设置状态，再抽聊天、成员或摄像头中的一块。保持 QML 绑定单向，组件只接收本功能需要的数据并发出意图。用原入口验证房主、观众和虚拟观众。 |
| R08 | P2 | **`SpectateMarkLayer.qml` 有 1,081 行，激光渲染与查卡展示耦合。** 同一个层处理手势、视频坐标、怪物弹窗、卡面和原生富文本解析。怪物物品和技能共用 `cardNote` 是有价值的复用。 [输入](../app/qml/spectate/annotations/SpectateMarkLayer.qml#L33) · [怪物面板](../app/qml/spectate/annotations/SpectateMarkLayer.qml#L295) · [原生富文本](../app/qml/spectate/annotations/SpectateMarkLayer.qml#L762) | 以激光层、阵容弹窗和共用提示卡为界拆分。优先保住同一视频坐标变换、弹层层级及悬停共用逻辑。用宽窄窗口、键鼠退出和数字对齐做回归。 |
| R09 | P2 | **原生窗体适配跨越启动文件和业务状态。** `app/src/main.cpp` 里，游戏窗口跟随逻辑同时处理采集排除、光标、输入拦截、窗口几何和浮层截图。C++ 通过字符串属性名更新 QML。 [窗口注册](../app/src/main.cpp#L631) · [事件与截图](../app/src/main.cpp#L662) · [定位](../app/src/main.cpp#L835) | 抽出 Windows 窗口协调层，让 `main()` 保留启动和注入。按窗口前后台、混合 DPI、全屏、输入焦点和画面采集分别复核。 |
| R10 | P2 | **跨进程与服务器协议依赖多处手写同名字段。** 游戏侧命令是字符串和 JSON，由 `GameChannel` 逐个读取，QML 用大 `switch` 分发。卡牌序列化还要同时遵守 Unity 命令 62 KiB 策略、Qt 读取 65,536 字节及 HTTP 64 KiB 上限。兼容和体积变化需要跨三个入口推断。 [Unity 快照](../game/mod/SpectatePlugin.cs#L204) · [IPC](../app/src/game_channel.h#L19) · [命令](../app/qml/SpectateRoom.qml#L516) · [HTTP 限制](../server/rooms/index.mjs#L111) | 给命令、状态和卡牌载荷建立一份契约和跨端夹具。边界样本使用最终编码字节数，包含长中文、多卡阵容、未知字段和旧版本。 |
| R11 | P2 | **卡牌提取有共用函数，也有三处重复组装。** 实时物品、实时技能与怪物阵容各自填写名称、角色、主动和被动效果等字段；读取原生效果和冷却格式已有复用。数据来源和生命周期不同，当前可共用的是规范化和输出逻辑。 [实时物品和技能](../game/mod/VisibleCards.cs#L140) · [怪物阵容](../game/mod/VisibleCards.cs#L238) · [共用效果](../game/mod/VisibleCards.cs#L335) | 保留不同来源的适配，将可见说明字段组装和校验收敛。使用相同技能在实时场景和怪物阵容里核对两套来源，关注品质数值、冷却和附魔。 |
| R12 | P2 | **房间 HTTP 模块在导入时启动服务，同文件负责路由和内存状态。** 测试需要先设置环境变量、导入服务，再在单个综合用例末尾关服务。租约时间取真实时钟，分开验证状态迁移较难。 [启动与路由](../server/rooms/index.mjs#L111) · [导入即监听](../server/rooms/index.mjs#L174) · [综合测试](../server/rooms/annotations.test.mjs#L5) | 将启动和构造服务分开，为房间存储和时钟提供边界。把满员、修改上限、租约失效、重复加入、踢人和房主关闭拆成清晰用例。 |
| R13 | P2 | **Spectate 发布版本需要维持多个独立输入。** 下载页写死版本，安装包从 `-TestVersion` 写版本文件，更新清单读取另一个产物。现有仓库脚本可生成清单，官网部署和对公网验证依然要额外串联。 [版本参数](../tools/build-game-mod.ps1#L5) · [清单输入](../tools/publish-test-update.ps1#L8) · [下载页](../website/spectate/index.html#L184) · [Nginx](../server/deploy/spectate-download.nginx#L16) | 发布以一个版本和一次构建为输入，对下载 HTML、ZIP、manifest 和安装哈希做一致性检查，最后更新公开清单。官网继续保留简洁独立页。 |
| R14 | P2 | **Qt 控制器兼管通用通话与观战专属行为。** `call_controller.cpp` 有 2,274 行，包含媒体控制、UI 模型、录制、观战会话和更新入口。继续把产品策略塞进控制器会扩大改动范围。 [房间接口](../app/call/call_controller.cpp#L429) · [录制入口](../app/call/call_controller.cpp#L1940) | 保持 Qt 消费的公共接口，优先提取观战录制配置和进程声策略，保留 `client` 的轨道与录制管道。避免为拆文件搬动上游媒体时序。 |
| R15 | P3 | **历史路径仍增加维护面。** `FrameReader.cs` 在跟踪的 C# 文件里只有自身定义；游戏桥还承载当前启动伴随进程的入口，另外有独立 host/viewer 路径。前者是清理候选，后者有独立调用可能。 旧帧读取类（已移除） · [当前启动调用](../game/mod/SpectatePlugin.cs#L120) · [桥接模式](../game/bridge/main.cpp#L80) | 先核对外部脚本和保留的联调模式，再在独立变更里清理无消费者的路径。 |
| R16 | P3 | **历史设计与现行流程混读时容易误导。** 设计稿标题下仍描述独立浮窗原型待验证，录制章写首版优先 MKV。当前项目设置默认 1080p 与 MP4，设计稿与现行配置应有可辨识的更新时间或入口。 [早期设计](SPECTATE-DESIGN.md#L3) · [设置默认值](../app/qml/SpectateRoom.qml#L166) | 为历史设计标注状态和基准，当前打开方式、默认值、测试版发布步骤集中到现行手册与开发规范。原始决策保留历史。 |

## 值得保留的复用

| 复用点 | 审查判断 |
| --- | --- |
| 房主、真实观众、虚拟观众 | 游戏内主路径由同一个 `SpectateRoom` 承载，房主与观众共用 `RoomActions`。虚拟观众是用独立身份和配置打开同类窗口的联调入口。 [房间工具栏](../app/qml/SpectateRoom.qml#L1642) · [通用按钮组](../app/qml/SpectateRoom.qml#L1912) · [虚拟进程](../app/src/main.cpp#L78) |
| 基础视觉组件 | `GamePlate`、`SpectateButton`、`RoomIcon` 已统一表面和交互。设备、人数与部分设置复用 `SettingsPicker`，后续可在职责稳定后独立成文件。 [视觉基础](../app/qml/SpectateRoom.qml#L1222) · [选择器](../app/qml/SpectateRoom.qml#L2835) |
| 卡牌说明 | 普通查卡、怪物物品与技能使用同一提示卡。卡牌取数复用原生 tooltip 和品质对比算法。 [提示卡](../app/qml/spectate/annotations/SpectateMarkLayer.qml#L670) · [品质算法](../game/mod/TierTooltipText.cs) |
| 基础媒体与测试 | `app → client → engine / libratcast` 已分出布局控制、音视频管道和传输。固定中继的行为有原生回归套件，可约束后续产品改动。 [构建依赖顺序](../CMakeLists.txt#L86) · [媒体会话测试](../libratcast/tests/media_session/test_media_session.cpp) |
| 官网与上游站点 | `website/spectate/index.html` 是观战下载页，`website/src/` 保留上游 React 站，二者有不同发布入口。各自保持简单，发布时用版本一致性检查连接。 [独立下载页](../website/spectate/index.html) · [上游站](../website/src/App.tsx) |

## 重构顺序

| 顺序 | 变更边界 | 验收 |
| --- | --- | --- |
| 1 | 安装与发布一致性，接入已有观战检查。 | 一份包和清单对应同一提交；错误、旧包、上次残留与正常升级路径都能验证。 |
| 2 | 收敛房间请求、设置契约和卡牌快照恢复。 | 现有正常入口、超时、被踢、房间关闭、旧配置和短暂查卡异常有结果。 |
| 3 | 按功能拆分房间界面、提示卡、Windows 窗口适配。 | 做小且可独立回滚的分支；每批用常见分辨率和当前游戏画面复核。 |
| 4 | 清理已确认无消费者的历史分支代码与过期说明。 | 理清线上调用、联调和兼容用途，再判定是否可以删除。 |

## 和修改记录对照

以下条目以问题记录中的最新复核为准。审查对照历史行为和已知差异，单机证据和跨机证据分别保留。

| 历史记录 | 对应审查 | 后续改动须复核的行为及待验收范围 |
| --- | --- | --- |
| [SP-030](SPECTATE-ISSUES.md#L238)、[SP-067～068](SPECTATE-ISSUES.md#L326)、[SP-076～077](SPECTATE-ISSUES.md#L349)、[SP-082](SPECTATE-ISSUES.md#L369) | R01、R02、R03、R13 | 防降级、检查更新独立响应、下载与退出应用、下载页与 manifest 同步是已经做过的修复或验收。R01 关注完整安装器的另一条路径。新版本应验证在线提示、实际文件替换和失败恢复。 |
| [SP-055](SPECTATE-ISSUES.md#L286)、[SP-061](SPECTATE-ISSUES.md#L306)、[SP-066](SPECTATE-ISSUES.md#L318)、[SP-072](SPECTATE-ISSUES.md#L331)、[SP-079](SPECTATE-ISSUES.md#L352) | R03、R05、R14 | 新配置 1080p／MP4、旧配置中用户自选值、录制语音与游戏声分开、设置控件显示必须一致，顶部只保留录制入口。历史记录中的真实对局录像与双机音轨复核继续保留。 |
| [SP-001、009](SPECTATE-ISSUES.md#L7)、[SP-050](SPECTATE-ISSUES.md#L274)、[SP-059](SPECTATE-ISSUES.md#L297)、[SP-065](SPECTATE-ISSUES.md#L310) | R07、R09 | 采集排除、原有停靠、展开收起和用户手动控制必须一起保留。窗口和输入模块抽取后，继续核对本机截图、对端未捕获控件及帧率口径。 |
| [SP-069～071](SPECTATE-ISSUES.md#L328)、[SP-085](SPECTATE-ISSUES.md#L377)、[SP-091](SPECTATE-ISSUES.md#L383)、[SP-105](SPECTATE-ISSUES.md#L397) | R06、R07、R12 | 房主、观众与虚拟观众共用主界面，房主权限和虚拟身份是实际差异。四人含房主、踢出、其他人继续看、切回保留房间都有历史验收。记录中的普通观众手动输入邀请码、跨设备与多人房间交互待逐项复核。 |
| [SP-098～101](SPECTATE-ISSUES.md#L390)、[SP-106](SPECTATE-ISSUES.md#L398)、[SP-109](SPECTATE-ISSUES.md#L401) | R04、R08、R09、R10、R11 | 视频内容区坐标与换布局清理、运行时素材来源、新观众首帧分别记录。三机激光、异分辨率、无 Bazaar++ 的干净设备以及跨设备首帧均保留原记录的待验收范围。 |
| [SP-108](SPECTATE-ISSUES.md#L400)、[SP-110～122](SPECTATE-ISSUES.md#L402) | R04、R08、R11 | 升级数值、表盘居中、怪物物品与技能共用提示、绿色血条裁边、去品质文字和去额外悬停描边属于现行验收条件。额外奖励、其余品质表盘逐个对照依然有待确认项。 |

## 本次验证

| 检查 | 结果 |
| --- | --- |
| Qt Quick 观战测试 | 7 项通过，含初始化与清理，覆盖激光、视频坐标、物品和技能、怪物弹窗以及历史布局过滤。 |
| Node 房间与标记 API | 1 个综合用例通过，含标记唤醒、房主权限、移出和关闭后的状态。 |
| C# 品质对比 | 用本机 Roslyn 重新编译测试入口，7 组样例通过。 |
| C++ 传输层 | 重新构建后运行 `libratcast_tests`，42 个套件共 334 项通过。 |
| 官网 | 用锁文件在隔离目录安装依赖，TypeScript 类型检查、Vite 客户端和服务端构建及预渲染均通过。观战独立下载页另做静态解析检查。 |
| 平台与生产 | 跨设备实机、Unity 游戏场景矩阵、Windows 干净安装及 Linux、macOS、Android 的完整回归留待对应改动验证。 |

相关文档见 [文件清册](SPECTATE-FILE-MAP.md) 和 [开发规范](SPECTATE-DEVELOPMENT-STANDARDS.md)。

## 后续修复记录

这份报告保留 `0.3.0-dev.29` 的审查基准。问题状态、修复版本和实机结果继续记在 [SP-123～135](SPECTATE-ISSUES.md#L416)。

| 审查项 | dev.31 复核 |
| --- | --- |
| R07、R08 | 会话请求、聊天和设置从房间根组件提取，底板、按钮和下拉框共用。激光轨迹、怪物阵容与说明卡分开，物品和技能继续使用同一张说明卡。 |
| R09、R14 | Windows 窗口跟随及输入处理移至 Windows 专项入口。观战通话、更新与录制按实现拆分，Qt 对外方法维持原签名。 |
| R10、R11 | Unity 和 Qt 的查卡命令及房间快照使用同一份跨端夹具。卡牌公共字段、名称与纯文本说明复用，实时物品、实时技能与怪物阵容各自保留原数据来源。见 [协议说明](SPECTATE-WIRE.md)。 |
| R15 | 复查了跟踪源码和脚本中的调用关系。移除无消费者的旧帧导出和旧桥模式，已安装插件使用同一桥的 `--launch-companion`，独立联调仍由 Qt 的 profile 参数提供。 |
| R03、R12、R13 | 增加权限与房间生命周期测试、Windows 安装更新测试和统一发布脚本。2026-12-05 发布 dev.31，服务器校验了 173 个插件文件，公网下载页、完整 ZIP 和测试更新清单已复核。旧版更新器发现新版，同版本显示无需更新。见 [SP-135](SPECTATE-ISSUES.md#L432)。 |

从审查基准到 dev.31，`SpectateRoom.qml` 从 3,392 行降到 2,706 行，`SpectateMarkLayer.qml` 从 1,081 行降到 303 行，`main.cpp` 从 933 行降到 314 行，`call_controller.cpp` 从 2,274 行降到 1,861 行。房间根组件仍集中负责顶层会话与界面编排，通话控制器保留通用媒体、设备与通话状态。

Windows 全量 CTest 发现 8 项引擎测试失败，独立串行重跑仍失败。失败集中在系统光标、WASAPI 麦克风采样间隔以及 OpenH264／NVENC 编码断言。本批涉及的 Qt 观战用例、房间服务、安装和更新事务均通过。全量测试日志位于本地 `out/release-dev31/ctest-final.log`。

## dev.31 再复查

以 `4dfccc2` 为基准，重新对照原 16 项的代码、夹具和验收记录。

| 审查项 | 当前结论 |
| --- | --- |
| R01、R02、R13 | 安装事务、清洁暂存及统一发布已落地。重跑 dev.31 完整 ZIP 的发现更新、拒绝坏包、退出后应用和防降级验证，均通过。官网下载与更新检查已有公网证据。 |
| R03 | 观战专项已接入工作流。Qt 17 项、Node 5 项与 Windows 安装更新流程本机复跑通过，GitHub 托管运行结果仍无法从当前连接确认。 |
| R04、R05 | 查卡失败会退避重试。Qt 已向 Unity 回退界面提供录制选项和音量上限。故障注入、回退界面实机和字段往返仍缺验证。 |
| R06、R07 | 部分完成。房间续租、成员变更、聊天和设置视图已拆出。创建、加入和离房仍在 `SpectateRoom` 持有独立请求生命周期，设置仍直接读写传入的房间根对象。见 [SP-136](SPECTATE-ISSUES.md#L438)。 |
| R08、R09、R11、R14、R15 | 原计划的激光、阵容、提示卡、Windows 窗口层、卡牌公共字段、观战通话及录制提取已落地，旧帧出口已清理。此前本机主路径已有证据，跨 DPI、真实跨设备及双机音轨继续待确认。 |
| R10 | 部分完成。查卡命令、UTF-8 上限和房间快照已有共用夹具，`state.json` 的实际生产读写和兼容用例仍缺。见 [SP-137](SPECTATE-ISSUES.md#L439)。 |
| R12 | 部分完成。服务导入不监听，租约和生命周期可隔离测试。批注长轮询还混用注入时钟和系统时间，固定时钟小样已复现有效标记提前消失。见 [SP-138](SPECTATE-ISSUES.md#L440)。 |
| R16 | 历史设计已标明基准，当前入口、默认录制和发布要求已有开发规范与项目手册。 |

本轮单独重跑此前 8 项引擎失败用例，系统光标和麦克风各 1 项通过，OpenH264 5 项和 NVENC 1 项仍失败。此轮没有重写引擎和通用媒体层，也没有把一次重跑通过视为稳定。见 [SP-139](SPECTATE-ISSUES.md#L441)。

## dev.32 复核

| 审查项 | 实现与复核 |
| --- | --- |
| R06、R07 | 创建、加入、续租、成员变更和离房复用同一请求组件，由房间会话管理截止时间和迟到回包。设置面板通过明确的状态属性与操作信号接入。Qt Quick 共 19 项通过，含超时后继续加入以及取消旧离房回包。Windows 发布包在隔离窗口通过创建房间、退出和受保护设置检查，游戏内场景待复核。 |
| R10 | Qt 按原方式写入完整状态快照，Unity 读入旧版缺项时应用默认值。C# 夹具核对新版状态、中文设备名、旧版状态和畸形 JSON。Windows CTest 已验证真实 `GameChannel` 写入的两种快照。 |
| R12 | 批注长轮询使用与房间租约一致的时钟。固定时钟下先登记请求，再发布批注并确认即时收到。Node 5 项通过。 |
| R13 | 官方页面已迁移到 [Bazaar 下载页](https://bazaar.zhanghaoyang.cn/download)，连同 Windows 下载文件和默认更新入口校正拼写。公网 ZIP 和更新清单的 SHA-256 与本地发布产物一致，安装事务验证通过。旧域名 DNS 暂无记录，直连服务器时网页跳转，更新清单和对象直接返回。 |

以 `80ecd7c` 为起点复核本批差异。编码器实验未通过，保留原配置。OpenH264 五项和 NVENC 一项仍待修复。GitHub 托管 CI 的运行结果待确认。

## SP-139 编码复查

Windows 复现五项 OpenH264 和一项 NVENC AV1 失败。OpenH264 的 FFmpeg 封装沿用库的场景切换策略。新后端通过原生接口关闭自动场景关键帧，并按实到帧间隔调整编码器的单帧预算。构建未提供原生开发库或原生初始化失败时，可以继续使用 FFmpeg 路径。NVENC AV1 继续用低延迟配置，加入四分之一分辨率的帧内复杂度分析。

OpenH264 的码率样本保留约束和断言门槛，并降低纹理对比度，为量化调节留出空间。高噪输入用于码率变化期间的逐帧解码验证。Windows 定向编码回归通过。最终的 Windows CTest 共登记 914 项，830 项通过，84 项跳过，0 项失败。本次构建包含引擎、传输、客户端、服务端和工具的测试，未启用 Qt 桌面目标。真实游戏中的长时间多机共享和托管 CI 结果待确认。
