#define _GNU_SOURCE
#include "arb_scan.h"
#include "pabld_util.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * Qualcomm MBN v7/v8 ELF Anti-Rollback (ARB) scanner.
 *
 * Design notes:
 * - Structured-first: locates Qualcomm's HASH program segment using the
 *   standard MI_PBT_HASH_SEGMENT flag ((p_flags & 0x07000000) == 0x02000000),
 *   supporting ELF32, ELF64, and multi-ELF containers (such as SM8475/SM8750
 *   xbl/xbl_s where an outer RISC-V wrapper embeds signed sub-ELFs).
 * - Validates full MBN v7 (and v8-compatible) header size invariants before
 *   reading both QTI and OEM metadata anti_rollback_version fields and
 *   common_metadata sw_id.
 * - Keeps a tightly bounded heuristic fallback (inspired by syedinsaf's
 *   arbscan/otaripper) only when no MI_PBT_HASH_SEGMENT flag is present.
 * - Unsupported formats (e.g. legacy MBN v6 or unknown future revisions) are
 *   reported cleanly as unparseable rather than guessing offsets.
 */

#define PABL_ARB_EI_CLASS            4U
#define PABL_ARB_EI_DATA             5U
#define PABL_ARB_ELFCLASS32          1U
#define PABL_ARB_ELFCLASS64          2U
#define PABL_ARB_ELFDATA2LSB         1U

#define PABL_ARB_MI_PBT_SEG_MASK     0x07000000U
#define PABL_ARB_MI_PBT_HASH_SEG     0x02000000U

#define PABL_ARB_MBN_V7_HDR_SIZE     40U
#define PABL_ARB_HASH_READ_LIMIT     0x8000U /* 32 KiB */
#define PABL_ARB_HEUR_SCAN_MAX       0x1000U
#define PABL_ARB_MAX_SEG_SIZE        (20ULL * 1024ULL * 1024ULL)
#define PABL_ARB_MAX_PART_SIZE       (16ULL * 1024ULL * 1024ULL)
#define PABL_ARB_MULTI_ELF_SCAN_CAP  (4ULL * 1024ULL * 1024ULL)
#define PABL_ARB_MAX_PHNUM           128U
#define PABL_ARB_MAX_PHTBL_BYTES     65536U

static const char *const kCoreArbParts[] = {
    "xbl",
    "xbl_config",
    "abl",
    "tz",
    "hyp",
    "uefi",
    "aop",
    "aop_config",
    "shrm",
    "devcfg",
    "cpucp",
    "cpucp_dtb",
    "qupfw",
    "uefisecapp",
    "keymaster",
    "keymint",
    "featenabler",
    "imagefv",
    "xbl_ramdump",
    "pdp",
    "pdp_cdb",
    "soccp_dcd",
    "soccp_debug",
    "multiimgoem"
};

static uint16_t arb_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t arb_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint64_t arb_le64(const uint8_t *p)
{
    return (uint64_t)arb_le32(p) | ((uint64_t)arb_le32(p + 4) << 32);
}

static int arb_sane_ver(uint32_t v)
{
    return v < 1000U;
}

static int arb_sane_idx(uint32_t v)
{
    return v < 128U;
}

static ssize_t arb_pread_full(int fd, void *buf, size_t len, uint64_t offset)
{
    uint8_t *dst = (uint8_t *)buf;
    size_t done = 0;
    while (done < len) {
        ssize_t n = pread(fd, dst + done, len - done, (off_t)(offset + done));
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) break;
        done += (size_t)n;
    }
    return (ssize_t)done;
}

static int arb_add_u64_overflow(uint64_t a, uint64_t b, uint64_t *out)
{
    if (a > UINT64_MAX - b) return 1;
    *out = a + b;
    return 0;
}

static int parse_mbn_v7_at(const uint8_t *seg,
                           size_t seg_len,
                           uint64_t seg_filesz,
                           size_t hdr_off,
                           int strict_hdr0,
                           pabl_arb_entry_t *out_ent,
                           uint32_t *out_seen_unsupported_ver)
{
    if (hdr_off + PABL_ARB_MBN_V7_HDR_SIZE > seg_len) {
        return -1;
    }

    uint32_t f0         = arb_le32(seg + hdr_off + 0U);
    uint32_t ver        = arb_le32(seg + hdr_off + 4U);
    uint32_t common_sz  = arb_le32(seg + hdr_off + 8U);
    uint32_t qti_sz     = arb_le32(seg + hdr_off + 12U);
    uint32_t oem_sz     = arb_le32(seg + hdr_off + 16U);
    uint32_t htbl_sz    = arb_le32(seg + hdr_off + 20U);
    uint32_t qti_sig_sz = arb_le32(seg + hdr_off + 24U);
    uint32_t qti_crt_sz = arb_le32(seg + hdr_off + 28U);
    uint32_t oem_sig_sz = arb_le32(seg + hdr_off + 32U);
    uint32_t oem_crt_sz = arb_le32(seg + hdr_off + 36U);

    if (ver != 7U && ver != 8U) {
        if (strict_hdr0 && ver >= 3U && ver <= 12U && out_seen_unsupported_ver &&
            *out_seen_unsupported_ver == 0U) {
            *out_seen_unsupported_ver = ver;
        }
        return -1;
    }

    if (strict_hdr0 && f0 > 0x1000U) {
        return -1;
    }
    if (!strict_hdr0 && f0 != 0U) {
        return -1;
    }

    if (common_sz < 16U || common_sz > 0x1000U || (common_sz & 3U) != 0U) {
        return -1;
    }
    if (qti_sz > 0x1000U || (qti_sz & 3U) != 0U) {
        return -1;
    }
    if (oem_sz > 0x4000U || (oem_sz & 3U) != 0U) {
        return -1;
    }
    if (htbl_sz == 0U || (htbl_sz & 0x0FU) != 0U) {
        return -1;
    }
    if (qti_sig_sz > 0x4000U || oem_sig_sz > 0x4000U ||
        qti_crt_sz > 0x20000U || oem_crt_sz > 0x20000U) {
        return -1;
    }

    uint64_t md_end = (uint64_t)hdr_off + PABL_ARB_MBN_V7_HDR_SIZE +
                      (uint64_t)common_sz + (uint64_t)qti_sz + (uint64_t)oem_sz;
    if (md_end > (uint64_t)seg_len) {
        return -1;
    }

    uint64_t total_need = md_end + (uint64_t)htbl_sz +
                          (uint64_t)qti_sig_sz + (uint64_t)qti_crt_sz +
                          (uint64_t)oem_sig_sz + (uint64_t)oem_crt_sz;
    if (total_need > seg_filesz) {
        return -1;
    }

    size_t common_off = hdr_off + PABL_ARB_MBN_V7_HDR_SIZE;
    size_t qti_off    = common_off + (size_t)common_sz;
    size_t oem_off    = qti_off + (size_t)qti_sz;

    out_ent->mbn_version = ver;
    out_ent->has_sw_id = 1;
    out_ent->sw_id = arb_le32(seg + common_off + 8U);
    out_ent->secondary_sw_id = arb_le32(seg + common_off + 12U);

    int got_any = 0;
    if (qti_sz >= 12U) {
        uint32_t q_maj = arb_le32(seg + qti_off + 0U);
        uint32_t q_min = arb_le32(seg + qti_off + 4U);
        uint32_t q_arb = arb_le32(seg + qti_off + 8U);
        if (!arb_sane_ver(q_maj) || !arb_sane_ver(q_min) || !arb_sane_idx(q_arb)) {
            return -1;
        }
        out_ent->has_qti_md = 1;
        out_ent->qti_major = q_maj;
        out_ent->qti_minor = q_min;
        out_ent->qti_arb = q_arb;
        got_any = 1;
    }

    if (oem_sz >= 12U) {
        uint32_t o_maj = arb_le32(seg + oem_off + 0U);
        uint32_t o_min = arb_le32(seg + oem_off + 4U);
        uint32_t o_arb = arb_le32(seg + oem_off + 8U);
        if (!arb_sane_ver(o_maj) || !arb_sane_ver(o_min) || !arb_sane_idx(o_arb)) {
            return -1;
        }
        out_ent->has_oem_md = 1;
        out_ent->oem_major = o_maj;
        out_ent->oem_minor = o_min;
        out_ent->oem_arb = o_arb;
        got_any = 1;
    }

    return got_any ? 0 : -1;
}

static int parse_elf_at(int fd,
                        uint64_t file_size,
                        uint64_t elf_off,
                        int allow_heuristic,
                        pabl_arb_image_result_t *res,
                        uint32_t *seen_unsupported_ver)
{
    if (elf_off > file_size || file_size - elf_off < 64ULL) {
        return 0;
    }

    uint8_t ehdr[64];
    if (arb_pread_full(fd, ehdr, sizeof(ehdr), elf_off) != (ssize_t)sizeof(ehdr)) {
        return 0;
    }
    if (ehdr[0] != 0x7FU || ehdr[1] != 'E' || ehdr[2] != 'L' || ehdr[3] != 'F') {
        return 0;
    }

    uint8_t eclass = ehdr[PABL_ARB_EI_CLASS];
    uint8_t edata  = ehdr[PABL_ARB_EI_DATA];
    if ((eclass != PABL_ARB_ELFCLASS32 && eclass != PABL_ARB_ELFCLASS64) ||
        edata != PABL_ARB_ELFDATA2LSB) {
        return 0;
    }

    uint16_t emach = arb_le16(ehdr + 18U);
    uint64_t e_phoff = 0;
    uint16_t e_phentsz = 0;
    uint16_t e_phnum = 0;

    if (eclass == PABL_ARB_ELFCLASS32) {
        e_phoff   = (uint64_t)arb_le32(ehdr + 0x1CU);
        e_phentsz = arb_le16(ehdr + 0x2AU);
        e_phnum   = arb_le16(ehdr + 0x2CU);
        if (e_phentsz < 32U) return 0;
    } else {
        e_phoff   = arb_le64(ehdr + 0x20U);
        e_phentsz = arb_le16(ehdr + 0x36U);
        e_phnum   = arb_le16(ehdr + 0x38U);
        if (e_phentsz < 56U) return 0;
    }

    if (e_phnum == 0U || e_phnum > PABL_ARB_MAX_PHNUM) {
        return 0;
    }
    size_t ph_tbl_sz = (size_t)e_phnum * (size_t)e_phentsz;
    if (ph_tbl_sz == 0U || ph_tbl_sz > PABL_ARB_MAX_PHTBL_BYTES) {
        return 0;
    }

    uint64_t ph_abs_off = 0, ph_abs_end = 0;
    if (arb_add_u64_overflow(elf_off, e_phoff, &ph_abs_off) ||
        arb_add_u64_overflow(ph_abs_off, (uint64_t)ph_tbl_sz, &ph_abs_end) ||
        ph_abs_end > file_size) {
        return 0;
    }

    uint8_t *ph_buf = (uint8_t *)malloc(ph_tbl_sz);
    if (!ph_buf) return 0;
    if (arb_pread_full(fd, ph_buf, ph_tbl_sz, ph_abs_off) != (ssize_t)ph_tbl_sz) {
        free(ph_buf);
        return 0;
    }

    uint8_t *seg_buf = (uint8_t *)malloc(PABL_ARB_HASH_READ_LIMIT);
    if (!seg_buf) {
        free(ph_buf);
        return 0;
    }

    int added = 0;
    int max_pass = allow_heuristic ? 2 : 1;

    for (int pass = 0; pass < max_pass && added == 0; pass++) {
        for (uint16_t i = 0; i < e_phnum; i++) {
            const uint8_t *ph = ph_buf + (size_t)i * (size_t)e_phentsz;
            uint32_t p_flags = 0;
            uint64_t p_offset = 0;
            uint64_t p_filesz = 0;

            if (eclass == PABL_ARB_ELFCLASS32) {
                p_offset = (uint64_t)arb_le32(ph + 4U);
                p_filesz = (uint64_t)arb_le32(ph + 16U);
                p_flags  = arb_le32(ph + 24U);
            } else {
                p_flags  = arb_le32(ph + 4U);
                p_offset = arb_le64(ph + 8U);
                p_filesz = arb_le64(ph + 32U);
            }

            if (p_filesz < PABL_ARB_MBN_V7_HDR_SIZE || p_filesz > PABL_ARB_MAX_SEG_SIZE) {
                continue;
            }

            if (pass == 0) {
                if ((p_flags & PABL_ARB_MI_PBT_SEG_MASK) != PABL_ARB_MI_PBT_HASH_SEG) {
                    continue;
                }
            } else {
                /* Tightened heuristic pass: non-executable segments only */
                if ((p_flags & 0x1U) != 0U) {
                    continue;
                }
            }

            uint64_t seg_abs_off = 0, seg_abs_end = 0;
            if (arb_add_u64_overflow(elf_off, p_offset, &seg_abs_off) ||
                arb_add_u64_overflow(seg_abs_off, p_filesz, &seg_abs_end) ||
                seg_abs_end > file_size) {
                continue;
            }

            /* Deduplicate by absolute hash segment offset */
            int dup = 0;
            for (size_t k = 0; k < res->entry_count; k++) {
                if (res->entries[k].hash_seg_offset == seg_abs_off) {
                    dup = 1;
                    break;
                }
            }
            if (dup) continue;

            size_t to_read = (p_filesz > PABL_ARB_HASH_READ_LIMIT)
                                 ? PABL_ARB_HASH_READ_LIMIT
                                 : (size_t)p_filesz;
            ssize_t got = arb_pread_full(fd, seg_buf, to_read, seg_abs_off);
            if (got < (ssize_t)PABL_ARB_MBN_V7_HDR_SIZE) {
                continue;
            }

            pabl_arb_entry_t ent;
            memset(&ent, 0, sizeof(ent));
            ent.elf_offset = elf_off;
            ent.elf_class = eclass;
            ent.elf_machine = emach;
            ent.hash_seg_offset = seg_abs_off;
            ent.hash_seg_size = p_filesz;
            ent.via_heuristic = (pass == 1) ? 1 : 0;

            int matched = 0;
            if (pass == 0) {
                if (parse_mbn_v7_at(seg_buf, (size_t)got, p_filesz, 0U, 1,
                                    &ent, seen_unsupported_ver) == 0) {
                    matched = 1;
                }
            } else {
                size_t scan_lim = ((size_t)got < PABL_ARB_HEUR_SCAN_MAX)
                                      ? (size_t)got
                                      : PABL_ARB_HEUR_SCAN_MAX;
                for (size_t hoff = 0U; hoff + PABL_ARB_MBN_V7_HDR_SIZE <= scan_lim; hoff += 4U) {
                    memset(&ent.mbn_version, 0,
                           sizeof(ent) - offsetof(pabl_arb_entry_t, mbn_version));
                    ent.via_heuristic = 1;
                    if (parse_mbn_v7_at(seg_buf, (size_t)got, p_filesz, hoff, 0,
                                        &ent, NULL) == 0) {
                        matched = 1;
                        break;
                    }
                }
            }

            if (matched) {
                if (res->entry_count < PABL_ARB_MAX_SUBELFS) {
                    res->entries[res->entry_count++] = ent;
                }
                added++;
                break;
            }
        }
    }

    free(seg_buf);
    free(ph_buf);
    return added;
}

static void finalize_image_result(pabl_arb_image_result_t *out, uint32_t seen_unsupported_ver)
{
    if (out->entry_count == 0U) {
        out->parsed = 0;
        if (seen_unsupported_ver != 0U) {
            snprintf(out->note, sizeof(out->note),
                     "unsupported MBN header version %u", seen_unsupported_ver);
        } else {
            snprintf(out->note, sizeof(out->note),
                     "no valid Qualcomm MBN v7/v8 HASH metadata found");
        }
        return;
    }

    out->parsed = 1;
    out->mbn_version = out->entries[0].mbn_version;
    for (size_t i = 0; i < out->entry_count; i++) {
        const pabl_arb_entry_t *e = &out->entries[i];
        if (e->via_heuristic) {
            out->used_heuristic = 1;
        }
        if (e->has_oem_md) {
            if (!out->has_oem_arb || e->oem_arb > out->max_oem_arb) {
                out->max_oem_arb = e->oem_arb;
            }
            out->has_oem_arb = 1;
        }
        if (e->has_qti_md) {
            if (!out->has_qti_arb || e->qti_arb > out->max_qti_arb) {
                out->max_qti_arb = e->qti_arb;
            }
            out->has_qti_arb = 1;
        }
    }
}

int pabl_arb_scan_fd(int fd, pabl_arb_image_result_t *out, char *err, size_t err_sz)
{
    if (err && err_sz) err[0] = '\0';
    if (fd < 0 || !out) {
        if (err && err_sz) snprintf(err, err_sz, "invalid arguments");
        return -1;
    }
    memset(out, 0, sizeof(*out));

    uint64_t file_size = 0;
    if (pabld_get_fd_byte_size(fd, &file_size) != 0) {
        if (err && err_sz) snprintf(err, err_sz, "failed to query file/block size: %s", strerror(errno));
        return -1;
    }
    if (file_size < 64ULL) {
        snprintf(out->note, sizeof(out->note), "image smaller than ELF header");
        return 0;
    }

    uint8_t magic[4];
    ssize_t mn = arb_pread_full(fd, magic, sizeof(magic), 0ULL);
    if (mn < 0) {
        if (err && err_sz) snprintf(err, err_sz, "read ELF magic failed: %s", strerror(errno));
        return -1;
    }
    if (mn != 4 || magic[0] != 0x7FU || magic[1] != 'E' || magic[2] != 'L' || magic[3] != 'F') {
        snprintf(out->note, sizeof(out->note), "not an ELF image");
        return 0;
    }

    out->is_elf = 1;
    uint32_t seen_unsupported_ver = 0U;

    /* Pass 1: Strict MI_PBT_HASH_SEGMENT lookup on the primary ELF at offset 0 */
    (void)parse_elf_at(fd, file_size, 0ULL, 0, out, &seen_unsupported_ver);

    /* Pass 2: Multi-ELF container scan (e.g. SM8475/SM8750 xbl/xbl_s) when outer ELF has no HASH seg */
    if (out->entry_count == 0U && seen_unsupported_ver == 0U) {
        uint64_t scan_limit = (file_size < PABL_ARB_MULTI_ELF_SCAN_CAP)
                                  ? file_size
                                  : PABL_ARB_MULTI_ELF_SCAN_CAP;
        const size_t chunk_sz = 65536U;
        uint8_t *chunk = (uint8_t *)malloc(chunk_sz + 4U);
        if (chunk) {
            uint64_t pos = 4ULL;
            while (pos + 64ULL <= scan_limit && out->entry_count < PABL_ARB_MAX_SUBELFS) {
                size_t want = chunk_sz;
                if (pos + want > scan_limit) {
                    want = (size_t)(scan_limit - pos);
                }
                ssize_t got = arb_pread_full(fd, chunk, want, pos);
                if (got < 4) break;
                size_t end = (size_t)got - 3U;
                for (size_t i = 0; i < end && out->entry_count < PABL_ARB_MAX_SUBELFS; i += 4U) {
                    if (chunk[i] == 0x7FU && chunk[i + 1U] == 'E' &&
                        chunk[i + 2U] == 'L' && chunk[i + 3U] == 'F') {
                        uint64_t cand_off = pos + (uint64_t)i;
                        (void)parse_elf_at(fd, file_size, cand_off, 0, out, &seen_unsupported_ver);
                    }
                }
                if ((size_t)got < want) break;
                pos += (uint64_t)want;
            }
            free(chunk);
        }
    }

    /* Pass 3: Tightened heuristic fallback on offset-0 ELF if no MI_PBT_HASH_SEGMENT matched */
    if (out->entry_count == 0U && seen_unsupported_ver == 0U) {
        (void)parse_elf_at(fd, file_size, 0ULL, 1, out, &seen_unsupported_ver);
    }

    finalize_image_result(out, seen_unsupported_ver);
    return 0;
}

int pabl_arb_scan_path(const char *path, pabl_arb_image_result_t *out, char *err, size_t err_sz)
{
    if (err && err_sz) err[0] = '\0';
    if (!path || !path[0] || !out) {
        if (err && err_sz) snprintf(err, err_sz, "invalid path");
        return -1;
    }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (err && err_sz) snprintf(err, err_sz, "open %s failed: %s", path, strerror(errno));
        return -1;
    }
    int rc = pabl_arb_scan_fd(fd, out, err, err_sz);
    close(fd);
    return rc;
}

static void find_baseline_for_sw_id(const pabl_arb_image_result_t *active_img,
                                    const pabl_arb_image_result_t *stock_img_opt,
                                    int has_sw_id,
                                    uint32_t sw_id,
                                    uint32_t sec_sw_id,
                                    int *out_has_oem, uint32_t *out_oem,
                                    int *out_has_qti, uint32_t *out_qti)
{
    *out_has_oem = 0;
    *out_oem = 0;
    *out_has_qti = 0;
    *out_qti = 0;

    const pabl_arb_image_result_t *srcs[2] = { active_img, stock_img_opt };
    int matched_sw = 0;

    if (has_sw_id) {
        for (int s = 0; s < 2; s++) {
            const pabl_arb_image_result_t *img = srcs[s];
            if (!img || !img->parsed) continue;
            for (size_t i = 0; i < img->entry_count; i++) {
                const pabl_arb_entry_t *e = &img->entries[i];
                if (e->has_sw_id && e->sw_id == sw_id && e->secondary_sw_id == sec_sw_id) {
                    matched_sw = 1;
                    if (e->has_oem_md && (!*out_has_oem || e->oem_arb > *out_oem)) {
                        *out_has_oem = 1;
                        *out_oem = e->oem_arb;
                    }
                    if (e->has_qti_md && (!*out_has_qti || e->qti_arb > *out_qti)) {
                        *out_has_qti = 1;
                        *out_qti = e->qti_arb;
                    }
                }
            }
        }
    }

    if (!matched_sw) {
        for (int s = 0; s < 2; s++) {
            const pabl_arb_image_result_t *img = srcs[s];
            if (!img || !img->parsed) continue;
            if (img->has_oem_arb && (!*out_has_oem || img->max_oem_arb > *out_oem)) {
                *out_has_oem = 1;
                *out_oem = img->max_oem_arb;
            }
            if (img->has_qti_arb && (!*out_has_qti || img->max_qti_arb > *out_qti)) {
                *out_has_qti = 1;
                *out_qti = img->max_qti_arb;
            }
        }
    }
}

void pabl_arb_compare_images(const char *part_base,
                             const pabl_arb_image_result_t *active_img,
                             const pabl_arb_image_result_t *stock_img_opt,
                             const pabl_arb_image_result_t *target_img,
                             pabl_arb_part_compare_t *out)
{
    memset(out, 0, sizeof(*out));
    snprintf(out->part_base, sizeof(out->part_base), "%s", part_base ? part_base : "");

    int act_is_elf = (active_img && active_img->is_elf);
    int stk_is_elf = (stock_img_opt && stock_img_opt->is_elf);
    int tgt_is_elf = (target_img && target_img->is_elf);

    if (!act_is_elf && !stk_is_elf && !tgt_is_elf) {
        out->status = PABL_ARB_PART_SKIPPED;
        return;
    }

    if (!target_img || !target_img->parsed) {
        out->status = PABL_ARB_PART_UNPARSEABLE;
        snprintf(out->detail, sizeof(out->detail), "%s",
                 (target_img && target_img->note[0]) ? target_img->note : "target image unparseable");
        return;
    }

    int base_parsed = ((active_img && active_img->parsed) ||
                       (stock_img_opt && stock_img_opt->parsed));
    if (stock_img_opt && stock_img_opt->parsed) {
        out->used_stock_baseline = 1;
    }

    out->has_target_oem = target_img->has_oem_arb;
    out->target_oem_arb = target_img->max_oem_arb;
    out->has_target_qti = target_img->has_qti_arb;
    out->target_qti_arb = target_img->max_qti_arb;

    if (!base_parsed) {
        out->status = PABL_ARB_PART_NO_BASELINE;
        snprintf(out->detail, sizeof(out->detail), "%s",
                 (active_img && active_img->note[0]) ? active_img->note : "baseline image unparseable");
        return;
    }

    /* Compute overall baseline max across active + optional stock archive */
    const pabl_arb_image_result_t *srcs[2] = { active_img, stock_img_opt };
    for (int s = 0; s < 2; s++) {
        if (!srcs[s] || !srcs[s]->parsed) continue;
        if (srcs[s]->has_oem_arb && (!out->has_base_oem || srcs[s]->max_oem_arb > out->base_oem_arb)) {
            out->has_base_oem = 1;
            out->base_oem_arb = srcs[s]->max_oem_arb;
        }
        if (srcs[s]->has_qti_arb && (!out->has_base_qti || srcs[s]->max_qti_arb > out->base_qti_arb)) {
            out->has_base_qti = 1;
            out->base_qti_arb = srcs[s]->max_qti_arb;
        }
    }

    /* Compare each signed sub-ELF in target against matching baseline sw_id */
    for (size_t i = 0; i < target_img->entry_count; i++) {
        const pabl_arb_entry_t *te = &target_img->entries[i];
        int bh_oem = 0, bh_qti = 0;
        uint32_t b_oem = 0, b_qti = 0;
        find_baseline_for_sw_id(active_img, stock_img_opt,
                                te->has_sw_id, te->sw_id, te->secondary_sw_id,
                                &bh_oem, &b_oem, &bh_qti, &b_qti);

        if (te->has_oem_md && bh_oem && te->oem_arb > b_oem) {
            out->status = PABL_ARB_PART_INCREASED;
            out->trigger_sw_id = te->sw_id;
            snprintf(out->trigger_field, sizeof(out->trigger_field), "oem");
            out->trigger_base_arb = b_oem;
            out->trigger_target_arb = te->oem_arb;
            snprintf(out->detail, sizeof(out->detail),
                     "oem_arb %u -> %u (sw_id=0x%x)", b_oem, te->oem_arb, te->sw_id);
            return;
        }
        if (te->has_qti_md && bh_qti && te->qti_arb > b_qti) {
            out->status = PABL_ARB_PART_INCREASED;
            out->trigger_sw_id = te->sw_id;
            snprintf(out->trigger_field, sizeof(out->trigger_field), "qti");
            out->trigger_base_arb = b_qti;
            out->trigger_target_arb = te->qti_arb;
            snprintf(out->detail, sizeof(out->detail),
                     "qti_arb %u -> %u (sw_id=0x%x)", b_qti, te->qti_arb, te->sw_id);
            return;
        }
    }

    out->status = PABL_ARB_PART_OK;
    if (out->has_target_oem) {
        snprintf(out->detail, sizeof(out->detail), "oem_arb %u -> %u",
                 out->base_oem_arb, out->target_oem_arb);
    } else if (out->has_target_qti) {
        snprintf(out->detail, sizeof(out->detail), "qti_arb %u -> %u",
                 out->base_qti_arb, out->target_qti_arb);
    }
}

static int resolve_part_in_dir(const char *part_dir_opt, const char *part_name,
                               char *out_path, size_t out_sz)
{
    if (part_dir_opt && part_dir_opt[0]) {
        snprintf(out_path, out_sz, "%s/%s", part_dir_opt, part_name);
        if (access(out_path, R_OK) == 0) return 0;
        snprintf(out_path, out_sz, "%s/%s.img", part_dir_opt, part_name);
        if (access(out_path, R_OK) == 0) return 0;
        return -1;
    }
    return pabld_resolve_real_part_dev(part_name, out_path, out_sz);
}

static int cmp_part_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static size_t collect_candidate_parts(int active_slot,
                                      int target_slot,
                                      pabl_arb_scope_t scope,
                                      const char *part_dir_opt,
                                      char out_names[PABL_ARB_MAX_COMPARE_PARTS][32])
{
    size_t cnt = 0;
    const char *act_sfx = pabld_slot_suffix(active_slot);
    const char *tgt_sfx = pabld_slot_suffix(target_slot);

    if (scope == PABL_ARB_SCOPE_CORE) {
        for (size_t i = 0; i < sizeof(kCoreArbParts) / sizeof(kCoreArbParts[0]) &&
                           cnt < PABL_ARB_MAX_COMPARE_PARTS; i++) {
            char an[64], tn[64], ap[PATH_MAX], tp[PATH_MAX];
            snprintf(an, sizeof(an), "%s%s", kCoreArbParts[i], act_sfx);
            snprintf(tn, sizeof(tn), "%s%s", kCoreArbParts[i], tgt_sfx);
            if (resolve_part_in_dir(part_dir_opt, an, ap, sizeof(ap)) == 0 &&
                resolve_part_in_dir(part_dir_opt, tn, tp, sizeof(tp)) == 0) {
                snprintf(out_names[cnt++], 32U, "%s", kCoreArbParts[i]);
            }
        }
        return cnt;
    }

    /* ALL_ELF: enumerate slotted partitions in part_dir (or /dev/block/by-name) */
    const char *scan_dir = (part_dir_opt && part_dir_opt[0]) ? part_dir_opt : PABL_BYNAME_DIR_A;
    DIR *d = opendir(scan_dir);
    if (!d) {
        return collect_candidate_parts(active_slot, target_slot, PABL_ARB_SCOPE_CORE,
                                       part_dir_opt, out_names);
    }

    struct dirent *de;
    while ((de = readdir(d)) != NULL && cnt < PABL_ARB_MAX_COMPARE_PARTS) {
        const char *name = de->d_name;
        if (name[0] == '.') continue;
        size_t len = strlen(name);

        char base[32] = {0};
        if (len > 6 && strcmp(name + len - 6, "_a.img") == 0 && active_slot == 0) {
            if (len - 6 >= sizeof(base)) continue;
            memcpy(base, name, len - 6);
        } else if (len > 6 && strcmp(name + len - 6, "_b.img") == 0 && active_slot == 1) {
            if (len - 6 >= sizeof(base)) continue;
            memcpy(base, name, len - 6);
        } else if (len > 2 && strcmp(name + len - 2, act_sfx) == 0) {
            if (len - 2 >= sizeof(base)) continue;
            memcpy(base, name, len - 2);
        } else {
            continue;
        }

        if (!base[0]) continue;
        /* Skip well-known non-ELF or huge partitions quickly */
        if (strcmp(base, "boot") == 0 || strcmp(base, "init_boot") == 0 ||
            strcmp(base, "vendor_boot") == 0 || strcmp(base, "dtbo") == 0 ||
            strcmp(base, "recovery") == 0 || strncmp(base, "vbmeta", 6) == 0 ||
            strcmp(base, "super") == 0 || strcmp(base, "modem") == 0 ||
            strcmp(base, "dsp") == 0 || strcmp(base, "bluetooth") == 0) {
            continue;
        }

        int dup = 0;
        for (size_t k = 0; k < cnt; k++) {
            if (strcmp(out_names[k], base) == 0) {
                dup = 1;
                break;
            }
        }
        if (dup) continue;

        char tn[64], tp[PATH_MAX], ap[PATH_MAX], an[64];
        snprintf(an, sizeof(an), "%s%s", base, act_sfx);
        snprintf(tn, sizeof(tn), "%s%s", base, tgt_sfx);
        if (resolve_part_in_dir(part_dir_opt, an, ap, sizeof(ap)) != 0 ||
            resolve_part_in_dir(part_dir_opt, tn, tp, sizeof(tp)) != 0) {
            continue;
        }

        /* Fast size + ELF magic filter before adding */
        int tfd = open(tp, O_RDONLY | O_CLOEXEC);
        if (tfd < 0) continue;
        uint64_t tsz = 0;
        uint8_t magic[4] = {0};
        int is_small_elf = (pabld_get_fd_byte_size(tfd, &tsz) == 0 &&
                            tsz >= 64ULL && tsz <= PABL_ARB_MAX_PART_SIZE &&
                            arb_pread_full(tfd, magic, 4U, 0ULL) == 4 &&
                            magic[0] == 0x7FU && magic[1] == 'E' &&
                            magic[2] == 'L' && magic[3] == 'F');
        close(tfd);
        if (!is_small_elf) continue;

        snprintf(out_names[cnt++], 32U, "%s", base);
    }
    closedir(d);

    if (cnt > 1U) {
        qsort(out_names, cnt, 32U, cmp_part_name);
    }
    return cnt;
}

static uint32_t effective_arb_of_compare(int has_oem, uint32_t oem, int has_qti, uint32_t qti)
{
    uint32_t v = 0;
    if (has_oem && oem > v) v = oem;
    if (has_qti && qti > v) v = qti;
    return v;
}

int pabl_arb_compare_slots(int active_slot,
                           int target_slot,
                           pabl_arb_scope_t scope,
                           const char *part_dir_opt,
                           const char *stock_dir_opt,
                           pabl_arb_compare_report_t *out_report,
                           char *err,
                           size_t err_sz)
{
    if (err && err_sz) err[0] = '\0';
    if (!out_report || (active_slot != 0 && active_slot != 1) ||
        (target_slot != 0 && target_slot != 1)) {
        if (err && err_sz) snprintf(err, err_sz, "invalid slot arguments");
        return -1;
    }

    memset(out_report, 0, sizeof(*out_report));
    out_report->active_slot = active_slot;
    out_report->target_slot = target_slot;
    out_report->scope = scope;

    char cand_names[PABL_ARB_MAX_COMPARE_PARTS][32];
    size_t cand_cnt = collect_candidate_parts(active_slot, target_slot, scope,
                                              part_dir_opt, cand_names);

    const char *stock_root = (stock_dir_opt && stock_dir_opt[0]) ? stock_dir_opt : PABL_STOCK_DIR;
    const char *act_sfx = pabld_slot_suffix(active_slot);
    const char *tgt_sfx = pabld_slot_suffix(target_slot);

    for (size_t i = 0; i < cand_cnt && out_report->part_count < PABL_ARB_MAX_COMPARE_PARTS; i++) {
        char an[64], tn[64], ap[PATH_MAX], tp[PATH_MAX], sp[PATH_MAX];
        snprintf(an, sizeof(an), "%s%s", cand_names[i], act_sfx);
        snprintf(tn, sizeof(tn), "%s%s", cand_names[i], tgt_sfx);
        if (resolve_part_in_dir(part_dir_opt, an, ap, sizeof(ap)) != 0 ||
            resolve_part_in_dir(part_dir_opt, tn, tp, sizeof(tp)) != 0) {
            continue;
        }

        pabl_arb_image_result_t act_res, tgt_res, stk_res;
        memset(&act_res, 0, sizeof(act_res));
        memset(&tgt_res, 0, sizeof(tgt_res));
        memset(&stk_res, 0, sizeof(stk_res));
        char serr[128] = {0};

        (void)pabl_arb_scan_path(ap, &act_res, serr, sizeof(serr));
        (void)pabl_arb_scan_path(tp, &tgt_res, serr, sizeof(serr));

        int have_stk = 0;
        snprintf(sp, sizeof(sp), "%s/%s/%s.img",
                 stock_root, pabld_slot_name(active_slot), cand_names[i]);
        if (access(sp, R_OK) == 0) {
            if (pabl_arb_scan_path(sp, &stk_res, serr, sizeof(serr)) == 0 && stk_res.is_elf) {
                have_stk = 1;
            }
        }

        pabl_arb_part_compare_t pc;
        pabl_arb_compare_images(cand_names[i], &act_res, have_stk ? &stk_res : NULL, &tgt_res, &pc);
        if (pc.status == PABL_ARB_PART_SKIPPED) {
            continue;
        }

        out_report->parts[out_report->part_count++] = pc;
        out_report->scanned_elf_count++;

        if (pc.status == PABL_ARB_PART_OK || pc.status == PABL_ARB_PART_INCREASED) {
            out_report->parsed_count++;
            if (pc.has_base_oem || pc.has_base_qti) {
                uint32_t bv = effective_arb_of_compare(pc.has_base_oem, pc.base_oem_arb,
                                                       pc.has_base_qti, pc.base_qti_arb);
                if (!out_report->has_base_max || bv > out_report->base_max_arb) {
                    out_report->base_max_arb = bv;
                }
                out_report->has_base_max = 1;
            }
            if (pc.has_target_oem || pc.has_target_qti) {
                uint32_t tv = effective_arb_of_compare(pc.has_target_oem, pc.target_oem_arb,
                                                       pc.has_target_qti, pc.target_qti_arb);
                if (!out_report->has_target_max || tv > out_report->target_max_arb) {
                    out_report->target_max_arb = tv;
                }
                out_report->has_target_max = 1;
            }
        }

        if (pc.status == PABL_ARB_PART_INCREASED) {
            out_report->increased_count++;
        } else if (pc.status == PABL_ARB_PART_UNPARSEABLE) {
            out_report->unparseable_count++;
        } else if (pc.status == PABL_ARB_PART_NO_BASELINE) {
            out_report->no_baseline_count++;
        }
    }

    return 0;
}

int pabl_arb_scan_slot_baseline(int slot,
                                pabl_arb_scope_t scope,
                                const char *part_dir_opt,
                                const char *stock_dir_opt,
                                pabl_arb_compare_report_t *out_report,
                                char *err,
                                size_t err_sz)
{
    /* Reuse slot comparator against the same slot so active + stock/ baseline is computed cleanly. */
    return pabl_arb_compare_slots(slot, slot, scope, part_dir_opt, stock_dir_opt,
                                  out_report, err, err_sz);
}

static const char *arb_part_status_str(pabl_arb_part_status_t st)
{
    switch (st) {
    case PABL_ARB_PART_OK:          return "ok";
    case PABL_ARB_PART_INCREASED:   return "increased";
    case PABL_ARB_PART_UNPARSEABLE: return "unparseable";
    case PABL_ARB_PART_NO_BASELINE: return "no_baseline";
    default:                        return "skipped";
    }
}

static void emit_single_image_json(const char *path, const pabl_arb_image_result_t *r)
{
    printf("{\"path\":"); pabld_print_json_escaped(path);
    printf(",\"is_elf\":%s", r->is_elf ? "true" : "false");
    printf(",\"parsed\":%s", r->parsed ? "true" : "false");
    printf(",\"mbn_version\":%u", r->mbn_version);
    printf(",\"used_heuristic\":%s", r->used_heuristic ? "true" : "false");
    printf(",\"has_oem_arb\":%s,\"max_oem_arb\":%u", r->has_oem_arb ? "true" : "false", r->max_oem_arb);
    printf(",\"has_qti_arb\":%s,\"max_qti_arb\":%u", r->has_qti_arb ? "true" : "false", r->max_qti_arb);
    printf(",\"note\":"); pabld_print_json_escaped(r->note);
    printf(",\"entries\":[");
    for (size_t i = 0; i < r->entry_count; i++) {
        const pabl_arb_entry_t *e = &r->entries[i];
        if (i > 0) putchar(',');
        printf("{\"elf_offset\":%llu,\"elf_bits\":%u,\"elf_machine\":%u,"
               "\"hash_offset\":%llu,\"hash_size\":%llu,\"mbn_version\":%u,"
               "\"via_heuristic\":%s,\"sw_id\":%u,\"secondary_sw_id\":%u,"
               "\"has_oem_md\":%s,\"oem_major\":%u,\"oem_minor\":%u,\"oem_arb\":%u,"
               "\"has_qti_md\":%s,\"qti_major\":%u,\"qti_minor\":%u,\"qti_arb\":%u}",
               (unsigned long long)e->elf_offset,
               (e->elf_class == PABL_ARB_ELFCLASS32) ? 32U : 64U,
               (unsigned)e->elf_machine,
               (unsigned long long)e->hash_seg_offset,
               (unsigned long long)e->hash_seg_size,
               e->mbn_version,
               e->via_heuristic ? "true" : "false",
               e->sw_id, e->secondary_sw_id,
               e->has_oem_md ? "true" : "false", e->oem_major, e->oem_minor, e->oem_arb,
               e->has_qti_md ? "true" : "false", e->qti_major, e->qti_minor, e->qti_arb);
    }
    printf("]}\n");
}

static void emit_compare_json(const pabl_arb_compare_report_t *rep)
{
    const char *verdict = rep->increased_count > 0
                              ? "increased"
                              : (rep->unparseable_count > 0 ? "unparseable" : "ok");
    printf("{\"verdict\":"); pabld_print_json_escaped(verdict);
    printf(",\"active_slot\":"); pabld_print_json_escaped(pabld_slot_suffix(rep->active_slot));
    printf(",\"target_slot\":"); pabld_print_json_escaped(pabld_slot_suffix(rep->target_slot));
    printf(",\"scope\":"); pabld_print_json_escaped(rep->scope == PABL_ARB_SCOPE_ALL_ELF ? "all" : "core");
    printf(",\"scanned_elf\":%zu,\"parsed\":%zu,\"increased\":%zu,\"unparseable\":%zu,\"no_baseline\":%zu",
           rep->scanned_elf_count, rep->parsed_count, rep->increased_count,
           rep->unparseable_count, rep->no_baseline_count);
    printf(",\"base_max_arb\":%u,\"target_max_arb\":%u,\"parts\":[",
           rep->base_max_arb, rep->target_max_arb);
    for (size_t i = 0; i < rep->part_count; i++) {
        const pabl_arb_part_compare_t *p = &rep->parts[i];
        if (i > 0) putchar(',');
        printf("{\"part\":"); pabld_print_json_escaped(p->part_base);
        printf(",\"status\":"); pabld_print_json_escaped(arb_part_status_str(p->status));
        printf(",\"used_stock_baseline\":%s", p->used_stock_baseline ? "true" : "false");
        printf(",\"base_oem_arb\":%u,\"target_oem_arb\":%u,\"base_qti_arb\":%u,\"target_qti_arb\":%u",
               p->base_oem_arb, p->target_oem_arb, p->base_qti_arb, p->target_qti_arb);
        if (p->status == PABL_ARB_PART_INCREASED) {
            printf(",\"trigger_field\":"); pabld_print_json_escaped(p->trigger_field);
            printf(",\"trigger_sw_id\":%u,\"trigger_base_arb\":%u,\"trigger_target_arb\":%u",
                   p->trigger_sw_id, p->trigger_base_arb, p->trigger_target_arb);
        }
        printf(",\"detail\":"); pabld_print_json_escaped(p->detail);
        printf("}");
    }
    printf("]}\n");
}

static void emit_compare_kv(const pabl_arb_compare_report_t *rep)
{
    const char *verdict = rep->increased_count > 0
                              ? "INCREASED"
                              : (rep->unparseable_count > 0 ? "UNPARSEABLE" : "OK");
    char inc_buf[384] = {0};
    char unp_buf[256] = {0};
    size_t inc_len = 0, unp_len = 0;

    for (size_t i = 0; i < rep->part_count; i++) {
        const pabl_arb_part_compare_t *p = &rep->parts[i];
        if (p->status == PABL_ARB_PART_INCREASED) {
            int n = snprintf(inc_buf + inc_len, sizeof(inc_buf) - inc_len,
                             "%s%s(%s:%u->%u)",
                             inc_len > 0 ? "," : "",
                             p->part_base,
                             p->trigger_field[0] ? p->trigger_field : "oem",
                             p->trigger_base_arb, p->trigger_target_arb);
            if (n > 0 && inc_len + (size_t)n < sizeof(inc_buf)) inc_len += (size_t)n;
        } else if (p->status == PABL_ARB_PART_UNPARSEABLE) {
            int n = snprintf(unp_buf + unp_len, sizeof(unp_buf) - unp_len,
                             "%s%s", unp_len > 0 ? "," : "", p->part_base);
            if (n > 0 && unp_len + (size_t)n < sizeof(unp_buf)) unp_len += (size_t)n;
        }
    }

    printf("VERDICT=%s\n", verdict);
    printf("ACTIVE_SLOT=%s\n", rep->active_slot == 0 ? "a" : "b");
    printf("TARGET_SLOT=%s\n", rep->target_slot == 0 ? "a" : "b");
    printf("SCANNED_ELF=%zu\n", rep->scanned_elf_count);
    printf("PARSED=%zu\n", rep->parsed_count);
    printf("INCREASED=%zu\n", rep->increased_count);
    printf("UNPARSEABLE=%zu\n", rep->unparseable_count);
    printf("NO_BASELINE=%zu\n", rep->no_baseline_count);
    printf("BASE_MAX_ARB=%u\n", rep->base_max_arb);
    printf("TARGET_MAX_ARB=%u\n", rep->target_max_arb);
    printf("INCREASED_PARTS=%s\n", inc_buf);
    printf("UNPARSEABLE_PARTS=%s\n", unp_buf);
}

static int parse_slot_arg(const char *sv, int *out_slot)
{
    if (!sv || !sv[0]) return -1;
    if (strcasecmp(sv, "a") == 0 || strcasecmp(sv, "_a") == 0 || strcmp(sv, "0") == 0) {
        *out_slot = 0;
        return 0;
    }
    if (strcasecmp(sv, "b") == 0 || strcasecmp(sv, "_b") == 0 || strcmp(sv, "1") == 0) {
        *out_slot = 1;
        return 0;
    }
    return -1;
}

int pabld_cmd_scan_arb(int argc, char **argv)
{
    int compare_slots = 0;
    int scan_slot_mode = 0;
    int json_out = 0;
    int kv_out = 0;
    int active_slot = -1;
    int target_slot = -1;
    pabl_arb_scope_t scope = PABL_ARB_SCOPE_CORE;
    const char *part_dir = NULL;
    const char *stock_dir = NULL;
    const char *single_path = NULL;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--compare-slots") == 0) {
            compare_slots = 1;
        } else if (strcmp(argv[i], "--scan-slot") == 0 && i + 1 < argc) {
            const char *sv = argv[++i];
            scan_slot_mode = 1;
            if (strcasecmp(sv, "active") == 0) {
                active_slot = -1;
            } else if (parse_slot_arg(sv, &active_slot) != 0) {
                fprintf(stderr, "scan-arb: invalid --scan-slot '%s'\n", sv);
                return 2;
            }
        } else if (strcmp(argv[i], "--json") == 0) {
            json_out = 1;
        } else if (strcmp(argv[i], "--kv") == 0) {
            kv_out = 1;
        } else if (strcmp(argv[i], "--active") == 0 && i + 1 < argc) {
            if (parse_slot_arg(argv[++i], &active_slot) != 0) {
                fprintf(stderr, "scan-arb: invalid --active slot\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            if (parse_slot_arg(argv[++i], &target_slot) != 0) {
                fprintf(stderr, "scan-arb: invalid --target slot\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--scope") == 0 && i + 1 < argc) {
            const char *sc = argv[++i];
            if (strcmp(sc, "core") == 0) scope = PABL_ARB_SCOPE_CORE;
            else if (strcmp(sc, "all") == 0 || strcmp(sc, "all_elf") == 0) scope = PABL_ARB_SCOPE_ALL_ELF;
            else {
                fprintf(stderr, "scan-arb: invalid --scope '%s' (expected core|all)\n", sc);
                return 2;
            }
        } else if (strcmp(argv[i], "--part-dir") == 0 && i + 1 < argc) {
            part_dir = argv[++i];
        } else if (strcmp(argv[i], "--stock-dir") == 0 && i + 1 < argc) {
            stock_dir = argv[++i];
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "scan-arb: unknown option '%s'\n", argv[i]);
            return 2;
        } else if (!single_path) {
            single_path = argv[i];
        } else {
            fprintf(stderr, "scan-arb: unexpected argument '%s'\n", argv[i]);
            return 2;
        }
    }

    if (scan_slot_mode) {
        if (active_slot < 0) {
            active_slot = pabld_detect_active_slot();
            if (active_slot < 0) active_slot = 0;
        }
        pabl_arb_compare_report_t rep;
        char err[256] = {0};
        if (pabl_arb_scan_slot_baseline(active_slot, scope, part_dir, stock_dir,
                                        &rep, err, sizeof(err)) != 0) {
            fprintf(stderr, "scan-arb: %s\n", err[0] ? err : "slot baseline scan failed");
            return 1;
        }
        if (json_out) {
            emit_compare_json(&rep);
        } else if (kv_out) {
            emit_compare_kv(&rep);
        } else {
            printf("ARB Slot Baseline (%s, scope=%s): scanned=%zu parsed=%zu unparseable=%zu max_arb=%u\n",
                   pabld_slot_suffix(rep.active_slot),
                   rep.scope == PABL_ARB_SCOPE_ALL_ELF ? "all" : "core",
                   rep.scanned_elf_count, rep.parsed_count, rep.unparseable_count,
                   rep.base_max_arb);
            for (size_t i = 0; i < rep.part_count; i++) {
                const pabl_arb_part_compare_t *p = &rep.parts[i];
                printf("  %-14s %-11s %s%s\n",
                       p->part_base, arb_part_status_str(p->status),
                       p->detail, p->used_stock_baseline ? " [stock-base]" : "");
            }
        }
        return (rep.unparseable_count > 0U && rep.parsed_count == 0U)
                   ? PABL_ARB_EXIT_UNPARSEABLE
                   : PABL_ARB_EXIT_OK;
    }

    if (compare_slots) {
        if (active_slot < 0) {
            active_slot = pabld_detect_active_slot();
            if (active_slot < 0) active_slot = 0;
        }
        if (target_slot < 0) {
            target_slot = 1 - active_slot;
        }
        pabl_arb_compare_report_t rep;
        char err[256] = {0};
        if (pabl_arb_compare_slots(active_slot, target_slot, scope, part_dir, stock_dir,
                                   &rep, err, sizeof(err)) != 0) {
            fprintf(stderr, "scan-arb: %s\n", err[0] ? err : "slot comparison failed");
            return 1;
        }
        if (json_out) {
            emit_compare_json(&rep);
        } else if (kv_out) {
            emit_compare_kv(&rep);
        } else {
            printf("ARB Slot Comparison (%s -> %s, scope=%s): scanned=%zu parsed=%zu increased=%zu unparseable=%zu base_max=%u target_max=%u\n",
                   pabld_slot_suffix(rep.active_slot), pabld_slot_suffix(rep.target_slot),
                   rep.scope == PABL_ARB_SCOPE_ALL_ELF ? "all" : "core",
                   rep.scanned_elf_count, rep.parsed_count, rep.increased_count,
                   rep.unparseable_count, rep.base_max_arb, rep.target_max_arb);
            for (size_t i = 0; i < rep.part_count; i++) {
                const pabl_arb_part_compare_t *p = &rep.parts[i];
                printf("  %-14s %-11s %s%s\n",
                       p->part_base, arb_part_status_str(p->status),
                       p->detail, p->used_stock_baseline ? " [stock-base]" : "");
            }
        }
        if (rep.increased_count > 0U) return PABL_ARB_EXIT_INCREASED;
        if (rep.unparseable_count > 0U) return PABL_ARB_EXIT_UNPARSEABLE;
        return PABL_ARB_EXIT_OK;
    }

    if (!single_path || !single_path[0]) {
        fprintf(stderr,
                "Usage: %s scan-arb <image_path> [--json]\n"
                "       %s scan-arb --compare-slots [--active a|b] [--target a|b] [--scope core|all] [--part-dir <dir>] [--stock-dir <dir>] [--json|--kv]\n",
                argv[0], argv[0]);
        return 2;
    }

    pabl_arb_image_result_t res;
    char err[256] = {0};
    if (pabl_arb_scan_path(single_path, &res, err, sizeof(err)) != 0) {
        fprintf(stderr, "scan-arb: %s\n", err);
        return 1;
    }
    if (json_out) {
        emit_single_image_json(single_path, &res);
    } else if (kv_out) {
        printf("PARSED=%d\nIS_ELF=%d\nMBN_VERSION=%u\nHAS_OEM_ARB=%d\nMAX_OEM_ARB=%u\nHAS_QTI_ARB=%d\nMAX_QTI_ARB=%u\nENTRIES=%zu\nNOTE=%s\n",
               res.parsed, res.is_elf, res.mbn_version,
               res.has_oem_arb, res.max_oem_arb,
               res.has_qti_arb, res.max_qti_arb,
               res.entry_count, res.note);
    } else if (res.parsed) {
        printf("ARB Scan: %s (MBN v%u, entries=%zu%s)\n",
               single_path, res.mbn_version, res.entry_count,
               res.used_heuristic ? ", heuristic" : "");
        for (size_t i = 0; i < res.entry_count; i++) {
            const pabl_arb_entry_t *e = &res.entries[i];
            printf("  [%zu] ELF%u@0x%llx hash@0x%llx sw_id=0x%x",
                   i, (e->elf_class == PABL_ARB_ELFCLASS32) ? 32U : 64U,
                   (unsigned long long)e->elf_offset,
                   (unsigned long long)e->hash_seg_offset,
                   e->sw_id);
            if (e->has_oem_md) {
                printf(" oem(v%u.%u arb=%u)", e->oem_major, e->oem_minor, e->oem_arb);
            }
            if (e->has_qti_md) {
                printf(" qti(v%u.%u arb=%u)", e->qti_major, e->qti_minor, e->qti_arb);
            }
            putchar('\n');
        }
    } else {
        printf("ARB Scan: %s -> unparseable (%s)\n", single_path, res.note);
    }

    return res.parsed ? PABL_ARB_EXIT_OK : PABL_ARB_EXIT_UNPARSEABLE;
}
