#include "util.h"

#include <shlobj.h>

#include <cwchar>

namespace fk {

namespace {
std::wstring g_dataDirOverride;
}

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr,
                        nullptr);
    return s;
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::wstring TimestampNow() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[40];
    swprintf_s(buf, L"%04u-%02u-%02u %02u:%02u:%02u.%03u", t.wYear, t.wMonth, t.wDay, t.wHour,
               t.wMinute, t.wSecond, t.wMilliseconds);
    return buf;
}

void SetDataDirOverride(const std::wstring& dir) { g_dataDirOverride = dir; }

// The app was called FingerKeys before.  The first time Teletouche runs, copy the old
// settings across so nothing has to be linked again.  The old folder is left untouched.
static void MigrateOldDataDir(const std::wstring& oldDir, const std::wstring& newDir) {
    std::wstring newCfg = newDir + L"\\config.json";
    std::wstring oldCfg = oldDir + L"\\config.json";
    if (GetFileAttributesW(newCfg.c_str()) != INVALID_FILE_ATTRIBUTES) return;  // already set up
    if (GetFileAttributesW(oldCfg.c_str()) == INVALID_FILE_ATTRIBUTES) return;  // nothing to move
    SHCreateDirectoryExW(nullptr, newDir.c_str(), nullptr);
    const wchar_t* files[] = {L"config.json", L"baseline.txt"};
    for (int i = 0; i < 2; i++) {
        std::wstring from = oldDir + L"\\" + files[i];
        std::wstring to   = newDir + L"\\" + files[i];
        CopyFileW(from.c_str(), to.c_str(), TRUE);  // TRUE: never overwrite
    }
}

std::wstring DataDir() {
    std::wstring dir = g_dataDirOverride;
    if (dir.empty()) {
        PWSTR appData = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) {
            std::wstring root = appData;
            dir = root + L"\\Teletouche";
            MigrateOldDataDir(root + L"\\FingerKeys", dir);
        }
        CoTaskMemFree(appData);
    }
    if (!dir.empty()) SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return dir;
}

std::wstring ExePath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

}  // namespace fk
