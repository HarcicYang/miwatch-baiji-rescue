# Root worker file protocol

中文版本：[`root-worker-protocol.zh-CN.md`](root-worker-protocol.zh-CN.md)

The exploit spawns a detached `/system/bin/sh` worker after the credential
patch. The worker is intentionally small and has no network listener or
authentication layer; it is a lab-only command channel.

## Files

All paths are under `/data/local/tmp/`:

| Path | Direction | Meaning |
|---|---|---|
| `rootready` | worker → caller | Created once with `READY` and the `id` output |
| `rootcmd` | caller → worker | A shell script to execute |
| `rootcmd.run` | worker internal | Atomic rename of `rootcmd` before execution |
| `rootout` | worker → caller | `id`, command output, `set -x` trace, and `__RC=N__` |

The worker uses `umask 022`, ignores `HUP`, `TERM`, and `INT`, redirects its
standard descriptors to `/dev/null`, polls once per second, and runs each
command with `/system/bin/sh`.

## Command execution flow

1. Caller checks that `rootready` exists and contains `READY`.
2. Caller removes any previous `rootout`.
3. Caller writes a script to `rootcmd.tmp` and atomically renames it to
   `rootcmd`.
4. Worker renames `rootcmd` to `rootcmd.run` to claim it atomically.
5. Worker writes `id`, the command output, and `__RC=<status>__` to `rootout`.
6. Worker removes `rootcmd.run` and repeats.

The helper [`scripts/root_cmd.sh`](../scripts/root_cmd.sh) implements this
sequence and waits for `__RC=`.

## Manual example

```bash
adb shell 'rm -f /data/local/tmp/rootout'
printf 'set -x\nid; uname -a\n' |
	adb shell 'cat > /data/local/tmp/rootcmd.tmp'
adb shell 'mv /data/local/tmp/rootcmd.tmp /data/local/tmp/rootcmd'
adb shell 'cat /data/local/tmp/rootout'
```

## Trust boundary

- The worker runs with uid 0 and SELinux permissive.
- Any local actor that can write `/data/local/tmp/rootcmd` can request root
  command execution until reboot. On the tested device this directory is
  accessible to the `shell` user used by ADB.
- There is no request token, peer credential check, or interactive approval.
- The channel disappears on reboot because the process and all credential
  changes are in memory.

Use this only for temporary research workflows on a trusted device. If a
durable or multi-user root interface is needed, design an authenticated service
separately rather than extending this file channel.
