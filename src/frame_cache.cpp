#include "frame_cache.h"

#include <sstream>

namespace hdrgm {

FrameCache& FrameCache::instance() {
    static FrameCache sInstance;
    return sInstance;
}

void FrameCache::setHdr(std::shared_ptr<CapturedFrame> frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    hdr_ = std::move(frame);
}

void FrameCache::setSdr(std::shared_ptr<CapturedFrame> frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    sdr_ = std::move(frame);
}

void FrameCache::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    hdr_.reset();
    sdr_.reset();
    lastStatus_ = "Cache cleared";
    lastFile_.clear();
}

std::shared_ptr<const CapturedFrame> FrameCache::getHdr() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return hdr_;
}

std::shared_ptr<const CapturedFrame> FrameCache::getSdr() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sdr_;
}

void FrameCache::setLastStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(mutex_);
    lastStatus_ = status;
}

std::string FrameCache::getLastStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastStatus_;
}

void FrameCache::setLastFile(const std::string& filename) {
    std::lock_guard<std::mutex> lock(mutex_);
    lastFile_ = filename;
}

std::string FrameCache::getLastFile() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastFile_;
}

std::string FrameCache::formatSlotSummary() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::ostringstream oss;
    oss << "State: " << (lastStatus_.empty() ? "Idle" : lastStatus_) << "\n";
    if (!lastFile_.empty()) {
        oss << "File: " << lastFile_ << "\n";
    }
    oss << "HDR: ";
    if (hdr_ && hdr_->valid()) {
        oss << hdr_->width << "x" << hdr_->height << " (f" << static_cast<long long>(hdr_->time) << ")";
    } else {
        oss << "Empty";
    }
    oss << "\nSDR: ";
    if (sdr_ && sdr_->valid()) {
        oss << sdr_->width << "x" << sdr_->height << " (f" << static_cast<long long>(sdr_->time) << ")";
    } else {
        oss << "Empty";
    }
    return oss.str();
}

}  // namespace hdrgm
