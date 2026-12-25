/*
 * Pre-init Keymaster TA bridge for unlocked Xiaomi Mi Watch (baiji) boots.
 *
 * When the GPT "keymaster" partition is renamed so stock LK falls back to VB_L
 * (direct eMMC devinfo unlock), LK skips loading the Keymaster TA and sending
 * KM_SET_ROT (0x201), KM_SET_BOOT_STATE (0x208), and KM_MILESTONE_CALL (0x204).
 * Android's keymaster@3.0 HAL then aborts in KeymasterHalDevice::configure()
 * because the TA's boot OS version / patch level remain zero.
 *
 * This tiny static initramfs /init runs before Android's /init, loads the stock
 * keymaste TA from the unmodified modem partition as "keymaster", supplies the
 * boot state matching the boot image header os_version, keeps the TA handle
 * open in a lightweight idle child process, switches root to /dev/mmcblk0p25
 * (system), and execs /init.
 *
 * Copyright (c) 2026 Harcic Yang and contributors.
 * SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <unistd.h>

#define ION_IOC_MAGIC 'I'
#define ION_IOC_ALLOC _IOWR(ION_IOC_MAGIC, 0, struct ion_allocation_data)
#define ION_IOC_FREE  _IOWR(ION_IOC_MAGIC, 1, struct ion_handle_data)
#define ION_IOC_MAP   _IOWR(ION_IOC_MAGIC, 2, struct ion_fd_data)
#define ION_QSECOM_HEAP_MASK (1u << 27)

#define QSEECOM_IOC_MAGIC 0x97
#define QSEECOM_IOCTL_SEND_CMD_REQ      _IOWR(QSEECOM_IOC_MAGIC, 3, struct qseecom_send_cmd_req)
#define QSEECOM_IOCTL_LOAD_APP_REQ      _IOWR(QSEECOM_IOC_MAGIC, 7, struct qseecom_load_img_req)
#define QSEECOM_IOCTL_SET_MEM_PARAM_REQ _IOWR(QSEECOM_IOC_MAGIC, 8, struct qseecom_set_sb_mem_param_req)

/* Default boot image os_version for PXDP.210508.001.XM129 (Android 9.0.0, 2021-04). */
#define DEFAULT_BOOT_OSVER 0x12000154u

struct ion_allocation_data {
    uint32_t len;
    uint32_t align;
    uint32_t heap_id_mask;
    uint32_t flags;
    int32_t handle;
};

struct ion_fd_data {
    int32_t handle;
    int32_t fd;
};

struct ion_handle_data {
    int32_t handle;
};

struct qseecom_load_img_req {
    uint32_t mdt_len;
    uint32_t img_len;
    int32_t ifd_data_fd;
    char img_name[64];
    uint32_t app_arch;
    uint32_t app_id;
};

struct qseecom_set_sb_mem_param_req {
    int32_t ifd_data_fd;
    void *virt_sb_base;
    uint32_t sb_len;
};

struct qseecom_send_cmd_req {
    void *cmd_req_buf;
    unsigned int cmd_req_len;
    void *resp_buf;
    unsigned int resp_len;
};

struct km_set_rot_req {
    uint32_t cmd_id;      /* 0x201 */
    uint32_t rot_offset;  /* 12 */
    uint32_t rot_size;    /* 32 */
    uint8_t  rot_data[32];
};

struct km_boot_state {
    uint32_t is_unlocked;       /* 1 = unlocked */
    uint8_t  public_key[32];    /* all zeros for orange / unverified */
    uint32_t color;             /* 1 -> TA maps to KM_VERIFIED_BOOT_UNVERIFIED (orange) */
    uint32_t system_version;    /* packed (A<<14)|(B<<7)|C from boot header os_version >> 11 */
    uint32_t system_sec_level;  /* packed ((Y-2000)<<4)|M from boot header os_version & 0x7ff */
};

struct km_set_boot_state_req {
    uint32_t cmd_id;      /* 0x208 */
    uint32_t version;     /* 0 */
    uint32_t offset;      /* 16 */
    uint32_t size;        /* 48 (0x30) */
    struct km_boot_state state;
};

/* Explicit 32-bit timespec for ARM EABI __NR_nanosleep (162) on legacy kernels. */
struct ts32 {
    int32_t tv_sec;
    int32_t tv_nsec;
};

static int kmsg_fd = -1;

static void msleep32(int ms)
{
    struct ts32 ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000;
    syscall(162, &ts, NULL);
}

static void klog(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    int n;

    if (kmsg_fd < 0)
        return;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0)
        (void)write(kmsg_fd, buf, (size_t)n);
}

static void reboot_bootloader(const char *reason)
{
    klog("km_bridge: REBOOT_BL reason=%s\n", reason);
    sync();
    msleep32(200);
    syscall(88, 0xfee1dead, 672274793, 0xa1b2c3d4, "bootloader");
    for (;;)
        msleep32(1000);
}

static uint32_t read_osver_file(void)
{
    char buf[64];
    int fd = open("/km_osver", O_RDONLY);
    ssize_t n;
    unsigned long val;

    if (fd < 0)
        return DEFAULT_BOOT_OSVER;
    n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0)
        return DEFAULT_BOOT_OSVER;
    buf[n] = '\0';
    val = strtoul(buf, NULL, 0);
    return val ? (uint32_t)val : DEFAULT_BOOT_OSVER;
}

static int read_sysfs_dev(const char *sys_path, unsigned int *maj, unsigned int *min)
{
    char buf[64];
    int fd = open(sys_path, O_RDONLY);
    ssize_t n;

    if (fd < 0)
        return -1;
    n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0)
        return -1;
    buf[n] = '\0';
    if (sscanf(buf, "%u:%u", maj, min) != 2)
        return -1;
    return 0;
}

static int wait_and_mknod(const char *sys_path, const char *dev_path, mode_t type)
{
    unsigned int maj = 0, min = 0;
    int i;

    for (i = 0; i < 60; i++) {
        if (read_sysfs_dev(sys_path, &maj, &min) == 0) {
            unlink(dev_path);
            if (mknod(dev_path, type | 0600, makedev(maj, min)) == 0) {
                klog("km_bridge: mknod %s (%u:%u) ok\n", dev_path, maj, min);
                return 0;
            }
            klog("km_bridge: mknod %s (%u:%u) errno=%d\n", dev_path, maj, min, errno);
            return -1;
        }
        msleep32(50);
    }
    klog("km_bridge: timeout waiting for %s\n", sys_path);
    return -1;
}

static ssize_t append_file(const char *path, uint8_t *dst, size_t cap, size_t off)
{
    int fd = open(path, O_RDONLY);
    ssize_t total = 0;
    ssize_t n;

    if (fd < 0)
        return -1;
    while (off + (size_t)total < cap) {
        n = read(fd, dst + off + (size_t)total, cap - off - (size_t)total);
        if (n < 0) {
            close(fd);
            return -1;
        }
        if (n == 0)
            break;
        total += n;
    }
    close(fd);
    return total;
}

static int ion_alloc_map(int ion_fd, uint32_t len, int *out_fd, void **out_va, int32_t *out_handle)
{
    struct ion_allocation_data alloc;
    struct ion_fd_data map;
    void *va;

    memset(&alloc, 0, sizeof(alloc));
    alloc.len = len;
    alloc.align = 0x1000;
    alloc.heap_id_mask = ION_QSECOM_HEAP_MASK;
    if (ioctl(ion_fd, ION_IOC_ALLOC, &alloc) < 0)
        return -1;

    memset(&map, 0, sizeof(map));
    map.handle = alloc.handle;
    if (ioctl(ion_fd, ION_IOC_MAP, &map) < 0)
        return -1;

    va = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, map.fd, 0);
    if (va == MAP_FAILED) {
        close(map.fd);
        return -1;
    }
    memset(va, 0, len);
    *out_fd = map.fd;
    *out_va = va;
    if (out_handle)
        *out_handle = alloc.handle;
    return 0;
}

static int send_km_cmd(int qsee_fd, uint8_t *sb_va, const void *req_data, uint32_t req_len, int32_t *ta_status)
{
    struct qseecom_send_cmd_req sc;
    uint32_t aligned_req = (req_len + 63u) & ~63u;
    uint32_t resp_off = 512u;
    uint32_t resp_len = 64u;
    int ret;

    memset(sb_va, 0, 1024);
    memcpy(sb_va, req_data, req_len);
    memset(&sc, 0, sizeof(sc));
    sc.cmd_req_buf = sb_va;
    sc.cmd_req_len = aligned_req;
    sc.resp_buf = sb_va + resp_off;
    sc.resp_len = resp_len;

    errno = 0;
    ret = ioctl(qsee_fd, QSEECOM_IOCTL_SEND_CMD_REQ, &sc);
    *ta_status = *(int32_t *)(sb_va + resp_off);
    return ret;
}

static int setup_keymaster_ta(uint32_t osver, int *keep_ion_fd, int *keep_sb_fd, int *keep_qsee_fd)
{
    static const char *parts[] = {
        "/firmware/image/keymaste.mdt",
        "/firmware/image/keymaste.b00",
        "/firmware/image/keymaste.b01",
        "/firmware/image/keymaste.b02",
        "/firmware/image/keymaste.b03",
    };
    int ion_fd = -1, img_fd = -1, sb_fd = -1, qsee_fd = -1;
    void *img_va = NULL, *sb_va = NULL;
    int32_t img_handle = 0;
    size_t img_cap = 262144;
    size_t off = 0, mdt_len = 0;
    int i, ret;
    struct qseecom_load_img_req load;
    struct qseecom_set_sb_mem_param_req memp;

    ion_fd = open("/dev/ion", O_RDONLY);
    qsee_fd = open("/dev/qseecom", O_RDWR);
    if (ion_fd < 0 || qsee_fd < 0) {
        klog("km_bridge: open ion(%d)/qseecom(%d) failed errno=%d\n", ion_fd, qsee_fd, errno);
        return -1;
    }

    if (ion_alloc_map(ion_fd, (uint32_t)img_cap, &img_fd, &img_va, &img_handle) < 0) {
        klog("km_bridge: ion_alloc img failed errno=%d\n", errno);
        return -1;
    }

    for (i = 0; i < 5; i++) {
        ssize_t n = append_file(parts[i], (uint8_t *)img_va, img_cap, off);
        if (n <= 0) {
            klog("km_bridge: read %s failed errno=%d\n", parts[i], errno);
            return -1;
        }
        if (i == 0)
            mdt_len = (size_t)n;
        off += (size_t)n;
    }

    memset(&load, 0, sizeof(load));
    load.mdt_len = (uint32_t)mdt_len;
    load.img_len = (uint32_t)off;
    load.ifd_data_fd = img_fd;
    strncpy(load.img_name, "keymaster", sizeof(load.img_name) - 1);
    load.app_arch = 1;

    errno = 0;
    ret = ioctl(qsee_fd, QSEECOM_IOCTL_LOAD_APP_REQ, &load);
    klog("km_bridge: LOAD_APP ret=%d errno=%d app_id=%u mdt=%zu img=%zu\n",
         ret, errno, load.app_id, mdt_len, off);

    munmap(img_va, img_cap);
    close(img_fd);
    {
        struct ion_handle_data fh = { .handle = img_handle };
        (void)ioctl(ion_fd, ION_IOC_FREE, &fh);
    }

    if (ret < 0 || load.app_id == 0)
        return -1;

    if (ion_alloc_map(ion_fd, 8192, &sb_fd, &sb_va, NULL) < 0) {
        klog("km_bridge: ion_alloc sb failed errno=%d\n", errno);
        return -1;
    }

    memset(&memp, 0, sizeof(memp));
    memp.ifd_data_fd = sb_fd;
    memp.virt_sb_base = sb_va;
    memp.sb_len = 8192;
    errno = 0;
    ret = ioctl(qsee_fd, QSEECOM_IOCTL_SET_MEM_PARAM_REQ, &memp);
    klog("km_bridge: SET_MEM_PARAM ret=%d errno=%d\n", ret, errno);
    if (ret < 0)
        return -1;

    /* 1. KM_SET_ROT (0x201) */
    {
        struct km_set_rot_req req;
        int32_t st = -999;
        memset(&req, 0, sizeof(req));
        req.cmd_id = 0x201;
        req.rot_offset = 12;
        req.rot_size = 32;
        ret = send_km_cmd(qsee_fd, (uint8_t *)sb_va, &req, sizeof(req), &st);
        klog("km_bridge: SET_ROT(0x201) ret=%d errno=%d status=%d\n", ret, errno, st);
        if (ret < 0 || st != 0)
            return -1;
    }

    /* 2. KM_SET_BOOT_STATE (0x208) */
    {
        struct km_set_boot_state_req req;
        int32_t st = -999;
        memset(&req, 0, sizeof(req));
        req.cmd_id = 0x208;
        req.version = 0;
        req.offset = 16;
        req.size = sizeof(req.state); /* 0x30 */
        req.state.is_unlocked = 1;
        req.state.color = 1; /* TA maps 1 -> KM_VERIFIED_BOOT_UNVERIFIED (orange) */
        req.state.system_version = osver >> 11;
        req.state.system_sec_level = osver & 0x7ffu;
        ret = send_km_cmd(qsee_fd, (uint8_t *)sb_va, &req, sizeof(req), &st);
        klog("km_bridge: SET_BOOT_STATE(0x208) osver=0x%x ret=%d errno=%d status=%d\n",
             osver, ret, errno, st);
        if (ret < 0 || st != 0)
            return -1;
    }

    /* 3. KM_MILESTONE_CALL (0x204) */
    {
        uint32_t cmd = 0x204;
        int32_t st = -999;
        ret = send_km_cmd(qsee_fd, (uint8_t *)sb_va, &cmd, sizeof(cmd), &st);
        klog("km_bridge: MILESTONE(0x204) ret=%d errno=%d status=%d\n", ret, errno, st);
    }

    *keep_ion_fd = ion_fd;
    *keep_sb_fd = sb_fd;
    *keep_qsee_fd = qsee_fd;
    return 0;
}

int main(int argc, char **argv, char **envp)
{
    int ion_fd = -1, sb_fd = -1, qsee_fd = -1;
    int km_ok = -1;
    uint32_t osver;
    pid_t pid;

    (void)argc;
    (void)argv;

    mkdir("/proc", 0755);
    mkdir("/sys", 0755);
    mkdir("/dev", 0755);
    mkdir("/lib", 0755);
    mkdir("/firmware", 0755);
    mkdir("/newroot", 0755);

    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    mount("tmpfs", "/dev", "tmpfs", 0, NULL);

    mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11));
    kmsg_fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    osver = read_osver_file();
    klog("km_bridge: pre-init started (pid=%d osver=0x%x)\n", getpid(), osver);

    if (wait_and_mknod("/sys/class/qseecom/qseecom/dev", "/dev/qseecom", S_IFCHR) != 0)
        reboot_bootloader("no_qseecom");
    if (wait_and_mknod("/sys/class/misc/ion/dev", "/dev/ion", S_IFCHR) != 0)
        reboot_bootloader("no_ion");
    if (wait_and_mknod("/sys/block/mmcblk0/mmcblk0p1/dev", "/dev/modem", S_IFBLK) != 0)
        reboot_bootloader("no_modem");
    if (wait_and_mknod("/sys/block/mmcblk0/mmcblk0p25/dev", "/dev/system", S_IFBLK) != 0)
        reboot_bootloader("no_system");

    if (mount("/dev/modem", "/firmware", "vfat", MS_RDONLY, "shortname=lower") != 0) {
        klog("km_bridge: mount modem errno=%d\n", errno);
        reboot_bootloader("mount_modem");
    }
    symlink("/firmware/image", "/lib/firmware");
    km_ok = setup_keymaster_ta(osver, &ion_fd, &sb_fd, &qsee_fd);
    unlink("/lib/firmware");
    umount("/firmware");

    if (km_ok != 0)
        reboot_bootloader("setup_km_failed");

    if (mount("/dev/system", "/newroot", "ext4", MS_RDONLY, NULL) != 0) {
        klog("km_bridge: mount system errno=%d\n", errno);
        reboot_bootloader("mount_system");
    }
    klog("km_bridge: mounted /dev/system -> /newroot ok\n");

    umount("/dev");
    umount("/sys");
    umount("/proc");

    if (chdir("/newroot") != 0 ||
        mount(".", "/", NULL, MS_MOVE, NULL) != 0 ||
        chroot(".") != 0 ||
        chdir("/") != 0) {
        klog("km_bridge: switch_root failed errno=%d\n", errno);
        reboot_bootloader("switch_root");
    }

    klog("km_bridge: switched root, forking keeper and exec /init\n");
    if (kmsg_fd >= 0) {
        close(kmsg_fd);
        kmsg_fd = -1;
    }

    pid = fork();
    if (pid == 0) {
        setsid();
        prctl(PR_SET_NAME, "km_keeper", 0, 0, 0);
        close(0);
        close(1);
        close(2);
        for (;;)
            syscall(29); /* ARM EABI __NR_pause */
        _exit(0);
    }

    close(qsee_fd);
    if (sb_fd >= 0) close(sb_fd);
    if (ion_fd >= 0) close(ion_fd);

    char *new_argv[] = { "/init", NULL };
    execve("/init", new_argv, envp);
    reboot_bootloader("execve_init");
    return 1;
}
