// Phase 0 baseline tool (READ-ONLY).
// Lists fingerprint sensors and the fingers currently enrolled for this user in the
// Windows system pool, and saves them to %APPDATA%\FingerKeys\baseline.txt.
// These are the user's sign-in fingers: FingerKeys must never delete them.
//
// Usage: fk_baseline [--force] [--out <path>]
//   --force   overwrite an existing baseline file (default: refuse)
//   --out     write somewhere other than %APPDATA%\FingerKeys\baseline.txt

#include "biometric.h"

#include <shlobj.h>

#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace {

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr,
                        nullptr);
    return s;
}

// Collects every line so it can be printed and written to the file identically.
struct Report {
    std::wstring text;
    void Line(const std::wstring& l) {
        text += l;
        text += L"\n";
        std::printf("%s\n", Utf8(l).c_str());
    }
};

std::wstring DefaultBaselinePath() {
    PWSTR appData = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) {
        path = std::wstring(appData) + L"\\FingerKeys";
        CreateDirectoryW(path.c_str(), nullptr);  // OK if it already exists.
        path += L"\\baseline.txt";
    }
    CoTaskMemFree(appData);
    return path;
}

std::wstring NowIso() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[32];
    swprintf_s(buf, L"%04u-%02u-%02uT%02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour,
               t.wMinute, t.wSecond);
    return buf;
}

bool WriteUtf8File(const std::wstring& path, const std::wstring& content) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return false;
    std::string data = Utf8(content);
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    std::fclose(f);
    return ok;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    using namespace fk::bio;

    bool force = false;
    std::wstring outPath;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--force") {
            force = true;
        } else if (a == L"--out" && i + 1 < argc) {
            outPath = argv[++i];
        } else {
            std::printf("Usage: fk_baseline [--force] [--out <path>]\n");
            return 1;
        }
    }
    if (outPath.empty()) outPath = DefaultBaselinePath();
    if (outPath.empty()) {
        std::printf("ERROR: could not resolve %%APPDATA%%.\n");
        return 1;
    }
    if (!force && GetFileAttributesW(outPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::printf("A baseline already exists at:\n  %s\nNot overwriting it (use --force).\n",
                    Utf8(outPath).c_str());
        return 4;
    }

    Report r;
    r.Line(L"# FingerKeys baseline: sign-in fingers enrolled before FingerKeys.");
    r.Line(L"# FingerKeys must NEVER delete any finger listed here.");
    r.Line(L"# created=" + NowIso());

    // 1) Sensors.
    std::vector<UnitInfo> units;
    HRESULT hr = EnumUnits(units);
    if (FAILED(hr)) {
        std::printf("ERROR: WinBioEnumBiometricUnits failed: %s\nStopping (safety rule 6).\n",
                    Utf8(DescribeHResult(hr)).c_str());
        return 2;
    }
    if (units.empty()) {
        std::printf("ERROR: no fingerprint sensor found by the Windows Biometric Service.\n");
        return 2;
    }
    for (const auto& u : units) {
        wchar_t buf[64];
        swprintf_s(buf, L"fw=%lu.%lu subtype=0x%lX caps=0x%lX", u.firmwareMajor,
                   u.firmwareMinor, static_cast<unsigned long>(u.sensorSubType),
                   static_cast<unsigned long>(u.capabilities));
        r.Line(L"# unit=" + std::to_wstring(u.id) + L" pool=" + PoolTypeName(u.poolType) +
               L" \"" + u.description + L"\" manufacturer=\"" + u.manufacturer +
               L"\" model=\"" + u.model + L"\" " + buf);
        r.Line(L"#   device=" + u.deviceInstanceId);
    }

    // 2) Session + identity.
    Session session;
    hr = session.OpenSystemPool();
    if (FAILED(hr)) {
        std::printf("ERROR: WinBioOpenSession(system pool) failed: %s\nStopping (safety rule 6).\n",
                    Utf8(DescribeHResult(hr)).c_str());
        return 3;
    }
    WINBIO_IDENTITY identity{};
    hr = GetCurrentUserIdentity(identity);
    if (FAILED(hr)) {
        std::printf("ERROR: could not read the current user's SID: %s\n",
                    Utf8(DescribeHResult(hr)).c_str());
        return 3;
    }
    r.Line(L"# user_sid=" + TruncatedSid(identity) + L" (truncated)");

    // 3) Enrollments per system-pool unit.
    std::set<WINBIO_BIOMETRIC_SUBTYPE> all;
    bool anyEnumFailed = false;
    for (const auto& u : units) {
        if (u.poolType != WINBIO_POOL_SYSTEM) {
            r.Line(L"# unit=" + std::to_wstring(u.id) + L" skipped (not in the system pool)");
            continue;
        }
        std::vector<WINBIO_BIOMETRIC_SUBTYPE> subs;
        hr = EnumEnrollments(session, u.id, identity, subs);
        if (FAILED(hr)) {
            anyEnumFailed = true;
            r.Line(L"# unit=" + std::to_wstring(u.id) + L" WinBioEnumEnrollments FAILED: " +
                   DescribeHResult(hr));
            continue;
        }
        r.Line(L"# unit=" + std::to_wstring(u.id) + L" enrolled_count=" +
               std::to_wstring(subs.size()));
        for (auto s : subs) {
            all.insert(s);
            r.Line(L"subfactor=" + std::to_wstring(static_cast<unsigned>(s)) + L" " +
                   SubFactorName(s) + L" unit=" + std::to_wstring(u.id));
        }
    }

    if (anyEnumFailed) {
        std::printf("\nERROR: enumerating enrollments failed; baseline NOT written.\n"
                    "Stopping (safety rule 6). Please report the HRESULT above.\n");
        return 3;
    }
    if (all.empty()) {
        r.Line(L"# WARNING: no enrolled fingers found for this user.");
    }

    if (!WriteUtf8File(outPath, r.text)) {
        std::printf("ERROR: could not write %s\n", Utf8(outPath).c_str());
        return 5;
    }
    std::printf("\nBaseline saved to: %s\nDistinct enrolled fingers: %zu\n",
                Utf8(outPath).c_str(), all.size());
    return 0;
}
