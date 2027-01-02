#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

discover_ndk_bin() {
    local candidates=()
    if [[ -n "${NDK_BIN:-}" ]]; then
        candidates+=("$NDK_BIN")
    fi
    if [[ -d "/home/user/ndk/android-ndk-r29/toolchains/llvm/prebuilt/linux-x86_64/bin" ]]; then
        candidates+=("/home/user/ndk/android-ndk-r29/toolchains/llvm/prebuilt/linux-x86_64/bin")
    fi
    if [[ -n "${ANDROID_NDK_LATEST_HOME:-}" ]]; then
        candidates+=("${ANDROID_NDK_LATEST_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin")
    fi
    if [[ -n "${ANDROID_NDK_HOME:-}" ]]; then
        candidates+=("${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin")
    fi
    if [[ -d "/usr/local/lib/android/sdk/ndk" ]]; then
        while IFS= read -r d; do
            candidates+=("${d}/toolchains/llvm/prebuilt/linux-x86_64/bin")
        done < <(find /usr/local/lib/android/sdk/ndk -mindepth 1 -maxdepth 1 -type d | sort -rV)
    fi
    for c in "${candidates[@]}"; do
        if [[ -d "$c" ]]; then
            echo "$c"
            return 0
        fi
    done
    return 1
}

NDK_BIN="$(discover_ndk_bin || true)"
if [[ -z "$NDK_BIN" || ! -d "$NDK_BIN" ]]; then
    echo "ERROR: Android NDK LLVM bin directory not found (checked NDK_BIN, /home/user/ndk/android-ndk-r29, ANDROID_NDK_*)" >&2
    exit 1
fi

NDK_ROOT="$(cd "$NDK_BIN/../../../../.." 2>/dev/null && pwd || true)"
ACTUAL_NDK_REVISION=""
if [[ -n "$NDK_ROOT" && -f "$NDK_ROOT/source.properties" ]]; then
    ACTUAL_NDK_REVISION="$(awk -F= '/^[[:space:]]*Pkg\.Revision[[:space:]]*=/{gsub(/^[[:space:]]+|[[:space:]]+$/, "", $2); print $2; exit}' "$NDK_ROOT/source.properties")"
fi
if [[ -n "${EXPECTED_NDK_REVISION:-}" && "$ACTUAL_NDK_REVISION" != "$EXPECTED_NDK_REVISION" ]]; then
    echo "ERROR: Android NDK revision mismatch: got '${ACTUAL_NDK_REVISION:-unknown}' (from $NDK_BIN), expected '${EXPECTED_NDK_REVISION}'" >&2
    exit 1
fi

CC=""
CXX=""
if [[ -x "${NDK_BIN}/aarch64-linux-android35-clang" && -x "${NDK_BIN}/aarch64-linux-android35-clang++" ]]; then
    CC="${NDK_BIN}/aarch64-linux-android35-clang"
    CXX="${NDK_BIN}/aarch64-linux-android35-clang++"
else
    for api in 36 35 34 33 32 31 30; do
        if [[ -x "${NDK_BIN}/aarch64-linux-android${api}-clang" && -x "${NDK_BIN}/aarch64-linux-android${api}-clang++" ]]; then
            CC="${NDK_BIN}/aarch64-linux-android${api}-clang"
            CXX="${NDK_BIN}/aarch64-linux-android${api}-clang++"
            break
        fi
    done
fi

if [[ -z "$CC" || -z "$CXX" ]]; then
    echo "ERROR: AArch64 Android NDK clang compiler (>= API 30) not found in $NDK_BIN" >&2
    exit 1
fi
echo "Using NDK compilers: $CC (revision: ${ACTUAL_NDK_REVISION:-unknown})"

discover_linux_node_bin() {
    local candidates=()
    local work_root="${WORK_DIR:-$HOME/edkii_tb522_work}"
    if [[ -n "${NODE_BIN:-}" ]]; then
        candidates+=("$NODE_BIN")
    fi
    if [[ -d "${work_root}/node/bin" ]]; then
        candidates+=("${work_root}/node/bin")
    fi
    if [[ -d "$HOME/.nvm/versions/node" ]]; then
        while IFS= read -r d; do
            candidates+=("${d}/bin")
        done < <(find "$HOME/.nvm/versions/node" -mindepth 1 -maxdepth 1 -type d | sort -rV)
    fi
    local IFS=':'
    for d in $PATH; do
        [[ -z "$d" ]] && continue
        # Never pick Windows-mounted Node/npm binaries under /mnt/* inside WSL2
        case "$d" in
            /mnt/*) continue ;;
        esac
        candidates+=("$d")
    done
    local c ver major
    for c in "${candidates[@]}"; do
        if [[ -x "${c}/node" && -x "${c}/npm" ]]; then
            ver="$("${c}/node" -v 2>/dev/null || true)"
            major="$(echo "$ver" | sed -n 's/^v\([0-9][0-9]*\)\..*/\1/p')"
            if [[ -n "$major" && "$major" -ge 20 ]]; then
                echo "$c"
                return 0
            fi
        fi
    done
    return 1
}

NODE_BIN_DIR="$(discover_linux_node_bin || true)"
if [[ -z "$NODE_BIN_DIR" || ! -x "${NODE_BIN_DIR}/node" || ! -x "${NODE_BIN_DIR}/npm" ]]; then
    echo "ERROR: Native Linux Node.js (>= v20) and npm not found (Windows /mnt/* binaries are ignored)." >&2
    echo "       Run 'bash scripts/setup_wsl_env.sh' in WSL2, install Node.js >= 20 on Linux, or set NODE_BIN." >&2
    exit 1
fi
export PATH="${NODE_BIN_DIR}:${PATH}"
echo "Using Node.js: ${NODE_BIN_DIR}/node ($(node -v)), npm $(npm -v)"

BUILD_DIR="$SCRIPT_DIR/build"
STAGE_DIR="$BUILD_DIR/module_stage"
OUT_DIR="$SCRIPT_DIR/output"

IS_SHALLOW="$(git -C "$REPO_ROOT" -c safe.directory="$REPO_ROOT" rev-parse --is-shallow-repository 2>/dev/null || echo "true")"
if [[ "$IS_SHALLOW" == "true" && "${ALLOW_SHALLOW_VERSION:-0}" != "1" ]]; then
    echo "ERROR: Shallow git clone detected; fetch-depth=0 is required for commit-count versionCode." >&2
    exit 1
fi
MOD_VERSION_CODE="${MOD_VERSION_CODE:-$(git -C "$REPO_ROOT" -c safe.directory="$REPO_ROOT" rev-list --count HEAD 2>/dev/null || echo "")}"
if ! echo "$MOD_VERSION_CODE" | grep -Eq '^[1-9][0-9]*$'; then
    echo "ERROR: Invalid MOD_VERSION_CODE '$MOD_VERSION_CODE'." >&2
    exit 1
fi
if [[ ! -f "$REPO_ROOT/VERSION" ]]; then
    echo "ERROR: Missing $REPO_ROOT/VERSION" >&2
    exit 1
fi
MOD_VERSION_NAME="$(tr -d '\r\n' < "$REPO_ROOT/VERSION" | sed 's/^[[:space:]]*//;s/[[:space:]]*$//')"
if ! echo "$MOD_VERSION_NAME" | grep -Eq '^v[0-9]+\.[0-9]+\.[0-9]+(-(rc[0-9]+|dev|beta))?$'; then
    echo "ERROR: Invalid VERSION '$MOD_VERSION_NAME' (expected vx.y.z[-rc1|-rc2|-dev|-beta])." >&2
    exit 1
fi

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR" "$OUT_DIR"
cp -a "$SCRIPT_DIR/module_template" "$STAGE_DIR"
rm -rf "$STAGE_DIR/system" "$STAGE_DIR/webroot/miuix"
mkdir -p "$STAGE_DIR/bin" "$STAGE_DIR/lib64" "$STAGE_DIR/webroot/miuix"
for legal_file in LICENSE THIRD_PARTY_NOTICES.md; do
    if [[ -f "$REPO_ROOT/$legal_file" ]]; then
        cp -f "$REPO_ROOT/$legal_file" "$STAGE_DIR/$legal_file"
    fi
done

sed -i "s/^version=.*/version=${MOD_VERSION_NAME}/" "$STAGE_DIR/module.prop"
sed -i "s/^versionCode=.*/versionCode=${MOD_VERSION_CODE}/" "$STAGE_DIR/module.prop"
rm -f "$STAGE_DIR/action.sh"

GEN_DIR="$BUILD_DIR/generated"
mkdir -p "$GEN_DIR"
python3 "$SCRIPT_DIR/i18n/gen_i18n.py" \
    --input "$SCRIPT_DIR/i18n/messages.json" \
    --c-header "$GEN_DIR/pabld_i18n_gen.h" \
    --sh-out "$STAGE_DIR/i18n.sh"

echo "[1/6] Building Miuix WebUI bundle (Vue 3 + miuix-vue)..."
WEBUI_SRC_DIR="$SCRIPT_DIR/webui_src"
if [[ ! -f "$WEBUI_SRC_DIR/package.json" || ! -f "$WEBUI_SRC_DIR/package-lock.json" ]]; then
    echo "ERROR: Missing $WEBUI_SRC_DIR/package.json or package-lock.json" >&2
    exit 1
fi
WEBUI_WORK_DIR="${WEBUI_BUILD_DIR:-${WORK_DIR:-$HOME/edkii_tb522_work}/webui_build}"
mkdir -p "$WEBUI_WORK_DIR"
cp -f "$WEBUI_SRC_DIR/package.json" "$WEBUI_SRC_DIR/package-lock.json" "$WEBUI_SRC_DIR/vite.config.mjs" "$WEBUI_WORK_DIR/"
rm -rf "$WEBUI_WORK_DIR/src"
cp -a "$WEBUI_SRC_DIR/src" "$WEBUI_WORK_DIR/src"
LOCK_SHA="$(sha256sum "$WEBUI_WORK_DIR/package-lock.json" | awk '{print $1}')"
PREV_LOCK_SHA="$(cat "$WEBUI_WORK_DIR/node_modules/.lock_sha256" 2>/dev/null || true)"
if [[ "$LOCK_SHA" != "$PREV_LOCK_SHA" || ! -x "$WEBUI_WORK_DIR/node_modules/.bin/vite" ]]; then
    echo "Installing WebUI npm dependencies in $WEBUI_WORK_DIR (lock ${LOCK_SHA:0:12})..."
    (cd "$WEBUI_WORK_DIR" && npm ci --no-audit --no-fund)
    printf '%s\n' "$LOCK_SHA" > "$WEBUI_WORK_DIR/node_modules/.lock_sha256"
else
    echo "Reusing cached WebUI node_modules in $WEBUI_WORK_DIR (lock ${LOCK_SHA:0:12})"
fi
(cd "$WEBUI_WORK_DIR" && WEBUI_OUT_DIR="$STAGE_DIR/webroot/miuix" npm run build)

COMMON_CFLAGS=(-O2 -Wall -Wextra -Werror -fPIE -mbranch-protection=standard -I"$SCRIPT_DIR/src" -I"$GEN_DIR")
COMMON_LDFLAGS=(-pie)

echo "[2/6] Building pabl_ue_shim (AArch64)..."
"$CC" "${COMMON_CFLAGS[@]}" "${COMMON_LDFLAGS[@]}" \
    "$SCRIPT_DIR/src/pabl_ue_shim.c" \
    -o "$STAGE_DIR/bin/pabl_ue_shim"

echo "[3/6] Building libpabl_ue_hook.so (AArch64)..."
"$CXX" -O2 -Wall -Wextra -Werror -std=c++20 -fPIC -shared -mbranch-protection=standard \
    "$SCRIPT_DIR/src/pabl_ue_hook.cpp" \
    -lbinder_ndk -ldl -llog \
    -o "$STAGE_DIR/lib64/libpabl_ue_hook.so"

PABLD_SRCS=(
    "$SCRIPT_DIR/src/pabld.c"
    "$SCRIPT_DIR/src/pabld_util.c"
    "$SCRIPT_DIR/src/pabld_config.c"
    "$SCRIPT_DIR/src/pabld_baseline.c"
    "$SCRIPT_DIR/src/pabld_misc_ops.c"
    "$SCRIPT_DIR/src/pabld_ota.c"
    "$SCRIPT_DIR/src/pabld_daemon.c"
    "$SCRIPT_DIR/src/pabld_status_cli.c"
    "$SCRIPT_DIR/src/pabld_plugin_cli.c"
    "$SCRIPT_DIR/src/arb_scan.c"
    "$SCRIPT_DIR/src/plugin_mgr.c"
    "$SCRIPT_DIR/src/plugin_zip.c"
    "$SCRIPT_DIR/src/event_bus.c"
    "$SCRIPT_DIR/src/http_fetch.c"
    "$SCRIPT_DIR/src/trailing_boot_host.c"
    "$SCRIPT_DIR/src/ak3_zip.c"
    "$SCRIPT_DIR/src/pabld_ak3.c"
    "$SCRIPT_DIR/src/misc_hint.c"
    "$SCRIPT_DIR/src/crypto_util.c"
    "$SCRIPT_DIR/src/gpt_migrate.c"
    "$SCRIPT_DIR/src/noavb_vbh_capture.c"
    "$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Library/avb/NoAvbStockVbhRecord.c"
)

echo "[4/6] Building pabld (AArch64)..."
"$CC" "${COMMON_CFLAGS[@]}" "${COMMON_LDFLAGS[@]}" -DPABL_HOST_BUILD=1 -pthread \
    "${PABLD_SRCS[@]}" \
    -I"$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Include" \
    -ldl -lz \
    -o "$STAGE_DIR/bin/pabld"

echo "[5/6] Building and running host test binaries..."
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" \
    "$SCRIPT_DIR/src/test_lossless_roundtrip.c" \
    "$SCRIPT_DIR/src/trailing_boot_host.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -lz \
    -o "$BUILD_DIR/test_lossless_roundtrip"
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" \
    "$SCRIPT_DIR/src/test_ak3_trailing.c" \
    "$SCRIPT_DIR/src/trailing_boot_host.c" \
    "$SCRIPT_DIR/src/ak3_zip.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -lz \
    -o "$BUILD_DIR/test_ak3_trailing"
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" \
    "$SCRIPT_DIR/src/test_misc_hint.c" \
    "$SCRIPT_DIR/src/misc_hint.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -o "$BUILD_DIR/test_misc_hint"
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" \
    "$SCRIPT_DIR/src/test_flash_pabl.c" \
    "$SCRIPT_DIR/src/trailing_boot_host.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -lz \
    -o "$BUILD_DIR/test_flash_pabl"
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" \
    "$SCRIPT_DIR/src/test_gpt_migrate.c" \
    "$SCRIPT_DIR/src/gpt_migrate.c" \
    "$SCRIPT_DIR/src/pabld_util.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -o "$BUILD_DIR/test_gpt_migrate"
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" \
    "$SCRIPT_DIR/src/test_arb_scan.c" \
    "$SCRIPT_DIR/src/arb_scan.c" \
    "$SCRIPT_DIR/src/pabld_util.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -o "$BUILD_DIR/test_arb_scan"
clang -O2 -Wall -Wextra -Werror -DPABL_HOST_BUILD=1 -I"$SCRIPT_DIR/src" \
    -I"$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Include" \
    "$SCRIPT_DIR/src/test_noavb_vbh_capture.c" \
    "$SCRIPT_DIR/src/noavb_vbh_capture.c" \
    "$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Library/avb/NoAvbStockVbhRecord.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -o "$BUILD_DIR/test_noavb_vbh_capture"
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" \
    "$SCRIPT_DIR/src/test_pabld_util.c" \
    "$SCRIPT_DIR/src/pabld_util.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -o "$BUILD_DIR/test_pabld_util"
clang -O2 -Wall -Wextra -Werror -I"$SCRIPT_DIR/src" -I"$GEN_DIR" \
    "$SCRIPT_DIR/src/test_pabld_config.c" \
    "$SCRIPT_DIR/src/pabld_config.c" \
    "$SCRIPT_DIR/src/pabld_util.c" \
    "$SCRIPT_DIR/src/plugin_mgr.c" \
    "$SCRIPT_DIR/src/event_bus.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    -pthread \
    -o "$BUILD_DIR/test_pabld_config"
clang -O2 -Wall -Wextra -Werror -DPABL_HOST_BUILD=1 -I"$SCRIPT_DIR/src" -I"$GEN_DIR" \
    -I"$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Include" \
    "$SCRIPT_DIR/src/test_pabld_baseline.c" \
    "$SCRIPT_DIR/src/pabld_baseline.c" \
    "$SCRIPT_DIR/src/pabld_misc_ops.c" \
    "$SCRIPT_DIR/src/pabld_config.c" \
    "$SCRIPT_DIR/src/pabld_util.c" \
    "$SCRIPT_DIR/src/plugin_mgr.c" \
    "$SCRIPT_DIR/src/event_bus.c" \
    "$SCRIPT_DIR/src/http_fetch.c" \
    "$SCRIPT_DIR/src/misc_hint.c" \
    "$SCRIPT_DIR/src/trailing_boot_host.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    "$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Library/avb/NoAvbStockVbhRecord.c" \
    -pthread -ldl -lz \
    -o "$BUILD_DIR/test_pabld_baseline"
clang -O2 -Wall -Wextra -Werror -DPABL_HOST_BUILD=1 -I"$SCRIPT_DIR/src" -I"$GEN_DIR" \
    -I"$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Include" \
    "$SCRIPT_DIR/src/test_pabld_daemon_ota.c" \
    "$SCRIPT_DIR/src/pabld_daemon.c" \
    "$SCRIPT_DIR/src/pabld_ota.c" \
    "$SCRIPT_DIR/src/pabld_plugin_cli.c" \
    "$SCRIPT_DIR/src/pabld_misc_ops.c" \
    "$SCRIPT_DIR/src/pabld_baseline.c" \
    "$SCRIPT_DIR/src/pabld_config.c" \
    "$SCRIPT_DIR/src/pabld_util.c" \
    "$SCRIPT_DIR/src/plugin_mgr.c" \
    "$SCRIPT_DIR/src/plugin_zip.c" \
    "$SCRIPT_DIR/src/event_bus.c" \
    "$SCRIPT_DIR/src/http_fetch.c" \
    "$SCRIPT_DIR/src/trailing_boot_host.c" \
    "$SCRIPT_DIR/src/misc_hint.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    "$SCRIPT_DIR/src/gpt_migrate.c" \
    "$SCRIPT_DIR/src/noavb_vbh_capture.c" \
    "$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Library/avb/NoAvbStockVbhRecord.c" \
    -pthread -ldl -lz \
    -o "$BUILD_DIR/test_pabld_daemon_ota"
clang -O2 -Wall -Wextra -Werror -DPABL_HOST_BUILD=1 -I"$SCRIPT_DIR/src" -I"$GEN_DIR" \
    -I"$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Include" \
    "$SCRIPT_DIR/src/test_pabld_misc_cli.c" \
    "$SCRIPT_DIR/src/pabld_status_cli.c" \
    "$SCRIPT_DIR/src/pabld_ota.c" \
    "$SCRIPT_DIR/src/pabld_plugin_cli.c" \
    "$SCRIPT_DIR/src/pabld_misc_ops.c" \
    "$SCRIPT_DIR/src/pabld_baseline.c" \
    "$SCRIPT_DIR/src/pabld_config.c" \
    "$SCRIPT_DIR/src/pabld_util.c" \
    "$SCRIPT_DIR/src/plugin_mgr.c" \
    "$SCRIPT_DIR/src/plugin_zip.c" \
    "$SCRIPT_DIR/src/event_bus.c" \
    "$SCRIPT_DIR/src/http_fetch.c" \
    "$SCRIPT_DIR/src/trailing_boot_host.c" \
    "$SCRIPT_DIR/src/misc_hint.c" \
    "$SCRIPT_DIR/src/crypto_util.c" \
    "$SCRIPT_DIR/src/gpt_migrate.c" \
    "$SCRIPT_DIR/src/noavb_vbh_capture.c" \
    "$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Library/avb/NoAvbStockVbhRecord.c" \
    -pthread -ldl -lz \
    -o "$BUILD_DIR/test_pabld_misc_cli"
clang -O2 -Wall -Wextra -Werror -DPABL_HOST_BUILD=1 -I"$SCRIPT_DIR/src" -I"$GEN_DIR" \
    "${PABLD_SRCS[@]}" \
    -I"$REPO_ROOT/src_overlay/Platforms/QcomModulePkg/Include" \
    -pthread -ldl -lz \
    -o "$BUILD_DIR/pabld_host"
"$BUILD_DIR/test_ak3_trailing"
"$BUILD_DIR/test_misc_hint"
"$BUILD_DIR/test_flash_pabl"
"$BUILD_DIR/test_gpt_migrate"
"$BUILD_DIR/test_arb_scan"
"$BUILD_DIR/test_noavb_vbh_capture"
"$BUILD_DIR/test_pabld_util"
"$BUILD_DIR/test_pabld_config"
"$BUILD_DIR/test_pabld_baseline"
"$BUILD_DIR/test_pabld_daemon_ota"
"$BUILD_DIR/test_pabld_misc_cli"
python3 - "$BUILD_DIR/pabld_host" "$STAGE_DIR/webroot" "$STAGE_DIR" "$SCRIPT_DIR" <<'PY'
import base64
import glob
import hashlib
import http.server
import json
import os
import re
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

pabld_host, webroot, stage_dir, script_dir = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]

with tempfile.TemporaryDirectory() as td:
    cfg = os.path.join(td, "config.conf")
    missing_cfg = os.path.join(td, "nonexistent.conf")

    # Static AVB VBH baseline generator: version metadata is required and
    # rendered into the firmware header; malformed values must be rejected.
    import importlib.util
    vbh_gen_path = os.path.join(os.path.dirname(script_dir), "scripts", "gen_noavb_vbh_header.py")
    vspec = importlib.util.spec_from_file_location("pabl_test_vbh_gen", vbh_gen_path)
    vgen = importlib.util.module_from_spec(vspec)
    vspec.loader.exec_module(vgen)
    with open(os.path.join(os.path.dirname(script_dir), "config", "devices", "sm8750", "xiaomi-dada.json"),
              encoding="utf-8") as vf:
        vcfg = json.load(vf)
    vb = vgen.load_baseline(vcfg)
    assert vb[0] == 18496 and vb[1].hex() == "9f19a3374426126239c565ceccf1bd496bb572832c4c5bc187f4860f68930ad4", vb
    assert vb[2] == 245760 and vb[3] == 2475, vb
    vh = vgen.render_header(vb)
    assert "#define PABL_NO_AVB_STOCK_VBH_ENABLED 1" in vh, vh
    assert "#define PABL_NO_AVB_STOCK_VBH_OS_VERSION 245760U" in vh, vh
    assert "#define PABL_NO_AVB_STOCK_VBH_SECURITY_PATCH 2475U" in vh, vh
    for badkey, badval in (("os_version", None), ("security_patch", None),
                           ("os_version", True), ("security_patch", 0), ("os_version", 0x100000000)):
        vbad = json.loads(json.dumps(vcfg))
        if badval is None:
            del vbad["no_avb_vbh"][badkey]
        else:
            vbad["no_avb_vbh"][badkey] = badval
        try:
            vgen.load_baseline(vbad)
            raise AssertionError(f"generator accepted invalid {badkey}={badval!r}")
        except ValueError:
            pass

    # capture-vbh manual entry point rejects incomplete command lines before
    # touching any device/config path; full successful capture is covered by
    # the capture-unit tests below and on-device integration.
    cv_usage = subprocess.run([pabld_host, "capture-vbh", "--slot", "a", "--vbmeta", "vbmeta.img"],
                              capture_output=True, text=True)
    assert cv_usage.returncode == 2 and "--boot" in cv_usage.stderr, cv_usage.stderr
    cv_badopt = subprocess.run([pabld_host, "capture-vbh", "--bogus", "x"],
                               capture_output=True, text=True)
    assert cv_badopt.returncode == 2 and "unknown option" in cv_badopt.stderr, cv_badopt.stderr
    cv_missing = subprocess.run([pabld_host, "capture-vbh", "--slot"],
                                capture_output=True, text=True)
    assert cv_missing.returncode == 2 and "missing value" in cv_missing.stderr, cv_missing.stderr

    # End-to-end AOSP libavb CLI integration: compute-vbh, sync-vbh (with TWRP
    # stock/ override reconciliation), and dual-slot capture-vbh into PVH2 misc+0x3000.
    import struct as _st
    def _mk_avb0(pk: bytes, descs: bytes = b"", alg: int = 2, flags: int = 0) -> bytes:
        hdr = bytearray(256)
        hdr[0:4] = b"AVB0"
        _st.pack_into(">II", hdr, 4, 1, 2)
        pad_d = (8 - (len(descs) % 8)) % 8
        descs_p = descs + (b"\x00" * pad_d)
        pk_off = len(descs_p)
        aux_raw = descs_p + pk
        aux_sz = ((len(aux_raw) + 63) // 64) * 64
        aux = bytearray(aux_raw.ljust(aux_sz, b"\x00"))
        auth_sz = 64 if alg else 0
        _st.pack_into(">QQI", hdr, 12, auth_sz, aux_sz, alg)
        _st.pack_into(">QQQQ", hdr, 32, 0, 32 if alg else 0, 32 if alg else 0, 0)
        _st.pack_into(">QQ", hdr, 64, pk_off, len(pk))
        _st.pack_into(">QQ", hdr, 96, 0, len(descs_p))
        _st.pack_into(">I", hdr, 120, flags)
        auth = bytearray(auth_sz)
        if alg:
            auth[0:32] = hashlib.sha256(bytes(hdr) + bytes(aux)).digest()
        return bytes(hdr) + bytes(auth) + bytes(aux)

    def _mk_chain_desc(part_name: str, pk: bytes, rslot: int) -> bytes:
        nb = part_name.encode("ascii")
        body = _st.pack(">IIII", rslot, len(nb), len(pk), 0) + (b"\x00" * 60) + nb + pk
        pad = (8 - ((16 + len(body)) % 8)) % 8
        body_p = body + (b"\x00" * pad)
        return _st.pack(">QQ", 4, len(body_p)) + body_p

    def _mk_prop_desc(k: str, v: str) -> bytes:
        kb, vb = k.encode("ascii"), v.encode("ascii")
        body = _st.pack(">QQ", len(kb), len(vb)) + kb + b"\x00" + vb + b"\x00"
        pad = (8 - ((16 + len(body)) % 8)) % 8
        body_p = body + (b"\x00" * pad)
        return _st.pack(">QQ", 0, len(body_p)) + body_p

    def _wrap_footer(payload_prefix: bytes, avb0: bytes, total_sz: int = 131072) -> bytes:
        img = bytearray(total_sz)
        img[:len(payload_prefix)] = payload_prefix
        vb_off = 65536
        img[vb_off:vb_off + len(avb0)] = avb0
        ftr = bytearray(64)
        ftr[0:4] = b"AVBf"
        _st.pack_into(">IIQQQ", ftr, 4, 1, 0, vb_off, vb_off, len(avb0))
        img[total_sz - 64:] = ftr
        return bytes(img)

    vbh_pdir = os.path.join(td, "vbh_parts")
    vbh_sdir = os.path.join(td, "vbh_stock")
    os.makedirs(os.path.join(vbh_sdir, "slot_a"), exist_ok=True)
    os.makedirs(vbh_pdir, exist_ok=True)
    pk_root = b"R" * 1032
    pk_boot = b"B" * 520
    pk_rec = b"C" * 520
    pk_sys = b"S" * 1032
    boot_avb = _mk_avb0(pk_boot, _mk_prop_desc("com.android.build.boot.os_version", "15.0.0")
                        + _mk_prop_desc("com.android.build.boot.security_patch", "2026-04-01"))
    rec_avb = _mk_avb0(pk_rec)
    sys_avb = _mk_avb0(pk_sys)
    top_avb = _mk_avb0(pk_root, _mk_chain_desc("boot", pk_boot, 1)
                       + _mk_chain_desc("recovery", pk_rec, 2)
                       + _mk_chain_desc("vbmeta_system", pk_sys, 3))
    exp_vbh = hashlib.sha256(top_avb + boot_avb + rec_avb + sys_avb).hexdigest()
    exp_sz = len(top_avb) + len(boot_avb) + len(rec_avb) + len(sys_avb)
    boot_img_full = _wrap_footer(b"ANDROID!BOOT", boot_avb)
    rec_img_full = _wrap_footer(b"ANDROID!REC", rec_avb)
    for fn, blob in (("vbmeta_a.img", top_avb), ("boot_a.img", boot_img_full),
                     ("recovery_a.img", rec_img_full), ("vbmeta_system_a.img", sys_avb),
                     ("vbmeta_b.img", top_avb), ("boot_b.img", boot_img_full),
                     ("recovery_b.img", rec_img_full), ("vbmeta_system_b.img", sys_avb)):
        with open(os.path.join(vbh_pdir, fn), "wb") as f:
            f.write(blob)
    with open(os.path.join(vbh_sdir, "slot_a", "recovery.img"), "wb") as f:
        f.write(rec_img_full)

    r_comp = subprocess.run([pabld_host, "compute-vbh", "--json", "--slot", "a", "--part-dir", vbh_pdir],
                            capture_output=True, text=True, check=True)
    j_comp = json.loads(r_comp.stdout)["slots"][0]
    assert j_comp["vbh_sha256"] == exp_vbh and j_comp["total_vbmeta_size"] == exp_sz, j_comp
    assert j_comp["slice_count"] == 4 and j_comp["all_chain_keys_match"] is True, j_comp
    assert j_comp["used_stock_override"] is False, j_comp

    # Simulate TWRP replacing live recovery_a while stock/slot_a/recovery.img holds stock baseline
    with open(os.path.join(vbh_pdir, "recovery_a.img"), "wb") as f:
        f.write(b"ANDROID!TWRP_UNSIGNED" + (b"\x00" * 131000))
    vbh_misc = os.path.join(td, "vbh_misc.img")
    with open(vbh_misc, "wb") as f:
        f.write(b"\x00" * 65536)
    subprocess.run([pabld_host, "sync-vbh", "--slot", "a", "--misc-file", vbh_misc,
                    "--part-dir", vbh_pdir, "--stock-dir", vbh_sdir],
                   capture_output=True, text=True, check=True)
    r_ovr = subprocess.run([pabld_host, "compute-vbh", "--json", "--slot", "a",
                            "--part-dir", vbh_pdir, "--stock-dir", vbh_sdir],
                           capture_output=True, text=True, check=True)
    j_ovr = json.loads(r_ovr.stdout)["slots"][0]
    assert j_ovr["vbh_sha256"] == exp_vbh and j_ovr["used_stock_override"] is True, j_ovr

    # Also capture slot _b via capture-vbh and verify dual-slot PVH2 store at misc+0x3000
    subprocess.run([
        pabld_host, "capture-vbh", "--slot", "b", "--misc-file", vbh_misc,
        "--vbmeta", os.path.join(vbh_pdir, "vbmeta_b.img"),
        "--boot", os.path.join(vbh_pdir, "boot_b.img"),
        "--recovery", os.path.join(vbh_pdir, "recovery_b.img"),
        "--vbmeta-system", os.path.join(vbh_pdir, "vbmeta_system_b.img"),
    ], capture_output=True, text=True, check=True)
    with open(vbh_misc, "rb") as f:
        f.seek(0x3000)
        hdr_magic, hdr_ver, hdr_flags = _st.unpack("<IHH", f.read(8))
    assert hdr_magic == 0x32485650 and hdr_ver == 2 and hdr_flags == 0x0003, (hex(hdr_magic), hdr_ver, hdr_flags)

    # End-to-end ported/modified ROM rebuild-vbh guardrails, synthesis, backup preservation, and restore
    rb_sys = subprocess.run([pabld_host, "reboot-system", "--no-reboot"],
                            capture_output=True, text=True, check=True)
    assert "skipped" in rb_sys.stdout, rb_sys.stdout

    # Guardrail 1a: AVB2 mode (vbmeta_a present) MUST be blocked before touching disk
    avb2_check = subprocess.run(
        [pabld_host, "rebuild-vbh", "--dry-run", "--json", "--slot", "a",
         "--part-dir", vbh_pdir, "--misc-file", vbh_misc],
        capture_output=True, text=True, check=True,
    )
    avb2_j = json.loads(avb2_check.stdout)
    assert avb2_j["eligible"] is False and avb2_j["block_code"] == "avb2_mode", avb2_j
    avb2_apply = subprocess.run(
        [pabld_host, "rebuild-vbh", "--apply", "--json", "--slot", "a",
         "--part-dir", vbh_pdir, "--misc-file", vbh_misc],
        capture_output=True, text=True,
    )
    assert avb2_apply.returncode != 0, avb2_apply.stdout

    # Guardrail 1b: Legacy hole GPT (neither vbmeta_a nor xbmeta_a) MUST be blocked
    port_pdir = os.path.join(td, "port_parts")
    port_bdir = os.path.join(td, "port_backups")
    port_misc = os.path.join(td, "port_misc.img")
    os.makedirs(port_pdir, exist_ok=True)
    with open(port_misc, "wb") as f:
        f.write(b"\x00" * 65536)
    hole_check = subprocess.run(
        [pabld_host, "rebuild-vbh", "--dry-run", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        capture_output=True, text=True, check=True,
    )
    hole_j = json.loads(hole_check.stdout)
    assert hole_j["eligible"] is False and hole_j["block_code"] == "legacy_hole_gpt", hole_j

    # Guardrail 2: No OEM public key anywhere -> blocked to protect KeyMint static-fallback RoT
    blank_flags3 = _mk_avb0(b"", b"", alg=0, flags=3).ljust(65536, b"\x00")
    blank_sha = hashlib.sha256(blank_flags3).hexdigest()
    with open(os.path.join(port_pdir, "xbmeta_a.img"), "wb") as f:
        f.write(blank_flags3)
    nopk_check = subprocess.run(
        [pabld_host, "rebuild-vbh", "--dry-run", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        capture_output=True, text=True, check=True,
    )
    nopk_j = json.loads(nopk_check.stdout)
    assert nopk_j["eligible"] is False and nopk_j["block_code"] == "no_oem_pubkey", nopk_j

    # Populate ported ROM layout:
    # - xbmeta_a & vbmeta_system_a have flags=3 ALG_NONE blank vbmeta
    # - vbmeta_b holds genuine OEM public key (pk_root)
    # - boot_a has unsigned custom ANDROID! v4 header without AVBf footer
    # - dtbo_a has valid flags=0 AVBf footer
    with open(os.path.join(port_pdir, "vbmeta_system_a.img"), "wb") as f:
        f.write(blank_flags3)
    with open(os.path.join(port_pdir, "vbmeta_b.img"), "wb") as f:
        f.write(top_avb.ljust(65536, b"\x00"))
    custom_boot = bytearray(65536)
    custom_boot[0:8] = b"ANDROID!"
    _st.pack_into("<II", custom_boot, 40, 4, ((15 << 14) << 11) | ((26 << 4) | 10))
    with open(os.path.join(port_pdir, "boot_a.img"), "wb") as f:
        f.write(custom_boot)
    dtbo_avb = _mk_avb0(pk_rec)
    with open(os.path.join(port_pdir, "dtbo_a.img"), "wb") as f:
        f.write(_wrap_footer(b"DTBO_DATA", dtbo_avb))

    port_env = os.environ.copy()
    port_env["PABL_TEST_VBH_LIVE_DIGEST"] = ""
    port_env["PABL_TEST_VBH_LIVE_VERITY"] = ""

    dry_r = subprocess.run(
        [pabld_host, "rebuild-vbh", "--dry-run", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        env=port_env, capture_output=True, text=True, check=True,
    )
    dry_j = json.loads(dry_r.stdout)
    assert dry_j["eligible"] is True and dry_j["needs_rebuild"] is True, dry_j
    assert dry_j["diagnose_code"] == "ver_disabled" and dry_j["current_top_flags"] == 3, dry_j
    assert dry_j["oem_pk_source"] == "vbmeta_b", dry_j
    assert dry_j["oem_pk_sha256"] == hashlib.sha256(pk_root).hexdigest(), dry_j
    assert dry_j["chained_partitions"] == ["dtbo"] and dry_j["slice_count"] == 2, dry_j
    preview_digest = dry_j["cmdline_digest"]
    assert len(preview_digest) == 64 and any(c != "0" for c in preview_digest), dry_j

    # Apply one-shot synthesis
    app_r = subprocess.run(
        [pabld_host, "rebuild-vbh", "--apply", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        env=port_env, capture_output=True, text=True, check=True,
    )
    app_j = json.loads(app_r.stdout)
    assert app_j["ok"] is True and app_j["already_synthesized"] is True, app_j
    assert app_j["reboot_pending"] is True and app_j["diagnose_code"] == "reboot_pending", app_j
    assert app_j["cmdline_digest"] == preview_digest, (app_j["cmdline_digest"], preview_digest)
    assert app_j["backup_available"] is True and app_j["backup_orig_sha256"] == blank_sha, app_j

    # Re-applying with --force must preserve the pre-synthesis original backup, not overwrite it
    app2_r = subprocess.run(
        [pabld_host, "rebuild-vbh", "--apply", "--force", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        env=port_env, capture_output=True, text=True, check=True,
    )
    app2_j = json.loads(app2_r.stdout)
    assert app2_j["backup_orig_sha256"] == blank_sha, app2_j

    # Simulate post-reboot with matching live bootconfig props -> synthesized_ok
    booted_env = port_env.copy()
    booted_env["PABL_TEST_VBH_LIVE_DIGEST"] = preview_digest
    booted_env["PABL_TEST_VBH_LIVE_VERITY"] = "enforcing"
    ok_r = subprocess.run(
        [pabld_host, "rebuild-vbh", "--dry-run", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        env=booted_env, capture_output=True, text=True, check=True,
    )
    ok_j = json.loads(ok_r.stdout)
    assert ok_j["diagnose_code"] == "synthesized_ok" and ok_j["needs_rebuild"] is False, ok_j
    assert ok_j["reboot_pending"] is False and ok_j["already_synthesized"] is True, ok_j

    # Restore original flags=3 vbmeta and verify byte-exact restoration
    res_r = subprocess.run(
        [pabld_host, "rebuild-vbh", "--restore", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        env=port_env, capture_output=True, text=True, check=True,
    )
    res_j = json.loads(res_r.stdout)
    assert res_j["ok"] is True and res_j["backup_available"] is False, res_j
    assert res_j["diagnose_code"] == "ver_disabled" and res_j["needs_rebuild"] is True, res_j
    assert open(os.path.join(port_pdir, "xbmeta_a.img"), "rb").read() == blank_flags3

    # Hex-patched flags=3 stock vbmeta (tampered flags byte without recalculating AVB0 hash) -> top_invalid
    tampered_flags3 = bytearray(top_avb.ljust(65536, b"\x00"))
    tampered_flags3[123] = 0x03
    with open(os.path.join(port_pdir, "xbmeta_a.img"), "wb") as f:
        f.write(tampered_flags3)
    tamp_r = subprocess.run(
        [pabld_host, "rebuild-vbh", "--dry-run", "--json", "--slot", "a",
         "--part-dir", port_pdir, "--misc-file", port_misc, "--backup-dir", port_bdir],
        env=port_env, capture_output=True, text=True, check=True,
    )
    tamp_j = json.loads(tamp_r.stdout)
    assert tamp_j["eligible"] is True and tamp_j["diagnose_code"] == "top_invalid", tamp_j
    assert tamp_j["oem_pk_source"] == "vbmeta_b", tamp_j

    # Stock-OK protection: intact non-synthesized stock chain refuses accidental rebuild without --force
    stock_noavb_dir = os.path.join(td, "stock_noavb_parts")
    os.makedirs(stock_noavb_dir, exist_ok=True)
    for fn, blob in (("xbmeta_a.img", top_avb.ljust(65536, b"\x00")),
                     ("boot_a.img", boot_img_full),
                     ("recovery_a.img", rec_img_full),
                     ("vbmeta_system_a.img", sys_avb.ljust(65536, b"\x00"))):
        with open(os.path.join(stock_noavb_dir, fn), "wb") as f:
            f.write(blob)
    stock_misc = os.path.join(td, "stock_noavb_misc.img")
    with open(stock_misc, "wb") as f:
        f.write(b"\x00" * 65536)
    subprocess.run([pabld_host, "sync-vbh", "--slot", "a", "--misc-file", stock_misc,
                    "--part-dir", stock_noavb_dir], check=True, capture_output=True, text=True)
    stock_env = port_env.copy()
    stock_env["PABL_TEST_VBH_LIVE_DIGEST"] = exp_vbh
    stock_env["PABL_TEST_VBH_LIVE_VERITY"] = "enforcing"
    stk_dry = subprocess.run(
        [pabld_host, "rebuild-vbh", "--dry-run", "--json", "--slot", "a",
         "--part-dir", stock_noavb_dir, "--misc-file", stock_misc],
        env=stock_env, capture_output=True, text=True, check=True,
    )
    stk_j = json.loads(stk_dry.stdout)
    assert stk_j["diagnose_code"] == "stock_ok" and stk_j["needs_rebuild"] is False, stk_j
    stk_refuse = subprocess.run(
        [pabld_host, "rebuild-vbh", "--apply", "--json", "--slot", "a",
         "--part-dir", stock_noavb_dir, "--misc-file", stock_misc],
        env=stock_env, capture_output=True, text=True,
    )
    assert stk_refuse.returncode != 0, stk_refuse.stdout

    r = subprocess.run([pabld_host, "config-get", "--json", "--config-file", missing_cfg],
                       capture_output=True, text=True, check=True)
    d = json.loads(r.stdout)
    assert d["config_exists"] is False
    assert d["pinned_partitions"] == ["abl"], d
    assert d["ksud_restore_init_boot"] is True, d
    assert d["ksud_patch_ota"] is True, d
    assert d["ksud_kmi"] == "auto", d
    assert d["manifest_url"] == "https://raw.githubusercontent.com/WASDDestroy/post-abl-fastboot/main/update.json", d
    assert "recovery_exists" in d and "recovery_pinned_present" in d and "recovery_stock_present" in d, d
    assert "drain_shadows" in d and isinstance(d["drain_shadows"], list), d

    with open(cfg, "w", encoding="utf-8") as f:
        f.write("# user comment\n")
        f.write("device_id=mojito\n")
        f.write("gpt_holes=tb522\n")
        f.write("pinned_partitions=abl,xbl\n")
        f.write("pinned_partitions=stale_dup\n")

    subprocess.run([
        pabld_host, "config-set", "--config-file", cfg,
        "--pinned-partitions", "abl,xbl,recovery",
        "--ksud-restore-init-boot", "0",
        "--ksud-patch-ota", "0",
        "--ksud-kmi", "android15-6.6",
    ], check=True, capture_output=True, text=True)

    with open(cfg, "r", encoding="utf-8") as f:
        cfg_txt = f.read()
    assert "# user comment" in cfg_txt
    assert "device_id=mojito" in cfg_txt
    assert "gpt_holes=tb522" in cfg_txt
    assert "stale_dup" not in cfg_txt

    r = subprocess.run([pabld_host, "config-get", "--json", "--config-file", cfg],
                       capture_output=True, text=True, check=True)
    d = json.loads(r.stdout)
    assert d["config_exists"] is True
    assert d["pinned_partitions"] == ["abl", "xbl", "recovery"], d
    assert d["ksud_restore_init_boot"] is False, d
    assert d["ksud_patch_ota"] is False, d
    assert d["ksud_kmi"] == "android15-6.6", d

    subprocess.run([
        pabld_host, "config-set", "--config-file", cfg,
        "--pinned-partitions", "none",
        "--ksud-restore-init-boot", "1",
        "--ksud-patch-ota", "1",
        "--ksud-kmi", "auto",
    ], check=True, capture_output=True, text=True)
    r = subprocess.run([pabld_host, "config-get", "--json", "--config-file", cfg],
                       capture_output=True, text=True, check=True)
    d = json.loads(r.stdout)
    assert d["pinned_partitions"] == [], d
    assert d["ksud_restore_init_boot"] is True, d
    assert d["ksud_patch_ota"] is True, d
    assert d["ksud_kmi"] == "auto", d

    bad_cases = [
        ["--pinned-partitions", "boot"],
        ["--pinned-partitions", "init_boot"],
        ["--pinned-partitions", "recovery_a"],
        ["--pinned-partitions", "abl,abl"],
        ["--pinned-partitions", "../bad"],
        ["--pinned-partitions", "abl,,xbl"],
        ["--ksud-restore-init-boot", "2"],
        ["--ksud-patch-ota", "yes"],
        ["--ksud-kmi", "badkmi"],
    ]
    for args in bad_cases:
        bad = subprocess.run([pabld_host, "config-set", "--config-file", cfg] + args,
                             capture_output=True, text=True)
        assert bad.returncode != 0, f"Expected failure for {args}"

    # Verify stage-b64 --target import (>8 MiB exceeds PABL-FB 0x7FF000 cap) & init-baseline import
    work_dir = os.path.join(td, "work")
    stock_dir = os.path.join(td, "stock")
    pinned_dir = os.path.join(td, "pinned")
    ib_payload = b"ANDROID!" + (b"\x5A" * (8 * 1024 * 1024 + 4088))  # 8 MiB + 4 KiB
    ib_sha = hashlib.sha256(ib_payload).hexdigest()
    chunk_sz = 49152  # 48 KiB -> 64 KiB base64 (< 128 KiB Linux MAX_ARG_STRLEN)
    for idx in range(0, len(ib_payload), chunk_sz):
        flag = "--begin" if idx == 0 else "--append"
        b64 = base64.b64encode(ib_payload[idx:idx + chunk_sz]).decode("ascii")
        subprocess.run([
            pabld_host, "stage-b64", "--target", "import", "--work-dir", work_dir, flag, b64
        ], check=True, capture_output=True, text=True)
    cr = subprocess.run([
        pabld_host, "stage-b64", "--target", "import", "--work-dir", work_dir, "--commit"
    ], check=True, capture_output=True, text=True)
    assert ib_sha in cr.stdout, cr.stdout

    staged_ib = os.path.join(work_dir, "import_stage.img")
    twrp_img = os.path.join(td, "twrp.img")
    twrp_payload = b"ANDROID!" + (b"\x3C" * (64 * 1024 - 8))
    with open(twrp_img, "wb") as f:
        f.write(twrp_payload)

    subprocess.run([
        pabld_host, "init-baseline", "--slot", "a",
        "--stock-dir", stock_dir, "--pinned-dir", pinned_dir,
        "--no-reload", "--no-capture",
        "--stock-init-boot", staged_ib,
        "--pinned-recovery", twrp_img,
    ], check=True, capture_output=True, text=True)

    out_ib = os.path.join(stock_dir, "slot_a", "init_boot.img")
    out_rec = os.path.join(pinned_dir, "recovery.img")
    assert os.path.isfile(out_ib) and os.path.isfile(out_ib + ".sha256")
    assert os.path.isfile(out_rec) and os.path.isfile(out_rec + ".sha256")
    assert open(out_ib + ".sha256", encoding="utf-8").read().strip() == ib_sha
    assert open(out_rec + ".sha256", encoding="utf-8").read().strip() == hashlib.sha256(twrp_payload).hexdigest()

    subprocess.run([
        pabld_host, "stage-b64", "--target", "import", "--work-dir", work_dir, "--abort"
    ], check=True, capture_output=True, text=True)
    assert not os.path.exists(staged_ib)

    bad_img = os.path.join(td, "garbage.img")
    with open(bad_img, "wb") as f:
        f.write(b"NOT_ANDROID" * 512)
    for bad_flag in ("--stock-init-boot", "--pinned-recovery", "--stock-recovery"):
        bad_imp = subprocess.run([
            pabld_host, "init-baseline", "--slot", "a",
            "--stock-dir", stock_dir, "--pinned-dir", pinned_dir,
            "--no-reload", "--no-capture", bad_flag, bad_img,
        ], capture_output=True, text=True)
        assert bad_imp.returncode != 0, f"Expected failure for invalid magic on {bad_flag}"
    bad_blk = subprocess.run([
        pabld_host, "init-baseline", "--slot", "a",
        "--stock-dir", stock_dir, "--pinned-dir", pinned_dir,
        "--no-reload", "--no-capture", "--stock-init-boot", "/dev/block/fake_init_boot",
    ], capture_output=True, text=True)
    assert bad_blk.returncode != 0, "Expected /dev/block/ rejection for --stock-init-boot"

    # Verify webui-init combined JSON payload (capabilities + state + config + vbh + optional status_text)
    misc_file = os.path.join(td, "misc.img")
    with open(misc_file, "wb") as f:
        f.write(b"\x00" * 65536)
    wi = subprocess.run([
        pabld_host, "webui-init", "--json", "--include-status",
        "--config-file", cfg, "--misc-file", misc_file
    ], check=True, capture_output=True, text=True)
    wi_json = json.loads(wi.stdout)
    assert "state" in wi_json and "config" in wi_json and "vbh" in wi_json, wi_json
    assert wi_json.get("capabilities", {}).get("plugins_batch") is True, wi_json
    assert wi_json.get("capabilities", {}).get("daemon_batch") is True, wi_json
    assert wi_json.get("capabilities", {}).get("include_status") is True, wi_json
    assert isinstance(wi_json.get("status_text"), str) and "Device Profile" in wi_json["status_text"], wi_json
    assert "active_slot" in wi_json["state"] and "valid" in wi_json["state"], wi_json["state"]
    assert wi_json["config"]["pinned_partitions"] == [], wi_json["config"]
    assert isinstance(wi_json["config"].get("drain_shadows"), list), wi_json["config"]
    assert wi_json["config"]["ksud_kmi"] == "auto", wi_json["config"]

    # Verify list-dir (single-dir scan, .img filter, hidden filter, sort order, --all, error cases)
    ld_root = os.path.join(td, "list_dir_test")
    os.makedirs(os.path.join(ld_root, "sub"), exist_ok=True)
    os.makedirs(os.path.join(ld_root, ".hidden_dir"), exist_ok=True)
    older_img = os.path.join(ld_root, "older.img")
    newer_img = os.path.join(ld_root, "newer.img")
    hidden_img = os.path.join(ld_root, ".secret.img")
    song_mp3 = os.path.join(ld_root, "song.mp3")
    photo_jpg = os.path.join(ld_root, "photo.jpg")
    for p, content in (
        (older_img, b"OLD" * 100),
        (newer_img, b"NEW" * 200),
        (hidden_img, b"HID" * 50),
        (song_mp3, b"MP3" * 300),
        (photo_jpg, b"JPG" * 400),
    ):
        with open(p, "wb") as f:
            f.write(content)
    os.utime(older_img, (1700000100, 1700000100))
    os.utime(newer_img, (1700000200, 1700000200))

    ld1 = subprocess.run([pabld_host, "list-dir", "--json", ld_root],
                         check=True, capture_output=True, text=True)
    lj1 = json.loads(ld1.stdout)
    assert [(e["name"], e["type"]) for e in lj1["entries"]] == [
        ("sub", "dir"), ("newer.img", "file"), ("older.img", "file")
    ], lj1
    assert lj1["skipped"] == 4, lj1
    assert lj1["truncated"] is False, lj1
    assert lj1["parent"] == os.path.dirname(os.path.realpath(ld_root)), lj1

    ld2 = subprocess.run([pabld_host, "list-dir", "--json", "--all", ld_root],
                         check=True, capture_output=True, text=True)
    lj2 = json.loads(ld2.stdout)
    names2 = {e["name"] for e in lj2["entries"]}
    assert {"sub", ".hidden_dir", "newer.img", "older.img", ".secret.img", "song.mp3", "photo.jpg"} == names2, lj2
    assert lj2["skipped"] == 0, lj2

    for bad_dir in (os.path.join(td, "does_not_exist"), song_mp3):
        bad_ld = subprocess.run([pabld_host, "list-dir", "--json", bad_dir],
                                capture_output=True, text=True)
        assert bad_ld.returncode != 0, f"Expected failure for list-dir {bad_dir}"

    # Verify stage-b64 --begin-stdin / --append-stdin roundtrip
    stdin_work = os.path.join(td, "work_stdin")
    stdin_payload = bytes((i * 53 + 7) & 0xFF for i in range(300000))
    stdin_sha = hashlib.sha256(stdin_payload).hexdigest()
    half = 196608
    for idx, chunk in enumerate((stdin_payload[:half], stdin_payload[half:])):
        flag = "--begin-stdin" if idx == 0 else "--append-stdin"
        b64_txt = base64.b64encode(chunk).decode("ascii") + "\n"
        subprocess.run([
            pabld_host, "stage-b64", "--target", "import", "--work-dir", stdin_work, flag
        ], input=b64_txt, check=True, capture_output=True, text=True)
    sr = subprocess.run([
        pabld_host, "stage-b64", "--target", "import", "--work-dir", stdin_work, "--commit"
    ], check=True, capture_output=True, text=True)
    assert stdin_sha in sr.stdout, sr.stdout
    subprocess.run([
        pabld_host, "stage-b64", "--target", "import", "--work-dir", stdin_work, "--abort"
    ], check=True, capture_output=True, text=True)

    # Verify fetch-url against local HTTP & HTTPS servers (both curl and --no-curl native engine)
    fetch_payload = bytes((i * 37 + 13) & 0xFF for i in range(70000))
    fetch_sha = hashlib.sha256(fetch_payload).hexdigest()
    bad_sha = "0" * 64

    class FetchHandler(http.server.BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            pass

        def do_GET(self):
            if self.path == "/data.bin":
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(fetch_payload)))
                self.end_headers()
                self.wfile.write(fetch_payload)
            elif self.path == "/chunked.bin":
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Transfer-Encoding", "chunked")
                self.end_headers()
                for off in range(0, len(fetch_payload), 10000):
                    part = fetch_payload[off:off + 10000]
                    self.wfile.write(f"{len(part):x}\r\n".encode("ascii"))
                    self.wfile.write(part + b"\r\n")
                self.wfile.write(b"0\r\n\r\n")
            elif self.path == "/redir-abs":
                port = self.server.server_address[1]
                scheme = "https" if getattr(self.server, "is_tls", False) else "http"
                self.send_response(302)
                self.send_header("Location", f"{scheme}://127.0.0.1:{port}/data.bin")
                self.end_headers()
            elif self.path == "/sub/redir-rel":
                self.send_response(301)
                self.send_header("Location", "../data.bin")
                self.end_headers()
            elif self.path == "/404":
                self.send_response(404)
                self.send_header("Content-Length", "9")
                self.end_headers()
                self.wfile.write(b"not found")
            else:
                self.send_response(404)
                self.end_headers()

    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), FetchHandler)
    hport = httpd.server_address[1]
    ht = threading.Thread(target=httpd.serve_forever, daemon=True)
    ht.start()
    try:
        base_url = f"http://127.0.0.1:{hport}"
        no_proxy_env = os.environ.copy()
        no_proxy_env["no_proxy"] = "127.0.0.1,localhost"
        no_proxy_env["NO_PROXY"] = "127.0.0.1,localhost"

        for label, extra in (("curl", []), ("native", ["--no-curl"])):
            out_f = os.path.join(td, f"fetched_{label}.bin")
            r = subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/data.bin",
                "--out", out_f, "--sha256", fetch_sha,
                "--min-size", "1000", "--max-size", "100000", "--json",
            ] + extra, check=True, capture_output=True, text=True, env=no_proxy_env)
            meta = json.loads(r.stdout)
            assert meta["size"] == len(fetch_payload), (label, meta)
            assert meta["sha256"] == fetch_sha, (label, meta)
            assert meta["engine"] == label, (label, meta)
            assert open(out_f, "rb").read() == fetch_payload, label

            # --stdout mode
            rs = subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/data.bin", "--stdout",
            ] + extra, check=True, capture_output=True, env=no_proxy_env)
            assert rs.stdout == fetch_payload, label

            # 302 absolute redirect
            rr1 = os.path.join(td, f"redir_abs_{label}.bin")
            subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/redir-abs",
                "--out", rr1, "--sha256", fetch_sha,
            ] + extra, check=True, capture_output=True, text=True, env=no_proxy_env)
            assert open(rr1, "rb").read() == fetch_payload, label

            # 301 relative redirect
            rr2 = os.path.join(td, f"redir_rel_{label}.bin")
            subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/sub/redir-rel",
                "--out", rr2, "--sha256", fetch_sha,
            ] + extra, check=True, capture_output=True, text=True, env=no_proxy_env)
            assert open(rr2, "rb").read() == fetch_payload, label

            # Transfer-Encoding: chunked
            rc = os.path.join(td, f"chunked_{label}.bin")
            subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/chunked.bin",
                "--out", rc, "--sha256", fetch_sha,
            ] + extra, check=True, capture_output=True, text=True, env=no_proxy_env)
            assert open(rc, "rb").read() == fetch_payload, label

            # SHA mismatch must fail and leave no output or .tmp.* file
            bad_out = os.path.join(td, f"bad_sha_{label}.bin")
            rb = subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/data.bin",
                "--out", bad_out, "--sha256", bad_sha,
            ] + extra, capture_output=True, text=True, env=no_proxy_env)
            assert rb.returncode != 0, f"Expected SHA mismatch failure for {label}"
            assert not os.path.exists(bad_out) and not glob.glob(bad_out + ".tmp.*")

            # --max-size enforcement
            max_out = os.path.join(td, f"max_{label}.bin")
            rmx = subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/data.bin",
                "--out", max_out, "--max-size", "1024",
            ] + extra, capture_output=True, text=True, env=no_proxy_env)
            assert rmx.returncode != 0, f"Expected max-size failure for {label}"
            assert not os.path.exists(max_out) and not glob.glob(max_out + ".tmp.*")

            # --min-size enforcement
            min_out = os.path.join(td, f"min_{label}.bin")
            rmn = subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/data.bin",
                "--out", min_out, "--min-size", "999999",
            ] + extra, capture_output=True, text=True, env=no_proxy_env)
            assert rmn.returncode != 0, f"Expected min-size failure for {label}"
            assert not os.path.exists(min_out) and not glob.glob(min_out + ".tmp.*")

            # HTTP 404
            e404 = subprocess.run([
                pabld_host, "fetch-url", f"{base_url}/404", "--stdout",
            ] + extra, capture_output=True, text=True, env=no_proxy_env)
            assert e404.returncode != 0, f"Expected 404 failure for {label}"

            # Reject file:// URL
            efile = subprocess.run([
                pabld_host, "fetch-url", "file:///etc/passwd", "--stdout",
            ] + extra, capture_output=True, text=True, env=no_proxy_env)
            assert efile.returncode != 0, f"Expected file:// rejection for {label}"
    finally:
        httpd.shutdown()
        httpd.server_close()

    # Local HTTPS test with self-signed cert (SAN IP:127.0.0.1) for native TLS engine
    cert_path = os.path.join(td, "test_cert.pem")
    key_path = os.path.join(td, "test_key.pem")
    subprocess.run([
        "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
        "-keyout", key_path, "-out", cert_path, "-days", "1",
        "-subj", "/CN=127.0.0.1",
        "-addext", "subjectAltName=IP:127.0.0.1",
    ], check=True, capture_output=True, text=True)

    ssl_ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ssl_ctx.load_cert_chain(certfile=cert_path, keyfile=key_path)
    httpsd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), FetchHandler)
    httpsd.is_tls = True
    httpsd.socket = ssl_ctx.wrap_socket(httpsd.socket, server_side=True)
    sport = httpsd.server_address[1]
    st = threading.Thread(target=httpsd.serve_forever, daemon=True)
    st.start()
    try:
        surl = f"https://127.0.0.1:{sport}/data.bin"
        no_proxy_env = os.environ.copy()
        no_proxy_env["no_proxy"] = "127.0.0.1,localhost"
        no_proxy_env["NO_PROXY"] = "127.0.0.1,localhost"

        tls_out = os.path.join(td, "tls_ok.bin")
        rt_ok = subprocess.run([
            pabld_host, "fetch-url", surl,
            "--out", tls_out, "--sha256", fetch_sha,
            "--no-curl", "--ca-file", cert_path, "--json",
        ], check=True, capture_output=True, text=True, env=no_proxy_env)
        tm = json.loads(rt_ok.stdout)
        assert tm["engine"] == "native" and tm["sha256"] == fetch_sha, tm
        assert open(tls_out, "rb").read() == fetch_payload

        tls_untrusted = os.path.join(td, "tls_bad.bin")
        rt_bad = subprocess.run([
            pabld_host, "fetch-url", surl,
            "--out", tls_untrusted, "--no-curl",
        ], capture_output=True, text=True, env=no_proxy_env)
        assert rt_bad.returncode != 0, "Expected untrusted self-signed cert to be rejected"
        assert not os.path.exists(tls_untrusted)
    finally:
        httpsd.shutdown()
        httpsd.server_close()

    # Verify ota-check, stop-daemon, wait-ready and hot-install metadata/scripts
    def run_mock_unix_server(sock_path, responder):
        if os.path.exists(sock_path):
            os.unlink(sock_path)
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(sock_path)
        srv.listen(8)
        srv.settimeout(0.1)
        stop_ev = threading.Event()

        def serve():
            while not stop_ev.is_set():
                try:
                    conn, _ = srv.accept()
                except socket.timeout:
                    continue
                except OSError:
                    break
                with conn:
                    try:
                        data = conn.recv(256).decode("utf-8", "replace").strip()
                        reply = responder(data)
                        if reply:
                            conn.sendall(reply.encode("utf-8"))
                    except OSError:
                        pass

        th = threading.Thread(target=serve, daemon=True)
        th.start()
        return stop_ev, th, srv

    bid_file = os.path.join(td, "boot_id")
    cmp_file = os.path.join(td, "completed_boot_id")
    fake_proc = os.path.join(td, "fake_proc")
    ue_pid = 4321
    os.makedirs(os.path.join(fake_proc, str(ue_pid), "fd"), exist_ok=True)
    os.makedirs(os.path.join(fake_proc, str(ue_pid), "task", "100"), exist_ok=True)
    with open(bid_file, "w", encoding="utf-8") as f:
        f.write("11111111-2222-3333-4444-555555555555\n")
    with open(cmp_file, "w", encoding="utf-8") as f:
        f.write("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee\n")

    ota_sock = os.path.join(td, "ota.sock")
    ota_reply = {"val": "OK idle\n"}
    ev, th, srv = run_mock_unix_server(ota_sock, lambda req: ota_reply["val"] if req == "OTA_BUSY" else "ERR unknown\n")
    try:
        r_idle = subprocess.run([
            pabld_host, "ota-check", "--sock", ota_sock,
            "--ue-pid", str(ue_pid), "--proc-root", fake_proc,
            "--boot-id-file", bid_file, "--completed-boot-id-file", cmp_file,
        ], capture_output=True, text=True)
        assert r_idle.returncode == 0 and "OK idle" in r_idle.stdout, (r_idle.returncode, r_idle.stdout, r_idle.stderr)

        ota_reply["val"] = "BUSY migrate_in_progress\n"
        r_mig = subprocess.run([
            pabld_host, "ota-check", "--sock", ota_sock,
            "--ue-pid", str(ue_pid), "--proc-root", fake_proc,
            "--boot-id-file", bid_file, "--completed-boot-id-file", cmp_file,
        ], capture_output=True, text=True)
        assert r_mig.returncode == 2 and "migrate_in_progress" in r_mig.stdout, (r_mig.returncode, r_mig.stdout)

        ota_reply["val"] = "BUSY dirty_gpt_hole:vbmeta_a\n"
        r_hole = subprocess.run([
            pabld_host, "ota-check", "--sock", ota_sock,
            "--ue-pid", str(ue_pid), "--proc-root", fake_proc,
            "--boot-id-file", bid_file, "--completed-boot-id-file", cmp_file,
        ], capture_output=True, text=True)
        assert r_hole.returncode == 2 and "dirty_gpt_hole:vbmeta_a" in r_hole.stdout, (r_hole.returncode, r_hole.stdout)

        # Legacy daemon without OTA_BUSY returns ERR unknown command -> fall through to local checks (idle)
        ota_reply["val"] = "ERR unknown command\n"
        r_leg = subprocess.run([
            pabld_host, "ota-check", "--sock", ota_sock,
            "--ue-pid", str(ue_pid), "--proc-root", fake_proc,
            "--boot-id-file", bid_file, "--completed-boot-id-file", cmp_file,
        ], capture_output=True, text=True)
        assert r_leg.returncode == 0 and "OK idle" in r_leg.stdout, (r_leg.returncode, r_leg.stdout)
    finally:
        ev.set()
        srv.close()
        th.join(timeout=2)

    # Completed-this-boot (--no-daemon)
    with open(cmp_file, "w", encoding="utf-8") as f:
        f.write("11111111-2222-3333-4444-555555555555\n")
    r_done = subprocess.run([
        pabld_host, "ota-check", "--no-daemon",
        "--ue-pid", str(ue_pid), "--proc-root", fake_proc,
        "--boot-id-file", bid_file, "--completed-boot-id-file", cmp_file,
    ], capture_output=True, text=True)
    assert r_done.returncode == 2 and "ota_completed_pending_reboot" in r_done.stdout, (r_done.returncode, r_done.stdout)

    # Restore mismatched boot_id, test open block FD
    with open(cmp_file, "w", encoding="utf-8") as f:
        f.write("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee\n")
    fd5 = os.path.join(fake_proc, str(ue_pid), "fd", "5")
    os.symlink("/dev/block/loop9", fd5)
    r_fd = subprocess.run([
        pabld_host, "ota-check", "--no-daemon",
        "--ue-pid", str(ue_pid), "--proc-root", fake_proc,
        "--boot-id-file", bid_file, "--completed-boot-id-file", cmp_file,
    ], capture_output=True, text=True)
    assert r_fd.returncode == 2 and "ue_open_block_fd:/dev/block/loop9" in r_fd.stdout, (r_fd.returncode, r_fd.stdout)
    os.unlink(fd5)

    # Test active child process
    children_f = os.path.join(fake_proc, str(ue_pid), "task", "100", "children")
    with open(children_f, "w", encoding="utf-8") as f:
        f.write("201 \n")
    r_ch = subprocess.run([
        pabld_host, "ota-check", "--no-daemon",
        "--ue-pid", str(ue_pid), "--proc-root", fake_proc,
        "--boot-id-file", bid_file, "--completed-boot-id-file", cmp_file,
    ], capture_output=True, text=True)
    assert r_ch.returncode == 2 and "ue_active_child" in r_ch.stdout, (r_ch.returncode, r_ch.stdout)
    os.unlink(children_f)

    # Test wait-ready (ready and timeout when hook missing)
    wr_sock = os.path.join(td, "wr.sock")
    wr_reply = {"val": "OK hooked=1 pid=4321 global_mount=0 holes_ready=1 loops=2 lun4=alias-map(3)\n"}
    ev, th, srv = run_mock_unix_server(wr_sock, lambda req: wr_reply["val"] if req == "UE_STATUS" else "ERR\n")
    try:
        r_wr_ok = subprocess.run([
            pabld_host, "wait-ready", "--sock", wr_sock, "--require-hook", "--timeout-ms", "2000",
        ], capture_output=True, text=True)
        assert r_wr_ok.returncode == 0 and "hooked=1" in r_wr_ok.stdout, (r_wr_ok.returncode, r_wr_ok.stdout, r_wr_ok.stderr)

        wr_reply["val"] = "OK hooked=0 pid=-1 global_mount=0 holes_ready=1 loops=5 lun4=/dev/block/sde\n"
        r_wr_to = subprocess.run([
            pabld_host, "wait-ready", "--sock", wr_sock, "--require-hook", "--timeout-ms", "300",
        ], capture_output=True, text=True)
        assert r_wr_to.returncode == 1, (r_wr_to.returncode, r_wr_to.stdout, r_wr_to.stderr)
    finally:
        ev.set()
        srv.close()
        th.join(timeout=2)

    # Test stop-daemon (already stopped + active mock child daemon exiting on SHUTDOWN)
    sd_sock = os.path.join(td, "sd.sock")
    sd_pid_file = os.path.join(td, "sd.pid")
    r_sd0 = subprocess.run([
        pabld_host, "stop-daemon", "--sock", sd_sock, "--pid-file", sd_pid_file,
    ], capture_output=True, text=True)
    assert r_sd0.returncode == 0 and "already_stopped" in r_sd0.stdout, (r_sd0.returncode, r_sd0.stdout, r_sd0.stderr)

    mock_daemon_code = (
        "import os, socket, sys\n"
        "sock_p, pid_p = sys.argv[1], sys.argv[2]\n"
        "if os.path.exists(sock_p): os.unlink(sock_p)\n"
        "s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)\n"
        "s.bind(sock_p); s.listen(2)\n"
        "with open(pid_p, 'w') as f: f.write(f'{os.getpid()}\\n')\n"
        "c, _ = s.accept()\n"
        "req = c.recv(64).decode().strip()\n"
        "if req == 'SHUTDOWN': c.sendall(b'OK shutting_down\\n')\n"
        "c.close(); s.close()\n"
    )
    proc = subprocess.Popen([sys.executable, "-c", mock_daemon_code, sd_sock, sd_pid_file])
    for _ in range(50):
        if os.path.exists(sd_sock) and os.path.exists(sd_pid_file):
            break
        time.sleep(0.02)
    assert os.path.exists(sd_sock) and os.path.exists(sd_pid_file), "mock daemon did not start"
    r_sd1 = subprocess.run([
        pabld_host, "stop-daemon", "--sock", sd_sock, "--pid-file", sd_pid_file, "--timeout-ms", "3000",
    ], capture_output=True, text=True)
    assert r_sd1.returncode == 0 and f"pid={proc.pid}" in r_sd1.stdout, (r_sd1.returncode, r_sd1.stdout, r_sd1.stderr)
    proc.wait(timeout=3)
    assert not os.path.exists(sd_sock) and not os.path.exists(sd_pid_file)

    # End-to-end CLI test for pabld migrate-gpt (--dry-run, --apply, backup, idempotency)
    import zlib
    mig_disk = os.path.join(td, "legacy_lun4.img")
    mig_bdir = os.path.join(td, "mig_backups")
    os.makedirs(mig_bdir, exist_ok=True)
    lba_sz = 4096
    total_lbas = 256
    parts_legacy = [
        ("boot_a", 10, 19, b"\x11" * 16, b"\x01" * 16),
        # hole for vbmeta_a at 20..21
        ("dtbo_a", 22, 29, b"\x12" * 16, b"\x02" * 16),
        # hole for pvmfw_a at 30..45 (16 sectors = 64 KiB)
        ("abl_a", 46, 55, b"\x13" * 16, b"\x03" * 16),
        ("boot_b", 60, 69, b"\x11" * 16, b"\x11" * 16),
        ("vbmeta_b", 70, 71, b"\x14" * 16, b"\x14" * 16),
        ("dtbo_b", 72, 79, b"\x12" * 16, b"\x12" * 16),
        # hole for pvmfw_b at 80..95 (16 sectors = 64 KiB)
        ("abl_b", 96, 105, b"\x13" * 16, b"\x13" * 16),
    ]
    ent_arr = bytearray(128 * 128)
    for idx, (nm, fl, ll, tg, ug) in enumerate(parts_legacy):
        off = idx * 128
        ent_arr[off:off + 16] = tg
        ent_arr[off + 16:off + 32] = ug
        _st.pack_into("<QQQ", ent_arr, off + 32, fl, ll, 0)
        nm_u16 = nm.encode("utf-16-le")
        ent_arr[off + 56:off + 56 + len(nm_u16)] = nm_u16
    ecrc = zlib.crc32(ent_arr) & 0xFFFFFFFF
    def _mk_gpt_hdr(my_lba, alt_lba, ent_lba):
        h = bytearray(lba_sz)
        _st.pack_into("<8sIIIIQQQQ16sQIII", h, 0,
                      b"EFI PART", 0x00010000, 92, 0, 0,
                      my_lba, alt_lba, 6, total_lbas - 6,
                      b"\xAA" * 16, ent_lba, 128, 128, ecrc)
        hcrc = zlib.crc32(h[:92]) & 0xFFFFFFFF
        _st.pack_into("<I", h, 16, hcrc)
        return bytes(h)
    disk_img = bytearray(total_lbas * lba_sz)
    disk_img[lba_sz:2 * lba_sz] = _mk_gpt_hdr(1, total_lbas - 1, 2)
    disk_img[2 * lba_sz:2 * lba_sz + len(ent_arr)] = ent_arr
    disk_img[(total_lbas - 5) * lba_sz:(total_lbas - 5) * lba_sz + len(ent_arr)] = ent_arr
    disk_img[(total_lbas - 1) * lba_sz:total_lbas * lba_sz] = _mk_gpt_hdr(total_lbas - 1, 1, total_lbas - 5)
    with open(mig_disk, "wb") as f:
        f.write(disk_img)

    r_mdry = subprocess.run([
        pabld_host, "migrate-gpt", "--dry-run", "--disk", mig_disk, "--json",
    ], capture_output=True, text=True, check=True)
    j_mdry = json.loads(r_mdry.stdout)
    assert j_mdry["ok"] is True and j_mdry["status"] == "needs_migration", j_mdry
    assert j_mdry["xbmeta_a"] == [20, 21] and j_mdry["qvmfw_a"] == [30, 45] and j_mdry["qvmfw_b"] == [80, 95], j_mdry

    r_mapp = subprocess.run([
        pabld_host, "migrate-gpt", "--apply", "--disk", mig_disk, "--backup-dir", mig_bdir, "--json",
    ], capture_output=True, text=True, check=True)
    j_mapp = json.loads(r_mapp.stdout)
    assert j_mapp["ok"] is True and j_mapp["status"] == "migrated", j_mapp
    assert os.path.isfile(j_mapp["backup_main"]) and os.path.isfile(j_mapp["backup_bak"]), j_mapp

    r_mre = subprocess.run([
        pabld_host, "migrate-gpt", "--apply", "--disk", mig_disk, "--json",
    ], capture_output=True, text=True, check=True)
    j_mre = json.loads(r_mre.stdout)
    assert j_mre["ok"] is True and j_mre["status"] == "already_migrated", j_mre

# Verify module.prop archVer & shell syntax for all module scripts
mod_prop = open(os.path.join(stage_dir, "module.prop"), encoding="utf-8").read()
assert re.search(r"^archVer=[1-9][0-9]*$", mod_prop, re.M), f"Missing or invalid archVer in module.prop:\n{mod_prop}"
assert re.search(r"^updateJson=https://raw\.githubusercontent\.com/WASDDestroy/post-abl-fastboot/main/update\.json$", mod_prop, re.M), f"Unexpected updateJson in module.prop:\n{mod_prop}"
for sh_name in ("customize.sh", "hotinstall.sh", "post-fs-data.sh", "service.sh", "uninstall.sh"):
    sh_path = os.path.join(stage_dir, sh_name)
    assert os.path.isfile(sh_path), f"Missing module script: {sh_name}"
    subprocess.run(["sh", "-n", sh_path], check=True)
for extra_sh in (
    os.path.join(stage_dir, "plugins", "ksud_init_boot", "hook.sh"),
    os.path.join(script_dir, "examples", "dtbo_battery_unlock", "hook.sh"),
    os.path.join(script_dir, "examples", "dtbo_battery_unlock", "customize.sh"),
):
    assert os.path.isfile(extra_sh), f"Missing plugin script: {extra_sh}"
    subprocess.run(["sh", "-n", extra_sh], check=True)

# Plugin framework end-to-end host tests (discovery, overrides, security, ctl_fd, shadows, ksud_init_boot, dtbo)
with tempfile.TemporaryDirectory() as ptd:
    mod_d = os.path.join(ptd, "mod")
    data_d = os.path.join(ptd, "data")
    run_d = os.path.join(ptd, "run")
    os.makedirs(os.path.join(mod_d, "plugins"), exist_ok=True)
    os.makedirs(os.path.join(data_d, "plugins"), exist_ok=True)
    os.makedirs(os.path.join(data_d, "stock", "slot_a"), exist_ok=True)
    os.makedirs(os.path.join(data_d, "stock", "slot_b"), exist_ok=True)
    os.makedirs(os.path.join(data_d, "work"), exist_ok=True)
    os.makedirs(os.path.join(data_d, "logs"), exist_ok=True)
    os.makedirs(run_d, exist_ok=True)
    os.chmod(mod_d, 0o755)
    os.chmod(data_d, 0o700)
    os.chmod(run_d, 0o700)

    # Copy built-in ksud_init_boot into temp mod_dir
    shutil.copytree(
        os.path.join(stage_dir, "plugins", "ksud_init_boot"),
        os.path.join(mod_d, "plugins", "ksud_init_boot"),
    )
    os.chmod(os.path.join(mod_d, "plugins", "ksud_init_boot"), 0o755)
    os.chmod(os.path.join(mod_d, "plugins", "ksud_init_boot", "hook.sh"), 0o755)

    base_env = os.environ.copy()
    base_env.update({
        "PABL_MOD_DIR": mod_d,
        "PABL_DATA_DIR": data_d,
        "PABL_RUN_DIR": run_d,
        "PABL_HOST_TEST": "1",
    })

    def write_plugin(root, pid, conf_txt, script_txt, mode=0o755):
        pdir = os.path.join(root, "plugins", pid)
        os.makedirs(pdir, exist_ok=True)
        os.chmod(pdir, 0o755)
        with open(os.path.join(pdir, "plugin.conf"), "w", encoding="utf-8") as f:
            f.write(conf_txt)
        ep = os.path.join(pdir, "hook.sh")
        with open(ep, "w", encoding="utf-8") as f:
            f.write(script_txt)
        os.chmod(ep, mode)
        return pdir

    # 1. User override + insecure perm rejection + path escape rejection
    write_plugin(
        mod_d, "alpha",
        "api_version=1\nname=Alpha Mod\nevents=boot_completed\npriority=200\n",
        "#!/system/bin/sh\n\"$PABL_BIN\" plugin-meta --key who --val mod\nexit 0\n",
    )
    write_plugin(
        data_d, "alpha",
        "api_version=1\nname=Alpha User\nevents=boot_completed\npriority=200\n",
        "#!/system/bin/sh\n\"$PABL_BIN\" plugin-meta --key who --val user_override\n\"$PABL_BIN\" report --level info --code ALPHA_OK \"from override\"\nexit 0\n",
    )
    write_plugin(
        data_d, "bad_perm",
        "api_version=1\nevents=boot_completed\n",
        "#!/system/bin/sh\nexit 0\n",
        mode=0o777,
    )
    write_plugin(
        data_d, "bad_escape",
        "api_version=1\nevents=boot_completed\nentry=../escape.sh\n",
        "#!/system/bin/sh\nexit 0\n",
    )

    r_pl = subprocess.run([pabld_host, "plugins", "list", "--json"], env=base_env,
                          capture_output=True, text=True, check=True)
    plist = {p["id"]: p for p in json.loads(r_pl.stdout)}
    assert "ksud_init_boot" in plist and plist["ksud_init_boot"]["source"] == "module", plist
    assert plist["alpha"]["source"] == "user_override" and plist["alpha"]["valid"] is True, plist["alpha"]
    assert plist["bad_perm"]["valid"] is False and "permissions" in plist["bad_perm"]["invalid_reason"], plist["bad_perm"]
    assert plist["bad_escape"]["valid"] is False and "unsafe" in plist["bad_escape"]["invalid_reason"], plist["bad_escape"]

    # Trigger boot_completed -> alpha override runs and records META
    r_bc = subprocess.run([pabld_host, "plugins", "trigger", "boot_completed", "--plugin", "alpha"],
                          env=base_env, capture_output=True, text=True, check=True)
    assert "ran=1 ok=1" in r_bc.stdout, r_bc.stdout
    plist2 = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=base_env, capture_output=True, text=True, check=True
    ).stdout)}
    assert plist2["alpha"]["state"]["status"] == "OK", plist2["alpha"]
    assert plist2["alpha"]["state"]["meta"].get("who") == "user_override", plist2["alpha"]

    # Disable/enable via plugin_overrides + plugins batch (dedup, atomic validation, JSON output)
    subprocess.run([pabld_host, "plugins", "disable", "alpha", "--no-reload"], env=base_env, check=True, capture_output=True)
    plist3 = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=base_env, capture_output=True, text=True, check=True
    ).stdout)}
    assert plist3["alpha"]["enabled"] is False and plist3["alpha"]["has_override"] is True, plist3["alpha"]

    # Invalid ID in batch must fail before modifying any plugin override
    r_pb_bad = subprocess.run(
        [pabld_host, "plugins", "batch", "--enable", "alpha", "--disable", "nonexistent_plug", "--no-reload", "--json"],
        env=base_env, capture_output=True, text=True,
    )
    assert r_pb_bad.returncode != 0, r_pb_bad.stdout
    plist3b = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=base_env, capture_output=True, text=True, check=True
    ).stdout)}
    assert plist3b["alpha"]["enabled"] is False, "alpha should remain unchanged after rejected batch"

    # Valid batch with duplicate ID (last flag wins) + multiple plugins in one call
    r_pb_ok = subprocess.run(
        [pabld_host, "plugins", "batch", "--disable", "ksud_init_boot", "--disable", "alpha", "--enable", "alpha", "--no-reload", "--json"],
        env=base_env, capture_output=True, text=True, check=True,
    )
    pb_j = json.loads(r_pb_ok.stdout)
    assert pb_j["ok"] is True and len(pb_j["updated"]) == 2, pb_j
    pb_map = {p["id"]: p for p in pb_j["plugins"]}
    assert pb_map["alpha"]["enabled"] is True and pb_map["ksud_init_boot"]["enabled"] is False, pb_map
    # Restore ksud_init_boot enabled for subsequent tests
    subprocess.run([pabld_host, "plugins", "batch", "--enable", "ksud_init_boot", "--no-reload"],
                   env=base_env, check=True, capture_output=True)

    # Verify daemon-batch CLI sends single-connection BATCH..END frame
    batch_sock = os.path.join(ptd, "batch.sock")
    got_batch_wire = []
    bsrv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    bsrv.bind(batch_sock)
    bsrv.listen(2)
    def _batch_srv():
        c, _ = bsrv.accept()
        data = c.recv(4096).decode("utf-8", errors="replace")
        got_batch_wire.append(data)
        c.sendall(b"OK BATCH 2\nOK PONG\nOK reload_queued gen=1\nEND\n")
        c.close()
        bsrv.close()
    th_bs = threading.Thread(target=_batch_srv, daemon=True)
    th_bs.start()
    r_db = subprocess.run(
        [pabld_host, "daemon-batch", "--sock", batch_sock, "-c", "PING", "-c", "RELOAD_ASYNC"],
        env=base_env, capture_output=True, text=True, check=True,
    )
    th_bs.join(timeout=3)
    assert got_batch_wire and got_batch_wire[0] == "BATCH\nPING\nRELOAD_ASYNC\nEND\n", got_batch_wire
    assert "OK BATCH 2" in r_db.stdout and "OK PONG" in r_db.stdout, r_db.stdout

    # 2. Control FD verdicts: abort, warn+continue (allow_degrade=1 vs 0), fail_open, timeout pgid kill, shadow_add
    write_plugin(
        data_d, "gate_abort",
        "api_version=1\nevents=ota_pre_start\nfailure_policy=fail_closed\n",
        "#!/system/bin/sh\n\"$PABL_BIN\" report --level error --action abort --code TEST_DENY \"blocked by test\"\nexit 1\n",
    )
    r_ga = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_start", "--plugin", "gate_abort"],
                          env=base_env, capture_output=True, text=True)
    assert r_ga.returncode != 0 and "aborted=1" in r_ga.stdout and "fail_code=TEST_DENY" in r_ga.stdout, (r_ga.returncode, r_ga.stdout)

    write_plugin(
        data_d, "gate_warn_ok",
        "api_version=1\nevents=ota_pre_start\nfailure_policy=fail_closed\nallow_degrade=1\n",
        "#!/system/bin/sh\n\"$PABL_BIN\" report --level warn --action continue --code NODE_SKIP \"degraded safely\"\nexit 0\n",
    )
    r_gw1 = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_start", "--plugin", "gate_warn_ok"],
                           env=base_env, capture_output=True, text=True, check=True)
    assert "warn=1 aborted=0" in r_gw1.stdout, r_gw1.stdout

    write_plugin(
        data_d, "gate_warn_strict",
        "api_version=1\nevents=ota_pre_start\nfailure_policy=fail_closed\nallow_degrade=0\n",
        "#!/system/bin/sh\n\"$PABL_BIN\" report --level warn --action continue --code NODE_SKIP \"denied degrade\"\nexit 0\n",
    )
    r_gw2 = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_start", "--plugin", "gate_warn_strict"],
                           env=base_env, capture_output=True, text=True)
    assert r_gw2.returncode != 0 and "aborted=1" in r_gw2.stdout, (r_gw2.returncode, r_gw2.stdout)

    write_plugin(
        data_d, "gate_open",
        "api_version=1\nevents=ota_pre_start\nfailure_policy=fail_open\n",
        "#!/system/bin/sh\necho \"nonfatal stderr line\" >&2\nexit 2\n",
    )
    r_go = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_start", "--plugin", "gate_open"],
                          env=base_env, capture_output=True, text=True, check=True)
    assert "warn=1 aborted=0" in r_go.stdout, r_go.stdout

    write_plugin(
        data_d, "gate_timeout",
        "api_version=1\nevents=ota_pre_start\ntimeout_sec=1\nfailure_policy=fail_closed\n",
        "#!/system/bin/sh\nsleep 10 &\nwait\n",
    )
    r_gt = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_start", "--plugin", "gate_timeout"],
                          env=base_env, capture_output=True, text=True)
    assert r_gt.returncode != 0 and "fail_code=TIMEOUT" in r_gt.stdout, (r_gt.returncode, r_gt.stdout)

    # 3. SHADOW_ADD validation (accept valid dtbo under data_dir, reject reserved boot & outside path)
    shadow_img = os.path.join(data_d, "stock", "slot_a", "dtbo.img")
    with open(shadow_img, "wb") as f:
        f.write(b"DTBO" * 1024)
    outside_img = os.path.join(ptd, "outside.img")
    with open(outside_img, "wb") as f:
        f.write(b"OUTS" * 1024)
    write_plugin(
        data_d, "shadow_tester",
        "api_version=1\nevents=shadow_prepare\nmanaged_partitions=dtbo\n",
        f"#!/system/bin/sh\n"
        f"\"$PABL_BIN\" shadow-add --part boot --file \"{shadow_img}\"\n"
        f"\"$PABL_BIN\" shadow-add --part dtbo --file \"{outside_img}\"\n"
        f"\"$PABL_BIN\" shadow-add --part dtbo --file \"{shadow_img}\"\n"
        f"exit 0\n",
    )
    r_sh = subprocess.run([pabld_host, "plugins", "trigger", "shadow_prepare", "--plugin", "shadow_tester", "--slot", "a"],
                          env=base_env, capture_output=True, text=True, check=True)
    assert "shadows=1" in r_sh.stdout and "part=dtbo" in r_sh.stdout and "part=boot" not in r_sh.stdout, r_sh.stdout

    # managed_partitions conflict check in config-set
    cfg_conflict = os.path.join(ptd, "conflict.conf")
    r_cf = subprocess.run([pabld_host, "config-set", "--config-file", cfg_conflict, "--pinned-partitions", "abl,dtbo"],
                          env=base_env, capture_output=True, text=True)
    assert r_cf.returncode != 0 and "managed by plugin" in (r_cf.stderr + r_cf.stdout), (r_cf.returncode, r_cf.stderr)

    # 4. Built-in ksud_init_boot self-hosting test with mock ksud & target init_boot file
    stock_ib_a = os.path.join(data_d, "stock", "slot_a", "init_boot.img")
    with open(stock_ib_a, "wb") as f:
        f.write(b"ANDROID!" + b"\x11" * 4088)
    mock_ib_b = os.path.join(ptd, "dev_init_boot_b.img")
    with open(mock_ib_b, "wb") as f:
        f.write(b"ANDROID!" + b"\x22" * 4088)
    mock_ksud = os.path.join(ptd, "mock_ksud.sh")
    ksud_trace = os.path.join(ptd, "ksud_trace.txt")
    with open(mock_ksud, "w", encoding="utf-8") as f:
        f.write(
            f"#!/bin/sh\n"
            f"echo \"$*\" >> \"{ksud_trace}\"\n"
            f"if [ \"$1\" = \"boot-info\" ] && [ \"$2\" = \"current-kmi\" ]; then echo android15-6.6; exit 0; fi\n"
            f"if [ \"$1\" = \"boot-patch\" ]; then echo \"patched ok\"; exit 0; fi\n"
            f"exit 1\n"
        )
    os.chmod(mock_ksud, 0o755)
    ksud_env = base_env.copy()
    ksud_env["PABL_KSUD_BIN"] = mock_ksud
    ksud_env["PABL_TEST_INIT_BOOT_DEV"] = mock_ib_b

    r_ks1 = subprocess.run([pabld_host, "plugins", "trigger", "shadow_prepare", "--plugin", "ksud_init_boot", "--slot", "a"],
                           env=ksud_env, capture_output=True, text=True, check=True)
    assert "shadows=1" in r_ks1.stdout and "part=init_boot" in r_ks1.stdout, r_ks1.stdout

    r_ks2 = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_migrate", "--plugin", "ksud_init_boot", "--slot", "a", "--target-slot", "b"],
                           env=ksud_env, capture_output=True, text=True, check=True)
    assert "ran=1 ok=1 warn=0 aborted=0" in r_ks2.stdout, r_ks2.stdout

    # Missing ksud must fail-closed during ota_pre_migrate
    r_ks_miss = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_migrate", "--plugin", "ksud_init_boot", "--slot", "a", "--target-slot", "b"],
                               env=base_env, capture_output=True, text=True)
    assert r_ks_miss.returncode != 0 and "fail_code=KSUD_MISSING" in r_ks_miss.stdout, (r_ks_miss.returncode, r_ks_miss.stdout)

    r_ks3 = subprocess.run([pabld_host, "plugins", "trigger", "ota_post_migrate", "--plugin", "ksud_init_boot", "--slot", "a", "--target-slot", "b"],
                           env=ksud_env, capture_output=True, text=True, check=True)
    assert "ran=1 ok=1 warn=0 aborted=0" in r_ks3.stdout, r_ks3.stdout
    stock_ib_b = os.path.join(data_d, "stock", "slot_b", "init_boot.img")
    assert os.path.isfile(stock_ib_b) and os.path.getsize(stock_ib_b) == 4096
    trace_txt = open(ksud_trace, encoding="utf-8").read()
    assert "boot-patch --ota --kmi " in trace_txt and "--flash" in trace_txt, trace_txt

    # 5. Example dtbo_battery_unlock end-to-end test (physical_restore + post_migrate + rollback + active-slot guard)
    shutil.copytree(
        os.path.join(script_dir, "examples", "dtbo_battery_unlock"),
        os.path.join(data_d, "plugins", "dtbo_battery_unlock"),
    )
    dtbo_pdir = os.path.join(data_d, "plugins", "dtbo_battery_unlock")
    os.chmod(dtbo_pdir, 0o755)
    os.chmod(os.path.join(dtbo_pdir, "hook.sh"), 0o755)
    mock_patcher = os.path.join(dtbo_pdir, "patch_dtbo")
    with open(mock_patcher, "w", encoding="utf-8") as f:
        f.write("#!/bin/sh\nprintf 'UNLOCKED' > \"$2\"\ndd if=\"$1\" bs=1 skip=8 >> \"$2\" 2>/dev/null\nexit 0\n")
    os.chmod(mock_patcher, 0o755)

    dtbo_pdata = os.path.join(data_d, "plugin_data", "dtbo_battery_unlock")
    os.makedirs(dtbo_pdata, exist_ok=True)
    with open(os.path.join(dtbo_pdata, "settings.conf"), "w", encoding="utf-8") as f:
        f.write("DTBO_MODE=physical_restore\n")
    stock_dtbo_a_bytes = b"STOCK_A_" + b"\xAA" * 4088
    patched_dtbo_a_bytes = b"UNLOCKED" + b"\xAA" * 4088
    stock_dtbo_b_bytes = b"STOCK_B_" + b"\xBB" * 4088
    with open(os.path.join(dtbo_pdata, "stock_dtbo_a.img"), "wb") as f:
        f.write(stock_dtbo_a_bytes)
    dev_dtbo_a = os.path.join(ptd, "dev_dtbo_a.img")
    dev_dtbo_b = os.path.join(ptd, "dev_dtbo_b.img")
    with open(dev_dtbo_a, "wb") as f:
        f.write(patched_dtbo_a_bytes)
    with open(dev_dtbo_b, "wb") as f:
        f.write(stock_dtbo_b_bytes)

    dtbo_env = base_env.copy()
    dtbo_env["PABL_TEST_DTBO_ACTIVE_DEV"] = dev_dtbo_a
    dtbo_env["PABL_TEST_DTBO_TARGET_DEV"] = dev_dtbo_b

    # Verify block-write refuses active slot without --allow-active-slot
    r_bw_deny = subprocess.run([
        pabld_host, "block-write", "--part", "dtbo", "--slot", "a",
        "--dev", dev_dtbo_a, "--in", os.path.join(dtbo_pdata, "stock_dtbo_a.img")
    ], env={**dtbo_env, "PABL_ACTIVE_SLOT": "a"}, capture_output=True, text=True)
    assert r_bw_deny.returncode != 0 and "allow-active-slot" in r_bw_deny.stderr, r_bw_deny.stderr

    # ota_pre_start -> restores stock_dtbo_a to active device
    subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_start", "--plugin", "dtbo_battery_unlock", "--slot", "a", "--target-slot", "b"],
                   env=dtbo_env, check=True, capture_output=True)
    assert open(dev_dtbo_a, "rb").read() == stock_dtbo_a_bytes

    # ota_migrate_failed -> rolls active device back to patched_dtbo_a
    subprocess.run([pabld_host, "plugins", "trigger", "ota_migrate_failed", "--plugin", "dtbo_battery_unlock", "--slot", "a", "--target-slot", "b"],
                   env=dtbo_env, check=True, capture_output=True)
    assert open(dev_dtbo_a, "rb").read() == patched_dtbo_a_bytes

    # ota_post_migrate -> archives stock_dtbo_b and flashes UNLOCKED dtbo_b
    subprocess.run([pabld_host, "plugins", "trigger", "ota_post_migrate", "--plugin", "dtbo_battery_unlock", "--slot", "a", "--target-slot", "b"],
                   env=dtbo_env, check=True, capture_output=True)
    assert open(os.path.join(dtbo_pdata, "stock_dtbo_b.img"), "rb").read() == stock_dtbo_b_bytes
    assert open(dev_dtbo_b, "rb").read() == b"UNLOCKED" + b"\xBB" * 4088

    # dtbo shadow mode + graceful degrade on rc=42
    with open(os.path.join(dtbo_pdata, "settings.conf"), "w", encoding="utf-8") as f:
        f.write("DTBO_MODE=shadow\nDEGRADE_ON_NODE_MISSING=1\n")
    r_dt_sh = subprocess.run([pabld_host, "plugins", "trigger", "shadow_prepare", "--plugin", "dtbo_battery_unlock", "--slot", "a"],
                             env=dtbo_env, capture_output=True, text=True, check=True)
    assert "shadows=1" in r_dt_sh.stdout and "part=dtbo" in r_dt_sh.stdout, r_dt_sh.stdout
    with open(mock_patcher, "w", encoding="utf-8") as f:
        f.write("#!/bin/sh\nexit 42\n")
    os.chmod(mock_patcher, 0o755)
    with open(dev_dtbo_b, "wb") as f:
        f.write(stock_dtbo_b_bytes)
    r_dt_deg = subprocess.run([pabld_host, "plugins", "trigger", "ota_post_migrate", "--plugin", "dtbo_battery_unlock", "--slot", "a", "--target-slot", "b"],
                              env=dtbo_env, capture_output=True, text=True, check=True)
    assert "warn=1 aborted=0" in r_dt_deg.stdout, r_dt_deg.stdout
    assert open(dev_dtbo_b, "rb").read() == stock_dtbo_b_bytes

    # External `pabld report` over Unix socket
    rep_sock = os.path.join(ptd, "report.sock")
    got_rep = []
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(rep_sock)
    srv.listen(2)
    def _rep_srv():
        c, _ = srv.accept()
        got_rep.append(c.recv(512).decode("utf-8", errors="replace").strip())
        c.sendall(b"OK\n")
        c.close()
        srv.close()
    th_rep = threading.Thread(target=_rep_srv, daemon=True)
    th_rep.start()
    subprocess.run([
        pabld_host, "report", "--plugin", "alpha", "--event", "boot_completed",
        "--level", "warn", "--code", "EXT_WARN", "--sock", rep_sock, "hello", "daemon"
    ], env=base_env, check=True, capture_output=True)
    th_rep.join(timeout=3)
    assert got_rep and got_rep[0].startswith("PLUGIN_REPORT external alpha boot_completed warn continue EXT_WARN hello daemon"), got_rep

    # 6. Plugin config-get/set (shell-safe quoting + schema), web-read (base64 + symlink escape), and shell notify
    plist_dtbo = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=base_env, capture_output=True, text=True, check=True
    ).stdout)}
    assert plist_dtbo["dtbo_battery_unlock"]["has_schema"] is True, plist_dtbo["dtbo_battery_unlock"]
    assert plist_dtbo["dtbo_battery_unlock"]["has_web_ui"] is True, plist_dtbo["dtbo_battery_unlock"]

    tricky_val = "foo'bar $(touch /tmp/pabl_should_not_exist) baz"
    subprocess.run([
        pabld_host, "plugins", "config-set", "dtbo_battery_unlock", "--no-reload",
        "--set", "DTBO_MODE=shadow",
        "--set", f"PATCH_CMD={tricky_val}",
        "--set", "NOTIFY_ON_EVENT=1",
    ], env=base_env, check=True, capture_output=True, text=True)

    r_cg = subprocess.run([pabld_host, "plugins", "config-get", "dtbo_battery_unlock", "--json"],
                          env=base_env, capture_output=True, text=True, check=True)
    cg = json.loads(r_cg.stdout)
    assert cg["has_schema"] is True and cg["has_web_ui"] is True, cg
    schema_obj = json.loads(base64.b64decode(cg["schema_b64"]).decode("utf-8"))
    assert len(schema_obj["fields"]) >= 3, schema_obj
    assert cg["values"]["PATCH_CMD"] == tricky_val, cg["values"]

    # Verify POSIX sh sourcing settings.conf preserves literal value without executing $(...)
    sh_val = subprocess.run(
        ["sh", "-c", f'. "{os.path.join(dtbo_pdata, "settings.conf")}"; printf "%s" "$PATCH_CMD"'],
        capture_output=True, text=True, check=True
    ).stdout
    assert sh_val == tricky_val, (sh_val, tricky_val)
    assert not os.path.exists("/tmp/pabl_should_not_exist")

    # Reject invalid setting key
    r_bad_k = subprocess.run([
        pabld_host, "plugins", "config-set", "dtbo_battery_unlock", "--no-reload",
        "--set", "BAD-KEY=1"
    ], env=base_env, capture_output=True, text=True)
    assert r_bad_k.returncode != 0, r_bad_k.stdout

    # web-read returns valid base64 HTML, and symlink escape is blocked
    r_wr = subprocess.run([pabld_host, "plugins", "web-read", "dtbo_battery_unlock"],
                          env=base_env, capture_output=True, text=True, check=True)
    decoded_html = base64.b64decode(r_wr.stdout.strip()).decode("utf-8")
    assert "PablPluginBridge" in decoded_html and "DTBO Battery Unlock" in decoded_html
    sym_pdir = write_plugin(data_d, "sym_web", "api_version=1\nevents=boot_completed\n", "#!/system/bin/sh\nexit 0\n")
    os.makedirs(os.path.join(sym_pdir, "web"), exist_ok=True)
    os.symlink("/etc/passwd", os.path.join(sym_pdir, "web", "index.html"))
    r_wr_bad = subprocess.run([pabld_host, "plugins", "web-read", "sym_web"],
                              env=base_env, capture_output=True, text=True)
    assert r_wr_bad.returncode != 0 and "escapes" in r_wr_bad.stderr, (r_wr_bad.returncode, r_wr_bad.stderr)

    # Mock /system/bin/cmd notification post: verify exact MessagingStyle argv via CLI and Control FD NOTIFY
    notify_log = os.path.join(ptd, "notify_args.log")
    mock_cmd = os.path.join(ptd, "mock_cmd.sh")
    with open(mock_cmd, "w", encoding="utf-8") as f:
        f.write(f"#!/bin/sh\nfor a in \"$@\"; do printf '%s|' \"$a\"; done >> \"{notify_log}\"\nprintf '\\n' >> \"{notify_log}\"\nexit 0\n")
    os.chmod(mock_cmd, 0o755)

    subprocess.run([
        pabld_host, "notify", "--title", "PABL:Title", "--tag", "pabl_test_tag",
        "--cmd", mock_cmd, "--force", "OTA", "done", "中文测试"
    ], env=base_env, check=True, capture_output=True, text=True)
    n_lines = open(notify_log, encoding="utf-8").read().splitlines()
    assert len(n_lines) == 1, n_lines
    parts = n_lines[0].split("|")
    assert parts[0:6] == ["notification", "post", "-t", "PABL:Title", "-S", "messaging"], parts
    assert parts[6] == "--conversation" and re.match(r"^\d\d-\d\d \d\d:\d\d$", parts[7]), parts
    assert parts[8] == "--message" and parts[9] == "PABL-Title:OTA done 中文测试", parts
    assert parts[10] == "pabl_test_tag" and parts[11] == "PABL:Title", parts

    # Trigger dtbo_battery_unlock with PABL_NOTIFY_CMD -> verifies Control FD NOTIFY path
    with open(os.path.join(dtbo_pdata, "settings.conf"), "w", encoding="utf-8") as f:
        f.write("DTBO_MODE=shadow\nDEGRADE_ON_NODE_MISSING=1\nNOTIFY_ON_EVENT=1\n")
    dtbo_notify_env = {**dtbo_env, "PABL_NOTIFY_CMD": mock_cmd}
    subprocess.run([
        pabld_host, "plugins", "trigger", "ota_post_migrate",
        "--plugin", "dtbo_battery_unlock", "--slot", "a", "--target-slot", "b"
    ], env=dtbo_notify_env, check=True, capture_output=True, text=True)
    n_lines2 = open(notify_log, encoding="utf-8").read().splitlines()
    assert len(n_lines2) == 2 and "pabl_plugin_dtbo_battery_unlock" in n_lines2[1], n_lines2

    # High/urgent CLI priority: verified AOSP BigTextStyle invocation & fallback chain
    n_hi_log = os.path.join(ptd, "notify_high.log")
    mock_hi_cmd = os.path.join(ptd, "mock_hi_cmd.sh")
    with open(mock_hi_cmd, "w", encoding="utf-8") as f:
        f.write(f"#!/bin/sh\nfor a in \"$@\"; do printf '%s|' \"$a\"; done >> \"{n_hi_log}\"\nprintf '\\n' >> \"{n_hi_log}\"\nexit 0\n")
    os.chmod(mock_hi_cmd, 0o755)
    subprocess.run([
        pabld_host, "notify", "--priority", "high", "--title", "ARB Guard", "--tag", "arb_alert",
        "--cmd", mock_hi_cmd, "--force", "OTA", "blocked"
    ], env=base_env, check=True, capture_output=True, text=True)
    subprocess.run([
        pabld_host, "notify", "--urgent", "--title", "ARB Guard", "--tag", "arb_urgent",
        "--cmd", mock_hi_cmd, "--force", "ARB", "bump"
    ], env=base_env, check=True, capture_output=True, text=True)
    hi_lines = open(n_hi_log, encoding="utf-8").read().splitlines()
    assert len(hi_lines) == 2, hi_lines
    assert hi_lines[0].split("|")[:-1] == [
        "notification", "post", "-t", "ARB Guard", "-S", "bigtext", "--bigtext", "OTA blocked", "arb_alert", "OTA blocked"
    ], hi_lines[0]
    assert hi_lines[1].split("|")[:-1] == [
        "notification", "post", "-t", "ARB Guard", "-S", "bigtext", "--bigtext", "ARB bump", "arb_urgent", "ARB bump"
    ], hi_lines[1]

    # Fallback 1: reject --bigtext -> retries `-S bigtext <tag> <body>`
    fb1_log = os.path.join(ptd, "notify_fb1.log")
    mock_fb1 = os.path.join(ptd, "mock_fb1.sh")
    with open(mock_fb1, "w", encoding="utf-8") as f:
        f.write(
            f"#!/bin/sh\n"
            f"for a in \"$@\"; do printf '%s|' \"$a\"; done >> \"{fb1_log}\"\nprintf '\\n' >> \"{fb1_log}\"\n"
            f"for a in \"$@\"; do [ \"$a\" = \"--bigtext\" ] && exit 2; done\nexit 0\n"
        )
    os.chmod(mock_fb1, 0o755)
    subprocess.run([
        pabld_host, "notify", "--priority", "urgent", "--title", "Alert", "--tag", "fb1_tag",
        "--cmd", mock_fb1, "--force", "Fallback", "1"
    ], env=base_env, check=True, capture_output=True, text=True)
    fb1_lines = open(fb1_log, encoding="utf-8").read().splitlines()
    assert len(fb1_lines) == 2, fb1_lines
    assert "--bigtext" in fb1_lines[0], fb1_lines[0]
    assert fb1_lines[1].split("|")[:-1] == [
        "notification", "post", "-t", "Alert", "-S", "bigtext", "fb1_tag", "Fallback 1"
    ], fb1_lines[1]

    # Fallback 2: reject -S style -> retries plain `notification post -t <title> <tag> <body>`
    fb2_log = os.path.join(ptd, "notify_fb2.log")
    mock_fb2 = os.path.join(ptd, "mock_fb2.sh")
    with open(mock_fb2, "w", encoding="utf-8") as f:
        f.write(
            f"#!/bin/sh\n"
            f"for a in \"$@\"; do printf '%s|' \"$a\"; done >> \"{fb2_log}\"\nprintf '\\n' >> \"{fb2_log}\"\n"
            f"for a in \"$@\"; do [ \"$a\" = \"-S\" ] && exit 2; done\nexit 0\n"
        )
    os.chmod(mock_fb2, 0o755)
    subprocess.run([
        pabld_host, "notify", "--priority", "high", "--title", "Alert", "--tag", "fb2_tag",
        "--cmd", mock_fb2, "--force", "Fallback", "2"
    ], env=base_env, check=True, capture_output=True, text=True)
    fb2_lines = open(fb2_log, encoding="utf-8").read().splitlines()
    assert len(fb2_lines) == 3, fb2_lines
    assert fb2_lines[2].split("|")[:-1] == [
        "notification", "post", "-t", "Alert", "fb2_tag", "Fallback 2"
    ], fb2_lines[2]

    # Control FD NOTIFY priority=urgent (plus invalid priority fallback to default)
    prio_pdir = os.path.join(data_d, "plugins", "notify_prio_demo")
    os.makedirs(prio_pdir, exist_ok=True)
    with open(os.path.join(prio_pdir, "plugin.conf"), "w", encoding="utf-8") as f:
        f.write("api_version=1\nname=Notify Prio Demo\nversion=1.0.0\nevents=boot_completed\nentry=hook.sh\n")
    with open(os.path.join(prio_pdir, "hook.sh"), "w", encoding="utf-8") as f:
        f.write(
            "#!/system/bin/sh\n"
            "printf 'NOTIFY priority=urgent tag=ctl_urg title=ARB msg=Blocked OTA\\n' >&\"$PABL_CTL_FD\"\n"
            "printf 'NOTIFY priority=bogus tag=ctl_def title=Info msg=Normal note\\n' >&\"$PABL_CTL_FD\"\n"
        )
    os.chmod(os.path.join(prio_pdir, "hook.sh"), 0o755)
    ctl_nlog = os.path.join(ptd, "notify_ctl_prio.log")
    mock_ctl_cmd = os.path.join(ptd, "mock_ctl_cmd.sh")
    with open(mock_ctl_cmd, "w", encoding="utf-8") as f:
        f.write(f"#!/bin/sh\nfor a in \"$@\"; do printf '%s|' \"$a\"; done >> \"{ctl_nlog}\"\nprintf '\\n' >> \"{ctl_nlog}\"\nexit 0\n")
    os.chmod(mock_ctl_cmd, 0o755)
    subprocess.run([
        pabld_host, "plugins", "trigger", "boot_completed", "--plugin", "notify_prio_demo"
    ], env={**base_env, "PABL_NOTIFY_CMD": mock_ctl_cmd}, check=True, capture_output=True, text=True)
    ctl_lines = open(ctl_nlog, encoding="utf-8").read().splitlines()
    assert len(ctl_lines) == 2, ctl_lines
    assert ctl_lines[0].split("|")[:-1] == [
        "notification", "post", "-t", "ARB", "-S", "bigtext", "--bigtext", "Blocked OTA", "ctl_urg", "Blocked OTA"
    ], ctl_lines[0]
    assert ctl_lines[1].split("|")[0:6] == [
        "notification", "post", "-t", "Info", "-S", "messaging"
    ], ctl_lines[1]

    # 7. Plugin ZIP installer (flat + wrapped folder, prop validation, ELF/customize auto-0755, rollback, remove, list-dir --ext, stage-b64 --target plugin)
    import zipfile as _zf
    def make_zip(path, entries):
        with _zf.ZipFile(path, "w", _zf.ZIP_DEFLATED) as zf:
            for name, content in entries.items():
                zi = _zf.ZipInfo(name)
                zi.external_attr = 0  # simulate Windows ZIP without UNIX exec bits
                zf.writestr(zi, content)

    # 7a. Wrapped-folder ZIP with CRLF customize.sh and raw ELF binary (auto-0755 + non-interactive stdin EOF)
    wrapped_zip = os.path.join(ptd, "zip_demo_v1.zip")
    make_zip(wrapped_zip, {
        "zip_demo/pabl-fb-ota-plugin.prop": "id=zip_demo\r\napi_version=1\r\nname=ZIP Demo\r\nversion=1.0.0\r\n",
        "zip_demo/plugin.conf": "api_version=1\r\nname=ZIP Demo\r\nversion=1.0.0\r\nevents=boot_completed\r\nentry=hook.sh\r\n",
        "zip_demo/hook.sh": "#!/system/bin/sh\r\n\"$PABL_BIN\" plugin-meta --key ver --val 1.0.0\r\nexit 0\r\n",
        "zip_demo/native_tool": b"\x7fELF\x02\x01\x01\x00" + b"\x00" * 24,
        "zip_demo/customize.sh": (
            "#!/system/bin/sh\r\n"
            "test \"$PABL_NONINTERACTIVE\" = \"1\" || exit 10\r\n"
            "if read _line; then exit 11; fi\r\n"
            "echo \"installed v1\" > \"$PABL_PLUGIN_DATA_DIR/bootstrapped.txt\"\r\n"
            "echo \"bootstrap_ok_v1\"\r\n"
            "exit 0\r\n"
        ),
    })
    r_inst1 = subprocess.run([pabld_host, "plugins", "install", wrapped_zip, "--no-reload"],
                             env=base_env, capture_output=True, text=True, check=True)
    for stage_tok in (
        "Reading plugin archive",
        "Decompressing module",
        "Copying content to user plugin directory",
        "Running installation script",
        "bootstrap_ok_v1",
        "Installation script completed successfully",
        "OK: installed plugin 'zip_demo'",
    ):
        assert stage_tok in r_inst1.stdout, f"Missing '{stage_tok}' in install output:\n{r_inst1.stdout}"
    # Verify real-time incremental stdout streaming (tick 1 arrives before customize.sh finishes)
    stream_zip = os.path.join(ptd, "zip_stream.zip")
    make_zip(stream_zip, {
        "pabl-fb-ota-plugin.prop": "id=zip_stream\napi_version=1\nversion=1.0.0\n",
        "plugin.conf": "api_version=1\nversion=1.0.0\nevents=boot_completed\n",
        "hook.sh": "#!/system/bin/sh\nexit 0\n",
        "customize.sh": "#!/system/bin/sh\necho stream_tick_1\nsleep 0.4\necho stream_tick_2\nexit 0\n",
    })
    sp = subprocess.Popen(
        [pabld_host, "plugins", "install", stream_zip, "--no-reload"],
        env=base_env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1,
    )
    seen_tick1_while_running = False
    stream_lines = []
    for sline in sp.stdout:
        stream_lines.append(sline.strip())
        if "stream_tick_1" in sline and sp.poll() is None:
            seen_tick1_while_running = True
    sp_rc = sp.wait(timeout=10)
    sp_err = sp.stderr.read()
    assert sp_rc == 0, (sp_rc, stream_lines, sp_err)
    assert seen_tick1_while_running, f"Expected stream_tick_1 before process exit; got: {stream_lines}"
    assert any("stream_tick_2" in l for l in stream_lines), stream_lines
    subprocess.run([pabld_host, "plugins", "remove", "zip_stream", "--purge-data", "--no-reload"],
                   env=base_env, check=True, capture_output=True)
    zd_dir = os.path.join(data_d, "plugins", "zip_demo")
    assert (os.stat(os.path.join(zd_dir, "customize.sh")).st_mode & 0o777) == 0o755
    assert (os.stat(os.path.join(zd_dir, "hook.sh")).st_mode & 0o777) == 0o755
    assert (os.stat(os.path.join(zd_dir, "native_tool")).st_mode & 0o777) == 0o755
    assert open(os.path.join(data_d, "plugin_data", "zip_demo", "bootstrapped.txt")).read().strip() == "installed v1"

    # 7b. Upgrade ZIP with failing customize.sh -> must roll back cleanly to v1.0.0!
    bad_upg_zip = os.path.join(ptd, "zip_demo_v2_fail.zip")
    make_zip(bad_upg_zip, {
        "pabl-fb-ota-plugin.prop": "id=zip_demo\napi_version=1\nversion=2.0.0\n",
        "plugin.conf": "api_version=1\nversion=2.0.0\nevents=boot_completed\n",
        "hook.sh": "#!/system/bin/sh\nexit 0\n",
        "customize.sh": "#!/system/bin/sh\necho \"boom\"\nexit 9\n",
    })
    r_inst_fail = subprocess.run([pabld_host, "plugins", "install", bad_upg_zip, "--no-reload"],
                                 env=base_env, capture_output=True, text=True)
    assert r_inst_fail.returncode != 0 and "rc=9" in r_inst_fail.stderr, (r_inst_fail.returncode, r_inst_fail.stderr)
    assert "version=1.0.0" in open(os.path.join(zd_dir, "plugin.conf")).read()

    # 7c. Missing prop, traversal path, and symlink entry must all be rejected
    no_prop_zip = os.path.join(ptd, "no_prop.zip")
    make_zip(no_prop_zip, {"plugin.conf": "api_version=1\nevents=boot_completed\n", "hook.sh": "#!/system/bin/sh\nexit 0\n"})
    r_np = subprocess.run([pabld_host, "plugins", "install", no_prop_zip, "--no-reload"], env=base_env, capture_output=True, text=True)
    assert r_np.returncode != 0 and "pabl-fb-ota-plugin.prop" in r_np.stderr, r_np.stderr

    trav_zip = os.path.join(ptd, "trav.zip")
    make_zip(trav_zip, {"pabl-fb-ota-plugin.prop": "id=evil\napi_version=1\n", "../evil.sh": "bad"})
    r_tr = subprocess.run([pabld_host, "plugins", "install", trav_zip, "--no-reload"], env=base_env, capture_output=True, text=True)
    assert r_tr.returncode != 0 and "unsafe path" in r_tr.stderr, r_tr.stderr

    sym_zip = os.path.join(ptd, "sym.zip")
    with _zf.ZipFile(sym_zip, "w") as zf:
        zi = _zf.ZipInfo("evil_link")
        zi.external_attr = (0o120777 << 16)
        zf.writestr(zi, "/etc/passwd")
    r_sy = subprocess.run([pabld_host, "plugins", "install", sym_zip, "--no-reload"], env=base_env, capture_output=True, text=True)
    assert r_sy.returncode != 0 and "symlink" in r_sy.stderr, r_sy.stderr

    # 7d. list-dir --ext .zip & stage-b64 --target plugin & plugins remove
    ld_dir = os.path.join(ptd, "ld_zip_test")
    os.makedirs(ld_dir, exist_ok=True)
    open(os.path.join(ld_dir, "a.zip"), "wb").write(b"PK")
    open(os.path.join(ld_dir, "b.img"), "wb").write(b"IM")
    r_ldz = subprocess.run([pabld_host, "list-dir", "--json", "--ext", ".zip", ld_dir], capture_output=True, text=True, check=True)
    ldz_names = [e["name"] for e in json.loads(r_ldz.stdout)["entries"]]
    assert ldz_names == ["a.zip"], ldz_names

    raw_z = open(wrapped_zip, "rb").read()
    zb64 = base64.b64encode(raw_z).decode("ascii")
    st_work = os.path.join(ptd, "stage_work")
    subprocess.run([pabld_host, "stage-b64", "--target", "plugin", "--work-dir", st_work, "--begin-stdin"],
                   input=zb64, text=True, check=True, capture_output=True)
    subprocess.run([pabld_host, "stage-b64", "--target", "plugin", "--work-dir", st_work, "--commit"],
                   check=True, capture_output=True)
    assert open(os.path.join(st_work, "plugin_stage.zip"), "rb").read() == raw_z

    subprocess.run([pabld_host, "plugins", "remove", "zip_demo", "--purge-data", "--no-reload"],
                   env=base_env, check=True, capture_output=True)
    assert not os.path.exists(zd_dir) and not os.path.exists(os.path.join(data_d, "plugin_data", "zip_demo"))
cust_txt = open(os.path.join(stage_dir, "customize.sh"), encoding="utf-8").read()
for req_tok in ("ota-check", "check-pabl", "inst.pabl_not_installed", "MODULE_HOT_INSTALL_REQUEST=true", "MODULE_HOT_RUN_SCRIPT=hotinstall.sh", "KSU_HAS_HOT_INSTALL", "update_manifest_url=https://raw.githubusercontent.com/WASDDestroy/post-abl-fastboot/main/update.json"):
    assert req_tok in cust_txt, f"Missing '{req_tok}' in customize.sh"

pfd_txt = open(os.path.join(stage_dir, "post-fs-data.sh"), encoding="utf-8").read()
hot_txt = open(os.path.join(stage_dir, "hotinstall.sh"), encoding="utf-8").read()
assert "cleanup-preinit-mounts" in pfd_txt, "Missing cleanup-preinit-mounts in post-fs-data.sh"
assert "cleanup-preinit-mounts" in hot_txt, "Missing cleanup-preinit-mounts in hotinstall.sh"

sepol_txt = open(os.path.join(stage_dir, "sepolicy.rule"), encoding="utf-8").read()
for line in sepol_txt.splitlines():
    s = line.strip()
    if not s or s.startswith("#"):
        continue
    assert not s.startswith("type "), f"Forbidden custom type definition in sepolicy.rule: {s}"
    for bad_sepol in ("allow kernel ", "allow vold ", "allow init ", "adb_data_file", "execmem"):
        assert bad_sepol not in s, f"Forbidden broad rule '{bad_sepol}' in sepolicy.rule: {s}"

def load_locale(path):
    txt = open(path, encoding="utf-8").read()
    m = re.search(r"register\([^,]+,\s*(\{.*\})\s*\)\s*;?", txt, re.S)
    assert m, f"Cannot parse locale bundle: {path}"
    return json.loads(m.group(1))

en = load_locale(os.path.join(webroot, "locales", "en.js"))
zh = load_locale(os.path.join(webroot, "locales", "zh-CN.js"))
assert set(en.keys()) == set(zh.keys()), (
    f"Locale key mismatch: en-zh={set(en)-set(zh)} zh-en={set(zh)-set(en)}"
)

html = open(os.path.join(webroot, "index.html"), encoding="utf-8").read()
for removed_tok in ("writeManualHint", "dismissHint", "clearHint", "m_code", "m_name", "resolve-local-file"):
    assert removed_tok not in html, f"Removed token still present in index.html: {removed_tok}"
for required_tok in ("fetch-url", "extractGithubProxyPrefix", "ksuSpawn", "ksuRunAsync", "runPabldStream", "flushPluginToggleBatch", "refreshAfterMutation", "plugins\", \"batch\""):
    assert required_tok in html, f"Required token missing in index.html: {required_tok}"

used_keys = set(re.findall(r'data-i18n(?:-[a-z-]+)?="([^"]+)"', html))
used_keys |= set(re.findall(r'\bt\(\s*["\']([^"\']+)["\']', html))
used_keys |= set(re.findall(r'\bsetMsgKey\(\s*["\']([^"\']+)["\']', html))
webui_src_dir = os.path.join(script_dir, "webui_src", "src")
assert os.path.isdir(webui_src_dir), f"Missing Vue WebUI source directory: {webui_src_dir}"
for wroot, _, wfiles in os.walk(webui_src_dir):
    for wf in wfiles:
        if wf.endswith((".vue", ".js", ".ts")):
            wtxt = open(os.path.join(wroot, wf), encoding="utf-8").read()
            used_keys |= set(re.findall(r'\bt\(\s*["\']([^"\']+)["\']', wtxt))
used_keys.add("page.title")  # referenced inside i18n.js
missing_en = used_keys - set(en.keys())
missing_zh = used_keys - set(zh.keys())
unused_en = set(en.keys()) - used_keys
unused_zh = set(zh.keys()) - used_keys
assert not missing_en and not missing_zh, (
    f"Missing i18n keys: en={missing_en} zh={missing_zh}"
)
assert not unused_en and not unused_zh, (
    f"Unused i18n keys: en={unused_en} zh={unused_zh}"
)

assert "setUiTheme" in html and "window.PablApp" in html, "Missing Console/Miuix theme switcher bridge in index.html"
for boot_splash_tok in ('class="pabl-booting"', 'id="pabl_boot_splash"', "MIN_DISPLAY_MS = 750", "__pablDismissBootSplash", "__pablBootFailsafeTimer"):
    assert boot_splash_tok in html, f"Missing startup boot splash guard '{boot_splash_tok}' in index.html"
assert html.index('id="pabl_boot_splash"') < html.index('id="console_root"'), "Boot splash must precede #console_root in index.html"
for miuix_asset in ("miuix/miuix-ui.js", "miuix/miuix-ui.css"):
    ma_path = os.path.join(webroot, miuix_asset)
    assert os.path.isfile(ma_path) and os.path.getsize(ma_path) > 0, f"Missing built Miuix asset: {ma_path}"

assert "gConfig.ksud_restore_init_boot" in html, "Banner must be gated on gConfig.ksud_restore_init_boot"
for pabl_gate_tok in ("pabl_missing_banner", "pabl-not-installed", "pabl-feature-box", "isPablNotInstalled", "renderPablAvailabilityUi"):
    assert pabl_gate_tok in html, f"Missing PABL-FB missing gate token '{pabl_gate_tok}' in index.html"
for console_tab_tok in (
    'id="console_tabs"',
    'id="console_panel_home"',
    'id="console_panel_update"',
    'id="console_panel_settings"',
    'id="console_panel_plugins"',
    'id="console_panel_diag"',
    'data-i18n="nav.home"',
    'data-i18n="nav.update"',
    'data-i18n="nav.settings"',
    'data-i18n="nav.plugins"',
    'data-i18n="nav.diag"',
    "function setConsoleTab(",
    "#console_root.pabl-not-installed #console_tabs",
):
    assert console_tab_tok in html, f"Missing Console tab token '{console_tab_tok}' in index.html"
assert html.index('id="console_panel_home"') < html.index('id="btn_reload_info"') < html.index('id="console_panel_update"'), \
    "Console Home tab must contain device/version status controls"
assert html.index('id="console_panel_update"') < html.index('id="manifest_url"') < html.index('id="flash_pre"') < html.index('id="console_panel_settings"'), \
    "Console Update tab must contain check-updates and update PABL-FB sections"
assert html.index('id="console_panel_settings"') < html.index('id="cfg_boot_splash"') < html.index('id="cfg_screen_log"') < html.index('id="btn_save_policy"') < html.index('id="vbh_card"') < html.index('id="console_panel_plugins"'), \
    "Console Settings tab must contain boot prompt, early screen log, OTA policy/import, and VBHash repair sections"
assert html.index('id="console_panel_plugins"') < html.index('id="plugins_list"') < html.index('id="plugin_install_pre"') < html.index('id="console_panel_diag"'), \
    "Console Plugins tab must contain plugin management and installer sections"
assert html.index('id="console_panel_diag"') < html.index('id="status_pre"'), \
    "Console Status tab must contain status diagnostics"
m_vbh_jump = re.search(r"function\s+scrollToVbhCard\s*\([^)]*\)\s*\{([^}]*)", html)
assert m_vbh_jump and 'setConsoleTab("settings"' in m_vbh_jump.group(1), \
    "scrollToVbhCard() must switch Console to the settings tab before scrolling"
m_rcs = re.search(r"function\s+renderConfigStatus\s*\([^)]*\)\s*\{([^}]*)", html)
assert m_rcs and "renderKsuBanner()" in m_rcs.group(1), "renderKsuBanner() must be called inside renderConfigStatus()"
assert 'LICENSE_NOTICE_LS_KEY = "pabl_ota_license_notice_ack_v1"' in html, "Missing LICENSE_NOTICE_LS_KEY in index.html"
assert "LICENSE_NOTICE_DELAY_SEC = 10" in html, "First-open license notice must enforce 10s delay"
assert 'id="license_modal"' in html and "maybeShowFirstOpenLicenseNotice();" in html, "Missing first-open license notice modal hook"
m_rdu = re.search(r"function\s+renderDynamicUi\s*\([^)]*\)\s*\{([^}]*)", html)
assert m_rdu and "renderLicenseNoticeModal()" in m_rdu.group(1) and "renderPablAvailabilityUi()" in m_rdu.group(1), "renderLicenseNoticeModal() & renderPablAvailabilityUi() must be called inside renderDynamicUi()"
app_vue_txt = open(os.path.join(webui_src_dir, "App.vue"), encoding="utf-8").read()
home_vue_txt = open(os.path.join(webui_src_dir, "components", "HomePage.vue"), encoding="utf-8").read()
update_vue_txt = open(os.path.join(webui_src_dir, "components", "UpdatePage.vue"), encoding="utf-8").read()
miuix_css_txt = open(os.path.join(webui_src_dir, "styles.css"), encoding="utf-8").read()
assert "pablNotInstalled" in app_vue_txt and "pablNotInstalled" in home_vue_txt and "pablMissing.title" in home_vue_txt, "Miuix WebUI must alert and hide tabs when PABL-FB is not installed"
for flash_gate_tok in (
    "function hasOnlinePablUpdate(",
    "function hasLocalPablSelected(",
    "function updateFlashOptionsUi(",
    'id="online_flash_section"',
    'id="local_flash_action_row"',
    "onlinePablAvailable: hasOnlinePablUpdate()",
    "localPablSelected: hasLocalPablSelected()",
):
    assert flash_gate_tok in html, f"Missing flash-options visibility gate token '{flash_gate_tok}' in index.html"
for vue_flash_tok in (
    "onlinePablAvailable",
    "localPablSelected",
    "v-if=\"showFlashOptions\"",
    "v-if=\"showOnlineFlash\"",
    "v-if=\"showLocalFlash\"",
    "v-if=\"showFlashLog\"",
):
    assert vue_flash_tok in update_vue_txt, f"Missing flash-options visibility gate token '{vue_flash_tok}' in UpdatePage.vue"
m_body_miuix_css = re.search(r"body\.theme-miuix\s*\{([^}]*)\}", miuix_css_txt)
assert m_body_miuix_css and "--m-snackbar-inset-bottom" in m_body_miuix_css.group(1) and "safe-area-inset-bottom" in m_body_miuix_css.group(1), \
    "Miuix styles.css must define --m-snackbar-inset-bottom on body.theme-miuix (for body-teleported MiuixSnackbarHost)"
m_shell_css = re.search(r"\.pabl-miuix-shell\s*\{([^}]*)\}", miuix_css_txt)
assert m_shell_css and "--m-snackbar-inset-bottom" not in m_shell_css.group(1), \
    "--m-snackbar-inset-bottom must not be scoped inside .pabl-miuix-shell"
assert "pabl-miuix-no-nav" in miuix_css_txt and "pabl-miuix-no-nav" in app_vue_txt and "--pabl-bottom-nav-height" in app_vue_txt, \
    "Miuix WebUI must sync snackbar bottom inset with bottom NavBar height and no-nav state"

# Console width-clamping regression checks (prevent plugin modal / plugin list / tables from widening viewport)
m_console_body_css = re.search(r"body\.theme-console\s*\{([^}]*)\}", html)
assert m_console_body_css and "max-width: 100%" in m_console_body_css.group(1) and "overflow-x: clip" in m_console_body_css.group(1), \
    "body.theme-console must clamp width and clip horizontal overflow"
m_console_root_css = re.search(r"body\.theme-console\s+#console_root\s*\{([^}]*)\}", html)
assert m_console_root_css and "max-width: 100%" in m_console_root_css.group(1) and "overflow-x: clip" in m_console_root_css.group(1), \
    "#console_root must clamp width and clip horizontal overflow"
m_console_select_css = re.search(r"body\.theme-console\s+select\s*\{([^}]*)\}", html)
assert m_console_select_css and "max-width: 100%" in m_console_select_css.group(1) and "box-sizing: border-box" in m_console_select_css.group(1), \
    "Console <select> elements must clamp max-width: 100% with border-box sizing"
m_console_table_css = re.search(r"body\.theme-console\s+table\s*\{([^}]*)\}", html)
assert m_console_table_css and "table-layout: fixed" in m_console_table_css.group(1) and "max-width: 100%" in m_console_table_css.group(1), \
    "Console tables (including VBHash) must use table-layout: fixed and max-width: 100%"
assert "body.theme-console #cfg_pinned_tbl th { width: auto; }" in html, \
    "#cfg_pinned_tbl must override the 2-column th width: 34% rule"
m_modal_box_css = re.search(r"body\.theme-console\s+\.modal-box\s*\{([^}]*)\}", html)
m_plugin_modal_box_css = re.search(r"body\.theme-console\s+\.plugin-modal-box\s*\{([^}]*)\}", html)
assert m_modal_box_css and m_plugin_modal_box_css and m_modal_box_css.start() < m_plugin_modal_box_css.start(), \
    ".plugin-modal-box must appear after .modal-box so its dimensions are not overwritten"
assert "min-width: 0" in m_modal_box_css.group(1) and "overflow: hidden" in m_modal_box_css.group(1), \
    ".modal-box must clamp min-width: 0 and overflow: hidden"
m_plugin_iframe_css = re.search(r"body\.theme-console\s+\.plugin-iframe\s*\{([^}]*)\}", html)
assert m_plugin_iframe_css and "box-sizing: border-box" in m_plugin_iframe_css.group(1) and "max-width: 100%" in m_plugin_iframe_css.group(1), \
    ".plugin-iframe must use box-sizing: border-box and max-width: 100%"
for console_clamp_tok in (
    "body.theme-console .plugin-card {",
    "body.theme-console .plugin-field select {",
    "body.theme-console #plugin_modal_form_wrap {",
    "body.theme-console #plugin_modal_web_wrap {",
    "function syncConsoleModalBodyLock(",
    "function resetConsoleHorizontalScroll(",
    'name="viewport" content="width=device-width,initial-scale=1"',
):
    assert console_clamp_tok in html, f"Missing Console width-clamp token '{console_clamp_tok}' in index.html"
m_close_pm = re.search(r"function\s+closePluginModal\s*\([^)]*\)\s*\{([^}]*)\}", html)
assert m_close_pm and 'plugin_modal_fields' in m_close_pm.group(1), \
    "closePluginModal() must clear #plugin_modal_fields on close"

forbidden_locale_terms = (
    "misc+0x1000",
    "misc+0x2000",
    "0x7FF000",
    "RO shadow",
    "只读影子",
    "pinned_partitions",
    "ksud_patch_ota",
    "boot-restore",
    "SAF",
)
for lang, bundle in (("en", en), ("zh-CN", zh)):
    for key, val in bundle.items():
        for term in forbidden_locale_terms:
            assert term not in val, f"Technical detail '{term}' leaked in {lang}[{key}]: {val}"

    # End-to-end pabld flash-pabl device identity enforcement tests (no bypass flag)
    import gzip as _gzip
    import struct as _struct

    def _build_pabl_v4(fill_byte: int, cmdline: str) -> bytes:
        raw = bytearray((i * 131 + fill_byte) & 0xFF for i in range(4096))
        raw[0x38:0x3C] = b"ARMd"
        raw[0x98:0x9C] = b"_FVH"
        gz = _gzip.compress(bytes(raw), compresslevel=6)
        hdr = bytearray(4096)
        hdr[0:8] = b"ANDROID!"
        _struct.pack_into("<I", hdr, 8, len(gz))
        _struct.pack_into("<I", hdr, 12, 0)
        _struct.pack_into("<I", hdr, 20, 1584)
        _struct.pack_into("<I", hdr, 40, 4)
        if cmdline:
            cb = cmdline.encode("ascii")
            hdr[44 : 44 + len(cb)] = cb
        _struct.pack_into("<I", hdr, 1580, 0)
        pad = (4096 - (len(gz) % 4096)) % 4096
        return bytes(hdr) + gz + (b"\x00" * pad)

    fp_dir = os.path.join(td, "flash_pabl_e2e")
    mock_bin = os.path.join(fp_dir, "mock_bin")
    pinned_dir = os.path.join(fp_dir, "pinned")
    os.makedirs(mock_bin, exist_ok=True)
    os.makedirs(pinned_dir, exist_ok=True)

    mock_getprop = os.path.join(mock_bin, "getprop")
    with open(mock_getprop, "w", encoding="utf-8") as mf:
        mf.write(
            "#!/bin/sh\n"
            "case \"$1\" in\n"
            "  ro.product.vendor.device) echo \"${MOCK_VENDOR_DEV:-}\" ;;\n"
            "  ro.product.device) echo \"${MOCK_PROP_DEV:-}\" ;;\n"
            "  ro.product.model) echo \"${MOCK_PROP_MODEL:-}\" ;;\n"
            "  ro.boot.slot_suffix) echo \"${MOCK_SLOT_SUFFIX:-}\" ;;\n"
            "  *) echo \"\" ;;\n"
            "esac\n"
        )
    os.chmod(mock_getprop, 0o755)

    slot_a_path = os.path.join(fp_dir, "boot_a.img")
    legacy_front = _build_pabl_v4(0x11, "")
    with open(slot_a_path, "wb") as sf:
        sf.write(legacy_front)
        sf.truncate(9 * 1024 * 1024)

    img_tb522 = os.path.join(fp_dir, "tb522.img")
    img_dada = os.path.join(fp_dir, "dada.img")
    img_untagged = os.path.join(fp_dir, "untagged.img")
    tb522_bytes = _build_pabl_v4(0x22, "pabl_fb.device=sm8750/lenovo-tb522 pabl_fb.aliases=mojito,TB522FU,lenovo-tb522")
    dada_bytes = _build_pabl_v4(0x33, "pabl_fb.device=sm8750/xiaomi-dada pabl_fb.aliases=dada,24129PN74C,Xiaomi%2015")
    with open(img_tb522, "wb") as f:
        f.write(tb522_bytes)
    with open(img_dada, "wb") as f:
        f.write(dada_bytes)
    with open(img_untagged, "wb") as f:
        f.write(_build_pabl_v4(0x44, ""))

    fp_env = os.environ.copy()
    fp_env["PATH"] = mock_bin + ":" + fp_env.get("PATH", "")
    fp_env["PABL_ACTIVE_SLOT"] = "a"
    fp_env["MOCK_VENDOR_DEV"] = "mojito"
    fp_env["MOCK_PROP_DEV"] = "mojito"
    fp_env["MOCK_PROP_MODEL"] = "TB522FU"

    # Reject untagged legacy image
    r_untagged = subprocess.run(
        [pabld_host, "flash-pabl", img_untagged, "--slot", "a", "--boot-a", slot_a_path, "--pinned-dir", pinned_dir],
        env=fp_env, capture_output=True, text=True,
    )
    assert r_untagged.returncode != 0 and "pabl_fb.device=" in (r_untagged.stderr + r_untagged.stdout), (
        f"Expected untagged image rejection, got rc={r_untagged.returncode} err={r_untagged.stderr!r}"
    )

    # Reject wrong-device image before modifying slot
    r_wrong = subprocess.run(
        [pabld_host, "flash-pabl", img_dada, "--slot", "a", "--boot-a", slot_a_path, "--pinned-dir", pinned_dir],
        env=fp_env, capture_output=True, text=True,
    )
    assert r_wrong.returncode != 0 and "device mismatch" in (r_wrong.stderr + r_wrong.stdout), (
        f"Expected device mismatch rejection, got rc={r_wrong.returncode} err={r_wrong.stderr!r}"
    )
    with open(slot_a_path, "rb") as sf:
        assert sf.read(len(legacy_front)) == legacy_front, "Slot modified despite device mismatch!"

    # Accept matching device image upgrading legacy untagged slot
    r_ok = subprocess.run(
        [pabld_host, "flash-pabl", img_tb522, "--slot", "a", "--boot-a", slot_a_path, "--pinned-dir", pinned_dir],
        env=fp_env, capture_output=True, text=True,
    )
    assert r_ok.returncode == 0, f"Expected matching flash-pabl success, got rc={r_ok.returncode} err={r_ok.stderr!r}"
    with open(slot_a_path, "rb") as sf:
        assert sf.read(len(tb522_bytes)) == tb522_bytes, "Matched PABL-FB bytes not written to slot!"

    # Once slot carries pabl_fb.device=sm8750/lenovo-tb522, even spoofed getprop for dada must be rejected
    spoof_env = fp_env.copy()
    spoof_env["MOCK_VENDOR_DEV"] = "dada"
    spoof_env["MOCK_PROP_DEV"] = "dada"
    spoof_env["MOCK_PROP_MODEL"] = "Xiaomi 15"
    r_spoof = subprocess.run(
        [pabld_host, "flash-pabl", img_dada, "--slot", "a", "--boot-a", slot_a_path, "--pinned-dir", pinned_dir],
        env=spoof_env, capture_output=True, text=True,
    )
    assert r_spoof.returncode != 0 and "installed slot" in (r_spoof.stderr + r_spoof.stdout), (
        f"Expected installed-slot mismatch rejection, got rc={r_spoof.returncode} err={r_spoof.stderr!r}"
    )

    # End-to-end check-pabl exit codes: 0=active installed, 2=inactive only, 3=neither slot installed
    stock_boot_path = os.path.join(fp_dir, "stock_boot.img")
    with open(stock_boot_path, "wb") as sf:
        sf.write(b"ANDROID!" + (b"\x00" * (9 * 1024 * 1024 - 8)))
    cp_a_ok = subprocess.run(
        [pabld_host, "check-pabl", "--boot-a", slot_a_path, "--boot-b", stock_boot_path],
        env={**fp_env, "MOCK_SLOT_SUFFIX": "_a"}, capture_output=True, text=True,
    )
    assert cp_a_ok.returncode == 0 and "INSTALLED slot=_a" in cp_a_ok.stdout, (cp_a_ok.returncode, cp_a_ok.stdout)
    cp_b_inactive = subprocess.run(
        [pabld_host, "check-pabl", "--boot-a", slot_a_path, "--boot-b", stock_boot_path],
        env={**fp_env, "MOCK_SLOT_SUFFIX": "_b"}, capture_output=True, text=True,
    )
    assert cp_b_inactive.returncode == 2 and "NOT_INSTALLED_ACTIVE slot=_b" in cp_b_inactive.stdout, (cp_b_inactive.returncode, cp_b_inactive.stdout)
    cp_none = subprocess.run(
        [pabld_host, "check-pabl", "--boot-a", stock_boot_path, "--boot-b", stock_boot_path],
        env={**fp_env, "MOCK_SLOT_SUFFIX": "_a"}, capture_output=True, text=True,
    )
    assert cp_none.returncode == 3 and "NOT_INSTALLED slot=_a" in cp_none.stdout, (cp_none.returncode, cp_none.stdout)
    cp_any_ok = subprocess.run(
        [pabld_host, "check-pabl", "--slot", "any", "--boot-a", slot_a_path, "--boot-b", stock_boot_path],
        env={**fp_env, "MOCK_SLOT_SUFFIX": "_b"}, capture_output=True, text=True,
    )
    assert cp_any_ok.returncode == 0, (cp_any_ok.returncode, cp_any_ok.stdout)

# End-to-end core i18n parity, locale priority, PABL_LOCALE plugin passthrough, and POSIX sh helper tests
core_i18n_path = os.path.join(script_dir, "i18n", "messages.json")
with open(core_i18n_path, encoding="utf-8") as cf:
    core_i18n = json.load(cf)["messages"]
shell_defined = {k for k, v in core_i18n.items() if v["target"] == "shell"}
c_defined = {
    "PABL_I18N_" + re.sub(r"[^A-Za-z0-9]+", "_", k).upper()
    for k, v in core_i18n.items() if v["target"] == "c"
}
shell_used = set(re.findall(r'\bpabl_t\s+([a-z0-9_.]+)', cust_txt + "\n" + hot_txt))
assert shell_used == shell_defined, (
    f"Shell i18n mismatch: missing={shell_used - shell_defined} unused={shell_defined - shell_used}"
)
c_used = set()
for cfn in glob.glob(os.path.join(script_dir, "src", "*.c")):
    if os.path.basename(cfn).startswith("test_"):
        continue
    ctxt = open(cfn, encoding="utf-8").read()
    c_used |= set(re.findall(r'\bPABL_I18N_[A-Z0-9_]+\b', ctxt))
c_used.discard("PABL_I18N_COUNT")
assert c_used == c_defined, (
    f"C i18n mismatch: missing={c_used - c_defined} unused={c_defined - c_used}"
)

# POSIX sh syntax validation for generated i18n.sh, customize.sh, hotinstall.sh, and built-in plugin hooks
for sh_f in ("i18n.sh", "customize.sh", "hotinstall.sh",
             "plugins/ksud_init_boot/hook.sh", "plugins/arb_guard/hook.sh"):
    subprocess.run(["sh", "-n", os.path.join(stage_dir, sh_f)], check=True, capture_output=True, text=True)

# End-to-end built-in arb_guard plugin verification (boot_completed + ota_pre_migrate block/notify/bypass/degrade)
with tempfile.TemporaryDirectory() as arb_td:
    import struct as _st
    arb_data = os.path.join(arb_td, "data")
    arb_run = os.path.join(arb_td, "run")
    arb_parts = os.path.join(arb_td, "byname")
    arb_stock_a = os.path.join(arb_data, "stock", "slot_a")
    os.makedirs(arb_parts, exist_ok=True)
    os.makedirs(arb_stock_a, exist_ok=True)
    os.makedirs(arb_run, exist_ok=True)

    def _make_mbn_elf(path, sw_id, oem_arb, mbn_ver=7, elf64=True):
        buf = bytearray(0x4000)
        buf[0:4] = b"\x7fELF"
        buf[4] = 2 if elf64 else 1
        buf[5] = 1
        buf[6] = 1
        _st.pack_into("<H", buf, 18, 183 if elf64 else 40)
        if elf64:
            _st.pack_into("<Q", buf, 0x20, 64)
            _st.pack_into("<HH", buf, 0x36, 56, 1)
            _st.pack_into("<IIQQQQ", buf, 64, 0, 0x02000000, 0x1000, 0, 0, 0x1000)
        else:
            _st.pack_into("<I", buf, 0x1C, 52)
            _st.pack_into("<HH", buf, 0x2A, 32, 1)
            _st.pack_into("<IIIIIIII", buf, 52, 0, 0x1000, 0, 0, 0x1000, 0x1000, 0x02000000, 0x1000)
        _st.pack_into("<10I", buf, 0x1000, 0, mbn_ver, 24, 0, 224, 144, 0, 0, 104, 512)
        _st.pack_into("<6I", buf, 0x1000 + 40, 0, 0, sw_id, 0, 3, 0)
        _st.pack_into("<3I", buf, 0x1000 + 40 + 24, 3, 0, oem_arb)
        with open(path, "wb") as f:
            f.write(buf)

    _make_mbn_elf(os.path.join(arb_parts, "xbl_config_a"), 37, 0)
    _make_mbn_elf(os.path.join(arb_parts, "xbl_config_b"), 37, 0)
    _make_mbn_elf(os.path.join(arb_parts, "abl_a"), 28, 0, elf64=False)
    _make_mbn_elf(os.path.join(arb_parts, "abl_b"), 28, 1, elf64=False)
    _make_mbn_elf(os.path.join(arb_stock_a, "abl.img"), 28, 1, elf64=False)

    arb_mod = os.path.join(arb_td, "mod")
    arb_mod_plug = os.path.join(arb_mod, "plugins", "arb_guard")
    os.makedirs(os.path.dirname(arb_mod_plug), exist_ok=True)
    shutil.copytree(os.path.join(stage_dir, "plugins", "arb_guard"), arb_mod_plug)
    os.chmod(arb_mod, 0o755)
    os.chmod(os.path.join(arb_mod, "plugins"), 0o755)
    os.chmod(arb_mod_plug, 0o755)
    os.chmod(os.path.join(arb_mod_plug, "plugin.conf"), 0o644)
    os.chmod(os.path.join(arb_mod_plug, "settings.schema.json"), 0o644)
    os.chmod(os.path.join(arb_mod_plug, "hook.sh"), 0o755)

    arb_nlog = os.path.join(arb_td, "arb_notify.log")
    arb_ncmd = os.path.join(arb_td, "arb_ncmd.sh")
    with open(arb_ncmd, "w", encoding="utf-8") as nf:
        nf.write(f"#!/bin/sh\nfor a in \"$@\"; do printf '%s|' \"$a\"; done >> \"{arb_nlog}\"\nprintf '\\n' >> \"{arb_nlog}\"\n")
    os.chmod(arb_ncmd, 0o755)

    arb_env = {
        **os.environ,
        "PABL_MOD_DIR": arb_mod,
        "PABL_DATA_DIR": arb_data,
        "PABL_RUN_DIR": arb_run,
        "PABL_HOST_TEST": "1",
        "PABL_NOTIFY_CMD": arb_ncmd,
        "PABL_TEST_ARB_PART_DIR": arb_parts,
        "PABL_TEST_ARB_STOCK_DIR": os.path.join(arb_data, "stock"),
    }

    plist = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=arb_env, capture_output=True, text=True, check=True
    ).stdout)}
    assert "arb_guard" in plist, plist.keys()
    ag = plist["arb_guard"]
    assert ag["enabled"] is True and ag["valid"] is True and ag["priority"] == 50, ag
    assert ag["has_schema"] is True and ag["failure_policy"] == "fail_closed" and ag["allow_degrade"] is True, ag

    # 1. boot_completed baseline scan
    subprocess.run([pabld_host, "plugins", "trigger", "boot_completed", "--plugin", "arb_guard", "--slot", "a"],
                   env=arb_env, capture_output=True, text=True, check=True)
    ag_after_boot = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=arb_env, capture_output=True, text=True, check=True
    ).stdout)}["arb_guard"]
    assert ag_after_boot["state"]["status"] == "OK", ag_after_boot
    assert "parsed=2/2, max_arb=1" in ag_after_boot["state"]["message"], ag_after_boot
    assert ag_after_boot["state"]["meta"]["baseline_max_arb"] == "1", ag_after_boot

    # 2. ota_pre_migrate with matching ARB (abl_b=1 matches stock/slot_a/abl=1) -> PASS, no alert
    r_ok = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_migrate", "--plugin", "arb_guard", "--slot", "a", "--target-slot", "b"],
                          env=arb_env, capture_output=True, text=True)
    assert r_ok.returncode == 0, (r_ok.returncode, r_ok.stdout, r_ok.stderr)
    assert not os.path.exists(arb_nlog), "unexpected notification when ARB unchanged"

    # 3. ota_pre_migrate when xbl_config_b bumps 0 -> 1 -> ABORT + urgent BigTextStyle notification (zh-CN)
    _make_mbn_elf(os.path.join(arb_parts, "xbl_config_b"), 37, 1)
    arb_zh_env = {**arb_env, "PABL_TEST_SYS_LOCALE": "zh-CN"}
    r_blk = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_migrate", "--plugin", "arb_guard", "--slot", "a", "--target-slot", "b"],
                           env=arb_zh_env, capture_output=True, text=True)
    assert r_blk.returncode != 0, (r_blk.returncode, r_blk.stdout, r_blk.stderr)
    ag_blk = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=arb_zh_env, capture_output=True, text=True, check=True
    ).stdout)}["arb_guard"]
    assert ag_blk["state"]["code"] == "ARB_INCREASE_DETECTED", ag_blk
    assert "xbl_config(oem:0->1)" in ag_blk["state"]["meta"]["increased_parts"], ag_blk
    n_lines = open(arb_nlog, encoding="utf-8").read().splitlines()
    assert len(n_lines) == 1 and "-S|bigtext|--bigtext|" in n_lines[0], n_lines
    assert "ARB 防回滚告警" in n_lines[0] and "xbl_config(oem:0->1)" in n_lines[0], n_lines

    # 4. ALLOW_ARB_INCREASE_ONCE=1 allows once, alerts user, and auto-resets to 0
    subprocess.run([pabld_host, "plugins", "config-set", "arb_guard", "--set", "ALLOW_ARB_INCREASE_ONCE=1", "--no-reload"],
                   env=arb_env, capture_output=True, text=True, check=True)
    r_once = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_migrate", "--plugin", "arb_guard", "--slot", "a", "--target-slot", "b"],
                            env=arb_env, capture_output=True, text=True)
    assert r_once.returncode == 0, (r_once.returncode, r_once.stdout, r_once.stderr)
    cfg_after_once = json.loads(subprocess.run(
        [pabld_host, "plugins", "config-get", "arb_guard", "--json"], env=arb_env, capture_output=True, text=True, check=True
    ).stdout)["values"]
    assert cfg_after_once.get("ALLOW_ARB_INCREASE_ONCE") == "0", cfg_after_once

    # 5. Unparseable MBN v6 target degrades by default, blocks only if STRICT_ON_UNKNOWN=1
    _make_mbn_elf(os.path.join(arb_parts, "xbl_config_b"), 37, 9, mbn_ver=6)
    r_deg = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_migrate", "--plugin", "arb_guard", "--slot", "a", "--target-slot", "b"],
                           env=arb_env, capture_output=True, text=True)
    assert r_deg.returncode == 0, (r_deg.returncode, r_deg.stdout, r_deg.stderr)
    subprocess.run([pabld_host, "plugins", "config-set", "arb_guard", "--set", "STRICT_ON_UNKNOWN=1", "--no-reload"],
                   env=arb_env, capture_output=True, text=True, check=True)
    r_str = subprocess.run([pabld_host, "plugins", "trigger", "ota_pre_migrate", "--plugin", "arb_guard", "--slot", "a", "--target-slot", "b"],
                           env=arb_env, capture_output=True, text=True)
    assert r_str.returncode != 0, (r_str.returncode, r_str.stdout, r_str.stderr)

# Verify config-set --locale, locale CLI priority, localized default notify title, and PABL_LOCALE passthrough
with tempfile.TemporaryDirectory() as loc_td:
    loc_mod = os.path.join(loc_td, "mod")
    loc_data = os.path.join(loc_td, "data")
    loc_run = os.path.join(loc_td, "run")
    os.makedirs(loc_mod, exist_ok=True)
    os.makedirs(loc_data, exist_ok=True)
    os.makedirs(loc_run, exist_ok=True)
    loc_cfg_path = os.path.join(loc_data, "config.conf")
    loc_env = {
        **os.environ,
        "PABL_MOD_DIR": loc_mod,
        "PABL_DATA_DIR": loc_data,
        "PABL_RUN_DIR": loc_run,
        "PABL_HOST_TEST": "1",
    }
    loc_env.pop("PABL_TEST_SYS_LOCALE", None)

    # Default -> en-US
    r_def_loc = subprocess.run([pabld_host, "locale"], env=loc_env, capture_output=True, text=True, check=True).stdout.strip()
    assert r_def_loc == "en-US", r_def_loc
    # System fallback -> ja-JP (preserved raw BCP-47)
    ja_env = {**loc_env, "PABL_TEST_SYS_LOCALE": "ja_jp"}
    r_ja_loc = subprocess.run([pabld_host, "locale"], env=ja_env, capture_output=True, text=True, check=True).stdout.strip()
    assert r_ja_loc == "ja-JP", r_ja_loc
    # Explicit config.conf overrides system locale
    subprocess.run([pabld_host, "config-set", "--config-file", loc_cfg_path, "--locale", "zh_cn"],
                   env=ja_env, capture_output=True, text=True, check=True)
    r_zh_loc = subprocess.run([pabld_host, "locale"], env=ja_env, capture_output=True, text=True, check=True).stdout.strip()
    assert r_zh_loc == "zh-CN", r_zh_loc
    cg_loc = json.loads(subprocess.run([pabld_host, "config-get", "--json", "--config-file", loc_cfg_path],
                                       env=ja_env, capture_output=True, text=True, check=True).stdout)
    assert cg_loc["locale"] == "zh-CN" and cg_loc["effective_locale"] == "zh-CN", cg_loc

    # Default notify title follows config locale (zh-CN vs en-US)
    loc_nlog = os.path.join(loc_td, "n.log")
    loc_ncmd = os.path.join(loc_td, "ncmd.sh")
    with open(loc_ncmd, "w", encoding="utf-8") as nf:
        nf.write(f"#!/bin/sh\nfor a in \"$@\"; do printf '%s|' \"$a\"; done >> \"{loc_nlog}\"\nprintf '\\n' >> \"{loc_nlog}\"\n")
    os.chmod(loc_ncmd, 0o755)
    subprocess.run([pabld_host, "notify", "--cmd", loc_ncmd, "--force", "hello"], env=ja_env, check=True, capture_output=True, text=True)
    subprocess.run([pabld_host, "config-set", "--config-file", loc_cfg_path, "--locale", "auto"], env=ja_env, check=True, capture_output=True, text=True)
    subprocess.run([pabld_host, "notify", "--cmd", loc_ncmd, "--force", "hello"], env=ja_env, check=True, capture_output=True, text=True)
    n_out_lines = open(loc_nlog, encoding="utf-8").read().splitlines()
    assert "PABL-FB OTA 桥接" in n_out_lines[0], n_out_lines[0]
    assert "PABL-FB OTA Bridge" in n_out_lines[1], n_out_lines[1]

    # Plugin customize.sh & hook.sh receive raw BCP-47 PABL_LOCALE=ja-JP when config is auto & sys is ja_jp
    loc_zip = os.path.join(loc_td, "loc_probe.zip")
    with _zf.ZipFile(loc_zip, "w", _zf.ZIP_DEFLATED) as zf:
        zf.writestr("pabl-fb-ota-plugin.prop", "id=loc_probe\napi_version=1\nversion=1.0.0\n")
        zf.writestr("plugin.conf", "api_version=1\nevents=boot_completed\nentry=hook.sh\n")
        zf.writestr("customize.sh", "#!/system/bin/sh\necho \"CUST_LOCALE=$PABL_LOCALE\"\nexit 0\n")
        zf.writestr("hook.sh", "#!/system/bin/sh\n\"$PABL_BIN\" plugin-meta --key seen_locale --val \"$PABL_LOCALE\"\nexit 0\n")
    r_lp_inst = subprocess.run([pabld_host, "plugins", "install", loc_zip, "--no-reload"],
                               env=ja_env, capture_output=True, text=True, check=True)
    assert "CUST_LOCALE=ja-JP" in r_lp_inst.stdout, r_lp_inst.stdout
    subprocess.run([pabld_host, "plugins", "trigger", "boot_completed", "--plugin", "loc_probe", "--slot", "a"],
                   env=ja_env, capture_output=True, text=True, check=True)
    lp_list = {p["id"]: p for p in json.loads(subprocess.run(
        [pabld_host, "plugins", "list", "--json"], env=ja_env, capture_output=True, text=True, check=True
    ).stdout)}
    assert lp_list["loc_probe"]["state"]["meta"]["seen_locale"] == "ja-JP", lp_list["loc_probe"]

    # Generated POSIX i18n.sh interpolation (including injection-safety & zh-CN / ja-JP fallback)
    i18n_sh = os.path.join(stage_dir, "i18n.sh")
    sh_probe = subprocess.run(
        ["sh", "-c",
         f'. "{i18n_sh}"; '
         f'pabl_i18n_init "{pabld_host}" "{loc_cfg_path}"; '
         f'printf "LOC=%s|CORE=%s|MSG=%s\\n" "$PABL_LOCALE" "$PABL_CORE_LANG" '
         f'"$(pabl_t inst.hot_reason_arch "1" \'{{2}} %s $(id)\' "3")"'],
        env=ja_env, capture_output=True, text=True, check=True,
    ).stdout.strip()
    assert sh_probe == "LOC=ja-JP|CORE=en-US|MSG=archVer changed (running=1 installed={2} %s $(id) new=3)", sh_probe

    subprocess.run([pabld_host, "config-set", "--config-file", loc_cfg_path, "--locale", "zh-CN"],
                   env=ja_env, check=True, capture_output=True, text=True)
    sh_probe_zh = subprocess.run(
        ["sh", "-c",
         f'. "{i18n_sh}"; '
         f'pabl_i18n_init "{pabld_host}" "{loc_cfg_path}"; '
         f'printf "LOC=%s|CORE=%s|MSG=%s\\n" "$PABL_LOCALE" "$PABL_CORE_LANG" '
         f'"$(pabl_t inst.installing)"'],
        env=ja_env, capture_output=True, text=True, check=True,
    ).stdout.strip()
    assert sh_probe_zh == "LOC=zh-CN|CORE=zh-CN|MSG=- 正在安装 PABL-FB OTA 桥接模块", sh_probe_zh

print(f"test_config_policy & i18n_parity & core_i18n & webui_init & list_dir & fetch_url & hot_install & flash_pabl_device: ALL PASSED ({len(en)} webui keys, {len(core_i18n)} core keys)")
PY

echo "[6/6] Verifying ELF symbols & BTI and packaging ZIP..."
READELF_BIN="$(command -v llvm-readelf || echo "${NDK_BIN}/llvm-readelf")"
"$READELF_BIN" -n "$STAGE_DIR/bin/pabl_ue_shim" "$STAGE_DIR/lib64/libpabl_ue_hook.so" "$STAGE_DIR/bin/pabld" | grep -E "File:|BTI|PAC" || true
"$READELF_BIN" -Ws "$STAGE_DIR/lib64/libpabl_ue_hook.so" | grep "_ZN4aidl7android8hardware4boot13BpBootControl17setActiveBootSlotEi"
"$READELF_BIN" -Ws "$STAGE_DIR/lib64/libpabl_ue_hook.so" | grep "_ZN4aidl7android8hardware4boot13BpBootControl19setSlotAsUnbootableEi"
"$READELF_BIN" -Ws "$STAGE_DIR/lib64/libpabl_ue_hook.so" | grep "_ZN7android6binder20LazyServiceRegistrar11getInstanceEv"

if [[ -e "$STAGE_DIR/system" ]]; then
    echo "ERROR: $STAGE_DIR/system must not exist (zero-metamodule layout required)." >&2
    exit 1
fi

chmod 0755 "$STAGE_DIR/bin/pabld" "$STAGE_DIR/bin/pabl_ue_shim" \
    "$STAGE_DIR/hotinstall.sh" "$STAGE_DIR/post-fs-data.sh" "$STAGE_DIR/service.sh" \
    "$STAGE_DIR/customize.sh" "$STAGE_DIR/uninstall.sh"
chmod 0644 "$STAGE_DIR/lib64/libpabl_ue_hook.so" "$STAGE_DIR/module.prop" "$STAGE_DIR/sepolicy.rule" "$STAGE_DIR/i18n.sh"
for legal_file in LICENSE THIRD_PARTY_NOTICES.md; do
    if [[ -f "$STAGE_DIR/$legal_file" ]]; then
        chmod 0644 "$STAGE_DIR/$legal_file"
    fi
done
find "$STAGE_DIR/webroot" -type d -exec chmod 0755 {} +
find "$STAGE_DIR/webroot" -type f -exec chmod 0644 {} +
if [[ -d "$STAGE_DIR/plugins" ]]; then
    find "$STAGE_DIR/plugins" -type d -exec chmod 0755 {} +
    find "$STAGE_DIR/plugins" -type f -exec chmod 0644 {} +
    find "$STAGE_DIR/plugins" -type f -name '*.sh' -exec chmod 0755 {} +
fi

ZIP_PATH="$OUT_DIR/pabl_ota_bridge.zip"
rm -f "$ZIP_PATH"
(cd "$STAGE_DIR" && python3 -c "
import os, sys, zipfile
out = '$ZIP_PATH'
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as zf:
    for root, dirs, files in os.walk('.'):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(root, f)
            arc = os.path.relpath(p, '.').replace(os.sep, '/')
            zf.write(p, arc)
with zipfile.ZipFile(out, 'r') as zf:
    names = zf.namelist()
    bad = [n for n in names if n.startswith('system/')]
    if bad:
        print('ERROR: unexpected system/ entries in zip:', bad, file=sys.stderr)
        sys.exit(1)
    required = {
        'bin/pabld',
        'bin/pabl_ue_shim',
        'lib64/libpabl_ue_hook.so',
        'i18n.sh',
        'hotinstall.sh',
        'plugins/ksud_init_boot/plugin.conf',
        'plugins/ksud_init_boot/hook.sh',
        'plugins/arb_guard/plugin.conf',
        'plugins/arb_guard/hook.sh',
        'plugins/arb_guard/settings.schema.json',
        'webroot/index.html',
        'webroot/i18n.js',
        'webroot/locales/en.js',
        'webroot/locales/zh-CN.js',
        'webroot/miuix/miuix-ui.js',
        'webroot/miuix/miuix-ui.css',
        'LICENSE',
        'THIRD_PARTY_NOTICES.md',
    }
    if 'bin/pabl_otad' in names:
        print('ERROR: stale bin/pabl_otad entry found in zip', file=sys.stderr)
        sys.exit(1)
    missing = required - set(names)
    if missing:
        print('ERROR: missing required entries in zip:', sorted(missing), file=sys.stderr)
        sys.exit(1)
    prop_txt = zf.read('module.prop').decode('utf-8')
    import re as _re
    if not _re.search(r'^archVer=[1-9][0-9]*$', prop_txt, _re.M):
        print('ERROR: missing valid archVer in packaged module.prop', file=sys.stderr)
        sys.exit(1)
print('Created', out, os.path.getsize(out), 'bytes (verified zero system/ entries)')
")

COMMON_OUT="$REPO_ROOT/output/target/common"
mkdir -p "$COMMON_OUT"
cp -f "$ZIP_PATH" "$COMMON_OUT/pabl_ota_bridge.zip"
echo "Synced $COMMON_OUT/pabl_ota_bridge.zip"
