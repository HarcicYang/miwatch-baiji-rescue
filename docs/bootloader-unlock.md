# Persistent Bootloader Unlock (`baiji`)

**English** | [简体中文](bootloader-unlock.zh-CN.md)

This document explains how to persistently unlock the bootloader of the first-generation Xiaomi Mi Watch (`baiji`, MSM8909W, `PXDP.210508.001.XM129`) **without disassembly, hardware testpoints, or modifying signed bootloader partitions** (`sbl1`, `tz`, `aboot`), while keeping stock Wear OS fully bootable.

## Root Cause Summary

1. **Why standard `fastboot flashing unlock` / `oem unlock-go` does not persist on stock GPT**
   - Stock LK (`aboot`) determines the Verified Boot mode by checking whether a GPT partition named `keymaster` exists.
   - When `keymaster` exists (`VB_M`), LK stores and reads unlock state through the Keymaster Trusted Application (`WRITE_KM_DEVICE_STATE`, command `0x203`) instead of writing the eMMC `devinfo` partition directly.
   - On `baiji`, the Keymaster TA's `rpmb_init` checks a TrustZone SCM status call that always returns `0`, leaving the TA's storage handle uninitialized. As a result, `WRITE_KM_DEVICE_STATE` returns success without persisting anything, so `fastboot flashing unlock` wipes `userdata` yet reboots back to `Device unlocked: false`.
2. **Switching LK cleanly to direct eMMC `devinfo` (`VB_L`)**
   - Renaming the single GPT entry `keymaster` to `keymasteX` (with valid primary and backup GPT CRC32 checksums) makes LK select `VB_L` without touching `aboot`, `sbl1`, `tz`, or any partition contents.
   - Under `VB_L`, LK reads and writes unlock state directly in eMMC `devinfo`, skips `boot.img` signature checks when `is_unlocked == 1`, and enables `fastboot boot` and `fastboot flash` persistently across cold reboots.
3. **Why stock Wear OS needs the pre-init Keymaster bridge (`src/km_bridge_init.c`)**
   - Under `VB_L`, LK omits the System-as-Root `root=` cmdline parameters and skips preloading the Keymaster TA (`KM_SET_ROT 0x201`, `KM_SET_BOOT_STATE 0x208`, `KM_MILESTONE_CALL 0x204`).
   - Stock `modem` (VFAT) stores the TA split files under the 8.3 short name `image/keymaste.{mdt,b00..b03}`, while Wear OS's `android.hardware.keymaster@3.0-service-qti` requests `"keymaster"` and invokes `KeymasterHalDevice::configure()` (`0x116`).
   - Inside the Keymaster TA, `km_configure` requires the boot OS version and security patch level from `KM_SET_BOOT_STATE` (`0x208`) to match Android's `ro.build.version.release` and `ro.build.version.security_patch`, otherwise the HAL aborts and boot blocks forever at `wait_for_keymaster`.
   - Because LK skipped `KM_MILESTONE_CALL`, the TrustZone software fuse remains unblown when Linux starts. `src/km_bridge_init.c` runs as an early initramfs `/init`, loads the unmodified `keymaste.*` TA from stock `modem` under the name `"keymaster"`, sends `0x201`, `0x208` (automatically matched to your own `boot.img` header `os_version`), and `0x204`, keeps the TA handle open in an idle background process (`km_keeper`), switches root to `/dev/mmcblk0p25` (`system`), and execs `/init`.

## What Is Modified on the Device

Only **two reversible items** differ from stock:

1. **Primary & backup GPT headers/tables**: partition `#33` renamed from `keymaster` to `keymasteX`.
2. **`boot` partition (`mmcblk0p24`)**: stock kernel repacked with the `km_bridge_init` initramfs (only needed if you want to boot stock Wear OS; custom kernels/OSes can be booted directly via `fastboot boot` or flashed to `boot`).

`sbl1`, `tz`, `aboot`, `abootbak`, `modem`, `system`, `vendor`, and the `keymaster` partition payload remain **100% stock**.

> **Warning**: Never flash a modified `aboot` image. SBL1 enforces Secure Boot signature verification on `aboot` and will refuse to boot an unsigned/patched `aboot`.

## Step-by-Step Reproduction

### Prerequisites

- Linux host with `bash`, `python3`, `adb`, `fastboot`, and `zig` (or Android NDK r27).
- Watch booted into Wear OS with **USB debugging** and **OEM unlocking** enabled in Developer Options.
- Back up any personal data first (`fastboot oem unlock-go` / `fastboot flashing unlock` wipes `userdata`).

### 1. Build binaries (including `bin/km_bridge_init`)

```bash
./scripts/build.sh
```

### 2. Obtain temporary root and back up stock partitions

```bash
./scripts/run_exploit.sh
./scripts/backup_partitions.sh out/backup
```

Verify that `out/backup/SHA256SUMS` was created and keep `out/backup/` in a safe location outside the repository.

### 3. Generate the patched GPT (`keymaster` -> `keymasteX`)

```bash
./scripts/patch_gpt_keymaster.py \
  --primary-in out/backup/gpt_primary.bin \
  --tail-in out/backup/gpt_tail64.bin \
  --primary-out out/gpt_primary_keymasteX.bin \
  --tail-out out/gpt_tail64_keymasteX.bin
```

### 4. Write the patched GPT and verify readback

```bash
EXPECT_P=$(awk '$2=="gpt_primary.bin"{print $1}' out/backup/SHA256SUMS)
EXPECT_T=$(awk '$2=="gpt_tail64.bin"{print $1}' out/backup/SHA256SUMS)

./scripts/apply_gpt_unlock.sh \
  out/gpt_primary_keymasteX.bin \
  out/gpt_tail64_keymasteX.bin \
  --expect-primary-sha "$EXPECT_P" \
  --expect-tail-sha "$EXPECT_T"
```

### 5. Reboot to fastboot and unlock `devinfo`

```bash
adb reboot bootloader
fastboot flashing get_unlock_ability
fastboot oem unlock-go
# (or: fastboot flashing unlock)
```

Verify persistent unlock state:

```bash
fastboot oem device-info
fastboot getvar unlocked
```

Expected output includes `Device unlocked: true` and `unlocked: yes`.

### 6. Build the unlocked Wear OS `boot` image from your stock backup

```bash
./scripts/build_unlocked_boot.py \
  --stock-boot out/backup/boot.img \
  --init bin/km_bridge_init \
  --output out/boot_unlocked_km_bridge.img
```

### 7. Dry-run from RAM first, then flash and cold-boot

Always test via `fastboot boot` before flashing:

```bash
fastboot boot out/boot_unlocked_km_bridge.img
```

Once Wear OS boots cleanly and `adb devices` is online (if `userdata` was wiped, complete initial setup or re-enable USB debugging as needed), reboot back to fastboot and flash `boot`:

```bash
adb reboot bootloader
fastboot flash boot out/boot_unlocked_km_bridge.img
fastboot reboot
```

After cold reboot, confirm:
- Wear OS boots normally (`sys.boot_completed=1`) with `android.hardware.keymaster@3.0-service-qti` running.
- `getprop ro.boot.verifiedbootstate` reports `orange` and `getprop ro.boot.flash.locked` reports `0`.
- Rebooting back into fastboot still shows `Device unlocked: true` and `unlocked: yes`.

## Full Rollback to Stock

To return to 100% stock:

1. In unlocked `fastboot`, restore your backed-up stock `boot.img`:
   ```bash
   fastboot flash boot out/backup/boot.img
   ```
2. If you also want to restore the original GPT (re-enabling stock `VB_M` locked behavior), write back `out/backup/gpt_primary.bin` and `out/backup/gpt_tail64.bin` using `scripts/apply_gpt_unlock.sh` from a temporary root session (or any rescue shell) and verify readback SHA-256 against `out/backup/SHA256SUMS`.
