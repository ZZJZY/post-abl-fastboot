#define _GNU_SOURCE
#include "arb_scan.h"
#include "pabld_util.h"

#include <assert.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void put_le64(uint8_t *p, uint64_t v)
{
    put_le32(p, (uint32_t)(v & 0xFFFFFFFFULL));
    put_le32(p + 4, (uint32_t)(v >> 32));
}

static void build_mbn_v7_hash_seg(uint8_t *buf, size_t buf_sz,
                                  uint32_t mbn_ver,
                                  uint32_t sw_id,
                                  int include_qti, uint32_t qti_arb,
                                  int include_oem, uint32_t oem_arb)
{
    memset(buf, 0, buf_sz);
    uint32_t csz = 24U;
    uint32_t qsz = include_qti ? 224U : 0U;
    uint32_t osz = include_oem ? 224U : 0U;
    uint32_t htsz = 144U;
    uint32_t osig = include_oem ? 104U : 0U;
    uint32_t ocrt = include_oem ? 512U : 0U;
    uint32_t qsig = include_qti ? 104U : 0U;
    uint32_t qcrt = include_qti ? 512U : 0U;

    assert(40U + csz + qsz + osz + htsz + qsig + qcrt + osig + ocrt <= buf_sz);

    put_le32(buf + 0, 0U);
    put_le32(buf + 4, mbn_ver);
    put_le32(buf + 8, csz);
    put_le32(buf + 12, qsz);
    put_le32(buf + 16, osz);
    put_le32(buf + 20, htsz);
    put_le32(buf + 24, qsig);
    put_le32(buf + 28, qcrt);
    put_le32(buf + 32, osig);
    put_le32(buf + 36, ocrt);

    /* common_metadata at +40 */
    put_le32(buf + 40 + 8, sw_id);
    put_le32(buf + 40 + 16, 3U); /* SHA-384 */

    if (include_qti) {
        size_t qoff = 40U + csz;
        put_le32(buf + qoff + 0, 3U);
        put_le32(buf + qoff + 4, 0U);
        put_le32(buf + qoff + 8, qti_arb);
    }
    if (include_oem) {
        size_t ooff = 40U + csz + qsz;
        put_le32(buf + ooff + 0, 3U);
        put_le32(buf + ooff + 4, 0U);
        put_le32(buf + ooff + 8, oem_arb);
    }
}

/* Build a minimal synthetic ELF64 or ELF32 with an optional decoy segment before the HASH segment. */
static void write_synth_elf(const char *path,
                            int is_elf64,
                            int add_decoy_seg,
                            int strip_hash_flag,
                            uint32_t mbn_ver,
                            uint32_t sw_id,
                            int include_qti, uint32_t qti_arb,
                            int include_oem, uint32_t oem_arb)
{
    uint8_t img[0x6000];
    memset(img, 0, sizeof(img));

    uint16_t phnum = add_decoy_seg ? 2U : 1U;
    uint32_t hash_flags = strip_hash_flag ? 0x00000004U : 0x02000000U;
    uint32_t hash_off = add_decoy_seg ? 0x3000U : 0x1000U;
    uint32_t hash_sz = 0x1000U;

    img[0] = 0x7FU; img[1] = 'E'; img[2] = 'L'; img[3] = 'F';
    img[4] = is_elf64 ? 2U : 1U;
    img[5] = 1U;
    img[6] = 1U;
    put_le16(img + 18, is_elf64 ? 183U : 40U);

    if (is_elf64) {
        put_le64(img + 0x20, 64ULL);
        put_le16(img + 0x36, 56U);
        put_le16(img + 0x38, phnum);
        uint8_t *ph = img + 64;
        if (add_decoy_seg) {
            /* Decoy data segment that mimics arbscan false-positive pattern (ver=1, huge htbl) */
            put_le32(ph + 0, 1U);
            put_le32(ph + 4, 0x6U);
            put_le64(ph + 8, 0x1000ULL);
            put_le64(ph + 32, 0x1000ULL);
            put_le32(img + 0x1000 + 0x20, 1U);          /* fake ver=1 */
            put_le32(img + 0x1000 + 0x24, 0U);          /* common=0 */
            put_le32(img + 0x1000 + 0x28, 0U);          /* qti=0 */
            put_le32(img + 0x1000 + 0x2C, 2U);          /* oem=2 */
            put_le32(img + 0x1000 + 0x30, 0x80E00000U); /* huge garbage htbl_sz */
            put_le32(img + 0x1000 + 0x20 + 36 + 8, 7U); /* fake arb=7 */
            ph += 56;
        }
        put_le32(ph + 0, 0U);
        put_le32(ph + 4, hash_flags);
        put_le64(ph + 8, (uint64_t)hash_off);
        put_le64(ph + 32, (uint64_t)hash_sz);
    } else {
        put_le32(img + 0x1C, 52U);
        put_le16(img + 0x2A, 32U);
        put_le16(img + 0x2C, phnum);
        uint8_t *ph = img + 52;
        if (add_decoy_seg) {
            put_le32(ph + 0, 1U);
            put_le32(ph + 4, 0x1000U);
            put_le32(ph + 16, 0x1000U);
            put_le32(ph + 24, 0x6U);
            ph += 32;
        }
        put_le32(ph + 0, 0U);
        put_le32(ph + 4, hash_off);
        put_le32(ph + 16, hash_sz);
        put_le32(ph + 24, hash_flags);
    }

    build_mbn_v7_hash_seg(img + hash_off, hash_sz, mbn_ver, sw_id,
                          include_qti, qti_arb, include_oem, oem_arb);

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    assert(fd >= 0);
    assert(write(fd, img, sizeof(img)) == (ssize_t)sizeof(img));
    close(fd);
}

/* Build a multi-ELF xbl container: outer RISC-V ELF32 without HASH + embedded ELF32 (sw=53) + ELF64 (sw=54) */
static void write_synth_multi_elf_xbl(const char *path,
                                      uint32_t sub1_oem_arb,
                                      uint32_t sub2_oem_arb,
                                      uint32_t sub2_qti_arb)
{
    uint8_t img[0x12000];
    memset(img, 0, sizeof(img));

    /* Outer ELF32 wrapper at 0x0 (no HASH segment) */
    img[0] = 0x7FU; img[1] = 'E'; img[2] = 'L'; img[3] = 'F';
    img[4] = 1U; img[5] = 1U; img[6] = 1U;
    put_le16(img + 18, 243U); /* EM_RISCV */
    put_le32(img + 0x1C, 52U);
    put_le16(img + 0x2A, 32U);
    put_le16(img + 0x2C, 1U);
    put_le32(img + 52 + 0, 1U);
    put_le32(img + 52 + 4, 0x84U);
    put_le32(img + 52 + 16, 0x200U);
    put_le32(img + 52 + 24, 0x01000007U);

    /* Sub-ELF #1 (ELF32, sw_id=53) at 0x1000 */
    uint8_t *e1 = img + 0x1000;
    e1[0] = 0x7FU; e1[1] = 'E'; e1[2] = 'L'; e1[3] = 'F';
    e1[4] = 1U; e1[5] = 1U; e1[6] = 1U;
    put_le16(e1 + 18, 243U);
    put_le32(e1 + 0x1C, 52U);
    put_le16(e1 + 0x2A, 32U);
    put_le16(e1 + 0x2C, 1U);
    put_le32(e1 + 52 + 4, 0x1000U);
    put_le32(e1 + 52 + 16, 0x1000U);
    put_le32(e1 + 52 + 24, 0x02000000U);
    build_mbn_v7_hash_seg(e1 + 0x1000, 0x1000U, 7U, 53U, 1, 0U, 1, sub1_oem_arb);

    /* Sub-ELF #2 (ELF64, sw_id=54) at 0x6000 */
    uint8_t *e2 = img + 0x6000;
    e2[0] = 0x7FU; e2[1] = 'E'; e2[2] = 'L'; e2[3] = 'F';
    e2[4] = 2U; e2[5] = 1U; e2[6] = 1U;
    put_le16(e2 + 18, 183U);
    put_le64(e2 + 0x20, 64ULL);
    put_le16(e2 + 0x36, 56U);
    put_le16(e2 + 0x38, 1U);
    put_le32(e2 + 64 + 4, 0x02000000U);
    put_le64(e2 + 64 + 8, 0x1000ULL);
    put_le64(e2 + 64 + 32, 0x1000ULL);
    build_mbn_v7_hash_seg(e2 + 0x1000, 0x1000U, 7U, 54U, 1, sub2_qti_arb, 1, sub2_oem_arb);

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    assert(fd >= 0);
    assert(write(fd, img, sizeof(img)) == (ssize_t)sizeof(img));
    close(fd);
}

static void write_raw_file(const char *path, const void *data, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    assert(fd >= 0);
    assert(write(fd, data, len) == (ssize_t)len);
    close(fd);
}

static void test_single_images(const char *dir)
{
    char p[512], err[256];
    pabl_arb_image_result_t r;

    /* 1. ELF64 with decoy segment before real MBN v7 HASH segment (regression vs arbscan false positive) */
    snprintf(p, sizeof(p), "%s/tz_decoy.img", dir);
    write_synth_elf(p, 1, 1, 0, 7U, 7U, 1, 0U, 1, 2U);
    assert(pabl_arb_scan_path(p, &r, err, sizeof(err)) == 0);
    assert(r.is_elf == 1 && r.parsed == 1 && r.entry_count == 1U);
    assert(r.used_heuristic == 0);
    assert(r.entries[0].sw_id == 7U);
    assert(r.has_oem_arb == 1 && r.max_oem_arb == 2U);
    assert(r.has_qti_arb == 1 && r.max_qti_arb == 0U);

    /* 2. ELF32 (like SM8475/SM8750 abl.elf) */
    snprintf(p, sizeof(p), "%s/abl32.img", dir);
    write_synth_elf(p, 0, 0, 0, 7U, 28U, 0, 0U, 1, 1U);
    assert(pabl_arb_scan_path(p, &r, err, sizeof(err)) == 0);
    assert(r.is_elf == 1 && r.parsed == 1 && r.entry_count == 1U);
    assert(r.entries[0].elf_class == 1U);
    assert(r.entries[0].sw_id == 28U);
    assert(r.max_oem_arb == 1U && r.has_qti_arb == 0);

    /* 3. Multi-ELF xbl container (both sub-ELFs discovered) */
    snprintf(p, sizeof(p), "%s/xbl_multi.img", dir);
    write_synth_multi_elf_xbl(p, 1U, 3U, 2U);
    assert(pabl_arb_scan_path(p, &r, err, sizeof(err)) == 0);
    assert(r.is_elf == 1 && r.parsed == 1 && r.entry_count == 2U);
    assert(r.entries[0].sw_id == 53U && r.entries[0].oem_arb == 1U);
    assert(r.entries[1].sw_id == 54U && r.entries[1].oem_arb == 3U && r.entries[1].qti_arb == 2U);
    assert(r.max_oem_arb == 3U && r.max_qti_arb == 2U);

    /* 4. Tightened heuristic fallback when MI_PBT_HASH_SEGMENT flag is stripped */
    snprintf(p, sizeof(p), "%s/heur_fallback.img", dir);
    write_synth_elf(p, 1, 1, 1, 7U, 37U, 0, 0U, 1, 4U);
    assert(pabl_arb_scan_path(p, &r, err, sizeof(err)) == 0);
    assert(r.is_elf == 1 && r.parsed == 1 && r.used_heuristic == 1);
    assert(r.entries[0].sw_id == 37U && r.max_oem_arb == 4U);

    /* 5. Unsupported MBN v6 reported cleanly as unparseable (no false ARB) */
    snprintf(p, sizeof(p), "%s/mbn_v6.img", dir);
    write_synth_elf(p, 1, 0, 0, 6U, 37U, 0, 0U, 1, 5U);
    assert(pabl_arb_scan_path(p, &r, err, sizeof(err)) == 0);
    assert(r.is_elf == 1 && r.parsed == 0);
    assert(strstr(r.note, "version 6") != NULL);

    /* 6. Non-ELF image (e.g. boot.img) cleanly skipped */
    snprintf(p, sizeof(p), "%s/boot_non_elf.img", dir);
    uint8_t boot_hdr[128];
    memset(boot_hdr, 0, sizeof(boot_hdr));
    memcpy(boot_hdr, "ANDROID!", 8);
    write_raw_file(p, boot_hdr, sizeof(boot_hdr));
    assert(pabl_arb_scan_path(p, &r, err, sizeof(err)) == 0);
    assert(r.is_elf == 0 && r.parsed == 0);
}

static void test_slot_comparison(const char *dir)
{
    char pdir[512], sdir[512], sdir_a[512], p[600], err[256];
    snprintf(pdir, sizeof(pdir), "%s/byname", dir);
    snprintf(sdir, sizeof(sdir), "%s/stock", dir);
    snprintf(sdir_a, sizeof(sdir_a), "%s/slot_a", sdir);
    assert(pabld_mkdir_p(pdir, 0700) == 0);
    assert(pabld_mkdir_p(sdir_a, 0700) == 0);

    /* Active slot _a: xbl_config=0, tz=0, abl(pinned)=0, stock/slot_a/abl=1, xbl=(0,0) */
    snprintf(p, sizeof(p), "%s/xbl_config_a", pdir);
    write_synth_elf(p, 1, 0, 0, 7U, 37U, 0, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/tz_a", pdir);
    write_synth_elf(p, 1, 1, 0, 7U, 7U, 1, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/abl_a", pdir);
    write_synth_elf(p, 0, 0, 0, 7U, 28U, 0, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/abl.img", sdir_a);
    write_synth_elf(p, 0, 0, 0, 7U, 28U, 0, 0U, 1, 1U);
    snprintf(p, sizeof(p), "%s/xbl_a", pdir);
    write_synth_multi_elf_xbl(p, 0U, 1U, 0U);

    /* Case A: Target slot _b matches baseline (abl_b=1 matches stock/slot_a/abl=1 -> NOT an increase!) */
    snprintf(p, sizeof(p), "%s/xbl_config_b", pdir);
    write_synth_elf(p, 1, 0, 0, 7U, 37U, 0, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/tz_b", pdir);
    write_synth_elf(p, 1, 1, 0, 7U, 7U, 1, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/abl_b", pdir);
    write_synth_elf(p, 0, 0, 0, 7U, 28U, 0, 0U, 1, 1U);
    snprintf(p, sizeof(p), "%s/xbl_b", pdir);
    write_synth_multi_elf_xbl(p, 0U, 1U, 0U);

    pabl_arb_compare_report_t rep;
    assert(pabl_arb_compare_slots(0, 1, PABL_ARB_SCOPE_CORE, pdir, sdir, &rep, err, sizeof(err)) == 0);
    assert(rep.scanned_elf_count == 4U && rep.parsed_count == 4U);
    assert(rep.increased_count == 0U && rep.unparseable_count == 0U);
    assert(rep.base_max_arb == 1U && rep.target_max_arb == 1U);

    /* Case B: Target xbl sub-ELF #1 (sw_id=53) bumps 0->1 while sub-ELF #2 stays 1->1 -> MUST CATCH! */
    snprintf(p, sizeof(p), "%s/xbl_b", pdir);
    write_synth_multi_elf_xbl(p, 1U, 1U, 0U);
    assert(pabl_arb_compare_slots(0, 1, PABL_ARB_SCOPE_CORE, pdir, sdir, &rep, err, sizeof(err)) == 0);
    assert(rep.increased_count == 1U);
    int saw_xbl = 0;
    for (size_t i = 0; i < rep.part_count; i++) {
        if (strcmp(rep.parts[i].part_base, "xbl") == 0) {
            saw_xbl = 1;
            assert(rep.parts[i].status == PABL_ARB_PART_INCREASED);
            assert(rep.parts[i].trigger_sw_id == 53U);
            assert(rep.parts[i].trigger_base_arb == 0U && rep.parts[i].trigger_target_arb == 1U);
        }
    }
    assert(saw_xbl == 1);

    /* Case C: Target tz bumps QTI ARB 0->1 while OEM stays 0->0 -> MUST CATCH! */
    snprintf(p, sizeof(p), "%s/xbl_b", pdir);
    write_synth_multi_elf_xbl(p, 0U, 1U, 0U);
    snprintf(p, sizeof(p), "%s/tz_b", pdir);
    write_synth_elf(p, 1, 1, 0, 7U, 7U, 1, 1U, 1, 0U);
    assert(pabl_arb_compare_slots(0, 1, PABL_ARB_SCOPE_CORE, pdir, sdir, &rep, err, sizeof(err)) == 0);
    assert(rep.increased_count == 1U);
    int saw_tz = 0;
    for (size_t i = 0; i < rep.part_count; i++) {
        if (strcmp(rep.parts[i].part_base, "tz") == 0) {
            saw_tz = 1;
            assert(rep.parts[i].status == PABL_ARB_PART_INCREASED);
            assert(strcmp(rep.parts[i].trigger_field, "qti") == 0);
        }
    }
    assert(saw_tz == 1);

    /* Case D: Target xbl_config has unsupported MBN v6 -> reported as unparseable, NOT increased */
    snprintf(p, sizeof(p), "%s/tz_b", pdir);
    write_synth_elf(p, 1, 1, 0, 7U, 7U, 1, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/xbl_config_b", pdir);
    write_synth_elf(p, 1, 0, 0, 6U, 37U, 0, 0U, 1, 9U);
    assert(pabl_arb_compare_slots(0, 1, PABL_ARB_SCOPE_CORE, pdir, sdir, &rep, err, sizeof(err)) == 0);
    assert(rep.increased_count == 0U && rep.unparseable_count == 1U);

    /* Case E: ALL_ELF scope discovers a custom ELF partition not in core list */
    snprintf(p, sizeof(p), "%s/xbl_config_b", pdir);
    write_synth_elf(p, 1, 0, 0, 7U, 37U, 0, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/customfw_a", pdir);
    write_synth_elf(p, 1, 0, 0, 7U, 99U, 0, 0U, 1, 0U);
    snprintf(p, sizeof(p), "%s/customfw_b", pdir);
    write_synth_elf(p, 1, 0, 0, 7U, 99U, 0, 0U, 1, 2U);
    assert(pabl_arb_compare_slots(0, 1, PABL_ARB_SCOPE_ALL_ELF, pdir, sdir, &rep, err, sizeof(err)) == 0);
    assert(rep.scanned_elf_count == 5U && rep.increased_count == 1U);
}

int main(void)
{
    char tmpl[] = "/tmp/pabl_test_arb_XXXXXX";
    char *dir = mkdtemp(tmpl);
    assert(dir != NULL);

    test_single_images(dir);
    test_slot_comparison(dir);

    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
    (void)system(cmd);

    printf("test_arb_scan: ALL TESTS PASSED.\n");
    return 0;
}
