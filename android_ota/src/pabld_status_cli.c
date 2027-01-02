#define _GNU_SOURCE
#include "pabld_status_cli.h"
#include "common.h"
#include "noavb_vbh_capture.h"
#include "pabld_baseline.h"
#include "pabld_config.h"
#include "pabld_misc_ops.h"
#include "pabld_ota.h"
#include "pabld_plugin_cli.h"
#include "pabld_util.h"
#include "plugin_mgr.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

int pabld_cmd_config_set_url(const char *url)
{
    char err[256] = {0};
    if (pabld_validate_manifest_url(url, err, sizeof(err)) != 0) {
        fprintf(stderr, "config-set-url: %s\n", err);
        return 1;
    }
    pabld_ensure_dirs();
    const char *keys[] = { "update_manifest_url" };
    const char *vals[] = { url };
    if (pabld_update_config_kv_batch(PABL_CONFIG_PATH, keys, vals, 1, err, sizeof(err)) != 0) {
        fprintf(stderr, "config-set-url: %s\n", err);
        return 1;
    }
    printf("OK: update_manifest_url=%s\n", url);
    return 0;
}

void pabld_emit_config_json_body(const char *cfg_path, int cfg_exists, int slot)
{
    pabld_config_t *cfg = pabld_cfg();
    char ksud_path[PATH_MAX] = {0};
    int ksud_avail = (pabld_resolve_ksud_path(ksud_path, sizeof(ksud_path)) == 0);
    char detected_kmi[64] = {0};
    if (ksud_avail) {
        char kerr[128] = {0};
        char saved_kmi[64];
        snprintf(saved_kmi, sizeof(saved_kmi), "%s", cfg->ksud_kmi);
        snprintf(cfg->ksud_kmi, sizeof(cfg->ksud_kmi), "auto");
        if (pabld_detect_ksud_kmi(ksud_path, detected_kmi, sizeof(detected_kmi), kerr, sizeof(kerr)) != 0) {
            detected_kmi[0] = '\0';
        }
        snprintf(cfg->ksud_kmi, sizeof(cfg->ksud_kmi), "%s", saved_kmi);
    }

    int init_boot_exists = pabld_part_exists_on_device("init_boot", slot);
    int ib_stock_present = 0;
    char ib_stock_sha[65] = {0};
    if (slot >= 0) {
        char ib_path[PATH_MAX];
        snprintf(ib_path, sizeof(ib_path), "%s/%s/init_boot.img",
                 PABL_STOCK_DIR, pabld_slot_name(slot));
        uint8_t sha[32];
        char err[128] = {0};
        if (access(ib_path, R_OK) == 0 &&
            pabld_read_cached_sha256_fast(ib_path, sha, err, sizeof(err)) == 0) {
            ib_stock_present = 1;
            pabl_sha256_hex(sha, ib_stock_sha);
        }
    }

    int recovery_exists = pabld_part_exists_on_device("recovery", slot);
    int rec_pinned_present = 0;
    char rec_pinned_sha[65] = {0};
    {
        char rp[PATH_MAX];
        snprintf(rp, sizeof(rp), "%s/recovery.img", PABL_PINNED_DIR);
        uint8_t sha[32];
        char err[128] = {0};
        if (access(rp, R_OK) == 0 &&
            pabld_read_cached_sha256_fast(rp, sha, err, sizeof(err)) == 0) {
            rec_pinned_present = 1;
            pabl_sha256_hex(sha, rec_pinned_sha);
        }
    }
    int rec_stock_present = 0;
    char rec_stock_sha[65] = {0};
    if (slot >= 0) {
        char rs[PATH_MAX];
        snprintf(rs, sizeof(rs), "%s/%s/recovery.img",
                 PABL_STOCK_DIR, pabld_slot_name(slot));
        uint8_t sha[32];
        char err[128] = {0};
        if (access(rs, R_OK) == 0 &&
            pabld_read_cached_sha256_fast(rs, sha, err, sizeof(err)) == 0) {
            rec_stock_present = 1;
            pabl_sha256_hex(sha, rec_stock_sha);
        }
    }

    static const char *const presets[] = { "abl", "xbl", "recovery", "vendor_boot", "dtbo" };
    const size_t num_presets = sizeof(presets) / sizeof(presets[0]);

    pabld_drain_shadow_info_t drains[MAX_PINNED_PARTS];
    size_t drain_cnt = 0;
    if (slot == 0 || slot == 1) {
        const char *pinned_names[MAX_PINNED_PARTS];
        size_t pinned_cnt = (cfg->pinned_count < MAX_PINNED_PARTS) ? cfg->pinned_count : MAX_PINNED_PARTS;
        for (size_t i = 0; i < pinned_cnt; i++) {
            pinned_names[i] = cfg->pinned[i].part_base;
        }
        char live_fp[256] = {0};
        pabld_get_build_fingerprint(live_fp, sizeof(live_fp));
        drain_cnt = pabld_scan_unpinned_stock_slot_at(
            PABL_STOCK_DIR, PABL_PINNED_DIR, slot,
            pinned_names, pinned_cnt, live_fp, 1,
            drains, MAX_PINNED_PARTS);
        for (size_t i = 0; i < drain_cnt; i++) {
            drains[i].part_exists = pabld_part_exists_on_device(drains[i].part_base, slot);
            char rt_state[32] = {0}, rt_loop[96] = {0};
            if (pabld_read_drain_state_for_part_at(PABL_DRAIN_STATE_PATH, drains[i].part_base,
                                                   rt_state, sizeof(rt_state),
                                                   rt_loop, sizeof(rt_loop)) == 0) {
                if (strcmp(rt_state, PABL_DRAIN_STATE_ACTIVE) == 0) {
                    drains[i].shadow_active = 1;
                    snprintf(drains[i].state, sizeof(drains[i].state), "%s", PABL_DRAIN_STATE_ACTIVE);
                } else if (strcmp(rt_state, PABL_DRAIN_STATE_MATCHES_DEVICE) == 0) {
                    drains[i].matches_device = 1;
                    snprintf(drains[i].state, sizeof(drains[i].state), "%s", PABL_DRAIN_STATE_MATCHES_DEVICE);
                } else if (strcmp(rt_state, PABL_DRAIN_STATE_PLUGIN_MANAGED) == 0) {
                    snprintf(drains[i].state, sizeof(drains[i].state), "%s", PABL_DRAIN_STATE_PLUGIN_MANAGED);
                } else if (strcmp(rt_state, PABL_DRAIN_STATE_STALE_FP) == 0) {
                    drains[i].fp_mismatch = 1;
                    drains[i].stock_clean = 0;
                    snprintf(drains[i].state, sizeof(drains[i].state), "%s", PABL_DRAIN_STATE_STALE_FP);
                    snprintf(drains[i].reason, sizeof(drains[i].reason), "STALE (build fingerprint mismatch)");
                } else if (strcmp(rt_state, PABL_DRAIN_STATE_INVALID) == 0) {
                    snprintf(drains[i].state, sizeof(drains[i].state), "%s", PABL_DRAIN_STATE_INVALID);
                }
            }
        }
    }

    printf("{");
    printf("\"config_path\":"); pabld_print_json_escaped(cfg_path); printf(",");
    printf("\"config_exists\":%s,", cfg_exists ? "true" : "false");
    printf("\"active_slot\":"); pabld_print_json_escaped((slot >= 0) ? pabld_slot_suffix(slot) : "unknown"); printf(",");
    printf("\"pinned_partitions\":[");
    for (size_t i = 0; i < cfg->pinned_count; i++) {
        if (i > 0) putchar(',');
        pabld_print_json_escaped(cfg->pinned[i].part_base);
    }
    printf("],");
    printf("\"pinned_details\":[");
    for (size_t i = 0; i < cfg->pinned_count; i++) {
        const char *pb = cfg->pinned[i].part_base;
        char ppath[PATH_MAX];
        snprintf(ppath, sizeof(ppath), "%s/%s.img", PABL_PINNED_DIR, pb);
        uint8_t psha[32];
        char perr[128] = {0};
        int p_ok = (access(ppath, R_OK) == 0 &&
                    pabld_read_cached_sha256_fast(ppath, psha, perr, sizeof(perr)) == 0);
        char phex[65] = {0};
        if (p_ok) pabl_sha256_hex(psha, phex);

        int s_ok = 0;
        int s_clean = 0;
        char s_reason[128] = "unknown";
        if (slot >= 0) {
            char spath[PATH_MAX];
            snprintf(spath, sizeof(spath), "%s/%s/%s.img",
                     PABL_STOCK_DIR, pabld_slot_name(slot), pb);
            uint8_t ssha[32];
            char serr[128] = {0};
            s_ok = (access(spath, R_OK) == 0 &&
                    pabld_read_cached_sha256_fast(spath, ssha, serr, sizeof(serr)) == 0);
            s_clean = pabld_is_single_pinned_stock_clean_ex(slot, pb, 1,
                                                            ssha, s_ok,
                                                            psha, p_ok,
                                                            s_reason, sizeof(s_reason));
        }
        int exists = pabld_part_exists_on_device(pb, slot);

        if (i > 0) putchar(',');
        printf("{");
        printf("\"name\":"); pabld_print_json_escaped(pb); printf(",");
        printf("\"pinned_ok\":%s,", p_ok ? "true" : "false");
        printf("\"pinned_sha256\":"); pabld_print_json_escaped(phex); printf(",");
        printf("\"stock_ok\":%s,", s_ok ? "true" : "false");
        printf("\"stock_clean\":%s,", s_clean ? "true" : "false");
        printf("\"stock_reason\":"); pabld_print_json_escaped(s_reason); printf(",");
        printf("\"part_exists\":%s", exists ? "true" : "false");
        printf("}");
    }
    printf("],");
    printf("\"drain_shadows\":[");
    for (size_t i = 0; i < drain_cnt; i++) {
        const pabld_drain_shadow_info_t *dr = &drains[i];
        if (i > 0) putchar(',');
        printf("{");
        printf("\"name\":"); pabld_print_json_escaped(dr->part_base); printf(",");
        printf("\"state\":"); pabld_print_json_escaped(dr->state); printf(",");
        printf("\"shadow_active\":%s,", dr->shadow_active ? "true" : "false");
        printf("\"matches_device\":%s,", dr->matches_device ? "true" : "false");
        printf("\"stock_ok\":%s,", dr->stock_ok ? "true" : "false");
        printf("\"stock_clean\":%s,", dr->stock_clean ? "true" : "false");
        printf("\"fp_mismatch\":%s,", dr->fp_mismatch ? "true" : "false");
        printf("\"part_exists\":%s,", dr->part_exists ? "true" : "false");
        printf("\"stock_sha256\":"); pabld_print_json_escaped(dr->stock_sha256); printf(",");
        printf("\"stock_reason\":"); pabld_print_json_escaped(dr->reason);
        printf("}");
    }
    printf("],");
    printf("\"available_presets\":{");
    for (size_t i = 0; i < num_presets; i++) {
        if (i > 0) putchar(',');
        pabld_print_json_escaped(presets[i]);
        printf(":%s", pabld_part_exists_on_device(presets[i], slot) ? "true" : "false");
    }
    printf("},");
    printf("\"ksud_restore_init_boot\":%s,", cfg->ksud_restore_init_boot ? "true" : "false");
    printf("\"ksud_patch_ota\":%s,", cfg->ksud_patch_ota ? "true" : "false");
    printf("\"ksud_kmi\":"); pabld_print_json_escaped(cfg->ksud_kmi); printf(",");
    printf("\"ksud_available\":%s,", ksud_avail ? "true" : "false");
    printf("\"ksud_path\":"); pabld_print_json_escaped(ksud_path); printf(",");
    printf("\"detected_kmi\":"); pabld_print_json_escaped(detected_kmi); printf(",");
    printf("\"init_boot_exists\":%s,", init_boot_exists ? "true" : "false");
    printf("\"init_boot_stock_present\":%s,", ib_stock_present ? "true" : "false");
    printf("\"init_boot_stock_sha256\":"); pabld_print_json_escaped(ib_stock_sha); printf(",");
    printf("\"recovery_exists\":%s,", recovery_exists ? "true" : "false");
    printf("\"recovery_pinned_present\":%s,", rec_pinned_present ? "true" : "false");
    printf("\"recovery_pinned_sha256\":"); pabld_print_json_escaped(rec_pinned_sha); printf(",");
    printf("\"recovery_stock_present\":%s,", rec_stock_present ? "true" : "false");
    printf("\"recovery_stock_sha256\":"); pabld_print_json_escaped(rec_stock_sha); printf(",");
    printf("\"check_oem_pubkey\":%s,", cfg->check_oem_pubkey ? "true" : "false");
    printf("\"use_pinned_pabl_fb\":%s,", cfg->use_pinned_pabl_fb ? "true" : "false");
    printf("\"locale\":"); pabld_print_json_escaped(cfg->locale[0] ? cfg->locale : "auto"); printf(",");
    printf("\"effective_locale\":"); pabld_print_json_escaped(pabld_get_effective_locale()); printf(",");
    printf("\"manifest_url\":"); pabld_print_json_escaped(cfg->update_manifest_url); printf(",");
    printf("\"plugins\":"); pabld_emit_plugins_json_array();
    printf("}");
}

int pabld_cmd_locale(int argc, char **argv)
{
    char def_path[PATH_MAX];
    pabld_default_config_path(def_path, sizeof(def_path));
    const char *cfg_path = def_path;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--config-file") == 0 && i + 1 < argc) {
            cfg_path = argv[++i];
        } else {
            fprintf(stderr, "Usage: %s locale [--config-file <path>]\n", argv[0]);
            return 1;
        }
    }
    pabld_refresh_locale_from_config(cfg_path);
    printf("%s\n", pabld_get_effective_locale());
    return 0;
}

int pabld_cmd_config_get(int argc, char **argv)
{
    int json_out = 0;
    char def_path[PATH_MAX];
    pabld_default_config_path(def_path, sizeof(def_path));
    const char *cfg_path = def_path;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0) {
            json_out = 1;
        } else if (strcmp(argv[i], "--config-file") == 0 && i + 1 < argc) {
            cfg_path = argv[++i];
        } else {
            fprintf(stderr, "Usage: %s config-get [--json] [--config-file <path>]\n", argv[0]);
            return 1;
        }
    }

    pabld_load_config_from_path(cfg_path);
    int cfg_exists = (access(cfg_path, R_OK) == 0);
    int slot = pabld_detect_active_slot();

    if (json_out) {
        pabld_emit_config_json_body(cfg_path, cfg_exists, slot);
        putchar('\n');
        return 0;
    }

    pabld_config_t *cfg = pabld_cfg();
    char ksud_path[PATH_MAX] = {0};
    int ksud_avail = (pabld_resolve_ksud_path(ksud_path, sizeof(ksud_path)) == 0);
    char detected_kmi[64] = {0};
    if (ksud_avail) {
        char kerr[128] = {0};
        char saved_kmi[64];
        snprintf(saved_kmi, sizeof(saved_kmi), "%s", cfg->ksud_kmi);
        snprintf(cfg->ksud_kmi, sizeof(cfg->ksud_kmi), "auto");
        if (pabld_detect_ksud_kmi(ksud_path, detected_kmi, sizeof(detected_kmi), kerr, sizeof(kerr)) != 0) {
            detected_kmi[0] = '\0';
        }
        snprintf(cfg->ksud_kmi, sizeof(cfg->ksud_kmi), "%s", saved_kmi);
    }

    printf("Config File            : %s (%s)\n", cfg_path, cfg_exists ? "present" : "using defaults");
    printf("Pinned Partitions      :");
    if (cfg->pinned_count == 0) {
        printf(" none");
    } else {
        for (size_t i = 0; i < cfg->pinned_count; i++) {
            printf(" %s", cfg->pinned[i].part_base);
        }
    }
    printf("\n");
    if (slot == 0 || slot == 1) {
        const char *pinned_names[MAX_PINNED_PARTS];
        size_t pinned_cnt = (cfg->pinned_count < MAX_PINNED_PARTS) ? cfg->pinned_count : MAX_PINNED_PARTS;
        for (size_t i = 0; i < pinned_cnt; i++) {
            pinned_names[i] = cfg->pinned[i].part_base;
        }
        char live_fp[256] = {0};
        pabld_get_build_fingerprint(live_fp, sizeof(live_fp));
        pabld_drain_shadow_info_t drains[MAX_PINNED_PARTS];
        size_t drain_cnt = pabld_scan_unpinned_stock_slot_at(
            PABL_STOCK_DIR, PABL_PINNED_DIR, slot,
            pinned_names, pinned_cnt, live_fp, 1,
            drains, MAX_PINNED_PARTS);
        if (drain_cnt > 0) {
            printf("Unpinned Drain Shadows :");
            for (size_t i = 0; i < drain_cnt; i++) {
                char rt_state[32] = {0};
                const char *st = drains[i].state;
                if (pabld_read_drain_state_for_part_at(PABL_DRAIN_STATE_PATH, drains[i].part_base,
                                                       rt_state, sizeof(rt_state), NULL, 0) == 0 &&
                    rt_state[0]) {
                    st = rt_state;
                }
                printf(" %s(%s)", drains[i].part_base, st);
            }
            printf("\n");
        }
    }
    printf("KSUD Restore init_boot : %d (RO shadow auto-export)\n", cfg->ksud_restore_init_boot ? 1 : 0);
    printf("KSUD Patch OTA         : %d (kmi=%s, detected=%s)\n",
           cfg->ksud_patch_ota ? 1 : 0, cfg->ksud_kmi,
           detected_kmi[0] ? detected_kmi : "unknown");
    printf("Locale                 : %s (effective=%s)\n",
           cfg->locale[0] ? cfg->locale : "auto", pabld_get_effective_locale());
    printf("Manifest URL           : %s\n", cfg->update_manifest_url);
    return 0;
}

static void emit_status_report(FILE *out);

int pabld_cmd_webui_init(int argc, char **argv)
{
    char def_path[PATH_MAX];
    pabld_default_config_path(def_path, sizeof(def_path));
    const char *cfg_path = def_path;
    const char *misc_override = NULL;
    int include_vbh = 1;
    int include_status = 0;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0) {
            /* always JSON */
        } else if (strcmp(argv[i], "--include-status") == 0) {
            include_status = 1;
        } else if (strcmp(argv[i], "--no-vbh") == 0) {
            include_vbh = 0;
        } else if (strcmp(argv[i], "--config-file") == 0 && i + 1 < argc) {
            cfg_path = argv[++i];
        } else if (strcmp(argv[i], "--misc-file") == 0 && i + 1 < argc) {
            misc_override = argv[++i];
        } else {
            fprintf(stderr,
                    "Usage: %s webui-init [--json] [--include-status] [--no-vbh] "
                    "[--config-file <path>] [--misc-file <path>]\n",
                    argv[0]);
            return 1;
        }
    }

    pabld_load_config_from_path(cfg_path);
    int cfg_exists = (access(cfg_path, R_OK) == 0);
    int slot = pabld_detect_active_slot();

    printf("{\"capabilities\":{\"vbh\":true,\"include_status\":true,"
           "\"plugins_batch\":true,\"daemon_batch\":true,\"async_reload\":true,\"locale\":true},\"state\":");
    (void)pabld_emit_update_hint_json_body(misc_override, slot);
    printf(",\"config\":");
    pabld_emit_config_json_body(cfg_path, cfg_exists, slot);
    if (include_vbh) {
        pabl_vbh_rebuild_info_t vinfo;
        if (pabld_inspect_vbh_rebuild(slot, NULL, NULL, misc_override, NULL,
                                      &vinfo, NULL, 0, NULL) == 0) {
            printf(",\"vbh\":");
            pabld_emit_vbh_rebuild_json_body("dry-run", 1, "", &vinfo);
        }
    }
    if (include_status) {
        char *st_buf = NULL;
        size_t st_len = 0;
        FILE *ms = open_memstream(&st_buf, &st_len);
        if (ms) {
            emit_status_report(ms);
            fclose(ms);
            printf(",\"status_text\":");
            pabld_print_json_escaped(st_buf ? st_buf : "");
            free(st_buf);
        }
    }
    printf("}\n");
    return 0;
}

int pabld_cmd_list_dir(int argc, char **argv)
{
    int json_out = 0;
    int show_all = 0;
    const char *ext_filter = ".img";
    const char *req_arg = NULL;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0) {
            json_out = 1;
        } else if (strcmp(argv[i], "--all") == 0) {
            show_all = 1;
        } else if (strcmp(argv[i], "--ext") == 0 && i + 1 < argc) {
            ext_filter = argv[++i];
            if (ext_filter[0] != '.' || strlen(ext_filter) > 16U) {
                fprintf(stderr, "list-dir: invalid --ext '%s'\n", ext_filter);
                return 1;
            }
        } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            fprintf(stderr, "Usage: %s list-dir [--json] [--all] [--ext <.ext>] [path]\n", argv[0]);
            return 1;
        } else if (!req_arg) {
            req_arg = argv[i];
        } else {
            fprintf(stderr, "Usage: %s list-dir [--json] [--all] [--ext <.ext>] [path]\n", argv[0]);
            return 1;
        }
    }

    char raw_path[PATH_MAX];
    if (!req_arg || !req_arg[0]) {
        static const char *const defaults[] = {
            "/storage/emulated/0/Download",
            "/storage/emulated/0",
            "/sdcard/Download",
            "/sdcard",
            "/data/local/tmp"
        };
        raw_path[0] = '\0';
        for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
            if (pabld_is_dir_path(defaults[i])) {
                snprintf(raw_path, sizeof(raw_path), "%s", defaults[i]);
                break;
            }
        }
        if (!raw_path[0]) {
            snprintf(raw_path, sizeof(raw_path), "/");
        }
    } else {
        if (req_arg[0] != '/') {
            fprintf(stderr, "list-dir: path must be absolute: %s\n", req_arg);
            return 1;
        }
        if (snprintf(raw_path, sizeof(raw_path), "%s", req_arg) >= (int)sizeof(raw_path)) {
            fprintf(stderr, "list-dir: path too long\n");
            return 1;
        }
    }
    pabld_strip_trailing_slashes(raw_path);

    int has_media0 = pabld_is_dir_path("/data/media/0");
    int has_emul0 = pabld_is_dir_path("/storage/emulated/0");
    char scan_input[PATH_MAX];
    const char *suffix = NULL;
    if (has_media0 && pabld_path_matches_prefix(raw_path, "/sdcard", &suffix)) {
        if (snprintf(scan_input, sizeof(scan_input), "/data/media/0%s", suffix) >= (int)sizeof(scan_input)) {
            fprintf(stderr, "list-dir: path too long\n");
            return 1;
        }
    } else if (has_media0 && pabld_path_matches_prefix(raw_path, "/storage/emulated/0", &suffix)) {
        if (snprintf(scan_input, sizeof(scan_input), "/data/media/0%s", suffix) >= (int)sizeof(scan_input)) {
            fprintf(stderr, "list-dir: path too long\n");
            return 1;
        }
    } else {
        snprintf(scan_input, sizeof(scan_input), "%s", raw_path);
    }

    char real_scan[PATH_MAX];
    if (realpath(scan_input, real_scan) == NULL) {
        fprintf(stderr, "list-dir: cannot resolve '%s': %s\n",
                req_arg ? req_arg : scan_input, strerror(errno));
        return 1;
    }
    pabld_strip_trailing_slashes(real_scan);

    struct stat root_st;
    if (stat(real_scan, &root_st) != 0 || !S_ISDIR(root_st.st_mode)) {
        fprintf(stderr, "list-dir: not a directory: %s\n", req_arg ? req_arg : real_scan);
        return 1;
    }

    char display_path[PATH_MAX];
    if (has_emul0 && pabld_path_matches_prefix(real_scan, "/data/media/0", &suffix)) {
        if (snprintf(display_path, sizeof(display_path), "/storage/emulated/0%s", suffix) >= (int)sizeof(display_path)) {
            snprintf(display_path, sizeof(display_path), "%s", real_scan);
        }
    } else {
        snprintf(display_path, sizeof(display_path), "%s", real_scan);
    }
    pabld_strip_trailing_slashes(display_path);

    char parent_path[PATH_MAX];
    if (strcmp(display_path, "/") == 0) {
        parent_path[0] = '\0';
    } else {
        snprintf(parent_path, sizeof(parent_path), "%s", display_path);
        char *slash = strrchr(parent_path, '/');
        if (!slash) {
            parent_path[0] = '\0';
        } else if (slash == parent_path) {
            parent_path[1] = '\0';
        } else {
            *slash = '\0';
        }
    }

    DIR *d = opendir(real_scan);
    if (!d) {
        fprintf(stderr, "list-dir: opendir '%s' failed: %s\n", display_path, strerror(errno));
        return 1;
    }

    static const size_t MAX_COLLECT = 2048U;
    static const size_t MAX_EMIT = 500U;
    size_t cap = 64U;
    size_t count = 0;
    size_t total_matched = 0;
    size_t skipped = 0;
    pabld_list_dir_ent_t *ents = (pabld_list_dir_ent_t *)malloc(cap * sizeof(*ents));
    if (!ents) {
        closedir(d);
        fprintf(stderr, "list-dir: oom\n");
        return 1;
    }

    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *name = de->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
        if (!show_all && name[0] == '.') {
            skipped++;
            continue;
        }
        size_t nlen = strlen(name);
        if (nlen >= sizeof(ents[0].name)) {
            skipped++;
            continue;
        }

        int is_dir = 0;
        uint64_t fsize = 0;
        int64_t fmtime = 0;
        char child[PATH_MAX];
        int cn;
        if (strcmp(real_scan, "/") == 0) {
            cn = snprintf(child, sizeof(child), "/%s", name);
        } else {
            cn = snprintf(child, sizeof(child), "%s/%s", real_scan, name);
        }
        if (cn <= 0 || (size_t)cn >= sizeof(child)) {
            skipped++;
            continue;
        }

#ifdef DT_REG
        if (de->d_type == DT_REG) {
            if (!show_all && !pabld_has_file_ext(name, ext_filter)) {
                skipped++;
                continue;
            }
            struct stat cst;
            if (stat(child, &cst) != 0) {
                skipped++;
                continue;
            }
            is_dir = 0;
            fsize = (uint64_t)cst.st_size;
            fmtime = (int64_t)cst.st_mtime;
        } else if (de->d_type == DT_DIR) {
            struct stat cst;
            if (stat(child, &cst) == 0) {
                fmtime = (int64_t)cst.st_mtime;
            }
            is_dir = 1;
        } else
#endif
        {
            struct stat cst;
            if (stat(child, &cst) != 0) {
                skipped++;
                continue;
            }
            if (S_ISDIR(cst.st_mode)) {
                is_dir = 1;
                fmtime = (int64_t)cst.st_mtime;
            } else if (S_ISREG(cst.st_mode)) {
                if (!show_all && !pabld_has_file_ext(name, ext_filter)) {
                    skipped++;
                    continue;
                }
                is_dir = 0;
                fsize = (uint64_t)cst.st_size;
                fmtime = (int64_t)cst.st_mtime;
            } else {
                skipped++;
                continue;
            }
        }

        total_matched++;
        if (count < MAX_COLLECT) {
            if (count >= cap) {
                size_t ncap = cap * 2U;
                if (ncap > MAX_COLLECT) ncap = MAX_COLLECT;
                pabld_list_dir_ent_t *ne = (pabld_list_dir_ent_t *)realloc(ents, ncap * sizeof(*ents));
                if (!ne) {
                    continue;
                }
                ents = ne;
                cap = ncap;
            }
            memcpy(ents[count].name, name, nlen + 1U);
            ents[count].is_dir = is_dir;
            ents[count].size = fsize;
            ents[count].mtime = fmtime;
            count++;
        }
    }
    closedir(d);

    if (count > 1U) {
        qsort(ents, count, sizeof(*ents), pabld_cmp_list_dir_ent);
    }

    size_t emit_count = (count > MAX_EMIT) ? MAX_EMIT : count;
    int truncated = (total_matched > emit_count);

    if (json_out) {
        printf("{\"path\":");
        pabld_print_json_escaped(display_path);
        printf(",\"parent\":");
        pabld_print_json_escaped(parent_path);
        printf(",\"total_matched\":%zu,\"skipped\":%zu,\"truncated\":%s,\"entries\":[",
               total_matched, skipped, truncated ? "true" : "false");
        for (size_t i = 0; i < emit_count; i++) {
            char ep[PATH_MAX];
            if (strcmp(display_path, "/") == 0) {
                snprintf(ep, sizeof(ep), "/%s", ents[i].name);
            } else {
                snprintf(ep, sizeof(ep), "%s/%s", display_path, ents[i].name);
            }
            if (i > 0) putchar(',');
            printf("{\"name\":");
            pabld_print_json_escaped(ents[i].name);
            printf(",\"path\":");
            pabld_print_json_escaped(ep);
            printf(",\"type\":\"%s\",\"size\":%llu,\"mtime\":%lld}",
                   ents[i].is_dir ? "dir" : "file",
                   (unsigned long long)ents[i].size,
                   (long long)ents[i].mtime);
        }
        printf("]}\n");
    } else {
        printf("Path: %s (matched=%zu, skipped=%zu%s)\n",
               display_path, total_matched, skipped, truncated ? ", truncated" : "");
        for (size_t i = 0; i < emit_count; i++) {
            if (ents[i].is_dir) {
                printf("  [DIR]  %s\n", ents[i].name);
            } else {
                printf("  [FILE] %s (%llu B)\n", ents[i].name, (unsigned long long)ents[i].size);
            }
        }
    }

    free(ents);
    return 0;
}

int pabld_cmd_config_set(int argc, char **argv)
{
    const char *pinned_arg = NULL;
    const char *restore_ib_arg = NULL;
    const char *patch_ota_arg = NULL;
    const char *kmi_arg = NULL;
    const char *url_arg = NULL;
    const char *locale_arg = NULL;
    char def_path[PATH_MAX];
    pabld_default_config_path(def_path, sizeof(def_path));
    const char *cfg_path = def_path;
    int no_reload = 0;
    int sync_reload = 0;
    int skip_part_check = 0;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--pinned-partitions") == 0 && i + 1 < argc) {
            pinned_arg = argv[++i];
        } else if (strcmp(argv[i], "--ksud-restore-init-boot") == 0 && i + 1 < argc) {
            restore_ib_arg = argv[++i];
        } else if (strcmp(argv[i], "--ksud-patch-ota") == 0 && i + 1 < argc) {
            patch_ota_arg = argv[++i];
        } else if (strcmp(argv[i], "--ksud-kmi") == 0 && i + 1 < argc) {
            kmi_arg = argv[++i];
        } else if (strcmp(argv[i], "--manifest-url") == 0 && i + 1 < argc) {
            url_arg = argv[++i];
        } else if (strcmp(argv[i], "--locale") == 0 && i + 1 < argc) {
            locale_arg = argv[++i];
        } else if (strcmp(argv[i], "--config-file") == 0 && i + 1 < argc) {
            cfg_path = argv[++i];
            no_reload = 1;
            skip_part_check = 1;
        } else if (strcmp(argv[i], "--no-reload") == 0) {
            no_reload = 1;
        } else if (strcmp(argv[i], "--sync-reload") == 0) {
            sync_reload = 1;
        } else if (strcmp(argv[i], "--skip-part-check") == 0) {
            skip_part_check = 1;
        } else {
            fprintf(stderr, "config-set: unknown option %s\n", argv[i]);
            return 1;
        }
    }

    if (!pinned_arg && !restore_ib_arg && !patch_ota_arg && !kmi_arg && !url_arg && !locale_arg) {
        fprintf(stderr,
                "Usage: %s config-set [--pinned-partitions <csv|none>] "
                "[--ksud-restore-init-boot <0|1>] [--ksud-patch-ota <0|1>] "
                "[--ksud-kmi <auto|kmi>] [--manifest-url <url>] [--locale <auto|bcp47>] "
                "[--no-reload] [--skip-part-check] [--config-file <path>]\n",
                argv[0]);
        return 1;
    }

    char err[256] = {0};
    char normalized_pinned[512] = {0};
    char normalized_locale[32] = {0};
    const char *keys[8];
    const char *vals[8];
    size_t kv_cnt = 0;

    if (pinned_arg) {
        char names[MAX_PINNED_PARTS][32];
        size_t cnt = 0;
        if (pabld_parse_pinned_partitions_csv(pinned_arg, names, &cnt, err, sizeof(err)) != 0) {
            fprintf(stderr, "config-set: invalid --pinned-partitions: %s\n", err);
            return 1;
        }
        if (cnt == 0) {
            snprintf(normalized_pinned, sizeof(normalized_pinned), "none");
        } else {
            int active_slot = skip_part_check ? -1 : pabld_detect_active_slot();
            size_t off = 0;
            for (size_t i = 0; i < cnt; i++) {
                if (!skip_part_check && !pabld_part_exists_on_device(names[i], active_slot)) {
                    fprintf(stderr, "config-set: partition '%s' not found on this device\n", names[i]);
                    return 1;
                }
                int w = snprintf(normalized_pinned + off, sizeof(normalized_pinned) - off,
                                 "%s%s", (i > 0) ? "," : "", names[i]);
                if (w < 0 || (size_t)w >= sizeof(normalized_pinned) - off) {
                    fprintf(stderr, "config-set: pinned_partitions string too long\n");
                    return 1;
                }
                off += (size_t)w;
            }
        }
        keys[kv_cnt] = "pinned_partitions";
        vals[kv_cnt] = normalized_pinned;
        kv_cnt++;
    }

    if (restore_ib_arg) {
        if (strcmp(restore_ib_arg, "0") != 0 && strcmp(restore_ib_arg, "1") != 0) {
            fprintf(stderr, "config-set: --ksud-restore-init-boot must be 0 or 1\n");
            return 1;
        }
        keys[kv_cnt] = "ksud_restore_init_boot";
        vals[kv_cnt] = restore_ib_arg;
        kv_cnt++;
    }

    if (patch_ota_arg) {
        if (strcmp(patch_ota_arg, "0") != 0 && strcmp(patch_ota_arg, "1") != 0) {
            fprintf(stderr, "config-set: --ksud-patch-ota must be 0 or 1\n");
            return 1;
        }
        keys[kv_cnt] = "ksud_patch_ota";
        vals[kv_cnt] = patch_ota_arg;
        kv_cnt++;
    }

    if (kmi_arg) {
        if (strcmp(kmi_arg, "auto") != 0 && !pabld_is_valid_kmi_str(kmi_arg)) {
            fprintf(stderr, "config-set: invalid --ksud-kmi '%s' (expected 'auto' or e.g. android15-6.6)\n",
                    kmi_arg);
            return 1;
        }
        keys[kv_cnt] = "ksud_kmi";
        vals[kv_cnt] = kmi_arg;
        kv_cnt++;
    }

    if (url_arg) {
        if (pabld_validate_manifest_url(url_arg, err, sizeof(err)) != 0) {
            fprintf(stderr, "config-set: invalid --manifest-url: %s\n", err);
            return 1;
        }
        keys[kv_cnt] = "update_manifest_url";
        vals[kv_cnt] = url_arg;
        kv_cnt++;
    }

    if (locale_arg) {
        if (pabld_validate_locale_setting(locale_arg, normalized_locale,
                                          sizeof(normalized_locale), err, sizeof(err)) != 0) {
            fprintf(stderr, "config-set: %s\n", err);
            return 1;
        }
        keys[kv_cnt] = "locale";
        vals[kv_cnt] = normalized_locale;
        kv_cnt++;
    }

    if (strcmp(cfg_path, PABL_CONFIG_PATH) == 0) {
        pabld_ensure_dirs();
    }
    if (pabld_update_config_kv_batch(cfg_path, keys, vals, kv_cnt, err, sizeof(err)) != 0) {
        fprintf(stderr, "config-set: %s\n", err);
        return 1;
    }

    char reload_note[256] = "reload skipped";
    if (!no_reload) {
        if (pinned_arg) {
            (void)pabld_capture_pinned_from_active(0, 1);
        }
        char reply[256] = {0};
        int rrc = pabld_send_daemon_reload_ex(!sync_reload, reply, sizeof(reply));
        if (rrc == 0) {
            snprintf(reload_note, sizeof(reload_note), "%s",
                     reply[0] ? reply : (sync_reload ? "reloaded" : "reload_queued"));
        } else if (rrc == 1) {
            snprintf(reload_note, sizeof(reload_note), "daemon offline (saved to config)");
        } else {
            fprintf(stderr, "config-set: saved config, but daemon reload failed: %s\n",
                    reply[0] ? reply : "socket error");
            return 1;
        }
        pabld_update_module_prop_description(NULL);
    }

    printf("OK:");
    for (size_t i = 0; i < kv_cnt; i++) {
        printf(" %s=%s", keys[i], vals[i]);
    }
    printf(" (%s)\n", reload_note);
    return 0;
}

static void emit_status_report(FILE *out)
{
    pabld_load_config();
    const pabld_config_t *cfg = pabld_cfg();
    int slot = pabld_detect_active_slot();
    char fp[256] = {0};
    pabld_get_build_fingerprint(fp, sizeof(fp));
    fprintf(out, "Device Profile    : %s (model=%s, device_id=%s)\n",
            cfg->effective_device_key, cfg->device_model, cfg->device_id);
    fprintf(out, "Active Slot       : %s\n", (slot >= 0) ? pabld_slot_suffix(slot) : "unknown");
    fprintf(out, "Build Fingerprint : %s\n", fp);
    fprintf(out, "Pinned Partitions :");
    if (cfg->pinned_count == 0) {
        fprintf(out, " (none)");
    } else {
        for (size_t i = 0; i < cfg->pinned_count; i++) {
            fprintf(out, " %s", cfg->pinned[i].part_base);
        }
    }
    fprintf(out, "\n");

    char p_src[64], p_slot[32];
    pabld_read_pinned_meta(p_src, sizeof(p_src), p_slot, sizeof(p_slot));
    fprintf(out, "Pinned Source     : %s (slot=%s)\n", p_src, p_slot);

    int all_pinned_ok = 1;
    for (size_t i = 0; i < cfg->pinned_count; i++) {
        char ppath[PATH_MAX];
        snprintf(ppath, sizeof(ppath), "%s/%s.img", PABL_PINNED_DIR, cfg->pinned[i].part_base);
        uint8_t sha[32];
        char err[128];
        if (access(ppath, R_OK) == 0 && pabld_read_cached_sha256_fast(ppath, sha, err, sizeof(err)) == 0) {
            char hex[65];
            pabl_sha256_hex(sha, hex);
            fprintf(out, "  pinned/%-8s : OK (sha256=%.16s...)\n", cfg->pinned[i].part_base, hex);
        } else {
            fprintf(out, "  pinned/%-8s : MISSING\n", cfg->pinned[i].part_base);
            all_pinned_ok = 0;
        }
        if (slot >= 0) {
            char spath[PATH_MAX];
            snprintf(spath, sizeof(spath), "%s/%s/%s.img",
                     PABL_STOCK_DIR, pabld_slot_name(slot), cfg->pinned[i].part_base);
            char serr[128];
            if (access(spath, R_OK) == 0 && pabld_read_cached_sha256_fast(spath, sha, serr, sizeof(serr)) == 0) {
                char hex[65];
                pabl_sha256_hex(sha, hex);
                fprintf(out, "  stock/%s/%-3s : PRESENT (sha256=%.16s...)\n",
                        pabld_slot_name(slot), cfg->pinned[i].part_base, hex);
            } else {
                fprintf(out, "  stock/%s/%-3s : MISSING\n",
                        pabld_slot_name(slot), cfg->pinned[i].part_base);
            }
        }
    }
    if (slot >= 0) {
        char ibpath[PATH_MAX];
        snprintf(ibpath, sizeof(ibpath), "%s/%s/init_boot.img",
                 PABL_STOCK_DIR, pabld_slot_name(slot));
        uint8_t ib_sha[32];
        char ierr[128];
        if (access(ibpath, R_OK) == 0 && pabld_read_cached_sha256_fast(ibpath, ib_sha, ierr, sizeof(ierr)) == 0) {
            char hex[65];
            pabl_sha256_hex(ib_sha, hex);
            fprintf(out, "  stock/%s/init_boot : PRESENT (sha256=%.16s...)\n", pabld_slot_name(slot), hex);
        } else {
            fprintf(out, "  stock/%s/init_boot : MISSING (will auto-archive on next OTA)\n",
                    pabld_slot_name(slot));
        }

        const char *pinned_names[MAX_PINNED_PARTS];
        size_t pinned_cnt = (cfg->pinned_count < MAX_PINNED_PARTS) ? cfg->pinned_count : MAX_PINNED_PARTS;
        for (size_t i = 0; i < pinned_cnt; i++) {
            pinned_names[i] = cfg->pinned[i].part_base;
        }
        pabld_drain_shadow_info_t drains[MAX_PINNED_PARTS];
        size_t drain_cnt = pabld_scan_unpinned_stock_slot_at(
            PABL_STOCK_DIR, PABL_PINNED_DIR, slot,
            pinned_names, pinned_cnt, fp, 1,
            drains, MAX_PINNED_PARTS);
        if (drain_cnt > 0) {
            fprintf(out, "Unpinned Drain    : %zu partition(s) (retires on next OTA)\n", drain_cnt);
            for (size_t i = 0; i < drain_cnt; i++) {
                char rt_state[32] = {0}, rt_loop[96] = {0};
                const char *st = drains[i].state;
                if (pabld_read_drain_state_for_part_at(PABL_DRAIN_STATE_PATH, drains[i].part_base,
                                                       rt_state, sizeof(rt_state),
                                                       rt_loop, sizeof(rt_loop)) == 0 &&
                    rt_state[0]) {
                    st = rt_state;
                }
                fprintf(out, "  drain/%-10s : %s%s%s (sha256=%.16s..., %s)\n",
                        drains[i].part_base,
                        st,
                        rt_loop[0] ? " -> " : "",
                        rt_loop[0] ? rt_loop : "",
                        drains[i].stock_ok ? drains[i].stock_sha256 : "missing",
                        drains[i].reason[0] ? drains[i].reason : "unknown");
            }
        }
    }

    int boot_ok = 0;
    const char *boot_desc = "UNKNOWN";
    pabld_inspect_active_boot_state(slot, NULL, &boot_ok, &boot_desc);
    fprintf(out, "Active Boot State : %s\n", boot_desc);

    uint32_t run_pabl_code = 0;
    char run_pabl_name[64] = {0};
    pabld_detect_running_pabl_version(&run_pabl_code, run_pabl_name, sizeof(run_pabl_name));
    fprintf(out, "Running PABL-FB   : %s (#%u)\n", run_pabl_name, run_pabl_code);

    int boot_a_pabl = pabld_probe_slot_has_pabl(NULL, "_a", NULL, NULL);
    int boot_b_pabl = pabld_probe_slot_has_pabl(NULL, "_b", NULL, NULL);
    int active_has_pabl = (slot == 0) ? boot_a_pabl : ((slot == 1) ? boot_b_pabl : (boot_a_pabl || boot_b_pabl));
    {
        char pinned_pabl_hex[65];
        fprintf(out, "PABL-FB Slots     : boot_a=%s | boot_b=%s\n",
                boot_a_pabl ? "YES" : "NO", boot_b_pabl ? "YES" : "NO");
        if (pabld_read_pinned_pabl_hex(pinned_pabl_hex) == 0) {
            fprintf(out, "Pinned PABL-FB    : OK (sha256=%.16s...)\n", pinned_pabl_hex);
        } else {
            fprintf(out, "Pinned PABL-FB    : NOT SET (using active slot on OTA unless flashed)\n");
        }
    }

    {
        pabl_misc_cfg_t misc_cfg;
        int cfg_state = PABL_CFG_STATE_EMPTY;
        char cfg_err[128] = {0};
        if (pabld_read_misc_cfg_path(NULL, &misc_cfg, &cfg_state, cfg_err, sizeof(cfg_err)) != 0) {
            fprintf(out, "Primary Boot OS   : UNAVAILABLE (%s)\n", cfg_err);
        } else if (cfg_state == PABL_CFG_STATE_EMPTY) {
            fprintf(out, "Primary Boot OS   : Post-ABL Fastboot (default)\n");
        } else if (cfg_state == PABL_CFG_STATE_CORRUPT) {
            fprintf(out, "Primary Boot OS   : CORRUPT (%s)\n", cfg_err);
        } else {
            uint8_t bs = (misc_cfg.boot_splash_mode < PABL_BOOT_SPLASH_MAX)
                             ? misc_cfg.boot_splash_mode
                             : PABL_BOOT_SPLASH_EXECUTING;
            fprintf(out, "Primary Boot OS   : %s%s\n",
                    pabl_primary_boot_name(misc_cfg.primary_boot_esp),
                    (misc_cfg.one_shot_action == PABL_ONESHOT_FASTBOOT_MENU)
                        ? " [one-shot PABL-FB armed]"
                        : "");
            fprintf(out, "Boot Prompt       : %s (%u)\n",
                    pabl_boot_splash_name(bs), (unsigned)bs);
        }
    }

    pabl_update_hint_t hint;
    int hint_state = PABL_HINT_STATE_EMPTY;
    char hint_err[128] = {0};
    if (pabld_read_misc_update_hint_path(NULL, &hint, &hint_state, hint_err, sizeof(hint_err)) != 0) {
        fprintf(out, "Update Hint (misc): UNAVAILABLE (%s)\n", hint_err);
    } else if (hint_state == PABL_HINT_STATE_EMPTY) {
        fprintf(out, "Update Hint (misc): NONE\n");
    } else if (hint_state == PABL_HINT_STATE_CORRUPT) {
        fprintf(out, "Update Hint (misc): CORRUPT (%s)\n", hint_err);
    } else {
        int active = ((hint.flags & PABL_UPD_FLAG_ENABLED) != 0U &&
                      hint.latest_pabl_ver_code > run_pabl_code &&
                      hint.dismissed_ver_code < hint.latest_pabl_ver_code);
        fprintf(out, "Update Hint (misc): %s (#%u, dismissed=#%u, active=%s)\n",
                hint.latest_pabl_ver_name, hint.latest_pabl_ver_code,
                hint.dismissed_ver_code, active ? "YES" : "NO");
    }

    {
        char live_digest[160] = {0}, live_size[32] = {0}, live_verity[32] = {0};
        pabld_read_android_prop_or_fallback("ro.boot.vbmeta.digest", live_digest, sizeof(live_digest));
        pabld_read_android_prop_or_fallback("ro.boot.vbmeta.size", live_size, sizeof(live_size));
        pabld_read_android_prop_or_fallback("ro.boot.veritymode", live_verity, sizeof(live_verity));
        PABL_NO_AVB_VBH_STORE vstore;
        int vst = PABL_NO_AVB_VBH_STATE_EMPTY;
        char verr[128] = {0};
        int top_synth = 0;
        if (slot == 0 || slot == 1) {
            const char *tpart = (slot == 0) ? "xbmeta_a" : "vbmeta_b";
            char tdev[PATH_MAX] = {0};
            if (pabld_resolve_real_part_dev(tpart, tdev, sizeof(tdev)) == 0) {
                int tfd = open(tdev, O_RDONLY | O_CLOEXEC);
                if (tfd >= 0) {
                    uint8_t *tbuf = (uint8_t *)malloc(PABL_AVB_VBMETA_MAX_SIZE);
                    if (tbuf) {
                        ssize_t tn = pread(tfd, tbuf, PABL_AVB_VBMETA_MAX_SIZE, 0);
                        if (tn >= (ssize_t)PABL_AVB_VBMETA_HEADER_SIZE) {
                            top_synth = pabl_avb_is_synthesized_vbmeta(tbuf, (size_t)tn);
                        }
                        free(tbuf);
                    }
                    close(tfd);
                }
            }
        }
        if (pabld_read_misc_vbh_store_path(NULL, &vstore, &vst, verr, sizeof(verr)) == 0 &&
            vst == PABL_NO_AVB_VBH_STATE_VALID && slot >= 0 && slot <= 1 &&
            (vstore.Slots[slot].Flags & PABL_NO_AVB_VBH_FLAG_VALID) != 0U) {
            if ((vstore.Slots[slot].Flags & PABL_NO_AVB_VBH_FLAG_VER_DISABLED) != 0U) {
                fprintf(out, "AVB2 VBHash (misc): VERIFICATION_DISABLED (slot%s flags=0x%x; empty ro.boot.vbmeta.digest - use WebUI or 'pabld rebuild-vbh --apply')\n",
                        pabld_slot_suffix(slot), vstore.Slots[slot].TopVbmetaFlags);
            } else {
                char vhex[129];
                if ((vstore.Slots[slot].Flags & PABL_NO_AVB_VBH_FLAG_SHA512) != 0U) {
                    pabl_sha512_hex(vstore.Slots[slot].CmdlineDigest, vhex);
                } else {
                    pabl_sha256_hex(vstore.Slots[slot].CmdlineDigest, vhex);
                }
                int match = (live_digest[0] != '\0' && strcasecmp(live_digest, vhex) == 0);
                int chain_ok = ((vstore.Slots[slot].Flags & PABL_NO_AVB_VBH_FLAG_CHAIN_OK) != 0U) ? 1 : 0;
                fprintf(out, "AVB2 VBHash (misc): VALID (slot%s src=%s slices=%u size=%u alg=%s chain_ok=%d live_match=%s verity=%s)\n",
                        pabld_slot_suffix(slot),
                        top_synth ? "SYNTHESIZED(NO_AVB)" : "STOCK",
                        vstore.Slots[slot].SliceCount, vstore.Slots[slot].VbhSize,
                        PablNoAvbAlgHashName(vstore.Slots[slot].AlgorithmType),
                        chain_ok,
                        match ? "YES" : (live_digest[0] ? "MISMATCH" : "PENDING_REBOOT"),
                        live_verity[0] ? live_verity : "unset");
            }
        } else {
            fprintf(out, "AVB2 VBHash (misc): %s (live_size=%s verity=%s)\n",
                    (vst == PABL_NO_AVB_VBH_STATE_CORRUPT) ? "CORRUPT" : "NOT_SYNCED",
                    live_size[0] ? live_size : "unset",
                    live_verity[0] ? live_verity : "unset");
        }
    }

    if (!cfg->ksud_patch_ota) {
        fprintf(out, "KernelSU OTA Patch: DISABLED\n");
    } else {
        char kp[PATH_MAX] = {0}, kk[64] = {0}, kerr[128] = {0};
        if (pabld_resolve_ksud_path(kp, sizeof(kp)) != 0) {
            fprintf(out, "KernelSU OTA Patch: MISSING ksud binary\n");
        } else if (pabld_detect_ksud_kmi(kp, kk, sizeof(kk), kerr, sizeof(kerr)) != 0) {
            fprintf(out, "KernelSU OTA Patch: KMI ERROR (%s)\n", kerr);
        } else {
            fprintf(out, "KernelSU OTA Patch: ENABLED (ksud=%s, kmi=%s)\n", kp, kk);
        }
    }
    fprintf(out, "InitBoot RO Shadow: %s\n",
            cfg->ksud_restore_init_boot ? "ENABLED (RO shadow auto-export)" : "DISABLED");

    {
        const pabl_plugin_paths_t *pp = pabld_plugin_paths();
        pabl_plugin_desc_t plugins[PABL_MAX_PLUGINS];
        size_t pcnt = pabl_plugin_discover(pp, plugins, PABL_MAX_PLUGINS);
        fprintf(out, "Plugins           : %zu discovered\n", pcnt);
        for (size_t i = 0; i < pcnt; i++) {
            pabl_plugin_state_snap_t snap;
            memset(&snap, 0, sizeof(snap));
            if (!plugins[i].valid) {
                snprintf(snap.status, sizeof(snap.status), "INVALID");
                snprintf(snap.message, sizeof(snap.message), "%s", plugins[i].invalid_reason);
            } else if (pabl_plugin_read_state(pp, plugins[i].id, &snap) != 0) {
                snprintf(snap.status, sizeof(snap.status), "IDLE");
            }
            fprintf(out, "  plugin/%-18s : %s [%s, prio=%d, state=%s%s%s]\n",
                    plugins[i].id,
                    plugins[i].enabled ? "ENABLED" : "DISABLED",
                    pabl_plugin_source_name(plugins[i].source),
                    plugins[i].priority,
                    snap.status,
                    snap.message[0] ? ": " : "",
                    snap.message[0] ? snap.message : "");
        }
    }

    char clean_reason[128] = "unknown";
    int stock_clean = (slot >= 0) ? pabld_is_stock_baseline_clean(slot, clean_reason, sizeof(clean_reason)) : 0;
    fprintf(out, "Stock Baseline    : %s\n", clean_reason);
    char last_err[160] = {0};
    if (pabld_read_last_error(last_err, sizeof(last_err)) == 0) {
        fprintf(out, "Last Error        : %s\n", last_err);
    }

    int fd = pabld_connect_unix_sock_with_timeout(PABL_SOCK_PATH, 3);
    int alive = 0;
    int ue_hooked = 0;
    int ue_pid = -1;
    int ue_global_mnt = 0;
    int holes_ready = -1;
    unsigned long loops = 0;
    char lun4[128] = "unknown";
    if (fd >= 0) {
        (void)write(fd, "UE_STATUS\n", 10);
        char resp[256] = {0};
        ssize_t n = read(fd, resp, sizeof(resp) - 1);
        if (n > 0) {
            resp[n] = '\0';
            if (strncmp(resp, "OK ", 3) == 0) {
                alive = 1;
                int parsed = sscanf(
                    resp,
                    "OK hooked=%d pid=%d global_mount=%d holes_ready=%d loops=%lu lun4=%127s",
                    &ue_hooked, &ue_pid, &ue_global_mnt, &holes_ready, &loops, lun4);
                if (parsed < 4) {
                    holes_ready = -1;
                }
            } else if (strncmp(resp, "ERR", 3) == 0) {
                alive = 1;
            }
        }
        close(fd);
    }

    int leaked_mount = ue_global_mnt;
    {
        FILE *mfp = fopen("/proc/self/mountinfo", "r");
        if (mfp) {
            char mline[1024];
            while (fgets(mline, sizeof(mline), mfp)) {
                if (strstr(mline, " " PABL_SYS_UE_PATH " ") != NULL ||
                    strstr(mline, PABL_RUN_DIR) != NULL) {
                    leaked_mount = 1;
                    break;
                }
            }
            fclose(mfp);
        }
    }

    if (!alive) {
        fprintf(out, "Shadow Devices    : UNKNOWN (daemon offline)\n");
    } else if (holes_ready == 1 && strcmp(lun4, "none") == 0) {
        fprintf(out, "Shadow Devices    : READY (loops=%lu, gpt_mode=direct)\n", loops);
    } else if (holes_ready == 1) {
        fprintf(out, "Shadow Devices    : READY (loops=%lu, gpt_mode=%s)\n", loops, lun4);
    } else if (holes_ready == 0) {
        fprintf(out, "Shadow Devices    : NOT READY (setup failed, loops=%lu, gpt_mode=%s; MIGRATE fail-closed)\n",
                loops, lun4);
    } else {
        fprintf(out, "Shadow Devices    : UNKNOWN (daemon does not report holes_ready)\n");
    }

    int hook_ready = (alive && ue_hooked && ue_pid > 1);
    int shadow_ready = (alive && holes_ready == 1);

    if (slot >= 0 && !active_has_pabl) {
        fprintf(out, "Full OTA Ready    : NOT READY (PABL-FB not installed on active slot)\n");
    } else if (!all_pinned_ok) {
        fprintf(out, "Full OTA Ready    : NOT READY (run capture-pinned)\n");
    } else if (!alive) {
        fprintf(out, "Full OTA Ready    : NOT READY (daemon offline)\n");
    } else if (!shadow_ready) {
        fprintf(out, "Full OTA Ready    : NOT READY (%s)\n",
                (holes_ready == 0) ? "shadow loop setup failed" : "shadow device status unknown");
    } else if (!hook_ready) {
        fprintf(out, "Full OTA Ready    : PENDING (update_engine hook not active yet)\n");
    } else {
        fprintf(out, "Full OTA Ready    : READY (self-heals target slot to CLEAN)\n");
    }

    if (slot >= 0 && !active_has_pabl) {
        fprintf(out, "Incr OTA Ready    : NOT READY (PABL-FB not installed on active slot)\n");
    } else if (!all_pinned_ok || !stock_clean || !boot_ok) {
        fprintf(out, "Incr OTA Ready    : NOT READY (requires CLEAN stock pinned partitions + lossless boot; 1 Full OTA self-heals)\n");
    } else if (!alive) {
        fprintf(out, "Incr OTA Ready    : NOT READY (daemon offline)\n");
    } else if (!shadow_ready) {
        fprintf(out, "Incr OTA Ready    : NOT READY (%s)\n",
                (holes_ready == 0) ? "shadow loop setup failed" : "shadow device status unknown");
    } else if (!hook_ready) {
        fprintf(out, "Incr OTA Ready    : PENDING (update_engine hook not active yet)\n");
    } else {
        fprintf(out, "Incr OTA Ready    : READY\n");
    }

    fprintf(out, "Daemon Socket     : %s\n", alive ? "ONLINE" : "OFFLINE");
    if (!alive) {
        fprintf(out, "UpdateEngine Hook : INACTIVE (daemon offline, global_mount=%s)\n",
                leaked_mount ? "LEAKED" : "CLEAN");
    } else if (ue_hooked && ue_pid > 1) {
        fprintf(out, "UpdateEngine Hook : ACTIVE (pid=%d, global_mount=%s, mode=transient-no-metamodule)\n",
                ue_pid, leaked_mount ? "LEAKED" : "CLEAN");
    } else {
        fprintf(out, "UpdateEngine Hook : PENDING (global_mount=%s, mode=transient-no-metamodule)\n",
                leaked_mount ? "LEAKED" : "CLEAN");
    }
}

int pabld_cmd_status(void)
{
    emit_status_report(stdout);
    return 0;
}
