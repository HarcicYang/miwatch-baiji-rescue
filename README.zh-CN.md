# 小米手表初代（`baiji`）— 用户态临时 root 工具链

[![License: MITNC-1.1](https://img.shields.io/badge/License-MITNC--1.1-red.svg)](https://github.com/the-shop/mitnc/blob/v1.1/LICENSE)

[English](README.md) | **简体中文**

本项目用于在初代小米手表（`baiji`）上复现**用户态临时 root（`uid 0`）**：从 `adb shell`（`uid 2000`）触发，无需解锁 Bootloader、刷入第三方 Recovery 或拆机。

本仓库仅包含源代码与文档，**不包含**出厂固件、分区转储、厂商专有二进制、反编译产物、预编译可执行文件及其衍生物。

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

本工具链基于公开研究 [`Gonvar/kgsl-1905-msm8953`](https://github.com/Gonvar/kgsl-1905-msm8953) 的 CVE-2021-1905 思路，针对 `baiji` 的 ARMv7 内核完成适配：

1. 双重映射 KGSL GPU 对象，释放受跟踪对象并保留孤立的用户态映射，随后用 `memfd` 映射喷溅已释放的物理页。
2. 利用 GPU 的 `CP_COND_WRITE` 作为硬件探测原语，区分普通数据页与页表页，并通过仅修改软件 PTE 的 `mincore` 检查确认页表归属。
3. 推导软件/硬件 PTE 属性，伪造覆盖 2 MiB 物理内存窗口的 PTE。
4. 将 `selinux_enforcing` 置零，扫描物理内存定位当前进程（`comm` 为 `kx<pid>`），校验凭据确为 `uid 2000` 后改写为 `uid 0` 并补齐 capability 权限位。
5. 在 `fork` 前清除伪造 PTE，随后拉起独立运行的 root shell worker，通过 `/data/local/tmp` 下的文件通道提供命令执行能力。

> 本工具仅提供**临时 root 命令通道**：内核凭据修改、SELinux permissive 状态与 root worker 均会在重启后失效。它不是 Magisk，不是持久化 `su`，也不是 Bootloader 解锁方案。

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

## 目录结构

| 路径 | 用途 |
| --- | --- |
| `src/kgsl_baiji.c` | 核心 exploit 与 root worker 实现 |
| `src/probes/` | 分阶段 KGSL / PTE 研究探针 |
| `tools/mmc_extcsd.c` | 只读查看 eMMC `EXT_CSD` 字段 |
| `tools/mmc_wpinfo.c` | 只读扫描 `CMD31` 写保护组状态 |
| `scripts/build.sh` | 编译 exploit、探针与辅助工具 |
| `scripts/check_target.sh` | 基于 ADB 的只读目标环境检查 |
| `scripts/run_exploit.sh` | 推送并运行 exploit，等待 root worker 就绪 |
| `scripts/root_cmd.sh` | 通过 root worker 执行单条命令 |
| `docs/architecture.zh-CN.md` | 利用链阶段、关键常量与限制说明 |
| `docs/reproduction.zh-CN.md` | 完整复现步骤与实测验证记录 |
| `docs/root-worker-protocol.zh-CN.md` | 文件命令协议与信任边界 |
| `LICENSES/` | 保留的上游第三方许可证文本 |
| `THIRD_PARTY_NOTICES.md` | 上游代码来源与署名清单 |

## 安全与限制

* 仅限在你本人拥有或获得明确授权的设备上测试与研究。
* 利用过程中会伪造 PTE 修改内核内存，失败时可能导致 KGSL 卡死、内核 panic 或自动重启；遇异常请先强制重启，确认设备稳定后再重试。
* 当前入口限定为 `adb shell`（`uid 2000`），且提权前会校验当前凭据为 `uid 2000`。
* root worker 是无鉴权的本地文件命令通道，仅适用于实验设备，切勿在共享或不可信环境中驻留。

### 诊断环境变量

`kgsl_baiji.c` 支持以下两个环境变量：

* `UIDONLY=1`：清除伪造 PTE 后直接退出，不启动 root worker。
* `DUMP=1`：将 32 MiB 内核内存诊断数据转储至 `/data/local/tmp/kdump.bin`；其中可能包含运行期敏感信息，切勿提交到仓库或对外分享。

## 许可证

本仓库主许可采用 **MITNC-1.1（MIT + No Capture）**，SPDX 标识为 `LicenseRef-MITNC-1.1`，全文源自 [`the-shop/mitnc`](https://github.com/the-shop/mitnc)（详见 [`LICENSE`](https://www.google.com/search?q=LICENSE)）。该协议属于 source-available 许可，而非 OSI 认证的开源许可；对于非 Excluded Party，仍允许商业使用。

仓库中的 `baiji` 适配代码部分衍生自公开的 KGSL/MSM8953 研究项目（MIT 许可）。上游版权与许可声明完整保留于 [`LICENSES/MIT-kgsl-1905-msm8953.txt`](https://www.google.com/search?q=LICENSES/MIT-kgsl-1905-msm8953.txt) 及 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)：上游既有部分继续受 MIT 许可约束，MITNC-1.1 仅适用于 `baiji` 特定适配与本仓库原创内容。

## 致谢

* **Gonvar** 及 KGSL / MSM8953 研究贡献者：提供了公开的 ARM32 exploit 框架、技术文档与 MIT 许可代码。
* **TAKIANFIF** 及公开的 CVE-2021-1905 研究脉络。
* **Qualcomm** 与 **Google**：公开披露并修复相关漏洞。
* 所有持续记录与留档早期 Wear OS 硬件资料的玩家与研究者。
