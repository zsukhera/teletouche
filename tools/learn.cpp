// Phase 1 learn tool (fk_learn.exe, "--learn" mode). READ-ONLY with respect to biometrics:
// it only registers an unclaimed-identify event monitor on the system pool.
//
// Opens a small window that shows every touch FingerKeys would receive:
//   time, HRESULT, SubFactor, whether the SID is the logged-in user, reject detail,
//   and the focus state at that moment (our window focused / other app focused / minimized),
//   plus lock/unlock and resume events. Everything is also appended to a log file.
//
// Usage: fk_learn [--learn] [--log <path>]     (default log: .\learn_log.txt)

#include "biometric.h"

#include <wtsapi32.h>

#include <share.h>

#include <cstdio>
#include <map>
#include <memory>
#include <string>

namespace {

constexpr UINT WM_FK_TOUCH = WM_APP + 1;
constexpr ULONGLONG kUnlockGraceMs = 2000;

HWND g_wnd = nullptr;
HWND g_edit = nullptr;
FILE* g_log = nullptr;
fk::bio::Monitor g_monitor;
WINBIO_IDENTITY g_me{};
bool g_locked = false;
ULONGLONG g_unlockTick = 0;
int g_touchNo = 0;
std::map<std::wstring, int> g_counts;  // "subfactor|status" -> count

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr,
                        nullptr);
    return s;
}

std::wstring Now() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[32];
    swprintf_s(buf, L"%02u:%02u:%02u.%03u", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    return buf;
}

void Log(const std::wstring& line) {
    std::wstring l = Now() + L"  " + line;
    std::printf("%s\n", Utf8(l).c_str());
    std::fflush(stdout);
    if (g_log) {
        std::fprintf(g_log, "%s\n", Utf8(l).c_str());
        std::fflush(g_log);
    }
    if (g_edit) {
        std::wstring withNl = l + L"\r\n";
        int len = GetWindowTextLengthW(g_edit);
        SendMessageW(g_edit, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
        SendMessageW(g_edit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(withNl.c_str()));
    }
}

std::wstring ProcessNameOfWindow(HWND w) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    std::wstring name = L"?";
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, path, &size)) {
            name = path;
            size_t slash = name.find_last_of(L"\\/");
            if (slash != std::wstring::npos) name = name.substr(slash + 1);
        }
        CloseHandle(p);
    }
    return name;
}

std::wstring FocusState() {
    HWND fg = GetForegroundWindow();
    std::wstring s;
    if (IsIconic(g_wnd)) {
        s = L"MINIMIZED";
    } else if (fg == g_wnd || GetAncestor(fg, GA_ROOT) == g_wnd) {
        s = L"SELF-FOCUSED";
    } else {
        s = L"VISIBLE-NOT-FOCUSED";
    }
    if (fg && GetAncestor(fg, GA_ROOT) != g_wnd) s += L" fg=" + ProcessNameOfWindow(fg);
    if (!fg) s += L" fg=(none)";
    if (g_locked) s += L" LOCKED";
    return s;
}

void StartMonitor(const wchar_t* why) {
    HRESULT hr = g_monitor.Start(g_wnd, WM_FK_TOUCH);
    Log(std::wstring(L"monitor start (") + why + L"): " + fk::bio::DescribeHResult(hr));
    if (FAILED(hr)) {
        Log(L"STOP: monitor could not be registered (safety rule 6). Report this HRESULT.");
    }
}

void OnTouch(std::unique_ptr<fk::bio::TouchEvent> te) {
    using namespace fk::bio;
    ++g_touchNo;
    std::wstring line = L"#" + std::to_wstring(g_touchNo) + L" ";
    if (!te->hasEvent) {
        line += L"NO-EVENT status=" + DescribeHResult(te->status);
    } else {
        wchar_t buf[96];
        swprintf_s(buf, L"subfactor=%u (0x%02X %s) reject=0x%lX ",
                   static_cast<unsigned>(te->subFactor), static_cast<unsigned>(te->subFactor),
                   SubFactorName(te->subFactor).c_str(),
                   static_cast<unsigned long>(te->rejectDetail));
        line += buf;
        line += L"status=" + DescribeHResult(te->status) + L" ";
        if (te->identity.Type == WINBIO_ID_TYPE_SID) {
            line += SameSid(te->identity, g_me) ? L"sid=ME " : L"sid=OTHER ";
            line += L"(" + TruncatedSid(te->identity) + L") ";
        } else {
            line += L"idtype=" + std::to_wstring(te->identity.Type) + L" ";
        }
    }
    if (g_unlockTick && GetTickCount64() - g_unlockTick < kUnlockGraceMs) {
        line += L"[within 2s of unlock] ";
    }
    line += L"| " + FocusState();
    Log(line);

    std::wstring key = std::to_wstring(te->subFactor) + L"|" +
                       (SUCCEEDED(te->status) ? L"ok" : DescribeHResult(te->status).substr(0, 10));
    ++g_counts[key];
}

void LogSummary() {
    Log(L"=== summary: touches per subfactor|status ===");
    for (const auto& [k, n] : g_counts) Log(L"  " + k + L" -> " + std::to_wstring(n));
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE |
                                         ES_AUTOVSCROLL | ES_READONLY,
                                     0, 0, 0, 0, h, nullptr, nullptr, nullptr);
            SendMessageW(g_edit, WM_SETFONT,
                         reinterpret_cast<WPARAM>(GetStockObject(ANSI_FIXED_FONT)), TRUE);
            SendMessageW(g_edit, EM_SETLIMITTEXT, 0, 0);
            return 0;
        }
        case WM_SIZE:
            MoveWindow(g_edit, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
            return 0;
        case WM_FK_TOUCH:
            OnTouch(std::unique_ptr<fk::bio::TouchEvent>(
                reinterpret_cast<fk::bio::TouchEvent*>(lp)));
            return 0;
        case WM_WTSSESSION_CHANGE:
            if (wp == WTS_SESSION_LOCK) {
                g_locked = true;
                Log(L"session LOCKED");
            } else if (wp == WTS_SESSION_UNLOCK) {
                g_locked = false;
                g_unlockTick = GetTickCount64();
                Log(L"session UNLOCKED");
                StartMonitor(L"after unlock");
            }
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMSUSPEND) Log(L"power: suspending");
            if (wp == PBT_APMRESUMEAUTOMATIC) {
                Log(L"power: resumed");
                StartMonitor(L"after resume");
            }
            return TRUE;
        case WM_CLOSE:
            LogSummary();
            g_monitor.Stop();
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            WTSUnRegisterSessionNotification(h);
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(h, msg, wp, lp);
    }
}

BOOL WINAPI CtrlHandler(DWORD) {
    if (g_wnd) PostMessageW(g_wnd, WM_CLOSE, 0, 0);
    return TRUE;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::wstring logPath = L"learn_log.txt";
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--learn") continue;
        if (a == L"--log" && i + 1 < argc) {
            logPath = argv[++i];
        } else {
            std::printf("Usage: fk_learn [--learn] [--log <path>]\n");
            return 1;
        }
    }
    // Shared read so the log can be inspected while learn mode is running.
    g_log = _wfsopen(logPath.c_str(), L"ab", _SH_DENYWR);

    HRESULT hr = fk::bio::GetCurrentUserIdentity(g_me);
    if (FAILED(hr)) {
        Log(L"ERROR reading current user SID: " + fk::bio::DescribeHResult(hr));
        return 3;
    }

    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_INFORMATION);
    wc.lpszClassName = L"FingerKeysLearn";
    RegisterClassExW(&wc);
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"FingerKeys - learn mode (Phase 1)",
                            WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 520,
                            nullptr, nullptr, inst, nullptr);
    if (!g_wnd) return 1;
    ShowWindow(g_wnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_wnd);
    WTSRegisterSessionNotification(g_wnd, NOTIFY_FOR_THIS_SESSION);
    SetConsoleCtrlHandler(CtrlHandler, TRUE);

    Log(L"=== FingerKeys learn mode started; me=" + fk::bio::TruncatedSid(g_me) + L" ===");
    StartMonitor(L"startup");

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (g_log) std::fclose(g_log);
    return 0;
}
