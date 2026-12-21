#pragma once

#include "color_pipeline.h"
#include "i18n.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hdrgm {

struct CapturedFrame {
    int width = 0;
    int height = 0;
    double time = 0.0;
    std::string sourceFilePath;  // Optional UTF-8 source media path probed at capture time
    std::vector<float> rgb;      // Top-down interleaved RGB float32, size = width * height * 3

    bool valid() const {
        return width > 0 && height > 0 &&
               rgb.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 3;
    }
};

struct StatusSnapshot {
    std::string state;
    std::string lastFile;
    std::string hdrSlot;
    std::string sdrSlot;
};

// Process-wide thread-safe single-frame cache shared across Timeline/Clip OFX instances
// so switching Grade Versions or Multi Master views never loses a captured HDR/SDR slot.
class FrameCache {
public:
    static FrameCache& instance();

    void setHdr(std::shared_ptr<CapturedFrame> frame);
    void setSdr(std::shared_ptr<CapturedFrame> frame);
    void clear();

    std::shared_ptr<const CapturedFrame> getHdr() const;
    std::shared_ptr<const CapturedFrame> getSdr() const;

    void setLastStatus(const std::string& status);
    std::string getLastStatus() const;

    void setLastFile(const std::string& filename);
    std::string getLastFile() const;

    StatusSnapshot getStatusSnapshot() const;
    std::string formatSlotSummary() const;

private:
    FrameCache() = default;

    mutable std::mutex mutex_;
    std::shared_ptr<CapturedFrame> hdr_;
    std::shared_ptr<CapturedFrame> sdr_;
    std::string lastStatus_ = i18n::kStatusIdle;
    std::string lastFile_;
};

}  // namespace hdrgm
