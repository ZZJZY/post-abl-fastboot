#!/system/bin/sh
# Built-in PABL-FB OTA Bridge plugin: arb_guard (Experimental)
# Scans Qualcomm MBN v7/v8 firmware partitions for Anti-Rollback (ARB) increases
# before slot switch. Pure C scanner via `pabld scan-arb` (no Rust dependency);
# heuristic ARB inspection concept acknowledges syedinsaf/otaripper & arbscan.

EVENT="${1:-${PABL_EVENT:-}}"
PABL_BIN="${PABL_BIN:-/dev/pabl_ota/pabld}"
PDATA="${PABL_PLUGIN_DATA_DIR:-/data/adb/pabl_ota/plugin_data/arb_guard}"
ACTIVE_SLOT="${PABL_ACTIVE_SLOT:-a}"
TARGET_SLOT="${PABL_TARGET_SLOT:-b}"
LOCALE="${PABL_LOCALE:-en-US}"

SCAN_SCOPE="core"
STRICT_ON_UNKNOWN="0"
NOTIFY_ON_BLOCK="1"
ALLOW_ARB_INCREASE_ONCE="0"
if [ -r "${PDATA}/settings.conf" ]; then
    # shellcheck disable=SC1091
    . "${PDATA}/settings.conf"
fi

case "$SCAN_SCOPE" in
    core|all) ;;
    *) SCAN_SCOPE="core" ;;
esac

is_zh_locale() {
    case "$LOCALE" in
        zh*|ZH*) return 0 ;;
        *) return 1 ;;
    esac
}

send_urgent_alert() {
    _title="$1"
    _body="$2"
    if [ "$NOTIFY_ON_BLOCK" = "1" ]; then
        "$PABL_BIN" notify --priority urgent --tag "pabl_plugin_arb_guard" --title "$_title" "$_body" >/dev/null 2>&1 || true
    fi
}

parse_kv_output() {
    VERDICT=""
    SCANNED_ELF="0"
    PARSED="0"
    INCREASED="0"
    UNPARSEABLE="0"
    NO_BASELINE="0"
    BASE_MAX_ARB="0"
    TARGET_MAX_ARB="0"
    INCREASED_PARTS=""
    UNPARSEABLE_PARTS=""

    while IFS='=' read -r _k _v; do
        case "$_k" in
            VERDICT)           VERDICT="$_v" ;;
            SCANNED_ELF)       SCANNED_ELF="$_v" ;;
            PARSED)            PARSED="$_v" ;;
            INCREASED)         INCREASED="$_v" ;;
            UNPARSEABLE)       UNPARSEABLE="$_v" ;;
            NO_BASELINE)       NO_BASELINE="$_v" ;;
            BASE_MAX_ARB)      BASE_MAX_ARB="$_v" ;;
            TARGET_MAX_ARB)    TARGET_MAX_ARB="$_v" ;;
            INCREASED_PARTS)   INCREASED_PARTS="$_v" ;;
            UNPARSEABLE_PARTS) UNPARSEABLE_PARTS="$_v" ;;
        esac
    done
}

run_scan_cmd() {
    _mode="$1"
    if [ "$_mode" = "slot" ]; then
        if [ -n "${PABL_TEST_ARB_PART_DIR:-}" ] && [ -n "${PABL_TEST_ARB_STOCK_DIR:-}" ]; then
            "$PABL_BIN" scan-arb --scan-slot "$ACTIVE_SLOT" --scope "$SCAN_SCOPE" \
                --part-dir "$PABL_TEST_ARB_PART_DIR" --stock-dir "$PABL_TEST_ARB_STOCK_DIR" --kv
        elif [ -n "${PABL_TEST_ARB_PART_DIR:-}" ]; then
            "$PABL_BIN" scan-arb --scan-slot "$ACTIVE_SLOT" --scope "$SCAN_SCOPE" \
                --part-dir "$PABL_TEST_ARB_PART_DIR" --kv
        else
            "$PABL_BIN" scan-arb --scan-slot "$ACTIVE_SLOT" --scope "$SCAN_SCOPE" --kv
        fi
    else
        if [ -n "${PABL_TEST_ARB_PART_DIR:-}" ] && [ -n "${PABL_TEST_ARB_STOCK_DIR:-}" ]; then
            "$PABL_BIN" scan-arb --compare-slots --active "$ACTIVE_SLOT" --target "$TARGET_SLOT" \
                --scope "$SCAN_SCOPE" --part-dir "$PABL_TEST_ARB_PART_DIR" \
                --stock-dir "$PABL_TEST_ARB_STOCK_DIR" --kv
        elif [ -n "${PABL_TEST_ARB_PART_DIR:-}" ]; then
            "$PABL_BIN" scan-arb --compare-slots --active "$ACTIVE_SLOT" --target "$TARGET_SLOT" \
                --scope "$SCAN_SCOPE" --part-dir "$PABL_TEST_ARB_PART_DIR" --kv
        else
            "$PABL_BIN" scan-arb --compare-slots --active "$ACTIVE_SLOT" --target "$TARGET_SLOT" \
                --scope "$SCAN_SCOPE" --kv
        fi
    fi
}

case "$EVENT" in
    boot_completed)
        OUT="$(run_scan_cmd slot 2>&1)"
        RC=$?
        parse_kv_output <<EOF
$OUT
EOF
        "$PABL_BIN" plugin-meta --key experimental --val "1"
        "$PABL_BIN" plugin-meta --key scope --val "$SCAN_SCOPE"
        "$PABL_BIN" plugin-meta --key baseline_slot --val "_${ACTIVE_SLOT}"
        "$PABL_BIN" plugin-meta --key baseline_max_arb --val "$BASE_MAX_ARB"
        "$PABL_BIN" plugin-meta --key scanned_elf --val "$SCANNED_ELF"
        "$PABL_BIN" plugin-meta --key parsed --val "$PARSED"
        "$PABL_BIN" plugin-meta --key unparseable --val "$UNPARSEABLE"

        if [ "$RC" -eq 0 ] && [ "$PARSED" != "0" ]; then
            "$PABL_BIN" report --level info --code ARB_BASELINE_OK \
                "baseline slot _${ACTIVE_SLOT}: parsed=${PARSED}/${SCANNED_ELF}, max_arb=${BASE_MAX_ARB} (scope=${SCAN_SCOPE})"
        else
            "$PABL_BIN" report --level warn --action continue --code ARB_BASELINE_PARTIAL \
                "baseline slot _${ACTIVE_SLOT}: parsed=${PARSED}/${SCANNED_ELF}, unparseable=${UNPARSEABLE} (rc=${RC})"
        fi
        exit 0
        ;;

    ota_pre_migrate)
        "$PABL_BIN" heartbeat "scanning slot _${TARGET_SLOT} for Qualcomm ARB increase"
        OUT="$(run_scan_cmd compare 2>&1)"
        RC=$?
        parse_kv_output <<EOF
$OUT
EOF
        "$PABL_BIN" plugin-meta --key experimental --val "1"
        "$PABL_BIN" plugin-meta --key scope --val "$SCAN_SCOPE"
        "$PABL_BIN" plugin-meta --key last_verdict --val "${VERDICT:-ERROR}"
        "$PABL_BIN" plugin-meta --key base_max_arb --val "$BASE_MAX_ARB"
        "$PABL_BIN" plugin-meta --key target_max_arb --val "$TARGET_MAX_ARB"
        "$PABL_BIN" plugin-meta --key scanned_elf --val "$SCANNED_ELF"
        "$PABL_BIN" plugin-meta --key parsed --val "$PARSED"
        if [ -n "$INCREASED_PARTS" ]; then
            "$PABL_BIN" plugin-meta --key increased_parts --val "$INCREASED_PARTS"
        else
            "$PABL_BIN" plugin-meta --key increased_parts --val "none"
        fi
        if [ -n "$UNPARSEABLE_PARTS" ]; then
            "$PABL_BIN" plugin-meta --key unparseable_parts --val "$UNPARSEABLE_PARTS"
        else
            "$PABL_BIN" plugin-meta --key unparseable_parts --val "none"
        fi

        if [ "$RC" -eq 10 ] || [ "$VERDICT" = "INCREASED" ]; then
            DETAIL="${INCREASED_PARTS:-base=${BASE_MAX_ARB}->target=${TARGET_MAX_ARB}}"
            if [ "$ALLOW_ARB_INCREASE_ONCE" = "1" ]; then
                "$PABL_BIN" plugins config-set arb_guard --set ALLOW_ARB_INCREASE_ONCE=0 --no-reload >/dev/null 2>&1 || true
                if is_zh_locale; then
                    send_urgent_alert "[!] ARB 防回滚一次性放行" \
                        "检测到目标槽 _${TARGET_SLOT} 抬升 ARB（${DETAIL}）。因已开启一次性放行，本次 OTA 已继续并自动重置开关；重启后硬件熔丝可能永久抬升。"
                else
                    send_urgent_alert "[!] ARB Guard: One-Shot Bypass Used" \
                        "Target slot _${TARGET_SLOT} raises ARB (${DETAIL}). Proceeding once per user override (setting reset to 0); hardware ARB fuses may blow permanently on reboot."
                fi
                "$PABL_BIN" report --level warn --action continue --code ARB_BYPASSED_ONCE \
                    "ARB increase (${DETAIL}) allowed once by user setting; reset ALLOW_ARB_INCREASE_ONCE=0"
                exit 0
            fi

            if is_zh_locale; then
                send_urgent_alert "[!] ARB 防回滚告警：已终止 OTA" \
                    "检测到系统更新尝试抬升目标槽 _${TARGET_SLOT} 的防回滚版本（${DETAIL}）。为防止永久烧录硬件熔丝及固定引导镜像失效，已阻断切槽并中止本次 OTA；当前活动槽 _${ACTIVE_SLOT} 未受影响。"
            else
                send_urgent_alert "[!] ARB Guard: OTA Aborted" \
                    "Detected Anti-Rollback (ARB) increase in target slot _${TARGET_SLOT} (${DETAIL}). Blocked slot switch and aborted OTA to prevent permanent fuse blow and pinned bootloader failure; active slot _${ACTIVE_SLOT} is untouched."
            fi
            "$PABL_BIN" report --level error --action abort --code ARB_INCREASE_DETECTED \
                "ARB increase detected (_${ACTIVE_SLOT}->${TARGET_SLOT}): ${DETAIL}; aborted OTA before slot switch"
            exit 1
        fi

        if [ "$RC" -eq 11 ] || [ "$VERDICT" = "UNPARSEABLE" ]; then
            UPARTS="${UNPARSEABLE_PARTS:-unknown}"
            if [ "$STRICT_ON_UNKNOWN" = "1" ]; then
                if is_zh_locale; then
                    send_urgent_alert "[!] ARB 防回滚严格模式拦截" \
                        "目标槽 _${TARGET_SLOT} 存在无法解析的 ELF 镜像（${UPARTS}），严格模式已阻断切槽并中止本次 OTA。"
                else
                    send_urgent_alert "[!] ARB Guard: Strict Mode Blocked OTA" \
                        "Unparseable ELF image(s) in target slot _${TARGET_SLOT} (${UPARTS}); strict mode blocked slot switch and aborted OTA."
                fi
                "$PABL_BIN" report --level error --action abort --code ARB_UNPARSEABLE_STRICT \
                    "unparseable target ELF (${UPARTS}) blocked by STRICT_ON_UNKNOWN=1"
                exit 1
            fi
            "$PABL_BIN" report --level warn --action continue --code ARB_UNPARSEABLE_DEGRADED \
                "unparseable target ELF (${UPARTS}); continuing without blocking (experimental degrade)"
            exit 0
        fi

        if [ "$RC" -ne 0 ]; then
            if [ "$STRICT_ON_UNKNOWN" = "1" ]; then
                "$PABL_BIN" report --level error --action abort --code ARB_SCAN_ERROR \
                    "scan-arb failed (rc=${RC}) under STRICT_ON_UNKNOWN=1"
                exit 1
            fi
            "$PABL_BIN" report --level warn --action continue --code ARB_SCAN_DEGRADED \
                "scan-arb failed (rc=${RC}); continuing without blocking (experimental degrade)"
            exit 0
        fi

        "$PABL_BIN" report --level info --code ARB_CHECK_OK \
            "no ARB increase (_${ACTIVE_SLOT}->${TARGET_SLOT}, parsed=${PARSED}/${SCANNED_ELF}, max_arb=${TARGET_MAX_ARB})"
        exit 0
        ;;

    *)
        exit 0
        ;;
esac
