#define _GNU_SOURCE
#include "common.h"
#include "pabld_ak3.h"
#include "ak3_zip.h"
#include "pabld_util.h"
#include "pabld_ota.h"
#include "pabld_daemon.h"
#include "pabld_baseline.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/fs.h>
#include <linux/loop.h>
#endif

#define PABL_AK3_WORK_DIR    PABL_WORK_DIR "/ak3"
#define PABL_AK3_BACKUP_DIR  PABL_DATA_DIR "/backups/ak3"
#define PABL_AK3_LOG_PATH    PABL_DATA_DIR "/logs/ak3_flash.log"
#define PABLD_DEFAULT_BIN_PATH "/data/adb/modules/pabl_ota_bridge/bin/pabld"

/* ---------------- small helpers ---------------- */

static void ak3_logf(FILE *lf, const char *level, const char *fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (strcmp(level, "INFO") == 0) {
        pabld_log_msg("INFO", "ak3: %s", msg);
    } else if (strcmp(level, "WARN") == 0) {
        pabld_log_msg("WARN", "ak3: %s", msg);
    } else {
        pabld_log_msg("ERROR", "ak3: %s", msg);
    }
    if (lf) {
        fprintf(lf, "[%s] %s\n", level, msg);
        fflush(lf);
    }
}

static int ak3_rm_rf(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return 0;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            struct dirent *de;
            while ((de = readdir(d)) != NULL) {
                if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
                char child[PATH_MAX];
                if (snprintf(child, sizeof(child), "%s/%s", path, de->d_name) < (int)sizeof(child)) {
                    (void)ak3_rm_rf(child);
                }
            }
            closedir(d);
        }
        return rmdir(path);
    }
    return unlink(path);
}

static int ak3_parse_slot_value(const char *s, int active_slot)
{
    if (!s) return active_slot;
    if (strcasecmp(s, "active") == 0) return active_slot;
    if (strcasecmp(s, "a") == 0 || strcasecmp(s, "_a") == 0) return 0;
    if (strcasecmp(s, "b") == 0 || strcasecmp(s, "_b") == 0) return 1;
    return -2;
}

static int ak3_slot_from_block_path(const char *path)
{
    size_t n = strlen(path);
    if (n >= 2 && path[n - 2] == '_' && (path[n - 1] == 'a' || path[n - 1] == 'A')) return 0;
    if (n >= 2 && path[n - 2] == '_' && (path[n - 1] == 'b' || path[n - 1] == 'B')) return 1;
    return -1;
}

/* Resolve the target boot block device and slot index. */
static int ak3_resolve_target(const char *block_arg, const char *slot_arg,
                              char *out_dev, size_t out_sz, int *out_slot,
                              char *err, size_t err_sz)
{
    int active_slot = pabld_detect_active_slot();
    if (active_slot < 0) active_slot = 0;
    int slot = ak3_parse_slot_value(slot_arg, active_slot);
    if (slot == -2) {
        snprintf(err, err_sz, "invalid --slot '%s' (expected active|a|b)", slot_arg);
        return -1;
    }
    if (block_arg && block_arg[0]) {
        char resolved[PATH_MAX];
        if (realpath(block_arg, resolved) == NULL) {
            snprintf(err, err_sz, "cannot resolve block device '%s': %s", block_arg, strerror(errno));
            return -1;
        }
        if (strlen(resolved) >= out_sz) {
            snprintf(err, err_sz, "resolved block path too long");
            return -1;
        }
        snprintf(out_dev, out_sz, "%s", resolved);
        int ps = ak3_slot_from_block_path(resolved);
        if (slot_arg == NULL && ps >= 0) slot = ps;
        if (out_slot) *out_slot = slot;
        return 0;
    }
    char part[32];
    snprintf(part, sizeof(part), "boot%s", pabld_slot_suffix(slot));
    if (pabld_resolve_real_part_dev(part, out_dev, out_sz) != 0) {
        snprintf(err, err_sz, "cannot resolve %s partition", part);
        return -1;
    }
    if (out_slot) *out_slot = slot;
    return 0;
}

static int ak3_write_file(const char *path, const char *data, size_t len, mode_t mode)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) return -1;
    size_t done = 0;
    int rc = 0;
    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            rc = -1;
            break;
        }
        if (n == 0) {
            rc = -1;
            break;
        }
        done += (size_t)n;
    }
    if (rc == 0) (void)fchmod(fd, mode);
    if (rc == 0 && fsync(fd) != 0) rc = -1;
    close(fd);
    return rc;
}

static const char *ak3_find_resetprop(void)
{
    static const char *const cands[] = {
        "/data/adb/ksu/bin/resetprop",
        "/data/adb/magisk/resetprop",
        "/data/adb/ap/bin/resetprop",
        "/system/bin/resetprop",
        "/system/xbin/resetprop",
    };
    for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); i++) {
        if (access(cands[i], X_OK) == 0) return cands[i];
    }
    return NULL;
}

static int ak3_run_resetprop(const char *resetprop, const char *suffix, int magic)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (magic) {
            execl(resetprop, "resetprop", "-n", "ro.boot.slot_suffix", suffix, (char *)NULL);
        } else {
            execl(resetprop, "resetprop", "ro.boot.slot_suffix", suffix, (char *)NULL);
        }
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}

/* ---------------- loop device helpers ---------------- */

static int ak3_ensure_loop_node(int nr, const char *loop_dev)
{
    for (int i = 0; i < 100; i++) {
        if (access(loop_dev, F_OK) == 0) return 0;
        usleep(20000);
    }
    char sys_dev[128];
    snprintf(sys_dev, sizeof(sys_dev), "/sys/class/block/loop%d/dev", nr);
    FILE *fp = fopen(sys_dev, "r");
    if (!fp) return -1;
    unsigned int maj = 0, min = 0;
    int scanned = fscanf(fp, "%u:%u", &maj, &min);
    fclose(fp);
    if (scanned != 2) return -1;
    if (mknod(loop_dev, S_IFBLK | 0600, makedev(maj, min)) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int ak3_attach_loop(const char *backing_path, int *out_nr, char *out_loop, size_t out_sz,
                           int *out_lfd, char *err, size_t err_sz)
{
    *out_lfd = -1;
    (void)lsetxattr(backing_path, "security.selinux", SELINUX_CTX_LOOP_BACKING,
                    strlen(SELINUX_CTX_LOOP_BACKING) + 1, 0);

    int lfd = -1;
    int nr = -1;
    char loop_dev[64] = {0};
    for (int attempt = 0; attempt < 8 && lfd < 0; attempt++) {
        int ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
        if (ctl < 0) {
            snprintf(err, err_sz, "open /dev/loop-control failed: %s", strerror(errno));
            return -1;
        }
        nr = ioctl(ctl, LOOP_CTL_GET_FREE);
        close(ctl);
        if (nr < 0) {
            snprintf(err, err_sz, "LOOP_CTL_GET_FREE failed: %s", strerror(errno));
            return -1;
        }
        snprintf(loop_dev, sizeof(loop_dev), "/dev/block/loop%d", nr);
        if (ak3_ensure_loop_node(nr, loop_dev) != 0) {
            snprintf(err, err_sz, "loop node %s missing", loop_dev);
            return -1;
        }
        int bfd = open(backing_path, O_RDWR | O_CLOEXEC);
        if (bfd < 0) {
            snprintf(err, err_sz, "open backing %s failed: %s", backing_path, strerror(errno));
            return -1;
        }
        int candidate = open(loop_dev, O_RDWR | O_CLOEXEC);
        if (candidate < 0) {
            close(bfd);
            snprintf(err, err_sz, "open %s failed: %s", loop_dev, strerror(errno));
            return -1;
        }
        if (ioctl(candidate, LOOP_SET_FD, bfd) == 0) {
            lfd = candidate;
            close(bfd);
            break;
        }
        int serr = errno;
        close(candidate);
        close(bfd);
        if ((serr == EBUSY || serr == EAGAIN) && attempt < 7) {
            usleep(50000);
            continue;
        }
        snprintf(err, err_sz, "LOOP_SET_FD %s failed: %s", loop_dev, strerror(serr));
        return -1;
    }
    if (lfd < 0) {
        snprintf(err, err_sz, "failed to attach loop device");
        return -1;
    }

    struct loop_info64 li;
    memset(&li, 0, sizeof(li));
    li.lo_flags = 0;
    snprintf((char *)li.lo_file_name, LO_NAME_SIZE, "%s", backing_path);
    (void)ioctl(lfd, LOOP_SET_STATUS64, &li);
    (void)ioctl(lfd, LOOP_SET_BLOCK_SIZE, (unsigned long)PABL_SECTOR_SIZE);

    uint8_t probe[PABL_SECTOR_SIZE];
    ssize_t pr = pread(lfd, probe, sizeof(probe), 0);
    if (pr != (ssize_t)sizeof(probe)) {
        snprintf(err, err_sz, "loop readback probe failed on %s: %s", loop_dev, strerror(errno));
        (void)ioctl(lfd, LOOP_CLR_FD, 0);
        close(lfd);
        return -1;
    }

    *out_lfd = lfd;
    if (out_nr) *out_nr = nr;
    snprintf(out_loop, out_sz, "%s", loop_dev);
    return 0;
}

static void ak3_detach_loop(int lfd)
{
    if (lfd >= 0) {
        /* Writes issued to the loop block device stay in its block-device page cache.
         * LOOP_CLR_FD discards unflushed dirty pages instead of writing them back to the
         * backing file, so flush the loop device first or the AK3 changes are lost. */
        (void)fsync(lfd);
#ifdef BLKFLSBUF
        (void)ioctl(lfd, BLKFLSBUF, 0);
#endif
        for (int i = 0; i < 20; i++) {
            if (ioctl(lfd, LOOP_CLR_FD, 0) == 0) break;
            if (errno != EBUSY) break;
            usleep(50000);
        }
        close(lfd);
    }
}

/* ---------------- ak3-probe ---------------- */

int pabld_cmd_ak3_probe(int argc, char **argv)
{
    const char *block_arg = NULL;
    const char *slot_arg = NULL;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--block") == 0 && i + 1 < argc) block_arg = argv[++i];
        else if (strcmp(argv[i], "--slot") == 0 && i + 1 < argc) slot_arg = argv[++i];
        else return 1;
    }
    char dev[PATH_MAX];
    char err[256] = {0};
    if (ak3_resolve_target(block_arg, slot_arg, dev, sizeof(dev), NULL, err, sizeof(err)) != 0) return 1;
    int fd = open(dev, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 1;
    int had_trailing = 0;
    int rc = pabl_slot_hosts_pabl_fb_fd(fd, NULL, &had_trailing, NULL, err, sizeof(err));
    close(fd);
    return (rc == 0 && had_trailing) ? 0 : 1;
}

/* ---------------- ak3-dump-boot ---------------- */

int pabld_cmd_ak3_dump_boot(int argc, char **argv)
{
    const char *block_arg = NULL;
    const char *slot_arg = NULL;
    const char *out_path = NULL;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--block") == 0 && i + 1 < argc) block_arg = argv[++i];
        else if (strcmp(argv[i], "--slot") == 0 && i + 1 < argc) slot_arg = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_path = argv[++i];
        else {
            fprintf(stderr, "ak3-dump-boot: unknown option %s\n", argv[i]);
            return 1;
        }
    }
    if (!out_path) {
        fprintf(stderr, "Usage: %s ak3-dump-boot (--block <dev>|--slot active|a|b) --out <file>\n", argv[0]);
        return 1;
    }
    char dev[PATH_MAX];
    char err[256] = {0};
    if (ak3_resolve_target(block_arg, slot_arg, dev, sizeof(dev), NULL, err, sizeof(err)) != 0) {
        fprintf(stderr, "ak3-dump-boot: %s\n", err);
        return 1;
    }
    int pfd = open(dev, O_RDONLY | O_CLOEXEC);
    if (pfd < 0) {
        fprintf(stderr, "ak3-dump-boot: open %s failed: %s\n", dev, strerror(errno));
        return 1;
    }
    int ofd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (ofd < 0) {
        close(pfd);
        fprintf(stderr, "ak3-dump-boot: create %s failed: %s\n", out_path, strerror(errno));
        return 1;
    }
    uint8_t sha[32];
    uint64_t img_size = 0;
    pabl_ak3_plan_t info;
    int rc = pabl_ak3_dump_boot_fd(pfd, ofd, sha, &img_size, &info, err, sizeof(err));
    close(ofd);
    close(pfd);
    if (rc != 0) {
        unlink(out_path);
        fprintf(stderr, "ak3-dump-boot: %s\n", err);
        return 1;
    }
    char hex[65];
    pabl_sha256_hex(sha, hex);
    printf("OK image=%s size=%llu sha256=%s flags=0x%x header_version=%u stored=%llu\n",
           out_path, (unsigned long long)img_size, hex, info.flags,
           info.header_version, (unsigned long long)info.stored_size);
    return 0;
}

/* ---------------- ak3-flash-boot ---------------- */

int pabld_cmd_ak3_flash_boot(int argc, char **argv)
{
    const char *block_arg = NULL;
    const char *slot_arg = NULL;
    const char *img_path = NULL;
    const char *backup_dir = PABL_AK3_BACKUP_DIR;
    int no_backup = 0;
    int dry_run = 0;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--block") == 0 && i + 1 < argc) block_arg = argv[++i];
        else if (strcmp(argv[i], "--slot") == 0 && i + 1 < argc) slot_arg = argv[++i];
        else if (strcmp(argv[i], "--no-backup") == 0) no_backup = 1;
        else if (strcmp(argv[i], "--backup-dir") == 0 && i + 1 < argc) backup_dir = argv[++i];
        else if (strcmp(argv[i], "--dry-run") == 0) dry_run = 1;
        else if (argv[i][0] != '-' && !img_path) img_path = argv[i];
        else {
            fprintf(stderr, "ak3-flash-boot: unknown option %s\n", argv[i]);
            return 1;
        }
    }
    if (!img_path) {
        fprintf(stderr,
                "Usage: %s ak3-flash-boot (--block <dev>|--slot active|a|b) <boot.img> "
                "[--no-backup] [--backup-dir <dir>] [--dry-run]\n", argv[0]);
        return 1;
    }

    char dev[PATH_MAX];
    char err[256] = {0};
    int slot = 0;
    if (ak3_resolve_target(block_arg, slot_arg, dev, sizeof(dev), &slot, err, sizeof(err)) != 0) {
        fprintf(stderr, "ak3-flash-boot: %s\n", err);
        return 1;
    }
    int ifd = open(img_path, O_RDONLY | O_CLOEXEC);
    if (ifd < 0) {
        fprintf(stderr, "ak3-flash-boot: open %s failed: %s\n", img_path, strerror(errno));
        return 1;
    }
    struct stat ist;
    if (fstat(ifd, &ist) != 0 || ist.st_size <= 0) {
        close(ifd);
        fprintf(stderr, "ak3-flash-boot: stat %s failed\n", img_path);
        return 1;
    }
    uint64_t img_size = (uint64_t)ist.st_size;

    if (dry_run) {
        pabl_ak3_plan_t plan;
        int rc = pabl_ak3_plan_trailing_fd(ifd, img_size, &plan, err, sizeof(err));
        close(ifd);
        if (rc != 0) {
            fprintf(stderr, "ak3-flash-boot: %s\n", err);
            return 1;
        }
        printf("DRY-RUN: pure_payload_end=%llu stored=%llu flags=0x%x header_version=%u "
               "compact_avb=%d orig_image_size=0x%llx orig_vbmeta_offset=0x%llx "
               "orig_partition_size=0x%llx has_pubkey=%d\n",
               (unsigned long long)plan.pure_payload_end,
               (unsigned long long)plan.stored_size, plan.flags, plan.header_version,
               plan.has_compact_avb,
               (unsigned long long)plan.orig_image_size,
               (unsigned long long)plan.orig_vbmeta_offset,
               (unsigned long long)plan.orig_partition_size,
               plan.has_pubkey);
        if (!plan.has_compact_avb || !plan.has_pubkey) {
            fprintf(stderr, "WARNING: new kernel image carries no OEM AVB0 signature block; "
                            "VerifiedBootHash may drift after reboot.\n");
        }
        return 0;
    }

    char backup_prefix[PATH_MAX] = {0};
    if (!no_backup) {
        if (pabld_mkdir_p(backup_dir, 0700) != 0) {
            close(ifd);
            fprintf(stderr, "ak3-flash-boot: mkdir %s failed: %s\n", backup_dir, strerror(errno));
            return 1;
        }
        snprintf(backup_prefix, sizeof(backup_prefix), "%s/boot%s", backup_dir, pabld_slot_suffix(slot));
    }

    int had_fro = 0, old_fro = 0, old_blkro = 0;
    pabld_prepare_block_rw(dev, &had_fro, &old_fro, &old_blkro);
    int bfd = open(dev, O_RDWR | O_CLOEXEC);
    if (bfd < 0) {
        pabld_restore_block_ro(dev, had_fro, old_fro, old_blkro);
        close(ifd);
        fprintf(stderr, "ak3-flash-boot: open %s rw failed: %s\n", dev, strerror(errno));
        return 1;
    }
    uint8_t sha[32];
    uint64_t stored_size = 0;
    int warn_no_avb = 0, warn_pk = 0;
    int rc = pabl_ak3_flash_boot_fd(bfd, ifd, img_size,
                                    backup_prefix[0] ? backup_prefix : NULL,
                                    sha, &stored_size, &warn_no_avb, &warn_pk,
                                    err, sizeof(err));
    close(bfd);
    close(ifd);
    pabld_restore_block_ro(dev, had_fro, old_fro, old_blkro);
    if (rc != 0) {
        pabld_log_msg("ERROR", "ak3-flash-boot failed on %s: %s", dev, err);
        fprintf(stderr, "ak3-flash-boot: %s\n", err);
        return 1;
    }
    char hex[65];
    pabl_sha256_hex(sha, hex);
    printf("OK flashed %s stored=%llu sha256=%s\n", dev, (unsigned long long)stored_size, hex);
    if (backup_prefix[0]) {
        printf("Backup: %s.meta %s.img\n", backup_prefix, backup_prefix);
    }
    if (warn_no_avb) {
        fprintf(stderr, "WARNING: new kernel image carries no OEM AVB0 signature block "
                        "(flags=AVB_STRIPPED). VerifiedBootHash may drift; if /data fails to "
                        "decrypt after reboot, restore the backup or run pabld rebuild-vbh.\n");
    } else if (warn_pk) {
        fprintf(stderr, "WARNING: new kernel AVB0 public key differs from the current slot OEM key.\n");
    }
    pabld_log_msg("INFO", "ak3-flash-boot: %s stored=%llu sha256=%s warn_no_avb=%d warn_pk=%d",
                  dev, (unsigned long long)stored_size, hex, warn_no_avb, warn_pk);
    return 0;
}

/* ---------------- flash-ak3 orchestration ---------------- */

static int ak3_extract_child_output_line(FILE *lf, const char *line)
{
    if (strncmp(line, "ui_print", 8) == 0) {
        const char *msg = line + 8;
        while (*msg == ' ' || *msg == '\t') msg++;
        printf("%s\n", msg);
        if (lf) {
            fprintf(lf, "  %s\n", msg);
        }
        return 1;
    }
    if (strncmp(line, "progress ", 9) == 0) {
        return 0;
    }
    printf("%s\n", line);
    if (lf) fprintf(lf, "  %s\n", line);
    return 1;
}

static const char *ak3_find_ksud(void)
{
    static const char *const cands[] = {
        "/data/adb/ksu/bin/ksud",
        "/data/adb/ksud",
        "/system/bin/ksud",
    };
    for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); i++) {
        if (access(cands[i], X_OK) == 0) return cands[i];
    }
    return NULL;
}

static int ak3_run_busybox_install(const char *busybox_path, const char *applets_dir)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        execl(busybox_path, "busybox", "--install", "-s", applets_dir, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}

int pabld_cmd_flash_ak3(int argc, char **argv)
{
    const char *zip_arg = NULL;
    const char *slot_arg = NULL;
    int keep_work = 0;
    int no_vbh_sync = 0;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--slot") == 0 && i + 1 < argc) slot_arg = argv[++i];
        else if (strcmp(argv[i], "--keep-work") == 0) keep_work = 1;
        else if (strcmp(argv[i], "--no-vbh-sync") == 0) no_vbh_sync = 1;
        else if (argv[i][0] != '-' && !zip_arg) zip_arg = argv[i];
        else {
            fprintf(stderr, "flash-ak3: unknown option %s\n", argv[i]);
            return 1;
        }
    }
    if (!zip_arg) {
        fprintf(stderr,
                "Usage: %s flash-ak3 <ak3_kernel.zip> [--slot active|a|b] "
                "[--keep-work] [--no-vbh-sync]\n", argv[0]);
        return 1;
    }

    pabld_ensure_dirs();
    FILE *lf = fopen(PABL_AK3_LOG_PATH, "a");
    char err[512] = {0};

    char zip_abs[PATH_MAX];
    if (realpath(zip_arg, zip_abs) == NULL) {
        fprintf(stderr, "flash-ak3: cannot resolve %s: %s\n", zip_arg, strerror(errno));
        if (lf) fclose(lf);
        return 1;
    }
    struct stat zst;
    if (stat(zip_abs, &zst) != 0 || !S_ISREG(zst.st_mode)) {
        fprintf(stderr, "flash-ak3: %s is not a regular file\n", zip_abs);
        if (lf) fclose(lf);
        return 1;
    }
    if ((uint64_t)zst.st_size > PABL_AK3_ZIP_MAX_FILE_BYTES) {
        fprintf(stderr, "flash-ak3: zip too large (%lld B)\n", (long long)zst.st_size);
        if (lf) fclose(lf);
        return 1;
    }

    int active_slot = pabld_detect_active_slot();
    if (active_slot < 0) {
        fprintf(stderr, "flash-ak3: cannot determine active slot\n");
        if (lf) fclose(lf);
        return 1;
    }
    int target_slot = ak3_parse_slot_value(slot_arg, active_slot);
    if (target_slot == -2) {
        fprintf(stderr, "flash-ak3: invalid --slot '%s' (expected active|a|b)\n", slot_arg);
        if (lf) fclose(lf);
        return 1;
    }

    ak3_logf(lf, "INFO", "flash-ak3 start: zip=%s target_slot=%s active_slot=%s",
             zip_abs, pabld_slot_name(target_slot), pabld_slot_name(active_slot));

    /* OTA busy gate (same rules as the module installer). */
    {
        char *oargv[] = { argv[0], (char *)"ota-check", NULL };
        int orc = pabld_cmd_ota_check(2, oargv);
        if (orc == 2) {
            fprintf(stderr, "flash-ak3: OTA is busy; finish or cancel the system update first.\n");
            ak3_logf(lf, "ERROR", "aborted: OTA busy");
            if (lf) fclose(lf);
            return 1;
        }
    }

    /* Resolve target boot block and verify front PABL-FB + trailing kernel. */
    char part_name[32];
    snprintf(part_name, sizeof(part_name), "boot%s", pabld_slot_suffix(target_slot));
    char boot_dev[PATH_MAX];
    if (pabld_resolve_real_part_dev(part_name, boot_dev, sizeof(boot_dev)) != 0) {
        fprintf(stderr, "flash-ak3: cannot resolve %s partition\n", part_name);
        if (lf) fclose(lf);
        return 1;
    }
    {
        int pfd = open(boot_dev, O_RDONLY | O_CLOEXEC);
        if (pfd < 0) {
            fprintf(stderr, "flash-ak3: open %s failed: %s\n", boot_dev, strerror(errno));
            if (lf) fclose(lf);
            return 1;
        }
        int had_trailing = 0;
        pabl_trailing_boot_meta_t meta;
        int rc = pabl_slot_hosts_pabl_fb_fd(pfd, NULL, &had_trailing, &meta, err, sizeof(err));
        if (rc != 0 || !had_trailing) {
            close(pfd);
            fprintf(stderr, "flash-ak3: %s does not host a PABL-FB front with a trailing kernel (%s)\n",
                    part_name, rc != 0 ? err : "PABT missing");
            ak3_logf(lf, "ERROR", "target %s not PABL-FB trailing layout: %s",
                     part_name, rc != 0 ? err : "PABT missing");
            if (lf) fclose(lf);
            return 1;
        }
        close(pfd);
    }

    /* Validate zip layout. */
    int found = 0;
    if (pabl_ak3_zip_find_entry(zip_abs, "anykernel.sh", &found, err, sizeof(err)) != 0 || !found) {
        fprintf(stderr, "flash-ak3: not an AnyKernel3 zip (%s)\n", found ? "error" : "missing anykernel.sh");
        if (lf) fclose(lf);
        return 1;
    }
    if (pabl_ak3_zip_find_entry(zip_abs, "META-INF/com/google/android/update-binary", &found, err, sizeof(err)) != 0 ||
        !found) {
        fprintf(stderr, "flash-ak3: zip missing META-INF/com/google/android/update-binary\n");
        if (lf) fclose(lf);
        return 1;
    }

    /* Prepare workspace. */
    (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
    char anykernel_dir[PATH_MAX], tmp_dir[PATH_MAX], akhome_dir[PATH_MAX], applets_dir[PATH_MAX];
    snprintf(anykernel_dir, sizeof(anykernel_dir), "%s/anykernel", PABL_AK3_WORK_DIR);
    snprintf(tmp_dir, sizeof(tmp_dir), "%s/tmp", PABL_AK3_WORK_DIR);
    snprintf(akhome_dir, sizeof(akhome_dir), "%s/tmp/anykernel", PABL_AK3_WORK_DIR);
    snprintf(applets_dir, sizeof(applets_dir), "%s/applets", PABL_AK3_WORK_DIR);
    if (pabld_mkdir_p(anykernel_dir, 0700) != 0 || pabld_mkdir_p(tmp_dir, 0700) != 0 ||
        pabld_mkdir_p(applets_dir, 0700) != 0) {
        fprintf(stderr, "flash-ak3: cannot create work dir under %s: %s\n", PABL_AK3_WORK_DIR, strerror(errno));
        if (lf) fclose(lf);
        return 1;
    }
    if (pabl_ak3_zip_extract_all(zip_abs, anykernel_dir, PABL_AK3_ZIP_MAX_FILE_BYTES,
                                 PABL_AK3_ZIP_MAX_UNCOMP_BYTES, err, sizeof(err)) != 0) {
        fprintf(stderr, "flash-ak3: extracting zip failed: %s\n", err);
        ak3_logf(lf, "ERROR", "zip extract failed: %s", err);
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }

    char update_binary[PATH_MAX];
    snprintf(update_binary, sizeof(update_binary),
             "%s/META-INF/com/google/android/update-binary", anykernel_dir);
    if (access(update_binary, F_OK) != 0) {
        fprintf(stderr, "flash-ak3: update-binary missing after extraction\n");
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }

    /* Pick the zip bundled shell/busybox and pre-install applets so update-binary's
     * `unzip` resolves even without a system unzip. */
    char shell_bin[PATH_MAX] = {0};
    static const char *const bb_cands[] = { "tools/busybox", "tools/arm/busybox", "tools/x86/busybox" };
    for (size_t i = 0; i < sizeof(bb_cands) / sizeof(bb_cands[0]); i++) {
        char p[PATH_MAX];
        snprintf(p, sizeof(p), "%s/%s", anykernel_dir, bb_cands[i]);
        if (access(p, X_OK) == 0) {
            snprintf(shell_bin, sizeof(shell_bin), "%s", p);
            break;
        }
    }
    if (shell_bin[0]) {
        if (ak3_run_busybox_install(shell_bin, applets_dir) != 0) {
            ak3_logf(lf, "WARN", "busybox --install -s %s failed; continuing with zip tools dir", applets_dir);
        }
    } else {
        snprintf(shell_bin, sizeof(shell_bin), "/system/bin/sh");
        ak3_logf(lf, "WARN", "no busybox found in zip; falling back to /system/bin/sh");
    }

    /* Mirror SukiSU-Nova mkbootfs injection for zips that unpack a ramdisk. */
    const char *ksud = ak3_find_ksud();
    if (ksud) {
        char wrapper[PATH_MAX];
        snprintf(wrapper, sizeof(wrapper), "%s/mkbootfs", PABL_AK3_WORK_DIR);
        char wtext[PATH_MAX + 96];
        snprintf(wtext, sizeof(wtext), "#!/system/bin/sh\nexec '%s' mkbootfs \"$@\"\n", ksud);
        if (ak3_write_file(wrapper, wtext, strlen(wtext), 0755) == 0) {
            char perr[256] = {0};
            int prc = pabl_ak3_patch_update_binary_mkbootfs(update_binary, wrapper, perr, sizeof(perr));
            if (prc == 0) {
                ak3_logf(lf, "INFO", "injected mkbootfs wrapper (%s)", ksud);
            } else if (prc == 1) {
                ak3_logf(lf, "INFO", "update-binary mkbootfs anchor not found; no injection");
            } else {
                ak3_logf(lf, "WARN", "mkbootfs injection failed: %s", perr);
            }
        }
    }

    /* Dump reconstructed standard boot.img as the virtual boot block backing file. */
    char backing_path[PATH_MAX];
    snprintf(backing_path, sizeof(backing_path), "%s/boot%s.img", PABL_AK3_WORK_DIR,
             pabld_slot_suffix(target_slot));
    uint8_t init_sha[32];
    uint64_t backing_size = 0;
    {
        int pfd = open(boot_dev, O_RDONLY | O_CLOEXEC);
        if (pfd < 0) {
            fprintf(stderr, "flash-ak3: open %s failed: %s\n", boot_dev, strerror(errno));
            if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
            if (lf) fclose(lf);
            return 1;
        }
        int ofd = open(backing_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (ofd < 0) {
            close(pfd);
            fprintf(stderr, "flash-ak3: create %s failed: %s\n", backing_path, strerror(errno));
            if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
            if (lf) fclose(lf);
            return 1;
        }
        int drc = pabl_ak3_dump_boot_fd(pfd, ofd, init_sha, &backing_size, NULL, err, sizeof(err));
        close(ofd);
        close(pfd);
        if (drc != 0) {
            fprintf(stderr, "flash-ak3: dumping trailing boot failed: %s\n", err);
            ak3_logf(lf, "ERROR", "dump trailing failed: %s", err);
            if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
            if (lf) fclose(lf);
            return 1;
        }
    }
    printf("Prepared virtual boot image: %llu B (PABL-FB front preserved)\n",
           (unsigned long long)backing_size);
    ak3_logf(lf, "INFO", "virtual boot backing %s size=%llu", backing_path,
             (unsigned long long)backing_size);

    /* Attach loop device and present it as boot_<slot> inside a private mount namespace. */
    char loop_dev[64] = {0};
    int loop_lfd = -1;
    if (ak3_attach_loop(backing_path, NULL, loop_dev, sizeof(loop_dev), &loop_lfd, err, sizeof(err)) != 0) {
        fprintf(stderr, "flash-ak3: loop setup failed: %s\n", err);
        ak3_logf(lf, "ERROR", "loop setup failed: %s", err);
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }
    ak3_logf(lf, "INFO", "attached %s -> %s", loop_dev, backing_path);

    /* Cross-slot flashing needs the AK3 core to resolve boot_<target>. */
    const char *resetprop = ak3_find_resetprop();
    int prop_changed = 0;
    char orig_suffix[8] = {0};
    snprintf(orig_suffix, sizeof(orig_suffix), "%s", pabld_slot_suffix(active_slot));
    if (target_slot != active_slot) {
        if (!resetprop) {
            fprintf(stderr, "flash-ak3: flashing the inactive slot requires resetprop; not found\n");
            ak3_detach_loop(loop_lfd);
            if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
            if (lf) fclose(lf);
            return 1;
        }
        if (ak3_run_resetprop(resetprop, pabld_slot_suffix(target_slot), 1) != 0) {
            fprintf(stderr, "flash-ak3: failed to set ro.boot.slot_suffix for target slot\n");
            ak3_detach_loop(loop_lfd);
            if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
            if (lf) fclose(lf);
            return 1;
        }
        prop_changed = 1;
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        if (prop_changed) (void)ak3_run_resetprop(resetprop, orig_suffix, 0);
        ak3_detach_loop(loop_lfd);
        fprintf(stderr, "flash-ak3: pipe failed: %s\n", strerror(errno));
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }

    const char *slot_letter = (target_slot == 0) ? "a" : "b";
    pid_t child = fork();
    if (child < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        if (prop_changed) (void)ak3_run_resetprop(resetprop, orig_suffix, 0);
        ak3_detach_loop(loop_lfd);
        fprintf(stderr, "flash-ak3: fork failed: %s\n", strerror(errno));
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }
    if (child == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        if (pipefd[1] > STDERR_FILENO) close(pipefd[1]);

        if (unshare(CLONE_NEWNS) != 0) {
            fprintf(stderr, "flash-ak3(child): unshare(CLONE_NEWNS) failed: %s\n", strerror(errno));
            _exit(90);
        }
        if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
            fprintf(stderr, "flash-ak3(child): making mounts private failed: %s\n", strerror(errno));
            _exit(91);
        }
        if (mount(loop_dev, boot_dev, NULL, MS_BIND, NULL) != 0) {
            fprintf(stderr, "flash-ak3(child): bind-mount %s -> %s failed: %s\n",
                    loop_dev, boot_dev, strerror(errno));
            _exit(92);
        }
        if (chdir(anykernel_dir) != 0) {
            fprintf(stderr, "flash-ak3(child): chdir %s failed: %s\n", anykernel_dir, strerror(errno));
            _exit(93);
        }
        setenv("POSTINSTALL", PABL_AK3_WORK_DIR, 1);
        setenv("AKHOME", akhome_dir, 1);
        const char *oldpath = getenv("PATH");
        char newpath[4096];
        snprintf(newpath, sizeof(newpath), "%s:/system/bin:/system/xbin:/vendor/bin:%s",
                 applets_dir, oldpath ? oldpath : "");
        setenv("PATH", newpath, 1);

        if (strcmp(shell_bin, "/system/bin/sh") == 0) {
            execl(shell_bin, "sh", update_binary, "3", "1", zip_abs, slot_letter, (char *)NULL);
        } else {
            execl(shell_bin, "busybox", "ash", update_binary, "3", "1", zip_abs, slot_letter, (char *)NULL);
        }
        fprintf(stderr, "flash-ak3(child): exec %s failed: %s\n", shell_bin, strerror(errno));
        _exit(127);
    }

    close(pipefd[1]);
    FILE *pfp = fdopen(pipefd[0], "r");
    if (pfp) {
        char *line = NULL;
        size_t cap = 0;
        while (getline(&line, &cap, pfp) > 0) {
            size_t ll = strlen(line);
            while (ll > 0 && (line[ll - 1] == '\n' || line[ll - 1] == '\r')) line[--ll] = '\0';
            (void)ak3_extract_child_output_line(lf, line);
        }
        free(line);
        fclose(pfp);
    } else {
        close(pipefd[0]);
    }

    int wstatus = 0;
    while (waitpid(child, &wstatus, 0) < 0 && errno == EINTR) {}
    int child_rc = WIFEXITED(wstatus) ? WEXITSTATUS(wstatus) : -1;

    if (prop_changed) (void)ak3_run_resetprop(resetprop, orig_suffix, 0);
    ak3_detach_loop(loop_lfd);
    loop_lfd = -1;

    if (child_rc != 0) {
        fprintf(stderr, "\nflash-ak3: AnyKernel3 installer failed (exit %d); boot partition untouched.\n",
                child_rc);
        ak3_logf(lf, "ERROR", "AK3 installer exited %d; physical boot untouched", child_rc);
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }

    /* Inspect the modified virtual boot image. */
    int bfd = open(backing_path, O_RDONLY | O_CLOEXEC);
    if (bfd < 0) {
        fprintf(stderr, "flash-ak3: reopen %s failed: %s\n", backing_path, strerror(errno));
        ak3_logf(lf, "ERROR", "reopen backing failed: %s", strerror(errno));
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }
    struct stat bst;
    if (fstat(bfd, &bst) != 0 || bst.st_size <= 0) {
        close(bfd);
        fprintf(stderr, "flash-ak3: stat %s failed\n", backing_path);
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }
    uint64_t new_size = (uint64_t)bst.st_size;
    uint8_t new_sha[32];
    if (pabl_sha256_fd(bfd, 0, new_size, new_sha) != 0) {
        close(bfd);
        fprintf(stderr, "flash-ak3: hashing modified boot failed\n");
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }
    if (memcmp(new_sha, init_sha, 32) == 0) {
        close(bfd);
        printf("AnyKernel3 completed without modifying the boot partition; nothing to flash.\n");
        ak3_logf(lf, "INFO", "AK3 did not modify boot image; physical boot untouched");
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 0;
    }

    char backup_prefix[PATH_MAX];
    if (pabld_mkdir_p(PABL_AK3_BACKUP_DIR, 0700) != 0) {
        close(bfd);
        fprintf(stderr, "flash-ak3: mkdir %s failed: %s\n", PABL_AK3_BACKUP_DIR, strerror(errno));
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }
    snprintf(backup_prefix, sizeof(backup_prefix), "%s/boot%s", PABL_AK3_BACKUP_DIR,
             pabld_slot_suffix(target_slot));

    int had_fro = 0, old_fro = 0, old_blkro = 0;
    pabld_prepare_block_rw(boot_dev, &had_fro, &old_fro, &old_blkro);
    int pfd = open(boot_dev, O_RDWR | O_CLOEXEC);
    if (pfd < 0) {
        pabld_restore_block_ro(boot_dev, had_fro, old_fro, old_blkro);
        close(bfd);
        fprintf(stderr, "flash-ak3: open %s rw failed: %s\n", boot_dev, strerror(errno));
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }
    uint8_t stored_sha[32];
    uint64_t stored_size = 0;
    int warn_no_avb = 0, warn_pk = 0;
    int frc = pabl_ak3_flash_boot_fd(pfd, bfd, new_size, backup_prefix,
                                     stored_sha, &stored_size, &warn_no_avb, &warn_pk,
                                     err, sizeof(err));
    close(pfd);
    close(bfd);
    pabld_restore_block_ro(boot_dev, had_fro, old_fro, old_blkro);
    if (frc != 0) {
        fprintf(stderr, "flash-ak3: writing trailing kernel to %s failed: %s\n", boot_dev, err);
        ak3_logf(lf, "ERROR", "pack/flash failed: %s", err);
        if (!keep_work) (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
        if (lf) fclose(lf);
        return 1;
    }

    char shex[65];
    pabl_sha256_hex(stored_sha, shex);
    printf("\nPABL-FB front preserved. Trailing kernel flashed to %s: stored=%llu B sha256=%s\n",
           boot_dev, (unsigned long long)stored_size, shex);
    printf("Backup of previous trailing kernel: %s.meta / %s.img\n", backup_prefix, backup_prefix);
    if (warn_no_avb) {
        printf("WARNING: new kernel carries no OEM AVB0 signature block; VerifiedBootHash may drift. "
               "If /data fails to decrypt after reboot, restore the backup or run 'pabld rebuild-vbh'.\n");
    } else if (warn_pk) {
        printf("WARNING: new kernel AVB0 public key differs from the current slot OEM key.\n");
    }
    ak3_logf(lf, "INFO", "flashed %s stored=%llu sha256=%s warn_no_avb=%d warn_pk=%d",
             boot_dev, (unsigned long long)stored_size, shex, warn_no_avb, warn_pk);
    ak3_logf(lf, "INFO", "flash-ak3 done");

    /* The physical flash is already committed and read-back verified; post-flash
     * housekeeping must never turn a successful flash into a reported failure.
     * Run each follow-up as a fresh pabld process (fork+exec) so it behaves
     * exactly like the standalone CLI and cannot inherit in-process state. */
    {
        char self_path[PATH_MAX];
        ssize_t sl = readlink("/proc/self/exe", self_path, sizeof(self_path) - 1);
        if (sl > 0 && (size_t)sl < sizeof(self_path)) {
            self_path[sl] = '\0';
        } else {
            self_path[0] = '\0';
        }

        if (!no_vbh_sync) {
            pid_t sp = fork();
            if (sp == 0) {
                if (self_path[0]) {
                    execl(self_path, "pabld", "sync-vbh", "--slot", "active", (char *)NULL);
                }
                execl(PABLD_DEFAULT_BIN_PATH, "pabld", "sync-vbh", "--slot", "active", (char *)NULL);
                _exit(127);
            } else if (sp > 0) {
                int sst = 0;
                int waited_ms = 0;
                int finished = 0;
                for (;;) {
                    pid_t w = waitpid(sp, &sst, WNOHANG);
                    if (w == sp) {
                        finished = 1;
                        break;
                    }
                    if (w < 0) break;
                    if (waited_ms >= 60000) {
                        kill(sp, SIGKILL);
                        (void)waitpid(sp, &sst, 0);
                        break;
                    }
                    usleep(100000);
                    waited_ms += 100;
                }
                if (!finished || !WIFEXITED(sst) || WEXITSTATUS(sst) != 0) {
                    ak3_logf(lf, "WARN", "post-flash sync-vbh did not complete cleanly (status=0x%x)", sst);
                }
            } else {
                ak3_logf(lf, "WARN", "post-flash sync-vbh fork failed: %s", strerror(errno));
            }
        }

        {
            pid_t up = fork();
            if (up == 0) {
                if (self_path[0]) {
                    execl(self_path, "pabld", "update-prop", (char *)NULL);
                }
                execl(PABLD_DEFAULT_BIN_PATH, "pabld", "update-prop", (char *)NULL);
                _exit(127);
            } else if (up > 0) {
                int ust = 0;
                int waited_ms = 0;
                for (;;) {
                    pid_t w = waitpid(up, &ust, WNOHANG);
                    if (w == up || w < 0) break;
                    if (waited_ms >= 15000) {
                        kill(up, SIGKILL);
                        (void)waitpid(up, &ust, 0);
                        break;
                    }
                    usleep(100000);
                    waited_ms += 100;
                }
            }
        }
    }

    if (!keep_work) {
        (void)ak3_rm_rf(PABL_AK3_WORK_DIR);
    }
    if (lf) fclose(lf);
    return 0;
}
