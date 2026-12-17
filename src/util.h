#pragma once
#include <windows.h>

#include <string>

namespace fk {

std::string Utf8(const std::wstring& w);
std::wstring Wide(const std::string& s);

// Local time as "2026-12-16 19:05:44.038".
std::wstring TimestampNow();

// Directory for config/log: --data-dir override, else %APPDATA%\Teletouche (settings from %APPDATA%\FingerKeys are copied over once). Created if missing.
std::wstring DataDir();
void SetDataDirOverride(const std::wstring& dir);

// Full path of the running exe.
std::wstring ExePath();

}  // namespace fk
