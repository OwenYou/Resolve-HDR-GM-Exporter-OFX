#pragma once

#include "color_pipeline.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hdrgm {

struct ExportConfig {
    ColorPipelineConfig color;

    int quality = 95;              // [0, 100] for both base and gain map
    int gainmapScale = 1;          // [1, 128]
    float gainmapGamma = 1.0f;     // > 0
    bool forceRgbMetadata = false; // Force 3-ch ISO 21496-1 metadata (incompatible with monoGainmap)
    bool preserveExif = false;     // Read & sanitize EXIF from exifSourcePath into output APP1
    std::string exifSourcePath;    // UTF-8 source photo path (JPEG/RAW/HEIC/TIFF)
};

struct ExportResult {
    bool ok = false;
    std::string errorMessage;
    std::string outputPath;
    size_t outputBytes = 0;
    double elapsedMs = 0.0;
    bool exifWritten = false;
    int exifTagCount = 0;
};

// Encode Ultra HDR JPEG bytes in memory (API-1: raw P3 PQ HDR + raw P3 G2.2 SDR).
// If manualSdrRgb is nullptr, SDR is auto-generated from HDR via cfg.color.
// Both hdrRgb and manualSdrRgb (when provided) must be top-down interleaved float32 RGB
// of size (width * height * 3).
bool encodeUltraHdrJpeg(
    const float* hdrRgb,
    const float* manualSdrRgb,
    int width,
    int height,
    const ExportConfig& cfg,
    std::vector<uint8_t>& outJpegBytes,
    std::string& outError,
    bool* outExifWritten = nullptr,
    int* outExifTagCount = nullptr);

// End-to-end encode and write to disk (UTF-8 outputPath).
ExportResult exportUltraHdrJpegToFile(
    const float* hdrRgb,
    const float* manualSdrRgb,
    int width,
    int height,
    const ExportConfig& cfg,
    const std::string& outputPathUtf8);

}  // namespace hdrgm
