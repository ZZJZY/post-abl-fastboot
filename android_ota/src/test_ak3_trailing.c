#define _GNU_SOURCE
#include "common.h"
#include "ak3_zip.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

static int g_fails = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

#define CHECK_MSG(cond, fmt, ...) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s (" fmt ")\n", __FILE__, __LINE__, #cond, ##__VA_ARGS__); \
        g_fails++; \
    } \
} while (0)

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static void put_be64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (56 - 8 * i));
}

static uint64_t get_be64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}

static int write_file(const char *path, const void *buf, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return -1;
    const uint8_t *p = (const uint8_t *)buf;
    size_t done = 0;
    while (done < len) {
        ssize_t n = write(fd, p + done, len - done);
        if (n <= 0) { close(fd); return -1; }
        done += (size_t)n;
    }
    close(fd);
    return 0;
}

static uint8_t *read_file(const char *path, size_t *out_len)
{
    *out_len = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) { close(fd); return NULL; }
    uint8_t *buf = malloc((size_t)st.st_size + 1U);
    if (!buf) { close(fd); return NULL; }
    size_t done = 0;
    while (done < (size_t)st.st_size) {
        ssize_t n = read(fd, buf + done, (size_t)st.st_size - done);
        if (n <= 0) break;
        done += (size_t)n;
    }
    close(fd);
    if (done != (size_t)st.st_size) { free(buf); return NULL; }
    buf[done] = '\0';
    *out_len = done;
    return buf;
}

static size_t make_gzip(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap)
{
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    assert(deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK);
    zs.next_in = (Bytef *)(uintptr_t)in;
    zs.avail_in = (uInt)in_len;
    zs.next_out = out;
    zs.avail_out = (uInt)out_cap;
    assert(deflate(&zs, Z_FINISH) == Z_STREAM_END);
    size_t out_len = out_cap - zs.avail_out;
    deflateEnd(&zs);
    return out_len;
}

/* Synthetic PABL-FB v4 front image (gzip kernel with ARMd + _FVH). */
static size_t build_synth_front(uint8_t *buf, size_t cap)
{
    memset(buf, 0, cap);
    uint8_t raw[4096];
    for (size_t i = 0; i < sizeof(raw); i++) raw[i] = (uint8_t)((i * 131U + 7U) & 0xFFU);
    memcpy(raw + 0x38, "ARMd", 4);
    memcpy(raw + 0x98, "_FVH", 4);
    uint8_t gz[8192];
    size_t gz_len = make_gzip(raw, sizeof(raw), gz, sizeof(gz));
    assert(4096U + gz_len <= cap);
    memcpy(buf, "ANDROID!", 8);
    put_le32(buf + 8, (uint32_t)gz_len);
    put_le32(buf + 12, 0U);
    put_le32(buf + 20, 1584U);
    put_le32(buf + 40, 4U);
    const char *cmd = "pabl_fb.device=test/onyx";
    memcpy(buf + 44, cmd, strlen(cmd));
    memcpy(buf + 4096, gz, gz_len);
    return 4096U + gz_len;
}

/* Synthetic AVB0 vbmeta block (valid pubkey layout for parse_avb0_pubkey). */
static size_t build_avb0(uint8_t *vb, size_t vb_sz, uint8_t pk_fill)
{
    memset(vb, 0, vb_sz);
    assert(vb_sz >= 256 + 0x20 + 64);
    memcpy(vb, "AVB0", 4);
    put_be32(vb + 4, 1U);
    put_be32(vb + 8, 2U);
    put_be64(vb + 12, 0U);          /* auth_sz */
    put_be64(vb + 20, 0x20U);       /* aux_sz */
    put_be32(vb + 28, 0U);          /* algorithm_type */
    put_be64(vb + 64, 0U);          /* pk_off */
    put_be64(vb + 72, 0x20U);       /* pk_sz */
    for (size_t i = 0; i < 0x20; i++) vb[256 + i] = (uint8_t)(pk_fill + i);
    return vb_sz;
}

static uint8_t g_pk_sha[32];

/* Build a boot v4 image with AVB footer. kernel_size = kfill pattern. */
static void build_boot_v4_avb(uint8_t *img, size_t total_sz, uint32_t klen, uint8_t kfill,
                              uint64_t vb_off, const uint8_t *vb, size_t vb_sz)
{
    memset(img, 0, total_sz);
    memcpy(img, "ANDROID!", 8);
    put_le32(img + 8, klen);
    put_le32(img + 12, 0U);
    put_le32(img + 16, 0x1e0001aaU);
    put_le32(img + 20, 1584U);
    put_le32(img + 40, 4U);
    for (uint32_t i = 0; i < klen; i++) img[4096U + i] = (uint8_t)((i * 29U + kfill) & 0xFFU);
    uint64_t pure_end = 4096ULL + ((uint64_t)klen + 4095ULL) / 4096ULL * 4096ULL;
    uint64_t orig_sz = pure_end;
    uint64_t footer_start = total_sz - 64;
    assert(vb_off >= orig_sz && vb_off + vb_sz <= footer_start);
    memcpy(img + vb_off, vb, vb_sz);
    uint8_t *ftr = img + footer_start;
    memcpy(ftr, "AVBf", 4);
    put_be32(ftr + 4, 1U);
    put_be64(ftr + 12, orig_sz);
    put_be64(ftr + 20, vb_off);
    put_be64(ftr + 28, vb_sz);
}

/* Build plain boot v4 image (no padding) of exact length pure_end. */
static size_t build_boot_v4_plain(uint8_t *img, uint32_t klen, uint8_t kfill)
{
    memset(img, 0, 4096 + klen);
    memcpy(img, "ANDROID!", 8);
    put_le32(img + 8, klen);
    put_le32(img + 12, 0U);
    put_le32(img + 20, 1584U);
    put_le32(img + 40, 4U);
    for (uint32_t i = 0; i < klen; i++) img[4096U + i] = (uint8_t)((i * 17U + kfill) & 0xFFU);
    return 4096U + klen; /* klen must be 4K aligned */
}

typedef struct {
    char dir[512];
    char part[600];
    char stock[600];
    char front[600];
} synth_env_t;

static int setup_partition(const synth_env_t *env, uint64_t part_size,
                           const uint8_t *front, size_t front_len,
                           const uint8_t *stock, size_t stock_sz,
                           uint8_t out_pk_sha[32])
{
    if (write_file(env->stock, stock, stock_sz) != 0) return -1;
    int sfd = open(env->stock, O_RDONLY);
    if (sfd < 0) return -1;
    int pfd = open(env->part, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (pfd < 0) { close(sfd); return -1; }
    if (ftruncate(pfd, (off_t)part_size) != 0) { close(pfd); close(sfd); return -1; }
    uint8_t sha[32];
    char err[256] = {0};
    int rc = pabl_pack_lossless_trailing_boot(front, front_len, sfd, pfd, NULL, sha, err, sizeof(err));
    close(pfd);
    close(sfd);
    if (rc != 0) {
        fprintf(stderr, "setup_partition pack failed: %s\n", err);
        return -1;
    }
    if (out_pk_sha) memcpy(out_pk_sha, g_pk_sha, 32);
    return 0;
}

static int files_equal(const char *a, const char *b)
{
    size_t la = 0, lb = 0;
    uint8_t *ba = read_file(a, &la);
    uint8_t *bb = read_file(b, &lb);
    int eq = ba && bb && la == lb && memcmp(ba, bb, la) == 0;
    free(ba);
    free(bb);
    return eq;
}

static int hash_region_file(const char *path, uint64_t off, uint64_t len, uint8_t out_sha[32])
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    int rc = pabl_sha256_fd(fd, off, len, out_sha);
    close(fd);
    return rc;
}

/* ---------------- synthetic layout tests ---------------- */

static void test_synthetic(const char *base)
{
    synth_env_t env;
    memset(&env, 0, sizeof(env));
    snprintf(env.dir, sizeof(env.dir), "%s/synth", base);
    mkdir(base, 0700);
    mkdir(env.dir, 0700);
    snprintf(env.part, sizeof(env.part), "%s/partition.img", env.dir);
    snprintf(env.stock, sizeof(env.stock), "%s/stock_boot.img", env.dir);
    snprintf(env.front, sizeof(env.front), "%s/front.bin", env.dir);

    const uint64_t PART_SZ = 96ULL * 1024ULL * 1024ULL;
    const size_t STOCK_SZ = 0x10000;
    const uint64_t VB_OFF = 0x8000;
    const size_t VB_SZ = 0x400;

    uint8_t *front = calloc(1, 0x20000);
    (void)build_synth_front(front, 0x20000);
    size_t front_len = 0x20000; /* padded buffer: header pure payload must fit */
    uint8_t *vb = calloc(1, VB_SZ);
    build_avb0(vb, VB_SZ, 0x5AU);
    {
        pabl_sha256_ctx_t c;
        pabl_sha256_init(&c);
        pabl_sha256_update(&c, vb + 256, 0x20);
        pabl_sha256_final(&c, g_pk_sha);
    }
    uint8_t *stock = calloc(1, STOCK_SZ);
    build_boot_v4_avb(stock, STOCK_SZ, 0x4000, 0x11, VB_OFF, vb, VB_SZ);
    CHECK(setup_partition(&env, PART_SZ, front, front_len, stock, STOCK_SZ, NULL) == 0);

    /* 1. dump reconstructs the exact stock image */
    char dump1[600];
    snprintf(dump1, sizeof(dump1), "%s/dump1.img", env.dir);
    {
        int pfd = open(env.part, O_RDONLY);
        int ofd = open(dump1, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        uint8_t sha[32];
        uint64_t isz = 0;
        pabl_ak3_plan_t info;
        char err[256] = {0};
        int rc = pabl_ak3_dump_boot_fd(pfd, ofd, sha, &isz, &info, err, sizeof(err));
        CHECK_MSG(rc == 0, "%s", err);
        CHECK(isz == STOCK_SZ);
        CHECK(info.flags == (PABL_TB_FLAG_AVB_COMPACTED | PABL_TB_FLAG_ZERO_TRIMMED | PABL_TB_FLAG_LOSSLESS_AVB));
        CHECK(info.orig_image_size == 0x5000);
        CHECK(info.orig_vbmeta_offset == VB_OFF);
        close(ofd);
        close(pfd);
        CHECK(files_equal(dump1, env.stock));
    }

    /* 2. plan of reconstructed dump matches lossless compact layout */
    {
        int dfd = open(dump1, O_RDONLY);
        pabl_ak3_plan_t plan;
        char err[256] = {0};
        int rc = pabl_ak3_plan_trailing_fd(dfd, STOCK_SZ, &plan, err, sizeof(err));
        CHECK_MSG(rc == 0, "%s", err);
        CHECK(plan.flags == 0x0E && plan.has_compact_avb && plan.has_pubkey);
        CHECK(plan.orig_image_size == 0x5000 && plan.orig_vbmeta_offset == VB_OFF);
        CHECK(plan.vbmeta_size == VB_SZ);
        CHECK(plan.stored_size == 0x5000 + VB_SZ + 64);
        CHECK(memcmp(plan.pubkey_sha256, g_pk_sha, 32) == 0);
        close(dfd);
    }

    /* 3. simulate a magiskboot repack: larger kernel, vbmeta relocated, footer at image end */
    const size_t REPACK_SZ = STOCK_SZ;
    uint8_t *repacked = calloc(1, REPACK_SZ);
    build_boot_v4_avb(repacked, REPACK_SZ, 0x6000, 0x77, VB_OFF, vb, VB_SZ);
    char repacked_path[600], part_copy[600], backup_prefix[600];
    snprintf(repacked_path, sizeof(repacked_path), "%s/repacked.img", env.dir);
    snprintf(part_copy, sizeof(part_copy), "%s/partition_copy.img", env.dir);
    snprintf(backup_prefix, sizeof(backup_prefix), "%s/backup/boot_a", env.dir);
    {
        char bdir[600];
        snprintf(bdir, sizeof(bdir), "%s/backup", env.dir);
        mkdir(bdir, 0700);
    }
    CHECK(write_file(repacked_path, repacked, REPACK_SZ) == 0);
    {
        size_t n = 0;
        uint8_t *orig = read_file(env.part, &n);
        CHECK(orig != NULL && write_file(part_copy, orig, n) == 0);
        free(orig);
    }
    uint8_t front_sha_before[32], front_sha_after[32];
    CHECK(hash_region_file(part_copy, 0, PABL_BOOT_META_OFFSET, front_sha_before) == 0);

    char rerr[256] = {0};
    {
        int pfd = open(part_copy, O_RDWR);
        int ifd = open(repacked_path, O_RDONLY);
        uint8_t sha[32];
        uint64_t stored = 0;
        int warn_noavb = 0, warn_pk = 0;
        int rc = pabl_ak3_flash_boot_fd(pfd, ifd, REPACK_SZ, backup_prefix,
                                        sha, &stored, &warn_noavb, &warn_pk, rerr, sizeof(rerr));
        CHECK_MSG(rc == 0, "%s", rerr);
        CHECK(stored == 0x7000 + VB_SZ + 64);
        CHECK(warn_noavb == 0 && warn_pk == 0);
        close(ifd);
        close(pfd);
    }
    CHECK(hash_region_file(part_copy, 0, PABL_BOOT_META_OFFSET, front_sha_after) == 0);
    CHECK(memcmp(front_sha_before, front_sha_after, 32) == 0);

    /* PABT meta fields */
    {
        int pfd = open(part_copy, O_RDONLY);
        uint8_t m[64];
        CHECK(pread(pfd, m, sizeof(m), (off_t)PABL_BOOT_META_OFFSET) == 64);
        close(pfd);
        pabl_trailing_boot_meta_t meta;
        memcpy(&meta, m, sizeof(meta));
        CHECK(meta.magic == PABL_TRAILING_BOOT_MAGIC);
        CHECK(meta.version == PABL_TRAILING_BOOT_VERSION && meta.header_size == 64);
        CHECK(meta.payload_offset == PABL_BOOT_PAYLOAD_OFFSET);
        CHECK(meta.payload_size == 0x7000 + VB_SZ + 64);
        CHECK(meta.header_version == 4);
        CHECK(meta.flags == 0x0E);
        CHECK(meta.orig_image_size == 0x7000);
        CHECK(meta.orig_vbmeta_offset == VB_OFF);
        CHECK(meta.orig_partition_size == REPACK_SZ);
        uint32_t crc = pabl_crc32_update(0U, &meta, offsetof(pabl_trailing_boot_meta_t, meta_crc32));
        CHECK(crc == meta.meta_crc32);
    }

    /* backup files exist and contain old payload */
    {
        char mp[700], ip[700];
        snprintf(mp, sizeof(mp), "%s.meta", backup_prefix);
        snprintf(ip, sizeof(ip), "%s.img", backup_prefix);
        struct stat st;
        CHECK(stat(mp, &st) == 0 && st.st_size == (off_t)PABL_SECTOR_SIZE);
        CHECK(stat(ip, &st) == 0 && st.st_size == (off_t)(0x5000 + VB_SZ + 64));
        size_t n = 0;
        uint8_t *oldp = read_file(ip, &n);
        CHECK(oldp && n == 0x5000 + VB_SZ + 64 && oldp[0] == 'A' && memcmp(oldp, "ANDROID!", 8) == 0);
        free(oldp);
    }

    /* 4. dump of flashed copy equals simulated repacked image */
    char dump2[600];
    snprintf(dump2, sizeof(dump2), "%s/dump2.img", env.dir);
    {
        int pfd = open(part_copy, O_RDONLY);
        int ofd = open(dump2, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        uint8_t sha[32];
        uint64_t isz = 0;
        int rc = pabl_ak3_dump_boot_fd(pfd, ofd, sha, &isz, NULL, rerr, sizeof(rerr));
        CHECK_MSG(rc == 0, "%s", rerr);
        CHECK(isz == REPACK_SZ);
        close(ofd);
        close(pfd);
        CHECK(files_equal(dump2, repacked_path));
    }

    /* 5. idempotent re-flash */
    {
        int pfd = open(part_copy, O_RDWR);
        int ifd = open(repacked_path, O_RDONLY);
        uint8_t sha[32];
        uint64_t stored = 0;
        int w1 = 0, w2 = 0;
        int rc = pabl_ak3_flash_boot_fd(pfd, ifd, REPACK_SZ, NULL, sha, &stored, &w1, &w2,
                                        rerr, sizeof(rerr));
        CHECK_MSG(rc == 0, "%s", rerr);
        CHECK(stored == 0x7000 + VB_SZ + 64);
        close(ifd);
        close(pfd);
    }
    CHECK(hash_region_file(part_copy, 0, PABL_BOOT_META_OFFSET, front_sha_after) == 0);
    CHECK(memcmp(front_sha_before, front_sha_after, 32) == 0);

    /* 6. plain boot image without padding: flags=0, no AVB warning */
    {
        uint8_t plain[4096 + 0x2000];
        size_t plain_sz = build_boot_v4_plain(plain, 0x2000, 0x33);
        char plain_path[600];
        snprintf(plain_path, sizeof(plain_path), "%s/plain.img", env.dir);
        CHECK(write_file(plain_path, plain, plain_sz) == 0);
        int ifd = open(plain_path, O_RDONLY);
        pabl_ak3_plan_t plan;
        char perr[256] = {0};
        int rc = pabl_ak3_plan_trailing_fd(ifd, plain_sz, &plan, perr, sizeof(perr));
        CHECK_MSG(rc == 0, "%s", perr);
        CHECK(plan.flags == 0 && plan.stored_size == plain_sz && plan.has_compact_avb == 0);
        close(ifd);

        int pfd = open(part_copy, O_RDWR);
        ifd = open(plain_path, O_RDONLY);
        uint8_t sha[32];
        uint64_t stored = 0;
        int w1 = -1, w2 = 0;
        rc = pabl_ak3_flash_boot_fd(pfd, ifd, plain_sz, NULL, sha, &stored, &w1, &w2,
                                    rerr, sizeof(rerr));
        CHECK_MSG(rc == 0, "%s", rerr);
        CHECK(stored == plain_sz);
        CHECK(w1 == 1);            /* no AVB -> warning path */
        CHECK(w2 == 0);
        close(ifd);
        close(pfd);
        CHECK(hash_region_file(part_copy, 0, PABL_BOOT_META_OFFSET, front_sha_after) == 0);
        CHECK(memcmp(front_sha_before, front_sha_after, 32) == 0);

        /* meta fields for plain container: flags=0, orig fields zero */
        int pfd2 = open(part_copy, O_RDONLY);
        pabl_trailing_boot_meta_t meta;
        CHECK(pread(pfd2, &meta, sizeof(meta), (off_t)PABL_BOOT_META_OFFSET) == (ssize_t)sizeof(meta));
        close(pfd2);
        CHECK(meta.flags == 0 && meta.orig_image_size == 0 && meta.orig_vbmeta_offset == 0);
    }

    /* 7. zero-padded plain image -> ZERO_TRIMMED */
    {
        uint8_t *zp = calloc(1, 0x8000);
        size_t psz = build_boot_v4_plain(zp, 0x2000, 0x44);
        char zpath[600];
        snprintf(zpath, sizeof(zpath), "%s/zeropad.img", env.dir);
        CHECK(write_file(zpath, zp, 0x8000) == 0);
        int ifd = open(zpath, O_RDONLY);
        pabl_ak3_plan_t plan;
        char perr[256] = {0};
        int rc = pabl_ak3_plan_trailing_fd(ifd, 0x8000, &plan, perr, sizeof(perr));
        CHECK_MSG(rc == 0, "%s", perr);
        CHECK(plan.flags == PABL_TB_FLAG_ZERO_TRIMMED && plan.stored_size == psz);
        close(ifd);
        free(zp);
    }

    /* 8. trailing garbage without AVBf footer -> rejected */
    {
        size_t gsz = 4096 + 0x2000 + 0x40;
        uint8_t *g = calloc(1, gsz);
        size_t psz = build_boot_v4_plain(g, 0x2000, 0x55);
        g[gsz - 8] = 0xDE;
        g[gsz - 3] = 0xAD;
        char gpath[600];
        snprintf(gpath, sizeof(gpath), "%s/garbage.img", env.dir);
        CHECK(write_file(gpath, g, gsz) == 0);
        int ifd = open(gpath, O_RDONLY);
        pabl_ak3_plan_t plan;
        char perr[256] = {0};
        int rc = pabl_ak3_plan_trailing_fd(ifd, gsz, &plan, perr, sizeof(perr));
        CHECK(rc != 0);
        CHECK(strstr(perr, "Trailing non-zero data") != NULL);
        (void)psz;
        close(ifd);
        free(g);
    }

    /* 9. UEFI/PABL-FB image rejected as trailing kernel */
    {
        char fpath[600];
        snprintf(fpath, sizeof(fpath), "%s/front.img", env.dir);
        CHECK(write_file(fpath, front, front_len) == 0);
        int ifd = open(fpath, O_RDONLY);
        pabl_ak3_plan_t plan;
        char perr[256] = {0};
        int rc = pabl_ak3_plan_trailing_fd(ifd, front_len, &plan, perr, sizeof(perr));
        CHECK(rc != 0);
        CHECK(strstr(perr, "UEFI/PABL-FB image detected") != NULL);
        close(ifd);
    }

    /* 10. capacity overflow rejected */
    {
        synth_env_t senv;
        memset(&senv, 0, sizeof(senv));
        snprintf(senv.dir, sizeof(senv.dir), "%s/small", base);
        mkdir(senv.dir, 0700);
        snprintf(senv.part, sizeof(senv.part), "%s/partition.img", senv.dir);
        snprintf(senv.stock, sizeof(senv.stock), "%s/stock_boot.img", senv.dir);
        snprintf(senv.front, sizeof(senv.front), "%s/front.bin", senv.dir);
        const uint64_t SMALL_PART = 9ULL * 1024ULL * 1024ULL;
        CHECK(setup_partition(&senv, SMALL_PART, front, front_len, stock, STOCK_SZ, NULL) == 0);
        /* Build an AVB-wrapped image whose compacted payload exceeds 1 MiB trailing capacity. */
        size_t big_sz = 0x210000;
        uint8_t *big = calloc(1, big_sz);
        uint32_t klen = 0x200000 - 4096; /* pure_end = 0x200000 */
        build_boot_v4_avb(big, big_sz, klen, 0x66, 0x200000, vb, VB_SZ);
        char big_path[600];
        snprintf(big_path, sizeof(big_path), "%s/big.img", senv.dir);
        CHECK(write_file(big_path, big, big_sz) == 0);
        int pfd = open(senv.part, O_RDWR);
        int ifd = open(big_path, O_RDONLY);
        uint8_t sha[32];
        uint64_t stored = 0;
        int w1 = 0, w2 = 0;
        char e2[256] = {0};
        int rc = pabl_ak3_flash_boot_fd(pfd, ifd, big_sz, NULL, sha, &stored, &w1, &w2, e2, sizeof(e2));
        CHECK(rc != 0);
        CHECK(strstr(e2, "exceeds trailing capacity") != NULL);
        /* front untouched */
        uint8_t before[32], after[32];
        CHECK(hash_region_file(senv.part, 0, PABL_BOOT_META_OFFSET, before) == 0);
        close(ifd);
        close(pfd);
        CHECK(hash_region_file(senv.part, 0, PABL_BOOT_META_OFFSET, after) == 0);
        CHECK(memcmp(before, after, 32) == 0);
        free(big);
    }

    /* 11. slot without PABL-FB front rejected for dump and flash */
    {
        char raw[600];
        snprintf(raw, sizeof(raw), "%s/not_pabl.img", env.dir);
        int fd = open(raw, O_RDWR | O_CREAT | O_TRUNC, 0600);
        CHECK(fd >= 0 && ftruncate(fd, 96LL * 1024 * 1024) == 0);
        uint8_t sha[32];
        char e2[256] = {0};
        int rc = pabl_ak3_dump_boot_fd(fd, -1, sha, NULL, NULL, e2, sizeof(e2));
        CHECK(rc != 0);
        close(fd);
        int pfd = open(raw, O_RDWR);
        int ifd = open(repacked_path, O_RDONLY);
        uint64_t stored = 0;
        int w1 = 0, w2 = 0;
        rc = pabl_ak3_flash_boot_fd(pfd, ifd, REPACK_SZ, NULL, sha, &stored, &w1, &w2, e2, sizeof(e2));
        CHECK(rc != 0);
        close(ifd);
        close(pfd);
    }

    free(front);
    free(vb);
    free(stock);
    free(repacked);
}

/* ---------------- zip extraction tests ---------------- */

static void test_zip_synthetic(const char *base)
{
    /* Build a minimal STORE zip in memory with: a.txt, dir/b.bin, and craft a second one with traversal. */
    const char *contents[] = { "hello ak3\n", "BINARYDATA" };
    const char *names[] = { "a.txt", "dir/b.bin" };
    uint8_t zip[4096] = {0};
    size_t zp = 0;
    uint32_t cds[2][2];
    for (int i = 0; i < 2; i++) {
        uint32_t crc = pabl_crc32_update(0U, contents[i], strlen(contents[i]));
        size_t nlen = strlen(names[i]);
        uint32_t off = (uint32_t)zp;
        memcpy(zip + zp, "\x50\x4b\x03\x04", 4);
        put_le32(zip + zp + 14, crc);
        put_le32(zip + zp + 18, (uint32_t)strlen(contents[i]));
        put_le32(zip + zp + 22, (uint32_t)strlen(contents[i]));
        zip[zp + 26] = (uint8_t)nlen; zip[zp + 27] = 0;
        zip[zp + 28] = 0; zip[zp + 29] = 0;
        memcpy(zip + zp + 30, names[i], nlen);
        memcpy(zip + zp + 30 + nlen, contents[i], strlen(contents[i]));
        zp += 30 + nlen + strlen(contents[i]);
        cds[i][0] = (uint32_t)(30 + nlen);
        cds[i][1] = off;
    }
    uint32_t cd_start = (uint32_t)zp;
    for (int i = 0; i < 2; i++) {
        uint32_t crc = pabl_crc32_update(0U, contents[i], strlen(contents[i]));
        size_t nlen = strlen(names[i]);
        memcpy(zip + zp, "\x50\x4b\x01\x02", 4);
        put_le32(zip + zp + 16, crc);
        put_le32(zip + zp + 20, (uint32_t)strlen(contents[i]));
        put_le32(zip + zp + 24, (uint32_t)strlen(contents[i]));
        zip[zp + 28] = (uint8_t)nlen; zip[zp + 29] = 0;
        /* external attrs: regular file 0755 */
        put_le32(zip + zp + 38, 0755U << 16);
        put_le32(zip + zp + 42, cds[i][1]);
        memcpy(zip + zp + 46, names[i], nlen);
        zp += 46 + nlen;
    }
    uint32_t cd_size = (uint32_t)zp - cd_start;
    memcpy(zip + zp, "\x50\x4b\x05\x06", 4);
    zip[zp + 8] = 2; zip[zp + 10] = 2;
    put_le32(zip + zp + 12, cd_size);
    put_le32(zip + zp + 16, cd_start);
    zp += 22;

    char zpath[600], dest[600];
    snprintf(zpath, sizeof(zpath), "%s/t.zip", base);
    snprintf(dest, sizeof(dest), "%s/t_extract", base);
    CHECK(write_file(zpath, zip, zp) == 0);
    char err[256] = {0};
    int rc = pabl_ak3_zip_extract_all(zpath, dest, PABL_AK3_ZIP_MAX_FILE_BYTES,
                                      PABL_AK3_ZIP_MAX_UNCOMP_BYTES, err, sizeof(err));
    CHECK_MSG(rc == 0, "%s", err);
    char p1[700], p2[700];
    snprintf(p1, sizeof(p1), "%s/a.txt", dest);
    snprintf(p2, sizeof(p2), "%s/dir/b.bin", dest);
    size_t l1 = 0, l2 = 0;
    uint8_t *b1 = read_file(p1, &l1);
    uint8_t *b2 = read_file(p2, &l2);
    CHECK(b1 && l1 == strlen("hello ak3\n") && strcmp((char *)b1, "hello ak3\n") == 0);
    CHECK(b2 && l2 == strlen("BINARYDATA") && memcmp(b2, "BINARYDATA", l2) == 0);
    free(b1);
    free(b2);
    int found = 0;
    CHECK(pabl_ak3_zip_find_entry(zpath, "dir/b.bin", &found, err, sizeof(err)) == 0 && found == 1);
    CHECK(pabl_ak3_zip_find_entry(zpath, "nope", &found, err, sizeof(err)) == 0 && found == 0);

    /* traversal zip */
    uint8_t bad[512] = {0};
    size_t bp = 0;
    const char *bn = "../evil.txt";
    memcpy(bad + bp, "\x50\x4b\x03\x04", 4);
    bad[bp + 26] = (uint8_t)strlen(bn); bad[bp + 27] = 0;
    memcpy(bad + bp + 30, bn, strlen(bn));
    bp += 30 + strlen(bn);
    uint32_t bcd_start = (uint32_t)bp;
    memcpy(bad + bp, "\x50\x4b\x01\x02", 4);
    bad[bp + 28] = (uint8_t)strlen(bn); bad[bp + 29] = 0;
    put_le32(bad + bp + 42, 0);
    memcpy(bad + bp + 46, bn, strlen(bn));
    bp += 46 + strlen(bn);
    memcpy(bad + bp, "\x50\x4b\x05\x06", 4);
    bad[bp + 8] = 1; bad[bp + 10] = 1;
    put_le32(bad + bp + 12, (uint32_t)bp - bcd_start);
    put_le32(bad + bp + 16, bcd_start);
    bp += 22;
    char bpath[600];
    snprintf(bpath, sizeof(bpath), "%s/bad.zip", base);
    CHECK(write_file(bpath, bad, bp) == 0);
    char edest[600];
    snprintf(edest, sizeof(edest), "%s/bad_extract", base);
    err[0] = '\0';
    rc = pabl_ak3_zip_extract_all(bpath, edest, PABL_AK3_ZIP_MAX_FILE_BYTES,
                                  PABL_AK3_ZIP_MAX_UNCOMP_BYTES, err, sizeof(err));
    CHECK(rc != 0);
    CHECK(strstr(err, "unsafe path") != NULL);
}

static void test_update_binary_patch(const char *base)
{
    char ub[600], wrap[600], out[700];
    snprintf(ub, sizeof(ub), "%s/update-binary", base);
    snprintf(wrap, sizeof(wrap), "%s/mkbootfs", base);
    snprintf(out, sizeof(out), "%s/update-binary.patched", base);
    const char *orig =
        "#!/sbin/sh\n"
        "setup_bb() {\n"
        "  bb=$AKHOME/tools/busybox;\n"
        "  $bb chmod -R 755 tools bin;\n"
        "  $bb --install -s bin;\n"
        "}\n";
    CHECK(write_file(ub, orig, strlen(orig)) == 0);
    CHECK(write_file(out, orig, strlen(orig)) == 0);
    char err[256] = {0};
    int rc = pabl_ak3_patch_update_binary_mkbootfs(out, wrap, err, sizeof(err));
    CHECK_MSG(rc == 0, "%s", err);
    size_t len = 0;
    uint8_t *txt = read_file(out, &len);
    CHECK(txt != NULL);
    if (txt) {
        char *s = strstr((char *)txt, "$bb chmod -R 755 tools bin;");
        CHECK(s != NULL);
        char *cp = strstr((char *)txt, "cp -f '");
        CHECK(cp != NULL && s != NULL && cp < s);
        CHECK(strstr((char *)txt, "\"$AKHOME/tools/mkbootfs\";") != NULL);
        free(txt);
    }
    /* anchor missing -> returns 1, file untouched */
    char noanchor[700];
    snprintf(noanchor, sizeof(noanchor), "%s/update-binary.noanchor", base);
    const char *plain = "#!/sbin/sh\necho hi\n";
    CHECK(write_file(noanchor, plain, strlen(plain)) == 0);
    err[0] = '\0';
    rc = pabl_ak3_patch_update_binary_mkbootfs(noanchor, wrap, err, sizeof(err));
    CHECK(rc == 1);
    size_t l2 = 0;
    uint8_t *t2 = read_file(noanchor, &l2);
    CHECK(t2 && l2 == strlen(plain) && memcmp(t2, plain, l2) == 0);
    free(t2);
}

/* ---------------- real fixture tests (optional) ---------------- */

static void test_real_fixtures(const char *fixture_dir, const char *zip_path)
{
    char stock_path[700], pabl_path[700];
    snprintf(stock_path, sizeof(stock_path), "%s/原厂boot.img", fixture_dir);
    snprintf(pabl_path, sizeof(pabl_path), "%s/含pabl_fb的boot.img", fixture_dir);
    if (access(stock_path, R_OK) != 0 || access(pabl_path, R_OK) != 0) {
        printf("SKIP real boot fixtures (not found under %s)\n", fixture_dir);
        return;
    }
    printf("Running real boot fixture tests (%s)...\n", fixture_dir);

    char td[600];
    snprintf(td, sizeof(td), "/tmp/pabl_ak3_real_%d", (int)getpid());
    mkdir(td, 0700);
    char dump_path[700], copy_path[700];
    snprintf(dump_path, sizeof(dump_path), "%s/dump.img", td);
    snprintf(copy_path, sizeof(copy_path), "%s/part_copy.img", td);

    char err[512] = {0};
    /* 1. dump real pabl boot == stock boot */
    {
        int pfd = open(pabl_path, O_RDONLY);
        int ofd = open(dump_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        uint8_t sha[32];
        uint64_t isz = 0;
        pabl_ak3_plan_t info;
        int rc = pabl_ak3_dump_boot_fd(pfd, ofd, sha, &isz, &info, err, sizeof(err));
        CHECK_MSG(rc == 0, "%s", err);
        close(ofd);
        close(pfd);
        CHECK(isz == 96ULL * 1024ULL * 1024ULL);
        CHECK(files_equal(dump_path, stock_path));
    }

    /* 2. simulate magiskboot repack with the LunarKernel Image (if zip available) */
    if (zip_path && access(zip_path, R_OK) == 0) {
        char exdir[700];
        snprintf(exdir, sizeof(exdir), "%s/zipx", td);
        err[0] = '\0';
        int rc = pabl_ak3_zip_extract_all(zip_path, exdir, PABL_AK3_ZIP_MAX_FILE_BYTES,
                                          PABL_AK3_ZIP_MAX_UNCOMP_BYTES, err, sizeof(err));
        CHECK_MSG(rc == 0, "%s", err);
        char image_path[800], ub_path[800];
        snprintf(image_path, sizeof(image_path), "%s/Image", exdir);
        snprintf(ub_path, sizeof(ub_path), "%s/META-INF/com/google/android/update-binary", exdir);
        struct stat ist, ust;
        CHECK(stat(image_path, &ist) == 0 && ist.st_size > 1024 * 1024);
        CHECK(stat(ub_path, &ust) == 0 && ust.st_size > 1024);

        size_t stock_sz = 0;
        uint8_t *stock = read_file(stock_path, &stock_sz);
        CHECK(stock != NULL && stock_sz == 96ULL * 1024ULL * 1024ULL);
        if (stock) {
            uint64_t vb_off_old = get_be64(stock + stock_sz - 64 + 20);
            uint64_t vb_sz = get_be64(stock + stock_sz - 64 + 28);
            CHECK(vb_sz >= 256 && vb_sz <= 0x100000);
            uint32_t ksz = (uint32_t)ist.st_size;
            uint64_t pure_end = 4096ULL + ((uint64_t)ksz + 4095ULL) / 4096ULL * 4096ULL;
            uint64_t new_vb_off = (pure_end + 4095ULL) / 4096ULL * 4096ULL;
            uint64_t new_orig = pure_end;
            CHECK(new_vb_off + vb_sz + 64 <= stock_sz);

            uint8_t *repacked = calloc(1, stock_sz);
            /* copy header from stock, update kernel_size */
            memcpy(repacked, stock, 4096);
            put_le32(repacked + 8, ksz);
            /* copy new kernel Image */
            int ifd = open(image_path, O_RDONLY);
            CHECK(ifd >= 0);
            uint64_t kdone = 0;
            while (ifd >= 0 && kdone < ksz) {
                ssize_t n = read(ifd, repacked + 4096 + kdone, ksz - kdone);
                if (n <= 0) break;
                kdone += (uint64_t)n;
            }
            if (ifd >= 0) close(ifd);
            CHECK(kdone == ksz);
            /* copy OEM vbmeta block unchanged */
            memcpy(repacked + new_vb_off, stock + vb_off_old, (size_t)vb_sz);
            /* footer */
            uint8_t *ftr = repacked + stock_sz - 64;
            memcpy(ftr, "AVBf", 4);
            put_be32(ftr + 4, 1U);
            put_be64(ftr + 12, new_orig);
            put_be64(ftr + 20, new_vb_off);
            put_be64(ftr + 28, vb_sz);

            char repacked_path[700];
            snprintf(repacked_path, sizeof(repacked_path), "%s/repacked_real.img", td);
            CHECK(write_file(repacked_path, repacked, stock_sz) == 0);
            free(repacked);

            /* plan check */
            {
                int rfd = open(repacked_path, O_RDONLY);
                pabl_ak3_plan_t plan;
                err[0] = '\0';
                rc = pabl_ak3_plan_trailing_fd(rfd, stock_sz, &plan, err, sizeof(err));
                CHECK_MSG(rc == 0, "%s", err);
                CHECK(plan.flags == 0x0E && plan.has_compact_avb && plan.has_pubkey);
                CHECK(plan.orig_image_size == new_orig);
                CHECK(plan.orig_vbmeta_offset == new_vb_off);
                CHECK(plan.vbmeta_size == vb_sz);
                CHECK(plan.stored_size == new_orig + vb_sz + 64);
                close(rfd);
            }

            /* flash into copy of real pabl boot */
            size_t pn = 0;
            uint8_t *porig = read_file(pabl_path, &pn);
            CHECK(porig != NULL && pn == stock_sz && write_file(copy_path, porig, pn) == 0);
            free(porig);
            uint8_t front_sha_before[32], front_sha_after[32];
            CHECK(hash_region_file(copy_path, 0, PABL_BOOT_META_OFFSET, front_sha_before) == 0);

            char bprefix[700];
            snprintf(bprefix, sizeof(bprefix), "%s/backup/boot_a", td);
            {
                char bdir[700];
                snprintf(bdir, sizeof(bdir), "%s/backup", td);
                mkdir(bdir, 0700);
            }
            {
                int pfd = open(copy_path, O_RDWR);
                int rfd = open(repacked_path, O_RDONLY);
                uint8_t sha[32];
                uint64_t stored = 0;
                int w1 = 0, w2 = 0;
                err[0] = '\0';
                rc = pabl_ak3_flash_boot_fd(pfd, rfd, stock_sz, bprefix, sha, &stored, &w1, &w2,
                                            err, sizeof(err));
                CHECK_MSG(rc == 0, "%s", err);
                CHECK(stored == new_orig + vb_sz + 64);
                CHECK(w1 == 0 && w2 == 0);
                close(rfd);
                close(pfd);
            }
            CHECK(hash_region_file(copy_path, 0, PABL_BOOT_META_OFFSET, front_sha_after) == 0);
            CHECK(memcmp(front_sha_before, front_sha_after, 32) == 0);

            /* dump the flashed copy equals the repacked image */
            char dump2[700];
            snprintf(dump2, sizeof(dump2), "%s/dump2.img", td);
            {
                int pfd = open(copy_path, O_RDONLY);
                int ofd = open(dump2, O_WRONLY | O_CREAT | O_TRUNC, 0600);
                uint8_t sha[32];
                uint64_t isz = 0;
                err[0] = '\0';
                rc = pabl_ak3_dump_boot_fd(pfd, ofd, sha, &isz, NULL, err, sizeof(err));
                CHECK_MSG(rc == 0, "%s", err);
                CHECK(isz == stock_sz);
                close(ofd);
                close(pfd);
                CHECK(files_equal(dump2, repacked_path));
            }
            /* backup contains old real payload: 36825472 bytes */
            {
                char bip[800];
                snprintf(bip, sizeof(bip), "%s.img", bprefix);
                struct stat st;
                CHECK(stat(bip, &st) == 0 && st.st_size == 36825472);
            }
        }
        free(stock);
    } else {
        printf("SKIP real zip fixture (%s)\n", zip_path ? zip_path : "(none)");
    }
    (void)err;
}

int main(int argc, char **argv)
{
    const char *base = (argc > 1) ? argv[1] : "/tmp/pabl_ak3_test";
    char cmdbuf[700];
    snprintf(cmdbuf, sizeof(cmdbuf), "rm -rf '%s'", base);
    (void)system(cmdbuf);
    mkdir(base, 0700);

    test_synthetic(base);
    test_zip_synthetic(base);
    test_update_binary_patch(base);

    const char *fixture_dir = "/mnt/d/Claude/内核";
    const char *zip_path = "/mnt/d/Claude/内核/LunarKernel6.6-V2.3.3.zip";
    if (argc > 2) fixture_dir = argv[2];
    if (argc > 3) zip_path = argv[3];
    test_real_fixtures(fixture_dir, zip_path);

    if (g_fails == 0) {
        printf("ALL AK3 TRAILING TESTS PASSED\n");
        return 0;
    }
    fprintf(stderr, "AK3 TRAILING TESTS FAILED: %d\n", g_fails);
    return 1;
}
