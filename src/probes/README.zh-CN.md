# 研究探针

English version: [`README.md`](README.md)

这些小型 ARMv7 程序记录了把 KGSL 链适配到 `baiji` 过程中使用的中间检查。它们
不是最终 root 命令通道所必需的组件，也不能代替阅读 `src/kgsl_baiji.c`。

| 探针 | 目的 |
|---|---|
| `kgsl_a3xx_test.c` | 检查 KGSL 命令提交、`CP_MEM_WRITE` 和 scratch 寄存器往返 |
| `kgsl_mremap_probe.c` | 观察 `USE_CPU_MAP` 对象的分配→缩短→第二次映射生命周期 |
| `kgsl_orphan_probe.c` | 验证释放对象后的孤立 GPU 地址仍能访问喷溅页 |
| `kgsl_reg_roundtrip.c` | 测试 `CP_REG_TO_MEM` / `CP_MEM_TO_REG` 行为 |
| `kgsl_read_probe.c` | 分析通过 GPU 命令路径的读取 |
| `kgsl_copy_probe.c` | 分析命令流中的复制/等待顺序 |
| `kgsl_oracle_probe.c` | 用 `CP_COND_WRITE` 做位测试 oracle |
| `kgsl_reclaim_probe.c` | 喷溅页表候选页，并用纯软件 PTE 的 `mincore` 检查验证归属 |
| `pagemap_probe.c` | 检查调用进程上下文中 `/proc/self/pagemap` 是否暴露 PFN |

可在仓库根目录运行 `scripts/build.sh` 构建全部探针。每个探针只会打印诊断输出，
不会安装持久化机制。

这些探针包含目标相关常量和 UAPI 定义，应作为研究仪器而不是通用 Android 工具
使用。它们部分改编自 MIT 许可的 Gonvar KGSL 研究框架；详见
[`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md)。
