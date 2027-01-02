#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
"""One-click check for whether a Qualcomm stock ABL image retains NO_AVB support.

Extracts LinuxLoader.efi (PE32) from:
- a standalone abl.elf / abl.img / abl_a.img / abl_b.img (ELF/MBN with UEFI FV)
- an already unpacked LinuxLoader.efi PE32 image
- an unpacked ROM or 9008 readback directory
- a Fastboot ROM archive (.tgz / .tar.* / .zip) without unpacking super.img
- a local or remote HTTP(S) Android A/B OTA payload.bin / ota_full-*.zip

Necessary (but NOT sufficient) condition:
- Searches the unpacked LinuxLoader.efi PE32 binary for UTF-16LE strings
  L"vbmeta_a" or L"vbmeta".
- If NEITHER is found, the ABL does NOT support NO_AVB (GetAVBVersion / NO_AVB
  branch has been stripped or hardcoded to AVB2).
- If FOUND, it only satisfies the necessary prerequisite; it is NOT sufficient
  to guarantee NO_AVB works on-device (for example, OnePlus / OPPO / realme
  devices and Lenovo TB710FU still hit a VBData null-pointer dereference crash
  along the NO_AVB path, as noted in README.md).

Exit codes:
  0: Prerequisite met (L"vbmeta_a" or L"vbmeta" found; necessary but not sufficient)
  2: NO_AVB NOT supported (neither UTF-16LE L"vbmeta_a" nor L"vbmeta" found)
  1: Error (invalid input, missing abl, or LinuxLoader.efi not found)
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import extract_dxe  # noqa: E402
import firmware_archive  # noqa: E402
import payload_extract  # noqa: E402

ABL_CANDIDATES: tuple[str, ...] = (
    "abl.elf",
    "abl.img",
    "abl_a.img",
    "abl_b.img",
    "abl_a.elf",
    "abl_b.elf",
)

UTF16_VBMETA_A_NUL = "vbmeta_a".encode("utf-16le") + b"\x00\x00"
UTF16_VBMETA_NUL = "vbmeta".encode("utf-16le") + b"\x00\x00"
UTF16_VBMETA_A_RAW = "vbmeta_a".encode("utf-16le")
UTF16_VBMETA_RAW = "vbmeta".encode("utf-16le")

CAVEAT_TEXT = (
    "Necessary but NOT sufficient condition: finding UTF-16LE L\"vbmeta_a\" / L\"vbmeta\" "
    "does NOT guarantee NO_AVB works on hardware. OnePlus / OPPO / realme (full lineup) "
    "and Lenovo TB710FU still crash with a VBData null-pointer dereference on the NO_AVB "
    "path (see README.md)."
)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def load_abl_blob(
    source: str,
    *,
    proxy: str | None = None,
    no_proxy: bool = False,
    workers: int = payload_extract.DEFAULT_WORKERS,
) -> tuple[bytes, str]:
    """Load raw abl (or direct LinuxLoader.efi) bytes from file, dir, archive, or OTA URL."""
    if payload_extract.is_http_url(source):
        with payload_extract.open_byte_source(source, proxy=proxy, no_proxy=no_proxy) as src:
            reader = payload_extract.PayloadReader(src, workers=workers, show_progress=False)
            raw = extract_dxe.normalize_uefi_elf_bytes(reader.extract_partition_bytes("abl"))
            return raw, f"payload:abl ({source})"

    path = Path(source)
    if not path.exists():
        raise FileNotFoundError(f"Input path does not exist: {path}")

    if path.is_dir():
        search_dirs = [path / "images", path] if (path / "images").is_dir() else [path]
        for sdir in search_dirs:
            for name in ABL_CANDIDATES:
                cand = sdir / name
                if cand.is_file():
                    return extract_dxe.normalize_uefi_elf_bytes(cand.read_bytes()), str(cand)
        raise FileNotFoundError(
            f"No ABL image ({', '.join(ABL_CANDIDATES)}) found under {path}"
        )

    if payload_extract.is_local_payload_source(path):
        with payload_extract.open_byte_source(str(path)) as src:
            reader = payload_extract.PayloadReader(src, workers=workers, show_progress=False)
            raw = extract_dxe.normalize_uefi_elf_bytes(reader.extract_partition_bytes("abl"))
            return raw, f"payload:abl ({path})"

    if firmware_archive.is_archive_path(path):
        # Try fast early-exit for the most common names first on multi-GB ROMs
        if path.stat().st_size > extract_dxe.SMALL_ARCHIVE_THRESHOLD_BYTES:
            for fast_name in ("abl.elf", "abl.img"):
                try:
                    blobs = firmware_archive.load_firmware_blobs(path, required_files=(fast_name,))
                    return extract_dxe.normalize_uefi_elf_bytes(blobs[fast_name]), f"{path}:{fast_name}"
                except FileNotFoundError:
                    pass
        blobs = firmware_archive.load_firmware_blobs(
            path,
            required_files=(),
            optional_files=ABL_CANDIDATES,
        )
        for name in ABL_CANDIDATES:
            if name in blobs:
                return extract_dxe.normalize_uefi_elf_bytes(blobs[name]), f"{path}:{name}"
        raise FileNotFoundError(
            f"Archive {path} does not contain any of {', '.join(ABL_CANDIDATES)}"
        )

    raw = path.read_bytes()
    return extract_dxe.normalize_uefi_elf_bytes(raw), str(path)


def extract_linuxloader_pe(raw: bytes) -> tuple[bytes, dict]:
    """Extract LinuxLoader.efi PE32 bytes from an ABL ELF/FV image or direct PE32 file."""
    if len(raw) >= 0x40 and raw[:2] == b"MZ":
        e_lfanew = int.from_bytes(raw[0x3C:0x40], "little")
        if 0 < e_lfanew + 4 <= len(raw) and raw[e_lfanew : e_lfanew + 4] == b"PE\x00\x00":
            return raw, {"source_kind": "pe32", "ui": "LinuxLoader", "guid": ""}

    if b"_FVH" not in raw:
        raise ValueError("Input is neither a PE32 executable nor an ELF/FD containing a UEFI FV (_FVH).")

    entries = extract_dxe.parse_fvs(raw, "outer")
    candidates: list[tuple[int, dict, bytes]] = []
    for ent in entries:
        pe = next((sb for st, sb in ent["sections"] if st == 0x10), b"")
        if not pe:
            continue
        ui = ent.get("ui") or ""
        score = 0
        if ui.lower() == "linuxloader":
            score = 3
        elif "linuxloader" in ui.lower():
            score = 2
        elif ent.get("type") == 0x09:  # APPLICATION
            score = 1
        candidates.append((score, ent, pe))

    if not candidates:
        raise ValueError("No PE32 module found inside UEFI FV.")

    candidates.sort(key=lambda item: (item[0], len(item[2])), reverse=True)
    _score, best_ent, best_pe = candidates[0]
    return best_pe, {
        "source_kind": "fv",
        "ui": best_ent.get("ui") or "",
        "guid": best_ent.get("guid") or "",
        "where": best_ent.get("where") or "",
    }


def _find_all_offsets(buf: bytes, needle: bytes) -> list[int]:
    return [m.start() for m in re.finditer(re.escape(needle), buf)]


def inspect_linuxloader_noavb(pe: bytes) -> dict:
    """Inspect LinuxLoader PE32 for UTF-16LE L'vbmeta_a' / L'vbmeta' and supplementary hints."""
    u16_vbmeta_a_nul = _find_all_offsets(pe, UTF16_VBMETA_A_NUL)
    u16_vbmeta_nul = _find_all_offsets(pe, UTF16_VBMETA_NUL)
    u16_vbmeta_a_any = _find_all_offsets(pe, UTF16_VBMETA_A_RAW)
    u16_vbmeta_any = _find_all_offsets(pe, UTF16_VBMETA_RAW)

    has_u16_vbmeta_a = bool(u16_vbmeta_a_any)
    has_u16_vbmeta = bool(u16_vbmeta_nul or u16_vbmeta_any)
    prerequisite_met = has_u16_vbmeta_a or has_u16_vbmeta

    hints = {
        "LoadImageNoAuth": bool(_find_all_offsets(pe, b"LoadImageNoAuth")),
        "NoAVBLoadReqImage": bool(_find_all_offsets(pe, b"NoAVBLoadReqImage")),
        "LoadImageAndAuthVB1": bool(_find_all_offsets(pe, b"LoadImageAndAuthVB1")),
        "LoadImageAndAuthVB2": bool(_find_all_offsets(pe, b"LoadImageAndAuthVB2")),
        "AVB_version_fmt": bool(_find_all_offsets(pe, b"AVB version %d")),
        "Sending_Milestone_Call": bool(_find_all_offsets(pe, b"Sending Milestone Call")),
    }

    return {
        "prerequisite_met": prerequisite_met,
        "verdict": "POSSIBLE_NO_AVB" if prerequisite_met else "NO_AVB_UNSUPPORTED",
        "utf16_vbmeta_a_exact_offsets": [f"0x{o:x}" for o in u16_vbmeta_a_nul],
        "utf16_vbmeta_a_any_offsets": [f"0x{o:x}" for o in u16_vbmeta_a_any],
        "utf16_vbmeta_exact_offsets": [f"0x{o:x}" for o in u16_vbmeta_nul],
        "utf16_vbmeta_any_offsets": [f"0x{o:x}" for o in u16_vbmeta_any],
        "supplementary_ascii_hints": hints,
        "caveat": CAVEAT_TEXT,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Check whether a Qualcomm ABL (or ROM/OTA containing ABL) retains NO_AVB prerequisite strings."
    )
    parser.add_argument(
        "input",
        help="Path to abl.elf/abl.img, LinuxLoader.efi, ROM dir, .tgz/.zip ROM archive, payload.bin, or HTTP(S) OTA zip URL",
    )
    parser.add_argument(
        "--dump-pe",
        default="",
        help="Optional output path to save the unpacked LinuxLoader.efi PE32 binary",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="Emit machine-readable JSON output",
    )
    parser.add_argument(
        "--proxy",
        default=None,
        help="Optional HTTP(S) proxy for remote OTA URLs",
    )
    parser.add_argument(
        "--no-proxy",
        action="store_true",
        help="Ignore environment HTTP(S) proxy settings for remote OTA URLs",
    )
    args = parser.parse_args(argv)

    try:
        abl_raw, resolved_label = load_abl_blob(
            args.input,
            proxy=args.proxy,
            no_proxy=args.no_proxy,
        )
        pe_bytes, pe_meta = extract_linuxloader_pe(abl_raw)
    except Exception as exc:
        if args.json:
            print(json.dumps({"error": str(exc)}, indent=2))
        else:
            print(f"[check_abl_noavb] ERROR: {exc}", file=sys.stderr)
        return 1

    if args.dump_pe:
        dump_path = Path(args.dump_pe)
        dump_path.parent.mkdir(parents=True, exist_ok=True)
        dump_path.write_bytes(pe_bytes)

    res = inspect_linuxloader_noavb(pe_bytes)
    report = {
        "input": resolved_label,
        "abl_size": len(abl_raw),
        "abl_sha256": sha256_bytes(abl_raw),
        "linuxloader": {
            **pe_meta,
            "size": len(pe_bytes),
            "sha256": sha256_bytes(pe_bytes),
        },
        **res,
    }

    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"Input:       {report['input']}")
        print(f"ABL:         {report['abl_size']:,} bytes | sha256={report['abl_sha256']}")
        ll = report["linuxloader"]
        print(
            f"LinuxLoader: {ll['size']:,} bytes | ui={ll['ui']!r} | "
            f"guid={ll['guid'] or 'n/a'} | sha256={ll['sha256']}"
        )
        print(
            f"UTF-16LE L\"vbmeta_a\": exact={len(res['utf16_vbmeta_a_exact_offsets'])} "
            f"any={len(res['utf16_vbmeta_a_any_offsets'])} "
            f"({', '.join(res['utf16_vbmeta_a_any_offsets'][:8]) or 'none'})"
        )
        print(
            f"UTF-16LE L\"vbmeta\":   exact={len(res['utf16_vbmeta_exact_offsets'])} "
            f"any={len(res['utf16_vbmeta_any_offsets'])} "
            f"({', '.join(res['utf16_vbmeta_any_offsets'][:8]) or 'none'})"
        )
        hints_str = ", ".join(f"{k}={'yes' if v else 'no'}" for k, v in res["supplementary_ascii_hints"].items())
        print(f"ASCII hints: {hints_str}")
        if args.dump_pe:
            print(f"Dumped PE32: {args.dump_pe}")
        if res["prerequisite_met"]:
            print("VERDICT:     [POSSIBLE] NO_AVB prerequisite met (UTF-16LE L\"vbmeta_a\" / L\"vbmeta\" found).")
            print(f"NOTE:        {CAVEAT_TEXT}")
        else:
            print("VERDICT:     [UNSUPPORTED] NO_AVB NOT supported (neither UTF-16LE L\"vbmeta_a\" nor L\"vbmeta\" found).")

    return 0 if res["prerequisite_met"] else 2


if __name__ == "__main__":
    raise SystemExit(main())
