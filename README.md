# HDR GainMap Exporter (DaVinci Resolve OpenFX Plugin)

Cross-platform (**Windows + macOS**) OpenFX (OFX) plugin for DaVinci Resolve (works on both **Free** and **Studio**) that captures timeline-resolution 32-bit float HDR (and optional manually graded SDR) frames and exports **ISO 21496-1 / Google Ultra HDR GainMap JPEGs** directly to disk—no external frame server, no Python runtime, and no temporary intermediate files.

## Features

- **Zero playback overhead**: Uses OpenFX `isIdentity()` passthrough whenever idle—no GPU↔CPU transfers occur during normal playback or grading. Only the single frame you capture/export is pulled to CPU.
- **Pure C++ color pipeline** (zero OpenColorIO / Python dependency):
  - **HDR input**: `BT.2020 PQ` (with **ACES 1.3 Reference Gamut Compression** or **Clip** → Display P3 PQ) or `Display P3 PQ` (passthrough).
  - **Mode 1 — `HDR Only (Auto SDR)`**: Generates Display P3 pure-γ2.2 SDR automatically via max-channel hue-preserving `Reinhard`, `Clip`, or `RCM DRT` tone mapping, with `SDR TM White`, `RCM Adaptation`, `B&W SDR Base`, and `Mono Gainmap` support.
  - **Mode 2 — `Manual HDR + SDR`**:
    - **Dual-input wiring** (Color page node graph): connect your SDR branch to the optional `SDR Input` green input triangle and click **Export GainMap JPG** for 1-click export.
    - **Single-input two-step capture** (Timeline Node / Multi Master / Grade Version workflows): view HDR → click **Capture HDR**, switch to SDR → click **Capture SDR** → click **Export GainMap JPG** (or enable **Auto Export After Capture SDR**). Captured frames live in an in-process thread-safe cache so switching Grade Versions does not lose them.
    - Supports `Display P3 (G2.2)`, `Rec.709 (G2.4)`, and `sRGB (G2.2)` manual SDR inputs (automatically mapped to Display P3 pure γ2.2).
- **Self-contained static linkage**: Statically links the vendored patched `libultrahdr` (pure γ2.2 `srgbOetf`/`srgbInvOetf`, `uhdr_enc_set_force_rgb_gainmap_metadata`, `UHDR_WRITE_XMP=ON`, `UHDR_WRITE_ISO=ON`) and static `libjpeg-turbo` directly into `HDRGainMapExporter.ofx` with hidden internal symbols (only `OfxGetNumberOfPlugins` and `OfxGetPlugin` are exported).
- **Thumbnail & Proxy protection**: Automatically ignores DaVinci Resolve's small Color-page thumbnail renders and blocks accidental Half/Quarter `Timeline Proxy Resolution` captures unless `Allow Proxy Resolution` is enabled.

## Building

### Windows (x64)

Prerequisites: Visual Studio 2022/2026 Community (MSVC x64 + CMake + Ninja). Static `libjpeg-turbo` (`jpeg-static.lib`) is pre-bundled under `third_party/prebuilt/win64/` (or pass a custom prefix as arg 1, e.g. `C:\msvcinstalls`).

```cmd
scripts\build_windows.bat
```

Output bundle:
`build-win64\HDRGainMapExporter.ofx.bundle`

Install for DaVinci Resolve by copying the entire `.ofx.bundle` folder to:
```
C:\Program Files\Common Files\OFX\Plugins\HDRGainMapExporter.ofx.bundle
```

### macOS (Apple Silicon / Intel)

Prerequisites: Xcode Command Line Tools, `cmake` (`brew install cmake`), and static `libjpeg-turbo` (`libjpeg.a` in `~/uhdr-deps/lib`, Homebrew `/opt/homebrew/opt/jpeg-turbo/lib`, or passed as arg 1).

```bash
bash scripts/build_macos.sh
```

Output bundle:
`build-macos/HDRGainMapExporter.ofx.bundle`

Install for DaVinci Resolve:
```bash
sudo cp -R build-macos/HDRGainMapExporter.ofx.bundle /Library/OFX/Plugins/
```

## Usage in DaVinci Resolve

1. Restart DaVinci Resolve after installing the bundle.
2. On the **Color** page, switch to the **Timeline** node graph (or a Clip node) and drag **OpenFX → HDR GainMap → HDR GainMap Exporter** onto a node.
3. Ensure **Playback → Timeline Proxy Resolution** is set to **Full** for full timeline-resolution capture.
4. Choose your **Output Folder** (via **Browse Folder...**) and **Mode**:
   - **HDR Only (Auto SDR)**: Park the playhead on the desired frame, configure `HDR Input Space` and `Auto SDR Tone Mapping`, then click **Export GainMap JPG**.
   - **Manual HDR + SDR**:
     - *Two-branch node tree*: wire the SDR branch into the node's optional `SDR Input` port, set `SDR Input Space`, and click **Export GainMap JPG**.
     - *Grade Version / Multi Master / Node toggle*: view HDR → **Capture HDR** → switch to SDR → **Capture SDR** → **Export GainMap JPG**.
5. The multi-line **Status** box refreshes automatically as soon as capture or background export completes. Click **Open Output Folder** to inspect the exported `.uhdr.jpg`.
