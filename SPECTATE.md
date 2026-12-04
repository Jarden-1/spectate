# Bazzar spectate

《The Bazaar》的 Windows 观战工具。通过游戏菜单打开观战窗口，可开房自动共享游戏、输入房号观看，并在房间内聊天、语音、开关摄像头和录制游戏视频。

## 目录

- `app/` 包含 Qt 客户端、界面和 Windows 打包。
- `client/`、`engine/` 和 `libratcast/` 分别负责媒体发布与播放、采集与编解码、媒体传输。
- `server/` 包含 ratcast 媒体服务器，`server/rooms/` 包含 Spectate 的房间号服务。
- `game/mod/` 提供 BepInEx 5 游戏内面板，`game/bridge/` 复用 ratcast 的采集、传输和解码。

源码以 ratcast 提交 `19d3897d10c990ebc2c70f0b7a11e5394f7963ac` 为起点。上游许可证和构建说明见 [LICENSE](LICENSE) 和 [README.md](README.md)。

## 本地联调

1. 初始化依赖 `git submodule update --init --recursive`，按上游 Windows 构建说明安装 Qt、MSVC、CMake 和 vcpkg 依赖。
2. 启动 `ratcast-server`，默认端口为 7700（TCP 和 UDP）。
3. 运行 `node server/rooms/index.mjs`。房间服务默认监听 `127.0.0.1:8790`，随机生成八位房间号。房间映射在内存中保存，最长有效期为 12 小时。
4. 启动客户端。房主开房并选游戏窗口，观众输入房间号后通过房间内的观看入口打开画面。

## 游戏内观战测试

先完成 Windows 媒体客户端的构建和打包，再运行 [build-game-mod.ps1](tools/build-game-mod.ps1)，传入本机游戏目录、MSVC 所带的 Roslyn C# 编译器和 Windows 构建使用的 CMake。

安装包在 `out/game-mod`。完整保留该目录的文件，关闭游戏后运行 `Install Bazzar spectate.exe`。安装器会检查 Steam 游戏库，也可以手动选安装目录。已有 BepInEx 5 的安装会复用现有加载器，干净的 Windows x64 Mono 游戏目录会安装包内的 BepInEx 5。

1. 确认加载页没有观战按钮。进入主菜单后，打开左下角「菜单」，选择「观战」。
2. 房主点「创建房间」。观战窗口收起为共享状态条，采集自动锁定本机游戏窗口。展开可复制房间号、看成员或聊天。
3. 观众从自己的游戏菜单打开观战窗口，输入同一房间号。播放器右上角显示每秒提交到渲染的新视频帧数。
4. 房主点「停止共享」关闭房间。观众退出时房主会看到昵称提示，房间继续共享。
5. 麦克风和摄像头入房时关闭。成员列表可以打开对方的摄像头画面。录制捕获游戏视频，保存目录可在「设置」更改。

云端部署时，将 `SPECTATE_MEDIA_ENDPOINT` 设为公网媒体服务地址（如 `media.example.com:7700`），经 HTTPS 反向代理暴露房间服务，并将客户端环境变量 `SPECTATE_ROOM_API` 指向该 HTTPS 地址。

## 火山云联调

房间 API 地址为 `https://api.zhanghaoyang.cn/spectate`。Windows 客户端启动前在同一个 PowerShell 会话中设置：

```powershell
$env:SPECTATE_ROOM_API = 'https://api.zhanghaoyang.cn/spectate'
```

服务单元和 Nginx 片段位于 [server/deploy](server/deploy)。服务器源码在 `/opt/spectate/source`，构建目录在 `/opt/spectate/build`，房间服务配置在 `/etc/spectate/rooms.env`。房间 API 只监听回环地址，由现有 HTTPS 站点代理 `/spectate/`，媒体使用独立的 7700 TCP/UDP 端口。

房号服务把房间号映射到 ratcast 媒体邀请，聊天和成员事件复用 ratcast 会话。新版观战房主的游戏视频只发到一个匹配的服务器转发节点。服务器断开时观战视频停止发送，等待服务器路径恢复。模拟双观众转发测试已通过，火山云上的实际帧率、跨网延迟和服务端发布权限仍需验证。

## 一台 Windows 调试房主和观众

Windows 测试包生成在 `out/windows-test/`。在资源管理器里双击同目录的 `Start test.cmd`，即可连接火山云房间服务并启动房主和观众两个窗口。

从 Windows 构建产物所在目录执行以下命令。若可执行文件位于别处，把路径改为实际位置。

```powershell
$env:SPECTATE_ROOM_API = 'https://api.zhanghaoyang.cn/spectate'
Start-Process .\ratcast.exe -ArgumentList '--profile', 'host'
Start-Process .\ratcast.exe -ArgumentList '--profile', 'viewer'
```

两个进程各用独立的本地设置、身份、日志和数据目录。用 `host` 开房，选择《The Bazaar》窗口，将房间号填入 `viewer`，点击观看，再从两个窗口各发一条聊天消息。需要模拟第二位观众时，用 `--profile viewer-2` 再启动一次。同机联调可以检查产品流程，跨网络走云端转发和实际延迟需要单独测试。
