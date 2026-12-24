# 只读 eMMC 辅助工具

English version: [`README.md`](README.md)

这些可选工具在临时 root worker 启动后，通过 Linux 的 `mmc_ioc_cmd` 接口检查
eMMC。它们以只读方式打开块设备，只发送读取和查询命令。

用仓库脚本构建后，通过 `scripts/root_cmd.sh` 在设备上运行：

```bash
adb push bin/tools/mmc_extcsd /data/local/tmp/mmc_extcsd
adb push bin/tools/mmc_wpinfo /data/local/tmp/mmc_wpinfo
adb shell 'chmod 755 /data/local/tmp/mmc_extcsd /data/local/tmp/mmc_wpinfo'
./scripts/root_cmd.sh '/data/local/tmp/mmc_extcsd /dev/block/mmcblk0'
./scripts/root_cmd.sh '/data/local/tmp/mmc_wpinfo /dev/block/mmcblk0'
```

`mmc_extcsd` 打印相关 EXT_CSD 字节并解码 `USER_WP` 位；`mmc_wpinfo` 读取
高容量写保护组几何参数，用 CMD31 扫描用户区组并打印保护类型和范围。

这些工具用于已验证 eMMC 配置的诊断。不同控制器或 eMMC 版本可能需要不同的组大小
处理。它们不会发出 CMD28、CMD29、CMD6 或块写入命令。
