#include "build_info.h"
#include "color_pipeline.h"
#include "uhdr_exporter.h"

#include <ultrahdr_api.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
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
