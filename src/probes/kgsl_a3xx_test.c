/*
 * Baiji KGSL research probe.
 * Portions adapted from Gonvar/kgsl-1905-msm8953 (MIT).
 * Upstream portions remain MIT; baiji-specific work is MITNC-1.1.
 * See THIRD_PARTY_NOTICES.md and LICENSES/MIT-kgsl-1905-msm8953.txt.
 * SPDX-License-Identifier: MIT AND LicenseRef-MITNC-1.1
 * Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#define KGSL_IOC_TYPE 0x09
struct kgsl_gpumem_alloc_id { unsigned int id, flags; size_t size, mmapsize; unsigned long gpuaddr; unsigned long __pad[2]; };
struct kgsl_drawctxt_create { unsigned int flags, drawctxt_id; };
struct kgsl_device_waittimestamp_ctxtid { unsigned int context_id, timestamp, timeout; };
struct kgsl_command_object { uint64_t offset, gpuaddr, size; unsigned int flags, id; };
struct kgsl_gpu_command { uint64_t flags; uint64_t cmdlist; unsigned int cmdsize, numcmds;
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
#define T3(op,cnt) ((3u<<30)|((((cnt)-1))<<16)|(((op)&0xFFu)<<8))
#define CP_MEM_WRITE 0x3d
#define CP_MEM_TO_REG 0x42
#define CP_REG_TO_MEM 0x3e
#define CP_SCRATCH_REG5 0x57d
#define CP_EVENT_WRITE 0x46
#define CACHE_FLUSH_TS_A3XX 4

static int fd;
static uint32_t *cmd;
static uint32_t cid; static uint64_t cgpu;

static uint32_t submit(uint32_t words, uint32_t mval){
    struct kgsl_command_object cob; memset(&cob,0,sizeof cob);
    cob.gpuaddr=cgpu; cob.size=(uint64_t)words*4; cob.flags=KGSL_CMDLIST_IB;
    struct kgsl_command_object mo; memset(&mo,0,sizeof mo);
    mo.gpuaddr=cgpu; mo.size=0x10000; mo.flags=KGSL_OBJLIST_MEMOBJ; mo.id=cid;
    struct kgsl_gpu_command gc; memset(&gc,0,sizeof gc);
    gc.flags=KGSL_CMDBATCH_MEMLIST; gc.context_id=0; // filled by caller global ctx
    (void)mval;
    return 0;
}
static unsigned ctx;
static int do_submit(uint32_t words){
    struct kgsl_command_object cob; memset(&cob,0,sizeof cob);
    cob.gpuaddr=cgpu; cob.size=(uint64_t)words*4; cob.flags=KGSL_CMDLIST_IB;
    struct kgsl_command_object mo; memset(&mo,0,sizeof mo);
    mo.gpuaddr=cgpu; mo.size=0x10000; mo.flags=KGSL_OBJLIST_MEMOBJ; mo.id=cid;
    struct kgsl_gpu_command gc; memset(&gc,0,sizeof gc);
    gc.flags=KGSL_CMDBATCH_MEMLIST; gc.context_id=ctx;
    gc.cmdlist=(uint64_t)(uintptr_t)&cob; gc.cmdsize=sizeof cob; gc.numcmds=1;
    gc.objlist=(uint64_t)(uintptr_t)&mo; gc.objsize=sizeof mo; gc.numobjs=1;
    int rc=ioctl(fd,IOCTL_GPU_COMMAND,&gc);
    printf("gpu_command rc=%d errno=%d ts=%u\n",rc,errno,gc.timestamp);
    if(rc<0) return -1;
    struct kgsl_device_waittimestamp_ctxtid w={ctx,gc.timestamp,2000};
    int wr=ioctl(fd,IOCTL_WAITTS,&w);
    printf("waitts rc=%d errno=%d\n",wr,errno);
    return wr;
}
struct ob { unsigned id; uint64_t gpu; void *cpu; uint32_t *w; };

static struct ob alloc_obj(size_t sz, const char *name){
    struct kgsl_gpumem_alloc_id a; memset(&a,0,sizeof a); a.size=sz;
    int rc=ioctl(fd,IOCTL_GPUMEM_ALLOC_ID,&a);
    printf("alloc %s rc=%d errno=%d id=%u gpuaddr=0x%lx size=%zu\n",name,rc,errno,a.id,(unsigned long)a.gpuaddr,a.size);
    struct ob o={a.id,a.gpuaddr,0,0};
    if(rc<0) return o;
    void *p=mmap(NULL,sz,PROT_READ|PROT_WRITE,MAP_SHARED,fd,(off_t)a.id<<12);
    printf("  mmap %s -> %p errno=%d\n",name,p,errno);
    o.cpu=p; o.w=p;
    return o;
}

int main(){
    setvbuf(stdout,NULL,_IONBF,0);
    fd=open("/dev/kgsl-3d0",O_RDWR);
    printf("open fd=%d errno=%d\n",fd,errno);
    if(fd<0) return 1;
    struct ob c=alloc_obj(0x10000,"cmd"); if(!c.cpu) return 1;
    cmd=c.w; memset(cmd,0,0x10000); cid=c.id; cgpu=c.gpu;
    struct kgsl_drawctxt_create cc; memset(&cc,0,sizeof cc);
    cc.flags=KGSL_CONTEXT_PREAMBLE|KGSL_CONTEXT_NO_GMEM_ALLOC;
    int rc=ioctl(fd,IOCTL_CTXT_CREATE,&cc);
    printf("ctxt_create rc=%d errno=%d ctx=%u\n",rc,errno,cc.drawctxt_id);
    if(rc<0) return 1;
    ctx=cc.drawctxt_id;

    struct ob src=alloc_obj(0x1000,"src"); if(!src.cpu) return 1;
    struct ob dst=alloc_obj(0x1000,"dst"); if(!dst.cpu) return 1;
    struct ob mark=alloc_obj(0x1000,"mark"); if(!mark.cpu) return 1;
    memset(src.cpu,0x11,0x1000);
    memset(dst.cpu,0,0x1000);
    memset(mark.cpu,0,0x1000);

    printf("=== test1: CP_MEM_WRITE 0xdeadbeef -> dst.gpuaddr ===\n");
    uint32_t *p=cmd; memset(cmd,0,0x10000);
    *p++ = T3(CP_MEM_WRITE,2); *p++ = (uint32_t)dst.gpu; *p++ = 0xdeadbeef;
    *p++ = T3(CP_EVENT_WRITE,3); *p++ = CACHE_FLUSH_TS_A3XX; *p++ = (uint32_t)mark.gpu; *p++ = 1;
    do_submit((uint32_t)(p-cmd));
    printf("dst[0]=0x%08x mark[0]=%08x\n", ((uint32_t*)dst.cpu)[0], ((uint32_t*)mark.cpu)[0]);

    printf("=== test2: CP_MEM_TO_REG + CP_REG_TO_MEM roundtrip ===\n");
    memset(src.cpu,0,0x1000);
    ((uint32_t*)src.cpu)[0]=0x41424344;
    ((uint32_t*)src.cpu)[1]=0x45464748;
    memset(dst.cpu,0,0x1000);
    p=cmd; memset(cmd,0,0x10000);
    *p++ = T3(CP_MEM_TO_REG,2); *p++ = CP_SCRATCH_REG5; *p++ = (uint32_t)src.gpu;
    *p++ = T3(CP_REG_TO_MEM,2); *p++ = CP_SCRATCH_REG5; *p++ = (uint32_t)dst.gpu;
    *p++ = T3(CP_EVENT_WRITE,3); *p++ = CACHE_FLUSH_TS_A3XX; *p++ = (uint32_t)mark.gpu; *p++ = 2;
    do_submit((uint32_t)(p-cmd));
    printf("src[0]=%08x src[1]=%08x dst[0]=%08x dst[1]=%08x mark[0]=%08x\n",
      ((uint32_t*)src.cpu)[0], ((uint32_t*)src.cpu)[1], ((uint32_t*)dst.cpu)[0], ((uint32_t*)dst.cpu)[1], ((uint32_t*)mark.cpu)[0]);
    printf("=== done ===\n");
    return 0;
}
