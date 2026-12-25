# Documentation

**English** | [简体中文](README.zh-CN.md)

This index maps the guides in this repository. Every document has an English
source and a paired Simplified Chinese translation (`*.zh-CN.md`).

## Recommended path

1. Read the [project overview](../README.md) and confirm the tested target.
2. Follow [Temporary root and verification](reproduction.md) to build the
   tooling, obtain a root worker, and verify the device state.
3. Follow [Persistent bootloader unlock](bootloader-unlock.md) to back up the
   stock partitions, switch LK from `VB_M` to `VB_L`, and install the Keymaster
   bridge needed for a stock Wear OS cold boot.
4. If an experiment leaves the watch at `05c6:900e`, use
   [Emergency Download recovery](emergency-download.md) and the helpers under
   [`tools/edl/`](../tools/edl/README.md).
5. Read [Architecture](architecture.md) and
   [Root worker protocol](root-worker-protocol.md) before modifying or porting
   the exploit chain.

## Guide index

| Topic | English | 简体中文 |
| --- | --- | --- |
| Temporary root and verification | [`reproduction.md`](reproduction.md) | [`reproduction.zh-CN.md`](reproduction.zh-CN.md) |
| Persistent bootloader unlock | [`bootloader-unlock.md`](bootloader-unlock.md) | [`bootloader-unlock.zh-CN.md`](bootloader-unlock.zh-CN.md) |
| 9008/EDL recovery and recorded case | [`emergency-download.md`](emergency-download.md) | [`emergency-download.zh-CN.md`](emergency-download.zh-CN.md) |
| Exploit architecture and constants | [`architecture.md`](architecture.md) | [`architecture.zh-CN.md`](architecture.zh-CN.md) |
| Root worker file protocol | [`root-worker-protocol.md`](root-worker-protocol.md) | [`root-worker-protocol.zh-CN.md`](root-worker-protocol.zh-CN.md) |

## Scope

The repository contains source code, scripts, and documentation only. It does
not redistribute firmware, partition dumps, vendor libraries, bootloader
binaries, Firehose loaders, Sahara exploit payloads, or EDL clients.

The temporary-root exploit is tied to the tested `baiji` build. Persistent
unlock modifies only the primary/backup GPT entry name and the `boot` partition
via the documented workflow. Never flash a modified `aboot`, `sbl1`, or `tz`.
