# Emergency Download（9008）辅助工具

English version: [`README.md`](README.md)

这些 Linux 工具用于救援枚举为 `05c6:900e`（SBL1 Sahara memory-debug）的
`baiji` 手表：先把设备切入新的 `05c6:9008` 下载会话，再上传用户自行提供的
MSM8909 兼容 Sahara 镜像。

| 脚本 | 用途 |
| --- | --- |
| `root_single_se0_trigger.py` | 完成 `900e` 握手、发送 `RESET_REQ`，并对直连根口发出单次复位脉冲 |
| `sahara_upload_payload.py` | 复用当前活动的 `9008` 配置，响应 `READ_DATA` 并上传用户提供的镜像 |

先启动上传器等待 `9008`，再以 root 身份运行触发脚本。实测时序、失败模式与
Firehose 交接步骤见 [`docs/emergency-download.zh-CN.md`](../../docs/emergency-download.zh-CN.md)。

仓库不包含 Firehose loader、漏洞载荷、厂商镜像或 EDL 客户端。这些脚本需要
Python 3 与 PyUSB，且只适用于手表直连主机根口的场景。
