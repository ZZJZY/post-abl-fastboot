#!/usr/bin/env python3
"""Regenerate the device support matrix block at the end of README.md.

The matrix is derived from docs/adaptation/<vendor>/status.md tables, so it
stays in sync with upstream without touching the rest of README.md. The block
is delimited by HTML comment markers and is safe to re-run on any merge state.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BEGIN_MARK = "<!-- device-matrix:begin -->"
END_MARK = "<!-- device-matrix:end -->"
STATUS_GLOB = "docs/adaptation/*/status.md"
ROW_RE = re.compile(r"^\|\s*\[([^\]]+)\]\(([^)]+)\)\s*\|\s*(.*?)\s*\|\s*(.*?)\s*\|\s*(.*?)\s*\|\s*$")


def _soc_sort_key(soc: str) -> tuple[int, str]:
    # Higher numeric suffix first: SM8750 > SM8735P > SM8735 > SM8550 > SM8475.
    m = re.search(r"(\d+)", soc)
    num = int(m.group(1)) if m else 0
    return (-num, soc.upper())


# Within one product family, order tiers base < Pro < Pro Max < Ultra.
_TIER_ORDER = {"": 0, "pro": 1, "pro max": 2, "ultra": 3}


def _family_sort_key(name: str) -> tuple[str, int, str]:
    """Split a model name into (family, tier, tiebreak).

    The name before the first full-width parenthesis holds the marketing name,
    e.g. "Redmi K90 Ultra（warsaw / M332BF）" -> "Redmi K90" + " Ultra".
    Tier suffixes are matched case-insensitively; anything unknown falls back
    to the plain family name with tier 0 so alphabetical ordering still works.
    """
    head = name.split("（", 1)[0].strip()
    low = head.lower()
    for tier in ("pro max", "ultra", "pro"):
        if low.endswith(" " + tier):
            family = head[: len(head) - len(tier) - 1].strip()
            return (family.lower(), _TIER_ORDER[tier], head.lower())
    return (low, _TIER_ORDER[""], low)


def load_rows(root: Path) -> list[tuple[str, str, str, str]]:
    rows: list[tuple[str, str, str, str]] = []
    for status_file in sorted(root.glob(STATUS_GLOB)):
        for line in status_file.read_text(encoding="utf-8").splitlines():
            m = ROW_RE.match(line.strip())
            if not m:
                continue
            spec, _link, name, soc, status = m.groups()
            rows.append((spec, name, soc, status))
    rows.sort(key=lambda r: (_soc_sort_key(r[2]), _family_sort_key(r[1])))
    return rows


def render_block(root: Path) -> str:
    rows = load_rows(root)
    lines = [
        BEGIN_MARK,
        "## 支持设备与适配状态",
        "",
        "| 设备档案 | 机型与代号 | SoC 平台 | 状态 |",
        "| --- | --- | --- | --- |",
    ]
    for spec, name, soc, status in rows:
        lines.append(f"| `{spec}` | {name} | {soc} | {status} |")
    lines.extend(
        [
            "",
            "✅：完整支持；⌛️：验证中 / 实验性；❌：不支持",
            END_MARK,
        ]
    )
    return "\n".join(lines)


def apply(root: Path, readme: Path) -> bool:
    # Read without newline translation so CRLF/LF differences are detected and
    # normalized deterministically on every platform.
    original = readme.read_text(encoding="utf-8", newline="")
    text = original.replace("\r\n", "\n")
    # Any merge conflict markers should have been resolved by keeping our README
    # first; if some slipped through, never leave them in the file.
    text = re.sub(r"<<<<<<<[^\n]*\n.*?=======\n.*?>>>>>>>[^\n]*\n?", "", text, flags=re.S)
    block = render_block(root)
    if BEGIN_MARK in text and END_MARK in text:
        start = text.index(BEGIN_MARK)
        end = text.index(END_MARK) + len(END_MARK)
        new_text = text[:start] + block + text[end:]
    else:
        new_text = text.rstrip("\n") + "\n\n" + block + "\n"
    new_text = new_text.replace("\r\n", "\n")
    if new_text == original:
        return False
    readme.write_bytes(new_text.encode("utf-8"))
    return True


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(ROOT))
    parser.add_argument("--readme", default="README.md")
    args = parser.parse_args(argv)
    root = Path(args.root).resolve()
    readme = (root / args.readme).resolve()
    changed = apply(root, readme)
    print(f"[gen_device_matrix] {'updated' if changed else 'unchanged'}: {readme}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
