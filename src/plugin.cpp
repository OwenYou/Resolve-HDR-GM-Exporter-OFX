#include "plugin.h"

#include "build_info.h"
#include "color_pipeline.h"
#include "exif_metadata.h"
#include "file_dialog.h"
#include "frame_cache.h"
#include "i18n.h"
#include "main_thread_dispatch.h"
#include "preview_overlay.h"
#include "uhdr_exporter.h"

#include "ofxImageEffectExt.h"
#include "ofxsImageEffect.h"
#include "ofxsMultiThread.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace {

// Plugin identity
constexpr const char* kPluginName = hdrgm::i18n::kPluginName;
constexpr const char* kPluginGrouping = hdrgm::i18n::kPluginGrouping;
constexpr const char* kPluginDescription = hdrgm::i18n::kPluginDescription;
constexpr const char* kPluginIdentifier = hdrgm::i18n::kPluginIdentifier;
constexpr int kPluginVersionMajor = hdrgm::build_info::kVersionMajor;
constexpr int kPluginVersionMinor = hdrgm::build_info::kVersionMinor;

// Optional secondary RGB input clip (exposed in eContextGeneral on Color page)
constexpr const char* kClipSdrInput = "SDR Input";

// Parameter script names
constexpr const char* kParamMode = "captureMode";
constexpr const char* kParamCaptureHdrBtn = "captureHdrBtn";
constexpr const char* kParamCaptureSdrBtn = "captureSdrBtn";
constexpr const char* kParamExportBtn = "exportBtn";
constexpr const char* kParamAutoExportOnSdr = "autoExportOnSdr";
constexpr const char* kParamClearCacheBtn = "clearCacheBtn";
constexpr const char* kParamStatusState = "statusState";
constexpr const char* kParamStatusFile = "statusFile";
constexpr const char* kParamStatusHdr = "statusHdr";
constexpr const char* kParamStatusSdr = "statusSdr";
constexpr const char* kParamPreviewSdr = "previewSdr";
constexpr const char* kParamPreviewDiffuseWhite = "previewDiffuseWhite";

#if defined(HDRGM_LANG_ZH) && HDRGM_LANG_ZH
constexpr bool kIsZhUi = true;
#else
constexpr bool kIsZhUi = false;
#endif

constexpr const char* kParamOutputFolder = "outputFolder";
constexpr const char* kParamBrowseFolderBtn = "browseFolderBtn";
constexpr const char* kParamOpenFolderBtn = "openFolderBtn";
constexpr const char* kParamUseSourceFilename = "useSourceFilename";
constexpr const char* kParamFilenamePrefix = "filenamePrefix";
constexpr const char* kParamAppendTimestamp = "appendTimestamp";
constexpr const char* kParamExifStatus = "exifStatus";
constexpr const char* kParamPreserveExif = "preserveExif";
constexpr const char* kParamAllowProxy = "allowProxyResolution";

constexpr const char* kParamHdrInputSpace = "hdrInputSpace";
constexpr const char* kParamGamutMapping = "gamutMapping";
constexpr const char* kParamSdrInputSpace = "sdrInputSpace";

constexpr const char* kParamToneMap = "toneMap";
constexpr const char* kParamSdrTmWhite = "sdrTmWhite";
constexpr const char* kParamRcmAdaptation = "rcmAdaptation";
constexpr const char* kParamBwSdr = "bwSdr";

constexpr const char* kParamQuality = "jpegQuality";
constexpr const char* kParamPeakNits = "peakNits";
constexpr const char* kParamGainmapScale = "gainmapScale";
constexpr const char* kParamGainmapGamma = "gainmapGamma";
constexpr const char* kParamMonoGainmap = "monoGainmap";
constexpr const char* kParamForceRgbMeta = "forceRgbMeta";

constexpr const char* kParamAboutVersion = "aboutVersion";
constexpr const char* kParamAboutBuild = "aboutBuild";
constexpr const char* kParamAboutGitCommit = "aboutGitCommit";
constexpr const char* kParamAboutLicense = "aboutLicense";
constexpr const char* kParamAboutThirdParty = "aboutThirdParty";
constexpr const char* kParamAboutGainMapNotice = "aboutGainMapNotice";

// Secret counter parameter bumped to invalidate DaVinci Resolve's frame cache on button click
constexpr const char* kParamTriggerNonce = "triggerNonce";

enum class CaptureMode : int {
    HdrOnlyAutoSdr = 0,
    ManualHdrAndSdr = 1,
};

enum class PendingOp : int {
    None = 0,
    CaptureHdr = 1,
    CaptureSdr = 2,
    ExportAutoSdr = 3,
    ExportDualWire = 4,
};

struct PendingRequest {
    PendingOp op = PendingOp::None;
    hdrgm::ExportConfig exportCfg;
    std::string outputPath;
    bool autoExportAfterSdr = false;
    bool allowProxyResolution = false;
};

int getChoiceValue(OFX::ChoiceParam* param) {
    int v = 0;
    if (param) {
        param->getValue(v);
    }
    return v;
}

int getChoiceValueAtTime(OFX::ChoiceParam* param, double time) {
    int v = 0;
    if (param) {
        param->getValueAtTime(time, v);
    }
    return v;
}

void setStringIfChanged(OFX::StringParam* param, const std::string& value) {
    if (!param) return;
    std::string current;
    param->getValue(current);
    if (current != value) {
        param->setValue(value);
    }
}

void setEnabledIfChanged(OFX::Param* param, bool enabled) {
    if (!param) return;
    if (param->getIsEnable() != enabled) {
        param->setEnabled(enabled);
    }
}

std::string sanitizeFilenameComponent(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char ch : raw) {
        if (ch < 32 || ch == '<' || ch == '>' || ch == ':' || ch == '"' ||
            ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    if (out.empty()) {
        return "GainMap";
    }
    return out;
}

std::string basenameFromPath(const std::string& path) {
    const size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

std::string formatAsciiHudFilename(const std::string& shortName) {
    if (shortName.empty()) {
        return "Saved Ultra HDR GainMap JPEG";
    }
    for (unsigned char ch : shortName) {
        if (ch < 0x20 || ch > 0x7E) {
            return "Saved GainMap JPEG (see Status bar for filename)";
        }
    }
    constexpr size_t kMaxChars = 56;
    if (shortName.size() <= kMaxChars) {
        return shortName;
    }
    return shortName.substr(0, 26) + "..." + shortName.substr(shortName.size() - 27);
}

hdrgm::FrameFingerprint computeOfxImageFingerprint(const OFX::Image* img) {
    if (!img) return {};
    const OfxRectI b = img->getBounds();
    const int w = b.x2 - b.x1;
    const int h = b.y2 - b.y1;
    if (w <= 0 || h <= 0) return {};
    const void* base = img->getPixelAddress(b.x1, b.y1);
    return hdrgm::computeFrameFingerprintRgba(base, img->getRowBytes(), w, h);
}

std::string buildOutputFilePath(
    const std::string& folderRaw,
    const std::string& prefixRaw,
    bool appendTimestamp,
    double frameTime) {
    std::string folder = folderRaw;
    while (!folder.empty() && (folder.back() == '/' || folder.back() == '\\')) {
        folder.pop_back();
    }
    if (folder.empty()) {
        folder = hdrgm::getDefaultOutputFolderUtf8();
    }

    const std::string prefix = sanitizeFilenameComponent(prefixRaw);
    std::ostringstream name;
    name << prefix;

    if (appendTimestamp) {
        const auto now = std::chrono::system_clock::now();
        const std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm localTm{};
#ifdef _WIN32
        localtime_s(&localTm, &tt);
#else
        localtime_r(&tt, &localTm);
#endif
        name << "_" << std::put_time(&localTm, "%Y%m%d_%H%M%S")
             << "_f" << static_cast<long long>(frameTime);
    }
    name << ".uhdr.jpg";

#ifdef _WIN32
    constexpr char kSep = '\\';
#else
    constexpr char kSep = '/';
#endif
    return folder + kSep + name.str();
}

void copyPassthroughImage(
    const OFX::Image* src,
    OFX::Image* dst,
    const OfxRectI& renderWindow) {
    if (!dst) return;
    const OfxRectI dstBounds = dst->getBounds();
    const int y1 = std::max(renderWindow.y1, dstBounds.y1);
    const int y2 = std::min(renderWindow.y2, dstBounds.y2);
    const int x1 = std::max(renderWindow.x1, dstBounds.x1);
    const int x2 = std::min(renderWindow.x2, dstBounds.x2);
    if (x1 >= x2 || y1 >= y2) return;

    const int width = x2 - x1;
    const size_t rowFloatBytes = static_cast<size_t>(width) * 4 * sizeof(float);

    if (src) {
        const OfxRectI srcBounds = src->getBounds();
        const bool sameSpan =
            (x1 >= srcBounds.x1 && x2 <= srcBounds.x2 &&
             y1 >= srcBounds.y1 && y2 <= srcBounds.y2);
        if (sameSpan) {
            for (int y = y1; y < y2; ++y) {
                const void* srcPtr = src->getPixelAddress(x1, y);
                void* dstPtr = dst->getPixelAddress(x1, y);
                if (srcPtr && dstPtr) {
                    std::memcpy(dstPtr, srcPtr, rowFloatBytes);
                }
            }
            return;
        }
    }

    for (int y = y1; y < y2; ++y) {
        float* dstRow = static_cast<float*>(dst->getPixelAddress(x1, y));
        if (!dstRow) continue;
        for (int x = x1; x < x2; ++x) {
            const float* srcPix =
                src ? static_cast<const float*>(src->getPixelAddress(x, y)) : nullptr;
            if (srcPix) {
                dstRow[0] = srcPix[0];
                dstRow[1] = srcPix[1];
                dstRow[2] = srcPix[2];
                dstRow[3] = srcPix[3];
            } else {
                dstRow[0] = 0.0f;
                dstRow[1] = 0.0f;
                dstRow[2] = 0.0f;
                dstRow[3] = 0.0f;
            }
            dstRow += 4;
        }
    }
}

void zeroImageRect(OFX::Image* dst, const OfxRectI& rect) {
    if (!dst) return;
    const OfxRectI dstBounds = dst->getBounds();
    const int y1 = std::max(rect.y1, dstBounds.y1);
    const int y2 = std::min(rect.y2, dstBounds.y2);
    const int x1 = std::max(rect.x1, dstBounds.x1);
    const int x2 = std::min(rect.x2, dstBounds.x2);
    if (x1 >= x2 || y1 >= y2) return;
    const size_t rowFloatBytes = static_cast<size_t>(x2 - x1) * 4 * sizeof(float);
    for (int y = y1; y < y2; ++y) {
        void* dstPtr = dst->getPixelAddress(x1, y);
        if (dstPtr) {
            std::memset(dstPtr, 0, rowFloatBytes);
        }
    }
}

void renderSdrPreviewToImage(
    const OFX::Image* inputImg,
    OFX::Image* dst,
    const OfxRectI& renderWindow,
    bool autoSdr,
    const hdrgm::PreviewConfig& previewCfg) {
    if (!dst || !inputImg) return;

    const OfxRectI dstBounds = dst->getBounds();
    const int y1 = std::max(renderWindow.y1, dstBounds.y1);
    const int y2 = std::min(renderWindow.y2, dstBounds.y2);
    const int x1 = std::max(renderWindow.x1, dstBounds.x1);
    const int x2 = std::min(renderWindow.x2, dstBounds.x2);
    if (x1 >= x2 || y1 >= y2) return;

    const OfxRectI srcBounds = inputImg->getBounds();
    const int ix1 = std::max(x1, srcBounds.x1);
    const int iy1 = std::max(y1, srcBounds.y1);
    const int ix2 = std::min(x2, srcBounds.x2);
    const int iy2 = std::min(y2, srcBounds.y2);

    if (ix1 > x1 || ix2 < x2 || iy1 > y1 || iy2 < y2) {
        zeroImageRect(dst, OfxRectI{x1, y1, x2, y2});
    }

    if (ix1 < ix2 && iy1 < iy2) {
        const void* srcPtr = inputImg->getPixelAddress(ix1, iy1);
        void* dstPtr = dst->getPixelAddress(ix1, iy1);
        if (srcPtr && dstPtr) {
            if (autoSdr) {
                hdrgm::renderAutoSdrPreviewRgba(
                    srcPtr, inputImg->getRowBytes(),
                    dstPtr, dst->getRowBytes(),
                    ix2 - ix1, iy2 - iy1,
                    previewCfg);
            } else {
                hdrgm::renderManualSdrPreviewRgba(
                    srcPtr, inputImg->getRowBytes(),
                    dstPtr, dst->getRowBytes(),
                    ix2 - ix1, iy2 - iy1,
                    previewCfg);
            }
        }
    }

    std::ostringstream detail;
    if (autoSdr) {
        detail << (previewCfg.color.bwSdr ? "Auto SDR (B&W)" : "Auto SDR")
               << " - P3 G2.2 @ "
               << static_cast<int>(std::lround(previewCfg.diffuseWhiteNits)) << " nits";
    } else {
        const char* sdrSpaceLabel = "P3 G2.2";
        switch (previewCfg.color.sdrInputSpace) {
            case hdrgm::SdrInputSpace::DisplayP3_Gamma22:
                sdrSpaceLabel = "P3 G2.2";
                break;
            case hdrgm::SdrInputSpace::Rec709_Gamma24:
                sdrSpaceLabel = "Rec.709 G2.4";
                break;
            case hdrgm::SdrInputSpace::sRGB_Gamma22:
                sdrSpaceLabel = "sRGB G2.2";
                break;
        }
        detail << "SDR Input - " << sdrSpaceLabel << " @ "
               << static_cast<int>(std::lround(previewCfg.diffuseWhiteNits)) << " nits";
    }

    void* dstBasePtr = dst->getPixelAddress(dstBounds.x1, dstBounds.y1);
    if (dstBasePtr) {
        hdrgm::drawSdrPreviewOverlayRgba(
            dstBasePtr,
            dst->getRowBytes(),
            hdrgm::OverlayRect{dstBounds.x1, dstBounds.y1, dstBounds.x2, dstBounds.y2},
            hdrgm::OverlayRect{renderWindow.x1, renderWindow.y1, renderWindow.x2, renderWindow.y2},
            /*bottomUp=*/true,
            "SDR PREVIEW (Plugin)",
            detail.str(),
            previewCfg.diffuseWhiteNits);
    }
}

std::shared_ptr<hdrgm::CapturedFrame> extractTopDownFrame(const OFX::Image* img, double time) {
    if (!img) return nullptr;
    const OfxRectI bounds = img->getBounds();
    const int width = bounds.x2 - bounds.x1;
    const int height = bounds.y2 - bounds.y1;
    if (width <= 0 || height <= 0) return nullptr;

    const void* basePtr = img->getPixelAddress(bounds.x1, bounds.y1);
    if (!basePtr) return nullptr;

    auto frame = std::make_shared<hdrgm::CapturedFrame>();
    frame->width = width;
    frame->height = height;
    frame->time = time;
    hdrgm::copyOfxRgbaToTopDownRgb(basePtr, img->getRowBytes(), width, height, frame->rgb);
    return frame;
}

struct LifeGuard {
    std::mutex mutex;
    bool alive = true;
};

class GainMapExporterPlugin;

struct LiveInstanceEntry {
    GainMapExporterPlugin* plugin = nullptr;
    std::shared_ptr<LifeGuard> guard;
};

std::mutex gInstancesMutex;
std::vector<LiveInstanceEntry> gLiveInstances;

class GainMapExporterPlugin : public OFX::ImageEffect {
public:
    explicit GainMapExporterPlugin(OfxImageEffectHandle handle);
    ~GainMapExporterPlugin() override;

    void render(const OFX::RenderArguments& args) override;
    bool isIdentity(
        const OFX::IsIdentityArguments& args,
        OFX::Clip*& identityClip,
        double& identityTime) override;
    void getClipPreferences(OFX::ClipPreferencesSetter& clipPreferences) override;
    void beginEdit() override;
    void changedParam(const OFX::InstanceChangedArgs& args, const std::string& paramName) override;
    void changedClip(const OFX::InstanceChangedArgs& args, const std::string& clipName) override;

    void refreshStatusFromMainThread();

private:
    int currentClipConnectionMask() const;
    void checkClipConnectionChange();
    bool hasUiParamDiff() const;
    void updateParamVisibilityAndEnabled();
    bool isPreviewAllowed(CaptureMode mode) const;
    bool isSdrPreviewActive() const;
    bool isSdrPreviewActiveAtTime(double time) const;
    void invalidatePreviewCache();
    bool hasStatusDiff() const;
    void applyStatusSnapshot();
    void syncStatusUi(const std::string& overrideMsg = {});
    std::string queryHostSourceFilePath() const;
    std::string resolveEffectiveSourcePath() const;
    hdrgm::SourceExifInfo getCachedSourceExif(const std::string& path) const;
    std::string resolveEffectivePrefix(const std::string& fallbackPrefix) const;
    static void refreshAllLiveInstancesOnMainThread();
    static void postStatusRefreshToMainThread();
    hdrgm::ExportConfig readExportConfig(double time) const;
    hdrgm::PreviewConfig readPreviewConfig(double time) const;
    void armRenderRequest(PendingRequest req);
    void triggerViewerAlert(
        hdrgm::OverlayAlertStyle style,
        const std::string& title,
        const std::string& line1,
        const std::string& line2,
        int durationMs = 4500);
    void clearViewerAlert();
    bool isViewerAlertActiveAtTime(double time);
    bool consumeExpiredViewerAlert();
    void updateAndDrawActiveAlert(
        const OFX::Image* src,
        const OFX::Image* sdrImg,
        OFX::Image* dst,
        const OFX::RenderArguments& args,
        const std::string& currentSrcPath);
    void handlePendingRequest(
        const OFX::Image* src,
        std::unique_ptr<OFX::Image>& sdrPreviewImg,
        const OFX::RenderArguments& args);
    hdrgm::ExportResult runExportSync(
        std::shared_ptr<const hdrgm::CapturedFrame> hdrFrame,
        std::shared_ptr<const hdrgm::CapturedFrame> sdrFrame,
        const hdrgm::ExportConfig& cfg,
        const std::string& outputPath);

    OFX::Clip* m_DstClip = nullptr;
    OFX::Clip* m_SrcClip = nullptr;
    OFX::Clip* m_SdrClip = nullptr;  // Only present in eContextGeneral

    OFX::ChoiceParam* m_Mode = nullptr;
    OFX::PushButtonParam* m_CaptureHdrBtn = nullptr;
    OFX::PushButtonParam* m_CaptureSdrBtn = nullptr;
    OFX::PushButtonParam* m_ExportBtn = nullptr;
    OFX::BooleanParam* m_AutoExportOnSdr = nullptr;
    OFX::PushButtonParam* m_ClearCacheBtn = nullptr;
    OFX::StringParam* m_StatusState = nullptr;
    OFX::StringParam* m_StatusFile = nullptr;
    OFX::StringParam* m_StatusHdr = nullptr;
    OFX::StringParam* m_StatusSdr = nullptr;
    OFX::BooleanParam* m_PreviewSdr = nullptr;
    OFX::DoubleParam* m_PreviewDiffuseWhite = nullptr;

    OFX::StringParam* m_OutputFolder = nullptr;
    OFX::BooleanParam* m_UseSourceFilename = nullptr;
    OFX::StringParam* m_FilenamePrefix = nullptr;
    OFX::BooleanParam* m_AppendTimestamp = nullptr;
    OFX::StringParam* m_ExifStatus = nullptr;
    OFX::BooleanParam* m_PreserveExif = nullptr;
    OFX::BooleanParam* m_AllowProxy = nullptr;

    OFX::ChoiceParam* m_HdrInputSpace = nullptr;
    OFX::ChoiceParam* m_GamutMapping = nullptr;
    OFX::ChoiceParam* m_SdrInputSpace = nullptr;

    OFX::ChoiceParam* m_ToneMap = nullptr;
    OFX::DoubleParam* m_SdrTmWhite = nullptr;
    OFX::DoubleParam* m_RcmAdaptation = nullptr;
    OFX::BooleanParam* m_BwSdr = nullptr;

    OFX::IntParam* m_Quality = nullptr;
    OFX::DoubleParam* m_PeakNits = nullptr;
    OFX::IntParam* m_GainmapScale = nullptr;
    OFX::DoubleParam* m_GainmapGamma = nullptr;
    OFX::BooleanParam* m_MonoGainmap = nullptr;
    OFX::BooleanParam* m_ForceRgbMeta = nullptr;

    OFX::IntParam* m_TriggerNonce = nullptr;

    std::mutex m_RequestMutex;
    PendingRequest m_Pending;
    std::atomic<int> m_LastObservedClipMask{-1};

    mutable std::mutex m_ExifCacheMutex;
    mutable bool m_ExifCacheInitialized = false;
    mutable std::string m_CachedExifPath;
    mutable hdrgm::SourceExifInfo m_CachedExifInfo;
    std::string m_LastRenderSourcePath;

    struct ViewerAlertState {
        bool active = false;
        hdrgm::OverlayAlertStyle style = hdrgm::OverlayAlertStyle::Error;
        std::string title;
        std::string line1;
        std::string line2;
        std::chrono::steady_clock::time_point expiresAt{};

        // Baseline frame/clip identity & sparse RGB fingerprint so switching frames/photos
        // or modifying the input image (e.g. adjusting color grading) immediately dismisses the card.
        bool hasBaseline = false;
        double baselineTime = 0.0;
        std::string baselineSrcPath;
        hdrgm::FrameFingerprint baselineSrcFp;
        hdrgm::FrameFingerprint baselineSdrFp;
    };
    mutable std::mutex m_AlertMutex;
    ViewerAlertState m_Alert;

    std::shared_ptr<LifeGuard> m_LifeGuard = std::make_shared<LifeGuard>();
};

GainMapExporterPlugin::GainMapExporterPlugin(OfxImageEffectHandle handle)
    : OFX::ImageEffect(handle) {
    m_DstClip = fetchClip(kOfxImageEffectOutputClipName);
    m_SrcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
    if (getContext() == OFX::eContextGeneral) {
        m_SdrClip = fetchClip(kClipSdrInput);
    }

    m_Mode = fetchChoiceParam(kParamMode);
    m_CaptureHdrBtn = fetchPushButtonParam(kParamCaptureHdrBtn);
    m_CaptureSdrBtn = fetchPushButtonParam(kParamCaptureSdrBtn);
    m_ExportBtn = fetchPushButtonParam(kParamExportBtn);
    m_AutoExportOnSdr = fetchBooleanParam(kParamAutoExportOnSdr);
    m_ClearCacheBtn = fetchPushButtonParam(kParamClearCacheBtn);
    m_StatusState = fetchStringParam(kParamStatusState);
    m_StatusFile = fetchStringParam(kParamStatusFile);
    m_StatusHdr = fetchStringParam(kParamStatusHdr);
    m_StatusSdr = fetchStringParam(kParamStatusSdr);
    m_PreviewSdr = fetchBooleanParam(kParamPreviewSdr);
    m_PreviewDiffuseWhite = fetchDoubleParam(kParamPreviewDiffuseWhite);

    m_OutputFolder = fetchStringParam(kParamOutputFolder);
    m_UseSourceFilename = fetchBooleanParam(kParamUseSourceFilename);
    m_FilenamePrefix = fetchStringParam(kParamFilenamePrefix);
    m_AppendTimestamp = fetchBooleanParam(kParamAppendTimestamp);
    m_ExifStatus = fetchStringParam(kParamExifStatus);
    m_PreserveExif = fetchBooleanParam(kParamPreserveExif);
    m_AllowProxy = fetchBooleanParam(kParamAllowProxy);

    m_HdrInputSpace = fetchChoiceParam(kParamHdrInputSpace);
    m_GamutMapping = fetchChoiceParam(kParamGamutMapping);
    m_SdrInputSpace = fetchChoiceParam(kParamSdrInputSpace);

    m_ToneMap = fetchChoiceParam(kParamToneMap);
    m_SdrTmWhite = fetchDoubleParam(kParamSdrTmWhite);
    m_RcmAdaptation = fetchDoubleParam(kParamRcmAdaptation);
    m_BwSdr = fetchBooleanParam(kParamBwSdr);

    m_Quality = fetchIntParam(kParamQuality);
    m_PeakNits = fetchDoubleParam(kParamPeakNits);
    m_GainmapScale = fetchIntParam(kParamGainmapScale);
    m_GainmapGamma = fetchDoubleParam(kParamGainmapGamma);
    m_MonoGainmap = fetchBooleanParam(kParamMonoGainmap);
    m_ForceRgbMeta = fetchBooleanParam(kParamForceRgbMeta);

    m_TriggerNonce = fetchIntParam(kParamTriggerNonce);

    hdrgm::tryEnsureMainThreadDispatcherIfGuiThread();

    bool startPoll = false;
    {
        std::lock_guard<std::mutex> lock(gInstancesMutex);
        startPoll = gLiveInstances.empty();
        gLiveInstances.push_back(LiveInstanceEntry{this, m_LifeGuard});
    }
    if (startPoll) {
        hdrgm::setMainThreadPollCallback(&GainMapExporterPlugin::refreshAllLiveInstancesOnMainThread, 150);
    }

    updateParamVisibilityAndEnabled();
    syncStatusUi();
}

GainMapExporterPlugin::~GainMapExporterPlugin() {
    {
        std::lock_guard<std::mutex> lock(m_LifeGuard->mutex);
        m_LifeGuard->alive = false;
    }
    bool stopPoll = false;
    {
        std::lock_guard<std::mutex> lock(gInstancesMutex);
        gLiveInstances.erase(
            std::remove_if(
                gLiveInstances.begin(),
                gLiveInstances.end(),
                [this](const LiveInstanceEntry& e) { return e.plugin == this; }),
            gLiveInstances.end());
        stopPoll = gLiveInstances.empty();
    }
    if (stopPoll) {
        hdrgm::setMainThreadPollCallback({}, 0);
    }
}

int GainMapExporterPlugin::currentClipConnectionMask() const {
    return ((m_SrcClip && m_SrcClip->isConnected()) ? 1 : 0) |
           ((m_SdrClip && m_SdrClip->isConnected()) ? 2 : 0);
}

void GainMapExporterPlugin::checkClipConnectionChange() {
    const int mask = currentClipConnectionMask();
    const int prev = m_LastObservedClipMask.exchange(mask, std::memory_order_acq_rel);
    if (prev != mask) {
        postStatusRefreshToMainThread();
    }
}

bool GainMapExporterPlugin::isPreviewAllowed(CaptureMode mode) const {
    const bool hdrConnected = (m_SrcClip && m_SrcClip->isConnected());
    if (!hdrConnected) {
        return false;
    }
    if (mode == CaptureMode::HdrOnlyAutoSdr) {
        return true;
    }
    return (m_SdrClip && m_SdrClip->isConnected());
}

bool GainMapExporterPlugin::isSdrPreviewActive() const {
    if (!m_PreviewSdr || !m_PreviewSdr->getValue()) {
        return false;
    }
    const auto mode = static_cast<CaptureMode>(getChoiceValue(m_Mode));
    return isPreviewAllowed(mode);
}

bool GainMapExporterPlugin::isSdrPreviewActiveAtTime(double time) const {
    if (!m_PreviewSdr) {
        return false;
    }
    bool previewOn = false;
    m_PreviewSdr->getValueAtTime(time, previewOn);
    if (!previewOn) {
        return false;
    }
    const auto mode = static_cast<CaptureMode>(getChoiceValueAtTime(m_Mode, time));
    return isPreviewAllowed(mode);
}

void GainMapExporterPlugin::invalidatePreviewCache() {
    if (!m_TriggerNonce) return;
    const int nextNonce = (m_TriggerNonce->getValue() + 1) & 0x7FFFFFFF;
    m_TriggerNonce->setValue(nextNonce);
}

bool GainMapExporterPlugin::hasUiParamDiff() const {
    const auto mode = static_cast<CaptureMode>(getChoiceValue(m_Mode));
    const bool isAutoSdr = (mode == CaptureMode::HdrOnlyAutoSdr);
    const bool isManual = !isAutoSdr;
    const bool sdrClipConnected = (m_SdrClip && m_SdrClip->isConnected());
    const bool previewAllowed = isPreviewAllowed(mode);

    const std::string srcPath = resolveEffectiveSourcePath();
    const bool hasSourceFilename = !hdrgm::extractFilenameStemUtf8(srcPath).empty();
    const bool useSourceNameActive =
        hasSourceFilename && m_UseSourceFilename && m_UseSourceFilename->getValue();
    const hdrgm::SourceExifInfo exifInfo = getCachedSourceExif(srcPath);

    const auto hdrSpace = static_cast<hdrgm::HdrInputSpace>(getChoiceValue(m_HdrInputSpace));
    const auto toneMap = static_cast<hdrgm::ToneMapAlgorithm>(getChoiceValue(m_ToneMap));
    const bool monoGainmap = m_MonoGainmap->getValue();

    auto enabledDiffers = [](const OFX::Param* param, bool expected) {
        return param && (param->getIsEnable() != expected);
    };

    if (!previewAllowed && m_PreviewSdr && m_PreviewSdr->getValue()) {
        return true;
    }
    return enabledDiffers(m_PreviewSdr, previewAllowed) ||
           enabledDiffers(m_PreviewDiffuseWhite, previewAllowed) ||
           enabledDiffers(m_CaptureHdrBtn, isManual) ||
           enabledDiffers(m_CaptureSdrBtn, isManual) ||
           enabledDiffers(m_AutoExportOnSdr, isManual && !sdrClipConnected) ||
           enabledDiffers(m_UseSourceFilename, hasSourceFilename) ||
           enabledDiffers(m_FilenamePrefix, !useSourceNameActive) ||
           enabledDiffers(m_PreserveExif, exifInfo.available) ||
           enabledDiffers(m_SdrInputSpace, isManual) ||
           enabledDiffers(m_GamutMapping, hdrSpace == hdrgm::HdrInputSpace::BT2020_PQ) ||
           enabledDiffers(m_ToneMap, isAutoSdr) ||
           enabledDiffers(m_SdrTmWhite, isAutoSdr) ||
           enabledDiffers(m_RcmAdaptation, isAutoSdr && toneMap == hdrgm::ToneMapAlgorithm::RcmDrt) ||
           enabledDiffers(m_BwSdr, isAutoSdr && !monoGainmap) ||
           enabledDiffers(m_ForceRgbMeta, !monoGainmap);
}

void GainMapExporterPlugin::updateParamVisibilityAndEnabled() {
    m_LastObservedClipMask.store(currentClipConnectionMask(), std::memory_order_release);

    const auto mode = static_cast<CaptureMode>(getChoiceValue(m_Mode));
    const bool isAutoSdr = (mode == CaptureMode::HdrOnlyAutoSdr);
    const bool isManual = !isAutoSdr;
    const bool sdrClipConnected = (m_SdrClip && m_SdrClip->isConnected());
    const bool previewAllowed = isPreviewAllowed(mode);

    const std::string srcPath = resolveEffectiveSourcePath();
    const bool hasSourceFilename = !hdrgm::extractFilenameStemUtf8(srcPath).empty();
    const bool useSourceNameActive =
        hasSourceFilename && m_UseSourceFilename && m_UseSourceFilename->getValue();
    const hdrgm::SourceExifInfo exifInfo = getCachedSourceExif(srcPath);

    const auto hdrSpace = static_cast<hdrgm::HdrInputSpace>(getChoiceValue(m_HdrInputSpace));
    const auto toneMap = static_cast<hdrgm::ToneMapAlgorithm>(getChoiceValue(m_ToneMap));
    const bool monoGainmap = m_MonoGainmap->getValue();

    // Auto-fallback to HDR passthrough whenever SDR preview is unavailable (e.g. Manual mode
    // without both HDR and SDR Input clips connected).
    if (!previewAllowed && m_PreviewSdr && m_PreviewSdr->getValue()) {
        m_PreviewSdr->setValue(false);
    }
    setEnabledIfChanged(m_PreviewSdr, previewAllowed);
    setEnabledIfChanged(m_PreviewDiffuseWhite, previewAllowed);

    // Manual capture buttons: useful when Manual mode is active and secondary clip is not wired
    setEnabledIfChanged(m_CaptureHdrBtn, isManual);
    setEnabledIfChanged(m_CaptureSdrBtn, isManual);
    setEnabledIfChanged(m_AutoExportOnSdr, isManual && !sdrClipConnected);
    setEnabledIfChanged(m_SdrInputSpace, isManual);

    // Source filename & EXIF controls: automatically disabled when unavailable
    setEnabledIfChanged(m_UseSourceFilename, hasSourceFilename);
    setEnabledIfChanged(m_FilenamePrefix, !useSourceNameActive);
    setEnabledIfChanged(m_PreserveExif, exifInfo.available);

    // Gamut mapping only applies to BT.2020 PQ -> Display P3 PQ
    setEnabledIfChanged(m_GamutMapping, hdrSpace == hdrgm::HdrInputSpace::BT2020_PQ);

    // Auto SDR Tone Mapping controls
    setEnabledIfChanged(m_ToneMap, isAutoSdr);
    setEnabledIfChanged(m_SdrTmWhite, isAutoSdr);
    setEnabledIfChanged(m_RcmAdaptation, isAutoSdr && toneMap == hdrgm::ToneMapAlgorithm::RcmDrt);
    setEnabledIfChanged(m_BwSdr, isAutoSdr && !monoGainmap);

    // Encoding flags mutual exclusion
    setEnabledIfChanged(m_ForceRgbMeta, !monoGainmap);
}

bool GainMapExporterPlugin::hasStatusDiff() const {
    const hdrgm::StatusSnapshot snap = hdrgm::FrameCache::instance().getStatusSnapshot();
    const hdrgm::SourceExifInfo exifInfo = getCachedSourceExif(resolveEffectiveSourcePath());
    auto differs = [](OFX::StringParam* param, const std::string& expected) {
        if (!param) return false;
        std::string current;
        param->getValue(current);
        return current != expected;
    };
    return differs(m_StatusState, snap.state) ||
           differs(m_StatusFile, snap.lastFile) ||
           differs(m_StatusHdr, snap.hdrSlot) ||
           differs(m_StatusSdr, snap.sdrSlot) ||
           differs(m_ExifStatus, exifInfo.statusSummary);
}

void GainMapExporterPlugin::applyStatusSnapshot() {
    const hdrgm::StatusSnapshot snap = hdrgm::FrameCache::instance().getStatusSnapshot();
    const hdrgm::SourceExifInfo exifInfo = getCachedSourceExif(resolveEffectiveSourcePath());
    setStringIfChanged(m_StatusState, snap.state);
    setStringIfChanged(m_StatusFile, snap.lastFile);
    setStringIfChanged(m_StatusHdr, snap.hdrSlot);
    setStringIfChanged(m_StatusSdr, snap.sdrSlot);
    setStringIfChanged(m_ExifStatus, exifInfo.statusSummary);
}

void GainMapExporterPlugin::refreshStatusFromMainThread() {
    try {
        const bool statusDiff = hasStatusDiff();
        const bool uiDiff = hasUiParamDiff();
        const bool alertExpired = consumeExpiredViewerAlert();
        if (!statusDiff && !uiDiff && !alertExpired) {
            return;
        }
        beginEditBlock("Status");
        if (statusDiff) {
            applyStatusSnapshot();
        }
        if (uiDiff) {
            updateParamVisibilityAndEnabled();
        }
        if (alertExpired) {
            invalidatePreviewCache();
        }
        endEditBlock();
    } catch (...) {
        // Never allow host parameter exceptions to escape the GUI message loop.
    }
}

void GainMapExporterPlugin::triggerViewerAlert(
    hdrgm::OverlayAlertStyle style,
    const std::string& title,
    const std::string& line1,
    const std::string& line2,
    int durationMs) {
    std::lock_guard<std::mutex> lock(m_AlertMutex);
    m_Alert.active = true;
    m_Alert.style = style;
    m_Alert.title = title;
    m_Alert.line1 = line1;
    m_Alert.line2 = line2;
    m_Alert.expiresAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(durationMs);
    m_Alert.hasBaseline = false;
    m_Alert.baselineTime = 0.0;
    m_Alert.baselineSrcPath.clear();
    m_Alert.baselineSrcFp = hdrgm::FrameFingerprint{};
    m_Alert.baselineSdrFp = hdrgm::FrameFingerprint{};
}

void GainMapExporterPlugin::clearViewerAlert() {
    std::lock_guard<std::mutex> lock(m_AlertMutex);
    m_Alert.active = false;
    m_Alert.hasBaseline = false;
}

bool GainMapExporterPlugin::isViewerAlertActiveAtTime(double time) {
    std::lock_guard<std::mutex> lock(m_AlertMutex);
    if (!m_Alert.active) {
        return false;
    }
    if (std::chrono::steady_clock::now() >= m_Alert.expiresAt) {
        m_Alert.active = false;
        m_Alert.hasBaseline = false;
        return false;
    }
    if (m_Alert.hasBaseline && std::fabs(time - m_Alert.baselineTime) > 1e-4) {
        // User scrubbed/switched to a different frame: immediately interrupt the overlay.
        m_Alert.active = false;
        m_Alert.hasBaseline = false;
        return false;
    }
    return true;
}

bool GainMapExporterPlugin::consumeExpiredViewerAlert() {
    std::lock_guard<std::mutex> lock(m_AlertMutex);
    if (m_Alert.active && std::chrono::steady_clock::now() >= m_Alert.expiresAt) {
        m_Alert.active = false;
        m_Alert.hasBaseline = false;
        return true;
    }
    return false;
}

void GainMapExporterPlugin::updateAndDrawActiveAlert(
    const OFX::Image* src,
    const OFX::Image* sdrImg,
    OFX::Image* dst,
    const OFX::RenderArguments& args,
    const std::string& currentSrcPath) {
    if (!dst) return;

    {
        std::lock_guard<std::mutex> lock(m_AlertMutex);
        if (!m_Alert.active) {
            return;
        }
        if (std::chrono::steady_clock::now() >= m_Alert.expiresAt) {
            m_Alert.active = false;
            m_Alert.hasBaseline = false;
            return;
        }
    }

    const hdrgm::FrameFingerprint curSrcFp = computeOfxImageFingerprint(src);
    const hdrgm::FrameFingerprint curSdrFp = computeOfxImageFingerprint(sdrImg);

    hdrgm::OverlayAlertStyle style = hdrgm::OverlayAlertStyle::Error;
    std::string title, line1, line2;
    {
        std::lock_guard<std::mutex> lock(m_AlertMutex);
        if (!m_Alert.active || std::chrono::steady_clock::now() >= m_Alert.expiresAt) {
            m_Alert.active = false;
            m_Alert.hasBaseline = false;
            return;
        }

        if (!m_Alert.hasBaseline) {
            m_Alert.hasBaseline = true;
            m_Alert.baselineTime = args.time;
            m_Alert.baselineSrcPath = currentSrcPath;
            m_Alert.baselineSrcFp = curSrcFp;
            m_Alert.baselineSdrFp = curSdrFp;
        } else {
            const bool timeChanged = std::fabs(args.time - m_Alert.baselineTime) > 1e-4;
            const bool pathChanged = (currentSrcPath != m_Alert.baselineSrcPath);
            const bool srcPixelsChanged =
                hdrgm::frameFingerprintChanged(m_Alert.baselineSrcFp, curSrcFp);
            const bool sdrPixelsChanged =
                (m_Alert.baselineSdrFp.valid() && curSdrFp.valid() &&
                 hdrgm::frameFingerprintChanged(m_Alert.baselineSdrFp, curSdrFp));

            if (timeChanged || pathChanged || srcPixelsChanged || sdrPixelsChanged) {
                // User switched to another frame/clip or modified grading: interrupt alert immediately.
                m_Alert.active = false;
                m_Alert.hasBaseline = false;
                return;
            }
        }

        style = m_Alert.style;
        title = m_Alert.title;
        line1 = m_Alert.line1;
        line2 = m_Alert.line2;
    }

    const OfxRectI dstBounds = dst->getBounds();
    void* dstBasePtr = dst->getPixelAddress(dstBounds.x1, dstBounds.y1);
    if (!dstBasePtr) return;

    float diffuseWhite = 203.0f;
    if (m_PreviewDiffuseWhite) {
        diffuseWhite = static_cast<float>(m_PreviewDiffuseWhite->getValueAtTime(args.time));
    }
    hdrgm::drawCenterAlertOverlayRgba(
        dstBasePtr,
        dst->getRowBytes(),
        hdrgm::OverlayRect{dstBounds.x1, dstBounds.y1, dstBounds.x2, dstBounds.y2},
        hdrgm::OverlayRect{args.renderWindow.x1, args.renderWindow.y1, args.renderWindow.x2, args.renderWindow.y2},
        /*bottomUp=*/true,
        title,
        line1,
        line2,
        diffuseWhite,
        style);
}

std::string GainMapExporterPlugin::queryHostSourceFilePath() const {
    std::string path = getPropertySet().propGetString(kOfxImageEffectPropSrcFilePath, 0, false);
    if (!path.empty()) {
        return path;
    }
    std::lock_guard<std::mutex> lock(m_ExifCacheMutex);
    return m_LastRenderSourcePath;
}

std::string GainMapExporterPlugin::resolveEffectiveSourcePath() const {
    std::string path = queryHostSourceFilePath();
    if (!path.empty()) {
        return path;
    }
    const auto mode = static_cast<CaptureMode>(getChoiceValue(m_Mode));
    const bool sdrClipConnected = (m_SdrClip && m_SdrClip->isConnected());
    if (mode == CaptureMode::ManualHdrAndSdr && !sdrClipConnected) {
        if (auto hdrSlot = hdrgm::FrameCache::instance().getHdr()) {
            if (!hdrSlot->sourceFilePath.empty()) {
                return hdrSlot->sourceFilePath;
            }
        }
    }
    return {};
}

hdrgm::SourceExifInfo GainMapExporterPlugin::getCachedSourceExif(const std::string& path) const {
    {
        std::lock_guard<std::mutex> lock(m_ExifCacheMutex);
        if (m_ExifCacheInitialized && m_CachedExifPath == path) {
            return m_CachedExifInfo;
        }
    }
    hdrgm::SourceExifInfo info = hdrgm::inspectSourceExif(path, kIsZhUi);
    {
        std::lock_guard<std::mutex> lock(m_ExifCacheMutex);
        m_CachedExifPath = path;
        m_CachedExifInfo = info;
        m_ExifCacheInitialized = true;
    }
    return info;
}

std::string GainMapExporterPlugin::resolveEffectivePrefix(const std::string& fallbackPrefix) const {
    if (m_UseSourceFilename && m_UseSourceFilename->getValue()) {
        const std::string stem = hdrgm::extractFilenameStemUtf8(resolveEffectiveSourcePath());
        if (!stem.empty()) {
            return stem;
        }
    }
    return fallbackPrefix;
}

void GainMapExporterPlugin::syncStatusUi(const std::string& overrideMsg) {
    if (!overrideMsg.empty()) {
        hdrgm::FrameCache::instance().setLastStatus(overrideMsg);
    }
    applyStatusSnapshot();
}

void GainMapExporterPlugin::refreshAllLiveInstancesOnMainThread() {
    std::vector<LiveInstanceEntry> snapshot;
    {
        std::lock_guard<std::mutex> lock(gInstancesMutex);
        snapshot = gLiveInstances;
    }
    for (const auto& entry : snapshot) {
        if (!entry.plugin || !entry.guard) {
            continue;
        }
        std::lock_guard<std::mutex> lock(entry.guard->mutex);
        if (!entry.guard->alive) {
            continue;
        }
        entry.plugin->refreshStatusFromMainThread();
    }
}

void GainMapExporterPlugin::postStatusRefreshToMainThread() {
    {
        std::lock_guard<std::mutex> lock(gInstancesMutex);
        if (gLiveInstances.empty()) {
            return;
        }
    }
    hdrgm::postToMainThread(&GainMapExporterPlugin::refreshAllLiveInstancesOnMainThread);
}

hdrgm::ExportConfig GainMapExporterPlugin::readExportConfig(double time) const {
    hdrgm::ExportConfig cfg;
    cfg.color.hdrInputSpace = static_cast<hdrgm::HdrInputSpace>(getChoiceValueAtTime(m_HdrInputSpace, time));
    cfg.color.sdrInputSpace = static_cast<hdrgm::SdrInputSpace>(getChoiceValueAtTime(m_SdrInputSpace, time));
    cfg.color.gamutMapping = static_cast<hdrgm::GamutMapping>(getChoiceValueAtTime(m_GamutMapping, time));
    cfg.color.toneMap = static_cast<hdrgm::ToneMapAlgorithm>(getChoiceValueAtTime(m_ToneMap, time));
    cfg.color.peakNits = static_cast<float>(m_PeakNits->getValueAtTime(time));
    cfg.color.sdrTmWhiteNits = static_cast<float>(m_SdrTmWhite->getValueAtTime(time));
    cfg.color.rcmAdaptation = static_cast<float>(m_RcmAdaptation->getValueAtTime(time));
    cfg.color.bwSdr = m_BwSdr->getValueAtTime(time);
    cfg.color.monoGainmap = m_MonoGainmap->getValueAtTime(time);

    cfg.quality = m_Quality->getValueAtTime(time);
    cfg.gainmapScale = m_GainmapScale->getValueAtTime(time);
    cfg.gainmapGamma = static_cast<float>(m_GainmapGamma->getValueAtTime(time));
    cfg.forceRgbMetadata = m_ForceRgbMeta->getValueAtTime(time);

    if (m_PreserveExif && m_PreserveExif->getValueAtTime(time)) {
        const std::string srcPath = resolveEffectiveSourcePath();
        const hdrgm::SourceExifInfo exifInfo = getCachedSourceExif(srcPath);
        if (exifInfo.available) {
            cfg.preserveExif = true;
            cfg.exifSourcePath = srcPath;
        }
    }
    return cfg;
}

hdrgm::PreviewConfig GainMapExporterPlugin::readPreviewConfig(double time) const {
    hdrgm::PreviewConfig cfg;
    cfg.color = readExportConfig(time).color;
    if (m_PreviewDiffuseWhite) {
        cfg.diffuseWhiteNits = static_cast<float>(m_PreviewDiffuseWhite->getValueAtTime(time));
    }
    return cfg;
}

void GainMapExporterPlugin::armRenderRequest(PendingRequest req) {
    {
        std::lock_guard<std::mutex> lock(m_RequestMutex);
        m_Pending = std::move(req);
    }
    // Bump hidden parameter so DaVinci Resolve invalidates its frame cache and invokes isIdentity() -> render().
    const int nextNonce = (m_TriggerNonce->getValue() + 1) & 0x7FFFFFFF;
    m_TriggerNonce->setValue(nextNonce);
}

hdrgm::ExportResult GainMapExporterPlugin::runExportSync(
    std::shared_ptr<const hdrgm::CapturedFrame> hdrFrame,
    std::shared_ptr<const hdrgm::CapturedFrame> sdrFrame,
    const hdrgm::ExportConfig& cfg,
    const std::string& outputPath) {
    const std::string shortName = basenameFromPath(outputPath);
    const float* hdrPtr = hdrFrame ? hdrFrame->rgb.data() : nullptr;
    const float* sdrPtr = sdrFrame ? sdrFrame->rgb.data() : nullptr;
    const int w = hdrFrame ? hdrFrame->width : 0;
    const int h = hdrFrame ? hdrFrame->height : 0;

    const hdrgm::ExportResult res =
        hdrgm::exportUltraHdrJpegToFile(hdrPtr, sdrPtr, w, h, cfg, outputPath);

    hdrgm::FrameCache::instance().setLastFile(shortName);
    if (res.ok) {
        std::ostringstream oss;
        oss << hdrgm::i18n::kStatusSavedPrefix << w << "x" << h << " ("
            << std::fixed << std::setprecision(1) << (static_cast<double>(res.outputBytes) / 1024.0)
            << " KB, " << std::setprecision(0) << res.elapsedMs << " ms"
            << (res.exifWritten ? hdrgm::i18n::kStatusExifSuffix : "") << ")";
        hdrgm::FrameCache::instance().setLastStatus(oss.str());

        std::ostringstream hudLine1;
        hudLine1 << w << "x" << h << " | "
                 << std::fixed << std::setprecision(1) << (static_cast<double>(res.outputBytes) / 1024.0)
                 << " KB | " << std::setprecision(0) << res.elapsedMs << " ms";
        if (res.exifWritten) {
            hudLine1 << " | EXIF (" << res.exifTagCount << " tags)";
        } else {
            hudLine1 << " | No EXIF";
        }
        triggerViewerAlert(
            hdrgm::OverlayAlertStyle::Success,
            "EXPORT SUCCEEDED",
            hudLine1.str(),
            formatAsciiHudFilename(shortName),
            3000);
    } else {
        hdrgm::FrameCache::instance().setLastStatus(std::string(hdrgm::i18n::kStatusErrorPrefix) + res.errorMessage);
        triggerViewerAlert(
            hdrgm::OverlayAlertStyle::Error,
            "EXPORT FAILED",
            res.errorMessage,
            "Check Output Settings / Status panel for details",
            4500);
    }
    return res;
}

void GainMapExporterPlugin::getClipPreferences(OFX::ClipPreferencesSetter& /*clipPreferences*/) {
    hdrgm::tryEnsureMainThreadDispatcherIfGuiThread();
    checkClipConnectionChange();
}

void GainMapExporterPlugin::beginEdit() {
    hdrgm::tryEnsureMainThreadDispatcherIfGuiThread();
    updateParamVisibilityAndEnabled();
}

bool GainMapExporterPlugin::isIdentity(
    const OFX::IsIdentityArguments& args,
    OFX::Clip*& identityClip,
    double& identityTime) {
    checkClipConnectionChange();
    {
        std::lock_guard<std::mutex> lock(m_RequestMutex);
        if (m_Pending.op != PendingOp::None) {
            return false;  // Armed: force Resolve to execute render() for this single frame
        }
    }
    if (isSdrPreviewActiveAtTime(args.time) || isViewerAlertActiveAtTime(args.time)) {
        return false;  // SDR preview or centered status/error alert active
    }
    identityClip = m_SrcClip;
    identityTime = args.time;
    return true;  // Idle: zero GPU<->CPU transfer overhead during normal playback/grading
}

void GainMapExporterPlugin::render(const OFX::RenderArguments& args) {
    checkClipConnectionChange();
    const std::string renderSrcPath =
        getPropertySet().propGetString(kOfxImageEffectPropSrcFilePath, 0, false);
    {
        bool pathChanged = false;
        {
            std::lock_guard<std::mutex> lock(m_ExifCacheMutex);
            if (!renderSrcPath.empty() && renderSrcPath != m_LastRenderSourcePath) {
                m_LastRenderSourcePath = renderSrcPath;
                pathChanged = true;
            }
        }
        if (pathChanged) {
            postStatusRefreshToMainThread();
        }
    }
    if (m_DstClip->getPixelDepth() != OFX::eBitDepthFloat ||
        m_DstClip->getPixelComponents() != OFX::ePixelComponentRGBA) {
        OFX::throwSuiteStatusException(kOfxStatErrUnsupported);
    }

    std::unique_ptr<OFX::Image> dst(m_DstClip->fetchImage(args.time));
    std::unique_ptr<OFX::Image> src(m_SrcClip->fetchImage(args.time));
    if (!dst) {
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }

    std::unique_ptr<OFX::Image> sdrPreviewImg;
    const bool previewSdr = (src != nullptr) && isSdrPreviewActiveAtTime(args.time);
    if (previewSdr) {
        const auto mode = static_cast<CaptureMode>(getChoiceValueAtTime(m_Mode, args.time));
        const hdrgm::PreviewConfig previewCfg = readPreviewConfig(args.time);
        if (mode == CaptureMode::HdrOnlyAutoSdr) {
            renderSdrPreviewToImage(src.get(), dst.get(), args.renderWindow, /*autoSdr=*/true, previewCfg);
        } else if (m_SdrClip && m_SdrClip->isConnected()) {
            sdrPreviewImg.reset(m_SdrClip->fetchImage(args.time));
            if (sdrPreviewImg) {
                renderSdrPreviewToImage(
                    sdrPreviewImg.get(), dst.get(), args.renderWindow, /*autoSdr=*/false, previewCfg);
            } else {
                copyPassthroughImage(src.get(), dst.get(), args.renderWindow);
            }
        } else {
            copyPassthroughImage(src.get(), dst.get(), args.renderWindow);
        }
    } else {
        // Normal HDR passthrough: keep primary stream unmodified so the viewer never flickers.
        copyPassthroughImage(src.get(), dst.get(), args.renderWindow);
    }

    if (src) {
        handlePendingRequest(src.get(), sdrPreviewImg, args);
    }

    // Draw centered transient status/error card on top of dst (never contaminates src capture).
    // Automatically dismisses if user switched frames/clips or modified input pixels (grading).
    const OfxRectI dstBounds = dst->getBounds();
    const int dstW = dstBounds.x2 - dstBounds.x1;
    const int dstH = dstBounds.y2 - dstBounds.y1;
    if (args.renderScale.x >= 0.24 && args.renderScale.y >= 0.24 && dstW >= 180 && dstH >= 90) {
        updateAndDrawActiveAlert(src.get(), sdrPreviewImg.get(), dst.get(), args, renderSrcPath);
    }
}

void GainMapExporterPlugin::handlePendingRequest(
    const OFX::Image* src,
    std::unique_ptr<OFX::Image>& sdrPreviewImg,
    const OFX::RenderArguments& args) {
    // Quick check if a capture/export request is pending before touching bounds/RoD.
    PendingRequest req;
    {
        std::lock_guard<std::mutex> lock(m_RequestMutex);
        if (m_Pending.op == PendingOp::None) {
            return;
        }
        req = m_Pending;
    }

    // Guard against DaVinci Resolve's small Color-page node/gallery thumbnail renders:
    // do NOT consume the pending request when Resolve is only rendering a tiny thumbnail.
    const OfxRectI srcBounds = src->getBounds();
    const int srcW = srcBounds.x2 - srcBounds.x1;
    const int srcH = srcBounds.y2 - srcBounds.y1;
    const OfxRectD rod = m_SrcClip->getRegionOfDefinition(args.time);
    const double rodW = rod.x2 - rod.x1;
    const double rodH = rod.y2 - rod.y1;

    const bool isThumbnail =
        (args.renderScale.x < 0.24 || args.renderScale.y < 0.24) ||
        (rodW > 64.0 && srcW < static_cast<int>(rodW * 0.24)) ||
        (rodH > 64.0 && srcH < static_cast<int>(rodH * 0.24));
    if (isThumbnail) {
        return;
    }

    // Consume pending request now that we have a real viewer/timeline render call.
    {
        std::lock_guard<std::mutex> lock(m_RequestMutex);
        if (m_Pending.op == PendingOp::None) {
            return;
        }
        req = std::move(m_Pending);
        m_Pending = PendingRequest{};
    }

    // Guard against accidental Half/Quarter Timeline Proxy Resolution exports.
    const bool isProxyRes = (args.renderScale.x < 0.99 || args.renderScale.y < 0.99);
    if (isProxyRes && !req.allowProxyResolution) {
        std::ostringstream scaleStr;
        scaleStr << std::fixed << std::setprecision(2)
                 << args.renderScale.x << "x" << args.renderScale.y
                 << " (" << srcW << "x" << srcH << ")";

        std::ostringstream oss;
        oss << hdrgm::i18n::kStatusProxyPrefix << scaleStr.str()
            << hdrgm::i18n::kStatusProxySuffix;
        hdrgm::FrameCache::instance().setLastStatus(oss.str());

        triggerViewerAlert(
            hdrgm::OverlayAlertStyle::Error,
            "EXPORT BLOCKED: PROXY / SCALED FRAME",
            "RenderScale " + scaleStr.str() + " < 1.00x (Full)",
            "Set Proxy to Full, OR check 'Allow Proxy Resolution'",
            4500);
        postStatusRefreshToMainThread();
        return;
    }

    auto primaryFrame = extractTopDownFrame(src, args.time);
    if (!primaryFrame || !primaryFrame->valid()) {
        hdrgm::FrameCache::instance().setLastStatus(hdrgm::i18n::kStatusReadPrimaryFail);
        triggerViewerAlert(
            hdrgm::OverlayAlertStyle::Error,
            "CAPTURE FAILED",
            "Failed to read primary HDR frame buffer",
            "Check node connections and try again",
            4500);
        postStatusRefreshToMainThread();
        return;
    }

    switch (req.op) {
        case PendingOp::CaptureHdr: {
            clearViewerAlert();
            primaryFrame->sourceFilePath = queryHostSourceFilePath();
            hdrgm::FrameCache::instance().setHdr(primaryFrame);
            std::ostringstream oss;
            oss << hdrgm::i18n::kStatusCapturedHdrPrefix << primaryFrame->width << "x" << primaryFrame->height << ")";
            hdrgm::FrameCache::instance().setLastStatus(oss.str());
            postStatusRefreshToMainThread();
            break;
        }
        case PendingOp::CaptureSdr: {
            hdrgm::FrameCache::instance().setSdr(primaryFrame);
            auto hdrSlot = hdrgm::FrameCache::instance().getHdr();
            if (req.autoExportAfterSdr && hdrSlot && hdrSlot->valid()) {
                if (hdrSlot->width != primaryFrame->width || hdrSlot->height != primaryFrame->height) {
                    const std::string detail =
                        "HDR " + std::to_string(hdrSlot->width) + "x" + std::to_string(hdrSlot->height) +
                        " != SDR " + std::to_string(primaryFrame->width) + "x" + std::to_string(primaryFrame->height);
                    hdrgm::FrameCache::instance().setLastStatus(
                        std::string(hdrgm::i18n::kStatusMismatchPrefix) + std::to_string(hdrSlot->width) + "x" +
                        std::to_string(hdrSlot->height) + " != SDR " +
                        std::to_string(primaryFrame->width) + "x" +
                        std::to_string(primaryFrame->height));
                    triggerViewerAlert(
                        hdrgm::OverlayAlertStyle::Error,
                        "EXPORT ERROR: RESOLUTION MISMATCH",
                        detail,
                        "Recapture HDR and SDR at the same resolution",
                        4500);
                } else {
                    runExportSync(hdrSlot, primaryFrame, req.exportCfg, req.outputPath);
                }
                postStatusRefreshToMainThread();
            } else {
                clearViewerAlert();
                std::ostringstream oss;
                oss << hdrgm::i18n::kStatusCapturedSdrPrefix << primaryFrame->width << "x" << primaryFrame->height << ")";
                hdrgm::FrameCache::instance().setLastStatus(oss.str());
                postStatusRefreshToMainThread();
            }
            break;
        }
        case PendingOp::ExportAutoSdr: {
            runExportSync(primaryFrame, nullptr, req.exportCfg, req.outputPath);
            postStatusRefreshToMainThread();
            break;
        }
        case PendingOp::ExportDualWire: {
            if (!m_SdrClip || !m_SdrClip->isConnected()) {
                hdrgm::FrameCache::instance().setLastStatus(hdrgm::i18n::kStatusSdrDisconnected);
                triggerViewerAlert(
                    hdrgm::OverlayAlertStyle::Error,
                    "EXPORT ERROR: SDR INPUT DISCONNECTED",
                    "Manual dual-wire mode requires SDR Input clip",
                    "Connect the SDR Input port or use Capture HDR/SDR",
                    4500);
                postStatusRefreshToMainThread();
                return;
            }
            if (!sdrPreviewImg) {
                sdrPreviewImg.reset(m_SdrClip->fetchImage(args.time));
            }
            auto sdrFrame = extractTopDownFrame(sdrPreviewImg.get(), args.time);
            if (!sdrFrame || !sdrFrame->valid()) {
                hdrgm::FrameCache::instance().setLastStatus(hdrgm::i18n::kStatusReadSdrFail);
                triggerViewerAlert(
                    hdrgm::OverlayAlertStyle::Error,
                    "EXPORT ERROR: SDR BUFFER UNREADABLE",
                    "Failed to read secondary SDR Input clip buffer",
                    "Verify the SDR Input node connection and try again",
                    4500);
                postStatusRefreshToMainThread();
                return;
            }
            if (primaryFrame->width != sdrFrame->width || primaryFrame->height != sdrFrame->height) {
                const std::string detail =
                    "HDR " + std::to_string(primaryFrame->width) + "x" + std::to_string(primaryFrame->height) +
                    " != SDR " + std::to_string(sdrFrame->width) + "x" + std::to_string(sdrFrame->height);
                hdrgm::FrameCache::instance().setLastStatus(
                    std::string(hdrgm::i18n::kStatusMismatchPrefix) + std::to_string(primaryFrame->width) + "x" +
                    std::to_string(primaryFrame->height) + " != SDR " +
                    std::to_string(sdrFrame->width) + "x" +
                    std::to_string(sdrFrame->height));
                triggerViewerAlert(
                    hdrgm::OverlayAlertStyle::Error,
                    "EXPORT ERROR: RESOLUTION MISMATCH",
                    detail,
                    "HDR and SDR Input must have identical dimensions",
                    4500);
                postStatusRefreshToMainThread();
                return;
            }
            runExportSync(primaryFrame, sdrFrame, req.exportCfg, req.outputPath);
            postStatusRefreshToMainThread();
            break;
        }
        case PendingOp::None:
            break;
    }
}

void GainMapExporterPlugin::changedClip(
    const OFX::InstanceChangedArgs& /*args*/,
    const std::string& /*clipName*/) {
    hdrgm::ensureMainThreadDispatcher();
    updateParamVisibilityAndEnabled();
    postStatusRefreshToMainThread();
}

void GainMapExporterPlugin::changedParam(
    const OFX::InstanceChangedArgs& args,
    const std::string& paramName) {
    // Always runs on the host's main GUI thread; initialize main-thread UI dispatcher once.
    hdrgm::ensureMainThreadDispatcher();

    if (paramName == kParamTriggerNonce ||
        paramName == kParamPreserveExif ||
        paramName == kParamAboutVersion ||
        paramName == kParamAboutBuild ||
        paramName == kParamAboutGitCommit ||
        paramName == kParamAboutLicense ||
        paramName == kParamAboutThirdParty ||
        paramName == kParamAboutGainMapNotice) {
        return;
    }

    if (paramName == kParamStatusState || paramName == kParamStatusFile ||
        paramName == kParamStatusHdr || paramName == kParamStatusSdr ||
        paramName == kParamExifStatus) {
        if (args.reason == OFX::eChangeUserEdit) {
            applyStatusSnapshot();
            postStatusRefreshToMainThread();
        }
        return;
    }

    if (paramName == kParamUseSourceFilename || paramName == kParamPreviewSdr) {
        if (paramName == kParamPreviewSdr) {
            clearViewerAlert();
        }
        updateParamVisibilityAndEnabled();
        return;
    }

    if (paramName == kParamPreviewDiffuseWhite ||
        paramName == kParamGamutMapping ||
        paramName == kParamSdrInputSpace ||
        paramName == kParamSdrTmWhite ||
        paramName == kParamRcmAdaptation ||
        paramName == kParamPeakNits) {
        if (isSdrPreviewActive()) {
            clearViewerAlert();
            invalidatePreviewCache();
        }
        return;
    }

    if (paramName == kParamMode || paramName == kParamHdrInputSpace || paramName == kParamToneMap) {
        updateParamVisibilityAndEnabled();
        syncStatusUi();
        if (isSdrPreviewActive()) {
            invalidatePreviewCache();
        }
        return;
    }

    if (paramName == kParamMonoGainmap) {
        if (m_MonoGainmap->getValue()) {
            m_BwSdr->setValue(false);
            m_ForceRgbMeta->setValue(false);
        }
        updateParamVisibilityAndEnabled();
        if (isSdrPreviewActive()) {
            invalidatePreviewCache();
        }
        return;
    }

    if (paramName == kParamBwSdr) {
        if (m_BwSdr->getValue()) {
            m_MonoGainmap->setValue(false);
            m_ForceRgbMeta->setValue(true);
        }
        updateParamVisibilityAndEnabled();
        if (isSdrPreviewActive()) {
            invalidatePreviewCache();
        }
        return;
    }

    if (paramName == kParamBrowseFolderBtn) {
        std::string currentFolder;
        m_OutputFolder->getValue(currentFolder);
        if (currentFolder.empty()) {
            currentFolder = hdrgm::getDefaultOutputFolderUtf8();
        }
        std::string chosen;
        if (hdrgm::pickFolderDialog(currentFolder, chosen)) {
            m_OutputFolder->setValue(chosen);
            syncStatusUi(hdrgm::i18n::kStatusFolderUpdated);
        }
        return;
    }

    if (paramName == kParamOpenFolderBtn) {
        std::string folder;
        m_OutputFolder->getValue(folder);
        if (folder.empty()) {
            folder = hdrgm::getDefaultOutputFolderUtf8();
        }
        if (!hdrgm::openFolderInExplorer(folder)) {
            syncStatusUi(std::string(hdrgm::i18n::kStatusOpenFolderFailPrefix) + folder);
        } else {
            syncStatusUi();
        }
        return;
    }

    if (paramName == kParamClearCacheBtn) {
        hdrgm::FrameCache::instance().clear();
        updateParamVisibilityAndEnabled();
        syncStatusUi();
        return;
    }

    std::string outFolder;
    std::string prefix;
    m_OutputFolder->getValue(outFolder);
    m_FilenamePrefix->getValue(prefix);
    const std::string effectivePrefix = resolveEffectivePrefix(prefix);
    const bool appendTs = m_AppendTimestamp->getValue();
    const bool allowProxy = m_AllowProxy->getValue();

    if (paramName == kParamCaptureHdrBtn) {
        PendingRequest req;
        req.op = PendingOp::CaptureHdr;
        req.allowProxyResolution = allowProxy;
        syncStatusUi(hdrgm::i18n::kStatusCapturingHdr);
        armRenderRequest(std::move(req));
        return;
    }

    if (paramName == kParamCaptureSdrBtn) {
        PendingRequest req;
        req.op = PendingOp::CaptureSdr;
        req.allowProxyResolution = allowProxy;
        req.autoExportAfterSdr = m_AutoExportOnSdr->getValue();
        if (req.autoExportAfterSdr) {
            req.exportCfg = readExportConfig(args.time);
            req.outputPath = buildOutputFilePath(outFolder, effectivePrefix, appendTs, args.time);
            hdrgm::FrameCache::instance().setLastFile(basenameFromPath(req.outputPath));
            syncStatusUi(hdrgm::i18n::kStatusCapturingSdrAndExport);
        } else {
            syncStatusUi(hdrgm::i18n::kStatusCapturingSdr);
        }
        armRenderRequest(std::move(req));
        return;
    }

    if (paramName == kParamExportBtn) {
        const auto mode = static_cast<CaptureMode>(getChoiceValue(m_Mode));
        const hdrgm::ExportConfig cfg = readExportConfig(args.time);
        const std::string outputPath = buildOutputFilePath(outFolder, effectivePrefix, appendTs, args.time);

        if (mode == CaptureMode::HdrOnlyAutoSdr) {
            PendingRequest req;
            req.op = PendingOp::ExportAutoSdr;
            req.exportCfg = cfg;
            req.outputPath = outputPath;
            req.allowProxyResolution = allowProxy;
            hdrgm::FrameCache::instance().setLastFile(basenameFromPath(outputPath));
            syncStatusUi(hdrgm::i18n::kStatusExportAutoSdr);
            armRenderRequest(std::move(req));
            return;
        }

        // Manual HDR + SDR mode:
        // If secondary RGB clip is connected, grab both inputs simultaneously in one render pass.
        if (m_SdrClip && m_SdrClip->isConnected()) {
            PendingRequest req;
            req.op = PendingOp::ExportDualWire;
            req.exportCfg = cfg;
            req.outputPath = outputPath;
            req.allowProxyResolution = allowProxy;
            hdrgm::FrameCache::instance().setLastFile(basenameFromPath(outputPath));
            syncStatusUi(hdrgm::i18n::kStatusExportDualWire);
            armRenderRequest(std::move(req));
            return;
        }

        // Otherwise export immediately from cached HDR + SDR slots (no render pass needed).
        auto hdrSlot = hdrgm::FrameCache::instance().getHdr();
        auto sdrSlot = hdrgm::FrameCache::instance().getSdr();
        if (!hdrSlot || !hdrSlot->valid()) {
            syncStatusUi(hdrgm::i18n::kStatusMissingHdr);
            triggerViewerAlert(
                hdrgm::OverlayAlertStyle::Error,
                "EXPORT ERROR: MISSING HDR CACHE",
                "Manual HDR + SDR mode requires a captured HDR frame",
                "Click 'Capture HDR' first, or wire SDR Input",
                4500);
            invalidatePreviewCache();
            return;
        }
        if (!sdrSlot || !sdrSlot->valid()) {
            syncStatusUi(hdrgm::i18n::kStatusMissingSdr);
            triggerViewerAlert(
                hdrgm::OverlayAlertStyle::Error,
                "EXPORT ERROR: MISSING SDR CACHE",
                "Manual HDR + SDR mode requires a captured SDR frame",
                "Click 'Capture SDR' first, or wire SDR Input",
                4500);
            invalidatePreviewCache();
            return;
        }
        if (hdrSlot->width != sdrSlot->width || hdrSlot->height != sdrSlot->height) {
            const std::string detail =
                "HDR " + std::to_string(hdrSlot->width) + "x" + std::to_string(hdrSlot->height) +
                " != SDR " + std::to_string(sdrSlot->width) + "x" + std::to_string(sdrSlot->height);
            syncStatusUi(
                std::string(hdrgm::i18n::kStatusMismatchPrefix) + std::to_string(hdrSlot->width) + "x" +
                std::to_string(hdrSlot->height) + " != SDR " +
                std::to_string(sdrSlot->width) + "x" + std::to_string(sdrSlot->height));
            triggerViewerAlert(
                hdrgm::OverlayAlertStyle::Error,
                "EXPORT ERROR: RESOLUTION MISMATCH",
                detail,
                "Recapture HDR and SDR at the same resolution",
                4500);
            invalidatePreviewCache();
            return;
        }

        (void)runExportSync(hdrSlot, sdrSlot, cfg, outputPath);
        syncStatusUi();
        invalidatePreviewCache();
        postStatusRefreshToMainThread();
        return;
    }
}

}  // namespace

using namespace OFX;

GainMapExporterPluginFactory::GainMapExporterPluginFactory()
    : PluginFactoryHelper<GainMapExporterPluginFactory>(
          kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor) {}

void GainMapExporterPluginFactory::describe(ImageEffectDescriptor& desc) {
    desc.setLabels(kPluginName, kPluginName, kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    desc.setVersion(
        hdrgm::build_info::kVersionMajor,
        hdrgm::build_info::kVersionMinor,
        hdrgm::build_info::kVersionPatch,
        0,
        hdrgm::build_info::fullVersionLabel());

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);

    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(false);
    desc.setSupportsTiles(false);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(false);
    desc.setNoSpatialAwareness(false);
}

void GainMapExporterPluginFactory::describeInContext(
    ImageEffectDescriptor& desc,
    ContextEnum context) {
    // Primary input (HDR in Auto SDR or Dual-Input mode; active view in Manual single-input mode)
    ClipDescriptor* srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(false);
    srcClip->setIsMask(false);

    // Optional second RGB input for dual-branch Color-page wiring (only valid in eContextGeneral)
    if (context == eContextGeneral) {
        ClipDescriptor* sdrClip = desc.defineClip(kClipSdrInput);
        sdrClip->addSupportedComponent(ePixelComponentRGBA);
        sdrClip->setTemporalClipAccess(false);
        sdrClip->setSupportsTiles(false);
        sdrClip->setIsMask(false);
        sdrClip->setOptional(true);
    }

    // Output clip (passthrough)
    ClipDescriptor* dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(false);

    PageParamDescriptor* page = desc.definePageParam("Controls");

    // -------------------------------------------------------------------------
    // Top-level Capture & Export controls
    // -------------------------------------------------------------------------
    {
        ChoiceParamDescriptor* p = desc.defineChoiceParam(kParamMode);
        p->setLabels(hdrgm::i18n::kLabelMode, hdrgm::i18n::kLabelMode, hdrgm::i18n::kLabelMode);
        p->setHint(hdrgm::i18n::kHintMode);
        p->appendOption(hdrgm::i18n::kOptModeAutoSdr);
        p->appendOption(hdrgm::i18n::kOptModeManual);
        p->setDefault(0);
        p->setAnimates(false);
        page->addChild(*p);
    }
    {
        PushButtonParamDescriptor* p = desc.definePushButtonParam(kParamCaptureHdrBtn);
        p->setLabels(hdrgm::i18n::kLabelCaptureHdr, hdrgm::i18n::kLabelCaptureHdr, hdrgm::i18n::kLabelCaptureHdr);
        p->setHint(hdrgm::i18n::kHintCaptureHdr);
        page->addChild(*p);
    }
    {
        PushButtonParamDescriptor* p = desc.definePushButtonParam(kParamCaptureSdrBtn);
        p->setLabels(hdrgm::i18n::kLabelCaptureSdr, hdrgm::i18n::kLabelCaptureSdr, hdrgm::i18n::kLabelCaptureSdr);
        p->setHint(hdrgm::i18n::kHintCaptureSdr);
        page->addChild(*p);
    }
    {
        PushButtonParamDescriptor* p = desc.definePushButtonParam(kParamExportBtn);
        p->setLabels(hdrgm::i18n::kLabelExport, hdrgm::i18n::kLabelExport, hdrgm::i18n::kLabelExport);
        p->setHint(hdrgm::i18n::kHintExport);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamAutoExportOnSdr);
        p->setLabels(hdrgm::i18n::kLabelAutoExportOnSdr, hdrgm::i18n::kShortAutoExportOnSdr, hdrgm::i18n::kLabelAutoExportOnSdr);
        p->setHint(hdrgm::i18n::kHintAutoExportOnSdr);
        p->setDefault(false);
        p->setAnimates(false);
        page->addChild(*p);
    }
    {
        PushButtonParamDescriptor* p = desc.definePushButtonParam(kParamClearCacheBtn);
        p->setLabels(hdrgm::i18n::kLabelClearCache, hdrgm::i18n::kLabelClearCache, hdrgm::i18n::kLabelClearCache);
        p->setHint(hdrgm::i18n::kHintClearCache);
        page->addChild(*p);
    }
    // -------------------------------------------------------------------------
    // Status Group (4 read-only static labels)
    // -------------------------------------------------------------------------
    GroupParamDescriptor* statusGroup = desc.defineGroupParam("statusGroup");
    statusGroup->setLabels(hdrgm::i18n::kGroupStatus, hdrgm::i18n::kGroupStatus, hdrgm::i18n::kGroupStatus);
    statusGroup->setOpen(true);
    page->addChild(*statusGroup);

    {
        StringParamDescriptor* p = desc.defineStringParam(kParamStatusState);
        p->setLabels(hdrgm::i18n::kLabelStatusState, hdrgm::i18n::kLabelStatusState, hdrgm::i18n::kLabelStatusState);
        p->setHint(hdrgm::i18n::kHintStatusState);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::i18n::kStatusIdle);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*statusGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamStatusFile);
        p->setLabels(hdrgm::i18n::kLabelStatusFile, hdrgm::i18n::kLabelStatusFile, hdrgm::i18n::kLongStatusFile);
        p->setHint(hdrgm::i18n::kHintStatusFile);
        p->setStringType(eStringTypeLabel);
        p->setDefault("-");
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*statusGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamStatusHdr);
        p->setLabels(hdrgm::i18n::kLabelStatusHdr, hdrgm::i18n::kLabelStatusHdr, hdrgm::i18n::kLongStatusHdr);
        p->setHint(hdrgm::i18n::kHintStatusHdr);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::i18n::kStatusEmpty);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*statusGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamStatusSdr);
        p->setLabels(hdrgm::i18n::kLabelStatusSdr, hdrgm::i18n::kLabelStatusSdr, hdrgm::i18n::kLongStatusSdr);
        p->setHint(hdrgm::i18n::kHintStatusSdr);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::i18n::kStatusEmpty);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*statusGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamPreviewSdr);
        p->setLabels(
            hdrgm::i18n::kLabelPreviewSdr,
            hdrgm::i18n::kShortPreviewSdr,
            hdrgm::i18n::kLongPreviewSdr);
        p->setHint(hdrgm::i18n::kHintPreviewSdr);
        p->setDefault(false);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(true);
        p->setParent(*statusGroup);
        page->addChild(*p);
    }
    {
        DoubleParamDescriptor* p = desc.defineDoubleParam(kParamPreviewDiffuseWhite);
        p->setLabels(
            hdrgm::i18n::kLabelPreviewDiffuseWhite,
            hdrgm::i18n::kShortPreviewDiffuseWhite,
            hdrgm::i18n::kLongPreviewDiffuseWhite);
        p->setHint(hdrgm::i18n::kHintPreviewDiffuseWhite);
        p->setRange(50.0, 400.0);
        p->setDisplayRange(50.0, 400.0);
        p->setDefault(203.0);
        p->setIncrement(5.0);
        p->setDigits(0);
        p->setAnimates(false);
        p->setIsPersistant(true);
        p->setEvaluateOnChange(false);
        p->setParent(*statusGroup);
        page->addChild(*p);
    }

    // -------------------------------------------------------------------------
    // Output Settings Group
    // -------------------------------------------------------------------------
    GroupParamDescriptor* outputGroup = desc.defineGroupParam("outputGroup");
    outputGroup->setLabels(hdrgm::i18n::kGroupOutput, hdrgm::i18n::kShortGroupOutput, hdrgm::i18n::kGroupOutput);
    outputGroup->setOpen(true);
    page->addChild(*outputGroup);

    {
        StringParamDescriptor* p = desc.defineStringParam(kParamOutputFolder);
        p->setLabels(hdrgm::i18n::kLabelOutputFolder, hdrgm::i18n::kLabelOutputFolder, hdrgm::i18n::kLabelOutputFolder);
        p->setHint(hdrgm::i18n::kHintOutputFolder);
        p->setStringType(eStringTypeSingleLine);
        p->setDefault(hdrgm::getDefaultOutputFolderUtf8());
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        PushButtonParamDescriptor* p = desc.definePushButtonParam(kParamBrowseFolderBtn);
        p->setLabels(hdrgm::i18n::kLabelBrowseFolder, hdrgm::i18n::kShortBrowseFolder, hdrgm::i18n::kLongBrowseFolder);
        p->setHint(hdrgm::i18n::kHintBrowseFolder);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        PushButtonParamDescriptor* p = desc.definePushButtonParam(kParamOpenFolderBtn);
        p->setLabels(hdrgm::i18n::kLabelOpenFolder, hdrgm::i18n::kShortOpenFolder, hdrgm::i18n::kLabelOpenFolder);
        p->setHint(hdrgm::i18n::kHintOpenFolder);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamUseSourceFilename);
        p->setLabels(
            hdrgm::i18n::kLabelUseSourceFilename,
            hdrgm::i18n::kShortUseSourceFilename,
            hdrgm::i18n::kLabelUseSourceFilename);
        p->setHint(hdrgm::i18n::kHintUseSourceFilename);
        p->setDefault(false);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamFilenamePrefix);
        p->setLabels(hdrgm::i18n::kLabelFilenamePrefix, hdrgm::i18n::kShortFilenamePrefix, hdrgm::i18n::kLabelFilenamePrefix);
        p->setHint(hdrgm::i18n::kHintFilenamePrefix);
        p->setStringType(eStringTypeSingleLine);
        p->setDefault("GainMap");
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamAppendTimestamp);
        p->setLabels(hdrgm::i18n::kLabelAppendTimestamp, hdrgm::i18n::kShortAppendTimestamp, hdrgm::i18n::kLabelAppendTimestamp);
        p->setHint(hdrgm::i18n::kHintAppendTimestamp);
        p->setDefault(true);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamExifStatus);
        p->setLabels(
            hdrgm::i18n::kLabelExifStatus,
            hdrgm::i18n::kShortExifStatus,
            hdrgm::i18n::kLabelExifStatus);
        p->setHint(hdrgm::i18n::kHintExifStatus);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::i18n::kDefaultExifStatus);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamPreserveExif);
        p->setLabels(
            hdrgm::i18n::kLabelPreserveExif,
            hdrgm::i18n::kShortPreserveExif,
            hdrgm::i18n::kLabelPreserveExif);
        p->setHint(hdrgm::i18n::kHintPreserveExif);
        p->setDefault(true);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamAllowProxy);
        p->setLabels(hdrgm::i18n::kLabelAllowProxy, hdrgm::i18n::kShortAllowProxy, hdrgm::i18n::kLabelAllowProxy);
        p->setHint(hdrgm::i18n::kHintAllowProxy);
        p->setDefault(false);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*outputGroup);
        page->addChild(*p);
    }

    // -------------------------------------------------------------------------
    // Color Space Group
    // -------------------------------------------------------------------------
    GroupParamDescriptor* colorGroup = desc.defineGroupParam("colorGroup");
    colorGroup->setLabels(hdrgm::i18n::kGroupColor, hdrgm::i18n::kShortGroupColor, hdrgm::i18n::kGroupColor);
    colorGroup->setOpen(true);
    page->addChild(*colorGroup);

    {
        ChoiceParamDescriptor* p = desc.defineChoiceParam(kParamHdrInputSpace);
        p->setLabels(hdrgm::i18n::kLabelHdrInputSpace, hdrgm::i18n::kShortHdrInputSpace, hdrgm::i18n::kLabelHdrInputSpace);
        p->setHint(hdrgm::i18n::kHintHdrInputSpace);
        p->appendOption("BT.2020 PQ");
        p->appendOption("Display P3 PQ");
        p->setDefault(0);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*colorGroup);
        page->addChild(*p);
    }
    {
        ChoiceParamDescriptor* p = desc.defineChoiceParam(kParamGamutMapping);
        p->setLabels(hdrgm::i18n::kLabelGamutMapping, hdrgm::i18n::kShortGamutMapping, hdrgm::i18n::kLongGamutMapping);
        p->setHint(hdrgm::i18n::kHintGamutMapping);
        p->appendOption(hdrgm::i18n::kOptGamutCompress);
        p->appendOption(hdrgm::i18n::kOptGamutClip);
        p->setDefault(0);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*colorGroup);
        page->addChild(*p);
    }
    {
        ChoiceParamDescriptor* p = desc.defineChoiceParam(kParamSdrInputSpace);
        p->setLabels(hdrgm::i18n::kLabelSdrInputSpace, hdrgm::i18n::kShortSdrInputSpace, hdrgm::i18n::kLongSdrInputSpace);
        p->setHint(hdrgm::i18n::kHintSdrInputSpace);
        p->appendOption("Display P3 (G2.2)");
        p->appendOption("Rec.709 (G2.4)");
        p->appendOption("sRGB (G2.2)");
        p->setDefault(0);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*colorGroup);
        page->addChild(*p);
    }

    // -------------------------------------------------------------------------
    // Auto SDR Tone Mapping Group
    // -------------------------------------------------------------------------
    GroupParamDescriptor* tmGroup = desc.defineGroupParam("toneMapGroup");
    tmGroup->setLabels(hdrgm::i18n::kGroupToneMap, hdrgm::i18n::kShortGroupToneMap, hdrgm::i18n::kGroupToneMap);
    tmGroup->setOpen(true);
    page->addChild(*tmGroup);

    {
        ChoiceParamDescriptor* p = desc.defineChoiceParam(kParamToneMap);
        p->setLabels(hdrgm::i18n::kLabelToneMap, hdrgm::i18n::kShortToneMap, hdrgm::i18n::kLongToneMap);
        p->setHint(hdrgm::i18n::kHintToneMap);
        p->appendOption("Reinhard");
        p->appendOption("Clip");
        p->appendOption("RCM DRT");
        p->setDefault(static_cast<int>(hdrgm::ToneMapAlgorithm::RcmDrt));
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*tmGroup);
        page->addChild(*p);
    }
    {
        DoubleParamDescriptor* p = desc.defineDoubleParam(kParamSdrTmWhite);
        p->setLabels(hdrgm::i18n::kLabelSdrTmWhite, hdrgm::i18n::kShortSdrTmWhite, hdrgm::i18n::kLongSdrTmWhite);
        p->setHint(hdrgm::i18n::kHintSdrTmWhite);
        p->setRange(10.0, 1000.0);
        p->setDisplayRange(50.0, 300.0);
        p->setDefault(120.0);
        p->setIncrement(5.0);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*tmGroup);
        page->addChild(*p);
    }
    {
        DoubleParamDescriptor* p = desc.defineDoubleParam(kParamRcmAdaptation);
        p->setLabels(hdrgm::i18n::kLabelRcmAdaptation, hdrgm::i18n::kShortRcmAdaptation, hdrgm::i18n::kLongRcmAdaptation);
        p->setHint(hdrgm::i18n::kHintRcmAdaptation);
        p->setRange(0.01, 30.0);
        p->setDisplayRange(0.5, 30.0);
        p->setDefault(9.0);
        p->setIncrement(0.5);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*tmGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamBwSdr);
        p->setLabels(hdrgm::i18n::kLabelBwSdr, hdrgm::i18n::kShortBwSdr, hdrgm::i18n::kLongBwSdr);
        p->setHint(hdrgm::i18n::kHintBwSdr);
        p->setDefault(false);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*tmGroup);
        page->addChild(*p);
    }

    // -------------------------------------------------------------------------
    // UltraHDR Encoding Group
    // -------------------------------------------------------------------------
    GroupParamDescriptor* encGroup = desc.defineGroupParam("encodeGroup");
    encGroup->setLabels(hdrgm::i18n::kGroupEncode, hdrgm::i18n::kShortGroupEncode, hdrgm::i18n::kLongGroupEncode);
    encGroup->setOpen(false);
    page->addChild(*encGroup);

    {
        IntParamDescriptor* p = desc.defineIntParam(kParamQuality);
        p->setLabels(hdrgm::i18n::kLabelQuality, hdrgm::i18n::kShortQuality, hdrgm::i18n::kLabelQuality);
        p->setHint(hdrgm::i18n::kHintQuality);
        p->setRange(0, 100);
        p->setDisplayRange(50, 100);
        p->setDefault(95);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*encGroup);
        page->addChild(*p);
    }
    {
        DoubleParamDescriptor* p = desc.defineDoubleParam(kParamPeakNits);
        p->setLabels(hdrgm::i18n::kLabelPeakNits, hdrgm::i18n::kShortPeakNits, hdrgm::i18n::kLongPeakNits);
        p->setHint(hdrgm::i18n::kHintPeakNits);
        p->setRange(203.0, 10000.0);
        p->setDisplayRange(203.0, 4000.0);
        p->setDefault(1000.0);
        p->setIncrement(50.0);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*encGroup);
        page->addChild(*p);
    }
    {
        IntParamDescriptor* p = desc.defineIntParam(kParamGainmapScale);
        p->setLabels(hdrgm::i18n::kLabelGainmapScale, hdrgm::i18n::kShortGainmapScale, hdrgm::i18n::kLongGainmapScale);
        p->setHint(hdrgm::i18n::kHintGainmapScale);
        p->setRange(1, 128);
        p->setDisplayRange(1, 8);
        p->setDefault(1);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*encGroup);
        page->addChild(*p);
    }
    {
        DoubleParamDescriptor* p = desc.defineDoubleParam(kParamGainmapGamma);
        p->setLabels(hdrgm::i18n::kLabelGainmapGamma, hdrgm::i18n::kShortGainmapGamma, hdrgm::i18n::kLongGainmapGamma);
        p->setHint(hdrgm::i18n::kHintGainmapGamma);
        p->setRange(0.1, 10.0);
        p->setDisplayRange(0.5, 3.0);
        p->setDefault(1.0);
        p->setIncrement(0.1);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*encGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamMonoGainmap);
        p->setLabels(hdrgm::i18n::kLabelMonoGainmap, hdrgm::i18n::kShortMonoGainmap, hdrgm::i18n::kLongMonoGainmap);
        p->setHint(hdrgm::i18n::kHintMonoGainmap);
        p->setDefault(false);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*encGroup);
        page->addChild(*p);
    }
    {
        BooleanParamDescriptor* p = desc.defineBooleanParam(kParamForceRgbMeta);
        p->setLabels(hdrgm::i18n::kLabelForceRgbMeta, hdrgm::i18n::kShortForceRgbMeta, hdrgm::i18n::kLongForceRgbMeta);
        p->setHint(hdrgm::i18n::kHintForceRgbMeta);
        p->setDefault(false);
        p->setAnimates(false);
        p->setEvaluateOnChange(false);
        p->setParent(*encGroup);
        page->addChild(*p);
    }

    // -------------------------------------------------------------------------
    // About Group (Read-Only Version, Build, Git Commit, and License Notices)
    // -------------------------------------------------------------------------
    GroupParamDescriptor* aboutGroup = desc.defineGroupParam("aboutGroup");
    aboutGroup->setLabels(hdrgm::i18n::kGroupAbout, hdrgm::i18n::kGroupAbout, hdrgm::i18n::kGroupAbout);
    aboutGroup->setOpen(false);
    page->addChild(*aboutGroup);

    {
        StringParamDescriptor* p = desc.defineStringParam(kParamAboutVersion);
        p->setLabels(hdrgm::i18n::kLabelAboutVersion, hdrgm::i18n::kLabelAboutVersion, hdrgm::i18n::kLabelAboutVersion);
        p->setHint(hdrgm::i18n::kHintAboutVersion);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::build_info::versionString());
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*aboutGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamAboutBuild);
        p->setLabels(hdrgm::i18n::kLabelAboutBuild, hdrgm::i18n::kLabelAboutBuild, hdrgm::i18n::kLabelAboutBuild);
        p->setHint(std::string(hdrgm::i18n::kHintAboutBuildPrefix) + hdrgm::build_info::buildTimestamp());
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::build_info::buildNumber());
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*aboutGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamAboutGitCommit);
        p->setLabels(hdrgm::i18n::kLabelAboutGitCommit, hdrgm::i18n::kLabelAboutGitCommit, hdrgm::i18n::kLabelAboutGitCommit);
        p->setHint(std::string(hdrgm::i18n::kHintAboutGitCommitPrefix) + hdrgm::build_info::gitCommitFull());
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::build_info::gitCommitShort());
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*aboutGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamAboutLicense);
        p->setLabels(hdrgm::i18n::kLabelAboutLicense, hdrgm::i18n::kLabelAboutLicense, hdrgm::i18n::kLabelAboutLicense);
        p->setHint(hdrgm::i18n::kHintAboutLicense);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::i18n::kValAboutLicense);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*aboutGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamAboutThirdParty);
        p->setLabels(hdrgm::i18n::kLabelAboutThirdParty, hdrgm::i18n::kLabelAboutThirdParty, hdrgm::i18n::kLabelAboutThirdParty);
        p->setHint(hdrgm::i18n::kHintAboutThirdParty);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::i18n::kValAboutThirdParty);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*aboutGroup);
        page->addChild(*p);
    }
    {
        StringParamDescriptor* p = desc.defineStringParam(kParamAboutGainMapNotice);
        p->setLabels(hdrgm::i18n::kLabelAboutGainMapNotice, hdrgm::i18n::kLabelAboutGainMapNotice, hdrgm::i18n::kLabelAboutGainMapNotice);
        p->setHint(hdrgm::i18n::kHintAboutGainMapNotice);
        p->setStringType(eStringTypeLabel);
        p->setDefault(hdrgm::i18n::kValAboutGainMapNotice);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setEvaluateOnChange(false);
        p->setParent(*aboutGroup);
        page->addChild(*p);
    }

    // Secret trigger parameter to force cache invalidation when Capture/Export is clicked
    {
        IntParamDescriptor* p = desc.defineIntParam(kParamTriggerNonce);
        p->setLabels("Trigger Nonce", "Trigger Nonce", "Internal Trigger Nonce");
        p->setDefault(0);
        p->setRange(0, 0x7FFFFFFF);
        p->setAnimates(false);
        p->setIsPersistant(false);
        p->setCanUndo(false);
        p->setIsSecret(true);
        p->setEvaluateOnChange(true);
        page->addChild(*p);
    }
}

ImageEffect* GainMapExporterPluginFactory::createInstance(
    OfxImageEffectHandle handle,
    ContextEnum /*context*/) {
    return new GainMapExporterPlugin(handle);
}

void OFX::Plugin::getPluginIDs(PluginFactoryArray& factoryArray) {
    static GainMapExporterPluginFactory factory;
    factoryArray.push_back(&factory);
}
