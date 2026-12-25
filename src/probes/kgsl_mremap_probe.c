/*
 * Baiji KGSL research probe.
 * Portions adapted from Gonvar/kgsl-1905-msm8953 (MIT).
 * Upstream portions remain MIT; baiji-specific work is MITNC-1.0.
 * See THIRD_PARTY_NOTICES.md and LICENSES/MIT-kgsl-1905-msm8953.txt.
 * SPDX-License-Identifier: MIT AND LicenseRef-MITNC-1.0
 * Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define KGSL_IOC_TYPE 0x09
#define USE_CPU_MAP 0x10000000ULL
#define ESIZE 0x200000UL
#define IOCTL_GPUOBJ_ALLOC _IOWR(KGSL_IOC_TYPE,0x45,struct kgsl_gpuobj_alloc)
#define IOCTL_GPUOBJ_FREE _IOW(KGSL_IOC_TYPE,0x46,struct kgsl_gpuobj_free)
#define IOCTL_GPUOBJ_INFO _IOWR(KGSL_IOC_TYPE,0x47,struct kgsl_gpuobj_info)
struct kgsl_gpuobj_alloc {
    uint64_t size, flags, va_len, mmapsize;
    unsigned int id, metadata_len;
    uint64_t metadata;
};
struct kgsl_gpuobj_free {
    uint64_t flags, priv;
    unsigned int id, type, len;
};
struct kgsl_gpuobj_info {
    uint64_t gpuaddr, flags, size, va_len, va_addr;
    unsigned int id;
};

static void info(int fd, unsigned int id, const char *tag) {
    struct kgsl_gpuobj_info i = {.id = id};
    int rc = ioctl(fd, IOCTL_GPUOBJ_INFO, &i);
    printf("%-12s rc=%d errno=%d gpu=%llx va=%llx len=%llx\n", tag, rc,
           errno, (unsigned long long)i.gpuaddr, (unsigned long long)i.va_addr,
           (unsigned long long)i.va_len);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    int fd = open("/dev/kgsl-3d0", O_RDWR);
    if (fd < 0) {
        printf("open: %s\n", strerror(errno));
        return 1;
    }
    struct kgsl_gpuobj_alloc a = {
        .size = ESIZE, .flags = USE_CPU_MAP, .va_len = ESIZE
    };
    int rc = ioctl(fd, IOCTL_GPUOBJ_ALLOC, &a);
    printf("alloc rc=%d errno=%d id=%u size=%llx mmap=%llx\n", rc, errno,
           a.id, (unsigned long long)a.size,
           (unsigned long long)a.mmapsize);
    if (rc < 0)
        return 1;
    size_t maplen = (size_t)a.mmapsize;
    printf("using maplen=%zx\n", maplen);
    void *first = mmap(NULL, maplen, PROT_READ | PROT_WRITE, MAP_SHARED,
                       fd, (off_t)a.id << 12);
    printf("first mmap=%p errno=%d\n", first, errno);
    info(fd, a.id, "after first");
    if (first == MAP_FAILED)
        return 1;
    void *small = mremap(first, maplen, 0x1000, 0);
    printf("mremap=%p errno=%d\n", small, errno);
    if (small != MAP_FAILED)
        printf("small[0]=%08x\n", *(volatile uint32_t *)small);
    info(fd, a.id, "after shrink");
    if (small == MAP_FAILED)
        small = first;
    void *second = mmap((void *)0xb0400000UL, maplen,
                        PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED,
                        fd, (off_t)a.id << 12);
    printf("second mmap=%p errno=%d\n", second, errno);
    info(fd, a.id, "after second");

    if (second == MAP_FAILED) {
        second = mmap(NULL, maplen, PROT_READ | PROT_WRITE, MAP_SHARED,
                      fd, (off_t)a.id << 12);
        printf("auto mmap=%p errno=%d\n", second, errno);
        info(fd, a.id, "after auto");
    }
    if (second != MAP_FAILED)
        munmap(second, maplen);
    munmap(small, 0x1000);
    struct kgsl_gpuobj_free f = {.id = a.id};
    rc = ioctl(fd, IOCTL_GPUOBJ_FREE, &f);
    printf("free rc=%d errno=%d\n", rc, errno);
    close(fd);
    return 0;
}
