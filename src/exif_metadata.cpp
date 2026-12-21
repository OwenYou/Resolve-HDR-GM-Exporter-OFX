#include "exif_metadata.h"

#include <exiv2/exiv2.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <mutex>
#include <numeric>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#endif

namespace hdrgm {
namespace {

constexpr size_t kMaxJpegApp1PayloadBytes = 65533;  // 0xFFFF - 2 length bytes
constexpr uint8_t kExifHeaderBytes[6] = {'E', 'x', 'i', 'f', '\0', '\0'};

void ensureExiv2Initialized() {
    static std::once_flag once;
    std::call_once(once, []() {
        Exiv2::enableBMFF(true);
        Exiv2::LogMsg::setLevel(Exiv2::LogMsg::mute);
    });
}

#ifdef _WIN32
std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

std::string wideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

std::filesystem::path utf8ToPath(const std::string& utf8) {
    const std::wstring wide = utf8ToWide(utf8);
    return wide.empty() ? std::filesystem::path(utf8) : std::filesystem::path(wide);
}

// Read-only BasicIo backed by _wfopen + Win32 read-only file mapping so Exiv2 can open
// arbitrary UTF-8 Unicode paths (including Chinese/Japanese characters) on Windows without
// loading large 50-100 MB RAW files into heap memory.
class ReadOnlyWideFileIo final : public Exiv2::BasicIo {
public:
    explicit ReadOnlyWideFileIo(std::string utf8Path)
        : utf8Path_(std::move(utf8Path)), widePath_(utf8ToWide(utf8Path_)) {}

    ~ReadOnlyWideFileIo() override {
        close();
    }

    int open() override {
        close();
        if (widePath_.empty()) return 1;
        fp_ = _wfopen(widePath_.c_str(), L"rb");
        if (!fp_) return 1;
        struct _stat64 st{};
        if (_wstat64(widePath_.c_str(), &st) == 0 && st.st_size >= 0) {
            size_ = static_cast<size_t>(st.st_size);
        } else {
            _fseeki64(fp_, 0, SEEK_END);
            const __int64 endPos = _ftelli64(fp_);
            size_ = (endPos > 0) ? static_cast<size_t>(endPos) : 0;
            _fseeki64(fp_, 0, SEEK_SET);
        }
        return 0;
    }

    int close() override {
        munmap();
        if (fp_) {
            std::fclose(fp_);
            fp_ = nullptr;
        }
        return 0;
    }

    size_t write(const Exiv2::byte* /*data*/, size_t /*wcount*/) override { return 0; }
    size_t write(Exiv2::BasicIo& /*src*/) override { return 0; }
    int putb(Exiv2::byte /*data*/) override { return EOF; }

    Exiv2::DataBuf read(size_t rcount) override {
        if (rcount > size_) {
            throw Exiv2::Error(Exiv2::ErrorCode::kerInvalidMalloc);
        }
        Exiv2::DataBuf buf(rcount);
        const size_t n = read(buf.data(), buf.size());
        if (n == 0 && rcount > 0) {
            throw Exiv2::Error(Exiv2::ErrorCode::kerInputDataReadFailed);
        }
        buf.resize(n);
        return buf;
    }

    size_t read(Exiv2::byte* buf, size_t rcount) override {
        if (!fp_ || !buf || rcount == 0) return 0;
        return std::fread(buf, 1, rcount, fp_);
    }

    int getb() override {
        if (!fp_) return EOF;
        return std::fgetc(fp_);
    }

    void transfer(Exiv2::BasicIo& /*src*/) override {
        throw Exiv2::Error(Exiv2::ErrorCode::kerDataSourceOpenFailed, utf8Path_, "read-only");
    }

    int seek(int64_t offset, Position pos) override {
        if (!fp_) return 1;
        int origin = SEEK_SET;
        if (pos == Exiv2::BasicIo::cur) origin = SEEK_CUR;
        else if (pos == Exiv2::BasicIo::end) origin = SEEK_END;
        return _fseeki64(fp_, offset, origin) == 0 ? 0 : 1;
    }

    Exiv2::byte* mmap(bool isWriteable = false) override {
        if (isWriteable || !fp_ || size_ == 0) {
            return nullptr;
        }
        if (mappedPtr_) {
            return mappedPtr_;
        }
        const int fd = _fileno(fp_);
        if (fd < 0) return nullptr;
        HANDLE hFile = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
        if (hFile == INVALID_HANDLE_VALUE) return nullptr;

        hMap_ = CreateFileMappingW(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!hMap_) return nullptr;

        void* view = MapViewOfFile(hMap_, FILE_MAP_READ, 0, 0, 0);
        if (!view) {
            CloseHandle(hMap_);
            hMap_ = nullptr;
            return nullptr;
        }
        mappedPtr_ = static_cast<Exiv2::byte*>(view);
        return mappedPtr_;
    }

    int munmap() override {
        if (mappedPtr_) {
            UnmapViewOfFile(mappedPtr_);
            mappedPtr_ = nullptr;
        }
        if (hMap_) {
            CloseHandle(hMap_);
            hMap_ = nullptr;
        }
        return 0;
    }

    [[nodiscard]] size_t tell() const override {
        if (!fp_) return 0;
        const __int64 pos = _ftelli64(fp_);
        return pos > 0 ? static_cast<size_t>(pos) : 0;
    }

    [[nodiscard]] size_t size() const override {
        return size_;
    }

    [[nodiscard]] bool isopen() const override {
        return fp_ != nullptr;
    }

    [[nodiscard]] int error() const override {
        return fp_ ? std::ferror(fp_) : 1;
    }

    [[nodiscard]] bool eof() const override {
        return !fp_ || std::feof(fp_) != 0;
    }

    [[nodiscard]] const std::string& path() const noexcept override {
        return utf8Path_;
    }

    void populateFakeData() override {}

private:
    std::string utf8Path_;
    std::wstring widePath_;
    FILE* fp_ = nullptr;
    size_t size_ = 0;
    HANDLE hMap_ = nullptr;
    Exiv2::byte* mappedPtr_ = nullptr;
};
#else
std::filesystem::path utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(utf8);
}
#endif

Exiv2::Image::UniquePtr openExiv2ImageReadOnly(const std::string& pathUtf8) {
    ensureExiv2Initialized();
#ifdef _WIN32
    auto io = std::make_unique<ReadOnlyWideFileIo>(pathUtf8);
    return Exiv2::ImageFactory::open(std::move(io));
#else
    return Exiv2::ImageFactory::open(pathUtf8, /*useCurl=*/false);
#endif
}

std::string trimSpaces(std::string s) {
    while (!s.empty() && (s.back() == '\0' || s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    if (start > 0) {
        s.erase(0, start);
    }
    return s;
}

bool isWhitelistedIfd0Tag(uint16_t tag) {
    switch (tag) {
        case 0x010E:  // ImageDescription
        case 0x010F:  // Make
        case 0x0110:  // Model
        case 0x011A:  // XResolution
        case 0x011B:  // YResolution
        case 0x0128:  // ResolutionUnit
        case 0x0131:  // Software
        case 0x0132:  // DateTime
        case 0x013B:  // Artist
        case 0x013C:  // HostComputer
        case 0x8298:  // Copyright
            return true;
        default:
            return false;
    }
}

bool isExcludedPhotoTag(uint16_t tag) {
    switch (tag) {
        case 0x8828:  // OECF
        case 0x9101:  // ComponentsConfiguration
        case 0x9102:  // CompressedBitsPerPixel
        case 0x927C:  // MakerNote (unsafe to relocate across RAW->JPEG; key fields promoted separately)
        case 0xA001:  // ColorSpace (overridden to 65535 Uncalibrated)
        case 0xA002:  // PixelXDimension (overridden to outWidth)
        case 0xA003:  // PixelYDimension (overridden to outHeight)
        case 0xA005:  // InteroperabilityTag
        case 0xA20C:  // SpatialFrequencyResponse
        case 0xA302:  // CFAPattern
            return true;
        default:
            return false;
    }
}

bool hasNonEmptyKey(const Exiv2::ExifData& exif, const char* key) {
    const auto it = exif.findKey(Exiv2::ExifKey(key));
    if (it == exif.end()) return false;
    return !trimSpaces(it->toString()).empty();
}

// Build a clean, JPEG-safe ExifData from an arbitrary source image (RAW, DNG, CR3, ARW, RAF, NEF, HEIC, JPEG, TIFF).
// Strips RAW/TIFF pixel layout tags, DNG calibration matrices, SubIFDs, IFD1 thumbnail, and raw MakerNotes,
// while promoting lens/ISO/camera info from Exiv2 easy-access helpers into standard EXIF tags.
Exiv2::ExifData buildCleanedExifData(
    const Exiv2::ExifData& src,
    int outWidth,
    int outHeight) {
    Exiv2::ExifData dst;

    for (const auto& datum : src) {
        const std::string group = datum.groupName();
        const uint16_t tag = datum.tag();
        const size_t valueSize = datum.size();

        if (group == "Image") {
            if (!isWhitelistedIfd0Tag(tag) || valueSize > 8192) {
                continue;
            }
            dst.add(datum);
        } else if (group == "Photo") {
            if (isExcludedPhotoTag(tag) || valueSize > 16384) {
                continue;
            }
            dst.add(datum);
        } else if (group == "GPSInfo") {
            if (valueSize > 4096) {
                continue;
            }
            dst.add(datum);
        }
    }

    // Promote standard camera / lens / exposure fields from MakerNote or DNG tags when missing
    if (!hasNonEmptyKey(dst, "Exif.Image.Make")) {
        const auto it = Exiv2::make(src);
        if (it != src.end()) {
            const std::string v = trimSpaces(it->toString());
            if (!v.empty()) dst["Exif.Image.Make"] = v;
        }
    }
    if (!hasNonEmptyKey(dst, "Exif.Image.Model")) {
        auto it = Exiv2::model(src);
        if (it == src.end()) {
            it = src.findKey(Exiv2::ExifKey("Exif.Image.UniqueCameraModel"));
        }
        if (it != src.end()) {
            const std::string v = trimSpaces(it->toString());
            if (!v.empty()) dst["Exif.Image.Model"] = v;
        }
    }
    if (!hasNonEmptyKey(dst, "Exif.Photo.LensModel")) {
        const auto it = Exiv2::lensName(src);
        if (it != src.end()) {
            const std::string v = trimSpaces(it->print(&src));
            if (!v.empty() && v != "0" && v != "(0)") {
                dst["Exif.Photo.LensModel"] = v;
            }
        }
    }
    if (!hasNonEmptyKey(dst, "Exif.Photo.ISOSpeedRatings") &&
        !hasNonEmptyKey(dst, "Exif.Photo.RecommendedExposureIndex")) {
        const auto it = Exiv2::isoSpeed(src);
        if (it != src.end()) {
            try {
                const int64_t iso = it->toInt64();
                if (iso > 0 && iso <= 65535) {
                    dst["Exif.Photo.ISOSpeedRatings"] = static_cast<uint16_t>(iso);
                } else if (iso > 65535 && iso <= 10000000) {
                    dst["Exif.Photo.RecommendedExposureIndex"] = static_cast<uint32_t>(iso);
                }
            } catch (...) {
            }
        }
    }
    if (!hasNonEmptyKey(dst, "Exif.Photo.DateTimeOriginal")) {
        const auto it = src.findKey(Exiv2::ExifKey("Exif.Image.DateTimeOriginal"));
        if (it != src.end()) {
            const std::string v = trimSpaces(it->toString());
            if (!v.empty()) dst["Exif.Photo.DateTimeOriginal"] = v;
        }
    }
    if (!hasNonEmptyKey(dst, "Exif.Photo.ExposureTime")) {
        const auto it = Exiv2::exposureTime(src);
        if (it != src.end() && it->typeId() == Exiv2::unsignedRational) {
            dst["Exif.Photo.ExposureTime"] = it->toRational();
        }
    }
    if (!hasNonEmptyKey(dst, "Exif.Photo.FNumber")) {
        const auto it = Exiv2::fNumber(src);
        if (it != src.end() && it->typeId() == Exiv2::unsignedRational) {
            dst["Exif.Photo.FNumber"] = it->toRational();
        }
    }
    if (!hasNonEmptyKey(dst, "Exif.Photo.FocalLength")) {
        const auto it = Exiv2::focalLength(src);
        if (it != src.end() && it->typeId() == Exiv2::unsignedRational) {
            dst["Exif.Photo.FocalLength"] = it->toRational();
        }
    }

    // If nothing meaningful came from the source at all, keep dst empty so caller knows no EXIF exists.
    if (dst.empty()) {
        return dst;
    }

    // DaVinci Resolve hands OFX pixels already oriented upright: always force Orientation = 1
    // to prevent double-rotation in image viewers.
    dst["Exif.Image.Orientation"] = static_cast<uint16_t>(1);

    // Output is Display P3 Ultra HDR with an embedded Display P3 ICC profile:
    // mark EXIF ColorSpace as Uncalibrated (65535) so viewers honor the ICC profile.
    dst["Exif.Photo.ColorSpace"] = static_cast<uint16_t>(65535);

    if (outWidth > 0 && outHeight > 0) {
        dst["Exif.Photo.PixelXDimension"] = static_cast<uint32_t>(outWidth);
        dst["Exif.Photo.PixelYDimension"] = static_cast<uint32_t>(outHeight);
    }

    return dst;
}

std::string formatDecimal(double v, int maxDecimals) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(maxDecimals) << v;
    std::string s = oss.str();
    while (s.find('.') != std::string::npos && (s.back() == '0' || s.back() == '.')) {
        const bool wasDot = (s.back() == '.');
        s.pop_back();
        if (wasDot) break;
    }
    return s;
}

std::string formatConciseExifSummary(const Exiv2::ExifData& cleaned, bool zhLabels) {
    std::string camera;
    {
        std::string makeStr;
        std::string modelStr;
        if (const auto it = cleaned.findKey(Exiv2::ExifKey("Exif.Image.Make")); it != cleaned.end()) {
            makeStr = trimSpaces(it->toString());
        }
        if (const auto it = cleaned.findKey(Exiv2::ExifKey("Exif.Image.Model")); it != cleaned.end()) {
            modelStr = trimSpaces(it->toString());
        }
        if (!modelStr.empty()) {
            // Avoid redundant "LEICA CAMERA AG LEICA Q3" or "SONY ILCE-7RM5"
            camera = modelStr;
        } else if (!makeStr.empty()) {
            camera = makeStr;
        }
    }

    std::vector<std::string> shooting;
    if (const auto it = cleaned.findKey(Exiv2::ExifKey("Exif.Photo.FocalLength")); it != cleaned.end()) {
        try {
            const Exiv2::Rational r = it->toRational();
            if (r.second > 0 && r.first > 0) {
                const double mm = static_cast<double>(r.first) / static_cast<double>(r.second);
                shooting.push_back(formatDecimal(mm, 1) + "mm");
            }
        } catch (...) {
        }
    }
    if (const auto it = cleaned.findKey(Exiv2::ExifKey("Exif.Photo.FNumber")); it != cleaned.end()) {
        try {
            const Exiv2::Rational r = it->toRational();
            if (r.second > 0 && r.first > 0) {
                const double f = static_cast<double>(r.first) / static_cast<double>(r.second);
                shooting.push_back("f/" + formatDecimal(f, 1));
            }
        } catch (...) {
        }
    }
    if (const auto it = cleaned.findKey(Exiv2::ExifKey("Exif.Photo.ExposureTime")); it != cleaned.end()) {
        try {
            const Exiv2::Rational r = it->toRational();
            if (r.second > 0 && r.first > 0) {
                if (r.first < r.second) {
                    const int32_t g = std::gcd(r.first, r.second);
                    shooting.push_back(std::to_string(r.first / g) + "/" + std::to_string(r.second / g) + "s");
                } else {
                    const double sec = static_cast<double>(r.first) / static_cast<double>(r.second);
                    shooting.push_back(formatDecimal(sec, 1) + "s");
                }
            }
        } catch (...) {
        }
    }
    {
        auto it = cleaned.findKey(Exiv2::ExifKey("Exif.Photo.ISOSpeedRatings"));
        if (it == cleaned.end()) {
            it = cleaned.findKey(Exiv2::ExifKey("Exif.Photo.RecommendedExposureIndex"));
        }
        if (it != cleaned.end()) {
            try {
                const int64_t iso = it->toInt64();
                if (iso > 0) {
                    shooting.push_back("ISO" + std::to_string(iso));
                }
            } catch (...) {
            }
        }
    }

    std::ostringstream oss;
    if (!camera.empty()) {
        oss << camera;
    }
    if (!shooting.empty()) {
        if (!camera.empty()) oss << " | ";
        for (size_t i = 0; i < shooting.size(); ++i) {
            if (i > 0) oss << " ";
            oss << shooting[i];
        }
    }
    const size_t tagCount = cleaned.count();
    if (oss.tellp() > 0) {
        oss << " (" << tagCount << (zhLabels ? " 项)" : " tags)");
    } else {
        oss << (zhLabels ? "已读取 EXIF (" : "EXIF ready (")
            << tagCount << (zhLabels ? " 项)" : " tags)");
    }
    return oss.str();
}

}  // namespace

std::string extractFilenameStemUtf8(const std::string& pathUtf8) {
    if (pathUtf8.empty()) return {};
    // Normalize Windows backslashes so both '/' and '\' separators extract the same stem on every OS.
    // Replacing ASCII '\' (0x5C) is UTF-8 safe because multi-byte sequences only contain bytes >= 0x80.
    std::string normalized = pathUtf8;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    const std::filesystem::path p = utf8ToPath(normalized);
    const std::filesystem::path stem = p.stem();
#ifdef _WIN32
    return wideToUtf8(stem.wstring());
#else
    return stem.string();
#endif
}

SourceExifInfo inspectSourceExif(const std::string& pathUtf8, bool zhLabels) {
    SourceExifInfo info;
    info.sourcePath = pathUtf8;

    if (pathUtf8.empty()) {
        info.statusSummary = zhLabels ? "不可用（未检测到源路径）" : "Unavailable (no source path)";
        return info;
    }

    const std::filesystem::path fsPath = utf8ToPath(pathUtf8);
    std::error_code ec;
    if (!std::filesystem::exists(fsPath, ec) || ec) {
        info.statusSummary = zhLabels ? "不可用（找不到源文件）" : "Unavailable (file not found)";
        return info;
    }

    try {
        auto image = openExiv2ImageReadOnly(pathUtf8);
        if (!image) {
            info.statusSummary = zhLabels ? "不可用（不支持的文件格式）" : "Unavailable (unsupported format)";
            return info;
        }
        image->readMetadata();
        const Exiv2::ExifData& rawExif = image->exifData();
        info.rawTagCount = static_cast<int>(rawExif.count());
        if (rawExif.empty()) {
            info.statusSummary = zhLabels ? "不可用（源文件无 EXIF）" : "Unavailable (no EXIF in source)";
            return info;
        }

        const Exiv2::ExifData cleaned = buildCleanedExifData(rawExif, 0, 0);
        info.cleanedTagCount = static_cast<int>(cleaned.count());
        if (cleaned.empty()) {
            info.statusSummary = zhLabels ? "不可用（无可读 EXIF）" : "Unavailable (no usable EXIF)";
            return info;
        }

        info.available = true;
        info.statusSummary = formatConciseExifSummary(cleaned, zhLabels);
        return info;
    } catch (const std::exception&) {
        info.statusSummary = zhLabels ? "不可用（EXIF 读取失败）" : "Unavailable (EXIF read error)";
        return info;
    } catch (...) {
        info.statusSummary = zhLabels ? "不可用（EXIF 读取失败）" : "Unavailable (EXIF read error)";
        return info;
    }
}

bool buildCleanExifForJpegExport(
    const std::string& pathUtf8,
    int outWidth,
    int outHeight,
    std::vector<uint8_t>& outApp1Payload,
    std::string& outError,
    int* outTagCount) {
    outApp1Payload.clear();
    outError.clear();
    if (outTagCount) *outTagCount = 0;

    if (pathUtf8.empty()) {
        outError = "Source file path is empty.";
        return false;
    }

    const std::filesystem::path fsPath = utf8ToPath(pathUtf8);
    std::error_code ec;
    if (!std::filesystem::exists(fsPath, ec) || ec) {
        outError = "Source file does not exist.";
        return false;
    }

    try {
        auto image = openExiv2ImageReadOnly(pathUtf8);
        if (!image) {
            outError = "Exiv2 could not open source image.";
            return false;
        }
        image->readMetadata();
        const Exiv2::ExifData& rawExif = image->exifData();
        if (rawExif.empty()) {
            outError = "Source image has no EXIF metadata.";
            return false;
        }

        Exiv2::ExifData cleaned = buildCleanedExifData(rawExif, outWidth, outHeight);
        if (cleaned.empty()) {
            outError = "No exportable EXIF tags found in source image.";
            return false;
        }

        Exiv2::Blob tiffBlob;
        Exiv2::ExifParser::encode(tiffBlob, Exiv2::littleEndian, cleaned);

        // Defensive trim if an unusually large comment/tag pushes the APP1 payload past 64 KB.
        if (sizeof(kExifHeaderBytes) + tiffBlob.size() > kMaxJpegApp1PayloadBytes) {
            for (auto it = cleaned.begin(); it != cleaned.end();) {
                if (it->size() > 1024) {
                    it = cleaned.erase(it);
                } else {
                    ++it;
                }
            }
            tiffBlob.clear();
            Exiv2::ExifParser::encode(tiffBlob, Exiv2::littleEndian, cleaned);
        }

        if (tiffBlob.empty() || sizeof(kExifHeaderBytes) + tiffBlob.size() > kMaxJpegApp1PayloadBytes) {
            outError = "Encoded EXIF block is empty or exceeds JPEG APP1 64 KB limit.";
            return false;
        }

        outApp1Payload.reserve(sizeof(kExifHeaderBytes) + tiffBlob.size());
        outApp1Payload.insert(outApp1Payload.end(), kExifHeaderBytes, kExifHeaderBytes + sizeof(kExifHeaderBytes));
        outApp1Payload.insert(outApp1Payload.end(), tiffBlob.begin(), tiffBlob.end());

        if (outTagCount) {
            *outTagCount = static_cast<int>(cleaned.count());
        }
        return true;
    } catch (const std::exception& e) {
        outError = std::string("Exiv2 error: ") + e.what();
        return false;
    } catch (...) {
        outError = "Unknown Exiv2 error while reading/encoding EXIF.";
        return false;
    }
}

}  // namespace hdrgm
