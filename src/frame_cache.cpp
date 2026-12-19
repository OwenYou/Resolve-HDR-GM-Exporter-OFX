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
    lastStatus_ = i18n::kStatusCacheCleared;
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

StatusSnapshot FrameCache::getStatusSnapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    StatusSnapshot snap;
    snap.state = lastStatus_.empty() ? i18n::kStatusIdle : lastStatus_;
    snap.lastFile = lastFile_.empty() ? "-" : lastFile_;

    if (hdr_ && hdr_->valid()) {
        std::ostringstream oss;
        oss << hdr_->width << "x" << hdr_->height
            << i18n::kFramePrefix << static_cast<long long>(hdr_->time) << i18n::kFrameSuffix;
        snap.hdrSlot = oss.str();
    } else {
        snap.hdrSlot = i18n::kStatusEmpty;
    }

    if (sdr_ && sdr_->valid()) {
        std::ostringstream oss;
        oss << sdr_->width << "x" << sdr_->height
            << i18n::kFramePrefix << static_cast<long long>(sdr_->time) << i18n::kFrameSuffix;
        snap.sdrSlot = oss.str();
    } else {
        snap.sdrSlot = i18n::kStatusEmpty;
    }

    return snap;
}

std::string FrameCache::formatSlotSummary() const {
    const StatusSnapshot snap = getStatusSnapshot();
    std::ostringstream oss;
    oss << i18n::kLabelStatusState << ": " << snap.state << "\n";
    if (snap.lastFile != "-") {
        oss << i18n::kLabelStatusFile << ": " << snap.lastFile << "\n";
    }
    oss << i18n::kLabelStatusHdr << ": " << snap.hdrSlot << "\n"
        << i18n::kLabelStatusSdr << ": " << snap.sdrSlot;
    return oss.str();
}

}  // namespace hdrgm
