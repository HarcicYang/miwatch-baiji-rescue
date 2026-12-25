# 持久化 Bootloader 解锁指南（`baiji`）

[English](bootloader-unlock.md) | **简体中文**

本文档记录如何在初代小米手表（`baiji`，MSM8909W，`PXDP.210508.001.XM129`）上实现**免拆机、免短接、不修改任何已签名引导分区（`sbl1`、`tz`、`aboot`）的持久化 Bootloader 解锁**，同时保持原厂 Wear OS 能够正常冷启动。

## 根因总结

1. **为什么原厂 GPT 下官方 `fastboot flashing unlock` / `oem unlock-go` 无法持久化**
   - 原厂 LK（`aboot`）通过检查 GPT 中是否存在名为 `keymaster` 的分区来选择 Verified Boot 模式。
   - 当 `keymaster` 分区存在时（`VB_M`），LK 不直接写 eMMC `devinfo`，而是调用 Keymaster TA 的 `WRITE_KM_DEVICE_STATE`（`0x203`）保存解锁态。
   - 在 `baiji` 上，Keymaster TA 的 `rpmb_init` 调用的 TZ SCM 接口固定返回 `0`，导致 TA 始终未初始化存储句柄；写状态命令直接返回成功却不落盘，因此 `fastboot flashing unlock` 清空 `userdata` 后重启仍显示 `Device unlocked: false`。
2. **如何无损切换到直读 eMMC `devinfo` 路径（`VB_L`）**
   - 仅将 GPT 主/备表中的单个分区名 `keymaster` 改为 `keymasteX` 并重算 CRC32，不动 `aboot`、`sbl1`、`tz` 或任何分区数据，即可让原厂 LK 进入 `VB_L` 模式。
   - 在 `VB_L` 下，LK 直接读写 eMMC `devinfo` 中的解锁状态，在 `is_unlocked == 1` 时跳过 `boot.img` 验签，并在冷重启后持久保持 `fastboot boot` 与 `fastboot flash` 可用。
3. **为什么原厂 Wear OS 需要预启动 Keymaster 桥接（`src/km_bridge_init.c`）**
   - 进入 `VB_L` 后，LK 会省略 System-as-Root 的 `root=` 内核参数，并跳过预加载 Keymaster TA 及发送 `KM_SET_ROT (0x201)`、`KM_SET_BOOT_STATE (0x208)`、`KM_MILESTONE_CALL (0x204)`。
   - 原厂 `modem`（VFAT）仅含 8.3 短文件名 `image/keymaste.{mdt,b00..b03}`，而 Wear OS 的 `android.hardware.keymaster@3.0-service-qti` 按 `"keymaster"` 加载并执行 `KeymasterHalDevice::configure()`（`0x116`）。
   - Keymaster TA 内部的 `km_configure` 强校验 `KM_SET_BOOT_STATE (0x208)` 写入的启动 OS 版本与安全补丁日期是否与 Android 传入一致；若未初始化（为 `0`），HAL 会直接断言退出，系统无限卡在 `wait_for_keymaster`。
   - 由于 LK 跳过了 `KM_MILESTONE_CALL`，Linux 启动时 TZ 软件熔丝尚未熔断。`src/km_bridge_init.c` 作为极简 initramfs `/init` 运行，直接从原厂未修改 `modem` 分区加载 `keymaste.*` 并以 `"keymaster"` 注册，下发 `0x201`、`0x208`（自动匹配本机 `boot.img` 头部的 `os_version`）和 `0x204`，由轻量子进程 `km_keeper` 保持 TA 句柄常驻，再切根到 `/dev/mmcblk0p25`（`system`）并 `execve("/init")`。

## 设备端实际变更范围

整个 eMMC 相对原厂仅存在**两处完全可逆的变更**：

1. **GPT 主/备表**：仅第 33 号分区名从 `keymaster` 改为 `keymasteX`。
2. **`boot` 分区（`mmcblk0p24`）**：原厂内核 + `km_bridge_init` initramfs（仅用于正常冷启动原厂 Wear OS；若启动第三方内核或非常规系统，可直接 `fastboot boot` 或刷写 `boot`）。

`sbl1`、`tz`、`aboot`、`abootbak`、`modem`、`system`、`vendor` 及 `keymaster` 分区原有数据均保持 **100% 原厂基线**。

> **重要警告**：绝对不要刷入修改版或未签名的 `aboot`。SBL1 对 `aboot` 强制执行 Secure Boot 验签，改动 `aboot` 会导致无法正常启动。

## 完整复现步骤

### 前置条件

- Linux 主机，已安装 `bash`、`python3`、`adb`、`fastboot` 及 `zig`（或 Android NDK r27）。
- 手表正常开机进入 Wear OS，在开发者选项中开启 **USB 调试** 与 **OEM 解锁**。
- 提前备份个人数据（`fastboot oem unlock-go` / `fastboot flashing unlock` 会清空 `userdata`）。

### 1. 编译工具（含 `bin/km_bridge_init`）

```bash
./scripts/build.sh
```

### 2. 获取临时 root 并备份原厂分区

```bash
./scripts/run_exploit.sh
./scripts/backup_partitions.sh out/backup
```

确认 `out/backup/SHA256SUMS` 已生成，并将 `out/backup/` 妥善保存在仓库之外。

### 3. 生成改名后的 GPT（`keymaster` -> `keymasteX`）

```bash
./scripts/patch_gpt_keymaster.py \
  --primary-in out/backup/gpt_primary.bin \
  --tail-in out/backup/gpt_tail64.bin \
  --primary-out out/gpt_primary_keymasteX.bin \
  --tail-out out/gpt_tail64_keymasteX.bin
```

### 4. 写入 GPT 并自动回读校验

```bash
EXPECT_P=$(awk '$2=="gpt_primary.bin"{print $1}' out/backup/SHA256SUMS)
EXPECT_T=$(awk '$2=="gpt_tail64.bin"{print $1}' out/backup/SHA256SUMS)

./scripts/apply_gpt_unlock.sh \
  out/gpt_primary_keymasteX.bin \
  out/gpt_tail64_keymasteX.bin \
  --expect-primary-sha "$EXPECT_P" \
  --expect-tail-sha "$EXPECT_T"
```

### 5. 重启到 fastboot 并解锁 `devinfo`

```bash
adb reboot bootloader
fastboot flashing get_unlock_ability
fastboot oem unlock-go
# （或执行：fastboot flashing unlock）
```

确认持久化解锁态：

```bash
fastboot oem device-info
fastboot getvar unlocked
```

预期输出包含 `Device unlocked: true` 与 `unlocked: yes`。

### 6. 基于本机原厂 `boot.img` 打包解锁引导镜像

```bash
./scripts/build_unlocked_boot.py \
  --stock-boot out/backup/boot.img \
  --init bin/km_bridge_init \
  --output out/boot_unlocked_km_bridge.img
```

### 7. 先内存试启动，确认无误再落盘并冷启动验证

刷写前务必先用 `fastboot boot` 做非破坏性测试：

```bash
fastboot boot out/boot_unlocked_km_bridge.img
```

确认手表顺利进入 Wear OS 后（若清空过 `userdata`，可按需重新开启 USB 调试），再进入 fastboot 刷入 `boot` 分区并冷重启：

```bash
adb reboot bootloader
fastboot flash boot out/boot_unlocked_km_bridge.img
fastboot reboot
```

冷启动完成后可核验：
- Wear OS 正常进入桌面（`sys.boot_completed=1`），`android.hardware.keymaster@3.0-service-qti` 存活。
- `getprop ro.boot.verifiedbootstate` 为 `orange`，`getprop ro.boot.flash.locked` 为 `0`。
- 再次 `adb reboot bootloader` 仍显示 `Device unlocked: true` 与 `unlocked: yes`。

## 完整回滚到原厂状态

1. 在已解锁 `fastboot` 中刷回原厂 `boot.img`：
   ```bash
   fastboot flash boot out/backup/boot.img
   ```
2. 如需连同 GPT 一起恢复为原厂锁定状态，在临时 root（或任意救援 shell）下使用 `scripts/apply_gpt_unlock.sh` 将 `out/backup/gpt_primary.bin` 与 `out/backup/gpt_tail64.bin` 写回，并核对 SHA-256 与 `out/backup/SHA256SUMS` 一致即可。
