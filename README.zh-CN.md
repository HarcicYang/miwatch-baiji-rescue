# 小米手表初代（`baiji`）— 用户态临时 root 工具链

[![License: MITNC-1.1](https://img.shields.io/badge/License-MITNC--1.1-red.svg)](https://github.com/the-shop/mitnc/blob/v1.1/LICENSE)

本项目用于复现初代小米手表（`baiji`）上的**用户态临时 `uid 0`**：从
`adb shell`（`uid 2000`）进入，不依赖解锁 bootloader、第三方 recovery 或拆机。

English documentation: [`README.md`](README.md)

仓库只包含源代码和文档，不包含出厂固件、分区转储、厂商二进制、反编译产物、
预编译可执行文件及其衍生物。

## 已验证目标

| 项目 | 值 |
|---|---|
| 设备 | 小米手表初代，代号 `baiji`，产品 `baiji_sw`，型号 `Mi_Watch` |
| SoC / 架构 | Qualcomm MSM8909W，`armv7l` |
| 系统 / 版本 | 基于 Android 9 的 Wear OS，`PXDP.210508.001.XM129` |
| 内核 | `4.9.112-g27615abb1e7c-ab6989574` |
| 入口 | `adb shell`，`uid=2000(shell)`，SELinux enforcing |
| 攻击面 | `/dev/kgsl-3d0`（Qualcomm KGSL） |

该利用链使用与特定构建绑定的物理地址和凭据结构偏移。换机型、换固件或换内核后，
必须重新验证这些常量，不能直接假设可用。

## 实现流程

本工具链基于公开研究
[`Gonvar/kgsl-1905-msm8953`](https://github.com/Gonvar/kgsl-1905-msm8953)
的 CVE-2021-1905 路线，适配到 baiji 的 ARMv7 内核：

1. 双重映射 KGSL GPU 对象，释放受跟踪对象并保留孤立的用户态映射，再用
   `memfd` 映射喷溅释放页。
2. 使用 GPU 的 `CP_COND_WRITE` 作为硬件探测原语，区分数据页和页表页，并通过
   仅修改软件 PTE 的 `mincore` 检查确认页表归属。
3. 推导软件/硬件 PTE 属性，伪造 2 MiB 物理内存窗口的 PTE。
4. 将目标的 `selinux_enforcing` 置零，扫描物理内存找到当前任务
   （`comm` 为 `kx<pid>`），确认凭据中为 uid 2000，再改为 uid 0 并补全权限位。
5. 在 `fork` 前清掉伪造 PTE，然后拉起独立运行的 root shell worker，提供
   `/data/local/tmp` 下的文件命令通道。

这只是一个**临时 root 命令通道**。内核凭据修改、SELinux permissive 状态和 root
worker 都会在重启后消失。它不是 Magisk，也不是持久化 `su`，更不是 bootloader
解锁。

## 快速开始

### 1. 编译

需要 Linux 主机、`bash`、`adb`，以及 Zig（`zig cc`）或安装好的 Android NDK r27
（通过 `ANDROID_NDK_ROOT` 指定）。

```bash
./scripts/build.sh
# 或显式指定 Zig：
ZIG=/path/to/zig ./scripts/build.sh
```

产物位于 `bin/`，已被 `.gitignore` 忽略。

### 2. 检查目标

将手表正常启动到 Android，打开 USB 调试并连接主机：

```bash
./scripts/check_target.sh
```

脚本会检查 `ro.boot.hardware=baiji`、Android 9、`armv7l`、shell uid 2000 和
`/dev/kgsl-3d0`；如果固件或内核与已验证版本不同，会给出警告。

### 3. 运行 exploit

```bash
./scripts/run_exploit.sh
```

成功后会生成 `/data/local/tmp/rootready`，其中包含 `READY` 和
`uid=0(root)`；随后脚本会打印 root worker pid。

### 4. 使用 root 通道

```bash
./scripts/root_cmd.sh 'id'
./scripts/root_cmd.sh 'ls -l /dev/block/by-name | head'
```

root worker 是一个独立运行的 `/system/bin/sh` 进程：它轮询
`/data/local/tmp/rootcmd`，执行后把结果写到 `/data/local/tmp/rootout`，重启后
消失。

## 目录

| 路径 | 用途 |
|---|---|
| `src/kgsl_baiji.c` | 最终 exploit 和 root worker |
| `src/probes/` | 分阶段 KGSL/PTE 研究探针 |
| `tools/mmc_extcsd.c` | 只读 EXT_CSD 字段查看 |
| `tools/mmc_wpinfo.c` | 只读 CMD31 写保护组扫描 |
| `scripts/build.sh` | 编译 exploit、探针和工具 |
| `scripts/check_target.sh` | ADB 只读环境检查 |
| `scripts/run_exploit.sh` | 推送并运行 exploit，等待 root worker |
| `scripts/root_cmd.sh` | 通过 root worker 执行命令 |
| `docs/architecture.zh-CN.md` | 链路阶段、常量和限制 |
| `docs/reproduction.zh-CN.md` | 详细复现与验证记录 |
| `docs/root-worker-protocol.zh-CN.md` | 文件协议和信任边界 |
| `LICENSES/` | 保留的上游许可证 |
| `THIRD_PARTY_NOTICES.md` | 上游来源和署名 |

## 安全与限制

- 仅在你拥有或明确获授权的硬件上使用。
- exploit 通过伪造 PTE 修改内核凭据；失败时可能导致 KGSL 卡死、内核 panic 或
  重启。发生异常后先断电重启，确认设备稳定后再试。
- 当前入口固定从 `adb shell`（uid 2000）触发，凭据检查也会校验 uid 2000。
- root worker 是无认证的本地文件通道，只适合实验设备，不要暴露在共享或不可信
  环境中。
- `kgsl_baiji.c` 中有两个诊断环境变量：
  - `UIDONLY=1`：清掉 PTE 后直接退出，不拉起 root worker。
  - `DUMP=1`：将 32 MiB 内核内存诊断数据写到
    `/data/local/tmp/kdump.bin`，请不要将这些数据提交到仓库。

## 许可证

仓库使用 **MITNC-1.1（MIT + No Capture）**，SPDX 标识为
`LicenseRef-MITNC-1.1`，许可证文本取自
[`the-shop/mitnc`](https://github.com/the-shop/mitnc)。它是 source-available
许可，不是 OSI 开源许可；对非 Excluded Party，商业使用仍被允许。详见
[`LICENSE`](LICENSE)。

baiji 适配代码部分来源于 KGSL/MSM8953 研究者的 MIT 许可工作；上游版权和许可
声明保留在
[`LICENSES/MIT-kgsl-1905-msm8953.txt`](LICENSES/MIT-kgsl-1905-msm8953.txt)
和 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) 中。上游部分继续受 MIT
许可约束，MITNC-1.1 适用于 baiji 特定工作。

## 致谢

- **Gonvar** 和 KGSL/MSM8953 研究贡献者提供的公开 ARM32 exploit 框架、技术文档
  与 MIT 许可。
- **TAKIANFIF** 及公开的 CVE-2021-1905 研究脉络。
- Qualcomm 和 Google 的漏洞披露与修复。
- 所有记录旧款 Wear OS 硬件的设备所有者与研究者。
