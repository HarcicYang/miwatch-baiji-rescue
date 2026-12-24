/*
 * Read-only EXT_CSD inspector for the Baiji userland research workflow.
 * Copyright (c) 2026 Harcic Yang and contributors.
 * SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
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

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/block/mmcblk0";
	uint8_t ext[512] = {0};
	struct mmc_ioc_cmd cmd;
	int fd;

	fd = open(dev, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "open %s: %s\n", dev, strerror(errno));
		return 1;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.opcode = 8;
	cmd.flags = MMC_RSP_R1 | MMC_CMD_ADTC;
	cmd.blksz = sizeof(ext);
	cmd.blocks = 1;
	mmc_ioc_cmd_set_data(cmd, ext);

	if (ioctl(fd, MMC_IOC_CMD, &cmd) < 0) {
		fprintf(stderr, "CMD8 on %s: %s\n", dev, strerror(errno));
		close(fd);
		return 2;
	}
	close(fd);

	printf("device=%s rev=%u\n", dev, ext[192]);
	printf("USER_WP[171]=0x%02x BOOT_WP[173]=0x%02x "
	       "BOOT_WP_STATUS[174]=0x%02x\n",
	       ext[171], ext[173], ext[174]);
	printf("ERASE_GROUP_DEF[175]=0x%02x PARTITION_CONFIG[179]=0x%02x\n",
	       ext[175], ext[179]);
	printf("HC_WP_GRP_SIZE[221]=0x%02x HC_ERASE_GRP_SIZE[224]=0x%02x "
	       "SEC_COUNT=%u blocks\n",
	       ext[221], ext[224],
	       ((uint32_t)ext[215] << 24) | ((uint32_t)ext[214] << 16) |
	       ((uint32_t)ext[213] << 8) | ext[212]);
	printf("USER_WP bits: PWR_WP_EN=%u PERM_WP_EN=%u PWR_WP_DIS=%u "
	       "PERM_WP_DIS=%u\n",
	       !!(ext[171] & 0x01), !!(ext[171] & 0x04),
	       !!(ext[171] & 0x08), !!(ext[171] & 0x10));
	return 0;
}
