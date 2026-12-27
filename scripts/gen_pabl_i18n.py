#!/usr/bin/env python3
"""
Generate PABL-FB i18n string tables and 36px 4-bit anti-aliased grayscale glyph
subsets (ASCII Regular/Bold + CJK subset) from pabl_i18n.json.
"""

from __future__ import annotations

import argparse
import ctypes
from dataclasses import dataclass
import json
import os
import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

KEY_RE = re.compile(r"^STR_[A-Z0-9_]+$")
FMT_RE = re.compile(r"%(?:0?[0-9]*)?(?:l?[udxX]|a|s|c|r)")

DEFAULT_CJK_FONT_CANDIDATES = [
    "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
]

DEFAULT_ASCII_REG_CANDIDATES = [
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoMono-Regular.ttf",
]

DEFAULT_ASCII_BOLD_CANDIDATES = [
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansMono-Bold.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
]

EM_SIZE = 36
LINE_HEIGHT = 42
BASELINE_Y = 30
ASCII_START = 0x20
ASCII_END = 0x7E


@dataclass
class BakedGlyph:
    codepoint: int
    advance: int
    box_x: int
    box_y: int
    box_w: int
    box_h: int
    packed: bytes
    data_offset: int = 0


def display_cols(text: str) -> int:
    cols = 0
    for ch in text:
        if ch in ("\r", "\n"):
            continue
        cols += 1 if ord(ch) < 0x80 else 2
    return cols


def extract_fmt_specs(text: str) -> List[str]:
    stripped = text.replace("%%", "")
    return FMT_RE.findall(stripped)


def c_escape_utf8(text: str) -> str:
    raw = text.encode("utf-8")
    out: List[str] = []
    hex_chars = b"0123456789abcdefABCDEF"
    for idx, byte in enumerate(raw):
        if byte == 0x5C:
            out.append("\\\\")
        elif byte == 0x22:
            out.append('\\"')
        elif byte == 0x0A:
            out.append("\\n")
        elif byte == 0x0D:
            out.append("\\r")
        elif byte == 0x09:
            out.append("\\t")
        elif 0x20 <= byte <= 0x7E:
            out.append(chr(byte))
        else:
            out.append(f"\\x{byte:02x}")
            if (idx + 1) < len(raw) and raw[idx + 1] in hex_chars:
                out.append('" "')
    return '"' + "".join(out) + '"'


def find_font_from_candidates(
    explicit: Optional[str],
    env_var: str,
    defaults: List[str],
    label: str,
) -> Path:
    candidates: List[str] = []
    if explicit:
        candidates.append(explicit)
    env_font = os.environ.get(env_var, "").strip()
    if env_font:
        candidates.append(env_font)
    candidates.extend(defaults)

    for cand in candidates:
        p = Path(cand)
        if p.is_file():
            return p
    raise FileNotFoundError(
        f"No usable {label} font found. Set {env_var} or pass CLI flag. "
        f"Searched: {candidates}"
    )


def clamp_int8(val: int) -> int:
    return max(-128, min(127, val))


class FreeTypeAaRasterizer:
    """36px 4-bit grayscale anti-aliased rasterizer via libfreetype.so.6 (LP64 ABI)."""

    def __init__(
        self,
        ascii_reg_path: Path,
        ascii_bold_path: Path,
        cjk_path: Path,
    ) -> None:
        lib_names = ["libfreetype.so.6", "freetype.dll", "libfreetype-6.dll"]
        ft = None
        last_err = None
        for name in lib_names:
            try:
                ft = ctypes.CDLL(name)
                break
            except OSError as exc:
                last_err = exc
        if ft is None:
            raise RuntimeError(f"Failed to load FreeType library: {last_err}")

        if ctypes.sizeof(ctypes.c_void_p) != 8:
            raise RuntimeError("FreeTypeAaRasterizer requires 64-bit Python")

        self.ft = ft
        self.lib = ctypes.c_void_p()
        self.faces: List[ctypes.c_void_p] = []

        if ft.FT_Init_FreeType(ctypes.byref(self.lib)) != 0:
            raise RuntimeError("FT_Init_FreeType failed")

        try:
            self.ascii_reg_face = self._open_face(ascii_reg_path)
            self.ascii_bold_face = self._open_face(ascii_bold_path)
            self.cjk_face = self._open_face(cjk_path)
        except Exception:
            self.close()
            raise

    def _open_face(self, path: Path) -> ctypes.c_void_p:
        face = ctypes.c_void_p()
        err = self.ft.FT_New_Face(
            self.lib,
            os.fsencode(str(path)),
            0,
            ctypes.byref(face),
        )
        if err != 0:
            raise RuntimeError(f"FT_New_Face({path}) failed: {err}")
        self.faces.append(face)
        if self.ft.FT_Set_Pixel_Sizes(face, 0, EM_SIZE) != 0:
            raise RuntimeError(f"FT_Set_Pixel_Sizes({path}, {EM_SIZE}) failed")
        return face

    def close(self) -> None:
        for face in reversed(self.faces):
            if face:
                self.ft.FT_Done_Face(face)
        self.faces.clear()
        if self.lib:
            self.ft.FT_Done_FreeType(self.lib)
            self.lib = ctypes.c_void_p()

    def _rasterize_with_faces(
        self,
        codepoint: int,
        face_chain: List[ctypes.c_void_p],
        default_adv: int,
    ) -> BakedGlyph:
        chosen_face = None
        glyph_idx = 0
        for face in face_chain:
            idx = self.ft.FT_Get_Char_Index(face, ctypes.c_uint(codepoint))
            if idx != 0:
                chosen_face = face
                glyph_idx = idx
                break

        if chosen_face is None:
            if codepoint == 0x20:
                return BakedGlyph(codepoint, default_adv, 0, 0, 0, 0, b"")
            raise ValueError(
                f"Font chain missing glyph for U+{codepoint:04X} ({chr(codepoint)!r})"
            )

        err = self.ft.FT_Load_Glyph(chosen_face, ctypes.c_uint(glyph_idx), 0)
        if err != 0:
            raise RuntimeError(f"FT_Load_Glyph(U+{codepoint:04X}) failed: {err}")

        slot = ctypes.c_void_p.from_address(chosen_face.value + 152)
        if not slot.value:
            raise RuntimeError(f"Null FT_GlyphSlot for U+{codepoint:04X}")

        glyph = ctypes.c_void_p()
        err = self.ft.FT_Get_Glyph(slot, ctypes.byref(glyph))
        if err != 0 or not glyph.value:
            raise RuntimeError(f"FT_Get_Glyph(U+{codepoint:04X}) failed: {err}")

        try:
            err = self.ft.FT_Glyph_To_Bitmap(
                ctypes.byref(glyph),
                0,  # FT_RENDER_MODE_NORMAL (8-bit anti-aliased coverage)
                None,
                1,
            )
            if err != 0:
                raise RuntimeError(
                    f"FT_Glyph_To_Bitmap(U+{codepoint:04X}) failed: {err}"
                )

            adv_16_16 = ctypes.c_long.from_address(glyph.value + 24).value
            adv_px = int((adv_16_16 + 0x8000) >> 16)
            if adv_px <= 0:
                adv_px = default_adv
            adv_px = max(1, min(64, adv_px))

            left = ctypes.c_int.from_address(glyph.value + 40).value
            top = ctypes.c_int.from_address(glyph.value + 44).value
            rows = ctypes.c_uint.from_address(glyph.value + 48).value
            width = ctypes.c_uint.from_address(glyph.value + 52).value
            pitch = ctypes.c_int.from_address(glyph.value + 56).value
            buf_addr = ctypes.c_void_p.from_address(glyph.value + 64).value

            if rows == 0 or width == 0 or not buf_addr:
                return BakedGlyph(codepoint, adv_px, 0, 0, 0, 0, b"")

            abs_pitch = abs(pitch)
            raw = (ctypes.c_ubyte * (rows * abs_pitch)).from_address(buf_addr)

            nibbles: List[List[int]] = []
            for sy in range(rows):
                row_off = sy * pitch if pitch >= 0 else (rows - 1 - sy) * abs_pitch
                qrow = [
                    (int(raw[row_off + sx]) * 15 + 127) // 255
                    for sx in range(width)
                ]
                nibbles.append(qrow)

            # Trim transparent 0-alpha outer rows and columns
            y0 = 0
            while y0 < rows and all(v == 0 for v in nibbles[y0]):
                y0 += 1
            if y0 >= rows:
                return BakedGlyph(codepoint, adv_px, 0, 0, 0, 0, b"")

            y1 = rows
            while y1 > y0 and all(v == 0 for v in nibbles[y1 - 1]):
                y1 -= 1

            x0 = 0
            while x0 < width and all(nibbles[y][x0] == 0 for y in range(y0, y1)):
                x0 += 1
            x1 = width
            while x1 > x0 and all(nibbles[y][x1 - 1] == 0 for y in range(y0, y1)):
                x1 -= 1

            box_w = x1 - x0
            box_h = y1 - y0
            if box_w <= 0 or box_h <= 0 or box_w > 64 or box_h > 64:
                raise RuntimeError(
                    f"Unexpected glyph bounds U+{codepoint:04X}: {box_w}x{box_h}"
                )

            box_x = clamp_int8(left + x0)
            box_y = clamp_int8(BASELINE_Y - top + y0)

            row_bytes = (box_w + 1) // 2
            packed = bytearray(row_bytes * box_h)
            for dy in range(box_h):
                src_row = nibbles[y0 + dy]
                dst_off = dy * row_bytes
                for dx in range(0, box_w, 2):
                    hi = src_row[x0 + dx] & 0x0F
                    lo = (src_row[x0 + dx + 1] & 0x0F) if (dx + 1) < box_w else 0
                    packed[dst_off + (dx >> 1)] = (hi << 4) | lo

            return BakedGlyph(
                codepoint=codepoint,
                advance=adv_px,
                box_x=box_x,
                box_y=box_y,
                box_w=box_w,
                box_h=box_h,
                packed=bytes(packed),
            )
        finally:
            self.ft.FT_Done_Glyph(glyph)

    def rasterize_ascii_regular(self, codepoint: int) -> BakedGlyph:
        return self._rasterize_with_faces(
            codepoint,
            [self.ascii_reg_face, self.cjk_face],
            22,
        )

    def rasterize_ascii_bold(self, codepoint: int) -> BakedGlyph:
        return self._rasterize_with_faces(
            codepoint,
            [self.ascii_bold_face, self.ascii_reg_face, self.cjk_face],
            22,
        )

    def rasterize_cjk(self, codepoint: int) -> BakedGlyph:
        return self._rasterize_with_faces(
            codepoint,
            [self.cjk_face, self.ascii_reg_face],
            EM_SIZE,
        )


def pack_glyph_pool(glyph_lists: List[List[BakedGlyph]]) -> bytes:
    pool = bytearray([0x00])  # Offset 0 reserved for empty (0x0) glyphs
    dedup: Dict[bytes, int] = {b"": 0}

    for glist in glyph_lists:
        for g in glist:
            if not g.packed:
                g.data_offset = 0
                continue
            existing = dedup.get(g.packed)
            if existing is not None:
                g.data_offset = existing
            else:
                off = len(pool)
                pool.extend(g.packed)
                dedup[g.packed] = off
                g.data_offset = off
    return bytes(pool)


def validate_entries(data: Dict[str, dict]) -> Tuple[List[str], List[int]]:
    if not isinstance(data, dict) or not data:
        raise ValueError("pabl_i18n.json must be a non-empty JSON object")

    keys: List[str] = []
    codepoints = set()

    for key, entry in data.items():
        if not KEY_RE.match(key):
            raise ValueError(f"Invalid string key {key!r}: must match {KEY_RE.pattern}")
        if not isinstance(entry, dict):
            raise ValueError(f"{key}: entry must be an object")
        for lang in ("en", "zh"):
            if lang not in entry or not isinstance(entry[lang], str):
                raise ValueError(f"{key}: missing string field {lang!r}")
            utf8_len = len(entry[lang].encode("utf-8"))
            if utf8_len >= 480:
                raise ValueError(
                    f"{key}.{lang}: UTF-8 byte length {utf8_len} >= 480 (MAX_MSG_SIZE safety limit)"
                )

        en_specs = extract_fmt_specs(entry["en"])
        zh_specs = extract_fmt_specs(entry["zh"])
        if en_specs != zh_specs:
            raise ValueError(
                f"{key}: format specifier mismatch en={en_specs} vs zh={zh_specs}"
            )

        if "max_cols" in entry:
            max_cols = int(entry["max_cols"])
            for lang in ("en", "zh"):
                cols = display_cols(entry[lang])
                if cols > max_cols:
                    raise ValueError(
                        f"{key}.{lang}: display width {cols} cols exceeds max_cols={max_cols} ({entry[lang]!r})"
                    )

        for lang in ("en", "zh"):
            for ch in entry[lang]:
                cp = ord(ch)
                if cp >= 0x80:
                    codepoints.add(cp)

        keys.append(key)

    return keys, sorted(codepoints)


def render_ids_header(keys: List[str]) -> str:
    lines = [
        "/* Auto-generated by scripts/gen_pabl_i18n.py - DO NOT EDIT BY HAND */",
        "#ifndef __PABL_I18N_IDS_H__",
        "#define __PABL_I18N_IDS_H__",
        "",
        "typedef enum {",
    ]
    for idx, key in enumerate(keys):
        if idx == 0:
            lines.append(f"  {key} = 0,")
        else:
            lines.append(f"  {key},")
    lines.extend([
        "  PABL_STR_ID_MAX",
        "} PABL_STR_ID;",
        "",
        "#endif /* __PABL_I18N_IDS_H__ */",
        "",
    ])
    return "\n".join(lines)


def format_glyph_struct(g: BakedGlyph) -> str:
    return (
        f"  {{0x{g.codepoint:04X}U, {g.data_offset}U, {g.advance}U, "
        f"{g.box_x}, {g.box_y}, {g.box_w}U, {g.box_h}U, {{0U, 0U, 0U}}}},"
    )


def render_data_header(
    data: Dict[str, dict],
    keys: List[str],
    ascii_reg: List[BakedGlyph],
    ascii_bold: List[BakedGlyph],
    cjk_glyphs: List[BakedGlyph],
    alpha_pool: bytes,
    ascii_reg_name: str,
    ascii_bold_name: str,
    cjk_name: str,
) -> str:
    font_notice = [
        f"/* Upstream font attribution:",
        f" * - ASCII Regular/Bold: {ascii_reg_name}, {ascii_bold_name}",
        " *   Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. DejaVu changes are in public domain",
        " *   (or SIL Open Font License 1.1 if Noto Mono fallback was used; see THIRD_PARTY_NOTICES.md).",
        f" * - CJK / Non-ASCII: {cjk_name}",
        " *   Copyright (c) 2006-2010 Google Corp., Licensed under the Apache License, Version 2.0",
        " *   (see THIRD_PARTY_NOTICES.md).",
        " * Modified/derived: subsetted and rasterized to 36px 4-bit grayscale alpha bitmaps by scripts/gen_pabl_i18n.py.",
        " */",
    ]

    lines = [
        "/* Auto-generated by scripts/gen_pabl_i18n.py - DO NOT EDIT BY HAND */",
        (
            f"/* Fonts: {ascii_reg_name} + {ascii_bold_name} + {cjk_name} | "
            f"ASCII: {len(ascii_reg)} reg + {len(ascii_bold)} bold, "
            f"CJK: {len(cjk_glyphs)}, Pool: {len(alpha_pool)} bytes (4-bit AA) */"
        ),
        *font_notice,
        "#ifndef __PABL_I18N_DATA_H__",
        "#define __PABL_I18N_DATA_H__",
        "",
        "#include <Library/PablI18n.h>",
        "",
        "STATIC CONST CHAR8 * CONST mPablStringsEn[PABL_STR_ID_MAX] = {",
    ]
    for key in keys:
        lines.append(f"  [{key}] = {c_escape_utf8(data[key]['en'])},")
    lines.extend([
        "};",
        "",
        "STATIC CONST CHAR8 * CONST mPablStringsZh[PABL_STR_ID_MAX] = {",
    ])
    for key in keys:
        lines.append(f"  [{key}] = {c_escape_utf8(data[key]['zh'])},")

    lines.extend([
        "};",
        "",
        f"#define PABL_AA_ASCII_COUNT {len(ascii_reg)}U",
        f"#define PABL_AA_CJK_COUNT   {len(cjk_glyphs)}U",
        f"#define PABL_AA_POOL_BYTES  {len(alpha_pool)}U",
        "",
        f"STATIC CONST PABL_AA_GLYPH mPablAaAsciiRegular[{len(ascii_reg)}] = {{",
    ])
    for g in ascii_reg:
        lines.append(format_glyph_struct(g))

    lines.extend([
        "};",
        "",
        f"STATIC CONST PABL_AA_GLYPH mPablAaAsciiBold[{len(ascii_bold)}] = {{",
    ])
    for g in ascii_bold:
        lines.append(format_glyph_struct(g))

    lines.extend([
        "};",
        "",
        f"STATIC CONST PABL_AA_GLYPH mPablAaCjkGlyphs[{max(1, len(cjk_glyphs))}] = {{",
    ])
    if cjk_glyphs:
        for g in cjk_glyphs:
            lines.append(format_glyph_struct(g))
    else:
        lines.append("  {0U, 0U, 0U, 0, 0, 0U, 0U, {0U, 0U, 0U}},")

    lines.extend([
        "};",
        "",
        f"STATIC CONST UINT8 mPablAaGlyphAlphaPool[{len(alpha_pool)}] = {{",
    ])
    for off in range(0, len(alpha_pool), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in alpha_pool[off : off + 16])
        comma = "," if (off + 16) < len(alpha_pool) else ""
        lines.append(f"  {chunk}{comma}")

    lines.extend([
        "};",
        "",
        "#endif /* __PABL_I18N_DATA_H__ */",
        "",
    ])
    return "\n".join(lines)


def write_if_changed(path: Path, content: str) -> bool:
    encoded = content.encode("utf-8")
    if path.is_file() and path.read_bytes() == encoded:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(encoded)
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--ids-out", type=Path)
    parser.add_argument("--data-out", type=Path)
    parser.add_argument("--font", default=None, help="Explicit CJK font path")
    parser.add_argument("--ascii-font", default=None, help="Explicit ASCII regular font path")
    parser.add_argument("--ascii-bold-font", default=None, help="Explicit ASCII bold font path")
    parser.add_argument("--check", action="store_true", help="Validate JSON only")
    args = parser.parse_args()

    raw = json.loads(args.input.read_text(encoding="utf-8"))
    keys, cjk_codepoints = validate_entries(raw)

    if args.check:
        print(
            f"i18n check OK: {len(keys)} strings, {len(cjk_codepoints)} unique non-ASCII codepoints."
        )
        return 0

    if not args.ids_out or not args.data_out:
        parser.error("--ids-out and --data-out are required unless --check is set")

    cjk_path = find_font_from_candidates(
        args.font, "PABL_CJK_FONT", DEFAULT_CJK_FONT_CANDIDATES, "CJK"
    )
    ascii_reg_path = find_font_from_candidates(
        args.ascii_font, "PABL_ASCII_FONT", DEFAULT_ASCII_REG_CANDIDATES, "ASCII Regular"
    )
    ascii_bold_path = find_font_from_candidates(
        args.ascii_bold_font, "PABL_ASCII_BOLD_FONT", DEFAULT_ASCII_BOLD_CANDIDATES, "ASCII Bold"
    )

    rast = FreeTypeAaRasterizer(ascii_reg_path, ascii_bold_path, cjk_path)
    try:
        ascii_cps = list(range(ASCII_START, ASCII_END + 1))
        ascii_reg = [rast.rasterize_ascii_regular(cp) for cp in ascii_cps]
        ascii_bold = [rast.rasterize_ascii_bold(cp) for cp in ascii_cps]
        cjk_glyphs = [rast.rasterize_cjk(cp) for cp in cjk_codepoints]
    finally:
        rast.close()

    alpha_pool = pack_glyph_pool([ascii_reg, ascii_bold, cjk_glyphs])

    ids_text = render_ids_header(keys)
    data_text = render_data_header(
        raw,
        keys,
        ascii_reg,
        ascii_bold,
        cjk_glyphs,
        alpha_pool,
        ascii_reg_path.name,
        ascii_bold_path.name,
        cjk_path.name,
    )

    ids_changed = write_if_changed(args.ids_out, ids_text)
    data_changed = write_if_changed(args.data_out, data_text)

    print(
        f"PABL i18n generated: {len(keys)} strings, "
        f"{len(ascii_reg)}+{len(ascii_bold)} ASCII + {len(cjk_glyphs)} CJK 4-bit AA glyphs "
        f"({len(alpha_pool)} pool bytes, fonts={ascii_reg_path.name}/{cjk_path.name}, "
        f"ids={'updated' if ids_changed else 'unchanged'}, "
        f"data={'updated' if data_changed else 'unchanged'})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
