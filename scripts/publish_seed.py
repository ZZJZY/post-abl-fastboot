#!/usr/bin/env python3
"""Export, locally verify, and publish a firmware seed archive to a private GitHub Release.

Supports two input modes via --firmware:
1. Local firmware archive (.tgz / .tar.xz / .zip) or 9008 dump directory.
2. Remote HTTP(S) Android A/B OTA payload URL (stream-extracted via extract_dxe.py).

Authentication strictly reuses the local `gh` CLI login session. No GitHub tokens
are accepted on the command line, read from files, printed, or stored by this script.
"""

from __future__ import annotations

import argparse
import getpass
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCRIPTS_DIR = Path(__file__).resolve().parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

import device_config  # noqa: E402
import payload_extract  # noqa: E402

DEFAULT_SEED_REPO_NAME = "post-abl-fastboot-seeds"
DEFAULT_SEED_TAG = "seeds-v1"
SHA256SUMS_ASSET = "SHA256SUMS.txt"

GITHUB_REMOTE_RE = re.compile(
    r"^(?:https?://github\.com/|ssh://git@github\.com/|git@github\.com:)"
    r"(?P<owner>[^/\s]+)/(?P<repo>[^/\s]+?)(?:\.git)?/?$"
)


def parse_origin_owner_repo() -> tuple[str, str] | None:
    res = subprocess.run(
        ["git", "-C", str(ROOT), "remote", "get-url", "origin"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if res.returncode != 0:
        return None
    m = GITHUB_REMOTE_RE.match(res.stdout.strip())
    if not m:
        return None
    return m.group("owner"), m.group("repo")


def resolve_seed_repo_and_tag(repo_arg: str, tag_arg: str) -> tuple[str, str]:
    repo = repo_arg.strip() or os.environ.get("FW_SEED_REPO", "").strip()
    if not repo:
        origin = parse_origin_owner_repo()
        if not origin:
            raise RuntimeError(
                "Could not derive default seed repo from git remote 'origin'; "
                "pass --repo <owner>/<repo> or set FW_SEED_REPO."
            )
        repo = f"{origin[0]}/{DEFAULT_SEED_REPO_NAME}"
    tag = tag_arg.strip() or os.environ.get("FW_SEED_TAG", "").strip() or DEFAULT_SEED_TAG
    return repo, tag


def compute_sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def ensure_gh_authenticated(require_login: bool = True) -> str | None:
    if shutil.which("gh") is None:
        if require_login:
            raise RuntimeError("`gh` CLI not found in PATH. Install GitHub CLI and run `gh auth login`.")
        return None

    status = subprocess.run(
        ["gh", "auth", "status"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if status.returncode != 0:
        if require_login:
            raise RuntimeError(
                "`gh` CLI is not authenticated. Run `gh auth login` first "
                "(this script never accepts or stores tokens)."
            )
        return None

    whoami = subprocess.run(
        ["gh", "api", "user", "-q", ".login"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if whoami.returncode != 0:
        if require_login:
            raise RuntimeError(f"Failed to query current GitHub user via `gh api user`: {whoami.stderr.strip()}")
        return None
    return whoami.stdout.strip() or None


def run_checked(cmd: list[str], *, env: dict[str, str] | None = None, step_name: str) -> None:
    print(f"[publish_seed] {step_name}...")
    res = subprocess.run(cmd, env=env)
    if res.returncode != 0:
        raise RuntimeError(f"{step_name} failed with exit code {res.returncode}")


def encrypt_seed_archive(src: Path, dst: Path) -> None:
    if shutil.which("openssl") is None:
        raise RuntimeError("`openssl` not found in PATH; required for --encrypt.")
    passphrase = os.environ.get("FW_SEED_PASSPHRASE", "")
    if not passphrase:
        passphrase = getpass.getpass("Enter FW_SEED_PASSPHRASE (input hidden): ")
    if not passphrase:
        raise RuntimeError("Empty passphrase; aborting encryption.")

    env = dict(os.environ)
    env["SEED_PASSPHRASE"] = passphrase
    run_checked(
        [
            "openssl",
            "enc",
            "-aes-256-cbc",
            "-pbkdf2",
            "-iter",
            "600000",
            "-pass",
            "env:SEED_PASSPHRASE",
            "-in",
            str(src),
            "-out",
            str(dst),
        ],
        env=env,
        step_name=f"Encrypting seed -> {dst.name}",
    )


def merge_sha256sums(existing_text: str, sha256: str, asset_name: str, device_spec: str) -> str:
    new_line = f"{sha256}  {asset_name}  # {device_spec}"
    lines = [line.rstrip("\r") for line in existing_text.replace("\r\n", "\n").splitlines()]
    out_lines: list[str] = []
    replaced = False

    for line in lines:
        stripped = line.strip()
        if not stripped:
            continue
        parts = stripped.split()
        if len(parts) >= 2 and parts[1] == asset_name:
            if not replaced:
                out_lines.append(new_line)
                replaced = True
            continue
        out_lines.append(line)

    if not replaced:
        out_lines.append(new_line)

    return "\n".join(out_lines) + "\n"


def update_release_sha256sums(
    *,
    repo: str,
    tag: str,
    tmp_dir: Path,
    sha256: str,
    asset_name: str,
    device_spec: str,
) -> None:
    sums_path = tmp_dir / SHA256SUMS_ASSET
    dl = subprocess.run(
        [
            "gh",
            "release",
            "download",
            tag,
            "--repo",
            repo,
            "--pattern",
            SHA256SUMS_ASSET,
            "--dir",
            str(tmp_dir),
            "--clobber",
        ],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if dl.returncode == 0 and sums_path.is_file():
        existing_text = sums_path.read_text(encoding="utf-8")
        print(f"[publish_seed] Downloaded existing {SHA256SUMS_ASSET} from {repo}@{tag}")
    else:
        existing_text = ""
        print(f"[publish_seed] No existing {SHA256SUMS_ASSET} on {repo}@{tag}; creating a new one")

    updated = merge_sha256sums(existing_text, sha256, asset_name, device_spec)
    sums_path.write_bytes(updated.encode("utf-8"))
    run_checked(
        [
            "gh",
            "release",
            "upload",
            tag,
            str(sums_path),
            "--repo",
            repo,
            "--clobber",
        ],
        step_name=f"Uploading updated {SHA256SUMS_ASSET} to {repo}@{tag}",
    )


def verify_remote_asset_present(repo: str, tag: str, asset_name: str) -> None:
    res = subprocess.run(
        ["gh", "release", "view", tag, "--repo", repo, "--json", "assets", "-q", ".assets[].name"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if res.returncode != 0:
        raise RuntimeError(f"Failed to list release assets on {repo}@{tag}: {res.stderr.strip()}")
    assets = [line.strip() for line in res.stdout.splitlines() if line.strip()]
    if asset_name not in assets:
        raise RuntimeError(
            f"Uploaded asset '{asset_name}' not found in {repo}@{tag} asset list: {assets}"
        )
    print(f"[publish_seed] Confirmed remote asset '{asset_name}' on {repo}@{tag} ({len(assets)} total assets)")


def trigger_cloud_build(device_spec: str) -> None:
    origin = parse_origin_owner_repo()
    cmd = [
        "gh",
        "workflow",
        "run",
        "build-firmware.yml",
        "-f",
        f"devices={device_spec}",
    ]
    if origin:
        cmd.extend(["--repo", f"{origin[0]}/{origin[1]}"])
    run_checked(cmd, step_name=f"Triggering cloud firmware build workflow for {device_spec}")
    print("[publish_seed] Check run status with: gh run list --workflow build-firmware.yml --limit 5")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Export, locally verify, and upload a minimal firmware seed archive to a private "
            "GitHub Release using the local `gh` CLI login session (no tokens accepted)."
        )
    )
    parser.add_argument(
        "--device",
        dest="device_spec",
        required=True,
        help="Target device spec '<soc>/<device>' (e.g. sm8750/xiaomi-annibale)",
    )
    parser.add_argument(
        "--firmware",
        dest="firmware_source",
        required=True,
        help=(
            "Local firmware archive (.tgz/.tar.xz/.zip), 9008 dump directory, "
            "or remote HTTP(S) Android A/B OTA payload URL"
        ),
    )
    parser.add_argument(
        "--repo",
        default="",
        help=(
            f"Private seed GitHub repo '<owner>/<repo>' "
            f"(default: $FW_SEED_REPO or <origin_owner>/{DEFAULT_SEED_REPO_NAME})"
        ),
    )
    parser.add_argument(
        "--tag",
        default="",
        help=f"Private seed Release tag (default: $FW_SEED_TAG or '{DEFAULT_SEED_TAG}')",
    )
    parser.add_argument(
        "--encrypt",
        action="store_true",
        help=(
            "Encrypt seed archive with AES-256-CBC (PBKDF2 600000 iters) as '<asset>.enc' "
            "using $FW_SEED_PASSPHRASE or hidden prompt"
        ),
    )
    parser.add_argument(
        "--skip-sha256sums",
        action="store_true",
        help=f"Skip updating {SHA256SUMS_ASSET} on the private release",
    )
    parser.add_argument(
        "--trigger-build",
        action="store_true",
        help="After uploading, trigger `gh workflow run build-firmware.yml` for this device (firmware only)",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Export and verify locally, then print the upload plan without modifying GitHub",
    )
    parser.add_argument(
        "-y",
        "--yes",
        action="store_true",
        help="Skip interactive confirmation prompt before uploading",
    )
    parser.add_argument(
        "--payload-workers",
        type=int,
        default=payload_extract.DEFAULT_WORKERS,
        help="Parallel HTTP Range workers for remote OTA payload URLs",
    )
    parser.add_argument(
        "--payload-full-vendor-boot",
        action="store_true",
        help="Download full vendor_boot.img for remote OTA payload URLs instead of sparse DTB read",
    )
    parser.add_argument(
        "--proxy",
        default="",
        help="Optional HTTP/HTTPS proxy URL for remote OTA payload URLs",
    )
    parser.add_argument(
        "--no-proxy",
        action="store_true",
        help="Bypass HTTP_PROXY / HTTPS_PROXY env vars for remote OTA payload URLs",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    device_spec = args.device_spec.strip()
    fw_raw = args.firmware_source.strip()
    is_remote = payload_extract.is_http_url(fw_raw)
    source_mode = "remote-payload" if is_remote else "local-firmware"

    try:
        cfg = device_config.load_device_spec(device_spec)
        ext = cfg.get("firmware_extract")
        if not ext:
            raise ValueError(
                f"Device profile {device_spec} ({cfg['_config_path']}) does not declare 'firmware_extract'"
            )
        if not is_remote and not Path(fw_raw).exists():
            raise FileNotFoundError(f"Local firmware source not found: {fw_raw}")

        seed_asset = ext.get("seed_asset") or f"{cfg['soc']}-{cfg['device']}.tar.xz"
        baseline_version = str(ext.get("baseline_version") or "").strip()
        repo, tag = resolve_seed_repo_and_tag(args.repo, args.tag)
        gh_login = ensure_gh_authenticated(require_login=not args.dry_run)
    except Exception as exc:
        print(f"[publish_seed] ERROR: {exc}", file=sys.stderr)
        return 1

    extract_script = SCRIPTS_DIR / "extract_dxe.py"

    try:
        with tempfile.TemporaryDirectory(prefix="pabl_seed_") as tmp_str:
            tmp_dir = Path(tmp_str)
            seed_path = tmp_dir / seed_asset
            verify_dir = tmp_dir / "verify_out"

            export_cmd = [
                sys.executable,
                str(extract_script),
                "--device",
                device_spec,
                "--firmware",
                fw_raw,
                "--export-seed",
                str(seed_path),
            ]
            if is_remote:
                export_cmd.extend(["--payload-workers", str(args.payload_workers)])
                if args.payload_full_vendor_boot:
                    export_cmd.append("--payload-full-vendor-boot")
                if args.proxy.strip():
                    export_cmd.extend(["--proxy", args.proxy.strip()])
                if args.no_proxy:
                    export_cmd.append("--no-proxy")

            run_checked(
                export_cmd,
                step_name=f"Exporting seed ({source_mode}) for {device_spec}",
            )
            if not seed_path.is_file() or seed_path.stat().st_size == 0:
                raise RuntimeError(f"Exported seed archive is missing or empty: {seed_path}")

            run_checked(
                [
                    sys.executable,
                    str(extract_script),
                    "--device",
                    device_spec,
                    "--firmware",
                    str(seed_path),
                    "--out-dir",
                    str(verify_dir),
                ],
                step_name=f"Verifying exported seed locally for {device_spec}",
            )
            shutil.rmtree(verify_dir, ignore_errors=True)

            if args.encrypt:
                upload_path = tmp_dir / f"{seed_asset}.enc"
                upload_asset = upload_path.name
                encrypt_seed_archive(seed_path, upload_path)
            else:
                upload_path = seed_path
                upload_asset = seed_asset

            upload_sha256 = compute_sha256(upload_path)
            upload_size_mib = upload_path.stat().st_size / (1024 * 1024)

            print("")
            print("=== Seed Publish Plan ===")
            print(f"Device:        {device_spec} (baseline: {baseline_version or 'unknown'})")
            print(f"Source mode:   {source_mode}")
            print(f"GitHub login:  {gh_login or '<not checked / dry-run>'}")
            print(f"Target:        {repo}@{tag}")
            print(f"Asset:         {upload_asset} ({upload_size_mib:.2f} MiB)")
            print(f"SHA-256:       {upload_sha256}")
            print(f"SHA256SUMS:    {'skip' if args.skip_sha256sums else f'update {SHA256SUMS_ASSET}'}")
            print(f"Cloud build:   {'trigger build-firmware.yml' if args.trigger_build else 'skip'}")
            print("=========================")

            if args.dry_run:
                print("[publish_seed] Dry run complete; nothing uploaded and temp files cleaned up.")
                return 0

            if not args.yes:
                reply = input(f"Proceed with upload to {repo}@{tag}? [y/N]: ").strip().lower()
                if reply not in {"y", "yes"}:
                    print("[publish_seed] Aborted by user; nothing uploaded.")
                    return 0

            run_checked(
                [
                    "gh",
                    "release",
                    "upload",
                    tag,
                    str(upload_path),
                    "--repo",
                    repo,
                    "--clobber",
                ],
                step_name=f"Uploading {upload_asset} to {repo}@{tag}",
            )

            if not args.skip_sha256sums:
                update_release_sha256sums(
                    repo=repo,
                    tag=tag,
                    tmp_dir=tmp_dir,
                    sha256=upload_sha256,
                    asset_name=upload_asset,
                    device_spec=device_spec,
                )

            verify_remote_asset_present(repo, tag, upload_asset)

            if args.trigger_build:
                trigger_cloud_build(device_spec)
    except KeyboardInterrupt:
        print("\n[publish_seed] Interrupted by user; temporary seed files cleaned up.", file=sys.stderr)
        return 130
    except Exception as exc:
        print(f"[publish_seed] ERROR: {exc}", file=sys.stderr)
        return 1

    print("[publish_seed] Done. All temporary seed files have been removed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
