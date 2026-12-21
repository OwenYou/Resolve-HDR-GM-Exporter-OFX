#include "build_info.h"
#include "color_pipeline.h"
#include "exif_metadata.h"
#include "preview_overlay.h"
#include "uhdr_exporter.h"

#include <ultrahdr_api.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

bool runSelfTests() {
    using namespace hdrgm;

    // 0. Build metadata & SemVer validation
    {
        const std::string ver = build_info::versionString();
        const std::string expectedVer =
            std::to_string(build_info::kVersionMajor) + "." +
            std::to_string(build_info::kVersionMinor) + "." +
            std::to_string(build_info::kVersionPatch);
        const std::string buildNum = build_info::buildNumber();
        const std::string gitShort = build_info::gitCommitShort();
        const std::string gitFull = build_info::gitCommitFull();

        std::cout << "Build info: v" << ver
                  << " | build " << buildNum
                  << " | git " << gitShort << "\n";

        if (ver != expectedVer) {
            std::cerr << "FAIL: Version mismatch: " << ver << " != " << expectedVer << "\n";
            return false;
        }
        if (buildNum.size() != 15 || buildNum[8] != '-') {
            std::cerr << "FAIL: Unexpected build number format: " << buildNum << "\n";
            return false;
        }
        for (size_t i = 0; i < buildNum.size(); ++i) {
            if (i == 8) continue;
            if (buildNum[i] < '0' || buildNum[i] > '9') {
                std::cerr << "FAIL: Non-digit in build number: " << buildNum << "\n";
                return false;
            }
        }
        if (gitShort.empty() || gitFull.empty()) {
            std::cerr << "FAIL: Empty Git commit info\n";
            return false;
        }
    }

    // 1. PQ EOTF <-> OETF roundtrip
    for (int i = 0; i <= 1000; ++i) {
        const float s = static_cast<float>(i) / 1000.0f;
        const float lin = pqToLinear(s);
        const float back = linearToPq(lin);
        if (std::fabs(back - s) > 1e-5f) {
            std::cerr << "FAIL: PQ roundtrip at " << s << " -> " << back << "\n";
            return false;
        }
    }

    // 2. OFX bottom-up flip test
    {
        const int w = 2, h = 2;
        // Row 0 (bottom) = red, Row 1 (top) = blue
        const float ofxRgba[2 * 2 * 4] = {
            1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 0.0f, 0.0f, 1.0f,
            0.0f, 0.0f, 1.0f, 1.0f,  0.0f, 0.0f, 1.0f, 1.0f,
        };
        std::vector<float> topDown;
        copyOfxRgbaToTopDownRgb(ofxRgba, w * 4 * static_cast<int>(sizeof(float)), w, h, topDown);
        // Top row (y=0) must now be blue (0, 0, 1)
        if (topDown[0] != 0.0f || topDown[1] != 0.0f || topDown[2] != 1.0f ||
            topDown[6] != 1.0f || topDown[7] != 0.0f || topDown[8] != 0.0f) {
            std::cerr << "FAIL: OFX vertical flip mismatch\n";
            return false;
        }
    }

    // 3. Synthetic HDR chart -> Auto SDR (all 3 tone maps + BW SDR + Mono GM) + Manual SDR (all 3 spaces)
    const int W = 256, H = 128;
    std::vector<float> hdrRgb(static_cast<size_t>(W) * H * 3);
    std::vector<float> manualSdrRgb(static_cast<size_t>(W) * H * 3);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(W - 1);
            const float v = static_cast<float>(y) / static_cast<float>(H - 1);
            // PQ values spanning 0..1000 nits (0..0.7518 PQ) with saturated primaries
            const float pq = 0.05f + 0.70f * u;
            float r = pq, g = pq * (1.0f - v * 0.7f), b = pq * v;
            const size_t idx = (static_cast<size_t>(y) * W + x) * 3;
            hdrRgb[idx + 0] = r;
            hdrRgb[idx + 1] = g;
            hdrRgb[idx + 2] = b;

            manualSdrRgb[idx + 0] = u;
            manualSdrRgb[idx + 1] = u * (1.0f - v * 0.5f);
            manualSdrRgb[idx + 2] = u * v;
        }
    }

    auto verifyEncode = [&](const char* label, const float* sdrPtr, const ExportConfig& cfg) -> bool {
        std::vector<uint8_t> jpeg;
        std::string err;
        if (!encodeUltraHdrJpeg(hdrRgb.data(), sdrPtr, W, H, cfg, jpeg, err)) {
            std::cerr << "FAIL [" << label << "]: " << err << "\n";
            return false;
        }
        const int valid = is_uhdr_image(jpeg.data(), static_cast<int>(jpeg.size()));
        if (valid != 1) {
            std::cerr << "FAIL [" << label << "]: is_uhdr_image returned " << valid << "\n";
            return false;
        }
        std::cout << "PASS [" << label << "]: " << jpeg.size() << " bytes\n";
        return true;
    };

    ExportConfig cfg;
    cfg.color.toneMap = ToneMapAlgorithm::Reinhard;
    if (!verifyEncode("AutoSDR/Reinhard/ACES13", nullptr, cfg)) return false;

    cfg.color.gamutMapping = GamutMapping::Clip;
    cfg.color.toneMap = ToneMapAlgorithm::RcmDrt;
    if (!verifyEncode("AutoSDR/RcmDrt/Clip", nullptr, cfg)) return false;

    cfg.color.toneMap = ToneMapAlgorithm::Clip;
    cfg.color.monoGainmap = true;
    if (!verifyEncode("AutoSDR/Clip/MonoGM", nullptr, cfg)) return false;

    cfg.color.monoGainmap = false;
    cfg.color.bwSdr = true;
    cfg.color.toneMap = ToneMapAlgorithm::Reinhard;
    if (!verifyEncode("AutoSDR/BwSdr", nullptr, cfg)) return false;

    cfg.color.bwSdr = false;
    cfg.color.hdrInputSpace = HdrInputSpace::DisplayP3_PQ;
    cfg.color.sdrInputSpace = SdrInputSpace::DisplayP3_Gamma22;
    if (!verifyEncode("ManualSDR/P3_G22", manualSdrRgb.data(), cfg)) return false;

    cfg.color.sdrInputSpace = SdrInputSpace::Rec709_Gamma24;
    if (!verifyEncode("ManualSDR/Rec709_G24", manualSdrRgb.data(), cfg)) return false;

    cfg.color.sdrInputSpace = SdrInputSpace::sRGB_Gamma22;
    if (!verifyEncode("ManualSDR/sRGB_G22", manualSdrRgb.data(), cfg)) return false;

    // 4. Fast PQ LUT accuracy test across full dynamic range (including deep shadows & NaN/OOB)
    {
        float maxPqToLinErr = 0.0f;
        for (int i = 0; i <= 10000; ++i) {
            const float s = static_cast<float>(i) / 10000.0f;
            const float ref = pqToLinear(s);
            const float fast = pqToLinearFast(s);
            maxPqToLinErr = std::max(maxPqToLinErr, std::fabs(ref - fast));
        }
        if (maxPqToLinErr > 2e-5f) {
            std::cerr << "FAIL: pqToLinearFast max error too large: " << maxPqToLinErr << "\n";
            return false;
        }

        float maxLinToPqErr = 0.0f;
        // Sweep logarithmically from 1e-9 (0.00001 nits) to 1.0 (10,000 nits)
        for (int i = 0; i <= 10000; ++i) {
            const double t = static_cast<double>(i) / 10000.0;
            const float lin = (i == 0) ? 0.0f : static_cast<float>(std::pow(10.0, -9.0 + 9.0 * t));
            const float ref = linearToPq(lin);
            const float fast = linearToPqFast(lin);
            maxLinToPqErr = std::max(maxLinToPqErr, std::fabs(ref - fast));
        }
        if (maxLinToPqErr > 2e-5f) {
            std::cerr << "FAIL: linearToPqFast max error too large: " << maxLinToPqErr << "\n";
            return false;
        }

        const float nanVal = std::numeric_limits<float>::quiet_NaN();
        if (pqToLinearFast(nanVal) != 0.0f || linearToPqFast(nanVal) != 0.0f ||
            pqToLinearFast(-0.5f) != 0.0f || linearToPqFast(-0.5f) != 0.0f ||
            pqToLinearFast(1.5f) != 1.0f || linearToPqFast(1.5f) != 1.0f) {
            std::cerr << "FAIL: Fast LUT boundary/NaN clamping failed\n";
            return false;
        }
        std::cout << "PASS [PreviewLUTs]: pqToLinErr=" << maxPqToLinErr
                  << " linToPqErr=" << maxLinToPqErr << "\n";
    }

    // 5. Auto SDR preview color management verification (diffuse white, B&W, alpha, BT.2020/P3)
    {
        const int pw = 16, ph = 8;
        std::vector<float> hdrRgba(static_cast<size_t>(pw) * ph * 4);
        std::vector<float> outRgba(static_cast<size_t>(pw) * ph * 4, -1.0f);
        const float pq1000 = linearToPq(1000.0f / 10000.0f);
        for (int i = 0; i < pw * ph; ++i) {
            hdrRgba[static_cast<size_t>(i) * 4 + 0] = pq1000;
            hdrRgba[static_cast<size_t>(i) * 4 + 1] = pq1000;
            hdrRgba[static_cast<size_t>(i) * 4 + 2] = pq1000;
            hdrRgba[static_cast<size_t>(i) * 4 + 3] = 0.75f;
        }

        for (float diffuseWhite : {100.0f, 203.0f, 300.0f}) {
            for (HdrInputSpace hdrSpace : {HdrInputSpace::BT2020_PQ, HdrInputSpace::DisplayP3_PQ}) {
                PreviewConfig pcfg;
                pcfg.color.hdrInputSpace = hdrSpace;
                pcfg.color.toneMap = ToneMapAlgorithm::Clip;
                pcfg.color.sdrTmWhiteNits = 120.0f;
                pcfg.diffuseWhiteNits = diffuseWhite;

                renderAutoSdrPreviewRgba(
                    hdrRgba.data(), pw * 4 * static_cast<int>(sizeof(float)),
                    outRgba.data(), pw * 4 * static_cast<int>(sizeof(float)),
                    pw, ph, pcfg);

                // 1000-nit HDR clipped to 120-nit SDR white = 1.0 SDR white -> diffuseWhite nits PQ
                const float expectedPq = linearToPq(diffuseWhite / 10000.0f);
                if (std::fabs(outRgba[0] - expectedPq) > 2e-4f ||
                    std::fabs(outRgba[1] - expectedPq) > 2e-4f ||
                    std::fabs(outRgba[2] - expectedPq) > 2e-4f ||
                    outRgba[3] != 0.75f) {
                    std::cerr << "FAIL [AutoSDRPreview]: white=" << diffuseWhite
                              << " got=(" << outRgba[0] << "," << outRgba[1] << "," << outRgba[2]
                              << "," << outRgba[3] << ") expected=" << expectedPq << "\n";
                    return false;
                }
            }
        }

        // B&W Auto SDR on saturated color must yield neutral R==G==B in BT.2020 PQ
        for (int i = 0; i < pw * ph; ++i) {
            hdrRgba[static_cast<size_t>(i) * 4 + 0] = pq1000;
            hdrRgba[static_cast<size_t>(i) * 4 + 1] = 0.2f;
            hdrRgba[static_cast<size_t>(i) * 4 + 2] = 0.1f;
            hdrRgba[static_cast<size_t>(i) * 4 + 3] = 1.0f;
        }
        PreviewConfig bwCfg;
        bwCfg.color.hdrInputSpace = HdrInputSpace::BT2020_PQ;
        bwCfg.color.toneMap = ToneMapAlgorithm::RcmDrt;
        bwCfg.color.bwSdr = true;
        bwCfg.diffuseWhiteNits = 203.0f;
        renderAutoSdrPreviewRgba(
            hdrRgba.data(), pw * 4 * static_cast<int>(sizeof(float)),
            outRgba.data(), pw * 4 * static_cast<int>(sizeof(float)),
            pw, ph, bwCfg);
        if (std::fabs(outRgba[0] - outRgba[1]) > 2e-4f ||
            std::fabs(outRgba[1] - outRgba[2]) > 2e-4f) {
            std::cerr << "FAIL [AutoSDRPreview/BW]: non-neutral output ("
                      << outRgba[0] << "," << outRgba[1] << "," << outRgba[2] << ")\n";
            return false;
        }
        std::cout << "PASS [AutoSDRPreview]: diffuse white + B&W + gamut checks\n";
    }

    // 6. Manual dual-input SDR preview color management verification
    {
        const int pw = 4, ph = 4;
        std::vector<float> sdrRgba(static_cast<size_t>(pw) * ph * 4);
        std::vector<float> outRgba(static_cast<size_t>(pw) * ph * 4, -1.0f);

        // Pixel 0 = white (1,1,1), Pixel 1 = mid grey (0.5,0.5,0.5), Pixel 2 = pure red (1,0,0)
        for (int i = 0; i < pw * ph; ++i) {
            sdrRgba[static_cast<size_t>(i) * 4 + 0] = (i == 1) ? 0.5f : 1.0f;
            sdrRgba[static_cast<size_t>(i) * 4 + 1] = (i == 0) ? 1.0f : ((i == 1) ? 0.5f : 0.0f);
            sdrRgba[static_cast<size_t>(i) * 4 + 2] = (i == 0) ? 1.0f : ((i == 1) ? 0.5f : 0.0f);
            sdrRgba[static_cast<size_t>(i) * 4 + 3] = 0.5f;
        }

        const float diffuseWhite = 203.0f;
        const float expectedWhitePq = linearToPq(diffuseWhite / 10000.0f);
        const float expectedMidG22 = linearToPq(std::pow(0.5f, 2.2f) * diffuseWhite / 10000.0f);
        const float expectedMidG24 = linearToPq(std::pow(0.5f, 2.4f) * diffuseWhite / 10000.0f);

        for (SdrInputSpace sdrSpace :
             {SdrInputSpace::DisplayP3_Gamma22, SdrInputSpace::Rec709_Gamma24, SdrInputSpace::sRGB_Gamma22}) {
            for (HdrInputSpace hdrSpace : {HdrInputSpace::BT2020_PQ, HdrInputSpace::DisplayP3_PQ}) {
                PreviewConfig pcfg;
                pcfg.color.sdrInputSpace = sdrSpace;
                pcfg.color.hdrInputSpace = hdrSpace;
                pcfg.diffuseWhiteNits = diffuseWhite;

                renderManualSdrPreviewRgba(
                    sdrRgba.data(), pw * 4 * static_cast<int>(sizeof(float)),
                    outRgba.data(), pw * 4 * static_cast<int>(sizeof(float)),
                    pw, ph, pcfg);

                // White pixel check
                if (std::fabs(outRgba[0] - expectedWhitePq) > 2e-4f ||
                    std::fabs(outRgba[1] - expectedWhitePq) > 2e-4f ||
                    std::fabs(outRgba[2] - expectedWhitePq) > 2e-4f ||
                    outRgba[3] != 0.5f) {
                    std::cerr << "FAIL [ManualSDRPreview]: white mismatch\n";
                    return false;
                }
                // Mid-grey EOTF check (G2.4 vs G2.2)
                const float expMid =
                    (sdrSpace == SdrInputSpace::Rec709_Gamma24) ? expectedMidG24 : expectedMidG22;
                if (std::fabs(outRgba[4] - expMid) > 2e-4f ||
                    std::fabs(outRgba[5] - expMid) > 2e-4f ||
                    std::fabs(outRgba[6] - expMid) > 2e-4f) {
                    std::cerr << "FAIL [ManualSDRPreview]: mid-grey EOTF mismatch\n";
                    return false;
                }
                // Pure red gamut conversion: when going from smaller gamut to wider gamut,
                // green/blue components become strictly positive and R remains dominant.
                const float rr = outRgba[8], rg = outRgba[9], rb = outRgba[10];
                const bool samePrimaries =
                    (sdrSpace == SdrInputSpace::DisplayP3_Gamma22 && hdrSpace == HdrInputSpace::DisplayP3_PQ);
                if (samePrimaries) {
                    if (std::fabs(rr - expectedWhitePq) > 2e-4f || rg > 1e-5f || rb > 1e-5f) {
                        std::cerr << "FAIL [ManualSDRPreview]: P3->P3 red not preserved\n";
                        return false;
                    }
                } else {
                    // Note: Display P3 Red (0.680, 0.320) has x+y=1.0 (zero Z), so its blue
                    // component in BT.2020 is ~0 after non-negative clamping, while G is strictly > 0.
                    if (!(rr > rg && rg > 0.0f && rb >= 0.0f && rr < expectedWhitePq)) {
                        std::cerr << "FAIL [ManualSDRPreview]: wider gamut red mapping invalid ("
                                  << rr << "," << rg << "," << rb << ")\n";
                        return false;
                    }
                }
            }
        }
        std::cout << "PASS [ManualSDRPreview]: all 3 SDR x 2 HDR space combinations\n";
    }

    // 7. HUD overlay orientation (OFX bottom-up), HDR luminance safety, and renderWindow clipping
    {
        const int ow = 1920, oh = 1080;
        const float bgPq = linearToPq(100.0f / 10000.0f);
        std::vector<float> img(static_cast<size_t>(ow) * oh * 4);
        for (int i = 0; i < ow * oh; ++i) {
            img[static_cast<size_t>(i) * 4 + 0] = bgPq;
            img[static_cast<size_t>(i) * 4 + 1] = bgPq;
            img[static_cast<size_t>(i) * 4 + 2] = bgPq;
            img[static_cast<size_t>(i) * 4 + 3] = 1.0f;
        }

        const OverlayRect bounds{0, 0, ow, oh};
        drawSdrPreviewOverlayRgba(
            img.data(), ow * 4 * static_cast<int>(sizeof(float)),
            bounds, bounds, /*bottomUp=*/true,
            "SDR PREVIEW (Plugin)",
            "Auto SDR - P3 G2.2 @ 203 nits",
            203.0f);

        // In OFX bottom-up buffers, top-left is at high Y (near oh - 1) and low X.
        int topLeftModified = 0;
        float maxOverlayPq = 0.0f;
        for (int y = oh - 120; y < oh; ++y) {
            for (int x = 0; x < 900; ++x) {
                const size_t idx = (static_cast<size_t>(y) * ow + x) * 4;
                if (std::fabs(img[idx] - bgPq) > 1e-4f ||
                    std::fabs(img[idx + 1] - bgPq) > 1e-4f ||
                    std::fabs(img[idx + 2] - bgPq) > 1e-4f) {
                    ++topLeftModified;
                }
                maxOverlayPq = std::max(maxOverlayPq, std::max(img[idx], std::max(img[idx + 1], img[idx + 2])));
            }
        }
        int bottomHalfModified = 0;
        for (int y = 0; y < oh / 2; ++y) {
            for (int x = 0; x < ow; ++x) {
                const size_t idx = (static_cast<size_t>(y) * ow + x) * 4;
                if (std::fabs(img[idx] - bgPq) > 1e-6f) {
                    ++bottomHalfModified;
                }
            }
        }
        const float maxAllowedPq = linearToPq(260.0f / 10000.0f);
        if (topLeftModified < 1000 || bottomHalfModified != 0 || maxOverlayPq > maxAllowedPq) {
            std::cerr << "FAIL [PreviewOverlay]: topLeftModified=" << topLeftModified
                      << " bottomHalfModified=" << bottomHalfModified
                      << " maxOverlayPq=" << maxOverlayPq << "\n";
            return false;
        }

        // Tiny thumbnail must be safely skipped without touching pixels
        std::vector<float> thumb(64 * 36 * 4, bgPq);
        const OverlayRect tBounds{0, 0, 64, 36};
        drawSdrPreviewOverlayRgba(
            thumb.data(), 64 * 4 * static_cast<int>(sizeof(float)),
            tBounds, tBounds, /*bottomUp=*/true,
            "SDR PREVIEW (Plugin)", "Auto SDR", 203.0f);
        for (float v : thumb) {
            if (v != bgPq) {
                std::cerr << "FAIL [PreviewOverlay]: tiny thumbnail was modified\n";
                return false;
            }
        }
        std::cout << "PASS [PreviewOverlay]: top-left OFX orientation + HDR luminance ("
                  << topLeftModified << " px, maxPQ=" << maxOverlayPq << ")\n";

        // Centered warning/error alert overlay check
        std::vector<float> alertImg(static_cast<size_t>(ow) * oh * 4);
        for (int i = 0; i < ow * oh; ++i) {
            alertImg[static_cast<size_t>(i) * 4 + 0] = bgPq;
            alertImg[static_cast<size_t>(i) * 4 + 1] = bgPq;
            alertImg[static_cast<size_t>(i) * 4 + 2] = bgPq;
            alertImg[static_cast<size_t>(i) * 4 + 3] = 1.0f;
        }
        drawCenterAlertOverlayRgba(
            alertImg.data(), ow * 4 * static_cast<int>(sizeof(float)),
            bounds, bounds, /*bottomUp=*/true,
            "EXPORT BLOCKED: PROXY / SCALED FRAME",
            "RenderScale 0.79x0.69 (3245x2160) < 1.00x",
            "Set Proxy to Full, OR enable 'Allow Proxy Resolution'",
            203.0f);

        int centerModified = 0;
        int cornerModified = 0;
        float maxAlertPq = 0.0f;
        for (int y = 0; y < oh; ++y) {
            for (int x = 0; x < ow; ++x) {
                const size_t idx = (static_cast<size_t>(y) * ow + x) * 4;
                const bool changed =
                    std::fabs(alertImg[idx] - bgPq) > 1e-4f ||
                    std::fabs(alertImg[idx + 1] - bgPq) > 1e-4f ||
                    std::fabs(alertImg[idx + 2] - bgPq) > 1e-4f;
                if (changed) {
                    if (x >= ow / 6 && x < (ow * 5) / 6 && y >= oh / 4 && y < (oh * 3) / 4) {
                        ++centerModified;
                    } else if (x < 40 && y < 40) {
                        ++cornerModified;
                    }
                }
                maxAlertPq = std::max(maxAlertPq, std::max(alertImg[idx], std::max(alertImg[idx + 1], alertImg[idx + 2])));
            }
        }
        const float maxAlertAllowedPq = linearToPq(270.0f / 10000.0f);
        if (centerModified < 50000 || cornerModified != 0 || maxAlertPq > maxAlertAllowedPq) {
            std::cerr << "FAIL [CenterAlertOverlay]: centerModified=" << centerModified
                      << " cornerModified=" << cornerModified
                      << " maxAlertPq=" << maxAlertPq << "\n";
            return false;
        }
        std::cout << "PASS [CenterAlertOverlay]: centered banner rendered ("
                  << centerModified << " px, maxPQ=" << maxAlertPq << ")\n";

        // Centered Success alert overlay check (green palette + checkmark)
        std::vector<float> okImg(static_cast<size_t>(ow) * oh * 4);
        for (int i = 0; i < ow * oh; ++i) {
            okImg[static_cast<size_t>(i) * 4 + 0] = bgPq;
            okImg[static_cast<size_t>(i) * 4 + 1] = bgPq;
            okImg[static_cast<size_t>(i) * 4 + 2] = bgPq;
            okImg[static_cast<size_t>(i) * 4 + 3] = 1.0f;
        }
        drawCenterAlertOverlayRgba(
            okImg.data(), ow * 4 * static_cast<int>(sizeof(float)),
            bounds, bounds, /*bottomUp=*/true,
            "EXPORT SUCCEEDED",
            "3245x2160 | 1420.5 KB | 118 ms | EXIF (43 tags)",
            "L1013364_20261221_233000_f0.uhdr.jpg",
            203.0f,
            OverlayAlertStyle::Success);

        int okCenterModified = 0;
        int greenDominantPx = 0;
        for (int y = oh / 4; y < (oh * 3) / 4; ++y) {
            for (int x = ow / 6; x < (ow * 5) / 6; ++x) {
                const size_t idx = (static_cast<size_t>(y) * ow + x) * 4;
                if (std::fabs(okImg[idx] - bgPq) > 1e-4f ||
                    std::fabs(okImg[idx + 1] - bgPq) > 1e-4f ||
                    std::fabs(okImg[idx + 2] - bgPq) > 1e-4f) {
                    ++okCenterModified;
                }
                if (okImg[idx + 1] > okImg[idx] + 0.05f && okImg[idx + 1] > okImg[idx + 2] + 0.02f) {
                    ++greenDominantPx;
                }
            }
        }
        if (okCenterModified < 50000 || greenDominantPx < 1000) {
            std::cerr << "FAIL [SuccessAlertOverlay]: okCenterModified=" << okCenterModified
                      << " greenDominantPx=" << greenDominantPx << "\n";
            return false;
        }
        std::cout << "PASS [SuccessAlertOverlay]: green success card rendered ("
                  << okCenterModified << " px, greenAccent=" << greenDominantPx << " px)\n";

        // FrameFingerprint change-detection test (jitter immune, grading change sensitive)
        const int fw = 320, fh = 180;
        std::vector<float> frameA(static_cast<size_t>(fw) * fh * 4, 0.45f);
        std::vector<float> frameJitter = frameA;
        for (size_t i = 0; i < frameJitter.size(); i += 4) {
            frameJitter[i] += 2e-4f;  // Tiny GPU rounding jitter -> must NOT trigger dismissal
        }
        std::vector<float> frameGraded = frameA;
        for (size_t i = 0; i < frameGraded.size(); i += 4) {
            frameGraded[i] += 0.01f;  // Small grading tweak -> MUST trigger dismissal
        }
        const FrameFingerprint fpBase =
            computeFrameFingerprintRgba(frameA.data(), fw * 4 * static_cast<int>(sizeof(float)), fw, fh);
        const FrameFingerprint fpJitter =
            computeFrameFingerprintRgba(frameJitter.data(), fw * 4 * static_cast<int>(sizeof(float)), fw, fh);
        const FrameFingerprint fpGraded =
            computeFrameFingerprintRgba(frameGraded.data(), fw * 4 * static_cast<int>(sizeof(float)), fw, fh);
        if (frameFingerprintChanged(fpBase, fpJitter) || !frameFingerprintChanged(fpBase, fpGraded)) {
            std::cerr << "FAIL [FrameFingerprint]: change-detection threshold check failed\n";
            return false;
        }
        std::cout << "PASS [FrameFingerprint]: jitter-tolerant & grading-change sensitive\n";
    }

    // 8. Exiv2 EXIF extraction, sanitization, and UltraHDR round-trip embedding self-test
    {
        const std::string nativeSamplePath =
            (std::filesystem::temp_directory_path() / "sample_photos" / "SAMPLE_0001.DNG").string();
        const std::string posixSamplePath = "media/photos/IMG_0001.CR3";
        const std::string windowsSamplePath = "media\\photos\\IMG_0002.ARW";
        const std::string mixedSamplePath = "media/sub\\IMG_0003.NEF";
        if (extractFilenameStemUtf8(nativeSamplePath) != "SAMPLE_0001" ||
            extractFilenameStemUtf8(posixSamplePath) != "IMG_0001" ||
            extractFilenameStemUtf8(windowsSamplePath) != "IMG_0002" ||
            extractFilenameStemUtf8(mixedSamplePath) != "IMG_0003" ||
            !extractFilenameStemUtf8("media/photos/").empty() ||
            !extractFilenameStemUtf8("media\\photos\\").empty() ||
            !extractFilenameStemUtf8("").empty()) {
            std::cerr << "FAIL [ExifMetadata]: extractFilenameStemUtf8 mismatch\n";
            return false;
        }

        // Empty / nonexistent path must cleanly report unavailable
        const SourceExifInfo emptyInfo = inspectSourceExif("", false);
        const SourceExifInfo missingInfo = inspectSourceExif("nonexistent_file_12345.dng", true);
        if (emptyInfo.available || missingInfo.available) {
            std::cerr << "FAIL [ExifMetadata]: expected unavailable for empty/missing path\n";
            return false;
        }

        auto appendU16LE = [](std::vector<uint8_t>& buf, uint16_t v) {
            buf.push_back(static_cast<uint8_t>(v & 0xFF));
            buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        };
        auto appendU32LE = [](std::vector<uint8_t>& buf, uint32_t v) {
            buf.push_back(static_cast<uint8_t>(v & 0xFF));
            buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
            buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
            buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
        };
        auto appendIfdEntry = [&](std::vector<uint8_t>& buf, uint16_t tag, uint16_t type, uint32_t count, uint32_t valOrOff) {
            appendU16LE(buf, tag);
            appendU16LE(buf, type);
            appendU32LE(buf, count);
            appendU32LE(buf, valOrOff);
        };

        // Build synthetic TIFF/EXIF payload with Make="SONY", Orientation=6, ExposureTime=1/250, ISO=400, ColorSpace=1 (sRGB)
        std::vector<uint8_t> tiff;
        tiff.push_back('I'); tiff.push_back('I');
        appendU16LE(tiff, 0x002A);
        appendU32LE(tiff, 8);

        // IFD0 (3 entries): offset 8..50
        appendU16LE(tiff, 3);
        appendIfdEntry(tiff, 0x010F, 2, 5, 50);   // Make = "SONY"
        appendIfdEntry(tiff, 0x0112, 3, 1, 6);    // Orientation = 6 (must be reset to 1!)
        appendIfdEntry(tiff, 0x8769, 4, 1, 56);   // ExifIFD pointer
        appendU32LE(tiff, 0);

        // Offset 50: "SONY\0\0"
        const char makeStr[] = "SONY";
        tiff.insert(tiff.end(), makeStr, makeStr + 5);
        tiff.push_back(0);

        // Offset 56: ExifIFD (3 entries): 2 + 3*12 + 4 = 42 bytes -> offset 56..98
        appendU16LE(tiff, 3);
        appendIfdEntry(tiff, 0x829A, 5, 1, 98);   // ExposureTime = 1/250
        appendIfdEntry(tiff, 0x8827, 3, 1, 400);  // ISO = 400
        appendIfdEntry(tiff, 0xA001, 3, 1, 1);    // ColorSpace = sRGB (must become 65535!)
        appendU32LE(tiff, 0);

        // Offset 98: RATIONAL 1/250
        appendU32LE(tiff, 1);
        appendU32LE(tiff, 250);

        // Wrap in minimal JPEG (SOI + APP1 Exif + EOI)
        std::vector<uint8_t> jpg;
        jpg.push_back(0xFF); jpg.push_back(0xD8);
        jpg.push_back(0xFF); jpg.push_back(0xE1);
        const uint16_t app1Len = static_cast<uint16_t>(2 + 6 + tiff.size());
        jpg.push_back(static_cast<uint8_t>((app1Len >> 8) & 0xFF));
        jpg.push_back(static_cast<uint8_t>(app1Len & 0xFF));
        const uint8_t exifHdr[6] = {'E', 'x', 'i', 'f', 0, 0};
        jpg.insert(jpg.end(), exifHdr, exifHdr + 6);
        jpg.insert(jpg.end(), tiff.begin(), tiff.end());
        jpg.push_back(0xFF); jpg.push_back(0xD9);

        const std::filesystem::path tmpSrcJpg =
            std::filesystem::temp_directory_path() / "hdrgm_exif_src_test.jpg";
        const std::filesystem::path tmpOutUhdr =
            std::filesystem::temp_directory_path() / "hdrgm_exif_out_test.uhdr.jpg";
        {
            std::ofstream out(tmpSrcJpg, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(jpg.data()),
                      static_cast<std::streamsize>(jpg.size()));
        }

        const SourceExifInfo srcInfo = inspectSourceExif(tmpSrcJpg.string(), false);
        if (!srcInfo.available || srcInfo.statusSummary.find("SONY") == std::string::npos ||
            srcInfo.statusSummary.find("ISO400") == std::string::npos) {
            std::cerr << "FAIL [ExifMetadata]: inspectSourceExif summary unexpected: "
                      << srcInfo.statusSummary << "\n";
            std::error_code ec;
            std::filesystem::remove(tmpSrcJpg, ec);
            return false;
        }

        // Encode UltraHDR JPEG with EXIF preserved and verify libultrahdr embeds it cleanly
        constexpr int ew = 64, eh = 48;
        std::vector<float> hdrBuf(static_cast<size_t>(ew) * eh * 3, 0.5f);
        ExportConfig ecfg;
        ecfg.preserveExif = true;
        ecfg.exifSourcePath = tmpSrcJpg.string();

        const ExportResult eres =
            exportUltraHdrJpegToFile(hdrBuf.data(), nullptr, ew, eh, ecfg, tmpOutUhdr.string());
        if (!eres.ok || !eres.exifWritten || eres.exifTagCount < 4) {
            std::cerr << "FAIL [ExifMetadata]: UltraHDR export with EXIF failed: "
                      << eres.errorMessage << " exifWritten=" << eres.exifWritten << "\n";
            std::error_code ec;
            std::filesystem::remove(tmpSrcJpg, ec);
            std::filesystem::remove(tmpOutUhdr, ec);
            return false;
        }

        // Read back exported UltraHDR JPEG via Exiv2 + libultrahdr decoder
        std::vector<uint8_t> outBytes;
        {
            std::ifstream in(tmpOutUhdr, std::ios::binary);
            outBytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        uhdr_codec_private_t* dec = uhdr_create_decoder();
        uhdr_compressed_image_t comp{};
        comp.data = outBytes.data();
        comp.data_sz = outBytes.size();
        comp.capacity = outBytes.size();
        uhdr_dec_set_image(dec, &comp);
        const bool probeOk = (uhdr_dec_probe(dec).error_code == UHDR_CODEC_OK);
        uhdr_mem_block_t* decExif = uhdr_dec_get_exif(dec);
        const bool hasDecExif = (decExif && decExif->data && decExif->data_sz > 16);
        const bool decOk = (uhdr_decode(dec).error_code == UHDR_CODEC_OK);
        uhdr_release_decoder(dec);

        const SourceExifInfo outInfo = inspectSourceExif(tmpOutUhdr.string(), false);
        std::error_code ec;
        std::filesystem::remove(tmpSrcJpg, ec);
        std::filesystem::remove(tmpOutUhdr, ec);

        if (!probeOk || !hasDecExif || !decOk || !outInfo.available ||
            outInfo.statusSummary.find("SONY") == std::string::npos) {
            std::cerr << "FAIL [ExifMetadata]: round-trip UltraHDR EXIF verification failed\n";
            return false;
        }
        std::cout << "PASS [ExifMetadata]: Exiv2 + UltraHDR round-trip (" << outInfo.statusSummary << ")\n";
    }

    return true;
}

bool runRawDumpEncode(
    const std::string& rawRgbPath,
    int width,
    int height,
    const std::string& outJpgPath,
    const std::string& outP3PqRawPath,
    const std::string& gamutStr,
    const std::string& tonemapStr) {
    using namespace hdrgm;

    const size_t expectedFloats = static_cast<size_t>(width) * height * 3;
    std::vector<float> hdrRgb(expectedFloats);
    std::ifstream in(rawRgbPath, std::ios::binary);
    if (!in.is_open()) {
        std::cerr << "Failed to open raw float32 RGB file: " << rawRgbPath << "\n";
        return false;
    }
    in.read(reinterpret_cast<char*>(hdrRgb.data()),
            static_cast<std::streamsize>(expectedFloats * sizeof(float)));
    if (!in.good()) {
        std::cerr << "Failed to read expected bytes from: " << rawRgbPath << "\n";
        return false;
    }

    ExportConfig cfg;
    cfg.color.hdrInputSpace = HdrInputSpace::BT2020_PQ;
    cfg.color.gamutMapping = (gamutStr == "clip") ? GamutMapping::Clip : GamutMapping::CompressACES13;
    if (tonemapStr == "clip") cfg.color.toneMap = ToneMapAlgorithm::Clip;
    else if (tonemapStr == "rcm_drt") cfg.color.toneMap = ToneMapAlgorithm::RcmDrt;
    else cfg.color.toneMap = ToneMapAlgorithm::Reinhard;

    if (!outP3PqRawPath.empty()) {
        std::vector<float> p3Pq(expectedFloats);
        convertHdrToP3Pq(hdrRgb.data(), p3Pq.data(), width, height,
                         cfg.color.hdrInputSpace, cfg.color.gamutMapping);
        std::ofstream dump(outP3PqRawPath, std::ios::binary | std::ios::trunc);
        dump.write(reinterpret_cast<const char*>(p3Pq.data()),
                   static_cast<std::streamsize>(expectedFloats * sizeof(float)));
    }

    const ExportResult res = exportUltraHdrJpegToFile(
        hdrRgb.data(), nullptr, width, height, cfg, outJpgPath);
    if (!res.ok) {
        std::cerr << "Export failed: " << res.errorMessage << "\n";
        return false;
    }
    std::cout << "Exported " << res.outputPath << " (" << res.outputBytes
              << " bytes, " << res.elapsedMs << " ms)\n";
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 1) {
        return runSelfTests() ? 0 : 1;
    }
    if (argc >= 3 && std::string(argv[1]) == "--inspect-exif") {
        using namespace hdrgm;
        const std::string srcPath = argv[2];
        const SourceExifInfo infoEn = inspectSourceExif(srcPath, false);
        const SourceExifInfo infoZh = inspectSourceExif(srcPath, true);
        std::cout << "File: " << srcPath << "\n"
                  << "  Stem: " << extractFilenameStemUtf8(srcPath) << "\n"
                  << "  Available: " << (infoEn.available ? "yes" : "no")
                  << " (raw=" << infoEn.rawTagCount << ", cleaned=" << infoEn.cleanedTagCount << ")\n"
                  << "  Summary EN: " << infoEn.statusSummary << "\n"
                  << "  Summary ZH: " << infoZh.statusSummary << "\n";
        std::vector<uint8_t> app1;
        std::string err;
        int tags = 0;
        if (buildCleanExifForJpegExport(srcPath, 3840, 2560, app1, err, &tags)) {
            std::cout << "  Encoded APP1: " << app1.size() << " bytes (" << tags << " tags)\n";
        } else {
            std::cout << "  Encode failed: " << err << "\n";
            return 1;
        }
        return 0;
    }
    if (argc >= 6 && std::string(argv[1]) == "--encode-raw") {
        const std::string rawPath = argv[2];
        const int w = std::stoi(argv[3]);
        const int h = std::stoi(argv[4]);
        const std::string outJpg = argv[5];
        const std::string outP3Raw = (argc >= 7) ? argv[6] : "";
        const std::string gamut = (argc >= 8) ? argv[7] : "compress";
        const std::string tonemap = (argc >= 9) ? argv[8] : "reinhard";
        return runRawDumpEncode(rawPath, w, h, outJpg, outP3Raw, gamut, tonemap) ? 0 : 1;
    }
    std::cerr << "Usage:\n"
              << "  test_pipeline\n"
              << "  test_pipeline --encode-raw <in.f32> <W> <H> <out.uhdr.jpg> [out_p3pq.f32] [compress|clip] [reinhard|clip|rcm_drt]\n";
    return 2;
}
