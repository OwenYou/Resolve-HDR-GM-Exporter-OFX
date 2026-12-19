#pragma once

#include <string>

namespace hdrgm {

// Opens a native OS folder picker dialog.
// Returns true and writes the selected UTF-8 path to outFolder if the user confirms.
bool pickFolderDialog(const std::string& initialFolderUtf8, std::string& outFolderUtf8);

// Opens the given folder in Windows Explorer / macOS Finder.
bool openFolderInExplorer(const std::string& folderUtf8);

// Returns a sensible default output folder (e.g. <User>/Desktop/HDRGainMap or <User>/Desktop).
std::string getDefaultOutputFolderUtf8();

}  // namespace hdrgm
