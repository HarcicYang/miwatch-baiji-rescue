# Emergency Download (9008/EDL) recovery (`baiji`)

**English** | [简体中文](emergency-download.zh-CN.md)

This document records the recovery path used when an early boot experiment
leaves the watch at `05c6:900e` (SBL1 Sahara memory-debug). It needs neither
disassembly nor an engineering cable: the transition uses the normal direct
USB connection. The goal is to move the watch to `05c6:9008` (Sahara download /
QDL), upload a user-supplied MSM8909-compatible Sahara image, and reach a
Firehose session for raw partition rescue.

This is a recovery procedure, not a bootloader-unlock method. On stock GPT,
`keymaster` keeps LK in `VB_M`, where `WRITE_KM_DEVICE_STATE` returns success
without persisting anything. A Firehose write to `devinfo` or RPMB therefore
does not make stock `aboot` report `Device unlocked: true`. Use
[`bootloader-unlock.md`](bootloader-unlock.md) for the supported persistent
unlock path. Firehose is the fallback when a failed experiment, such as flashing
an unsigned `aboot`, prevents normal boot.

## Repository boundary

This repository provides:

* `tools/edl/root_single_se0_trigger.py`, which performs the `900e` Sahara
  handshake and synchronizes a single reset pulse on the directly attached host
  root-hub port.
* `tools/edl/sahara_upload_payload.py`, which serves `READ_DATA` requests over
  a fresh `9008` session and completes the Sahara upload.

This repository does not provide:

* a Firehose loader or MSM8909 Sahara exploit payload;
* a signed `prog_emmc_firehose_*.mbn`;
* a Firehose/EDL command-line client;
* vendor partitions, firmware dumps, or binary derivatives.

Use a payload and EDL client you obtained lawfully and are authorized to use.
Record their source, version, licence, and SHA-256 alongside your recovery
notes.

## Requirements

* Linux host with Python 3 and PyUSB available in the active Python environment.
* The watch connected directly to a host **root port**. External hubs were
  tested and did not produce a reliable `9008` transition.
* Root privileges for root-hub control transfers; `detach_kernel_driver()` may
  also require root or an equivalent udev rule for the `qcserial` binding.
* A user-supplied MSM8909-compatible Sahara image and an external EDL client for
  commands after Firehose starts.

Disconnecting or moving the watch during the reset window loses the fresh
Sahara session. Start the uploader before triggering the transition.

## Verified recovery sequence

### 1. Confirm the boot ROM state

Connect the watch directly to a root port and check enumeration:

```bash
lsusb -d 05c6:
```

The starting state for this procedure is `05c6:900e`. `05c6:9008` is already the
later QDL/Sahara download state; do not run the trigger against `9008`.

### 2. Start the uploader first

In terminal A, start the uploader and let it wait for a fresh `9008` device:

```bash
python3 tools/edl/sahara_upload_payload.py \
  --image /path/to/user-supplied-msm8909-image.mbn \
  --wait 180 \
  --watch 30
```

Use the same privilege level required to detach `qcserial` and access the USB
device. If the host uses a udev rule for Qualcomm devices, plain user execution
may be sufficient; otherwise run this command with appropriate privileges.

### 3. Trigger `900e -> 9008`

In terminal B, run the trigger as root:

```bash
sudo python3 tools/edl/root_single_se0_trigger.py
```

If more than one `900e` device is attached across buses, pass `--bus <number>`.
The script rejects a watch connected through an external hub.

The helper performs this sequence:

1. Reads the 48-byte `HELLO_REQ` from `900e`. On the tested watch it reported
   version `2`, minimum version `1`, maximum command packet size `0x400`, and
   mode `2` (`SAHARA_MODE_MEMORY_DEBUG`).
2. Sends `HELLO_RESP(mode=2)` and consumes the `MEMORY_DEBUG` response.
3. Sends `RESET_REQ` (`07 00 00 00 08 00 00 00`) and waits for `RESET_RESP`
   (`08 00 00 00 08 00 00 00`). The response must be consumed; a reset issued
   without it did not work reliably.
4. Waits for SBL1 to disconnect from the root port.
5. Issues one `PORT_RESET` request (`bmRequestType=0x23`, `bRequest=0x03`,
   `wValue=0x0004`) and observes the port enter and leave `PORT_RESET`.
6. Polls USB enumeration for up to `--settle-timeout` seconds and exits `0`
   only when `05c6:9008` appears.

### 4. Confirm the Sahara upload and Firehose handoff

The uploader should report the fresh `HELLO`, one or more `READ_DATA` requests,
and:

```text
END_IMAGE image=... status=0x0
TX DONE
RX DONE_RESP ...
```

After `DONE_RESP`, it watches USB state changes for `--watch` seconds and exits
`0`. A `NONZERO_STATUS` response triggers a reset/re-handshake attempt;
`UPLOAD_NOT_COMPLETED` with exit code `1` means the image was not accepted.

In the successful `baiji` run, an external `edl` client then connected to the
resulting Firehose session and reported `TargetName=8909` with maximum payload
`16384`. It completed GPT inspection, partition reads, an original-`aboot`
write, and reset. The target name and payload limit are observations from that
run; they are not guarantees for every payload.

With an external EDL client, a typical recovery flow is:

```bash
edl printgpt
edl r aboot out/aboot-backup.bin
edl w aboot /path/to/known-good-aboot.bin
edl reset
```

Command names and syntax depend on the EDL client you use. Inspect the GPT and
back up every partition before writing, store the backups outside this
repository, and verify readback SHA-256 hashes before resetting.

## Recorded `baiji` recovery case

During development, an unsigned patched `aboot` was flashed to a `baiji` watch
for an experiment. SBL1 rejected the image at cold boot and the watch
enumerated as `05c6:900e`. It was recovered without disassembly:

1. The `900e -> 9008` transition and Sahara uploader moved the watch into a
   download session.
2. A third-party `CVE-2026-25262` image,
   `msm8909.CVE-2026-25262.zbss_mmuon.mbn` (211,328 bytes), was uploaded. The
   payload is not redistributed by this repository.
3. Sahara completed with `END_IMAGE status=0` and `DONE_RESP`. The external EDL
   client then connected to Firehose and reported `TargetName=8909` with
   maximum payload `16384`.
4. The recovery session ran `printgpt`; read `aboot`, `abootbak`, `devinfo`, and
   `misc` (1 MiB each); wrote the verified stock `aboot.bin` back to `aboot`
   starting at sector `264192` (2048 sectors); and reset the watch.

This restored bootability. It did not unlock the bootloader on stock GPT; the
[`bootloader-unlock.md`](bootloader-unlock.md) workflow is separate.

## Timing observations and failure modes

These findings come from the `baiji` recovery session:

* A zero-delay reset immediately after `RESET_REQ` failed. Waiting `20 ms`
  before repeated root-port resets also failed; `50 ms` worked, followed by
  resets for about `1.4 s`, after which USB enumerated `900e -> 900e -> 9008`.
* The shipped trigger does not repeat that fixed timing loop. It synchronizes
  on the SBL1 disconnect and issues a single root-hub reset pulse, then stops
  polling once `9008` appears. This avoids repeatedly resetting an already
  enumerated download device.
* An isolated `dev.reset()` worked once and failed on a later attempt. It is not
  a dependable trigger.
* Repeated root-hub resets after `9008` appeared caused descriptor errors
  (`device descriptor read/64, error -110` and `device not accepting address,
  error -62`). The watch stopped enumerating and required a physical forced
  reboot.
* Resetting an external-hub port did not reliably reach `9008`; the successful
  transition used a direct host root port.
* A `9008` Sahara session is short-lived. If the uploader starts after the
  transition, the `HELLO` exchange can already be stale and fail with
  `Entity not found`, `HELLO len=0`, or a bulk-transfer I/O error.
* After `9008` enumerates, detaching `qcserial` and then forcing
  `set_configuration()` can fail with an xHCI error such as
  `Trying to add endpoint 0x81 without dropping it`. The uploader therefore
  reuses the active configuration when one already exists and only configures
  the device if no active configuration is present.
* `05c6:900e` is SBL1 Sahara memory-debug. `05c6:9008` is the QDL/Sahara
  download state that can accept an image. They are distinct states.

If the watch stops enumerating after repeated resets, stop issuing USB traffic
and force-restart it with the hardware buttons. Do not keep resetting a stale
session.

## Restore and verification

After Firehose is available:

1. Restore the matching stock `aboot` and `abootbak` from verified backups.
2. Restore the stock GPT or `boot` only if those partitions were also changed.
3. Read the written partitions back and compare their SHA-256 hashes with the
   known-good backups.
4. Reset the watch and verify a cold boot. If Android boots, check its
   verified-boot state; if you return to fastboot, confirm that the expected
   stock state is reported.
5. Never leave an unsigned or modified `aboot` on the watch. SBL1 enforces
   Secure Boot and will reject it on the next cold boot.

This procedure was validated on the `PXDP.210508.001.XM129` `baiji` build.
USB timing, payload compatibility, and Firehose support can differ on other
firmware or hardware.
