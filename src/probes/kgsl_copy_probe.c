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
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define KGSL_IOC_TYPE 0x09
struct kgsl_gpumem_alloc_id { unsigned int id, flags; size_t size, mmapsize; unsigned long gpuaddr; };
struct kgsl_drawctxt_create { unsigned int flags, drawctxt_id; };
struct kgsl_device_waittimestamp_ctxtid { unsigned int context_id, timestamp, timeout; };
struct kgsl_command_object { uint64_t offset, gpuaddr, size; unsigned int flags, id; };
struct kgsl_gpu_command { uint64_t flags, cmdlist; unsigned int cmdsize, numcmds;
  uint64_t objlist; unsigned int objsize, numobjs; uint64_t synclist; unsigned int syncsize, numsyncs, context_id, timestamp; };
#define IOCTL_GPUMEM_ALLOC_ID _IOWR(KGSL_IOC_TYPE,0x34,struct kgsl_gpumem_alloc_id)
#define IOCTL_CTXT_CREATE _IOWR(KGSL_IOC_TYPE,0x13,struct kgsl_drawctxt_create)
#define IOCTL_GPU_COMMAND _IOWR(KGSL_IOC_TYPE,0x4A,struct kgsl_gpu_command)
#define IOCTL_WAITTS _IOW(KGSL_IOC_TYPE,0x7,struct kgsl_device_waittimestamp_ctxtid)
#define KGSL_CONTEXT_PREAMBLE 0x10
#define KGSL_CONTEXT_NO_GMEM_ALLOC 0x2
#define KGSL_CMDBATCH_MEMLIST 0x1
#define KGSL_CMDLIST_IB 0x1
#define T3(op,cnt) ((3u<<30)|(((cnt)-1u)<<16)|(((op)&0xffu)<<8))
#define CP_WAIT_MEM_WRITES 0x12
#define CP_WAIT_FOR_ME 0x13
#define CP_WAIT_UNTIL_READ 0x5c
#define CP_MEM_WRITE 0x3d
#define CP_REG_TO_MEM 0x3e
#define CP_MEM_TO_REG 0x42
#define CP_EVENT_WRITE 0x46
#define CACHE_FLUSH_TS 4
#define SCRATCH5 0x57d

static int fd;
static unsigned ctx, cmd_id;
static uint32_t *cmd, *mark;
static uint64_t cmd_gpu, mark_gpu;
struct page { unsigned id; uint64_t gpu; uint32_t *cpu; };

static struct page alloc_page(size_t size) {
    struct kgsl_gpumem_alloc_id a = {.size = size};
    struct page p = {0};
    if (ioctl(fd, IOCTL_GPUMEM_ALLOC_ID, &a) < 0)
        return p;
    p.id = a.id;
    p.gpu = a.gpuaddr;
    p.cpu = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED,
                 fd, (off_t)a.id << 12);
    return p;
}

static int submit(uint32_t words) {
    struct kgsl_command_object cob = {0};
    cob.gpuaddr = cmd_gpu;
    cob.size = (uint64_t)words * 4;
    cob.flags = KGSL_CMDLIST_IB;
    struct kgsl_gpu_command gc = {0};
    gc.flags = KGSL_CMDBATCH_MEMLIST;
    gc.context_id = ctx;
    gc.cmdlist = (uint64_t)(uintptr_t)&cob;
    gc.cmdsize = sizeof(cob);
    gc.numcmds = 1;
    int rc = ioctl(fd, IOCTL_GPU_COMMAND, &gc);
    if (rc < 0)
        return rc;
    struct kgsl_device_waittimestamp_ctxtid w = {ctx, gc.timestamp, 2000};
    return ioctl(fd, IOCTL_WAITTS, &w);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    fd = open("/dev/kgsl-3d0", O_RDWR);
    if (fd < 0)
        return 1;
    struct page c = alloc_page(0x10000);
    cmd_id = c.id;
    cmd_gpu = c.gpu;
    cmd = c.cpu;
    struct page m = alloc_page(0x1000);
    mark_gpu = m.gpu;
    mark = m.cpu;
    struct page src = alloc_page(0x1000);
    struct page dst = alloc_page(0x1000);
    memset(src.cpu, 0, 0x1000);
    memset(dst.cpu, 0, 0x1000);
    memset(mark, 0, 0x1000);
    struct kgsl_drawctxt_create cc = {
        .flags = KGSL_CONTEXT_PREAMBLE | KGSL_CONTEXT_NO_GMEM_ALLOC
    };
    if (ioctl(fd, IOCTL_CTXT_CREATE, &cc) < 0)
        return 1;
    ctx = cc.drawctxt_id;

    uint32_t *p = cmd;
    memset(cmd, 0, 0x10000);
    *p++ = T3(CP_MEM_WRITE, 2);
    *p++ = (uint32_t)src.gpu;
    *p++ = 0x12345678;
    *p++ = T3(CP_MEM_WRITE, 2);
    *p++ = (uint32_t)src.gpu + 4;
    *p++ = 0x9abcdef0;
    *p++ = T3(CP_EVENT_WRITE, 3);
    *p++ = CACHE_FLUSH_TS;
    *p++ = (uint32_t)mark_gpu;
    *p++ = 0x10;
    *p++ = T3(CP_WAIT_FOR_ME, 1);
    *p++ = 0;
    *p++ = T3(CP_EVENT_WRITE, 3);
    *p++ = CACHE_FLUSH_TS;
    *p++ = (uint32_t)mark_gpu + 4;
    *p++ = 0x11;
    if (getenv("NOM2R") == NULL) {
        *p++ = T3(CP_MEM_TO_REG, 2);
        *p++ = SCRATCH5;
        *p++ = (uint32_t)src.gpu;
        if (getenv("NOWAITREAD") == NULL) {
            *p++ = T3(CP_WAIT_UNTIL_READ, 1);
            *p++ = 0;
        }
        *p++ = T3(CP_EVENT_WRITE, 3);
        *p++ = CACHE_FLUSH_TS;
        *p++ = (uint32_t)mark_gpu + 8;
        *p++ = 0x12;
    }
    *p++ = T3(CP_REG_TO_MEM, 2);
    *p++ = SCRATCH5;
    *p++ = (uint32_t)dst.gpu;
    *p++ = T3(CP_EVENT_WRITE, 3);
    *p++ = CACHE_FLUSH_TS;
    *p++ = (uint32_t)mark_gpu + 12;
    *p++ = 0x13;
    int rc = submit((uint32_t)(p - cmd));
    printf("submit=%d errno=%d src=%08x/%08x dst=%08x/%08x mark=%08x/%08x/%08x/%08x\n",
           rc, errno, src.cpu[0], src.cpu[1], dst.cpu[0], dst.cpu[1],
           mark[0], mark[1], mark[2], mark[3]);
    return 0;
}
