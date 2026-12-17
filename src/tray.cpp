#include "tray.h"

#include <strsafe.h>

namespace fk::tray {

static const UINT WM_TRAY = WM_APP + 1;
static const UINT TRAY_ID = 1;

static NOTIFYICONDATAW g_nid{};
static bool g_init = false;
static bool g_listening = true;

bool Init(HWND hwnd, HINSTANCE hInst) {
    (void)hInst;  // the exe has no icon resource; use the stock application icon
    g_nid        = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd   = hwnd;
    g_nid.uID    = TRAY_ID;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon  = LoadIconW(nullptr, IDI_APPLICATION);
    StringCchCopyW(g_nid.szTip, ARRAYSIZE(g_nid.szTip),
                   g_listening ? L"Teletouche: listening" : L"Teletouche: paused");
    g_init = Shell_NotifyIconW(NIM_ADD, &g_nid) != 0;
    if (g_init) {
        g_nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
    }
    return g_init;
}

void Readd() {
    // Explorer restarted: the old icon is gone, add it again with the same data.
    g_init = Shell_NotifyIconW(NIM_ADD, &g_nid) != 0;
    if (g_init) {
        g_nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
    }
}

void Destroy() {
    if (g_init) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_init = false;
    }
}

void Notify(const std::wstring& title, const std::wstring& body, DWORD infoFlags) {
    if (!g_init) return;
    NOTIFYICONDATAW d = g_nid;
    d.uFlags      = NIF_INFO;  // only change the balloon, not icon/tip/message
    d.dwInfoFlags = infoFlags;
    StringCchCopyW(d.szInfoTitle, ARRAYSIZE(d.szInfoTitle), title.c_str());
    StringCchCopyW(d.szInfo,      ARRAYSIZE(d.szInfo),      body.c_str());
    Shell_NotifyIconW(NIM_MODIFY, &d);
}

void SetListening(bool on) {
    g_listening = on;
    if (!g_init) return;
    const wchar_t* tip = on ? L"Teletouche: listening" : L"Teletouche: paused";
    StringCchCopyW(g_nid.szTip, ARRAYSIZE(g_nid.szTip), tip);
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void HandleTrayMsg(HWND hwnd, LPARAM lp) {
    UINT msg = LOWORD(lp);
    if (msg == WM_RBUTTONUP || msg == WM_CONTEXTMENU) {
        POINT pt{};
        GetCursorPos(&pt);
        HMENU hm = CreatePopupMenu();
        AppendMenuW(hm, MF_STRING,    CMD_OPEN,    L"Open Teletouche");
        AppendMenuW(hm, MF_STRING,    CMD_TOGGLE,  g_listening ? L"Disable" : L"Enable");
        AppendMenuW(hm, MF_SEPARATOR, 0,            nullptr);
        AppendMenuW(hm, MF_STRING,    CMD_OPENLOG, L"Open log");
        AppendMenuW(hm, MF_SEPARATOR, 0,            nullptr);
        AppendMenuW(hm, MF_STRING,    CMD_EXIT,    L"Exit");
        SetForegroundWindow(hwnd);
        TrackPopupMenu(hm, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(hm);
    } else if (msg == WM_LBUTTONDBLCLK) {
        PostMessageW(hwnd, WM_COMMAND, CMD_OPEN, 0);
    }
}

}  // namespace fk::tray
