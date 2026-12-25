# Emergency Download (9008) helpers

中文版本：[`README.zh-CN.md`](README.zh-CN.md)

These Linux helpers recover a `baiji` watch that enumerates as `05c6:900e`
(SBL1 Sahara memory-debug) by moving it to a fresh `05c6:9008` download session
and uploading a user-supplied MSM8909-compatible Sahara image.

| Script | Purpose |
| --- | --- |
| `root_single_se0_trigger.py` | Complete the `900e` handshake, send `RESET_REQ`, and pulse the directly attached root-hub port once |
| `sahara_upload_payload.py` | Reuse the active `9008` configuration and serve `READ_DATA` requests for a user-supplied image |

Run the uploader first, waiting for `9008`, then run the trigger as root. See
[`docs/emergency-download.md`](../../docs/emergency-download.md) for the verified
sequence, timing observations, failure modes, and Firehose handoff.

No Firehose loader, exploit payload, vendor image, or EDL client is included.
The recovery scripts require Python 3 and PyUSB and only work with the watch
attached directly to a host root port.
