#include "uhdr_exporter.h"

#include "exif_metadata.h"

#include <ultrahdr_api.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace hdrgm {
namespace {

std::filesystem::path utf8ToPath(const std::string& utf8) {
#ifdef _WIN32
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return std::filesystem::path(utf8);
    }
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(utf8);
#endif
}

struct EncoderGuard {
    uhdr_codec_private_t* enc = nullptr;
    ~EncoderGuard() {
        if (enc) {
            uhdr_release_encoder(enc);
        }
    }
};

bool checkUhdr(const uhdr_error_info_t& err, const char* where, std::string& outError) {
    if (err.error_code == UHDR_CODEC_OK) {
        return true;
    }
    outError = std::string("libultrahdr ") + where + " failed (code=" +
               std::to_string(static_cast<int>(err.error_code)) + ")";
    if (err.has_detail && err.detail[0] != '\0') {
        outError += ": ";
        outError += err.detail;
    }
    return false;
}

}  // namespace

bool encodeUltraHdrJpeg(
    const float* hdrRgb,
    const float* manualSdrRgb,
    int width,
    int height,
    const ExportConfig& cfg,
    std::vector<uint8_t>& outJpegBytes,
    std::string& outError,
    bool* outExifWritten,
    int* outExifTagCount) {
    if (outExifWritten) *outExifWritten = false;
    if (outExifTagCount) *outExifTagCount = 0;
    if (!hdrRgb || width <= 0 || height <= 0) {
        outError = "Invalid HDR image dimensions or buffer.";
        return false;
    }

    const bool autoSdr = (manualSdrRgb == nullptr);
    const bool monoGainmap = cfg.color.monoGainmap;
    const bool bwSdr = autoSdr && cfg.color.bwSdr;

    if (monoGainmap && bwSdr) {
        outError = "Mono Gainmap cannot be combined with B&W SDR (grey SDR cannot reconstruct color HDR with 1-ch gain).";
        return false;
    }

    const bool effectiveForceRgb = monoGainmap ? false : (cfg.forceRgbMetadata || bwSdr);

    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);

    // 1. Convert HDR input (BT.2020 PQ or Display P3 PQ) -> Display P3 PQ float32 [0, 1].
    std::vector<float> p3PqRgb(pixelCount * 3);
    convertHdrToP3Pq(
        hdrRgb,
        p3PqRgb.data(),
        width,
        height,
        cfg.color.hdrInputSpace,
        cfg.color.gamutMapping);

    // 2. Pack Display P3 PQ HDR -> RGBA1010102.
    std::vector<uint32_t> packedHdr(pixelCount);
    packRgba1010102(p3PqRgb.data(), packedHdr.data(), width, height);

    // 3. Prepare Display P3 pure-gamma-2.2 SDR -> RGBA8888.
    std::vector<uint32_t> packedSdr(pixelCount);
    if (autoSdr) {
        toneMapP3PqToSdrRgba8888(p3PqRgb.data(), packedSdr.data(), width, height, cfg.color);
    } else {
        convertManualSdrToP3Rgba8888(
            manualSdrRgb, packedSdr.data(), width, height, cfg.color.sdrInputSpace);
    }

    // Release intermediate float buffer before libultrahdr allocates encoding memory.
    std::vector<float>().swap(p3PqRgb);

    // 4. Configure and run patched libultrahdr API-1 encoder.
    uhdr_raw_image_t hdrImg{};
    hdrImg.fmt = UHDR_IMG_FMT_32bppRGBA1010102;
    hdrImg.cg = UHDR_CG_DISPLAY_P3;
    hdrImg.ct = UHDR_CT_PQ;
    hdrImg.range = UHDR_CR_FULL_RANGE;
    hdrImg.w = static_cast<unsigned int>(width);
    hdrImg.h = static_cast<unsigned int>(height);
    hdrImg.planes[UHDR_PLANE_PACKED] = packedHdr.data();
    hdrImg.stride[UHDR_PLANE_PACKED] = static_cast<unsigned int>(width);

    uhdr_raw_image_t sdrImg{};
    sdrImg.fmt = UHDR_IMG_FMT_32bppRGBA8888;
    sdrImg.cg = UHDR_CG_DISPLAY_P3;
    sdrImg.ct = UHDR_CT_SRGB;  // Patched libultrahdr decodes UHDR_CT_SRGB with pure gamma 2.2.
    sdrImg.range = UHDR_CR_FULL_RANGE;
    sdrImg.w = static_cast<unsigned int>(width);
    sdrImg.h = static_cast<unsigned int>(height);
    sdrImg.planes[UHDR_PLANE_PACKED] = packedSdr.data();
    sdrImg.stride[UHDR_PLANE_PACKED] = static_cast<unsigned int>(width);

    EncoderGuard guard{uhdr_create_encoder()};
    if (!guard.enc) {
        outError = "uhdr_create_encoder() returned NULL.";
        return false;
    }

    const int quality = std::clamp(cfg.quality, 0, 100);
    const int gmScale = std::clamp(cfg.gainmapScale, 1, 128);
    const float gmGamma = std::max(cfg.gainmapGamma, 0.01f);
    const float peakNits = std::clamp(cfg.color.peakNits, 203.0f, 10000.0f);

    if (!checkUhdr(uhdr_enc_set_raw_image(guard.enc, &hdrImg, UHDR_HDR_IMG), "set_raw_image(HDR)", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_raw_image(guard.enc, &sdrImg, UHDR_SDR_IMG), "set_raw_image(SDR)", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_using_multi_channel_gainmap(guard.enc, monoGainmap ? 0 : 1), "set_multi_channel_gainmap", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_force_rgb_gainmap_metadata(guard.enc, effectiveForceRgb ? 1 : 0), "set_force_rgb_gainmap_metadata", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_gainmap_scale_factor(guard.enc, gmScale), "set_gainmap_scale_factor", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_gainmap_gamma(guard.enc, gmGamma), "set_gainmap_gamma", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_quality(guard.enc, quality, UHDR_BASE_IMG), "set_quality(base)", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_quality(guard.enc, quality, UHDR_GAIN_MAP_IMG), "set_quality(gainmap)", outError))
        return false;
    if (!checkUhdr(uhdr_enc_set_target_display_peak_brightness(guard.enc, peakNits), "set_target_display_peak_brightness", outError))
        return false;

    std::vector<uint8_t> exifApp1Payload;
    bool exifWritten = false;
    int exifTags = 0;
    if (cfg.preserveExif && !cfg.exifSourcePath.empty()) {
        std::string exifErr;
        if (buildCleanExifForJpegExport(cfg.exifSourcePath, width, height, exifApp1Payload, exifErr, &exifTags) &&
            !exifApp1Payload.empty()) {
            uhdr_mem_block_t exifBlock{};
            exifBlock.data = exifApp1Payload.data();
            exifBlock.data_sz = exifApp1Payload.size();
            exifBlock.capacity = exifApp1Payload.size();
            if (uhdr_enc_set_exif_data(guard.enc, &exifBlock).error_code == UHDR_CODEC_OK) {
                exifWritten = true;
            }
        }
    }

    if (!checkUhdr(uhdr_encode(guard.enc), "encode", outError))
        return false;

    if (outExifWritten) *outExifWritten = exifWritten;
    if (outExifTagCount) *outExifTagCount = exifWritten ? exifTags : 0;

    uhdr_compressed_image_t* stream = uhdr_get_encoded_stream(guard.enc);
    if (!stream || !stream->data || stream->data_sz == 0) {
        outError = "uhdr_get_encoded_stream() returned empty stream.";
        return false;
    }

    outJpegBytes.resize(stream->data_sz);
    std::memcpy(outJpegBytes.data(), stream->data, stream->data_sz);
    return true;
}

ExportResult exportUltraHdrJpegToFile(
    const float* hdrRgb,
    const float* manualSdrRgb,
    int width,
    int height,
    const ExportConfig& cfg,
    const std::string& outputPathUtf8) {
    ExportResult res;
    res.outputPath = outputPathUtf8;

    const auto t0 = std::chrono::steady_clock::now();

    std::vector<uint8_t> jpegBytes;
    if (!encodeUltraHdrJpeg(
            hdrRgb, manualSdrRgb, width, height, cfg, jpegBytes, res.errorMessage,
            &res.exifWritten, &res.exifTagCount)) {
        return res;
    }

    try {
        const std::filesystem::path fsPath = utf8ToPath(outputPathUtf8);
        if (fsPath.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(fsPath.parent_path(), ec);
        }

        std::ofstream out(fsPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            res.errorMessage = "Failed to open output file for writing: " + outputPathUtf8;
            return res;
        }
        out.write(reinterpret_cast<const char*>(jpegBytes.data()),
                  static_cast<std::streamsize>(jpegBytes.size()));
        if (!out.good()) {
            res.errorMessage = "I/O error while writing output file: " + outputPathUtf8;
            return res;
        }
        out.close();
    } catch (const std::exception& e) {
        res.errorMessage = std::string("Filesystem error: ") + e.what();
        return res;
    }

    const auto t1 = std::chrono::steady_clock::now();
    res.elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    res.outputBytes = jpegBytes.size();
    res.ok = true;
    return res;
}

}  // namespace hdrgm
