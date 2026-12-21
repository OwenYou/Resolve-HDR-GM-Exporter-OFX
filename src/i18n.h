#pragma once

namespace hdrgm {
namespace i18n {

#if defined(HDRGM_LANG_ZH) && HDRGM_LANG_ZH
#define HDRGM_TR(en, zh) zh
#else
#define HDRGM_TR(en, zh) en
#endif

// Plugin identity (distinct identifier allows English & Chinese bundles to be installed side-by-side)
constexpr const char* kPluginIdentifier = HDRGM_TR(
    "com.hdrgm.GainMapExporter",
    "com.hdrgm.GainMapExporter.zh");
constexpr const char* kPluginName = HDRGM_TR(
    "HDR GainMap Exporter",
    "HDR GainMap 导出器");
constexpr const char* kPluginGrouping = "HDR GainMap";
constexpr const char* kPluginDescription = HDRGM_TR(
    "Capture timeline-resolution HDR (+ optional manual SDR) frames and export ISO 21496-1 / Ultra HDR GainMap JPEGs directly from DaVinci Resolve.",
    "在 DaVinci Resolve 中直接采集时间线分辨率 HDR（及可选手动调色 SDR）图像，并导出 ISO 21496-1 / Ultra HDR GainMap JPEG 文件。");

// Top-level controls
constexpr const char* kLabelMode = HDRGM_TR("Mode", "工作模式");
constexpr const char* kHintMode = HDRGM_TR(
    "HDR Only generates SDR automatically via tone mapping. Manual HDR + SDR uses either the optional SDR Input clip or the Capture HDR / Capture SDR buttons.",
    "“仅 HDR”通过影调映射自动生成 SDR 底图；“手动 HDR + SDR”支持节点双输入端口连线，或使用“采集 HDR / 采集 SDR”按钮分步采集。");
constexpr const char* kOptModeAutoSdr = HDRGM_TR("HDR Only (Auto SDR)", "仅 HDR（自动生成 SDR）");
constexpr const char* kOptModeManual = HDRGM_TR("Manual HDR + SDR", "手动 HDR + SDR");

constexpr const char* kLabelCaptureHdr = HDRGM_TR("Capture HDR", "采集 HDR");
constexpr const char* kHintCaptureHdr = HDRGM_TR(
    "Capture current frame into the HDR memory slot (Manual mode).",
    "将当前帧采集到 HDR 内存缓存槽（手动模式）。");

constexpr const char* kLabelCaptureSdr = HDRGM_TR("Capture SDR", "采集 SDR");
constexpr const char* kHintCaptureSdr = HDRGM_TR(
    "Capture current frame into the SDR memory slot (Manual mode).",
    "将当前帧采集到 SDR 内存缓存槽（手动模式）。");

constexpr const char* kLabelExport = HDRGM_TR("Export GainMap JPG", "导出 GainMap JPG");
constexpr const char* kHintExport = HDRGM_TR(
    "Encode and write an ISO 21496-1 / Ultra HDR GainMap JPEG to disk.",
    "将图像编码并保存为 ISO 21496-1 / Ultra HDR GainMap JPEG 文件。");

constexpr const char* kLabelAutoExportOnSdr = HDRGM_TR("Auto Export After Capture SDR", "采集 SDR 后自动导出");
constexpr const char* kShortAutoExportOnSdr = HDRGM_TR("Auto Export After SDR", "采 SDR 后导出");
constexpr const char* kHintAutoExportOnSdr = HDRGM_TR(
    "When HDR is already captured, clicking Capture SDR immediately exports the GainMap JPEG.",
    "当 HDR 已采集缓存时，点击“采集 SDR”后立即自动导出 GainMap JPEG。");

constexpr const char* kLabelClearCache = HDRGM_TR("Clear Cache", "清空缓存");
constexpr const char* kHintClearCache = HDRGM_TR(
    "Free cached HDR and SDR frames from memory.",
    "释放内存中已采集的 HDR 与 SDR 帧缓存。");

// Status group
constexpr const char* kGroupStatus = HDRGM_TR("Status", "状态");
constexpr const char* kLabelStatusState = HDRGM_TR("State", "当前状态");
constexpr const char* kHintStatusState = HDRGM_TR(
    "Current capture / export status.",
    "当前的采集 / 导出状态及结果信息。");

constexpr const char* kLabelStatusFile = HDRGM_TR("Last File", "最近文件");
constexpr const char* kLongStatusFile = HDRGM_TR("Last Exported File", "最近导出文件");
constexpr const char* kHintStatusFile = HDRGM_TR(
    "Filename of the most recent GainMap JPEG export.",
    "最近一次导出的 GainMap JPEG 文件名。");

constexpr const char* kLabelStatusHdr = HDRGM_TR("HDR Slot", "HDR 缓存");
constexpr const char* kLongStatusHdr = HDRGM_TR("Cached HDR Frame Slot", "已缓存 HDR 帧槽位");
constexpr const char* kHintStatusHdr = HDRGM_TR(
    "Resolution and frame index of the cached HDR slot.",
    "已缓存 HDR 帧的分辨率与帧号。");

constexpr const char* kLabelStatusSdr = HDRGM_TR("SDR Slot", "SDR 缓存");
constexpr const char* kLongStatusSdr = HDRGM_TR("Cached SDR Frame Slot", "已缓存 SDR 帧槽位");
constexpr const char* kHintStatusSdr = HDRGM_TR(
    "Resolution and frame index of the cached SDR slot.",
    "已缓存 SDR 帧的分辨率与帧号。");

// Preview controls in Status group
constexpr const char* kLabelPreviewSdr = HDRGM_TR("Preview SDR", "预览 SDR");
constexpr const char* kShortPreviewSdr = HDRGM_TR("Preview SDR", "预览 SDR");
constexpr const char* kLongPreviewSdr = HDRGM_TR("Preview SDR in HDR Space", "在 HDR 空间预览 SDR");
constexpr const char* kHintPreviewSdr = HDRGM_TR(
    "Toggle viewer between HDR passthrough (unchecked) and color-managed SDR preview (checked). "
    "In HDR Only mode, previews the software tone-mapped SDR result (Display P3 G2.2). "
    "In Manual HDR + SDR mode, available only when both HDR and SDR Input clips are connected.",
    "在 HDR 直通（未勾选）与色彩管理后的 SDR 预览（勾选）之间切换显示。仅 HDR 模式下预览软件影调映射生成的 SDR 预期效果（Display P3 G2.2）；手动 HDR + SDR 模式下仅当 HDR 与 SDR Input 双输入端口均连接时可用。");

constexpr const char* kLabelPreviewDiffuseWhite = HDRGM_TR("Preview White (nits)", "预览漫射白 (nits)");
constexpr const char* kShortPreviewDiffuseWhite = HDRGM_TR("Preview White", "预览漫射白");
constexpr const char* kLongPreviewDiffuseWhite = HDRGM_TR(
    "SDR Preview Diffuse White (nits, Preview Only)",
    "SDR 预览漫射白亮度 (nits，仅对预览生效)");
constexpr const char* kHintPreviewDiffuseWhite = HDRGM_TR(
    "Diffuse white luminance in nits (50..400, default 203 nits per ITU-R BT.2408) used to "
    "color-manage the SDR preview into the HDR input space. Preview only - does not affect "
    "exported GainMap JPEGs.",
    "用于将 SDR 预览画面色彩管理至 HDR 输入空间的漫射白亮度（50..400 nit，默认 203 nit，遵循 ITU-R BT.2408）。仅对预览生效，不影响导出的 GainMap JPEG 文件。");

// Output Settings group
constexpr const char* kGroupOutput = HDRGM_TR("Output Settings", "输出设置");
constexpr const char* kShortGroupOutput = HDRGM_TR("Output", "输出");

constexpr const char* kLabelOutputFolder = HDRGM_TR("Output Folder", "输出目录");
constexpr const char* kHintOutputFolder = HDRGM_TR(
    "Destination folder for exported .uhdr.jpg files. Leave empty to use Desktop/HDRGainMap_Exports.",
    "导出 .uhdr.jpg 文件的目标文件夹；留空则默认保存到桌面 HDRGainMap_Exports 文件夹。");

constexpr const char* kLabelBrowseFolder = HDRGM_TR("Browse Folder...", "选择目录...");
constexpr const char* kShortBrowseFolder = HDRGM_TR("Browse...", "选择目录...");
constexpr const char* kLongBrowseFolder = HDRGM_TR("Browse Output Folder", "选择输出目录");
constexpr const char* kHintBrowseFolder = HDRGM_TR(
    "Choose the output folder using the native OS dialog.",
    "使用系统原生文件夹选择框指定输出目录。");

constexpr const char* kLabelOpenFolder = HDRGM_TR("Open Output Folder", "打开输出目录");
constexpr const char* kShortOpenFolder = HDRGM_TR("Open Folder", "打开目录");
constexpr const char* kHintOpenFolder = HDRGM_TR(
    "Reveal the output folder in Explorer / Finder.",
    "在资源管理器 / 访达中打开输出目录。");

constexpr const char* kLabelUseSourceFilename = HDRGM_TR("Use Source Filename", "使用源文件名");
constexpr const char* kShortUseSourceFilename = HDRGM_TR("Source Name", "源文件名");
constexpr const char* kHintUseSourceFilename = HDRGM_TR(
    "Use the source photo's filename stem instead of Filename Prefix. Automatically disabled when DaVinci Resolve does not expose a source file path (e.g. Timeline node).",
    "使用源照片的文件名作为导出名称，替代“文件名前缀”。当达芬奇无法提供源文件路径时（例如挂在时间线节点上）自动置灰。");

constexpr const char* kLabelFilenamePrefix = HDRGM_TR("Filename Prefix", "文件名前缀");
constexpr const char* kShortFilenamePrefix = HDRGM_TR("Prefix", "前缀");
constexpr const char* kHintFilenamePrefix = HDRGM_TR(
    "Base filename prefix for exported files.",
    "导出文件的基础名称前缀。");

constexpr const char* kLabelAppendTimestamp = HDRGM_TR("Append Timestamp and Frame", "附加时间戳与帧号");
constexpr const char* kShortAppendTimestamp = HDRGM_TR("Timestamp", "时间戳");
constexpr const char* kHintAppendTimestamp = HDRGM_TR(
    "Append _YYYYMMDD_HHMMSS_f<frame> to prevent overwriting previous exports.",
    "自动附加 _YYYYMMDD_HHMMSS_f<帧号> 后缀，避免覆盖历史导出文件。");

constexpr const char* kLabelExifStatus = HDRGM_TR("EXIF Status", "EXIF 状态");
constexpr const char* kShortExifStatus = HDRGM_TR("EXIF", "EXIF");
constexpr const char* kHintExifStatus = HDRGM_TR(
    "Summary of readable EXIF metadata detected from the source photo.",
    "从源照片探测到的可读 EXIF 元数据摘要。");
constexpr const char* kDefaultExifStatus = HDRGM_TR(
    "Unavailable (no source path)",
    "不可用（未检测到源路径）");

constexpr const char* kLabelPreserveExif = HDRGM_TR("Preserve Source EXIF", "保留源图 EXIF");
constexpr const char* kShortPreserveExif = HDRGM_TR("Preserve EXIF", "保留 EXIF");
constexpr const char* kHintPreserveExif = HDRGM_TR(
    "Copy sanitized camera/lens/exposure/GPS EXIF from the source photo (RAW/DNG/CR3/ARW/RAF/NEF/HEIC/JPEG) into the exported GainMap JPEG. Orientation is reset to 1 and thumbnails/RAW layout tags are stripped. Automatically disabled when no readable EXIF is available.",
    "将源照片（RAW/DNG/CR3/ARW/RAF/NEF/HEIC/JPEG）的拍摄元数据（相机/镜头/曝光/GPS 等）清洗后写入导出的 GainMap JPEG（自动扶正方向为 1 并剔除旧缩略图与 RAW 内部标签）。当拿不到源路径或无可读取 EXIF 时自动置灰。");

constexpr const char* kLabelAllowProxy = HDRGM_TR("Allow Proxy Resolution", "允许代理分辨率");
constexpr const char* kShortAllowProxy = HDRGM_TR("Allow Proxy", "允许代理");
constexpr const char* kHintAllowProxy = HDRGM_TR(
    "When disabled (recommended), blocks capture if Playback > Timeline Proxy Resolution is Half or Quarter.",
    "关闭时（推荐），若“播放 -> 时间线代理分辨率”设为一半或四分之一将拦截采集，防止误出低分辨率图。");

// Input Color Spaces group
constexpr const char* kGroupColor = HDRGM_TR("Input Color Spaces", "输入色彩空间");
constexpr const char* kShortGroupColor = HDRGM_TR("Color Spaces", "色彩空间");

constexpr const char* kLabelHdrInputSpace = HDRGM_TR("HDR Input Space", "HDR 输入空间");
constexpr const char* kShortHdrInputSpace = HDRGM_TR("HDR Space", "HDR 空间");
constexpr const char* kHintHdrInputSpace = HDRGM_TR(
    "Color space & transfer function of the HDR input entering this node.",
    "进入本节点的 HDR 画面所使用的色域与传递函数。");

constexpr const char* kLabelGamutMapping = HDRGM_TR("BT.2020 -> P3 Gamut", "BT.2020 -> P3 色域映射");
constexpr const char* kShortGamutMapping = HDRGM_TR("Gamut Map", "色域映射");
constexpr const char* kLongGamutMapping = HDRGM_TR("BT.2020 to Display P3 Gamut Mapping", "BT.2020 到 Display P3 色域映射");
constexpr const char* kHintGamutMapping = HDRGM_TR(
    "How out-of-P3 colors from BT.2020 PQ are mapped into Display P3 PQ.",
    "将 BT.2020 PQ 中超出 Display P3 色域的颜色映射到 P3 的方式。");
constexpr const char* kOptGamutCompress = HDRGM_TR("ACES 1.3 Compress", "ACES 1.3 压缩");
constexpr const char* kOptGamutClip = HDRGM_TR("Clip", "直接裁切 (Clip)");

constexpr const char* kLabelSdrInputSpace = HDRGM_TR("SDR Input Space", "SDR 输入空间");
constexpr const char* kShortSdrInputSpace = HDRGM_TR("SDR Space", "SDR 空间");
constexpr const char* kLongSdrInputSpace = HDRGM_TR("Manual SDR Input Space", "手动 SDR 输入空间");
constexpr const char* kHintSdrInputSpace = HDRGM_TR(
    "Color space & pure power gamma of manually captured SDR frames (converted to Display P3 G2.2).",
    "手动采集或双输入 SDR 画面使用的色域与纯幂次 Gamma（将自动转换至 Display P3 G2.2）。");

// Auto SDR Tone Mapping group
constexpr const char* kGroupToneMap = HDRGM_TR("Auto SDR Tone Mapping", "自动 SDR 影调映射");
constexpr const char* kShortGroupToneMap = HDRGM_TR("Tone Mapping", "影调映射");

constexpr const char* kLabelToneMap = HDRGM_TR("Tone Mapping", "影调映射算法");
constexpr const char* kShortToneMap = HDRGM_TR("Tone Map", "影调映射");
constexpr const char* kLongToneMap = HDRGM_TR("SDR Tone Mapping Curve", "SDR 影调映射曲线");
constexpr const char* kHintToneMap = HDRGM_TR(
    "Max-channel hue-preserving tone curve for Auto SDR generation.",
    "用于自动生成 SDR 底图的最大通道保色相影调映射曲线。");

constexpr const char* kLabelSdrTmWhite = HDRGM_TR("SDR TM White (nits)", "SDR 映射白点 (nits)");
constexpr const char* kShortSdrTmWhite = HDRGM_TR("SDR White", "SDR 白点");
constexpr const char* kLongSdrTmWhite = HDRGM_TR("SDR Tone-Map White Point (nits)", "SDR 影调映射白点 (nits)");
constexpr const char* kHintSdrTmWhite = HDRGM_TR(
    "Target white level for the Auto SDR base tone map (default 120 nit). Does not alter libultrahdr's 203 nit gain map math.",
    "自动 SDR 底图影调映射的目标白点亮度（默认 120 nit），不改变 libultrahdr 203 nit GainMap 基准。");

constexpr const char* kLabelRcmAdaptation = HDRGM_TR("RCM Adaptation (nits)", "RCM 适应亮度 (nits)");
constexpr const char* kShortRcmAdaptation = HDRGM_TR("Adaptation", "适应亮度");
constexpr const char* kLongRcmAdaptation = HDRGM_TR("RCM DRT Mid-Anchor Adaptation (nits)", "RCM DRT 中灰锚点适应亮度 (nits)");
constexpr const char* kHintRcmAdaptation = HDRGM_TR(
    "Mid-anchor level in nits for RCM DRT tone mapping (0.01..30, default 9.0).",
    "RCM DRT 影调映射的中灰锚点亮度（0.01..30 nit，默认 9.0）。");

constexpr const char* kLabelBwSdr = HDRGM_TR("B&W SDR Base", "黑白 SDR 底图");
constexpr const char* kShortBwSdr = HDRGM_TR("B&W SDR", "黑白 SDR");
constexpr const char* kLongBwSdr = HDRGM_TR("B&W SDR Base (Color HDR)", "黑白 SDR 底图（彩色 HDR）");
constexpr const char* kHintBwSdr = HDRGM_TR(
    "Desaturate Auto SDR base to BT.709 linear luma greyscale while keeping full-color HDR. Automatically forces RGB metadata.",
    "将自动生成的 SDR 底图按 BT.709 线性亮度去色为黑白，同时保留彩色 HDR；启用后会自动开启“强制 RGB 元数据”。");

// UltraHDR Encoding group
constexpr const char* kGroupEncode = HDRGM_TR("UltraHDR Encoding", "UltraHDR 编码选项");
constexpr const char* kShortGroupEncode = HDRGM_TR("Encoding", "编码选项");
constexpr const char* kLongGroupEncode = HDRGM_TR("UltraHDR Encoding Options", "UltraHDR 编码选项");

constexpr const char* kLabelQuality = HDRGM_TR("JPEG Quality", "JPEG 质量");
constexpr const char* kShortQuality = HDRGM_TR("Quality", "质量");
constexpr const char* kHintQuality = HDRGM_TR(
    "JPEG compression quality (0..100) for both SDR base and gain map.",
    "SDR 底图与 GainMap 的 JPEG 压缩质量（0..100）。");

constexpr const char* kLabelPeakNits = HDRGM_TR("Target Peak (nits)", "目标峰值亮度 (nits)");
constexpr const char* kShortPeakNits = HDRGM_TR("Peak Nits", "峰值亮度");
constexpr const char* kLongPeakNits = HDRGM_TR("Target HDR Display Peak Brightness (nits)", "目标 HDR 显示峰值亮度 (nits)");
constexpr const char* kHintPeakNits = HDRGM_TR(
    "Target HDR display peak brightness in nits (203..10000, default 1000). Also used as Max Input for RCM DRT.",
    "目标 HDR 显示设备的峰值亮度（203..10000 nit，默认 1000），同时作为 RCM DRT 的最大输入亮度。");

constexpr const char* kLabelGainmapScale = HDRGM_TR("Gainmap Scale", "GainMap 缩放倍数");
constexpr const char* kShortGainmapScale = HDRGM_TR("GM Scale", "GM 缩放");
constexpr const char* kLongGainmapScale = HDRGM_TR("Gainmap Downscale Factor", "GainMap 下采样倍数");
constexpr const char* kHintGainmapScale = HDRGM_TR(
    "Gain map downscale factor (1 = full resolution, 2 = half width/height, etc.).",
    "GainMap 降采样倍数（1 = 原始分辨率，2 = 宽高减半，以此类推）。");

constexpr const char* kLabelGainmapGamma = HDRGM_TR("Gainmap Gamma", "GainMap 编码 Gamma");
constexpr const char* kShortGainmapGamma = HDRGM_TR("GM Gamma", "GM Gamma");
constexpr const char* kLongGainmapGamma = HDRGM_TR("Gainmap Encoding Gamma", "GainMap 编码 Gamma");
constexpr const char* kHintGainmapGamma = HDRGM_TR(
    "Encoding gamma applied to the gain map image (default 1.0).",
    "应用于 GainMap 图像的编码 Gamma（默认 1.0）。");

constexpr const char* kLabelMonoGainmap = HDRGM_TR("Mono Gainmap (1-ch)", "单通道亮度 GainMap");
constexpr const char* kShortMonoGainmap = HDRGM_TR("Mono GM", "单通道 GM");
constexpr const char* kLongMonoGainmap = HDRGM_TR("Single-Channel Luminance Gainmap", "单通道亮度 GainMap");
constexpr const char* kHintMonoGainmap = HDRGM_TR(
    "Encode a 1-channel greyscale gain map for widest decoder compatibility. Mutually exclusive with B&W SDR and Force RGB Metadata.",
    "编码单通道灰度 GainMap 以获得最广泛的解码器兼容性；与“黑白 SDR 底图”及“强制 RGB 元数据”互斥。");

constexpr const char* kLabelForceRgbMeta = HDRGM_TR("Force RGB Metadata", "强制 RGB 元数据");
constexpr const char* kShortForceRgbMeta = HDRGM_TR("Force RGB Meta", "强制 RGB");
constexpr const char* kLongForceRgbMeta = HDRGM_TR("Force 3-Channel ISO 21496-1 Metadata", "强制三通道 ISO 21496-1 元数据");
constexpr const char* kHintForceRgbMeta = HDRGM_TR(
    "Force 3-channel ISO 21496-1 metadata even when per-channel stats collapse (recommended for RGB gain maps with XMP enabled).",
    "即使各通道统计值退化为一致，也强制写入三通道 ISO 21496-1 元数据（启用 XMP 的 RGB GainMap 推荐开启）。");

// About group
constexpr const char* kGroupAbout = HDRGM_TR("About", "关于");

constexpr const char* kLabelAboutVersion = HDRGM_TR("Version", "版本");
constexpr const char* kHintAboutVersion = HDRGM_TR(
    "Semantic version following major.minor.bugfix.",
    "遵循 major.minor.bugfix 规则的语义化版本号。");

constexpr const char* kLabelAboutBuild = HDRGM_TR("Build", "构建号");
constexpr const char* kHintAboutBuildPrefix = HDRGM_TR(
    "Build timestamp (YYYYMMDD-HHMMSS, precise to second): ",
    "精确到秒的构建时间戳（YYYYMMDD-HHMMSS）：");

constexpr const char* kLabelAboutGitCommit = HDRGM_TR("Git Commit", "Git 提交");
constexpr const char* kHintAboutGitCommitPrefix = HDRGM_TR(
    "Git commit hash from which this binary was built: ",
    "本次构建所对应的 Git Commit 哈希：");

constexpr const char* kLabelAboutLicense = HDRGM_TR("License", "开源协议");
constexpr const char* kValAboutLicense = HDRGM_TR("GNU GPL v3+", "GNU GPL v3+");
constexpr const char* kHintAboutLicense = HDRGM_TR(
    "Copyright (c) 2026 HDR GainMap Exporter Contributors. Licensed under GNU GPL v3 or later (compatible with statically linked Exiv2 GPLv2+ and libultrahdr Apache-2.0/MIT). See LICENSE, NOTICE.md, and THIRD_PARTY_NOTICES.md in Contents/Resources/licenses/.",
    "Copyright (c) 2026 HDR GainMap Exporter Contributors。采用 GNU GPL v3 及以上开源协议发布（兼容静态链接的 Exiv2 GPLv2+ 与 libultrahdr Apache-2.0/MIT），完整协议与第三方声明见插件包 Contents/Resources/licenses/ 下的 LICENSE、NOTICE.md 与 THIRD_PARTY_NOTICES.md。");

constexpr const char* kLabelAboutThirdParty = HDRGM_TR("Third-Party", "开源组件");
constexpr const char* kValAboutThirdParty = "libultrahdr, Exiv2, OpenFX, libjpeg-turbo";
constexpr const char* kHintAboutThirdParty = HDRGM_TR(
    "Includes libultrahdr (Apache-2.0 / MIT), Google image_io (Apache-2.0), modp_b64 (BSD-3-Clause), Exiv2 (GPL-2.0-or-later), OpenFX 1.4 Support (BSD-3-Clause), and libjpeg-turbo (IJG / BSD-3-Clause / zlib). This software is based in part on the work of the Independent JPEG Group.",
    "内嵌开源组件：libultrahdr（Apache-2.0 / MIT）、Google image_io（Apache-2.0）、modp_b64（BSD-3-Clause）、Exiv2（GPL-2.0-or-later）、OpenFX 1.4 Support（BSD-3-Clause）与 libjpeg-turbo（IJG / BSD-3-Clause / zlib）。This software is based in part on the work of the Independent JPEG Group.");

constexpr const char* kLabelAboutGainMapNotice = HDRGM_TR("Gain Map Notice", "Gain Map 声明");
constexpr const char* kValAboutGainMapNotice =
    "This product includes Gain Map technology under license by Adobe.";
constexpr const char* kHintAboutGainMapNotice = HDRGM_TR(
    "Required attribution notice from libultrahdr (adobe-hdr-gain-map-license/NOTICE).",
    "来自 libultrahdr (adobe-hdr-gain-map-license/NOTICE) 的必需合规声明：本产品包含经 Adobe 许可的 Gain Map 技术。");

// Runtime status strings
constexpr const char* kStatusIdle = HDRGM_TR("Idle", "空闲");
constexpr const char* kStatusEmpty = HDRGM_TR("Empty", "空");
constexpr const char* kStatusCacheCleared = HDRGM_TR("Cache cleared", "缓存已清空");
constexpr const char* kStatusSavedPrefix = HDRGM_TR("Saved ", "已保存 ");
constexpr const char* kStatusExifSuffix = HDRGM_TR(", EXIF", ", 含 EXIF");
constexpr const char* kStatusErrorPrefix = HDRGM_TR("Error: ", "错误: ");
constexpr const char* kStatusProxyPrefix = HDRGM_TR(
    "Blocked: RenderScale ",
    "已拦截: 当前缩放 ");
constexpr const char* kStatusProxySuffix = HDRGM_TR(
    " - Set Proxy to Full, or check 'Allow Proxy Resolution'",
    " - 请切换完整代理分辨率，或在输出设置中勾选“允许代理分辨率”");
constexpr const char* kStatusReadPrimaryFail = HDRGM_TR("Failed to read primary frame buffer.", "读取主输入帧缓冲失败");
constexpr const char* kStatusCapturedHdrPrefix = HDRGM_TR("Captured HDR (", "已采集 HDR (");
constexpr const char* kStatusCapturedSdrPrefix = HDRGM_TR("Captured SDR (", "已采集 SDR (");
constexpr const char* kStatusSdrDisconnected = HDRGM_TR("SDR Input clip disconnected.", "SDR Input 端口未连接");
constexpr const char* kStatusReadSdrFail = HDRGM_TR("Failed to read SDR Input clip buffer.", "读取 SDR Input 帧缓冲失败");
constexpr const char* kStatusMismatchPrefix = HDRGM_TR("Mismatch: HDR ", "分辨率不匹配: HDR ");
constexpr const char* kStatusFolderUpdated = HDRGM_TR("Output folder updated", "输出目录已更新");
constexpr const char* kStatusOpenFolderFailPrefix = HDRGM_TR("Could not open folder: ", "无法打开目录: ");
constexpr const char* kStatusCapturingHdr = HDRGM_TR("Capturing HDR frame...", "正在采集 HDR...");
constexpr const char* kStatusCapturingSdrAndExport = HDRGM_TR("Capturing SDR & exporting...", "正在采集 SDR 并导出...");
constexpr const char* kStatusCapturingSdr = HDRGM_TR("Capturing SDR frame...", "正在采集 SDR...");
constexpr const char* kStatusExportAutoSdr = HDRGM_TR("Exporting (Auto SDR)...", "正在导出 (自动 SDR)...");
constexpr const char* kStatusExportDualWire = HDRGM_TR("Exporting (Dual-Input)...", "正在导出 (双输入)...");
constexpr const char* kStatusMissingHdr = HDRGM_TR("Missing HDR capture", "缺少 HDR 缓存");
constexpr const char* kStatusMissingSdr = HDRGM_TR("Missing SDR capture", "缺少 SDR 缓存");

constexpr const char* kFramePrefix = HDRGM_TR(" (f", " (第 ");
constexpr const char* kFrameSuffix = HDRGM_TR(")", " 帧)");

// Native folder picker dialog title
constexpr const char* kDialogTitleUtf8 = HDRGM_TR(
    "Select GainMap JPEG Output Folder",
    "选择 GainMap JPEG 输出目录");
#ifdef _WIN32
constexpr const wchar_t* kDialogTitleWide = HDRGM_TR(
    L"Select GainMap JPEG Output Folder",
    L"选择 GainMap JPEG 输出目录");
constexpr const wchar_t* kDispatchWindowClass = HDRGM_TR(
    L"HDRGainMapExporterOFX_MainThreadDispatch",
    L"HDRGainMapExporterOFX_ZH_MainThreadDispatch");
#endif

#undef HDRGM_TR

}  // namespace i18n
}  // namespace hdrgm
