/*
 * Read-only eMMC user-area write-protection scanner.
 * Copyright (c) 2026 Harcic Yang and contributors.
 * SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/mmc/ioctl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define MMC_RSP_PRESENT (1 << 0)
#define MMC_RSP_CRC (1 << 2)
#define MMC_RSP_OPCODE (1 << 4)
#define MMC_CMD_ADTC (1 << 5)
#define MMC_RSP_R1 (MMC_RSP_PRESENT | MMC_RSP_CRC | MMC_RSP_OPCODE)

static int send_cmd(int fd, struct mmc_ioc_cmd *cmd)
{
	errno = 0;
	int ret = ioctl(fd, MMC_IOC_CMD, cmd);
	if (ret)
		fprintf(stderr, "opcode=%u arg=%08x: ret=%d errno=%d\n",
			cmd->opcode, cmd->arg, ret, errno);
	return ret;
}

static int read_ext_csd(int fd, uint8_t ext[512])
{
	struct mmc_ioc_cmd cmd;

	memset(ext, 0, 512);
	memset(&cmd, 0, sizeof(cmd));
	cmd.opcode = 8;
	cmd.flags = MMC_RSP_R1 | MMC_CMD_ADTC;
	cmd.blksz = 512;
	cmd.blocks = 1;
	mmc_ioc_cmd_set_data(cmd, ext);
	return send_cmd(fd, &cmd);
}

static int read_wp_type(int fd, uint32_t block, uint64_t *bits)
{
	uint8_t data[8] = {0};
	struct mmc_ioc_cmd cmd;

	memset(&cmd, 0, sizeof(cmd));
	cmd.opcode = 31;
	cmd.arg = block;
	cmd.flags = MMC_RSP_R1 | MMC_CMD_ADTC;
	cmd.blksz = sizeof(data);
	cmd.blocks = 1;
	mmc_ioc_cmd_set_data(cmd, data);
	if (send_cmd(fd, &cmd))
		return -1;

	*bits = 0;
	for (int i = 0; i < 8; i++)
		*bits |= (uint64_t)data[7 - i] << (i * 8);
	return 0;
}

static const char *type_name(unsigned int type)
{
	static const char *const names[] = {
		"none", "temporary", "power-on", "permanent"
	};
	return type < 4 ? names[type] : "unknown";
}

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/block/mmcblk0";
	uint8_t ext[512];
	uint64_t disk_bytes;
	uint32_t wp_blocks;
	uint32_t total_groups;
	int fd;

	fd = open(dev, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "open %s: %s\n", dev, strerror(errno));
		return 1;
	}
	if (ioctl(fd, BLKGETSIZE64, &disk_bytes) < 0) {
		fprintf(stderr, "BLKGETSIZE64 on %s: %s\n", dev, strerror(errno));
		close(fd);
		return 2;
	}
	if (read_ext_csd(fd, ext)) {
		close(fd);
		return 3;
	}

	wp_blocks = (uint32_t)ext[224] * ext[221] * 1024;
	if (!wp_blocks) {
		fprintf(stderr, "invalid HC write-protect group size\n");
		close(fd);
		return 4;
	}
	total_groups = (uint32_t)(disk_bytes / 512 / wp_blocks);
	printf("device=%s size=%llu bytes\n", dev,
	       (unsigned long long)disk_bytes);
	printf("USER_WP=0x%02x ERASE_GROUP_DEF=0x%02x "
	       "HC_WP_GRP_SIZE=0x%02x HC_ERASE_GRP_SIZE=0x%02x\n",
	       ext[171], ext[175], ext[221], ext[224]);
	printf("write-protect group: %u blocks (%u bytes), groups=%u\n",
	       wp_blocks, wp_blocks * 512, total_groups);

	for (uint32_t group = 0; group < total_groups; group += 32) {
		uint64_t bits;
		uint32_t count = total_groups - group;

		if (count > 32)
			count = 32;
		if (read_wp_type(fd, group * wp_blocks, &bits)) {
			close(fd);
			return 5;
		}
		for (uint32_t i = 0; i < count; i++) {
			unsigned int type = (bits >> (i * 2)) & 3;
			uint32_t index = group + i;

			if (!type)
				continue;
			printf("group=%u type=%u(%s) blocks=%u-%u "
			       "bytes=%llu-%llu\n",
			       index, type, type_name(type),
			       index * wp_blocks,
			       (index + 1) * wp_blocks - 1,
			       (unsigned long long)index * wp_blocks * 512,
			       (unsigned long long)(index + 1) * wp_blocks * 512 - 1);
		}
	}
	close(fd);
	return 0;
}
