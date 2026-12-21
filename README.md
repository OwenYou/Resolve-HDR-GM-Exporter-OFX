# HDR GainMap Exporter (DaVinci Resolve OpenFX Plugin)

English | [简体中文](README_zh.md)

Cross-platform (**Windows + macOS**) OpenFX (OFX) plugin for DaVinci Resolve (works on both **Free** and **Studio**) that captures timeline-resolution 32-bit float HDR (and optional manually graded SDR) frames and exports **ISO 21496-1 / Google Ultra HDR GainMap JPEGs** directly to disk—no external frame server, no Python runtime, and no temporary intermediate files.

A single build produces **both English and Simplified Chinese bundles** with distinct plugin identifiers so you can install either one—or both side-by-side—in DaVinci Resolve:
- **English**: `HDRGainMapExporter.ofx.bundle` (`com.hdrgm.GainMapExporter` → *HDR GainMap Exporter*)
- **Simplified Chinese**: `HDRGainMapExporter_ZH.ofx.bundle` (`com.hdrgm.GainMapExporter.zh` → *HDR GainMap 导出器*)

## Features

- **Zero playback overhead**: Uses OpenFX `isIdentity()` passthrough whenever idle (HDR view)—no GPU↔CPU transfers occur during normal playback or grading. Only the single frame you capture/export (or frames rendered while `Preview SDR` is enabled) is processed on CPU.
- **Color-managed HDR / SDR preview toggle**:
  - Toggle **Preview SDR** directly inside the **Status** panel (non-persistent so reopening a project defaults safely back to HDR passthrough).
  - In `HDR Only (Auto SDR)` mode, previews the live software tone-mapped SDR result (Display P3-D65 G2.2) color-managed into the configured `HDR Input Space` (`BT.2020 PQ` or `Display P3 PQ`).
  - In `Manual HDR + SDR` mode, automatically enables when both `Source` (HDR) and `SDR Input` clips are connected and previews the wired SDR input according to `SDR Input Space` (automatically falling back to HDR passthrough if disconnected).
  - Configurable **Preview White (nits)** diffuse white reference (`50–400 nits`, default `203 nits` per ITU-R BT.2408, preview only) and a top-left translucent HDR-safe HUD overlay (`SDR PREVIEW (Plugin)`) so preview frames are never confused with native HDR output.
- **Pure C++17 color pipeline** (zero OpenColorIO / Python dependency):
  - **HDR input**: `BT.2020 PQ` (with **ACES 1.3 Reference Gamut Compression** or **Clip** → Display P3 PQ) or `Display P3 PQ` (passthrough).
  - **Mode 1 — `HDR Only (Auto SDR)`**: Generates Display P3 pure-γ2.2 SDR automatically via max-channel hue-preserving **`RCM DRT`** (default), `Reinhard`, or `Clip` tone mapping, with `SDR TM White`, `RCM Adaptation`, `B&W SDR Base`, and `Mono Gainmap` support.
  - **Mode 2 — `Manual HDR + SDR`**:
    - **Dual-input wiring** (Color page node graph): connect your SDR branch to the optional `SDR Input` green input triangle and click **Export GainMap JPG** for 1-click export.
    - **Single-input two-step capture** (Timeline Node / Multi Master / Grade Version workflows): view HDR → click **Capture HDR**, switch to SDR → click **Capture SDR** → click **Export GainMap JPG** (or enable **Auto Export After Capture SDR**). Captured frames live in a process-wide thread-safe cache so switching Grade Versions or Multi Master views does not lose them.
    - Supports `Display P3 (G2.2)`, `Rec.709 (G2.4)`, and `sRGB (G2.2)` manual SDR inputs (pure power gamma curves, automatically mapped to Display P3 pure γ2.2).
- **Grouped read-only Status panel & centered viewer status cards**: Displays `State`, `Last File`, `HDR Slot`, and `SDR Slot` as four static labels inside a dedicated **Status** section and refreshes automatically across live plugin instances. Capture/export errors (crimson card, 4.5s) and successful exports (emerald-green card with resolution, size, timing, EXIF count, and filename, 3.0s) are also rendered prominently in the center of the viewer in PQ-safe linear light—and immediately auto-dismiss the moment you switch frames/photos or adjust color grading.
- **Source Photo EXIF Preservation & Source Filename Naming (RAW + JPEG + HEIC)**:
  - Automatically probes DaVinci Resolve's source file path (`OfxImageEffectPropSrcFilePath`) on Photo Page and Color Page clip nodes via statically linked **Exiv2 v0.28.9** (with BMFF + lens databases enabled, supporting **DNG, CR3, ARW, RAF, NEF, CR2, ORF, RW2, PEF, SRW, HEIC/HEIF, AVIF, TIFF, JPEG**, including Unicode/CJK paths on Windows).
  - Sanitizes EXIF for JPEG export: strips RAW pixel-layout/DNG calibration tags and stale IFD1 thumbnails, promotes MakerNote lens/ISO fields to standard EXIF tags, resets `Orientation = 1` (preventing double-rotation), sets `ColorSpace = 65535 (Uncalibrated)`, updates `PixelXDimension / PixelYDimension`, and embeds the cleaned APP1 block via `libultrahdr`.
  - Displays a concise 1-line **EXIF Status** summary right above **Preserve Source EXIF** and provides a **Use Source Filename** toggle; both controls automatically disable (grey out) whenever source path or readable EXIF is unavailable (e.g. Timeline nodes).
- **Self-contained static linkage**: Statically links the vendored patched `libultrahdr` (pure γ2.2 `srgbOetf`/`srgbInvOetf`, `uhdr_enc_set_force_rgb_gainmap_metadata`, `UHDR_WRITE_XMP`, `UHDR_WRITE_ISO`, API-1 encoding path with Display P3 base & alternate renditions, `use_base_cg=true`), static `Exiv2 v0.28.9`, and static `libjpeg-turbo` directly into each `.ofx` binary with hidden internal symbols (only `OfxGetNumberOfPlugins` and `OfxGetPlugin` are exported).
- **Thumbnail & Proxy protection**: Automatically ignores DaVinci Resolve's small Color-page thumbnail renders and blocks accidental Half/Quarter `Timeline Proxy Resolution` captures unless `Allow Proxy Resolution` is enabled.

## Usage in DaVinci Resolve

1. Install `HDRGainMapExporter.ofx.bundle` (English), `HDRGainMapExporter_ZH.ofx.bundle` (Chinese), or both, then restart DaVinci Resolve.
2. On the **Color** page, switch to the **Timeline** node graph (or a Clip node) and drag **OpenFX → HDR GainMap → HDR GainMap Exporter** onto a node.
3. Ensure **Playback → Timeline Proxy Resolution** is set to **Full** for full timeline-resolution capture.
4. Choose your **Output Folder** (via **Browse Folder...**; defaults to `Desktop/HDRGainMap_Exports`) and **Mode**:
   - **HDR Only (Auto SDR)**: Park the playhead on the desired frame, configure **Input Color Spaces** and **Auto SDR Tone Mapping**, then click **Export GainMap JPG**.
   - **Manual HDR + SDR**:
     - *Two-branch node tree*: wire the SDR branch into the node's optional `SDR Input` port, set `SDR Input Space`, and click **Export GainMap JPG**.
     - *Grade Version / Multi Master / Node toggle*: view HDR → **Capture HDR** → switch to SDR → **Capture SDR** → **Export GainMap JPG** (or check **Auto Export After Capture SDR**).
5. Watch the **Status** panel update automatically with the saved resolution, file size, encode time, and filename. Click **Open Output Folder** to reveal the exported `.uhdr.jpg` in Explorer / Finder.

## Parameters Reference

### Top-Level Controls

| Parameter | Default | Description |
| :--- | :--- | :--- |
| **Mode** | `HDR Only (Auto SDR)` | Choose between automatic SDR generation or manual HDR + SDR capture / dual-input wiring. |
| **Capture HDR** | Button | Capture the current frame into the in-memory HDR slot (`Manual HDR + SDR` mode). |
| **Capture SDR** | Button | Capture the current frame into the in-memory SDR slot (`Manual HDR + SDR` mode). |
| **Export GainMap JPG** | Button | Encode and write the ISO 21496-1 / Ultra HDR GainMap JPEG to disk. |
| **Auto Export After Capture SDR** | `Off` | When an HDR frame is already cached, clicking **Capture SDR** immediately exports. |
| **Clear Cache** | Button | Release cached HDR and SDR frames from memory. |

### Status

| Parameter / Label | Default | Description |
| :--- | :--- | :--- |
| **State** | Read-only | Current capture / export state, saved image size & timing, or error message. |
| **Last File** | Read-only | Filename of the most recent `.uhdr.jpg` export (`-` when none yet). |
| **HDR Slot** | Read-only | Resolution and frame index of the cached HDR slot (`Empty` when unset). |
| **SDR Slot** | Read-only | Resolution and frame index of the cached SDR slot (`Empty` when unset). |
| **Preview SDR** | `Off` (Non-persistent) | Toggle between HDR passthrough and color-managed SDR preview with top-left HUD badge. In `Manual HDR + SDR` mode, requires both HDR and `SDR Input` clips connected. |
| **Preview White (nits)** | `203` | Reference diffuse white (`50–400 nits`, ITU-R BT.2408) for SDR-to-HDR preview color management. **Preview only** — does not affect exported GainMap JPEGs. |

### Output Settings

| Parameter | Default | Description |
| :--- | :--- | :--- |
| **Output Folder** | `Desktop/HDRGainMap_Exports` | Destination folder for exported files (supports UTF-8 / CJK paths). |
| **Browse Folder...** | Button | Open the native OS folder picker (`IFileOpenDialog` / `NSOpenPanel`). |
| **Open Output Folder** | Button | Open the output directory in Explorer / Finder (creates it if missing). |
| **Use Source Filename** | `Off` | Use the source photo's filename stem instead of `Filename Prefix` (disables `Filename Prefix` while active). Automatically disabled when Resolve does not expose a source path (e.g. Timeline node). |
| **Filename Prefix** | `GainMap` | Base filename prefix; output extension is always `.uhdr.jpg`. |
| **Append Timestamp and Frame** | `On` | Appends `_YYYYMMDD_HHMMSS_f<frame>` to avoid overwriting earlier exports. |
| **EXIF Status** | Read-only | Concise 1-line summary of detected source EXIF (camera, focal length, aperture, shutter, ISO, tag count) or reason when unavailable. |
| **Preserve Source EXIF** | `On` | Copy sanitized camera/lens/exposure/GPS EXIF from the source photo (RAW/HEIC/JPEG) into the exported GainMap JPEG. Automatically disabled when no source path or readable EXIF is available. |
| **Allow Proxy Resolution** | `Off` | When off (recommended), blocks captures if `RenderScale < 1.0x` (e.g. Half/Quarter Timeline Proxy Resolution) and shows a clear Status + centered viewer alert. |

### Input Color Spaces

| Parameter | Default | Description |
| :--- | :--- | :--- |
| **HDR Input Space** | `BT.2020 PQ` | `BT.2020 PQ` or `Display P3 PQ` entering the node. |
| **BT.2020 -> P3 Gamut** | `ACES 1.3 Compress` | Gamut mapping for `BT.2020 PQ` → Display P3 PQ (`ACES 1.3 Compress` or `Clip`). |
| **SDR Input Space** | `Display P3 (G2.2)` | Manual SDR input space: `Display P3 (G2.2)`, `Rec.709 (G2.4)`, or `sRGB (G2.2)` (pure power gamma). |

### Auto SDR Tone Mapping

| Parameter | Default | Description |
| :--- | :--- | :--- |
| **Tone Mapping** | `RCM DRT` | Max-channel hue-preserving curve: `RCM DRT`, `Reinhard`, or `Clip`. |
| **SDR TM White (nits)** | `120` | Target white level (10–1000 nits) for Auto SDR base tone mapping; does not change `libultrahdr`'s 203 nit SDR reference. |
| **RCM Adaptation (nits)** | `9.0` | Mid-anchor adaptation level (0.01–30 nits) used by `RCM DRT`. |
| **B&W SDR Base** | `Off` | Desaturates the Auto SDR base using BT.709 linear luma while keeping full-color HDR. Automatically disables `Mono Gainmap` and enables `Force RGB Metadata`. |

### UltraHDR Encoding (Collapsed by Default)

| Parameter | Default | Description |
| :--- | :--- | :--- |
| **JPEG Quality** | `95` | JPEG quality (0–100) for both SDR base and gain map. |
| **Target Peak (nits)** | `1000` | Target HDR display peak brightness (203–10000 nits); also used as Max Input for `RCM DRT`. |
| **Gainmap Scale** | `1` | Gain map downscale factor (`1` = full resolution, `2` = half width/height, up to `128`). |
| **Gainmap Gamma** | `1.0` | Encoding gamma (0.1–10.0) applied to the gain map image. |
| **Mono Gainmap (1-ch)** | `Off` | Single-channel luminance gain map for widest decoder compatibility. Mutually exclusive with `B&W SDR Base` and `Force RGB Metadata`. |
| **Force RGB Metadata** | `Off` | Forces 3-channel ISO 21496-1 metadata even when per-channel statistics collapse. |

### About (Read-Only, Collapsed by Default)

| Label | Description |
| :--- | :--- |
| **Version** | Semantic version (`major.minor.bugfix`, starting from `0.1.0`). |
| **Build** | Exact build timestamp (`YYYYMMDD-HHMMSS`, precise to the second, refreshed on every build). |
| **Git Commit** | Short Git commit hash (with `-dirty` suffix if built from uncommitted tracked changes; full 40-char SHA shown in tooltip). |
| **License** | Project license (`GNU GPL v3+`, pointing to bundled license files in `Contents/Resources/licenses/`). |
| **Third-Party** | Summary of embedded open-source libraries (`libultrahdr`, `Exiv2`, `OpenFX`, `libjpeg-turbo`). |
| **Gain Map Notice** | Required Adobe Gain Map attribution notice from `libultrahdr`. |

## Building

### Windows (x64)

Prerequisites: Visual Studio 2022 / 2026 Community (MSVC x64 + CMake + Ninja). Static `libjpeg-turbo` (`jpeg-static.lib`) is pre-bundled under `third_party/prebuilt/win64/` (or pass a custom prefix as arg 1, e.g. `C:\msvcinstalls`).

```cmd
scripts\build_windows.bat
```

Output bundles (built together in one pass):
- English: `build-win64\HDRGainMapExporter.ofx.bundle`
- Simplified Chinese: `build-win64\HDRGainMapExporter_ZH.ofx.bundle`

Install for DaVinci Resolve by copying either or both `.ofx.bundle` folders into:
```
C:\Program Files\Common Files\OFX\Plugins\
```

### macOS (Apple Silicon / Intel)

Prerequisites: Xcode Command Line Tools, `cmake` (`brew install cmake`), optional `ninja`, and static `libjpeg-turbo` (`libjpeg.a` in `~/uhdr-deps/lib`, `/opt/homebrew/opt/jpeg-turbo/lib`, `/usr/local/opt/jpeg-turbo/lib`, or passed as arg 1).

```bash
bash scripts/build_macos.sh
```

Output bundles (built together in one pass):
- English: `build-macos/HDRGainMapExporter.ofx.bundle`
- Simplified Chinese: `build-macos/HDRGainMapExporter_ZH.ofx.bundle`

Install either or both bundles for DaVinci Resolve:
```bash
sudo cp -R build-macos/HDRGainMapExporter.ofx.bundle /Library/OFX/Plugins/
sudo cp -R build-macos/HDRGainMapExporter_ZH.ofx.bundle /Library/OFX/Plugins/
```

### Standalone Self-Tests

Both build scripts automatically compile and run `test_pipeline`, which verifies ST.2084 PQ roundtrip precision, OFX bottom-up vertical flip, and Ultra HDR encoding across all Auto SDR and Manual SDR color paths. You can also run it directly:

```cmd
build-win64\test_pipeline.exe
```

## Project Structure

- `src/build_info.h`, `cmake/version_config.h.in`, `cmake/generate_build_info.cmake`: Unified SemVer (`major.minor.bugfix`) and per-build second-precision build timestamp & Git commit hash generator.
- `src/i18n.h`: Compile-time English / Simplified Chinese string table and distinct plugin identifiers (`HDRGM_LANG_ZH=0|1`).
- `src/plugin.h`, `src/plugin.cpp`: OpenFX plugin entry, UI parameters, `isIdentity()` passthrough, thumbnail/proxy guards, live-instance status sync, and read-only About section.
- `src/color_pipeline.h`, `src/color_pipeline.cpp`: Multi-threaded C++17 color math (PQ EOTF/OETF, LUT-accelerated SDR-to-HDR preview color management, Bradford CAT matrices, ACES 1.3 RGC, `RCM DRT` / `Reinhard` / `Clip`, RGBA1010102 & RGBA8888 packing).
- `src/exif_metadata.h`, `src/exif_metadata.cpp`: Statically linked Exiv2 v0.28.9 metadata reader (with Windows UTF-8 wide-path BasicIo), RAW-to-JPEG EXIF sanitizer, concise status formatter, and APP1 encoder.
- `src/preview_overlay.h`, `src/preview_overlay.cpp`: Resolution-adaptive PQ linear-light HUD renderers (top-left SDR preview badge, centered Error/Success status cards, and 16×16 sparse RGB frame fingerprinting for auto-dismissal).
- `src/uhdr_exporter.h`, `src/uhdr_exporter.cpp`: API-1 `libultrahdr` encoder wrapper (with optional EXIF APP1 embedding) and UTF-8 file writer.
- `src/frame_cache.h`, `src/frame_cache.cpp`: Process-wide thread-safe HDR/SDR single-frame cache (including source file path) and atomic `StatusSnapshot`.
- `src/file_dialog*`: Native Windows (`IFileOpenDialog` / `ShellExecuteW`) and macOS (`NSOpenPanel` / `NSWorkspace`) folder picker & reveal helpers.
- `src/main_thread_dispatch*`: Cross-platform main-GUI-thread dispatcher (`HWND_MESSAGE` on Windows, GCD main queue on macOS).
- `third_party/`: Vendored patched `libultrahdr`, trimmed `Exiv2 v0.28.9`, OpenFX 1.4 C++ Support library, and prebuilt Windows static `libjpeg-turbo`.
- `LICENSE`, `NOTICE.md`, `THIRD_PARTY_NOTICES.md`: Project GPL-3.0-or-later license, mandatory attribution notices, `libultrahdr` patch disclosure, and third-party license notices (also packaged into each `.ofx.bundle/Contents/Resources/licenses/`).
- `tests/test_pipeline.cpp`: Standalone C++ verification test suite and raw float32 CLI encoder.

## Versioning

This project follows **Semantic Versioning** (`major.minor.bugfix`, starting from `0.1.0`), configured from a single source of truth in `CMakeLists.txt`. Every build stamps the plugin binary and **About** panel with:
- **Version**: `major.minor.bugfix` (e.g. `0.1.0`)
- **Build**: Local build timestamp precise to the second (`YYYYMMDD-HHMMSS`)
- **Git Commit**: Source Git commit hash (with `-dirty` indicator when built with uncommitted tracked changes)

## Scope & Limitations

- **Single-frame export**: Captures and exports one frame at the current playhead position (batch multi-frame export is out of scope for v1).
- **Color management**: Does not depend on Resolve Color Management (RCM) or Output Sizing; ensure the signal entering the OFX node matches the selected `HDR Input Space` / `SDR Input Space`.
- **Metadata & encoding**: Encodes both base and alternate renditions in Display P3 (`use_base_cg=true`) via `libultrahdr` API-1, embedding both ISO 21496-1 and `hdrgm:` XMP metadata.

## License & Third-Party Notices

This project is distributed under the **[GNU General Public License v3.0 or later (GPL-3.0-or-later)](LICENSE)** (`Copyright (c) 2026 HDR GainMap Exporter Contributors`), ensuring full compatibility across all statically linked dependencies.

This project incorporates and statically links open-source third-party components (`libultrahdr`, `Google image_io`, `modp_b64`, `Exiv2`, `OpenFX 1.4`, and `libjpeg-turbo`). Every built `.ofx.bundle` automatically includes `LICENSE`, `NOTICE.md`, and `THIRD_PARTY_NOTICES.md` under `Contents/Resources/licenses/` for binary redistribution compliance.

- This product includes Gain Map technology under license by Adobe.
- This software is based in part on the work of the Independent JPEG Group.

See **[NOTICE.md](NOTICE.md)** (including the full list of local modifications to `libultrahdr` per Apache-2.0 Section 4(b)) and **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)** for full verbatim license texts.
