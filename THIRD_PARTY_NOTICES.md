# Third-party notices

This repository contains original `baiji`-specific work alongside adaptations of MIT-licensed research code.

## Gonvar / KGSL-MSM8953 research

- **Upstream repositories:**
  - [Gonvar/kgsl-1905-msm8953](https://github.com/Gonvar/kgsl-1905-msm8953)
  - [Gonvar/movistar-home-root](https://github.com/Gonvar/movistar-home-root) (same tree and commit)
- **Tested upstream commit:** `57b27e130211893adfa9929a7280ca78f388e840`
- **Upstream license:** MIT
- **Preserved license text:** [`LICENSES/MIT-kgsl-1905-msm8953.txt`](LICENSES/MIT-kgsl-1905-msm8953.txt)

The final exploit (`src/kgsl_baiji.c`) and the stepwise probes under `src/probes/` were adapted in whole or in part from the upstream KGSL research harness. The `baiji`-specific changes include target-specific ARMv7 physical constants, the physical-memory task/credential scan, the `uid 2000` credential rewrite, the detached root worker, and the supporting build and control scripts.

The upstream MIT terms, copyright notice, and research/ethics notice continue to apply to the upstream-derived portions. The `baiji`-specific modifications and all original files in this repository are released under MITNC-1.1; see [`LICENSE`](LICENSE).

## Emergency Download helpers

The scripts under `tools/edl/` are original `baiji` recovery helpers. They use
PyUSB as an external runtime dependency; PyUSB is not vendored in this
repository. They do not contain or redistribute a Firehose loader, Sahara
exploit payload, vendor image, or EDL client.

## MITNC-1.1 license text

The root license text is taken from [`the-shop/mitnc`](https://github.com/the-shop/mitnc) (version `v1.1`, `SPDX-License-Identifier: LicenseRef-MITNC-1.1`). Only the copyright holder line was replaced:

```text
Copyright (c) 2026 Harcic Yang and contributors

```

This is a source-available license, not an OSI-approved open-source license. Commercial use remains permitted for non-Excluded parties; no rights are granted to any Excluded Party (as defined in [`LICENSE`](https://www.google.com/search?q=LICENSE)) for Excluded Uses, subject to the limited independent-user exception in Section 2(d).

## Prior art and credits

* **TAKIANFIF**'s public CVE-2021-1905 / CVE-2021-1906 research index.
* Public Qualcomm KGSL vulnerability fixes and Google's May 2021 Android Security Bulletin.
* The KGSL/MSM8953 research contributors named in the upstream `CREDITS.md`.
* Maintainers and community members documenting legacy Wear OS hardware.

## Excluded material

No proprietary binaries or binary derivatives are shipped in this repository. In particular, this repository excludes:

* `boot`, `recovery`, `system`, `vendor`, and other partition images;
* bootloader binaries, software disassembly, decompiler output, or extracted proprietary data;
* vendor shared libraries and firmware blobs;
* kernel dumps and device-specific diagnostic dumps;
* precompiled exploit, probe, or helper binaries.

Only source code, build scripts, research notes, and license/notice files are included.
