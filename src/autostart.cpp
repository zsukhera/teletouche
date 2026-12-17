#include "autostart.h"

#include "util.h"

#include <windows.h>

namespace fk::autostart {

namespace {
static const wchar_t* kKey = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* kValue    = L"Teletouche";
static const wchar_t* kOldValue = L"FingerKeys";   // the app's previous name
}  // namespace

bool IsEnabled() {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return false;
    bool found = RegQueryValueExW(hk, kValue, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    RegCloseKey(hk);
    return found;
}

bool Enable() {
    std::wstring cmd = L"\"" + ExePath() + L"\" --tray";
    HKEY hk = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hk,
                        nullptr) != ERROR_SUCCESS)
        return false;
    RegDeleteValueW(hk, kOldValue);  // don't start the old exe as well
    LONG r = RegSetValueExW(hk, kValue, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hk);
    return r == ERROR_SUCCESS;
}

bool Disable() {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_SET_VALUE, &hk) != ERROR_SUCCESS)
        return true;
    RegDeleteValueW(hk, kValue);
    RegDeleteValueW(hk, kOldValue);
    RegCloseKey(hk);
    return true;
}

}  // namespace fk::autostart
