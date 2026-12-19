#include "file_dialog.h"
#include "i18n.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>

#include <filesystem>

namespace hdrgm {
namespace {

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string wideToUtf8(const wchar_t* w) {
    if (!w || !w[0]) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n - 1, nullptr, nullptr);
    return s;
}

}  // namespace

bool pickFolderDialog(const std::string& initialFolderUtf8, std::string& outFolderUtf8) {
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool needUninit = SUCCEEDED(hrInit);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) {
        return false;
    }

    bool picked = false;
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(hr) && dialog) {
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options))) {
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        dialog->SetTitle(i18n::kDialogTitleWide);

        if (!initialFolderUtf8.empty()) {
            const std::wstring initW = utf8ToWide(initialFolderUtf8);
            IShellItem* initItem = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initW.c_str(), nullptr, IID_PPV_ARGS(&initItem))) && initItem) {
                dialog->SetFolder(initItem);
                initItem->Release();
            }
        }

        HWND owner = GetActiveWindow();
        hr = dialog->Show(owner);
        if (SUCCEEDED(hr)) {
            IShellItem* resultItem = nullptr;
            if (SUCCEEDED(dialog->GetResult(&resultItem)) && resultItem) {
                PWSTR pathW = nullptr;
                if (SUCCEEDED(resultItem->GetDisplayName(SIGDN_FILESYSPATH, &pathW)) && pathW) {
                    outFolderUtf8 = wideToUtf8(pathW);
                    CoTaskMemFree(pathW);
                    picked = !outFolderUtf8.empty();
                }
                resultItem->Release();
            }
        }
        dialog->Release();
    }

    if (needUninit) {
        CoUninitialize();
    }
    return picked;
}

bool openFolderInExplorer(const std::string& folderUtf8) {
    if (folderUtf8.empty()) return false;
    const std::wstring w = utf8ToWide(folderUtf8);
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(w), ec);
    const HINSTANCE res = ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

std::string getDefaultOutputFolderUtf8() {
    PWSTR desktopW = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktopW)) && desktopW) {
        std::filesystem::path p(desktopW);
        CoTaskMemFree(desktopW);
        p /= L"HDRGainMap_Exports";
        return wideToUtf8(p.c_str());
    }
    return "C:\\HDRGainMap_Exports";
}

}  // namespace hdrgm

#endif  // _WIN32
