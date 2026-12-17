#include "logger.h"

#include "util.h"

#include <share.h>

#include <cstdio>
#include <mutex>

namespace fk::log {

namespace {
std::mutex g_mutex;
std::wstring g_path;
unsigned long long g_maxBytes = 1024 * 1024;

unsigned long long FileSize(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return 0;
    return (static_cast<unsigned long long>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
}

void RotateIfNeeded() {
    if (FileSize(g_path) < g_maxBytes) return;
    std::wstring p1 = g_path + L".1", p2 = g_path + L".2";
    DeleteFileW(p2.c_str());
    MoveFileExW(p1.c_str(), p2.c_str(), MOVEFILE_REPLACE_EXISTING);
    MoveFileExW(g_path.c_str(), p1.c_str(), MOVEFILE_REPLACE_EXISTING);
}
}  // namespace

void Init(const std::wstring& path, unsigned long long maxBytes) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_path = path;
    g_maxBytes = maxBytes;
}

void Write(const std::wstring& line) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::string text = Utf8(TimestampNow() + L"  " + line) + "\n";
    OutputDebugStringA(text.c_str());
    if (g_path.empty()) return;
    RotateIfNeeded();
    if (FILE* f = _wfsopen(g_path.c_str(), L"ab", _SH_DENYWR)) {
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
}

const std::wstring& Path() { return g_path; }

}  // namespace fk::log
