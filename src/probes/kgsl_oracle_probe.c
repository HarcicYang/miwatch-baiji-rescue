/*
 * Baiji KGSL research probe.
 * Portions adapted from Gonvar/kgsl-1905-msm8953 (MIT).
 * Upstream portions remain MIT; baiji-specific work is MITNC-1.1.
 * See THIRD_PARTY_NOTICES.md and LICENSES/MIT-kgsl-1905-msm8953.txt.
 * SPDX-License-Identifier: MIT AND LicenseRef-MITNC-1.1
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
#define CP_MEM_WRITE 0x3d
#define CP_COND_WRITE 0x45
#define CP_EVENT_WRITE 0x46
#define CACHE_FLUSH_TS 4

static int fd;
static unsigned ctx, cmd_id;
static uint32_t *cmd, *mark, *src, *result;
static uint64_t cmd_gpu, mark_gpu, src_gpu, result_gpu;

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

static uint32_t *emit_mem_write(uint32_t *p, uint32_t addr, uint32_t value) {
    *p++ = T3(CP_MEM_WRITE, 2);
    *p++ = addr;
    *p++ = value;
    return p;
}

static uint32_t *emit_event(uint32_t *p, uint32_t addr, uint32_t value) {
    *p++ = T3(CP_EVENT_WRITE, 3);
    *p++ = CACHE_FLUSH_TS;
    *p++ = addr;
    *p++ = value;
    return p;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    fd = open("/dev/kgsl-3d0", O_RDWR);
    if (fd < 0)
        return 1;
    struct kgsl_gpumem_alloc_id a = {.size = 0x10000};
    ioctl(fd, IOCTL_GPUMEM_ALLOC_ID, &a);
    cmd_id = a.id;
    cmd_gpu = a.gpuaddr;
    cmd = mmap(NULL, 0x10000, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
               (off_t)a.id << 12);
    a = (struct kgsl_gpumem_alloc_id){.size = 0x1000};
    ioctl(fd, IOCTL_GPUMEM_ALLOC_ID, &a);
    mark_gpu = a.gpuaddr;
    mark = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                (off_t)a.id << 12);
    a = (struct kgsl_gpumem_alloc_id){.size = 0x1000};
    ioctl(fd, IOCTL_GPUMEM_ALLOC_ID, &a);
    src_gpu = a.gpuaddr;
    src = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
               (off_t)a.id << 12);
    a = (struct kgsl_gpumem_alloc_id){.size = 0x1000};
    ioctl(fd, IOCTL_GPUMEM_ALLOC_ID, &a);
    result_gpu = a.gpuaddr;
    result = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                  (off_t)a.id << 12);
    struct kgsl_drawctxt_create cc = {
        .flags = KGSL_CONTEXT_PREAMBLE | KGSL_CONTEXT_NO_GMEM_ALLOC
    };
    ioctl(fd, IOCTL_CTXT_CREATE, &cc);
    ctx = cc.drawctxt_id;

    uint32_t *p = cmd;
    p = emit_mem_write(p, (uint32_t)src_gpu, 0xa5000001);
    p = emit_event(p, (uint32_t)mark_gpu, 0x1111);
    int rc = submit((uint32_t)(p - cmd));
    printf("write submit=%d mark=%08x\n", rc, mark[0]);

    p = cmd;
    for (int i = 0; i < 32; i++)
        p = emit_mem_write(p, (uint32_t)result_gpu + i * 4, 0);
    p = emit_event(p, (uint32_t)mark_gpu + 4, 0x2222);
    rc = submit((uint32_t)(p - cmd));
    printf("reset submit=%d mark=%08x\n", rc, mark[1]);

    p = cmd;
    for (int i = 0; i < 32; i++) {
        *p++ = T3(CP_COND_WRITE, 6);
        *p++ = 0x113;
        *p++ = (uint32_t)src_gpu;
        *p++ = 0;
        *p++ = 1u << i;
        *p++ = (uint32_t)result_gpu + i * 4;
        *p++ = 1;
    }
    p = emit_event(p, (uint32_t)mark_gpu + 8, 0x3333);
    rc = submit((uint32_t)(p - cmd));
    printf("query submit=%d mark=%08x\n", rc, mark[2]);
    uint32_t got = 0;
    for (int i = 0; i < 32; i++)
        if (result[i] == 0)
            got |= 1u << i;
    printf("src=%08x oracle=%08x result[0..3]=%x/%x/%x/%x\n",
           src[0], got, result[0], result[1], result[2], result[3]);
    return 0;
}
