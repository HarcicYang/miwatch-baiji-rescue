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
struct kgsl_gpumem_alloc_id { unsigned int id, flags; size_t size, mmapsize; unsigned long gpuaddr; unsigned long __pad[2]; };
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
#define KGSL_OBJLIST_MEMOBJ 0x8
#define T3(op,cnt) ((3u<<30)|(((cnt)-1u)<<16)|(((op)&0xffu)<<8))
#define T0(reg,cnt) ((((cnt)-1u)<<16)|((reg)&0x7fffu))
#define CP_WAIT_FOR_IDLE 0x26
#define CP_MEM_WRITE 0x3d
#define CP_REG_TO_MEM 0x3e
#define CP_EVENT_WRITE 0x46
#define CACHE_FLUSH_TS 4
#define SCRATCH5 0x57d

static int fd;
static unsigned ctx;
static uint32_t *cmd;
static unsigned cmd_id;
static uint64_t cmd_gpu;

static int submit(uint32_t words) {
    struct kgsl_command_object cob = {0};
    cob.gpuaddr = cmd_gpu;
    cob.size = (uint64_t)words * 4;
    cob.flags = KGSL_CMDLIST_IB;
    struct kgsl_command_object mo = {0};
    mo.gpuaddr = cmd_gpu;
    mo.size = 0x10000;
    mo.flags = KGSL_OBJLIST_MEMOBJ;
    mo.id = cmd_id;
    struct kgsl_gpu_command gc = {0};
    gc.flags = KGSL_CMDBATCH_MEMLIST;
    gc.context_id = ctx;
    gc.cmdlist = (uint64_t)(uintptr_t)&cob;
    gc.cmdsize = sizeof(cob);
    gc.numcmds = 1;
    gc.objlist = (uint64_t)(uintptr_t)&mo;
    gc.objsize = sizeof(mo);
    gc.numobjs = 1;
    if (ioctl(fd, IOCTL_GPU_COMMAND, &gc) < 0) {
        printf("gpu_command: %s\n", strerror(errno));
        return -1;
    }
    struct kgsl_device_waittimestamp_ctxtid w = {ctx, gc.timestamp, 2000};
    if (ioctl(fd, IOCTL_WAITTS, &w) < 0) {
        printf("wait timestamp: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

static void *alloc_page(unsigned *id, uint64_t *gpu) {
    struct kgsl_gpumem_alloc_id a = {0};
    a.size = 0x1000;
    if (ioctl(fd, IOCTL_GPUMEM_ALLOC_ID, &a) < 0)
        return MAP_FAILED;
    *id = a.id;
    *gpu = a.gpuaddr;
    void *p = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED,
                   fd, (off_t)a.id << 12);
    return p;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    fd = open("/dev/kgsl-3d0", O_RDWR);
    if (fd < 0) {
        printf("open: %s\n", strerror(errno));
        return 1;
    }
    struct kgsl_gpumem_alloc_id c = {0};
    c.size = 0x10000;
    if (ioctl(fd, IOCTL_GPUMEM_ALLOC_ID, &c) < 0)
        return 1;
    cmd = mmap(NULL, 0x10000, PROT_READ | PROT_WRITE, MAP_SHARED,
               fd, (off_t)c.id << 12);
    if (cmd == MAP_FAILED)
        return 1;
    cmd_id = c.id;
    cmd_gpu = c.gpuaddr;
    struct kgsl_drawctxt_create cc = {0};
    cc.flags = KGSL_CONTEXT_PREAMBLE | KGSL_CONTEXT_NO_GMEM_ALLOC;
    if (ioctl(fd, IOCTL_CTXT_CREATE, &cc) < 0)
        return 1;
    ctx = cc.drawctxt_id;

    unsigned dst_id, mark_id;
    uint64_t dst_gpu, mark_gpu;
    uint32_t *dst = alloc_page(&dst_id, &dst_gpu);
    uint32_t *mark = alloc_page(&mark_id, &mark_gpu);
    if (dst == MAP_FAILED || mark == MAP_FAILED)
        return 1;
    memset(dst, 0, 0x1000);
    memset(mark, 0, 0x1000);

    uint32_t *p = cmd;
    memset(cmd, 0, 0x10000);
    *p++ = T0(SCRATCH5, 1);
    *p++ = 0x12345678;
    *p++ = T3(CP_WAIT_FOR_IDLE, 1);
    *p++ = 0;
    *p++ = T3(CP_REG_TO_MEM, 2);
    *p++ = SCRATCH5 | (2u << 18) | (1u << 30);
    *p++ = (uint32_t)dst_gpu;
    *p++ = T3(CP_EVENT_WRITE, 3);
    *p++ = CACHE_FLUSH_TS;
    *p++ = (uint32_t)mark_gpu;
    *p++ = 0x55aa;
    if (submit((uint32_t)(p - cmd)) == 0)
        printf("scratch-write+reg-to-mem: %08x %08x marker=%08x\n",
               dst[0], dst[1], mark[0]);
    return 0;
}
