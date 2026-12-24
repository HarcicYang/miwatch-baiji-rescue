# Third-party notices

This repository contains original baiji-specific work plus adaptations of
MIT-licensed research code.

## Gonvar / KGSL-MS8953 research

- Upstream repositories:
  - <https://github.com/Gonvar/kgsl-1905-msm8953>
  - <https://github.com/Gonvar/movistar-home-root> (same tree and commit)
- Tested upstream commit:
  `57b27e130211893adfa9929a7280ca78f388e840`
- Upstream license: MIT
- Preserved license text:
  [`LICENSES/MIT-kgsl-1905-msm8953.txt`](LICENSES/MIT-kgsl-1905-msm8953.txt)

The final exploit (`src/kgsl_baiji.c`) and the stepwise probes under
`src/probes/` were adapted in whole or in part from the upstream KGSL research
harness. The baiji changes include target-specific ARMv7 physical constants,
the physical-memory task/credential scan, the uid-2000 credential rewrite, the
detached root worker, and the supporting build/control scripts.

The upstream MIT terms, copyright notice, and research/ethics notice continue to
apply to the upstream-derived portions. The baiji-specific modifications and
all original files in this repository are released under MITNC-1.1; see
[`LICENSE`](LICENSE).

## MITNC-1.1 license text

The root license text is taken from
<https://github.com/the-shop/mitnc> (version `v1.1`). Only the copyright
holder line was changed, following the upstream adoption instructions:

```text
Copyright (c) 2026 Harcic Yang and contributors
```

The license is source-available and not OSI-approved. It is not a license to
use or ingest this repository through an Excluded Party as defined in the
license text.

## Prior art and credits

- TAKIANFIF's public CVE-2021-1905/CVE-2021-1906 research index.
- The public Qualcomm KGSL vulnerability fixes and Google's May 2021 Android
  Security Bulletin.
- The KGSL/MSM8953 research contributors named in the upstream `CREDITS.md`.
- All maintainers and community members documenting old Wear OS hardware.

## Excluded material

No proprietary binaries or binary derivatives are shipped in this repository.
In particular, the repository does not contain:

- boot, recovery, system, vendor, or other partition images;
- bootloader binaries, disassembly, decompiler output, or extracted data;
- vendor shared libraries or firmware blobs;
- kernel dumps or device-specific diagnostic dumps;
- precompiled exploit, probe, or helper binaries.

Only source code, build scripts, research notes, and license/notice files are
included.
