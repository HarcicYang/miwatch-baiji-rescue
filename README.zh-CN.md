# 小米手表初代（`baiji`）— 免拆机临时 root 与持久化 Bootloader 解锁工具链

[![License: MITNC-1.0](https://img.shields.io/badge/License-MITNC--1.0-red.svg)](https://github.com/the-shop/mitnc/blob/v1.0/LICENSE)

[English](README.md) | **简体中文**

本项目面向初代小米手表（`baiji`，MSM8909W），提供完整可复现的纯源码工具链：

1. **用户态临时 root（`uid 0`）**：从 `adb shell`（`uid 2000`）触发，无需拆机或短接。
2. **持久化 Bootloader 解锁（`Device unlocked: true` / `unlocked: yes`）**：无需拆机、无需短接或专用工程线，不改动任何已签名引导分区（`sbl1`、`tz`、`aboot`），并提供极简预启动 Keymaster 桥接（`src/km_bridge_init.c`），使原厂 Wear OS 在解锁状态下能够正常冷启动。
3. **Emergency Download（9008/EDL）救援工具**：无需专用工程线，通过普通 USB 连接把停留在 `05c6:900e` 的手表切入新的 `05c6:9008` 会话，并上传用户自行提供的 MSM8909 兼容镜像。

本仓库仅包含源代码与文档，**不包含**出厂固件、分区转储、厂商专有二进制、反编译产物、预编译可执行文件及其衍生物。

## 文档入口

建议先阅读[文档索引](docs/README.zh-CN.md)。

| 主题 | 指南 |
| --- | --- |
| 临时 root 与验证 | [`docs/reproduction.zh-CN.md`](docs/reproduction.zh-CN.md) |
| 持久化 Bootloader 解锁 | [`docs/bootloader-unlock.zh-CN.md`](docs/bootloader-unlock.zh-CN.md) |
| 9008/EDL 救援与实测案例 | [`docs/emergency-download.zh-CN.md`](docs/emergency-download.zh-CN.md) |
| 利用架构与目标常量 | [`docs/architecture.zh-CN.md`](docs/architecture.zh-CN.md) |
| root worker 文件协议 | [`docs/root-worker-protocol.zh-CN.md`](docs/root-worker-protocol.zh-CN.md) |

## 已验证目标

| 项目 | 值 |
| --- | --- |
| 设备 | 小米手表初代（硬件型号 `XMWT01`，代号 `baiji`，产品名 `baiji_sw`，机型 `Mi_Watch`） |
| SoC / 架构 | Qualcomm MSM8909W，`armv7l` |
| 系统 / 构建 | Wear OS（基于 Android 9），`PXDP.210508.001.XM129` |
| 内核 | `4.9.112-g27615abb1e7c-ab6989574` |
| 入口 | `adb shell`（`uid=2000(shell)`，SELinux enforcing） |
| 攻击面 | `/dev/kgsl-3d0`（Qualcomm KGSL） |

> 本利用链依赖与上述构建绑定的物理地址及内核 `cred` 结构偏移。更换机型、固件版本或内核后必须重新核验相关常量，切勿直接假设可用。

## 实现流程

本工具链基于公开研究 [`Gonvar/kgsl-1905-msm8953`](https://github.com/Gonvar/kgsl-1905-msm8953) 的 CVE-2021-1905 思路，针对 `baiji` 的 ARMv7 内核完成适配。各阶段与构建相关常量见 [`docs/architecture.zh-CN.md`](docs/architecture.zh-CN.md)。

1. 双重映射 KGSL GPU 对象，释放受跟踪对象并保留孤立的用户态映射，随后用 `memfd` 映射喷溅已释放的物理页。
2. 利用 GPU 的 `CP_COND_WRITE` 作为硬件探测原语，区分普通数据页与页表页，并通过仅修改软件 PTE 的 `mincore` 检查确认页表归属。
3. 推导软件/硬件 PTE 属性，伪造覆盖 2 MiB 物理内存窗口的 PTE。
4. 将 `selinux_enforcing` 置零，扫描物理内存定位当前进程（`comm` 为 `kx<pid>`），校验凭据确为 `uid 2000` 后改写为 `uid 0` 并补齐 capability 权限位。
5. 在 `fork` 前清除伪造 PTE，随后拉起独立运行的 root shell worker，通过 `/data/local/tmp` 下的文件通道提供命令执行能力。

> KGSL 阶段提供的是**临时 root 命令通道**，内核补丁与 root worker 在重启后会失效；如需进一步完成**持久化 Bootloader 解锁**（使 `fastboot boot` 与 `fastboot flash` 跨冷重启持续生效并正常冷启动原厂 Wear OS），请继续阅读 [`docs/bootloader-unlock.zh-CN.md`](docs/bootloader-unlock.zh-CN.md)。

## 快速开始

### 1. 编译

需要 Linux 主机、`bash`、`adb`，以及 Zig（`zig cc`）或 Android NDK r27（通过 `ANDROID_NDK_ROOT` 指定）。

```bash
./scripts/build.sh
# 或显式指定 Zig：
ZIG=/path/to/zig ./scripts/build.sh

```

编译产物输出至 `bin/`（已加入 `.gitignore`）。

### 2. 检查目标

将手表正常启动至 Android，开启 USB 调试并连接主机：

```bash
./scripts/check_target.sh

```

脚本会校验 `ro.boot.hardware=baiji`、Android 9、`armv7l`、`shell` `uid 2000` 以及 `/dev/kgsl-3d0`；若固件或内核与已验证构建不一致，会输出警告。

### 3. 运行 exploit

```bash
./scripts/run_exploit.sh

```

执行成功后会生成 `/data/local/tmp/rootready`（含 `READY` 与 `uid=0(root)`），脚本随后打印 root worker 的 PID。

### 4. 使用 root 通道

```bash
./scripts/root_cmd.sh 'id'
./scripts/root_cmd.sh 'ls -l /dev/block/by-name | head'

```

root worker 是独立运行的 `/system/bin/sh` 进程，持续轮询 `/data/local/tmp/rootcmd`，执行后将结果写入 `/data/local/tmp/rootout`，重启后自动失效。

### 5. 持久化 Bootloader 解锁（可选）

在 root worker 已就绪且开发者选项中已开启 **OEM 解锁** 的前提下：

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
# 确认 Wear OS 正常启动后再落盘并冷重启：
# adb reboot bootloader && fastboot flash boot out/boot_unlocked_km_bridge.img && fastboot reboot
```

完整原理解析、安全校验与回滚原厂方法见 [`docs/bootloader-unlock.zh-CN.md`](docs/bootloader-unlock.zh-CN.md)。

## 9008/EDL 紧急救援

若早期启动实验使手表停留在 `05c6:900e`（SBL1 Sahara memory-debug），
[`docs/emergency-download.zh-CN.md`](docs/emergency-download.zh-CN.md) 记录了已验证的
免拆机路径：切换到 `05c6:9008`、完成 Sahara 上传，再交接 Firehose。

辅助脚本位于 [`tools/edl/`](tools/edl/README.zh-CN.md)。应先启动上传器等待，
再将手表直连主机根口，并以 root 权限运行触发脚本；运行环境需要 Python 3 与
PyUSB。

仓库不包含 Firehose loader、漏洞载荷、厂商镜像或 EDL 客户端。在原厂 GPT 下，
Firehose 是救援底牌，不是另一条持久解锁路径。

## 目录结构

| 路径 | 用途 |
| --- | --- |
| `src/kgsl_baiji.c` | 核心临时 root 工具与 root worker 实现 |
| `src/km_bridge_init.c` | 预启动 Keymaster TA 桥接，用于在 `VB_L` 解锁态下正常冷启动原厂 Wear OS |
| `src/probes/` | 分阶段 KGSL / PTE 研究探针 |
| `tools/mmc_extcsd.c` | 只读查看 eMMC `EXT_CSD` 字段 |
| `tools/mmc_wpinfo.c` | 只读扫描 `CMD31` 写保护组状态 |
| `tools/edl/` | `900e -> 9008` 触发与 Sahara 上传辅助脚本 |
| `scripts/build.sh` | 编译所有静态 ARMv7 可执行文件 |
| `scripts/check_target.sh` | 基于 ADB 的只读目标环境检查 |
| `scripts/run_exploit.sh` | 推送并运行 `kgsl_baiji`，等待 root worker 就绪 |
| `scripts/root_cmd.sh` | 通过 root worker 执行单条命令 |
| `scripts/backup_partitions.sh` | 带 SHA-256 双端校验的 GPT、`boot`、`devinfo`、`aboot` 备份脚本 |
| `scripts/patch_gpt_keymaster.py` | 重命名 GPT `keymaster` -> `keymasteX` 并重算主/备表 CRC32 |
| `scripts/apply_gpt_unlock.sh` | 带前置基线核验与回读校验的 GPT 写入/回滚脚本 |
| `scripts/build_unlocked_boot.py` | 基于本机原厂 `boot.img` 与 `km_bridge_init` 打包解锁引导镜像（自动提取 `os_version`） |
| `docs/bootloader-unlock.zh-CN.md` | 持久化 Bootloader 解锁根因分析、完整步骤与回滚指南 |
| `docs/emergency-download.zh-CN.md` | 9008/EDL 恢复流程、实测案例、失败模式与 Firehose 交接 |
| `docs/architecture.zh-CN.md` | 临时 root 架构、关键常量与限制说明 |
| `docs/reproduction.zh-CN.md` | 临时 root 复现步骤与实测验证记录 |
| `docs/root-worker-protocol.zh-CN.md` | 文件命令协议与信任边界 |
| `docs/README.zh-CN.md` | 文档索引与推荐阅读顺序 |
| `LICENSES/` | 保留的上游第三方许可证文本 |
| `THIRD_PARTY_NOTICES.md` | 上游代码来源与署名清单 |

## 安全与限制

* 仅限在你本人拥有或获得明确授权的设备上测试与研究。
* 利用过程中会伪造 PTE 修改内核内存，失败时可能导致 KGSL 卡死、内核 panic 或自动重启；遇异常请先强制重启，确认设备稳定后再重试。
* 当前入口限定为 `adb shell`（`uid 2000`），且提权前会校验当前凭据为 `uid 2000`。
* root worker 是无鉴权的本地文件命令通道，仅适用于实验设备，切勿在共享或不可信环境中驻留。
* `900e -> 9008` 触发脚本会复位直连主机的根口。设备出现 `9008` 后必须停止 USB 操作；继续复位会导致枚举卡死，只能通过实体按键强制重启。

### 诊断环境变量

`kgsl_baiji.c` 支持以下两个环境变量：

* `UIDONLY=1`：清除伪造 PTE 后直接退出，不启动 root worker。
* `DUMP=1`：将 32 MiB 内核内存诊断数据转储至 `/data/local/tmp/kdump.bin`；其中可能包含运行期敏感信息，切勿提交到仓库或对外分享。

## 许可证

本仓库原创内容采用 **MITNC-1.0（MIT + NO CLAUDE）**，SPDX 标识为 `LicenseRef-MITNC-1.0`；许可证采用 [`the-shop/mitnc`](https://github.com/the-shop/mitnc/releases/tag/v1.0) 冻结的 v1.0 原文，仅替换版权持有人行。

仓库中的 `baiji` 适配代码部分衍生自公开的 KGSL/MSM8953 研究项目（MIT 许可）。上游版权与许可声明完整保留于 [`LICENSES/MIT-kgsl-1905-msm8953.txt`](LICENSES/MIT-kgsl-1905-msm8953.txt) 及 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)：上游既有部分继续受 MIT 许可约束，MITNC-1.0 仅适用于 `baiji` 特定适配与本仓库原创内容。

## 致谢

* **Gonvar** 及 KGSL / MSM8953 研究贡献者：提供了公开的 ARM32 exploit 框架、技术文档与 MIT 许可代码。
* **TAKIANFIF** 及公开的 CVE-2021-1905 研究脉络。
* **Qualcomm** 与 **Google**：公开披露并修复相关漏洞。
* 所有持续记录与留档早期 Wear OS 硬件资料的玩家与研究者。
