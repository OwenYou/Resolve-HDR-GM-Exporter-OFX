#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hdrgm {

struct SourceExifInfo {
    bool available = false;        // True if source file exists and yielded usable EXIF tags
    std::string sourcePath;        // Original UTF-8 file path
    std::string statusSummary;     // Concise 1-line UI status for the Inspector
    int rawTagCount = 0;           // Raw EXIF tag count read from source
    int cleanedTagCount = 0;       // Cleaned EXIF tag count ready for JPEG export
};

// Inspect a source file on disk (UTF-8 path) via Exiv2 (with BMFF enabled) and return a concise
// availability/status summary. Performs metadata-only header reading.
SourceExifInfo inspectSourceExif(const std::string& pathUtf8, bool zhLabels);

// Read EXIF from source file (UTF-8 path), sanitize for an exported Ultra HDR JPEG of size
// (outWidth x outHeight), and produce an APP1 payload ready for uhdr_enc_set_exif_data():
//   "Exif\0\0" (6 bytes) + TIFF/EXIF binary blob (<= 65533 bytes).
// Returns true on success with non-empty outApp1Payload; on failure returns false and sets outError.
bool buildCleanExifForJpegExport(
    const std::string& pathUtf8,
    int outWidth,
    int outHeight,
    std::vector<uint8_t>& outApp1Payload,
    std::string& outError,
    int* outTagCount = nullptr);

// Extract UTF-8 filename stem (without directory or extension) from a UTF-8 path.
// Handles both '/' and '\' path separators consistently on Windows and macOS.
// Returns empty string if path is empty or ends with a directory separator.
std::string extractFilenameStemUtf8(const std::string& pathUtf8);

}  // namespace hdrgm
