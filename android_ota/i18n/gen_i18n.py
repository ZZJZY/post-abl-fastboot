#!/usr/bin/env python3
"""Generate C header and POSIX sh locale tables from android_ota/i18n/messages.json."""

import argparse
import json
import os
import re
import sys

REQUIRED_LOCALES = ("en-US", "zh-CN")
PLACEHOLDER_RE = re.compile(r"\{([1-3])\}")
KEY_RE = re.compile(r"^[a-z0-9_]+(\.[a-z0-9_]+)+$")


def c_escape(text: str) -> str:
    out = []
    for ch in text:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        else:
            out.append(ch)
    return '"' + "".join(out) + '"'


def sh_single_quote(text: str) -> str:
    return "'" + text.replace("'", "'\\''") + "'"


def c_enum_name(key: str) -> str:
    return "PABL_I18N_" + re.sub(r"[^A-Za-z0-9]+", "_", key).upper()


def load_and_validate(json_path: str) -> dict:
    with open(json_path, "r", encoding="utf-8") as f:
        data = json.load(f)

    if data.get("schema_version") != 1:
        raise ValueError(f"Unsupported schema_version: {data.get('schema_version')!r}")
    if data.get("default_locale") != "en-US":
        raise ValueError(f"default_locale must be 'en-US', got {data.get('default_locale')!r}")

    locales = data.get("locales")
    if list(locales or []) != list(REQUIRED_LOCALES):
        raise ValueError(f"locales must be {list(REQUIRED_LOCALES)}, got {locales!r}")

    messages = data.get("messages")
    if not isinstance(messages, dict) or not messages:
        raise ValueError("messages must be a non-empty object")

    c_seen = set()
    for key, entry in messages.items():
        if not KEY_RE.match(key):
            raise ValueError(f"Invalid message key '{key}'")
        if not isinstance(entry, dict):
            raise ValueError(f"Entry '{key}' must be an object")
        target = entry.get("target")
        if target not in ("c", "shell"):
            raise ValueError(f"Entry '{key}' has invalid target {target!r}")
        if target == "c":
            ename = c_enum_name(key)
            if ename in c_seen:
                raise ValueError(f"Duplicate C enum name '{ename}' for key '{key}'")
            c_seen.add(ename)

        placeholders = {}
        for loc in REQUIRED_LOCALES:
            val = entry.get(loc)
            if not isinstance(val, str) or not val:
                raise ValueError(f"Entry '{key}' missing non-empty text for locale '{loc}'")
            if "\n" in val or "\r" in val:
                raise ValueError(f"Entry '{key}'[{loc}] must be single-line")
            if target == "c" and PLACEHOLDER_RE.search(val):
                raise ValueError(f"C entry '{key}'[{loc}] must not contain shell placeholders")
            placeholders[loc] = set(PLACEHOLDER_RE.findall(val))

        if placeholders["en-US"] != placeholders["zh-CN"]:
            raise ValueError(
                f"Placeholder mismatch in '{key}': "
                f"en-US={sorted(placeholders['en-US'])} vs zh-CN={sorted(placeholders['zh-CN'])}"
            )

    return data


def render_c_header(data: dict) -> str:
    c_entries = [
        (key, entry)
        for key, entry in data["messages"].items()
        if entry["target"] == "c"
    ]
    lines = [
        "/* AUTO-GENERATED from android_ota/i18n/messages.json — DO NOT EDIT. */",
        "#ifndef PABL_I18N_GEN_H",
        "#define PABL_I18N_GEN_H",
        "",
        "typedef enum {",
        "    PABL_CORE_LANG_EN_US = 0,",
        "    PABL_CORE_LANG_ZH_CN = 1,",
        "    PABL_CORE_LANG_COUNT = 2",
        "} pabl_core_lang_t;",
        "",
        "typedef enum {",
    ]
    for idx, (key, _) in enumerate(c_entries):
        lines.append(f"    {c_enum_name(key)} = {idx},")
    lines.extend([
        f"    PABL_I18N_COUNT = {len(c_entries)}",
        "} pabl_i18n_id_t;",
        "",
        "static inline const char *pabl_i18n_lookup(pabl_core_lang_t lang, pabl_i18n_id_t id)",
        "{",
        "    static const char *const k_table[PABL_I18N_COUNT][PABL_CORE_LANG_COUNT] = {",
    ])
    for key, entry in c_entries:
        en_s = c_escape(entry["en-US"])
        zh_s = c_escape(entry["zh-CN"])
        lines.append(f"        /* {key} */ {{ {en_s}, {zh_s} }},")
    lines.extend([
        "    };",
        "    if ((unsigned int)id >= (unsigned int)PABL_I18N_COUNT) {",
        '        return "";',
        "    }",
        "    unsigned int li = ((unsigned int)lang < (unsigned int)PABL_CORE_LANG_COUNT)",
        "                          ? (unsigned int)lang",
        "                          : (unsigned int)PABL_CORE_LANG_EN_US;",
        "    return k_table[(unsigned int)id][li];",
        "}",
        "",
        "#endif /* PABL_I18N_GEN_H */",
        "",
    ])
    return "\n".join(lines)


def render_sh_printf(tpl: str) -> str:
    parts = PLACEHOLDER_RE.split(tpl)
    fmt = []
    args = []
    for idx, piece in enumerate(parts):
        if idx % 2 == 0:
            if piece:
                fmt.append("%s")
                args.append(sh_single_quote(piece))
        else:
            arg_pos = int(piece) + 1  # $1 is key, $2 is {1}, $3 is {2}, $4 is {3}
            fmt.append("%s")
            args.append(f'"${{{arg_pos}:-}}"')
    if not fmt:
        return "printf ''"
    return "printf '" + "".join(fmt) + "' " + " ".join(args)


def render_shell_script(data: dict) -> str:
    sh_entries = [
        (key, entry)
        for key, entry in data["messages"].items()
        if entry["target"] == "shell"
    ]
    lines = [
        "#!/system/bin/sh",
        "# AUTO-GENERATED from android_ota/i18n/messages.json — DO NOT EDIT.",
        "# POSIX sh localization helper for customize.sh and hotinstall.sh.",
        "",
        'PABL_LOCALE="${PABL_LOCALE:-}"',
        'PABL_CORE_LANG="en-US"',
        "",
        "_pabl_i18n_read_cfg_locale() {",
        '    _pabl_i18n_cfg="$1"',
        '    [ -r "$_pabl_i18n_cfg" ] || return 1',
        "    _pabl_i18n_val=\"$(sed -n 's/^[[:space:]]*locale[[:space:]]*=[[:space:]]*//p' \"$_pabl_i18n_cfg\" 2>/dev/null | tail -n 1 | tr -d '\\r\\n ')\"",
        '    if [ -n "$_pabl_i18n_val" ]; then',
        "        printf '%s' \"$_pabl_i18n_val\"",
        "        return 0",
        "    fi",
        "    return 1",
        "}",
        "",
        "_pabl_i18n_normalize_basic() {",
        "    _pabl_i18n_raw=\"$(printf '%s' \"$1\" | tr '_' '-' | tr -d '\\r\\n ')\"",
        "    _pabl_i18n_low=\"$(printf '%s' \"$_pabl_i18n_raw\" | tr 'A-Z' 'a-z')\"",
        '    case "$_pabl_i18n_low" in',
        "        ''|auto) printf '' ;;",
        "        en) printf 'en-US' ;;",
        "        zh) printf 'zh-CN' ;;",
        "        *) printf '%s' \"$_pabl_i18n_raw\" ;;",
        "    esac",
        "}",
        "",
        "_pabl_i18n_map_core_lang() {",
        "    _pabl_i18n_low=\"$(printf '%s' \"$1\" | tr '_A-Z' '-a-z')\"",
        '    case "$_pabl_i18n_low" in',
        "        zh|zh-*) printf 'zh-CN' ;;",
        "        *) printf 'en-US' ;;",
        "    esac",
        "}",
        "",
        "pabl_i18n_init() {",
        '    _pabl_i18n_bin="$1"',
        '    _pabl_i18n_cfg="${2:-/data/adb/pabl_ota/config.conf}"',
        '    _pabl_i18n_loc=""',
        '    if [ -n "$_pabl_i18n_bin" ] && [ -x "$_pabl_i18n_bin" ]; then',
        '        if [ -n "${2:-}" ]; then',
        "            _pabl_i18n_loc=\"$(\"$_pabl_i18n_bin\" locale --config-file \"$_pabl_i18n_cfg\" 2>/dev/null | head -n 1 | tr -d '\\r\\n ')\"",
        "        else",
        "            _pabl_i18n_loc=\"$(\"$_pabl_i18n_bin\" locale 2>/dev/null | head -n 1 | tr -d '\\r\\n ')\"",
        "        fi",
        "    fi",
        '    if [ -z "$_pabl_i18n_loc" ]; then',
        '        _pabl_i18n_cfg_loc="$(_pabl_i18n_read_cfg_locale "$_pabl_i18n_cfg" 2>/dev/null || true)"',
        '        _pabl_i18n_loc="$(_pabl_i18n_normalize_basic "$_pabl_i18n_cfg_loc")"',
        "    fi",
        '    if [ -z "$_pabl_i18n_loc" ] && command -v getprop >/dev/null 2>&1; then',
        "        for _pabl_i18n_p in persist.sys.locale persist.sys.language ro.product.locale ro.product.locale.language; do",
        "            _pabl_i18n_pv=\"$(getprop \"$_pabl_i18n_p\" 2>/dev/null | head -n 1 | tr -d '\\r\\n ')\"",
        '            _pabl_i18n_loc="$(_pabl_i18n_normalize_basic "$_pabl_i18n_pv")"',
        '            if [ -n "$_pabl_i18n_loc" ]; then',
        "                break",
        "            fi",
        "        done",
        "    fi",
        '    if [ -z "$_pabl_i18n_loc" ]; then',
        '        _pabl_i18n_loc="en-US"',
        "    fi",
        '    PABL_LOCALE="$_pabl_i18n_loc"',
        '    PABL_CORE_LANG="$(_pabl_i18n_map_core_lang "$_pabl_i18n_loc")"',
        "    export PABL_LOCALE",
        "}",
        "",
        "pabl_t() {",
        '    _pabl_i18n_lang="$PABL_CORE_LANG"',
        '    case "$_pabl_i18n_lang" in',
        "        en-US|zh-CN) ;;",
        '        *) _pabl_i18n_lang="en-US" ;;',
        "    esac",
        '    case "$_pabl_i18n_lang:$1" in',
    ]
    for key, entry in sh_entries:
        for loc in REQUIRED_LOCALES:
            lines.append(f"        '{loc}:{key}') {render_sh_printf(entry[loc])} ;;")
    lines.extend([
        "        *) printf '%s' \"$1\" ;;",
        "    esac",
        "}",
        "",
    ])
    return "\n".join(lines)


def write_lf(path: str, content: str) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(content)


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate C and POSIX sh i18n assets")
    ap.add_argument("--input", required=True, help="Path to messages.json")
    ap.add_argument("--c-header", help="Output path for generated C header")
    ap.add_argument("--sh-out", help="Output path for generated POSIX sh helper")
    args = ap.parse_args()

    data = load_and_validate(args.input)
    if args.c_header:
        write_lf(args.c_header, render_c_header(data))
    if args.sh_out:
        write_lf(args.sh_out, render_shell_script(data))
    return 0


if __name__ == "__main__":
    sys.exit(main())
