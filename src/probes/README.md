# Research probes

中文版本：[`README.zh-CN.md`](README.zh-CN.md)

These small ARMv7 payloads record the intermediate checks used while adapting
the KGSL chain to `baiji`. They are not required for the final root command
channel and are not a substitute for reading `src/kgsl_baiji.c`.

| Probe | Purpose |
|---|---|
| `kgsl_a3xx_test.c` | Check KGSL command submission, `CP_MEM_WRITE`, and scratch-register round trips |
| `kgsl_mremap_probe.c` | Observe the alloc → shrink → second-map lifecycle of a `USE_CPU_MAP` object |
| `kgsl_orphan_probe.c` | Verify the freed object's orphan GPU address still reaches a sprayed page |
| `kgsl_reg_roundtrip.c` | Test `CP_REG_TO_MEM` / `CP_MEM_TO_REG` scratch-register behavior |
| `kgsl_read_probe.c` | Characterize reads through the GPU command path |
| `kgsl_copy_probe.c` | Characterize command-stream copy/wait ordering |
| `kgsl_oracle_probe.c` | Exercise `CP_COND_WRITE` as a bit-test oracle |
| `kgsl_reclaim_probe.c` | Spray page-table candidates and verify ownership through a software-PTE-only `mincore` check |
| `pagemap_probe.c` | Check whether `/proc/self/pagemap` exposes PFN information in the caller context |

Build them with `../scripts/build.sh` (from the repository root) or compile an
individual file with the same ARMv7 static command. Each probe exits or prints
diagnostics; none installs persistence.

The probes contain target-oriented constants and UAPI definitions. Treat them
as research instrumentation, not portable Android tools. They are adapted in
part from the MIT-licensed Gonvar KGSL research harness; see
[`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).
