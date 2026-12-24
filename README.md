# Xiaomi Mi Watch (`baiji`) — temporary userspace root toolkit

[![License: MITNC-1.1](https://img.shields.io/badge/License-MITNC--1.1-red.svg)](https://github.com/the-shop/mitnc/blob/v1.1/LICENSE)

**English** | [简体中文](README.zh-CN.md)

A reproducible research toolkit for obtaining **temporary `uid 0`** from `adb shell` (`uid 2000`) on the first-generation Xiaomi Mi Watch (`baiji`), without unlocking the bootloader, flashing a custom recovery, or opening the hardware.

This repository contains **source code and documentation only**. It deliberately excludes stock firmware, partition dumps, vendor binaries, decompiler output, precompiled executables, and their derivatives.

## Tested target

| Item | Value |
| --- | --- |
| Device | Xiaomi Mi Watch (1st gen), hardware model `XMWT01`, codename `baiji`, product `baiji_sw`, model `Mi_Watch` |
| SoC / ABI | Qualcomm MSM8909W, `armv7l` |
| OS / build | Wear OS (based on Android 9), `PXDP.210508.001.XM129` |
| Kernel | `4.9.112-g27615abb1e7c-ab6989574` |
| Entry point | `adb shell` (`uid=2000(shell)`, SELinux enforcing) |
| Attack surface | `/dev/kgsl-3d0` (Qualcomm KGSL) |

> This exploit chain depends on physical addresses and kernel `cred` layout offsets tied to the build above. Do not assume it will work on another watch, firmware, or kernel without revalidating those constants.

## How it works

This chain is an ARMv7 adaptation of the KGSL use-after-free to forged-PTE technique documented in [`Gonvar/kgsl-1905-msm8953`](https://github.com/Gonvar/kgsl-1905-msm8953) (CVE-2021-1905 lineage):

1. Double-map a KGSL GPU object, free the tracked allocation while keeping an orphan userspace mapping, and spray `memfd` mappings to reclaim the freed physical pages.
2. Use the GPU's `CP_COND_WRITE` command as a hardware oracle to distinguish data pages from page-table pages, then confirm ownership with a software-PTE-only `mincore` check.
3. Derive the software and hardware PTE attributes and forge PTEs covering a 2 MiB physical-memory window.
4. Zero `selinux_enforcing`, scan physical memory for the current task (`comm` = `kx<pid>`), verify that its `cred` struct holds `uid 2000`, and overwrite it with `uid 0` and full capability masks.
5. Clear the forged PTE entries before calling `fork`, then launch a detached root shell worker exposing a file-based command channel under `/data/local/tmp`.

> This provides a **temporary root command channel only**. The kernel credential patch, SELinux permissive state, and root worker are all lost on reboot. It is not Magisk, not a persistent `su`, and not a bootloader unlock.

## Quick start

### 1. Build

Requirements:

- Linux host with `bash` and `adb`
- [Zig](https://ziglang.org/) (`zig cc`), or Android NDK r27 specified via `ANDROID_NDK_ROOT`
- `make` is not required; the build script invokes the compiler directly

```bash
./scripts/build.sh
# or explicitly:
ZIG=/path/to/zig ./scripts/build.sh

```

Build outputs are placed in `bin/` (ignored by Git):

```text
bin/kgsl_baiji
bin/probes/*
bin/tools/*

```

### 2. Verify the target

Boot the watch normally into Android, enable USB debugging, and connect it to the host:

```bash
./scripts/check_target.sh

```

The script checks `ro.boot.hardware=baiji`, Android 9, `armv7l`, `shell` `uid 2000`, and the presence of `/dev/kgsl-3d0`. It emits a warning if the firmware or kernel differs from the tested build.

### 3. Run the exploit

```bash
./scripts/run_exploit.sh

```

Expected progress markers include:

```text
dual map orphan=... tracked=...
data signature hits=...
stage1 candidates=...
stage2 strong=...
verified page=... owner=...
selinux_enforcing before=1 after=0
uid/caps patched uid=0 euid=0
ptes cleared uid=0 euid=0
root worker pid=...

```

The script waits for `/data/local/tmp/rootready`. On success, it begins with:

```text
READY
uid=0(root) gid=0(root) ...

```

### 4. Use the root channel

```bash
./scripts/root_cmd.sh 'id'
./scripts/root_cmd.sh 'ls -l /dev/block/by-name | head'

```

The root worker is a detached `/system/bin/sh` process that polls `/data/local/tmp/rootcmd`, executes each command, writes output to `/data/local/tmp/rootout`, and exits on reboot.

## Repository layout

| Path | Purpose |
| --- | --- |
| `src/kgsl_baiji.c` | Core `baiji` exploit and root worker |
| `src/probes/` | Stepwise KGSL/PTE research probes and accompanying notes |
| `tools/mmc_extcsd.c` | Read-only eMMC `EXT_CSD` field inspector |
| `tools/mmc_wpinfo.c` | Read-only `CMD31` write-protection group scanner |
| `scripts/build.sh` | Static ARMv7 build script for the exploit, probes, and tools |
| `scripts/check_target.sh` | Read-only compatibility checks over ADB |
| `scripts/run_exploit.sh` | Push and run the exploit, then wait for the root worker |
| `scripts/root_cmd.sh` | Execute a single command through the root worker |
| `docs/architecture.md` | Chain stages, build-specific constants, and constraints |
| `docs/reproduction.md` | Detailed reproduction steps and verification logs |
| `docs/root-worker-protocol.md` | File-based command protocol and threat model |
| `LICENSES/` | Preserved upstream license texts |
| `THIRD_PARTY_NOTICES.md` | Upstream provenance and attribution |

## Safety and limitations

* Use this only on hardware you own or are explicitly authorized to test.
* The exploit patches kernel credentials and writes physical memory via forged PTEs. A failed run can hang KGSL, trigger a kernel panic, or reboot the watch; force a reboot and confirm the device is stable before retrying.
* The tested entry point is `adb shell` (`uid 2000`). Credential validation explicitly checks for `uid 2000` and will not match a different caller UID.
* The root worker is an unauthenticated local file channel intended for lab devices only; do not leave it running on a shared or untrusted device.

### Diagnostic environment variables

`kgsl_baiji.c` supports two environment variables:

* `UIDONLY=1`: exit after clearing forged PTEs without spawning the root worker.
* `DUMP=1`: write a 32 MiB kernel-memory dump to `/data/local/tmp/kdump.bin`. This may contain sensitive runtime data; do not commit or redistribute it.

## License

This repository is released under **MITNC-1.1 (MIT + No Capture)**, SPDX identifier `LicenseRef-MITNC-1.1`, sourced from [`the-shop/mitnc`](https://github.com/the-shop/mitnc) (see [`LICENSE`](https://www.google.com/search?q=LICENSE)). It is a source-available license, not an OSI-approved open-source license; commercial use remains permitted for non-Excluded parties.

The `baiji` adaptation is derived in part from MIT-licensed research by the KGSL/MSM8953 contributors. Their original copyright and permission notices are preserved in [`LICENSES/MIT-kgsl-1905-msm8953.txt`](https://www.google.com/search?q=LICENSES/MIT-kgsl-1905-msm8953.txt) and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). Those upstream portions remain under the MIT license; MITNC-1.1 applies only to the `baiji`-specific adaptations and original work in this repository.

## Credits

* **Gonvar** and the KGSL/MSM8953 research contributors for the public ARM32 exploit framework, write-up, and MIT-licensed code.
* **TAKIANFIF** and the public CVE-2021-1905 research lineage.
* Qualcomm and Google for the original vulnerability disclosure and fixes.
* Device owners and researchers documenting legacy Wear OS hardware.
