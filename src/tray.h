#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>

namespace fk::tray {

bool Init(HWND hwnd, HINSTANCE hInst);
void Destroy();
void Readd();   // call on the "TaskbarCreated" message

void Notify(const std::wstring& title, const std::wstring& body, DWORD infoFlags = NIIF_INFO);

enum : UINT {
    CMD_OPEN    = 0x1001,
    CMD_TOGGLE  = 0x1002,
    CMD_OPENLOG = 0x1003,
    CMD_EXIT    = 0x1004,
};

void HandleTrayMsg(HWND hwnd, LPARAM lp);
void SetListening(bool on);

}  // namespace fk::tray
