#!/usr/bin/env python3
"""
Package and optionally publish HDR GainMap Exporter OFX GitHub Releases.

Default behavior (no --publish):
  1. Inspects build-win64/ and build-macos/ bundles (EN + ZH).
  2. Extracts and cross-checks embedded semantic version, build timestamp,
     Git commit hash, Info.plist version, and bundled OSS license notices.
  3. Builds the 6 standard release zip archives in out/ with Unix permissions
     preserved (0755 on macOS .ofx executables and directories, 0644 on files).
  4. Generates a pre-filled bilingual Release Notes draft at
     out/release_notes_v<VERSION>.md with download table & SHA-256 checksums.

Publish mode (--publish --notes-file <path>):
  Creates the GitHub Release for tag v<VERSION> and uploads all 6 zip assets
  using GITHUB_TOKEN (if set) or credentials from `git credential fill`.
"""

import argparse
import hashlib
import json
import os
import plistlib
import re
import subprocess
import sys
import time
import urllib.parse
import urllib.request
import zipfile
from dataclasses import dataclass
from pathlib import Path
from typing import List, Optional, Tuple

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_WIN_DIR = ROOT / "build-win64"
DEFAULT_MAC_DIR = ROOT / "build-macos"
DEFAULT_OUT_DIR = ROOT / "out"

DEFAULT_REPO = "OwenYou/Resolve-HDR-GM-Exporter-OFX"
EN_BUNDLE = "HDRGainMapExporter.ofx.bundle"
ZH_BUNDLE = "HDRGainMapExporter_ZH.ofx.bundle"
REQUIRED_LICENSES = ("LICENSE", "NOTICE.md", "THIRD_PARTY_NOTICES.md")

VERSION_LABEL_RE = re.compile(
    rb"(\d+\.\d+\.\d+) \(build (\d{8}-\d{6}), ([0-9a-f]{7,40}(?:-dirty)?|unknown)\)"
)
CMAKE_VERSION_RE = re.compile(r"project\s*\(\s*HDRGainMapExporterOFX\s+VERSION\s+(\d+\.\d+\.\d+)")


@dataclass
class BinaryMeta:
    path: Path
    version: str
    build: str
    git_commit: str
    size: int


def read_cmake_version(cmake_path: Path) -> str:
    text = cmake_path.read_text(encoding="utf-8")
    m = CMAKE_VERSION_RE.search(text)
    if not m:
        raise RuntimeError(f"Could not find PROJECT_VERSION in {cmake_path}")
    return m.group(1)


def inspect_binary(binary_path: Path) -> BinaryMeta:
    if not binary_path.is_file():
        raise FileNotFoundError(f"Missing plugin binary: {binary_path}")
    data = binary_path.read_bytes()
    matches = VERSION_LABEL_RE.findall(data)
    if not matches:
        raise RuntimeError(f"Embedded build_info version label not found in {binary_path}")
    version_b, build_b, commit_b = matches[0]
    return BinaryMeta(
        path=binary_path,
        version=version_b.decode("ascii"),
        build=build_b.decode("ascii"),
        git_commit=commit_b.decode("ascii"),
        size=len(data),
    )


def verify_bundle_structure(
    bundle_dir: Path,
    platform_subdir: str,
    exe_name: str,
    expected_version: str,
    is_macos: bool,
) -> BinaryMeta:
    if not bundle_dir.is_dir():
        raise FileNotFoundError(f"Missing bundle directory: {bundle_dir}")

    binary_path = bundle_dir / "Contents" / platform_subdir / exe_name
    meta = inspect_binary(binary_path)

    lic_dir = bundle_dir / "Contents" / "Resources" / "licenses"
    for lic in REQUIRED_LICENSES:
        if not (lic_dir / lic).is_file():
            raise FileNotFoundError(f"Missing bundled license notice: {lic_dir / lic}")

    if is_macos:
        plist_path = bundle_dir / "Contents" / "Info.plist"
        if not plist_path.is_file():
            raise FileNotFoundError(f"Missing macOS Info.plist: {plist_path}")
        with plist_path.open("rb") as f:
            plist = plistlib.load(f)
        plist_ver = str(plist.get("CFBundleShortVersionString", ""))
        if plist_ver != expected_version:
            raise RuntimeError(
                f"{plist_path} CFBundleShortVersionString={plist_ver!r} != expected {expected_version!r}"
            )

    if meta.version != expected_version:
        raise RuntimeError(
            f"{binary_path} embedded version={meta.version!r} != expected {expected_version!r}"
        )

    return meta


def add_bundle_to_zip(zf: zipfile.ZipFile, base_dir: Path, bundle_name: str, is_macos: bool) -> None:
    bundle_root = base_dir / bundle_name
    for root, dirs, files in os.walk(bundle_root):
        dirs.sort()
        files.sort()
        rel_dir = Path(root).relative_to(base_dir).as_posix() + "/"
        st = os.stat(root)
        dt = time.localtime(st.st_mtime)[:6]
        zi = zipfile.ZipInfo(rel_dir, date_time=dt)
        zi.create_system = 3  # Unix
        zi.external_attr = (0o040755 << 16) | 0x10
        zf.writestr(zi, b"")

        for fname in files:
            fpath = Path(root) / fname
            rel_file = fpath.relative_to(base_dir).as_posix()
            fst = os.stat(fpath)
            fdt = time.localtime(fst.st_mtime)[:6]
            fzi = zipfile.ZipInfo(rel_file, date_time=fdt)
            fzi.create_system = 3  # Unix
            fzi.compress_type = zipfile.ZIP_DEFLATED
            is_exec = is_macos and ("/Contents/MacOS/" in f"/{rel_file}") and fname.endswith(".ofx")
            mode = 0o100755 if is_exec else 0o100644
            fzi.external_attr = mode << 16
            zf.writestr(fzi, fpath.read_bytes())


def render_release_notes_template(
    version: str,
    git_commit: str,
    win_build: str,
    mac_build: str,
    checksums: List[Tuple[str, str]],
) -> str:
    tag = f"v{version}"
    win_en = f"HDRGainMapExporter-{tag}-build{win_build}-win64-EN.zip"
    win_zh = f"HDRGainMapExporter-{tag}-build{win_build}-win64-ZH.zip"
    win_both = f"HDRGainMapExporter-{tag}-build{win_build}-win64-EN-ZH.zip"
    mac_en = f"HDRGainMapExporter-{tag}-build{mac_build}-macos-arm64-EN.zip"
    mac_zh = f"HDRGainMapExporter-{tag}-build{mac_build}-macos-arm64-ZH.zip"
    mac_both = f"HDRGainMapExporter-{tag}-build{mac_build}-macos-arm64-EN-ZH.zip"

    checksum_lines = "\n".join(f"{sha}  {name}" for name, sha in checksums)

    return f"""## Version Information / 版本信息

- **Version / 版本号**: `{tag}`
- **Git Commit**: `{git_commit}`
- **Windows x64 Build**: `{win_build}`
- **macOS (Apple Silicon `arm64`, macOS 12.0+) Build**: `{mac_build}`
- **Compatibility / 兼容性**: DaVinci Resolve **Free** & **Studio** (OpenFX)

### What's New in {tag}

- TODO: Summarize key user-facing features, fixes, and build/compatibility changes in English.

### 本版本更新内容（简体中文）

- TODO: 用简体中文概括本版本的主要新特性、问题修复与兼容性变更。

---

## Download Packages / 下载说明

| File | Platform | Language | Contents |
| :--- | :--- | :--- | :--- |
| `{win_en}` | Windows x64 | English | `{EN_BUNDLE}` |
| `{win_zh}` | Windows x64 | 简体中文 | `{ZH_BUNDLE}` |
| `{win_both}` | Windows x64 | EN + 简体中文 | Both bundles (side-by-side) |
| `{mac_en}` | macOS 12.0+ (`arm64`) | English | `{EN_BUNDLE}` |
| `{mac_zh}` | macOS 12.0+ (`arm64`) | 简体中文 | `{ZH_BUNDLE}` |
| `{mac_both}` | macOS 12.0+ (`arm64`) | EN + 简体中文 | Both bundles (side-by-side) |

---

## Installation / 安装说明

### Windows (x64)

1. Download and extract your preferred `.zip` package (`EN`, `ZH`, or `EN-ZH`).
2. Copy the extracted `.ofx.bundle` folder(s) into the system OpenFX plugins directory (create the folder if it does not exist):
   ```text
   C:\\Program Files\\Common Files\\OFX\\Plugins\\
   ```
3. Restart DaVinci Resolve.
4. On the **Color** page, add **OpenFX → HDR GainMap → HDR GainMap Exporter** (or **HDR GainMap 导出器**) to a Timeline or Clip node.

> **简体中文步骤**：解压下载的压缩包，将其中的 `.ofx.bundle` 文件夹复制到 `C:\\Program Files\\Common Files\\OFX\\Plugins\\`（如目录不存在请手动创建），重启 DaVinci Resolve 后，在 **调色（Color）** 页面特效库中找到 **OpenFX → HDR GainMap → HDR GainMap 导出器**（英文版为 *HDR GainMap Exporter*）拖入时间线或片段节点即可使用。

### macOS (Apple Silicon / `arm64`, macOS 12.0+)

1. Download and extract your preferred `.zip` package (`EN`, `ZH`, or `EN-ZH`).
2. Copy the extracted `.ofx.bundle` folder(s) into `/Library/OFX/Plugins/`:
   ```bash
   sudo mkdir -p /Library/OFX/Plugins
   sudo cp -R HDRGainMapExporter*.ofx.bundle /Library/OFX/Plugins/
   ```
3. If macOS Gatekeeper blocks the downloaded plugin bundle, clear the quarantine attribute:
   ```bash
   sudo xattr -cr /Library/OFX/Plugins/HDRGainMapExporter*.ofx.bundle
   ```
4. Restart DaVinci Resolve and locate the plugin under **Color → OpenFX → HDR GainMap**.

> **简体中文步骤**：解压下载的压缩包，将 `.ofx.bundle` 文件夹复制到 `/Library/OFX/Plugins/`；若首次加载被 macOS 安全性拦截，请执行 `sudo xattr -cr /Library/OFX/Plugins/HDRGainMapExporter*.ofx.bundle` 清除隔离属性，然后重启 DaVinci Resolve 即可在 **调色 → OpenFX → HDR GainMap** 中找到插件。

---

## SHA-256 Checksums

```text
{checksum_lines}
```
"""


def get_github_token() -> str:
    env_token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    if env_token:
        return env_token.strip()
    proc = subprocess.run(
        ["git", "credential", "fill"],
        input="protocol=https\nhost=github.com\n\n",
        capture_output=True,
        text=True,
        check=True,
    )
    for line in proc.stdout.splitlines():
        if line.startswith("password="):
            return line.split("=", 1)[1].strip()
    raise RuntimeError(
        "Could not obtain GitHub token. Set GITHUB_TOKEN or configure git credential manager."
    )


def github_api(
    url: str,
    token: str,
    method: str = "GET",
    data: Optional[bytes] = None,
    content_type: str = "application/json",
) -> dict:
    req = urllib.request.Request(url, data=data, method=method)
    req.add_header("Authorization", f"Bearer {token}")
    req.add_header("Accept", "application/vnd.github+json")
    req.add_header("X-GitHub-Api-Version", "2022-11-28")
    req.add_header("User-Agent", "HDRGainMapExporter-ReleaseScript")
    if data is not None:
        req.add_header("Content-Type", content_type)
    with urllib.request.urlopen(req, timeout=180) as resp:
        return json.loads(resp.read().decode("utf-8"))


def publish_github_release(
    repo: str,
    version: str,
    notes_path: Path,
    asset_paths: List[Path],
    draft: bool,
    prerelease: bool,
) -> None:
    body = notes_path.read_text(encoding="utf-8")
    if "TODO:" in body:
        raise RuntimeError(
            f"Refusing to publish: {notes_path} still contains 'TODO:' placeholders."
        )

    tag = f"v{version}"
    title = f"{tag} — HDR GainMap Exporter OFX"
    token = get_github_token()

    payload = json.dumps(
        {
            "tag_name": tag,
            "target_commitish": "main",
            "name": title,
            "body": body,
            "draft": draft,
            "prerelease": prerelease,
            "make_latest": "false" if (draft or prerelease) else "true",
        }
    ).encode("utf-8")

    rel = github_api(
        f"https://api.github.com/repos/{repo}/releases",
        token,
        method="POST",
        data=payload,
    )
    rel_id = rel["id"]
    print(f"Created GitHub Release: {rel['html_url']} (id={rel_id})")

    for asset in asset_paths:
        qname = urllib.parse.quote(asset.name)
        upload_url = (
            f"https://uploads.github.com/repos/{repo}/releases/{rel_id}/assets?name={qname}"
        )
        res = github_api(
            upload_url,
            token,
            method="POST",
            data=asset.read_bytes(),
            content_type="application/zip",
        )
        print(f"  Uploaded: {res['name']} ({res['size']} bytes, state={res['state']})")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Validate, package, and optionally publish HDR GainMap Exporter OFX releases."
    )
    parser.add_argument("--win-dir", type=Path, default=DEFAULT_WIN_DIR)
    parser.add_argument("--mac-dir", type=Path, default=DEFAULT_MAC_DIR)
    parser.add_argument("--out-dir", type=Path, default=DEFAULT_OUT_DIR)
    parser.add_argument("--repo", default=DEFAULT_REPO, help="GitHub owner/repo")
    parser.add_argument(
        "--check-only",
        action="store_true",
        help="Validate bundles without writing zip files or notes.",
    )
    parser.add_argument(
        "--allow-dirty",
        action="store_true",
        help="Allow packaging binaries built from a -dirty working tree.",
    )
    parser.add_argument(
        "--allow-commit-mismatch",
        action="store_true",
        help="Allow Windows and macOS binaries built from different Git commits.",
    )
    parser.add_argument(
        "--publish",
        action="store_true",
        help="Create GitHub Release and upload the 6 packaged zip archives.",
    )
    parser.add_argument(
        "--notes-file",
        type=Path,
        default=None,
        help="Path to finalized Markdown release notes (required with --publish).",
    )
    parser.add_argument("--draft", action="store_true", help="Publish as a draft release.")
    parser.add_argument("--prerelease", action="store_true", help="Mark release as prerelease.")
    args = parser.parse_args()

    expected_ver = read_cmake_version(ROOT / "CMakeLists.txt")
    print(f"CMake PROJECT_VERSION: {expected_ver}")

    win_en = verify_bundle_structure(
        args.win_dir / EN_BUNDLE, "Win64", "HDRGainMapExporter.ofx", expected_ver, is_macos=False
    )
    win_zh = verify_bundle_structure(
        args.win_dir / ZH_BUNDLE, "Win64", "HDRGainMapExporter_ZH.ofx", expected_ver, is_macos=False
    )
    mac_en = verify_bundle_structure(
        args.mac_dir / EN_BUNDLE, "MacOS", "HDRGainMapExporter.ofx", expected_ver, is_macos=True
    )
    mac_zh = verify_bundle_structure(
        args.mac_dir / ZH_BUNDLE, "MacOS", "HDRGainMapExporter_ZH.ofx", expected_ver, is_macos=True
    )

    for label, meta in (
        ("win64 EN", win_en),
        ("win64 ZH", win_zh),
        ("macos EN", mac_en),
        ("macos ZH", mac_zh),
    ):
        print(
            f"  {label}: v{meta.version} | build {meta.build} | git {meta.git_commit} | {meta.size} bytes"
        )
        if not args.allow_dirty and meta.git_commit.endswith("-dirty"):
            raise RuntimeError(f"{label} was built from a dirty working tree ({meta.git_commit}).")

    if win_en.build != win_zh.build or win_en.git_commit != win_zh.git_commit:
        raise RuntimeError(
            f"Windows EN/ZH mismatch: EN=({win_en.build}, {win_en.git_commit}) vs "
            f"ZH=({win_zh.build}, {win_zh.git_commit})"
        )
    if mac_en.build != mac_zh.build or mac_en.git_commit != mac_zh.git_commit:
        raise RuntimeError(
            f"macOS EN/ZH mismatch: EN=({mac_en.build}, {mac_en.git_commit}) vs "
            f"ZH=({mac_zh.build}, {mac_zh.git_commit})"
        )
    if not args.allow_commit_mismatch and win_en.git_commit != mac_en.git_commit:
        raise RuntimeError(
            f"Cross-platform Git commit mismatch: win64={win_en.git_commit} vs macos={mac_en.git_commit}. "
            "Rebuild the lagging platform or pass --allow-commit-mismatch."
        )

    if args.check_only:
        print("Validation passed (--check-only).")
        return 0

    args.out_dir.mkdir(parents=True, exist_ok=True)
    tag = f"v{expected_ver}"
    packages = [
        (f"HDRGainMapExporter-{tag}-build{win_en.build}-win64-EN.zip", args.win_dir, [EN_BUNDLE], False),
        (f"HDRGainMapExporter-{tag}-build{win_en.build}-win64-ZH.zip", args.win_dir, [ZH_BUNDLE], False),
        (f"HDRGainMapExporter-{tag}-build{win_en.build}-win64-EN-ZH.zip", args.win_dir, [EN_BUNDLE, ZH_BUNDLE], False),
        (f"HDRGainMapExporter-{tag}-build{mac_en.build}-macos-arm64-EN.zip", args.mac_dir, [EN_BUNDLE], True),
        (f"HDRGainMapExporter-{tag}-build{mac_en.build}-macos-arm64-ZH.zip", args.mac_dir, [ZH_BUNDLE], True),
        (f"HDRGainMapExporter-{tag}-build{mac_en.build}-macos-arm64-EN-ZH.zip", args.mac_dir, [EN_BUNDLE, ZH_BUNDLE], True),
    ]

    asset_paths: List[Path] = []
    checksums: List[Tuple[str, str]] = []
    print(f"\nPackaging {len(packages)} archives into {args.out_dir}:")
    for zip_name, base_dir, bundles, is_macos in packages:
        out_path = args.out_dir / zip_name
        with zipfile.ZipFile(out_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
            for b in bundles:
                add_bundle_to_zip(zf, base_dir, b, is_macos)
        sha = hashlib.sha256(out_path.read_bytes()).hexdigest()
        asset_paths.append(out_path)
        checksums.append((zip_name, sha))
        print(f"  {sha}  {zip_name} ({out_path.stat().st_size} bytes)")

    draft_notes_path = args.out_dir / f"release_notes_{tag}.md"
    notes_text = render_release_notes_template(
        version=expected_ver,
        git_commit=win_en.git_commit,
        win_build=win_en.build,
        mac_build=mac_en.build,
        checksums=checksums,
    )
    draft_notes_path.write_text(notes_text, encoding="utf-8")
    print(f"\nWrote Release Notes template: {draft_notes_path}")

    if args.publish:
        notes_to_use = args.notes_file or draft_notes_path
        if not notes_to_use.is_file():
            raise FileNotFoundError(f"Release notes file not found: {notes_to_use}")
        print(f"\nPublishing {tag} to {args.repo} using notes from {notes_to_use}...")
        publish_github_release(
            repo=args.repo,
            version=expected_ver,
            notes_path=notes_to_use,
            asset_paths=asset_paths,
            draft=args.draft,
            prerelease=args.prerelease,
        )

    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)
