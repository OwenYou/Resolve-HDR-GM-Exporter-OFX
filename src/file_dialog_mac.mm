#include "file_dialog.h"
#include "i18n.h"

#ifdef __APPLE__

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>

#include <filesystem>

namespace hdrgm {

bool pickFolderDialog(const std::string& initialFolderUtf8, std::string& outFolderUtf8) {
    __block bool picked = false;
    __block std::string chosen;

    auto runPanel = ^{
        @autoreleasepool {
            NSOpenPanel* panel = [NSOpenPanel openPanel];
            [panel setCanChooseDirectories:YES];
            [panel setCanChooseFiles:NO];
            [panel setAllowsMultipleSelection:NO];
            [panel setCanCreateDirectories:YES];
            NSString* titleStr = [NSString stringWithUTF8String:i18n::kDialogTitleUtf8];
            if (titleStr) {
                [panel setTitle:titleStr];
            }

            if (!initialFolderUtf8.empty()) {
                NSString* initPath = [NSString stringWithUTF8String:initialFolderUtf8.c_str()];
                if (initPath) {
                    [panel setDirectoryURL:[NSURL fileURLWithPath:initPath isDirectory:YES]];
                }
            }

            if ([panel runModal] == NSModalResponseOK) {
                NSURL* url = [[panel URLs] firstObject];
                if (url && [url path]) {
                    chosen = [[url path] UTF8String];
                    picked = !chosen.empty();
                }
            }
        }
    };

    if ([NSThread isMainThread]) {
        runPanel();
    } else {
        dispatch_sync(dispatch_get_main_queue(), runPanel);
    }

    if (picked) {
        outFolderUtf8 = chosen;
    }
    return picked;
}

bool openFolderInExplorer(const std::string& folderUtf8) {
    if (folderUtf8.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(folderUtf8), ec);

    __block bool ok = false;
    auto openAction = ^{
        @autoreleasepool {
            NSString* path = [NSString stringWithUTF8String:folderUtf8.c_str()];
            if (path) {
                NSURL* url = [NSURL fileURLWithPath:path isDirectory:YES];
                ok = [[NSWorkspace sharedWorkspace] openURL:url] == YES;
            }
        }
    };

    if ([NSThread isMainThread]) {
        openAction();
    } else {
        dispatch_async(dispatch_get_main_queue(), openAction);
        ok = true;
    }
    return ok;
}

std::string getDefaultOutputFolderUtf8() {
    @autoreleasepool {
        NSArray<NSString*>* dirs =
            NSSearchPathForDirectoriesInDomains(NSDesktopDirectory, NSUserDomainMask, YES);
        if ([dirs count] > 0) {
            NSString* desktop = [dirs firstObject];
            NSString* out = [desktop stringByAppendingPathComponent:@"HDRGainMap_Exports"];
            if (out) {
                return std::string([out UTF8String]);
            }
        }
    }
    return "/tmp/HDRGainMap_Exports";
}

}  // namespace hdrgm

#endif  // __APPLE__
