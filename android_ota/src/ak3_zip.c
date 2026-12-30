#define _GNU_SOURCE
#include "ak3_zip.h"
#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <zlib.h>

typedef struct {
    char     name[512];
    uint16_t method;
    uint32_t crc32;
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint32_t external_attr;
    uint32_t local_hdr_off;
    int      is_dir;
} ak3_zip_ent_t;

static uint16_t z_rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t z_rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int z_is_safe_relpath(const char *name)
{
    if (!name || !name[0]) return 0;
    if (name[0] == '/' || name[0] == '\\') return 0;
    if (strchr(name, '\\') != NULL) return 0;
    const char *p = name;
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t seg_len = slash ? (size_t)(slash - p) : strlen(p);
        if (seg_len == 2 && p[0] == '.' && p[1] == '.') return 0;
        if (seg_len == 0 && slash && slash[1] != '\0') return 0;
        if (!slash) break;
        p = slash + 1;
    }
    return 1;
}

static int z_mkdir_p(const char *path, mode_t mode)
{
    char tmp[1024];
    if (!path || strlen(path) >= sizeof(tmp)) return -1;
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    while (len > 1 && tmp[len - 1] == '/') tmp[--len] = '\0';
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
    return 0;
}

static uint8_t *z_read_whole_file(const char *path, uint64_t max_bytes, size_t *out_len,
                                  char *err, size_t err_sz)
{
    *out_len = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        snprintf(err, err_sz, "open %s failed: %s", path, strerror(errno));
        return NULL;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        close(fd);
        snprintf(err, err_sz, "%s is not a valid regular file", path);
        return NULL;
    }
    if ((uint64_t)st.st_size > max_bytes) {
        close(fd);
        snprintf(err, err_sz, "%s too large (%lld B > %llu B)", path, (long long)st.st_size,
                 (unsigned long long)max_bytes);
        return NULL;
    }
    size_t sz = (size_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) {
        close(fd);
        snprintf(err, err_sz, "out of memory reading %s", path);
        return NULL;
    }
    size_t done = 0;
    while (done < sz) {
        ssize_t n = read(fd, buf + done, sz - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            free(buf);
            close(fd);
            snprintf(err, err_sz, "read %s failed: %s", path, strerror(errno));
            return NULL;
        }
        if (n == 0) break;
        done += (size_t)n;
    }
    close(fd);
    if (done != sz) {
        free(buf);
        snprintf(err, err_sz, "short read on %s", path);
        return NULL;
    }
    *out_len = sz;
    return buf;
}

static int z_parse_central_dir(const uint8_t *buf, size_t sz, ak3_zip_ent_t *ents,
                               size_t max_ents, size_t *out_cnt, char *err, size_t err_sz)
{
    *out_cnt = 0;
    if (sz < 22U) {
        snprintf(err, err_sz, "file is too small to be a valid ZIP archive");
        return -1;
    }
    size_t scan_min = (sz > 65557U) ? (sz - 65557U) : 0U;
    ssize_t eocd_off = -1;
    for (ssize_t pos = (ssize_t)sz - 22; pos >= (ssize_t)scan_min; pos--) {
        if (z_rd_le32(buf + pos) == 0x06054b50U) {
            uint16_t cmt_len = z_rd_le16(buf + pos + 20);
            if ((size_t)pos + 22U + (size_t)cmt_len == sz) {
                eocd_off = pos;
                break;
            }
        }
    }
    if (eocd_off < 0) {
        snprintf(err, err_sz, "ZIP end-of-central-directory record not found");
        return -1;
    }
    uint16_t disk_no = z_rd_le16(buf + eocd_off + 4);
    uint16_t cd_disk = z_rd_le16(buf + eocd_off + 6);
    uint16_t total_ents = z_rd_le16(buf + eocd_off + 10);
    uint32_t cd_size = z_rd_le32(buf + eocd_off + 12);
    uint32_t cd_off = z_rd_le32(buf + eocd_off + 16);
    if (disk_no != 0 || cd_disk != 0) {
        snprintf(err, err_sz, "multi-disk ZIP archives are not supported");
        return -1;
    }
    if (total_ents == 0 || total_ents > max_ents) {
        snprintf(err, err_sz, "ZIP entry count (%u) invalid or exceeds limit (%zu)",
                 (unsigned)total_ents, max_ents);
        return -1;
    }
    if ((uint64_t)cd_off + (uint64_t)cd_size > (uint64_t)sz) {
        snprintf(err, err_sz, "ZIP central directory out of bounds");
        return -1;
    }
    size_t pos = cd_off;
    size_t cd_end = (size_t)cd_off + (size_t)cd_size;
    for (uint16_t i = 0; i < total_ents; i++) {
        if (pos + 46U > cd_end || z_rd_le32(buf + pos) != 0x02014b50U) {
            snprintf(err, err_sz, "corrupt ZIP central directory entry #%u", (unsigned)i);
            return -1;
        }
        uint16_t flags = z_rd_le16(buf + pos + 8);
        uint16_t method = z_rd_le16(buf + pos + 10);
        uint32_t crc = z_rd_le32(buf + pos + 16);
        uint32_t csz = z_rd_le32(buf + pos + 20);
        uint32_t usz = z_rd_le32(buf + pos + 24);
        uint16_t nlen = z_rd_le16(buf + pos + 28);
        uint16_t elen = z_rd_le16(buf + pos + 30);
        uint16_t clen = z_rd_le16(buf + pos + 32);
        uint32_t ext_attr = z_rd_le32(buf + pos + 38);
        uint32_t lhdr_off = z_rd_le32(buf + pos + 42);

        if (pos + 46U + nlen + elen + clen > cd_end) {
            snprintf(err, err_sz, "truncated ZIP entry #%u metadata", (unsigned)i);
            return -1;
        }
        if (flags & 0x0001U) {
            snprintf(err, err_sz, "encrypted ZIP entries are not supported");
            return -1;
        }
        if (method != 0 && method != 8) {
            snprintf(err, err_sz, "unsupported ZIP compression method %u", method);
            return -1;
        }
        if (nlen == 0 || nlen >= sizeof(ents[0].name)) {
            snprintf(err, err_sz, "ZIP entry filename length invalid (%u)", (unsigned)nlen);
            return -1;
        }
        uint32_t unix_mode = (ext_attr >> 16) & 0xFFFFU;
        if ((unix_mode & S_IFMT) == S_IFLNK) {
            snprintf(err, err_sz, "ZIP archive contains forbidden symlink entry");
            return -1;
        }
        if (csz == 0xFFFFFFFFU || usz == 0xFFFFFFFFU) {
            snprintf(err, err_sz, "ZIP64 entries are not supported");
            return -1;
        }
        char name[512];
        memcpy(name, buf + pos + 46U, nlen);
        name[nlen] = '\0';
        pos += 46U + nlen + elen + clen;
        if (strncmp(name, "__MACOSX/", 9) == 0) continue;
        if (!z_is_safe_relpath(name)) {
            snprintf(err, err_sz, "unsafe path in ZIP archive: '%s'", name);
            return -1;
        }
        ak3_zip_ent_t *e = &ents[*out_cnt];
        memset(e, 0, sizeof(*e));
        snprintf(e->name, sizeof(e->name), "%s", name);
        e->method = method;
        e->crc32 = crc;
        e->comp_size = csz;
        e->uncomp_size = usz;
        e->external_attr = ext_attr;
        e->local_hdr_off = lhdr_off;
        e->is_dir = (name[nlen - 1] == '/') ? 1 : 0;
        (*out_cnt)++;
    }
    if (*out_cnt == 0) {
        snprintf(err, err_sz, "ZIP archive contains no usable entries");
        return -1;
    }
    return 0;
}

static int z_extract_entry(const uint8_t *zip_buf, size_t zip_sz, const ak3_zip_ent_t *e,
                           const char *dest_path, char *err, size_t err_sz)
{
    if ((uint64_t)e->local_hdr_off + 30U > (uint64_t)zip_sz ||
        z_rd_le32(zip_buf + e->local_hdr_off) != 0x04034b50U) {
        snprintf(err, err_sz, "corrupt local header for '%s'", e->name);
        return -1;
    }
    uint16_t lnlen = z_rd_le16(zip_buf + e->local_hdr_off + 26);
    uint16_t lelen = z_rd_le16(zip_buf + e->local_hdr_off + 28);
    uint64_t data_off = (uint64_t)e->local_hdr_off + 30U + lnlen + lelen;
    if (data_off + (uint64_t)e->comp_size > (uint64_t)zip_sz) {
        snprintf(err, err_sz, "truncated compressed payload for '%s'", e->name);
        return -1;
    }

    uint8_t *out = (uint8_t *)malloc((size_t)e->uncomp_size + 1U);
    if (!out) {
        snprintf(err, err_sz, "out of memory extracting '%s'", e->name);
        return -1;
    }
    const uint8_t *comp_ptr = zip_buf + data_off;
    if (e->method == 0) {
        if (e->comp_size != e->uncomp_size) {
            free(out);
            snprintf(err, err_sz, "STORE size mismatch for '%s'", e->name);
            return -1;
        }
        if (e->uncomp_size > 0) memcpy(out, comp_ptr, e->uncomp_size);
    } else {
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
            free(out);
            snprintf(err, err_sz, "inflateInit2 failed for '%s'", e->name);
            return -1;
        }
        zs.next_in = (Bytef *)(uintptr_t)comp_ptr;
        zs.avail_in = e->comp_size;
        zs.next_out = (Bytef *)out;
        zs.avail_out = e->uncomp_size;
        int zrc = inflate(&zs, Z_FINISH);
        size_t produced = zs.total_out;
        inflateEnd(&zs);
        if ((zrc != Z_STREAM_END && !(e->uncomp_size == 0 && zrc == Z_OK)) ||
            produced != (size_t)e->uncomp_size) {
            free(out);
            snprintf(err, err_sz, "DEFLATE decompression failed for '%s' (zrc=%d)", e->name, zrc);
            return -1;
        }
    }
    uint32_t actual_crc = pabl_crc32_update(0U, out, e->uncomp_size);
    if (actual_crc != e->crc32) {
        free(out);
        snprintf(err, err_sz, "CRC32 mismatch on '%s' (got 0x%08x expected 0x%08x)",
                 e->name, actual_crc, e->crc32);
        return -1;
    }

    mode_t mode = (mode_t)((e->external_attr >> 16) & 0777U);
    if (mode == 0) mode = 0644;
    mode |= 0600; /* owner read/write always present */

    int fd = open(dest_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        free(out);
        snprintf(err, err_sz, "create %s failed: %s", dest_path, strerror(errno));
        return -1;
    }
    size_t done = 0;
    int rc = 0;
    while (done < e->uncomp_size) {
        ssize_t n = write(fd, out + done, e->uncomp_size - done);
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
    if (rc == 0 && fchmod(fd, mode) != 0) rc = -1;
    if (rc == 0 && fsync(fd) != 0) rc = -1;
    close(fd);
    free(out);
    if (rc != 0) {
        snprintf(err, err_sz, "write %s failed: %s", dest_path, strerror(errno));
        return -1;
    }
    return 0;
}

int pabl_ak3_zip_extract_all(const char *zip_path, const char *dest_dir,
                             uint64_t max_zip_bytes, uint64_t max_uncomp_bytes,
                             char *err, size_t err_sz)
{
    size_t zip_sz = 0;
    uint8_t *zip = z_read_whole_file(zip_path, max_zip_bytes, &zip_sz, err, err_sz);
    if (!zip) return -1;

    ak3_zip_ent_t *ents = (ak3_zip_ent_t *)calloc(PABL_AK3_ZIP_MAX_ENTRIES, sizeof(ak3_zip_ent_t));
    if (!ents) {
        free(zip);
        snprintf(err, err_sz, "out of memory allocating zip entry table");
        return -1;
    }
    size_t cnt = 0;
    int rc = z_parse_central_dir(zip, zip_sz, ents, PABL_AK3_ZIP_MAX_ENTRIES, &cnt, err, err_sz);
    if (rc != 0) {
        free(ents);
        free(zip);
        return -1;
    }

    uint64_t total_uncomp = 0;
    for (size_t i = 0; i < cnt; i++) {
        total_uncomp += ents[i].uncomp_size;
        if (total_uncomp > max_uncomp_bytes) {
            snprintf(err, err_sz, "ZIP uncompressed size exceeds limit (%llu B)",
                     (unsigned long long)max_uncomp_bytes);
            free(ents);
            free(zip);
            return -1;
        }
    }

    if (z_mkdir_p(dest_dir, 0755) != 0) {
        snprintf(err, err_sz, "mkdir %s failed: %s", dest_dir, strerror(errno));
        free(ents);
        free(zip);
        return -1;
    }

    for (size_t i = 0; i < cnt && rc == 0; i++) {
        char dest_path[1024];
        if (strlen(dest_dir) + strlen(ents[i].name) + 2U >= sizeof(dest_path)) {
            snprintf(err, err_sz, "ZIP entry path too long: '%s'", ents[i].name);
            rc = -1;
            break;
        }
        snprintf(dest_path, sizeof(dest_path), "%s/%s", dest_dir, ents[i].name);
        if (ents[i].is_dir) {
            if (z_mkdir_p(dest_path, 0755) != 0) {
                snprintf(err, err_sz, "mkdir %s failed: %s", dest_path, strerror(errno));
                rc = -1;
            }
            continue;
        }
        /* create parent dirs */
        char parent[1024];
        snprintf(parent, sizeof(parent), "%s", dest_path);
        char *slash = strrchr(parent, '/');
        if (slash) {
            *slash = '\0';
            if (z_mkdir_p(parent, 0755) != 0) {
                snprintf(err, err_sz, "mkdir %s failed: %s", parent, strerror(errno));
                rc = -1;
                break;
            }
        }
        rc = z_extract_entry(zip, zip_sz, &ents[i], dest_path, err, err_sz);
    }

    free(ents);
    free(zip);
    return rc;
}

int pabl_ak3_zip_find_entry(const char *zip_path, const char *entry_name,
                            int *out_found, char *err, size_t err_sz)
{
    if (out_found) *out_found = 0;
    size_t zip_sz = 0;
    uint8_t *zip = z_read_whole_file(zip_path, PABL_AK3_ZIP_MAX_FILE_BYTES, &zip_sz, err, err_sz);
    if (!zip) return -1;
    ak3_zip_ent_t *ents = (ak3_zip_ent_t *)calloc(PABL_AK3_ZIP_MAX_ENTRIES, sizeof(ak3_zip_ent_t));
    if (!ents) {
        free(zip);
        snprintf(err, err_sz, "out of memory allocating zip entry table");
        return -1;
    }
    size_t cnt = 0;
    int rc = z_parse_central_dir(zip, zip_sz, ents, PABL_AK3_ZIP_MAX_ENTRIES, &cnt, err, err_sz);
    if (rc == 0 && entry_name) {
        for (size_t i = 0; i < cnt; i++) {
            if (!ents[i].is_dir && strcmp(ents[i].name, entry_name) == 0) {
                if (out_found) *out_found = 1;
                break;
            }
        }
    }
    free(ents);
    free(zip);
    return rc;
}

int pabl_ak3_patch_update_binary_mkbootfs(const char *update_binary_path,
                                          const char *mkbootfs_wrapper_path,
                                          char *err, size_t err_sz)
{
    static const char k_anchor[] = "chmod -R 755 tools bin;";
    size_t len = 0;
    uint8_t *raw = z_read_whole_file(update_binary_path, 1024ULL * 1024ULL, &len, err, err_sz);
    if (!raw) return -1;

    /* Inject: cp -f '<wrapper>' "$AKHOME/tools/mkbootfs"; */
    char inj[1200];
    int in = snprintf(inj, sizeof(inj), "cp -f '");
    size_t wp = 0;
    for (const char *p = mkbootfs_wrapper_path ? mkbootfs_wrapper_path : ""; *p && in < (int)sizeof(inj) - 64; p++) {
        if (*p == '\'') {
            inj[in++] = '\'';
            inj[in++] = '"';
            inj[in++] = '\'';
            inj[in++] = '"';
            inj[in++] = '\'';
        } else {
            inj[in++] = *p;
        }
        wp++;
    }
    (void)wp;
    in += snprintf(inj + in, sizeof(inj) - (size_t)in, "' \"$AKHOME/tools/mkbootfs\";\n");

    char *text = (char *)malloc(len + 2U);
    if (!text) {
        free(raw);
        snprintf(err, err_sz, "oom patching update-binary");
        return -1;
    }
    memcpy(text, raw, len);
    text[len] = '\0';
    free(raw);

    size_t out_cap = len + (size_t)in + 16U;
    char *out = (char *)malloc(out_cap);
    if (!out) {
        free(text);
        snprintf(err, err_sz, "oom patching update-binary");
        return -1;
    }
    size_t out_len = 0;
    int patched = 0;
    char *p = text;
    while (*p) {
        char *nl = strchr(p, '\n');
        size_t llen = nl ? (size_t)(nl - p) + 1U : strlen(p);
        /* strip trailing \r for anchor matching */
        size_t clen = llen;
        while (clen > 0 && (p[clen - 1] == '\n' || p[clen - 1] == '\r')) clen--;
        if (!patched && clen >= strlen(k_anchor) &&
            memmem(p, clen, k_anchor, strlen(k_anchor)) != NULL) {
            memcpy(out + out_len, inj, (size_t)in);
            out_len += (size_t)in;
            patched = 1;
        }
        if (out_len + llen + 1U > out_cap) break;
        memcpy(out + out_len, p, llen);
        out_len += llen;
        p += llen;
    }
    free(text);
    if (!patched) {
        free(out);
        snprintf(err, err_sz, "update-binary mkbootfs anchor not found");
        return 1;
    }

    int fd = open(update_binary_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755);
    if (fd < 0) {
        free(out);
        snprintf(err, err_sz, "open %s for patch failed: %s", update_binary_path, strerror(errno));
        return -1;
    }
    size_t done = 0;
    int rc = 0;
    while (done < out_len) {
        ssize_t n = write(fd, out + done, out_len - done);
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
    (void)fchmod(fd, 0755);
    if (rc == 0) (void)fsync(fd);
    close(fd);
    free(out);
    if (rc != 0) {
        snprintf(err, err_sz, "write patched update-binary failed: %s", strerror(errno));
        return -1;
    }
    return 0;
}
