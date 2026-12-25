# Emergency Download（9008/EDL）救砖指南（`baiji`）

[English](emergency-download.md) | **简体中文**

本文记录如何把停留在 `05c6:900e`（SBL1 Sahara memory-debug）的小米手表初代
（`baiji`）切换到 `05c6:9008`（Sahara 下载 / QDL），并上传用户自行提供的
MSM8909 兼容镜像，最终进入 Firehose 以执行原始分区救援。全过程无需拆机，也
不需要专用工程线，只使用普通直连 USB 连接。

这是一条救援路径，不是 Bootloader 解锁路径。原厂 GPT 下 `keymaster` 存在时，
LK 处于 `VB_M`，`WRITE_KM_DEVICE_STATE` 会返回成功却不持久化；因此即使通过
Firehose 写入 `devinfo` 或 RPMB，原厂 `aboot` 仍不会显示
`Device unlocked: true`。持久解锁请使用
[`bootloader-unlock.zh-CN.md`](bootloader-unlock.zh-CN.md)。Firehose 用于误刷
未签名 `aboot` 等导致无法正常启动后的恢复。

## 仓库范围

本仓库提供：

* `tools/edl/root_single_se0_trigger.py`：完成 `900e` Sahara 握手，并在直连
  主机根口上同步发出单次复位脉冲。
* `tools/edl/sahara_upload_payload.py`：在新的 `9008` 会话中响应
  `READ_DATA` 并完成 Sahara 上传。

本仓库不提供：

* Firehose loader 或 MSM8909 Sahara 漏洞载荷；
* 签名的 `prog_emmc_firehose_*.mbn`；
* Firehose/EDL 命令行客户端；
* 厂商分区、固件转储或二进制衍生物。

请使用你通过合法途径取得并有权使用的载荷与 EDL 客户端，并在救援记录中保存
其来源、版本、许可证和 SHA-256。

## 前置条件

* Linux 主机，当前 Python 环境已安装并在使用 PyUSB。
* 手表直连主机**根口**。实测外置 Hub 的端口复位无法稳定进入 `9008`。
* 根口控制传输需要 root 权限；解除 `qcserial` 驱动绑定也可能需要 root 或
  针对 Qualcomm USB 设备的 udev 规则。
* 用户自行提供的 MSM8909 兼容 Sahara 镜像，以及 Firehose 启动后使用的
  外部 EDL 客户端。

复位窗口内拔插或移动手表会丢失新的 Sahara 会话。上传器必须提前启动并等待
`9008`。

## 已验证的恢复流程

### 1. 确认当前 USB 状态

将手表直连根口并检查枚举：

```bash
lsusb -d 05c6:
```

本流程的起始状态是 `05c6:900e`。`05c6:9008` 已经是后续 QDL/Sahara 下载态，
不要对 `9008` 运行触发脚本。

### 2. 先启动上传器

在终端 A 中启动上传器，等待新的 `9008` 设备：

```bash
python3 tools/edl/sahara_upload_payload.py \
  --image /path/to/user-supplied-msm8909-image.mbn \
  --wait 180 \
  --watch 30
```

使用具备解除 `qcserial` 绑定和访问 USB 设备权限的账户运行。若主机已配置
Qualcomm 设备 udev 规则，普通用户权限可能足够；否则请使用相应权限运行。

### 3. 触发 `900e -> 9008`

在终端 B 中以 root 运行触发工具：

```bash
sudo python3 tools/edl/root_single_se0_trigger.py
```

若多个总线同时存在 `900e` 设备，添加 `--bus <number>`。脚本会拒绝位于外置
Hub 后面的手表。

脚本依次执行：

1. 从 `900e` 读取 48 字节 `HELLO_REQ`。实测设备报告版本 `2`、最低版本 `1`、
   最大命令包 `0x400`、模式 `2`（`SAHARA_MODE_MEMORY_DEBUG`）。
2. 发送 `HELLO_RESP(mode=2)` 并读取 `MEMORY_DEBUG` 响应。
3. 发送 `RESET_REQ`（`07 00 00 00 08 00 00 00`），等待并读取 `RESET_RESP`
   （`08 00 00 00 08 00 00 00`）。这一步不能省略；未读取响应就复位会导致
   后续过程不可靠。
4. 等待 SBL1 从根口断开。
5. 发出一次 `PORT_RESET`（`bmRequestType=0x23`、`bRequest=0x03`、
   `wValue=0x0004`），并观察端口进入和退出 `PORT_RESET`。
6. 在 `--settle-timeout` 内轮询枚举，只有出现 `05c6:9008` 才返回 `0`。

### 4. 确认 Sahara 上传和 Firehose 交接

上传器应报告新的 `HELLO`、一个或多个 `READ_DATA`，以及：

```text
END_IMAGE image=... status=0x0
TX DONE
RX DONE_RESP ...
```

收到 `DONE_RESP` 后，上传器会继续观察 USB 状态 `--watch` 秒，再返回 `0`。
`NONZERO_STATUS` 会触发复位并尝试重新握手；若最终输出
`UPLOAD_NOT_COMPLETED` 且退出码为 `1`，说明镜像未被接受。

在本次成功的 `baiji` 实测中，外部 `edl` 客户端随后连接新出现的 Firehose，
报告 `TargetName=8909`、最大 payload `16384`，并完成 GPT 检查、分区回读、
原厂 `aboot` 写回和复位。这些数值是该次实测结果，并不代表所有载荷都相同。

使用外部 EDL 客户端时，典型恢复流程为：

```bash
edl printgpt
edl r aboot out/aboot-backup.bin
edl w aboot /path/to/known-good-aboot.bin
edl reset
```

具体命令名与语法取决于所用 EDL 客户端。写入前应先检查 GPT、备份相关分区，
把备份保存在仓库之外，并在复位前回读校验 SHA-256。

## `baiji` 实测救援案例

开发过程中曾为一轮实验向一块 `baiji` 手表刷入未签名补丁版 `aboot`。SBL1 在
冷启动时拒绝了该镜像，设备枚举为 `05c6:900e`。随后在免拆机条件下完成恢复：

1. 使用 `900e -> 9008` 触发工具和 Sahara 上传器，将手表切入下载会话。
2. 上传第三方 `CVE-2026-25262` 镜像
   `msm8909.CVE-2026-25262.zbss_mmuon.mbn`（211,328 字节）。本仓库不随附
   该载荷。
3. Sahara 返回 `END_IMAGE status=0` 和 `DONE_RESP`。外部 EDL 客户端随后连上
   Firehose，报告 `TargetName=8909`、最大 payload `16384`。
4. 救援会话执行了 `printgpt`；读取 `aboot`、`abootbak`、`devinfo`、`misc`
   各 1 MiB；把校验过的原厂 `aboot.bin` 从扇区 `264192` 起（2048 扇区）
   写回 `aboot`；最后复位手表。

这次操作恢复了可启动性，但没有在原厂 GPT 下实现解锁；持久解锁流程见
[`bootloader-unlock.zh-CN.md`](bootloader-unlock.zh-CN.md)。

## 实测时序与失败模式

以下现象来自 `baiji` 救援过程：

* 刚发完 `RESET_REQ` 就零延迟复位会失败；等待 `20 ms` 后循环复位也失败；
  等待 `50 ms` 并持续约 `1.4 s` 的根口复位曾成功，USB 依次出现
  `900e -> 900e -> 9008`。
* 入库脚本不再重复固定时长的复位循环，而是等待 SBL1 断开后同步发出单次根口
  复位脉冲，并在检测到 `9008` 后立即停止。这样可以避免对已经枚举完成的下载
  设备继续复位。
* 单次 `dev.reset()` 曾成功一次，后续重试失败，因此不能作为稳定触发方案。
* 在 `9008` 出现后继续复位会触发描述符错误（`device descriptor read/64,
  error -110`、`device not accepting address, error -62`），导致设备不再枚举，
  只能通过实体按键强制重启。
* 对外置 Hub 端口复位无法稳定进入 `9008`；成功路径使用主机直连根口。
* `9008` Sahara 会话存活时间很短。若在切换完成后才启动上传器，`HELLO` 可能
  已过期，出现 `Entity not found`、`HELLO len=0` 或 bulk 传输 I/O 错误。
* `9008` 枚举后，若先解除 `qcserial` 驱动绑定再强行调用
  `set_configuration()`，xHCI 可能报
  `Trying to add endpoint 0x81 without dropping it`。因此上传器优先复用已有
  的活动配置，只有当前没有活动配置时才重新配置设备。
* `05c6:900e` 是 SBL1 Sahara memory-debug；`05c6:9008` 是可接收镜像的
  QDL/Sahara 下载态，两者不是同一个状态。

若设备在反复复位后停止枚举，应停止继续发送 USB 操作，并用硬件按键强制重启；
不要继续操作已经失效的陈旧会话。

## 恢复与验证

进入 Firehose 后：

1. 从校验过的备份恢复匹配型号的原厂 `aboot` 与 `abootbak`。
2. 只有在 GPT 或 `boot` 也被修改时，才需要一并恢复对应原厂分区。
3. 回读写过的分区，并与已知正常备份的 SHA-256 对比。
4. 复位手表并验证冷启动。若能进入 Android，检查其 verified-boot 状态；若
   回到 fastboot，确认显示预期的原厂状态。
5. 不要在设备上保留未签名或修改过的 `aboot`。SBL1 强制执行 Secure Boot，
   下一次冷启动仍会拒绝它。

该流程已在 `PXDP.210508.001.XM129` 的 `baiji` 构建上验证。其他固件或硬件
的 USB 时序、载荷兼容性和 Firehose 支持可能不同。
