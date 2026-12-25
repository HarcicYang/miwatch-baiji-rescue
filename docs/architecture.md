# Architecture and target notes

**English** | [简体中文](architecture.zh-CN.md)

## Scope

This document describes the userland temporary-root chain for the tested Xiaomi
Mi Watch (`baiji`) build. The same repository separately provides a reversible
bootloader-unlock workflow and 9008/EDL recovery helpers; this page covers the
KGSL/PTE exploit only.

Verified target baseline:

| Property | Value |
|---|---|
| `ro.product.model` | `Mi_Watch` |
| `ro.boot.hardware` | `baiji` |
| Android release | `9` |
| Fingerprint | `Xiaomi/baiji_sw/baiji:9/PXDP.210508.001.XM129/PXDP.210508.001.XM129:user/release-keys` |
| Kernel | `4.9.112-g27615abb1e7c-ab6989574` |
| Architecture | `armv7l` |
| Entry identity | `uid=2000(shell)` |
| SELinux before exploit | `Enforcing` |

The tested kernel configuration does not enable KASLR base randomisation, and
the exploit uses fixed physical addresses. This makes the chain compact but
strongly build-specific.

## Exploit stages

The final source is [`src/kgsl_baiji.c`](../src/kgsl_baiji.c). Its stages map
directly to the `printf` milestones:

### 1. KGSL setup and double-map

- Open `/dev/kgsl-3d0`.
- Allocate GPU command, marker, and result buffers.
- Create a draw context with `KGSL_CONTEXT_PREAMBLE | KGSL_CONTEXT_NO_GMEM_ALLOC`.
- Allocate a `USE_CPU_MAP` 2 MiB GPU object, map it, shrink the first mapping
  with `mremap`, map it a second time, then free the tracked GPU object.
- Pin the process to a CPU (default CPU 0; an optional argv value overrides it).

The freed object leaves an orphan GPU address range that can later overlap
reclaimed user pages.

### 2. Page spray and hardware oracle

- Create a `memfd` backing with signature words at known page offsets.
- Map 1000 fixed 2 MiB aliases over the backing (`RBASE = 0x20000000`,
  `RSTRIDE = 0x200000`), touch them, unmap, and respray after freeing the KGSL
  object so the freed pages can become page-table pages.
- Use `CP_COND_WRITE` commands in command buffers to test bits at GPU addresses
  without reading them through the CPU. The result words in GPU memory provide
  a three-state read oracle for candidate pages.

### 3. Candidate verification and PTE forgery

- Stage 1 checks signature offsets and absent nearby words to identify likely
  PTE pages.
- Stage 2 narrows candidates using the software/hardware PTE bit patterns seen
  on the target (`0x7df` / `0x75f` and high-bit absence).
- For each strong candidate, temporarily overwrite PTE slot 8 with entry 0 and
  check `mincore()` on the corresponding user mappings. The mapping whose
  present bit flips owns the candidate PTE page.
- Restore slot 8 to zero and derive software (`sw_rw_attr`) and hardware
  (`hw_rw_attr`) attributes from the live entries.

The verified PTE page is then used to map a 2 MiB physical window into the
chosen user mapping. `write_all_ptes()` rewrites all 512 PTE entries, followed
by a cache-thrashing pass before every physical-window access.

### 4. SELinux and credential patch

- Map the physical window containing `SELINUX_ENFORCING_PA` and write zero to
  the enforcing word.
- Scan physical windows from `PHYS_BASE` to `PHYS_END` in 2 MiB steps, skipping
  two known problematic ranges.
- Locate the process task by its `comm` value (`kx<pid>`) and a nearby pair of
  matching pid words.
- Read `real_cred` and `cred` pointers from the task, validate that both
  credential blocks contain eight consecutive uid values of 2000, and rewrite
  the credential uid/gid and capability words.

The process is now `uid 0` in the permissive kernel state. No SELinux domain
transition is performed; the spawned worker retains its shell context and
operates under the permissive policy.

### 5. Teardown and root worker

- Clear all forged PTE entries and restore the signal handlers before forking.
- Fork a detached `/system/bin/sh` worker, redirect its standard streams to
  `/dev/null`, ignore terminal signals, write `/data/local/tmp/rootready`, and
  serve the file-based command channel.
- The parent exits after reporting the worker pid; the worker survives until
  reboot or explicit termination.

## Target-specific constants

These values are in `src/kgsl_baiji.c` and are valid only for the tested build:

| Constant | Value | Role |
|---|---:|---|
| `PHYS_BASE` | `0x80000000` | start of scanned physical range |
| `PHYS_END` | `0xb0000000` | end of scanned physical range |
| `PAGE_OFFSET` | `0xc0000000` | ARM kernel direct-map base |
| `PHYS_OFFSET` | `0x80000000` | physical base for direct-map conversion |
| `SELINUX_ENFORCING_PA` | `0x812dc000` | physical address of the enforcing word |
| `WINDOW_SIZE` | `0x200000` | forged mapping window (2 MiB) |
| `RBASE` / `RSTRIDE` | `0x20000000` / `0x200000` | 1000-region page spray |
| `NREG` / `NPAGES` | `1000` / `512` | spray and PTE page counts |
| expected caller uid | `2000` | validated in credential blocks |

The scan skips physical windows `0x87a00000-0x8dc00000` and
`0x83000000-0x83c00000`. These exclusions are part of the tested chain and
should be rechecked during porting.

## Diagnostic controls

- `UIDONLY=1`: stop after clearing the forged PTEs and print identity/context
  information; useful when checking whether the credential patch landed.
- `DUMP=1`: on the target, write `0x80000000-0x82000000` (32 MiB) to
  `/data/local/tmp/kdump.bin`. Treat any resulting dump as device data and do
  not publish it.

## Non-goals and constraints

- No persistence across reboot.
- No authenticated `su` daemon.
- No adaptation to other UIDs or manufacturers' builds.
- No modification of signed bootloader partitions (`sbl1`, `tz`, `aboot`).
- No vendored firmware, partition images, or decompiled bootloader material.
