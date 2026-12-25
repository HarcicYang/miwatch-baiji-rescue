# 架构与目标说明

[English](architecture.md) | **简体中文**

## 范围

本文记录已验证版本初代小米手表（`baiji`）的用户态临时 root 链路。仓库另外
提供可逆的 Bootloader 解锁流程和 9008/EDL 救援工具；本页只介绍 KGSL/PTE
利用链。

已验证的目标基线：

| 属性 | 值 |
|---|---|
| `ro.product.model` | `Mi_Watch` |
| `ro.boot.hardware` | `baiji` |
| Android 版本 | `9` |
| Fingerprint | `Xiaomi/baiji_sw/baiji:9/PXDP.210508.001.XM129/PXDP.210508.001.XM129:user/release-keys` |
| 内核 | `4.9.112-g27615abb1e7c-ab6989574` |
| 架构 | `armv7l` |
| 入口身份 | `uid=2000(shell)` |
| 利用前 SELinux | `Enforcing` |

已验证内核配置没有启用 KASLR 基址随机化，exploit 使用固定物理地址。这让链路
比较紧凑，同时也使它强依赖具体构建版本。

## 利用阶段

最终源码是 [`src/kgsl_baiji.c`](../src/kgsl_baiji.c)，各阶段与输出中的
`printf` 里程碑一一对应。

### 1. KGSL 初始化与双重映射

- 打开 `/dev/kgsl-3d0`。
- 分配 GPU 命令、标记和结果缓冲。
- 使用 `KGSL_CONTEXT_PREAMBLE | KGSL_CONTEXT_NO_GMEM_ALLOC` 创建绘制上下文。
- 分配一个带 `USE_CPU_MAP` 的 2 MiB GPU 对象，映射一次，用 `mremap` 缩短首个
  映射，再映射一次，然后释放受跟踪的 GPU 对象。
- 将进程绑定到 CPU（默认为 CPU 0，也可以用 argv 覆盖）。

释放后的对象留下一个孤立的 GPU 地址范围，后续可能覆盖到被回收的普通用户页。

### 2. 页喷溅与硬件 oracle

- 创建带签名词的 `memfd` 后备文件。
- 对后备文件做 1000 个固定的 2 MiB 映射（`RBASE = 0x20000000`，
  `RSTRIDE = 0x200000`），触碰后解除映射，并在释放 KGSL 对象后再次喷溅，使
  释放页可能变成页表页。
- 用命令缓冲中的 `CP_COND_WRITE` 对 GPU 地址做位测试，不通过 CPU 直接读取目标
  内存。结果字构成候选页的三态读取 oracle。

### 3. 候选页验证与 PTE 伪造

- 第一阶段检查签名偏移和附近缺失的字，筛选可能的 PTE 页。
- 第二阶段用目标上观察到的软件/硬件 PTE 位模式（`0x7df` / `0x75f` 及高位为
  零）进一步缩小候选。
- 对每个强候选页，把 PTE 槽 8 临时改成 entry 0，检查对应映射的 `mincore()`
  present 位。发生翻转的映射就是该候选页表页的拥有者。
- 将槽 8 恢复为零，并从真实 entry 推导软件属性 `sw_rw_attr` 和硬件属性
  `hw_rw_attr`。

确认页表页后，可以向选定的用户映射伪造一个 2 MiB 物理窗口。每次访问物理窗口
前，`write_all_ptes()` 重写全部 512 个 PTE，并执行 cache thrash。

### 4. SELinux 与凭据修改

- 映射包含 `SELINUX_ENFORCING_PA` 的物理窗口，将 enforcing 字写零。
- 从 `PHYS_BASE` 到 `PHYS_END` 按 2 MiB 步长扫描物理窗口，跳过两个已知问题区间。
- 通过进程 `comm`（`kx<pid>`）和附近成对 PID 字定位当前 task。
- 从 task 读取 `real_cred` 和 `cred` 指针，确认两个凭据块都包含连续 8 个值为
  2000 的 uid 字段，然后改写 uid/gid 和能力位。

进程现在处于 permissive 内核状态下的 `uid 0`。链路不执行 SELinux domain
转换；worker 保持 shell 上下文，只是在 permissive 策略下运行。

### 5. 清理与 root worker

- 在 `fork` 之前清除所有伪造 PTE，并恢复信号处理函数。
- 创建独立的 `/system/bin/sh` worker，重定向标准流到 `/dev/null`，忽略终端
  信号，写入 `/data/local/tmp/rootready`，并提供文件命令通道。
- 父进程报告 worker pid 后退出；worker 一直存活到重启或被显式结束。

## 目标相关常量

这些值位于 `src/kgsl_baiji.c`，仅对已验证构建成立：

| 常量 | 值 | 作用 |
|---|---:|---|
| `PHYS_BASE` | `0x80000000` | 扫描物理内存的起点 |
| `PHYS_END` | `0xb0000000` | 扫描物理内存的终点 |
| `PAGE_OFFSET` | `0xc0000000` | ARM 内核直接映射基址 |
| `PHYS_OFFSET` | `0x80000000` | 直接映射到物理地址的偏移 |
| `SELINUX_ENFORCING_PA` | `0x812dc000` | enforcing 字的物理地址 |
| `WINDOW_SIZE` | `0x200000` | 伪造映射窗口（2 MiB） |
| `RBASE` / `RSTRIDE` | `0x20000000` / `0x200000` | 1000 个页喷溅区域 |
| `NREG` / `NPAGES` | `1000` / `512` | 喷溅区域数和 PTE 页数 |
| 预期调用者 uid | `2000` | 在凭据块中验证 |

扫描会跳过物理窗口 `0x87a00000-0x8dc00000` 和 `0x83000000-0x83c00000`。这些
排除范围属于已验证链路的一部分，移植时需要重新核对。

## 诊断开关

- `UIDONLY=1`：清除伪造 PTE 后停止，打印身份和上下文，用于确认凭据修改是否
  落地。
- `DUMP=1`：把目标上的 `0x80000000-0x82000000`（32 MiB）写入
  `/data/local/tmp/kdump.bin`。产生的转储属于设备数据，不要公开提交。

## 非目标与限制

- 不持久化跨重启 root。
- 不提供带认证的 `su` 守护进程。
- 不适配其他 uid 或厂商构建。
- 不修改已签名引导分区（`sbl1`、`tz`、`aboot`）。
- 不分发固件、分区镜像或反编译 bootloader 材料。
