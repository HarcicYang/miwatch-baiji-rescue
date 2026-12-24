# Read-only eMMC helpers

中文版本：[`README.zh-CN.md`](README.zh-CN.md)

These optional userland tools inspect the eMMC through Linux's `mmc_ioc_cmd`
interface after the temporary root worker is active. They open the block device
read-only and issue only read/query commands.

Build with the repository build script, then copy the resulting binary to the
device and invoke it through `scripts/root_cmd.sh`:

```bash
adb push bin/tools/mmc_extcsd /data/local/tmp/mmc_extcsd
adb push bin/tools/mmc_wpinfo /data/local/tmp/mmc_wpinfo
adb shell 'chmod 755 /data/local/tmp/mmc_extcsd /data/local/tmp/mmc_wpinfo'
./scripts/root_cmd.sh '/data/local/tmp/mmc_extcsd /dev/block/mmcblk0'
./scripts/root_cmd.sh '/data/local/tmp/mmc_wpinfo /dev/block/mmcblk0'
```

`mmc_extcsd` prints the relevant EXT_CSD register bytes and decodes the
`USER_WP` flag bits. `mmc_wpinfo` reads the high-capacity write-protect group
geometry and scans user-area groups with CMD31, reporting group index,
protection type, block range, and byte range.

These helpers are diagnostics for the tested eMMC configuration. Different
controllers or eMMC revisions may require different group-size handling. They
never issue CMD28, CMD29, CMD6, or block writes.
