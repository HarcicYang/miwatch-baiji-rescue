# 文档索引

[English](README.md) | **简体中文**

本页汇总仓库中的指南。每份文档都提供英文原稿和对应的简体中文版本
（`*.zh-CN.md`）。

## 推荐阅读顺序

1. 先看[项目总览](../README.zh-CN.md)，确认已验证的目标设备。
2. 按[临时 root 与验证](reproduction.zh-CN.md)编译工具、获取 root worker，并
   核对设备状态。
3. 按[持久化 Bootloader 解锁](bootloader-unlock.zh-CN.md)备份原厂分区，将 LK
   从 `VB_M` 切换到 `VB_L`，并安装原厂 Wear OS 冷启动所需的 Keymaster bridge。
4. 若实验后手表停留在 `05c6:900e`，使用
   [Emergency Download 救援指南](emergency-download.zh-CN.md)和
   [`tools/edl/`](../tools/edl/README.zh-CN.md) 中的辅助脚本。
5. 修改或移植利用链前，阅读[架构说明](architecture.zh-CN.md)和
   [root worker 协议](root-worker-protocol.zh-CN.md)。

## 文档列表

| 主题 | English | 简体中文 |
| --- | --- | --- |
| 临时 root 与验证 | [`reproduction.md`](reproduction.md) | [`reproduction.zh-CN.md`](reproduction.zh-CN.md) |
| 持久化 Bootloader 解锁 | [`bootloader-unlock.md`](bootloader-unlock.md) | [`bootloader-unlock.zh-CN.md`](bootloader-unlock.zh-CN.md) |
| 9008/EDL 救援与实测案例 | [`emergency-download.md`](emergency-download.md) | [`emergency-download.zh-CN.md`](emergency-download.zh-CN.md) |
| 利用架构与目标常量 | [`architecture.md`](architecture.md) | [`architecture.zh-CN.md`](architecture.zh-CN.md) |
| root worker 文件协议 | [`root-worker-protocol.md`](root-worker-protocol.md) | [`root-worker-protocol.zh-CN.md`](root-worker-protocol.zh-CN.md) |

## 仓库范围

仓库只包含源代码、脚本和文档，不分发固件、分区转储、厂商库、bootloader
二进制、Firehose loader、Sahara 漏洞载荷或 EDL 客户端。

临时 root 利用链仅适用于已验证的 `baiji` 构建。持久化解锁只按文档修改 GPT
主/备表中的一个分区名以及 `boot` 分区；绝对不要刷入修改过的 `aboot`、`sbl1`
或 `tz`。
