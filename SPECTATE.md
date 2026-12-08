# Bazaar Spectate

《The Bazaar》的 Windows 观战工具。通过游戏菜单打开观战窗口，可开房自动共享游戏、输入房号观看，并在房间内聊天、语音、开关摄像头和录制游戏视频。

版本反馈与验收结果见 [问题记录](docs/SPECTATE-ISSUES.md)。 开发入口、模块边界和合并前检查见 [开发规范](docs/SPECTATE-DEVELOPMENT-STANDARDS.md)。

## 目录

- `app/` 包含 Qt 客户端、界面和 Windows 打包。
- `client/`、`engine/` 和 `libratcast/` 分别负责媒体发布与播放、采集与编解码、媒体传输。
- `server/` 包含 ratcast 媒体服务器，`server/rooms/` 包含 Spectate 的房间号服务。
- `game/mod/` 提供 BepInEx 5 游戏内面板，`game/bridge/` 启动独立的 Qt 伴随进程。采集、传输和解码由 ratcast 客户端完成。

源码以 ratcast 提交 `19d3897d10c990ebc2c70f0b7a11e5394f7963ac` 为起点。上游许可证和构建说明见 [LICENSE](LICENSE) 和 [README.md](README.md)。

## OBS 录制观战画面

观众入房后，Spectate 自动创建「Spectate 观战输出 - Bazaar Spectate」窗口。在 OBS 的「窗口采集」中选这个窗口，采集方式明确选 Windows Graphics Capture（部分界面显示「Windows 10（1903 及以上）」）。自动模式可能选中 BitBlt，出现整块白屏。切到 OBS 检查预览是否仍显示房主的动态画面，再开始录制。

## 本地联调

1. 初始化依赖 `git submodule update --init --recursive`，按上游 Windows 构建说明安装 Qt、MSVC、CMake 和 vcpkg 依赖。
2. 启动 `ratcast-server`，默认端口为 7700（TCP 和 UDP）。
3. 运行 `node server/rooms/index.mjs`。房间服务默认监听 `127.0.0.1:8790`，随机生成八位房间号。房间映射在内存中保存，最长有效期为 12 小时。
4. 启动客户端。房主开房并选游戏窗口，观众输入房间号后通过房间内的观看入口打开画面。

## 游戏内观战测试

先完成 Windows 媒体客户端的构建和打包，再运行 [build-game-mod.ps1](tools/build-game-mod.ps1)，传入本机游戏目录、MSVC 所带的 Roslyn C# 编译器和 Windows 构建使用的 CMake。

首次安装从 [官方下载页](https://bazaar.zhanghaoyang.cn/download) 下载 `Bazaar-Spectate-Setup-x64.exe`，关闭游戏后双击安装。使用备用 ZIP 时，完整解压后运行 `Install Bazaar Spectate.exe`。安装器会检查 Steam 游戏库，也可以手动选择包含 `TheBazaar.exe` 的目录。已有 BepInEx 5 的安装会复用现有加载器，干净的 Windows x64 Mono 游戏目录会安装包内的 BepInEx 5。安装成功后可删除下载文件和解压目录。

如果旧版内置的官网域名已无法解析，用新官网的安装包覆盖原来的游戏目录即可迁移。安装器会保留现有设置。

### 两台电脑更新测试版

1. 两边首次使用同一份完整安装包 `out/Bazaar-spectate-Windows-x64.zip`。测试版本号显示在「观战 → 设置」。
2. 后续开发构建增大 `-TestVersion`，例如 `0.2.0-dev.3`，并加上 `-SkipArchive`。这会更新本机暂存文件，省去完整安装包压缩。
3. 用 `tools/release-spectate.ps1 -Version <版本> -GamePath <游戏目录> -Csc <Roslyn 路径> -CMake <CMake 路径>` 一次生成下载页、ZIP 和测试渠道。已完成同版本构建时传入 `-UseStagedBuild`，也可用 `-StagedArchive` 指定已验收的 ZIP。每次发布在 `out/releases/<版本>/<候选 ID>` 校验自己的 ZIP，并在 `release.json` 记录版本、源码提交和 ZIP SHA-256。候选必须来自当前提交，且包、清单和页面版本一致。
4. 正式同步下载页和测试渠道时传入 `-PublishHost <SSH 主机>`。服务器先收齐并校验文件，再部署哈希对象、ZIP、下载页，最后替换测试版清单。已发布版本使用相同版本号重试时，清单必须一致。

Qt、Node、C# 的共用回归数据和消息字段见 [协议说明](docs/SPECTATE-WIRE.md)。Windows CI 用 [安装更新验证脚本](tools/tests/test-spectate-install.ps1) 调用真实的安装器和更新器，通过临时游戏目录复核下载、正常退出后应用和防降级。本机可传入 `-Archive <完整 ZIP>` 复核同一流程。
4. 新版安装包默认使用[官方测试渠道](https://bazaar.zhanghaoyang.cn/test-update/manifest.txt)。打开观战后可收到新版提示，也可在「观战 → 设置」手动检查。提示窗口可直接更新，也可选择不再自动提示这个版本。游戏运行时可以下载并校验新版，正常退出后自动替换，下次启动生效。更新器复用哈希一致的本机文件，下载或校验失败时保留已装版本。

测试渠道只分发插件、客户端和运行库。更新器和游戏加载器有变化时，用一次新版完整安装包。

完整安装包须保留解压出的 `package-manifest.txt`。安装器用它核验暂存内容，拒绝覆盖更高版本，并在替换失败时保留原插件目录。

1. 确认加载页没有观战按钮。进入主菜单后，打开左下角「菜单」，选择「观战」。
2. 房主点「创建房间」。采集自动锁定本机游戏窗口，共享开始后复制房间号。顶部共享条在鼠标移开几秒后收起，悬停可展开查看成员、聊天和设置。无法启用共享条的采集排除时，启动共享会被拦住。
3. 观众从自己的游戏菜单打开观战面板，输入同一房间号。画面显示在游戏内，右上角显示每秒新绘制的视频帧数。
4. 房间默认最多 4 人（含房主）。成员可以复制房号，房主可以从成员面板调节上限或移出观众。「结束共享」关闭房间，「离开房间」只结束本人的观看。
5. 麦克风和摄像头入房时关闭。房主可展开右侧通话面板，摄像头优先显示正在发言且开了摄像头的观众，其次显示其他开了摄像头的观众。没有远端摄像头时可以看到自己的预览。观众可从成员列表打开对方的摄像头。房主可独立共享游戏进程的声音，观众可调游戏声。录制默认保存麦克风和房间语音，可分别设置是否录制房间语音、游戏声音以及保存目录。

云端部署时，将 `SPECTATE_MEDIA_ENDPOINT` 设为公网媒体服务地址（如 `media.example.com:7700`），经 HTTPS 反向代理暴露房间服务，并将客户端环境变量 `SPECTATE_ROOM_API` 指向该 HTTPS 地址。

## 火山云联调

房间 API 地址为 `https://api.zhanghaoyang.cn/spectate`。Windows 客户端启动前在同一个 PowerShell 会话中设置：

```powershell
$env:SPECTATE_ROOM_API = 'https://api.zhanghaoyang.cn/spectate'
```

服务单元和 Nginx 片段位于 [server/deploy](server/deploy)。服务器源码在 `/opt/spectate/source`，构建目录在 `/opt/spectate/build`，房间服务配置在 `/etc/spectate/rooms.env`。房间 API 只监听回环地址，由现有 HTTPS 站点代理 `/spectate/`，媒体使用独立的 7700 TCP/UDP 端口。

房号服务把房间号映射到 ratcast 媒体邀请，聊天和成员事件复用 ratcast 会话。房主优先把游戏画面直传给可达的观众。连接需要中继时，游戏画面由该房间指定的媒体服务器转发。

启用双栈时，将 `SPECTATE_MEDIA_ENDPOINT` 设为媒体服务器的 IPv4 地址与端口，再在 `SPECTATE_MEDIA_IPV6_ENDPOINT` 配置同一进程的 IPv6 地址与同一个端口（例如 `[2001:db8::10]:7700`，部署时替换成真实地址）。媒体进程用双栈监听（`--bind ::`），两个地址均须可从外网通过 TCP 和 UDP 到达。IPv6 用户还须能访问房间 API 的 HTTPS 域名。房间服务继续为旧客户端提供原邀请，新版可以使用双栈邀请。发布前按 [开发手册](docs/SPECTATE-DEVELOPMENT-STANDARDS.md#5-最小验证矩阵) 完成分场景验证。

## 一台 Windows 调试房主和观众

Windows 测试包生成在 `out/windows-test/`。在资源管理器里双击同目录的 `Start test.cmd`，即可连接火山云房间服务并启动房主和观众两个窗口。

从 Windows 构建产物所在目录执行以下命令。若可执行文件位于别处，把路径改为实际位置。

```powershell
$env:SPECTATE_ROOM_API = 'https://api.zhanghaoyang.cn/spectate'
Start-Process .\ratcast.exe -ArgumentList '--profile', 'host'
Start-Process .\ratcast.exe -ArgumentList '--profile', 'viewer'
```

两个进程各用独立的本地设置、身份、日志和数据目录。用 `host` 开房，选择《The Bazaar》窗口，将房间号填入 `viewer`，点击观看，再从两个窗口各发一条聊天消息。需要模拟第二位观众时，用 `--profile viewer-2` 再启动一次。同机联调可以检查产品流程，跨网络走云端转发和实际延迟需要单独测试。
