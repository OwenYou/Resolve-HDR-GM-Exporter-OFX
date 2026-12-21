# HDR GainMap 导出器（DaVinci Resolve OpenFX 插件）

[English](README.md) | 简体中文

跨平台（**Windows + macOS**）的 DaVinci Resolve OpenFX（OFX）插件（兼容**免费版**与 **Studio 版**），可直接在达芬奇中采集时间线分辨率的 32-bit float HDR（以及可选手动调色 SDR）图像，并将结果编码导出为 **ISO 21496-1 / Google Ultra HDR GainMap JPEG** 文件——无需外部帧服务器、无需 Python 运行环境、无需中间临时文件。

单一代码库一次构建即可同时产出**英文版**与**简体中文版**两个独立插件包，拥有各自的 OFX Identifier，支持在达芬奇中按需单装或**同时安装并存**：
- **英文版**：`HDRGainMapExporter.ofx.bundle`（`com.hdrgm.GainMapExporter` → *HDR GainMap Exporter*）
- **简体中文版**：`HDRGainMapExporter_ZH.ofx.bundle`（`com.hdrgm.GainMapExporter.zh` → *HDR GainMap 导出器*）

## 核心特性

- **正常回放零开销**：空闲（HDR 直通）时通过 OpenFX `isIdentity()` 直接透传，正常回放与调色期间不发生任何 GPU↔CPU 数据拷贝；仅在主动采集/导出单帧或主动开启 `预览 SDR` 时进行 CPU 处理。
- **色彩管理 HDR / SDR 预览切换**：
  - 在 **状态** 分栏中可直接勾选 **预览 SDR** 快速切换（不随工程持久化，重开工程自动恢复 HDR 直通，防止误烘入成片）。
  - `仅 HDR（自动生成 SDR）` 模式下实时监看软件影调映射生成的 SDR 预期效果（Display P3-D65 G2.2），并色彩管理至当前 `HDR 输入空间`（`BT.2020 PQ` 或 `Display P3 PQ`）。
  - `手动 HDR + SDR` 模式下仅当 HDR 主输入与 `SDR Input` 双输入端口均连接时自动启用，按所选 `SDR 输入空间` 进行色彩管理预览，断开连线时即刻自动回退并置灰。
  - 支持自由调节 **预览漫射白 (nits)**（`50–400 nit`，默认 `203 nit`，遵循 ITU-R BT.2408，仅对预览生效），并在画面左上角叠加半透明 HDR 安全亮度 HUD 徽章（`SDR PREVIEW (Plugin)`），避免与原生 HDR 画面混淆。
- **纯 C++17 色彩管线**（零 OpenColorIO / Python 依赖）：
  - **HDR 输入**：支持 `BT.2020 PQ`（经 **ACES 1.3 色域压缩** 或 **直接裁切 (Clip)** 映射至 Display P3 PQ）以及 `Display P3 PQ`（直通）。
  - **模式 1 — `仅 HDR（自动生成 SDR）`**：采用最大通道保色相影调映射自动生成 Display P3 纯 γ2.2 SDR 底图，支持 **`RCM DRT`**（默认）、`Reinhard`、`Clip`，并提供 `SDR 映射白点`、`RCM 适应亮度`、`黑白 SDR 底图` 与 `单通道亮度 GainMap` 选项。
  - **模式 2 — `手动 HDR + SDR`**：
    - **双输入端口连线**（调色页面节点图）：将 SDR 分支接入节点的可选绿色输入端口 `SDR Input`，点击 **导出 GainMap JPG** 即可一键导出。
    - **单输入两步采集**（时间线节点 / Multi Master / 调色版本切换工作流）：在 HDR 视图下点击 **采集 HDR**，切换到 SDR 视图后点击 **采集 SDR**，再点击 **导出 GainMap JPG**（或勾选 **采集 SDR 后自动导出**）。采集帧保存在进程级线程安全缓存中，切换调色版本或 Multi Master 视图不会丢失已采集的槽位。
    - 手动 SDR 输入支持 `Display P3 (G2.2)`、`Rec.709 (G2.4)`、`sRGB (G2.2)`（均为纯幂次 Gamma 曲线，自动映射至 Display P3 纯 γ2.2）。
- **独立只读“状态”分栏与画面中央状态/告警卡片**：通过 **状态** 分栏下的 4 个静态只读标签（`当前状态`、`最近文件`、`HDR 缓存`、`SDR 缓存`）实时展示进度与结果并自动刷新所有存活实例；采集/导出报错（红橙色卡片，停留 4.5 秒）与导出成功（翡翠绿色卡片，展示分辨率、体积、耗时、EXIF 项数与文件名，停留 3 秒）还会在画面正中央以 PQ 安全亮度清晰弹出，一旦切换帧/照片或调整调色即自动打断消失。
- **源照片 EXIF 保留与源文件名命名（全系 RAW + HEIC + JPEG）**：
  - 在达芬奇 Photo 页与 Color 页单照片节点自动读取源文件路径（`OfxImageEffectPropSrcFilePath`），内置静态链接 **Exiv2 v0.28.9**（启用 BMFF 与镜头库，原生支持 **DNG、CR3、ARW、RAF、NEF、CR2、ORF、RW2、PEF、SRW、HEIC/HEIF、AVIF、TIFF、JPEG** 及 Windows 中文/Unicode 路径）。
  - 自动执行 RAW → JPEG EXIF 清洗：剔除 RAW 内部像素布局/DNG 标定标签与旧缩略图，从 MakerNote 提取镜头名与 ISO 补全至标准字段，强制 `Orientation = 1` 防止二次旋转，写入 `ColorSpace = 65535 (Uncalibrated)` 与导出分辨率，经 `libultrahdr` 封装进输出 JPEG APP1 段。
  - 在 **保留源图 EXIF** 上方提供一行简短 **EXIF 状态** 摘要，并提供 **使用源文件名** 开关；时间线节点无法获取源路径或无可读取 EXIF 时自动置灰。
- **全静态链接、零外部运行依赖**：将内置定制版 `libultrahdr`（纯 γ2.2 `srgbOetf`/`srgbInvOetf`、`uhdr_enc_set_force_rgb_gainmap_metadata`、`UHDR_WRITE_XMP`、`UHDR_WRITE_ISO`，采用 API-1 编码路径且 HDR/SDR 均以 Display P3 编码、`use_base_cg=true`）、静态 `Exiv2 v0.28.9` 与静态 `libjpeg-turbo` 直接静态链接进每个 `.ofx` 二进制并隐藏内部符号（仅导出 `OfxGetNumberOfPlugins` 与 `OfxGetPlugin`）。
- **缩略图过滤与代理分辨率保护**：自动忽略达芬奇调色页面的节点/画廊小缩略图渲染，并在未开启 `允许代理分辨率` 时自动拦截一半/四分之一 `时间线代理分辨率` 下的误采集。

## 在 DaVinci Resolve 中使用

1. 安装 `HDRGainMapExporter_ZH.ofx.bundle`（中文版）、`HDRGainMapExporter.ofx.bundle`（英文版），或同时安装两个包，然后重启 DaVinci Resolve。
2. 进入 **调色（Color）** 页面，切换到 **时间线（Timeline）** 节点图（或片段节点），从特效库拖入 **OpenFX → HDR GainMap → HDR GainMap 导出器**。
3. 确认顶部菜单 **播放 → 时间线代理分辨率** 已设为 **完整（Full）**，以保证按完整时间线分辨率采集。
4. 通过 **选择目录...** 指定 **输出目录**（默认为 `桌面/HDRGainMap_Exports`），并选择 **工作模式**：
   - **仅 HDR（自动生成 SDR）**：将播放头停在目标帧，确认 **输入色彩空间** 与 **自动 SDR 影调映射** 参数，点击 **导出 GainMap JPG**。
   - **手动 HDR + SDR**：
     - *双分支节点图*：将 SDR 分支连到节点的 `SDR Input` 端口，设好 `SDR 输入空间`，点击 **导出 GainMap JPG**。
     - *调色版本 / Multi Master / 节点开关切换*：显示 HDR → **采集 HDR** → 切换至 SDR → **采集 SDR** → **导出 GainMap JPG**（或勾选 **采集 SDR 后自动导出**）。
5. 采集与导出完成后，**状态** 分栏会自动刷新已保存分辨率、文件大小、耗时与文件名；点击 **打开输出目录** 可直接在资源管理器 / 访达中查看导出的 `.uhdr.jpg` 文件。

## 参数说明

### 顶部操作区

| 参数 | 默认值 | 说明 |
| :--- | :--- | :--- |
| **工作模式** | `仅 HDR（自动生成 SDR）` | 选择自动生成 SDR，或手动采集 / 双输入端口模式。 |
| **采集 HDR** | 按钮 | 将当前画面采集至 HDR 内存缓存槽（`手动 HDR + SDR` 模式）。 |
| **采集 SDR** | 按钮 | 将当前画面采集至 SDR 内存缓存槽（`手动 HDR + SDR` 模式）。 |
| **导出 GainMap JPG** | 按钮 | 编码并写出 ISO 21496-1 / Ultra HDR GainMap JPEG 文件。 |
| **采集 SDR 后自动导出** | `关闭` | 当 HDR 缓存已有图像时，点击 **采集 SDR** 后立即自动导出。 |
| **清空缓存** | 按钮 | 释放内存中已缓存的 HDR 与 SDR 帧。 |

### 状态

| 参数 / 标签 | 默认值 | 说明 |
| :--- | :--- | :--- |
| **当前状态** | 只读 | 当前采集/导出状态、保存结果（分辨率、文件大小、耗时）或错误信息。 |
| **最近文件** | 只读 | 最近一次导出的 `.uhdr.jpg` 文件名（尚未导出时为 `-`）。 |
| **HDR 缓存** | 只读 | 已缓存 HDR 帧的分辨率与帧号（未采集时为 `空`）。 |
| **SDR 缓存** | 只读 | 已缓存 SDR 帧的分辨率与帧号（未采集时为 `空`）。 |
| **预览 SDR** | `关闭`（不持久化） | 在 HDR 直通与带左上角 HUD 徽章的色彩管理 SDR 预览间切换；`手动 HDR + SDR` 模式下需双输入端口同时连接才可用。 |
| **预览漫射白 (nits)** | `203` | SDR 预览映射至 HDR 输入空间的漫射白亮度（`50–400 nit`，ITU-R BT.2408）。**仅对预览生效**，不影响导出的 GainMap JPEG 文件。 |

### 输出设置

| 参数 | 默认值 | 说明 |
| :--- | :--- | :--- |
| **输出目录** | `桌面/HDRGainMap_Exports` | 导出目标文件夹（完整支持 UTF-8 / 中文路径）。 |
| **选择目录...** | 按钮 | 调用系统原生文件夹选择框（`IFileOpenDialog` / `NSOpenPanel`）。 |
| **打开输出目录** | 按钮 | 在资源管理器 / 访达中打开输出目录（若不存在则自动创建）。 |
| **使用源文件名** | `关闭` | 使用源照片文件名替代 `文件名前缀`（生效时自动置灰 `文件名前缀`）；时间线节点等无法获取源路径时自动置灰。 |
| **文件名前缀** | `GainMap` | 导出文件的基础前缀，输出扩展名固定为 `.uhdr.jpg`。 |
| **附加时间戳与帧号** | `开启` | 自动附加 `_YYYYMMDD_HHMMSS_f<帧号>`，防止覆盖历史导出。 |
| **EXIF 状态** | 只读 | 一行简短展示探测到的源图 EXIF 摘要（机型、焦距、光圈、快门、ISO 与项数）或不可用原因。 |
| **保留源图 EXIF** | `开启` | 将源照片（RAW/HEIC/JPEG）清洗后的拍摄元数据写入导出的 GainMap JPEG；无法获取源路径或无可读 EXIF 时自动置灰。 |
| **允许代理分辨率** | `关闭` | 关闭时（推荐），若当前 `RenderScale < 1.0x`（如一半/四分之一时间线代理分辨率）会拦截采集并在状态栏与画面中央弹出明确告警。 |

### 输入色彩空间

| 参数 | 默认值 | 说明 |
| :--- | :--- | :--- |
| **HDR 输入空间** | `BT.2020 PQ` | 进入本节点的 HDR 信号空间：`BT.2020 PQ` 或 `Display P3 PQ`。 |
| **BT.2020 -> P3 色域映射** | `ACES 1.3 压缩` | `BT.2020 PQ` 映射到 Display P3 PQ 的方式：`ACES 1.3 压缩` 或 `直接裁切 (Clip)`。 |
| **SDR 输入空间** | `Display P3 (G2.2)` | 手动 SDR 画面空间：`Display P3 (G2.2)`、`Rec.709 (G2.4)` 或 `sRGB (G2.2)`（纯幂次 Gamma）。 |

### 自动 SDR 影调映射

| 参数 | 默认值 | 说明 |
| :--- | :--- | :--- |
| **影调映射算法** | `RCM DRT` | 最大通道保色相曲线：`RCM DRT`、`Reinhard` 或 `Clip`。 |
| **SDR 映射白点 (nits)** | `120` | 自动 SDR 底图影调映射目标白点（10–1000 nit）；不影响 `libultrahdr` 203 nit SDR 基准。 |
| **RCM 适应亮度 (nits)** | `9.0` | `RCM DRT` 使用的中灰锚点适应亮度（0.01–30 nit）。 |
| **黑白 SDR 底图** | `关闭` | 按 BT.709 线性亮度将自动 SDR 底图去色为黑白，同时保留彩色 HDR；开启后自动关闭 `单通道亮度 GainMap` 并开启 `强制 RGB 元数据`。 |

### UltraHDR 编码选项（默认折叠）

| 参数 | 默认值 | 说明 |
| :--- | :--- | :--- |
| **JPEG 质量** | `95` | SDR 底图与 GainMap 的 JPEG 压缩质量（0–100）。 |
| **目标峰值亮度 (nits)** | `1000` | 目标 HDR 显示峰值亮度（203–10000 nit），同时作为 `RCM DRT` 的最大输入亮度。 |
| **GainMap 缩放倍数** | `1` | GainMap 降采样倍数（`1` = 原始分辨率，`2` = 宽高减半，最高 `128`）。 |
| **GainMap 编码 Gamma** | `1.0` | 应用于 GainMap 图像的编码 Gamma（0.1–10.0）。 |
| **单通道亮度 GainMap** | `关闭` | 输出单通道灰度 GainMap 以获取最广解码兼容性；与 `黑白 SDR 底图` 及 `强制 RGB 元数据` 互斥。 |
| **强制 RGB 元数据** | `关闭` | 即使各通道统计退化为一致，也强制写入三通道 ISO 21496-1 元数据。 |

### 关于（只读分栏，默认折叠）

| 标签 | 说明 |
| :--- | :--- |
| **版本** | 语义化版本号（`major.minor.bugfix`，从 `0.1.0` 起）。 |
| **构建号** | 精确到秒的构建时间戳（`YYYYMMDD-HHMMSS`，每次构建自动刷新）。 |
| **Git 提交** | 构建所对应的短 Git Commit 哈希（若存在未提交修改则附带 `-dirty` 后缀，鼠标悬停提示完整 40 位哈希）。 |
| **开源协议** | 本项目协议（`GNU GPL v3+`，完整协议位于插件包 `Contents/Resources/licenses/`）。 |
| **开源组件** | 内嵌开源库列表（`libultrahdr`、`Exiv2`、`OpenFX`、`libjpeg-turbo`）。 |
| **Gain Map 声明** | 来自 `libultrahdr` 的必需 Adobe Gain Map 合规声明。 |

## 编译指南

### Windows (x64)

环境要求：Visual Studio 2022 / 2026 Community（MSVC x64 + CMake + Ninja）。仓库已在 `third_party/prebuilt/win64/` 预置静态 `libjpeg-turbo`（`jpeg-static.lib`），也可通过第 1 个参数传入自定义目录（如 `C:\msvcinstalls`）。

```cmd
scripts\build_windows.bat
```

一次构建同时产出两个插件包：
- 英文版：`build-win64\HDRGainMapExporter.ofx.bundle`
- 简体中文版：`build-win64\HDRGainMapExporter_ZH.ofx.bundle`

将其中任意一个（或两个全部）`.ofx.bundle` 目录复制到以下位置即可供 DaVinci Resolve 加载：
```
C:\Program Files\Common Files\OFX\Plugins\
```

### macOS（Apple Silicon / Intel）

环境要求：Xcode Command Line Tools、`cmake`（`brew install cmake`）、可选 `ninja`，以及静态 `libjpeg-turbo`（自动搜索 `~/uhdr-deps/lib`、`/opt/homebrew/opt/jpeg-turbo/lib`、`/usr/local/opt/jpeg-turbo/lib`，或作为第 1 个参数传入）。

```bash
bash scripts/build_macos.sh
```

一次构建同时产出两个插件包：
- 英文版：`build-macos/HDRGainMapExporter.ofx.bundle`
- 简体中文版：`build-macos/HDRGainMapExporter_ZH.ofx.bundle`

安装其中一个或同时安装两个到 DaVinci Resolve：
```bash
sudo cp -R build-macos/HDRGainMapExporter.ofx.bundle /Library/OFX/Plugins/
sudo cp -R build-macos/HDRGainMapExporter_ZH.ofx.bundle /Library/OFX/Plugins/
```

### 独立 C++ 自测程序

两个平台的编译脚本均会自动构建并运行 `test_pipeline`，验证 ST.2084 PQ 往返精度、OFX 垂直翻转以及所有自动/手动 SDR 路径的 Ultra HDR 编码有效性。也可手动运行：

```cmd
build-win64\test_pipeline.exe
```

## 项目结构

- `src/build_info.h`、`cmake/version_config.h.in`、`cmake/generate_build_info.cmake`：统一的语义化版本号（`major.minor.bugfix`）及构建期秒级时间戳与 Git 提交哈希生成脚本。
- `src/i18n.h`：编译期中/英双语字符串表与独立插件标识符定义（`HDRGM_LANG_ZH=0|1`）。
- `src/plugin.h`、`src/plugin.cpp`：OpenFX 插件入口、参数界面、`isIdentity()` 透传、缩略图/代理保护、全实例状态同步与只读“关于”分栏。
- `src/color_pipeline.h`、`src/color_pipeline.cpp`：多线程 C++17 色彩管线（PQ EOTF/OETF、LUT 加速 SDR-to-HDR 预览色彩管理、Bradford 色适应矩阵、ACES 1.3 RGC、`RCM DRT` / `Reinhard` / `Clip`、RGBA1010102 与 RGBA8888 打包）。
- `src/exif_metadata.h`、`src/exif_metadata.cpp`：静态链接的 Exiv2 v0.28.9 元数据读取（含 Windows UTF-8 宽路径 BasicIo）、RAW → JPEG EXIF 清洗、简短状态摘要与 APP1 编码模块。
- `src/preview_overlay.h`、`src/preview_overlay.cpp`：分辨率自适应 PQ 线性光域 HUD 渲染模块（左上角 SDR 预览徽章、画面中央报错/成功卡片及用于自动打断的 16×16 稀疏 RGB 帧指纹）。
- `src/uhdr_exporter.h`、`src/uhdr_exporter.cpp`：API-1 `libultrahdr` 编码封装（含可选 EXIF APP1 写入）与 UTF-8 文件写入。
- `src/frame_cache.h`、`src/frame_cache.cpp`：进程级线程安全 HDR/SDR 单帧缓存（含源文件路径）与原子 `StatusSnapshot`。
- `src/file_dialog*`：Windows（`IFileOpenDialog` / `ShellExecuteW`）与 macOS（`NSOpenPanel` / `NSWorkspace`）原生文件夹选择与定位。
- `src/main_thread_dispatch*`：跨平台主界面线程派发器（Windows `HWND_MESSAGE`、macOS GCD 主队列）。
- `third_party/`：内置定制版 `libultrahdr`、裁剪版 `Exiv2 v0.28.9`、OpenFX 1.4 C++ Support 库及 Windows 静态 `libjpeg-turbo`。
- `LICENSE`、`NOTICE.md`、`THIRD_PARTY_NOTICES.md`：项目 GPL-3.0-or-later 协议、必需合规归属声明、`libultrahdr` 本地修改清单及第三方开源组件声明（构建时自动打包进每个 `.ofx.bundle/Contents/Resources/licenses/`）。
- `tests/test_pipeline.cpp`：独立 C++ 自测与 raw float32 命令行编码验证工具。

## 版本规范

本项目采用 **语义化版本号**（`major.minor.bugfix`，从 `0.1.0` 起），在 `CMakeLists.txt` 中统一维护。每次构建都会自动将以下信息写入二进制资源与插件底部的 **关于** 面板：
- **版本**：`major.minor.bugfix`（如 `0.1.0`）
- **构建号**：精确到秒的本地构建时间戳（`YYYYMMDD-HHMMSS`）
- **Git 提交**：构建源码对应的 Git Commit 哈希（若工作区存在未提交改动则标注 `-dirty`）

## 适用范围与限制

- **单帧导出**：当前版本聚焦于当前播放头位置的单帧采集与导出（批量多帧导出留待后续版本）。
- **色彩管理**：不依赖项目级 Resolve Color Management（RCM）或输出缩放，请确保进入本 OFX 节点的画面与所选的 `HDR 输入空间` / `SDR 输入空间` 一致。
- **元数据与编码规范**：HDR 与 SDR 双版本均以 Display P3 编码（`use_base_cg=true`），经 `libultrahdr` API-1 同时写入 ISO 21496-1 与 `hdrgm:` XMP 元数据。

## 开源协议与第三方合规声明

本项目采用 **[GNU General Public License v3.0 or later（GPL-3.0-or-later）](LICENSE)** 开源协议分发（`Copyright (c) 2026 HDR GainMap Exporter Contributors`），以兼容所有静态链接的第三方组件。

本项目引入并静态链接了多项第三方开源组件（`libultrahdr`、`Google image_io`、`modp_b64`、`Exiv2`、`OpenFX 1.4`、`libjpeg-turbo`）。每次构建都会自动将 `LICENSE`、`NOTICE.md` 与 `THIRD_PARTY_NOTICES.md` 打包至各插件包的 `Contents/Resources/licenses/` 目录中，以满足二进制分发的合规要求。

- This product includes Gain Map technology under license by Adobe.
- This software is based in part on the work of the Independent JPEG Group.

完整的 `libultrahdr` 本地修改披露（遵循 Apache-2.0 第 4(b) 条）与所有第三方开源协议原文请分别查阅 **[NOTICE.md](NOTICE.md)** 与 **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)**。
