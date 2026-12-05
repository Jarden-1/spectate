# 观战跨进程与房间协议

## Unity 与 Qt

| 路径 | 写入端 | 读取端及规则 |
| --- | --- | --- |
| `command-*.json` | Unity 先写同目录临时文件，再改名 | Qt 按文件名顺序取每批最多 32 条，单个文件最多 65,536 个 UTF-8 字节。对象包含字符串 `action` 与 `value`。大多数 `value` 是简单参数，`visibleCards` 的 `value` 是内嵌 JSON 字符串。 |
| `state.json` | Qt 原子替换完整对象 | Unity 定时读取。字段包括房间、录制、设备、快捷键和更新状态。保留原字段名和缺省行为，新增字段须可被旧客户端忽略。 |
| `portraits.json` | Qt 请求最多 21 个去重卡图 ID | Unity 读取。ID 是小写 32 位十六进制字符串。 |

`visibleCards` 的内层对象为 `{frame,cards}`。Unity 最多发送 62 KiB 内层 JSON，同时使用最终编码验证外层命令不超过 64 KiB。Qt 在转换坐标之前检查时间戳、数组和矩形。 `frame` 是用于匹配共享视频的毫秒时间戳。四元组 `rect` 的顺序为左、上、宽、高，单位为共享画面内容区比例。

## Qt 与房间服务

Qt 通过房间批注接口发送 `{kind:"cards",frame,cards}`。HTTP 请求体最多 64 KiB，只有已绑定会话的房主可以发布。服务校验时间戳、32 张上限、卡牌基本字段与单位矩形，并将快照表示为 `{frame,items}` 返回。阵容、主动／被动说明、冷却与附魔是可选字段，接收端继续支持只有基本字段的旧快照。

跨端夹具 [spectate-wire.json](../app/tests/spectate-wire.json) 包含中文怪物阵容与简化旧卡片。Qt 回归覆盖内层解析和坏数据，C# 回归覆盖实际 UTF-8 大小，Node 回归覆盖 HTTP 大小、字段传输和扩展字段。

`state` 和 `legacyState` 分别覆盖当前与旧版的状态。Qt 测试读取通过实际 IPC 写盘后的完整快照。Unity 保留缺失或空值字段的默认值，忽略新增字段，收到畸形 JSON 时继续使用最近一次成功读取的状态。
