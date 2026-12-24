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
#define CP_EVENT_WRITE 0x46
#define CACHE_FLUSH_TS_A3XX 4

static int fd;
static uint32_t *cmd;
static uint32_t cmd_id; static uint64_t cmd_gpu;
static unsigned ctx;
struct ob { uint32_t id; uint64_t gpu; void *cpu; uint32_t *w; };

static uint32_t *submit(uint32_t words){
    struct kgsl_command_object cob; memset(&cob,0,sizeof cob);
    cob.gpuaddr=cmd_gpu; cob.size=(uint64_t)words*4; cob.flags=KGSL_CMDLIST_IB;
    struct kgsl_command_object mo; memset(&mo,0,sizeof mo);
    mo.gpuaddr=cmd_gpu; mo.size=0x10000; mo.flags=KGSL_OBJLIST_MEMOBJ; mo.id=cmd_id;
    struct kgsl_gpu_command gc; memset(&gc,0,sizeof gc);
    gc.flags=KGSL_CMDBATCH_MEMLIST; gc.context_id=ctx;
    gc.cmdlist=(uint64_t)(uintptr_t)&cob; gc.cmdsize=sizeof cob; gc.numcmds=1;
    gc.objlist=(uint64_t)(uintptr_t)&mo; gc.objsize=sizeof mo; gc.numobjs=1;
    int rc=ioctl(fd,IOCTL_GPU_COMMAND,&gc);
    if(rc<0){ printf("gpu_command rc=%d errno=%d\n",rc,errno); return 0; }
    struct kgsl_device_waittimestamp_ctxtid w={ctx,gc.timestamp,2000};
    rc=ioctl(fd,IOCTL_WAITTS,&w);
    if(rc<0) printf("waitts rc=%d errno=%d\n",rc,errno);
    return 0;
}
static struct ob alloc_obj(size_t sz, const char *name){
    struct kgsl_gpumem_alloc_id a; memset(&a,0,sizeof a); a.size=sz;
    ioctl(fd,IOCTL_GPUMEM_ALLOC_ID,&a);
    void *p=mmap(NULL,sz,PROT_READ|PROT_WRITE,MAP_SHARED,fd,(off_t)a.id<<12);
    printf("alloc %s id=%u gpu=0x%lx cpu=%p\n",name,a.id,(unsigned long)a.gpuaddr,p);
    struct ob o={a.id,a.gpuaddr,p,p};
    return o;
}
static void flush_mark(struct ob *mark, uint32_t val){
    uint32_t *p=cmd; memset(cmd,0,0x10000);
    *p++ = T3(CP_EVENT_WRITE,3); *p++ = CACHE_FLUSH_TS_A3XX;
    *p++ = (uint32_t)mark->gpu; *p++ = val;
    submit((uint32_t)(p-cmd));
}
static void probe_reg(struct ob *dst, uint32_t reg, uint32_t cntbits, const char *name){
    uint32_t *p=cmd; memset(cmd,0,0x10000); memset(dst->cpu,0,0x1000);
    *p++ = T3(CP_REG_TO_MEM,2); *p++ = reg | cntbits; *p++ = (uint32_t)dst->gpu;
    submit((uint32_t)(p-cmd));
    printf("%-30s dst[0]=0x%08x\n", name, ((uint32_t*)dst->cpu)[0]);
}
static void probe_m2r(struct ob *src, struct ob *dst, uint32_t reg, uint32_t cntbits, const char *name){
    uint32_t *p=cmd; memset(cmd,0,0x10000); memset(dst->cpu,0,0x1000);
    *p++ = T3(CP_MEM_TO_REG,2); *p++ = reg | cntbits; *p++ = (uint32_t)src->gpu;
    *p++ = T3(CP_REG_TO_MEM,2); *p++ = reg; *p++ = (uint32_t)dst->gpu;
    submit((uint32_t)(p-cmd));
    printf("%-30s dst[0]=0x%08x\n", name, ((uint32_t*)dst->cpu)[0]);
}

int main(){
    setvbuf(stdout,NULL,_IONBF,0);
    fd=open("/dev/kgsl-3d0",O_RDWR);
    if(fd<0){ printf("open: %s\n",strerror(errno)); return 1; }
    struct ob c=alloc_obj(0x10000,"cmd");
    cmd=c.cpu; cmd_id=c.id; cmd_gpu=c.gpu; memset(cmd,0,0x10000);
    struct kgsl_drawctxt_create cc; memset(&cc,0,sizeof cc);
    cc.flags=KGSL_CONTEXT_PREAMBLE|KGSL_CONTEXT_NO_GMEM_ALLOC;
    if(ioctl(fd,IOCTL_CTXT_CREATE,&cc)<0){ printf("ctx: %s\n",strerror(errno)); return 1; }
    ctx=cc.drawctxt_id; printf("ctx=%u\n",ctx);
    struct ob src=alloc_obj(0x1000,"src"); memset(src.cpu,0,0x1000);
    struct ob dst=alloc_obj(0x1000,"dst"); memset(dst.cpu,0,0x1000);
    struct ob mark=alloc_obj(0x1000,"mark"); memset(mark.cpu,0,0x1000);
    ((uint32_t*)src.cpu)[0]=0x41424344;
    ((uint32_t*)src.cpu)[1]=0x45464748;

    printf("--- CP_REG_TO_MEM tests ---\n");
    probe_reg(&dst, 0x578, 0, "REG_TO_MEM scratch0(0x578)");
    probe_reg(&dst, 0x57d, 0, "REG_TO_MEM scratch5(0x57d)");
    probe_reg(&dst, 0x57c, 0, "REG_TO_MEM scratch4(0x57c)");

    printf("--- CP_MEM_TO_REG tests ---\n");
    probe_m2r(&src, &dst, 0x578, 0, "M2R+REG2M 0x578 CNT=0");
    probe_m2r(&src, &dst, 0x578, (1u<<19), "M2R+REG2M 0x578 CNT=1");
    probe_m2r(&src, &dst, 0x57d, 0, "M2R+REG2M 0x57d CNT=0");
    probe_m2r(&src, &dst, 0x57d, (1u<<19), "M2R+REG2M 0x57d CNT=1");
    probe_m2r(&src, &dst, 0x0, 0, "M2R+REG2M 0x0 CNT=0");
    printf("src[0]=0x%08x mark[0]=0x%08x\n",((uint32_t*)src.cpu)[0],((uint32_t*)mark.cpu)[0]);
    (void)flush_mark;
    return 0;
}
