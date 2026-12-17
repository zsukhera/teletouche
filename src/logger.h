#pragma once
#include <string>

// Rotating log: teletouche.log, rotated at 1 MB, keeping teletouche.log + .1 + .2 (3 files).
// Never write full SIDs here; use fk::bio::TruncatedSid.
namespace fk::log {

void Init(const std::wstring& path, unsigned long long maxBytes = 1024 * 1024);
void Write(const std::wstring& line);
const std::wstring& Path();

}  // namespace fk::log
