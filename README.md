# Xiaomi Mi Watch (`baiji`) — temporary root & persistent bootloader unlock toolkit

[![License: MITNC-1.0](https://img.shields.io/badge/License-MITNC--1.0-red.svg)](https://github.com/the-shop/mitnc/blob/v1.0/LICENSE)

**English** | [简体中文](README.zh-CN.md)

A reproducible, source-only toolkit for the first-generation Xiaomi Mi Watch (`baiji`, MSM8909W) providing:

1. **Temporary `uid 0`** from `adb shell` (`uid 2000`) without opening the hardware.
2. **Persistent bootloader unlock (`Device unlocked: true` / `unlocked: yes`)** without disassembly, hardware testpoints, or an engineering cable, and without modifying signed bootloader partitions (`sbl1`, `tz`, `aboot`), plus a minimal pre-init Keymaster bridge (`src/km_bridge_init.c`) so stock Wear OS cold-boots cleanly with an unlocked bootloader.
3. **Emergency Download (9008/EDL) recovery helpers** for moving a watch stuck at `05c6:900e` into a fresh `05c6:9008` session over the normal USB connection, with no engineering cable, and uploading a user-supplied MSM8909-compatible image.

This repository contains **source code and documentation only**. It deliberately excludes stock firmware, partition dumps, vendor binaries, decompiler output, precompiled executables, and their derivatives.

## Documentation

Start with the [documentation index](docs/README.md).

| Topic | Guide |
| --- | --- |
| Temporary root and verification | [`docs/reproduction.md`](docs/reproduction.md) |
| Persistent bootloader unlock | [`docs/bootloader-unlock.md`](docs/bootloader-unlock.md) |
| 9008/EDL recovery and recorded case | [`docs/emergency-download.md`](docs/emergency-download.md) |
| Exploit architecture and constants | [`docs/architecture.md`](docs/architecture.md) |
| Root worker file protocol | [`docs/root-worker-protocol.md`](docs/root-worker-protocol.md) |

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

This chain is an ARMv7 adaptation of the KGSL use-after-free to forged-PTE technique documented in [`Gonvar/kgsl-1905-msm8953`](https://github.com/Gonvar/kgsl-1905-msm8953) (CVE-2021-1905 lineage). See [`docs/architecture.md`](docs/architecture.md) for build-specific constants and stage details.

1. Double-map a KGSL GPU object, free the tracked allocation while keeping an orphan userspace mapping, and spray `memfd` mappings to reclaim the freed physical pages.
2. Use the GPU's `CP_COND_WRITE` command as a hardware oracle to distinguish data pages from page-table pages, then confirm ownership with a software-PTE-only `mincore` check.
3. Derive the software and hardware PTE attributes and forge PTEs covering a 2 MiB physical-memory window.
4. Zero `selinux_enforcing`, scan physical memory for the current task (`comm` = `kx<pid>`), verify that its `cred` struct holds `uid 2000`, and overwrite it with `uid 0` and full capability masks.
5. Clear the forged PTE entries before calling `fork`, then launch a detached root shell worker exposing a file-based command channel under `/data/local/tmp`.

> The KGSL stage provides a **temporary root command channel** whose kernel patch and worker are lost on reboot. To turn that into a **persistent bootloader unlock** (enabling `fastboot boot` and `fastboot flash` across cold reboots while keeping stock Wear OS bootable), follow [`docs/bootloader-unlock.md`](docs/bootloader-unlock.md).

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
bin/km_bridge_init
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

### 5. Persistent bootloader unlock (optional)

With the root worker active and **OEM unlocking** enabled in Developer Options:

```bash
./scripts/backup_partitions.sh out/backup
./scripts/patch_gpt_keymaster.py \
  --primary-in out/backup/gpt_primary.bin \
  --tail-in out/backup/gpt_tail64.bin \
  --primary-out out/gpt_primary_keymasteX.bin \
  --tail-out out/gpt_tail64_keymasteX.bin
./scripts/apply_gpt_unlock.sh \
  out/gpt_primary_keymasteX.bin \
  out/gpt_tail64_keymasteX.bin
adb reboot bootloader
fastboot oem unlock-go
./scripts/build_unlocked_boot.py \
  --stock-boot out/backup/boot.img \
  --init bin/km_bridge_init \
  --output out/boot_unlocked_km_bridge.img
fastboot boot out/boot_unlocked_km_bridge.img
# After confirming Wear OS boots cleanly:
# adb reboot bootloader && fastboot flash boot out/boot_unlocked_km_bridge.img && fastboot reboot
```

See [`docs/bootloader-unlock.md`](docs/bootloader-unlock.md) for the full technical analysis, safety checks, and rollback procedure.

## Emergency 9008/EDL recovery

If an early boot experiment leaves the watch enumerating as `05c6:900e`
(SBL1 Sahara memory-debug), [`docs/emergency-download.md`](docs/emergency-download.md)
documents the verified no-disassembly path to `05c6:9008`, Sahara upload, and a
Firehose handoff.

The helpers are in [`tools/edl/`](tools/edl/README.md). Start the uploader
before triggering the transition, connect the watch directly to a host root
port, and run the trigger with root privileges. Python 3 and PyUSB are
required.

No Firehose loader, exploit payload, vendor image, or EDL client is bundled.
Firehose access is a rescue channel, not an alternative persistent-unlock
route on stock GPT.

## Repository layout

| Path | Purpose |
| --- | --- |
| `src/kgsl_baiji.c` | Core `baiji` temporary-root helper and root worker |
| `src/km_bridge_init.c` | Pre-init Keymaster TA bridge for booting stock Wear OS on an unlocked `VB_L` bootloader |
| `src/probes/` | Stepwise KGSL/PTE research probes and accompanying notes |
| `tools/mmc_extcsd.c` | Read-only eMMC `EXT_CSD` field inspector |
| `tools/mmc_wpinfo.c` | Read-only `CMD31` write-protection group scanner |
| `tools/edl/` | `900e -> 9008` trigger and Sahara upload helpers |
| `scripts/build.sh` | Static ARMv7 build script for all binaries |
| `scripts/check_target.sh` | Read-only compatibility checks over ADB |
| `scripts/run_exploit.sh` | Push and run `kgsl_baiji`, then wait for the root worker |
| `scripts/root_cmd.sh` | Execute a single command through the root worker |
| `scripts/backup_partitions.sh` | SHA-256 verified backup of GPT, `boot`, `devinfo`, and `aboot` |
| `scripts/patch_gpt_keymaster.py` | Rename GPT `keymaster` -> `keymasteX` and recompute CRC32s |
| `scripts/apply_gpt_unlock.sh` | Verified GPT writer / rollback helper with readback SHA-256 checks |
| `scripts/build_unlocked_boot.py` | Repack user's stock `boot.img` with `km_bridge_init` and auto-detected `os_version` |
| `docs/bootloader-unlock.md` | Persistent bootloader unlock root cause, reproduction, and rollback |
| `docs/emergency-download.md` | 9008/EDL recovery sequence, recorded case, failure modes, and Firehose handoff |
| `docs/architecture.md` | Chain stages, build-specific constants, and constraints |
| `docs/reproduction.md` | Detailed temporary-root reproduction steps and verification logs |
| `docs/root-worker-protocol.md` | File-based command protocol and threat model |
| `docs/README.md` | Documentation index and recommended reading path |
| `LICENSES/` | Preserved upstream license texts |
| `THIRD_PARTY_NOTICES.md` | Upstream provenance and attribution |

## Safety and limitations

* Use this only on hardware you own or are explicitly authorized to test.
* The exploit patches kernel credentials and writes physical memory via forged PTEs. A failed run can hang KGSL, trigger a kernel panic, or reboot the watch; force a reboot and confirm the device is stable before retrying.
* The tested entry point is `adb shell` (`uid 2000`). Credential validation explicitly checks for `uid 2000` and will not match a different caller UID.
* The root worker is an unauthenticated local file channel intended for lab devices only; do not leave it running on a shared or untrusted device.
* The `900e -> 9008` trigger resets the directly attached host root port. Stop USB traffic once `9008` appears; continuing resets can wedge enumeration and require a physical forced reboot.

### Diagnostic environment variables

`kgsl_baiji.c` supports two environment variables:

* `UIDONLY=1`: exit after clearing forged PTEs without spawning the root worker.
* `DUMP=1`: write a 32 MiB kernel-memory dump to `/data/local/tmp/kdump.bin`. This may contain sensitive runtime data; do not commit or redistribute it.

## License

Original work in this repository is released under **MITNC-1.0 (MIT + NO CLAUDE)**, SPDX identifier `LicenseRef-MITNC-1.0`, using the frozen upstream v1.0 text from [`the-shop/mitnc`](https://github.com/the-shop/mitnc/releases/tag/v1.0) with only the copyright holder changed.

The `baiji` adaptation is derived in part from MIT-licensed research by the KGSL/MSM8953 contributors. Their original copyright and permission notices are preserved in [`LICENSES/MIT-kgsl-1905-msm8953.txt`](LICENSES/MIT-kgsl-1905-msm8953.txt) and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). Those upstream portions remain under the MIT license; MITNC-1.0 applies only to the `baiji`-specific adaptations and original work in this repository.

## Credits

* **Gonvar** and the KGSL/MSM8953 research contributors for the public ARM32 exploit framework, write-up, and MIT-licensed code.
* **TAKIANFIF** and the public CVE-2021-1905 research lineage.
* Qualcomm and Google for the original vulnerability disclosure and fixes.
* Device owners and researchers documenting legacy Wear OS hardware.
