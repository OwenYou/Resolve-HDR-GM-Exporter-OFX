#pragma once

#include "version_config.h"

namespace hdrgm {
namespace build_info {

// Semantic version (major.minor.bugfix), e.g. "0.1.0".
const char* versionString();

// Build number formatted as local date + time to the second: "YYYYMMDD-HHMMSS".
const char* buildNumber();

// Human-readable build timestamp: "YYYY-MM-DD HH:MM:SS".
const char* buildTimestamp();

// Short Git commit hash (7 chars, plus "-dirty" if tracked files have uncommitted edits, or "unknown").
const char* gitCommitShort();

// Full 40-char Git commit hash (plus "-dirty" if dirty, or "unknown").
const char* gitCommitFull();

// Combined label for OFX host metadata, e.g. "0.1.0 (build 20261219-223000, 20b70f0)".
const char* fullVersionLabel();

}  // namespace build_info
}  // namespace hdrgm
