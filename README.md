# Xiaomi Mi Watch (`baiji`) — userland temporary-root toolkit

[![License: MITNC-1.1](https://img.shields.io/badge/License-MITNC--1.1-red.svg)](https://github.com/the-shop/mitnc/blob/v1.1/LICENSE)

A reproducible research toolkit for obtaining **temporary `uid 0` from the Android
shell (`uid 2000`) on the first-generation Xiaomi Mi Watch (`baiji`)** without
bootloader unlocking, custom recovery, or disassembly.

中文文档：[`README.zh-CN.md`](README.zh-CN.md)

This repository contains source code only. It deliberately excludes firmware
images, partition dumps, vendor binaries, binary derivatives, decompiler output,
and precompiled executables.

## Tested target

| Item | Value |
|---|---|
| Device | Xiaomi Mi Watch (1st gen), codename `baiji`, product `baiji_sw`, model `Mi_Watch` |
| SoC / ABI | Qualcomm MSM8909W, `armv7l` |
| OS / build | Wear OS based on Android 9, `PXDP.210508.001.XM129` |
| Kernel | `4.9.112-g27615abb1e7c-ab6989574` |
| Entry point | `adb shell`, `uid=2000(shell)`, SELinux enforcing |
| Attack surface | `/dev/kgsl-3d0` (Qualcomm KGSL) |

The exploit uses build-specific physical addresses and a target-specific
credential layout. Do not expect it to work on another watch, firmware, or
kernel without revalidating those constants.

## What this does

The chain is an ARMv7 adaptation of the KGSL use-after-free → forged-PTE
technique documented by [`Gonvar/kgsl-1905-msm8953`](https://github.com/Gonvar/kgsl-1905-msm8953)
(CVE-2021-1905 lineage):

1. Double-map a KGSL GPU object, free the tracked allocation while keeping an
   orphan mapping, and spray `memfd` mappings to reclaim freed pages.
2. Use the GPU's `CP_COND_WRITE` conditional-write engine as a hardware oracle
   to identify reclaimed page-table pages and prove ownership with a
   software-PTE-only `mincore` check.
3. Derive the software/hardware PTE attributes and forge PTEs for a 2 MiB
   physical-memory window.
4. Set the target's `selinux_enforcing` word to zero, scan physical memory for
   the current task (`comm` = `kx<pid>`), validate its `cred` fields contain
   uid 2000, and overwrite them with uid 0 and full capability masks.
5. Clear forged PTE entries before forking, then start a detached root shell
   worker serving the file-based command channel in `/data/local/tmp`.

The result is a temporary root command channel. The kernel credential change,
SELinux permissive state, and root worker all disappear on reboot. This is not
Magisk, not a persistent `su`, and not a bootloader unlock.

## Quick start

### 1. Build

Requirements:

- Linux host with `bash` and `adb`
- [Zig](https://ziglang.org/) (`zig cc`), or Android NDK r27 installed at
  `ANDROID_NDK_ROOT`
- `make` is not required; the script invokes the compiler directly

```bash
./scripts/build.sh
# or explicitly:
ZIG=/path/to/zig ./scripts/build.sh
```

Outputs are written to `bin/` and ignored by Git:

```text
bin/kgsl_baiji
bin/probes/*
bin/tools/*
```

### 2. Verify the target

Boot the watch normally, enable USB debugging, and connect it:

```bash
./scripts/check_target.sh
```

The script checks `ro.boot.hardware=baiji`, Android 9, `armv7l`, the shell UID
2000, and the presence of `/dev/kgsl-3d0`. It warns when the firmware or kernel
differs from the tested build.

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

The script waits for `/data/local/tmp/rootready`. A successful run starts with:

```text
READY
uid=0(root) gid=0(root) ...
```

### 4. Use the root channel

```bash
./scripts/root_cmd.sh 'id'
./scripts/root_cmd.sh 'ls -l /dev/block/by-name | head'
```

The root worker is a detached `/system/bin/sh` process. It polls
`/data/local/tmp/rootcmd`, runs it, writes `/data/local/tmp/rootout`, and
terminates when the device reboots.

## Repository layout

| Path | Purpose |
|---|---|
| `src/kgsl_baiji.c` | Final baiji exploit and root worker |
| `src/probes/` | Stepwise KGSL/PTE research probes and their notes |
| `tools/mmc_extcsd.c` | Read-only EXT_CSD field inspector |
| `tools/mmc_wpinfo.c` | Read-only CMD31 write-protection group scanner |
| `scripts/build.sh` | ARMv7 static build for exploit, probes, and tools |
| `scripts/check_target.sh` | Read-only compatibility checks over ADB |
| `scripts/run_exploit.sh` | Push and run the exploit, wait for root worker |
| `scripts/root_cmd.sh` | Submit a command through the root worker |
| `docs/architecture.md` | Chain stages, constants, and constraints |
| `docs/reproduction.md` | Detailed reproduction and verification notes |
| `docs/root-worker-protocol.md` | File protocol and threat model |
| `LICENSES/` | Preserved upstream license texts |
| `THIRD_PARTY_NOTICES.md` | Upstream provenance and credits |

## Safety and limitations

- Use this only on hardware you own or are explicitly authorised to test.
- The exploit patches kernel credentials and writes physical memory through
  forged PTEs. A failed run can hang KGSL, panic the kernel, or reboot the
  device. Power-cycle and try again only after confirming the device is stable.
- The tested entry point is `adb shell` with uid 2000. The credential validation
  currently looks for uid 2000 and will not adapt to a different caller UID.
- The root worker is an unauthenticated local file channel. It is suitable for
  a lab device only; do not expose it on a shared or untrusted device.
- Diagnostic environment variables in `kgsl_baiji.c`:
  - `UIDONLY=1` stops after clearing PTEs without spawning the worker.
  - `DUMP=1` writes a 32 MiB kernel-memory diagnostic to
    `/data/local/tmp/kdump.bin`; do not redistribute that dump.

## Licensing

The repository is released under **MITNC-1.1 (MIT + No Capture)**, SPDX
identifier `LicenseRef-MITNC-1.1`, from
[`the-shop/mitnc`](https://github.com/the-shop/mitnc). It is source-available,
not OSI-approved; commercial use is permitted for non-Excluded parties. See
[`LICENSE`](LICENSE).

The baiji adaptation is derived in part from MIT-licensed research by the
KGSL/MSM8953 contributors. Their original copyright and permission notices are
preserved in
[`LICENSES/MIT-kgsl-1905-msm8953.txt`](LICENSES/MIT-kgsl-1905-msm8953.txt)
and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). The upstream license
continues to govern the upstream-derived portions; the MITNC-1.1 terms apply to
the baiji-specific work.

## Credits

- **Gonvar** and the KGSL/MSM8953 research contributors for the public
  ARM32 exploit framework, write-up, and MIT license.
- **TAKIANFIF** and the public CVE-2021-1905 research lineage.
- Qualcomm and Google for the original vulnerability disclosure and fixes.
- All device owners and researchers who document old Wear OS hardware.
