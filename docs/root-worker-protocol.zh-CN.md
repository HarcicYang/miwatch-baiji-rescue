# Root worker 文件协议

English version: [`root-worker-protocol.md`](root-worker-protocol.md)

exploit 在修改凭据后启动一个独立的 `/system/bin/sh` worker。该 worker 没有
网络监听，也没有认证层，只是实验设备上的临时命令通道。

## 文件

所有文件位于 `/data/local/tmp/`：

| 路径 | 方向 | 含义 |
|---|---|---|
| `rootready` | worker → 调用者 | 一次性写入 `READY` 和 `id` 输出 |
| `rootcmd` | 调用者 → worker | 要执行的 shell 脚本 |
| `rootcmd.run` | worker 内部 | 执行前对 `rootcmd` 的原子重命名 |
| `rootout` | worker → 调用者 | `id`、命令输出、`set -x` 跟踪和 `__RC=N__` |

worker 使用 `umask 022`，忽略 `HUP`、`TERM`、`INT`，把标准描述符重定向到
`/dev/null`，每秒轮询一次，并用 `/system/bin/sh` 执行每个命令。

## 命令执行流程

1. 调用者检查 `rootready` 存在且包含 `READY`。
2. 调用者删除旧的 `rootout`。
3. 调用者把脚本写入 `rootcmd.tmp`，再原子重命名为 `rootcmd`。
4. worker 将 `rootcmd` 重命名为 `rootcmd.run`，原子认领任务。
5. worker 将 `id`、命令输出和 `__RC=<status>__` 写入 `rootout`。
6. worker 删除 `rootcmd.run`，进入下一轮。

助手脚本 [`scripts/root_cmd.sh`](../scripts/root_cmd.sh) 实现了上述流程，并
等待 `__RC=`。

## 手动示例

```bash
adb shell 'rm -f /data/local/tmp/rootout'
printf 'set -x\nid; uname -a\n' |
	adb shell 'cat > /data/local/tmp/rootcmd.tmp'
adb shell 'mv /data/local/tmp/rootcmd.tmp /data/local/tmp/rootcmd'
adb shell 'cat /data/local/tmp/rootout'
```

## 信任边界

- worker 以 uid 0 和 SELinux permissive 运行。
- 任何能写入 `/data/local/tmp/rootcmd` 的本地主体，都可以在重启前请求 root
  命令执行。测试设备上该目录对 ADB 使用的 `shell` 用户可访问。
- 协议没有请求令牌、peer 凭据检查或交互确认。
- 重启后进程和凭据修改都消失，通道也随之消失。

仅应在可信设备上进行临时研究时使用。如果需要持久化或多用户 root 接口，应
单独设计带认证的服务，而不是扩展这个文件通道。
