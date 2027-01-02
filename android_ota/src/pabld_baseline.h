#ifndef PABL_PABLD_BASELINE_H
#define PABL_PABLD_BASELINE_H

#include "common.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PABL_DRAIN_STATE_READY          "ready"
#define PABL_DRAIN_STATE_ACTIVE         "active"
#define PABL_DRAIN_STATE_MATCHES_DEVICE "matches_device"
#define PABL_DRAIN_STATE_STALE_FP       "stale_fp"
#define PABL_DRAIN_STATE_PLUGIN_MANAGED "plugin_managed"
#define PABL_DRAIN_STATE_INVALID        "invalid"

typedef struct {
    char    part_base[32];
    char    stock_path[PATH_MAX];
    char    stock_sha256[65];
    uint8_t stock_sha_bytes[32];
    int     stock_ok;
    int     stock_clean;
    int     fp_mismatch;
    int     part_exists;
    int     shadow_active;
    int     matches_device;
    char    state[32];
    char    reason[160];
} pabld_drain_shadow_info_t;

/* Baseline & pinned metadata persistence */
void pabld_write_baseline_meta_at(const char *stock_dir, int slot,
                                  const char *state, const char *source, const char *fp);
void pabld_write_baseline_meta(int slot, const char *state, const char *source, const char *fp);
int  pabld_read_baseline_meta_at(const char *stock_dir, int slot,
                                 char *out_state, size_t s_sz,
                                 char *out_src, size_t src_sz,
                                 char *out_fp, size_t fp_sz);
int  pabld_read_baseline_meta(int slot,
                              char *out_state, size_t s_sz,
                              char *out_src, size_t src_sz,
                              char *out_fp, size_t fp_sz);
int  pabld_seal_pending_baseline_fingerprint_at(const char *stock_dir, int slot,
                                                const char *live_fp);
int  pabld_seal_pending_baseline_fingerprint(int slot);
int  pabld_baseline_fp_is_mismatched(const char *meta_fp, const char *live_fp);
size_t pabld_prune_unpinned_stock_slot_at(const char *stock_dir, int slot,
                                          const char *const *pinned_names,
                                          size_t pinned_cnt);
size_t pabld_scan_unpinned_stock_slot_at(const char *stock_dir,
                                         const char *pinned_dir,
                                         int slot,
                                         const char *const *pinned_names,
                                         size_t pinned_cnt,
                                         const char *live_fp_opt,
                                         int fast_sidecar,
                                         pabld_drain_shadow_info_t *out,
                                         size_t max_out);
int  pabld_read_drain_state_for_part_at(const char *state_path, const char *part_base,
                                        char *out_state, size_t state_sz,
                                        char *out_loop, size_t loop_sz);

void pabld_write_pinned_meta_at(const char *pinned_dir, const char *source, int captured_slot);
void pabld_write_pinned_meta(const char *source, int captured_slot);
int  pabld_read_pinned_meta_at(const char *pinned_dir,
                               char *out_src, size_t src_sz,
                               char *out_slot, size_t slot_sz);
int  pabld_read_pinned_meta(char *out_src, size_t src_sz, char *out_slot, size_t slot_sz);

/* Error state tracking & formatting */
void pabld_sanitize_last_error_msg(const char *err_msg, char *out, size_t out_sz);
void pabld_clear_last_error(void);
void pabld_record_last_error(const char *err_msg);
int  pabld_read_last_error(char *out, size_t out_sz);

/* Baseline cleanliness & active boot inspection */
int  pabld_is_single_pinned_stock_clean_at(const char *stock_dir, const char *pinned_dir,
                                           int slot, const char *part_base,
                                           int fast_sidecar,
                                           const uint8_t *opt_stock_sha, int has_stock_sha,
                                           const uint8_t *opt_pinned_sha, int has_pinned_sha,
                                           char *reason_buf, size_t reason_sz);
int  pabld_is_single_pinned_stock_clean_ex(int slot, const char *part_base,
                                           int fast_sidecar,
                                           const uint8_t *opt_stock_sha, int has_stock_sha,
                                           const uint8_t *opt_pinned_sha, int has_pinned_sha,
                                           char *reason_buf, size_t reason_sz);
int  pabld_is_single_pinned_stock_clean(int slot, const char *part_base,
                                        char *reason_buf, size_t reason_sz);
int  pabld_is_stock_baseline_clean(int slot, char *reason_buf, size_t reason_sz);
int  pabld_check_all_pinned_ready(void);
void pabld_inspect_active_boot_state(int slot, int *out_has_pabl, int *out_boot_ok,
                                     const char **out_desc);

/* module.prop status description formatting & atomic rewrite */
int  pabld_eval_vbh_badge_ok(int active_slot, const char *migrated_slot_opt,
                             const void *vbh_store_opt, int store_state,
                             const char *live_digest, const char *live_verity);
void pabld_format_module_prop_description(int slot, int has_pabl, int baseline_ok, int pinned_ok,
                                          int vbh_ok, int fw_update_avail,
                                          int has_err, const char *err_txt,
                                          const char *migrated_slot_opt,
                                          char *out_desc, size_t out_sz);
int  pabld_rewrite_module_prop_description_file(const char *prop_path, const char *new_desc);
void pabld_update_module_prop_description(const char *migrated_slot_opt);

/* Pinned capture, clean stock validation & KSUD init_boot restore */
int pabld_capture_pinned_from_active(int force, int quiet);
int pabld_check_clean_stock_candidate_at(const char *pinned_dir, int slot, int active_slot,
                                         const char *part_base, const char *src_path,
                                         int native_noavb, int check_live_dev,
                                         char *err, size_t err_sz);
int pabld_find_restored_img_in_dir(const char *dir_path, const char *preferred_name,
                                   char *out_path, size_t out_sz);
int pabld_restore_init_boot_shadow(int slot, int force, char *out_sha_hex, size_t sha_sz,
                                   char *err, size_t err_sz);

/* Baseline & boot verification CLI commands */
int pabld_cmd_verify_boot(const char *path);
int pabld_cmd_init_baseline(int argc, char **argv);
int pabld_cmd_restore_init_boot(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* PABL_PABLD_BASELINE_H */
