#ifndef PABL_ARB_SCAN_H
#define PABL_ARB_SCAN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PABL_ARB_MAX_SUBELFS      8U
#define PABL_ARB_MAX_COMPARE_PARTS 64U

#define PABL_ARB_EXIT_OK          0
#define PABL_ARB_EXIT_INCREASED   10
#define PABL_ARB_EXIT_UNPARSEABLE 11

typedef enum {
    PABL_ARB_SCOPE_CORE = 0,
    PABL_ARB_SCOPE_ALL_ELF = 1
} pabl_arb_scope_t;

typedef enum {
    PABL_ARB_PART_SKIPPED = 0,
    PABL_ARB_PART_OK = 1,
    PABL_ARB_PART_INCREASED = 2,
    PABL_ARB_PART_UNPARSEABLE = 3,
    PABL_ARB_PART_NO_BASELINE = 4
} pabl_arb_part_status_t;

typedef struct {
    uint64_t elf_offset;
    uint8_t  elf_class;       /* 1 = ELF32, 2 = ELF64 */
    uint16_t elf_machine;
    uint64_t hash_seg_offset; /* Absolute offset in image */
    uint64_t hash_seg_size;
    uint32_t mbn_version;     /* e.g. 7 */
    int      via_heuristic;   /* 0 = MI_PBT_HASH_SEGMENT, 1 = bounded heuristic */
    int      has_sw_id;
    uint32_t sw_id;
    uint32_t secondary_sw_id;
    int      has_oem_md;
    uint32_t oem_major;
    uint32_t oem_minor;
    uint32_t oem_arb;
    int      has_qti_md;
    uint32_t qti_major;
    uint32_t qti_minor;
    uint32_t qti_arb;
} pabl_arb_entry_t;

typedef struct {
    int              is_elf;
    int              parsed;
    size_t           entry_count;
    pabl_arb_entry_t entries[PABL_ARB_MAX_SUBELFS];
    int              has_oem_arb;
    uint32_t         max_oem_arb;
    int              has_qti_arb;
    uint32_t         max_qti_arb;
    uint32_t         mbn_version;
    int              used_heuristic;
    char             note[160];
} pabl_arb_image_result_t;

typedef struct {
    char                   part_base[32];
    pabl_arb_part_status_t status;
    int                    used_stock_baseline;
    int                    has_base_oem;
    uint32_t               base_oem_arb;
    int                    has_target_oem;
    uint32_t               target_oem_arb;
    int                    has_base_qti;
    uint32_t               base_qti_arb;
    int                    has_target_qti;
    uint32_t               target_qti_arb;
    uint32_t               trigger_sw_id;
    char                   trigger_field[16]; /* "oem" or "qti" */
    uint32_t               trigger_base_arb;
    uint32_t               trigger_target_arb;
    char                   detail[160];
} pabl_arb_part_compare_t;

typedef struct {
    int                     active_slot;
    int                     target_slot;
    pabl_arb_scope_t        scope;
    size_t                  part_count;
    pabl_arb_part_compare_t parts[PABL_ARB_MAX_COMPARE_PARTS];
    size_t                  scanned_elf_count;
    size_t                  parsed_count;
    size_t                  increased_count;
    size_t                  unparseable_count;
    size_t                  no_baseline_count;
    int                     has_base_max;
    uint32_t                base_max_arb;
    int                     has_target_max;
    uint32_t                target_max_arb;
} pabl_arb_compare_report_t;

/* Scan a single file descriptor or file/block-device path for Qualcomm MBN ARB metadata.
 * Returns 0 on I/O success (check out->is_elf and out->parsed), -1 on open/stat/read failure. */
int pabl_arb_scan_fd(int fd, pabl_arb_image_result_t *out, char *err, size_t err_sz);
int pabl_arb_scan_path(const char *path, pabl_arb_image_result_t *out, char *err, size_t err_sz);

/* Compare ARB metadata between two already-parsed images (baseline vs target). */
void pabl_arb_compare_images(const char *part_base,
                             const pabl_arb_image_result_t *active_img,
                             const pabl_arb_image_result_t *stock_img_opt,
                             const pabl_arb_image_result_t *target_img,
                             pabl_arb_part_compare_t *out);

/* Scan and compare active_slot vs target_slot partitions (plus optional stock/ baseline).
 * Returns 0 on success (inspect report->increased_count / unparseable_count), -1 on fatal error. */
int pabl_arb_compare_slots(int active_slot,
                           int target_slot,
                           pabl_arb_scope_t scope,
                           const char *part_dir_opt,
                           const char *stock_dir_opt,
                           pabl_arb_compare_report_t *out_report,
                           char *err,
                           size_t err_sz);

/* Scan a single slot's baseline ARB levels (combining physical slot + stock/ archive). */
int pabl_arb_scan_slot_baseline(int slot,
                                pabl_arb_scope_t scope,
                                const char *part_dir_opt,
                                const char *stock_dir_opt,
                                pabl_arb_compare_report_t *out_report,
                                char *err,
                                size_t err_sz);

/* CLI entrypoint: pabld scan-arb ... */
int pabld_cmd_scan_arb(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* PABL_ARB_SCAN_H */
