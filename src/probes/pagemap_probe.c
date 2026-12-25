/*
 * Baiji userland research probe.
 * SPDX-License-Identifier: LicenseRef-MITNC-1.0
 * Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void) {
    void *page = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED)
        return 1;
    *(volatile uint32_t *)page = 0x12345678;
    int fd = open("/proc/self/pagemap", O_RDONLY);
    if (fd < 0) {
        printf("open: %s\n", strerror(errno));
        return 1;
    }
    uint64_t entry = 0;
    off_t off = ((uintptr_t)page / 4096) * 8;
    ssize_t got = pread(fd, &entry, 8, off);
    printf("va=%p off=%lld got=%zd errno=%d entry=%016llx pfn=%llx present=%d\n",
           page, (long long)off, got, errno, (unsigned long long)entry,
           (unsigned long long)(entry & ((1ULL << 55) - 1)), (int)(entry >> 63));
    return 0;
}
