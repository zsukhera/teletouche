// Phase 2 enrollment feasibility tool (fk_enroll.exe).
// Enrolls ONE finger for the current user in the Windows SYSTEM pool (the same store Windows
// Hello uses), with per-touch feedback. Nothing happens until the user clicks "Start".
//
// Safety:
//  - refuses if no baseline file is found, or if the finger is in the baseline;
//  - refuses if that finger position is already enrolled;
//  - discards the enrollment on cancel/error (WinBioEnrollDiscard);
//  - records the finger it enrolled in enrolled_by_app.txt (the only fingers the app may
//    ever offer to delete later). Never deletes anything itself.
//
// Usage: fk_enroll --finger RH_RING [--baseline <path>] [--record <path>] [--log <path>]

#include "biometric.h"

#include <share.h>

#include <atomic>
#include <cstdio>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <thread>

namespace {

constexpr UINT WM_FK_LOG = WM_APP + 1;
constexpr UINT WM_FK_DONE = WM_APP + 2;
constexpr int ID_START = 100;
constexpr int ID_CANCEL = 101;
constexpr int ID_IDENTIFY = 102;
constexpr UINT_PTR kHeartbeatTimer = 1;
HWND g_identify = nullptr;
std::atomic<bool> g_waitingForTouch{false};  // worker is inside a blocking sensor call
constexpr int kMaxCaptures = 40;

HWND g_wnd = nullptr, g_edit = nullptr, g_start = nullptr, g_cancel = nullptr;
FILE* g_log = nullptr;
std::thread g_worker;
std::atomic<WINBIO_SESSION_HANDLE> g_activeSession{0};
std::atomic<bool> g_cancelRequested{false};

std::wstring g_fingerName;
WINBIO_BIOMETRIC_SUBTYPE g_subFactor = 0;
std::wstring g_baselinePath = L"baseline.txt";
std::wstring g_recordPath = L"enrolled_by_app.txt";

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr,
                        nullptr);
    return s;
}

std::wstring Now(bool date = false) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[40];
    if (date) {
        swprintf_s(buf, L"%04u-%02u-%02uT%02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour,
                   t.wMinute, t.wSecond);
    } else {
        swprintf_s(buf, L"%02u:%02u:%02u.%03u", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    }
    return buf;
}

// UI thread only.
void LogUi(const std::wstring& line) {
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

// Any thread.
void Post(const std::wstring& line) {
    auto* s = new std::wstring(line);
    if (!PostMessageW(g_wnd, WM_FK_LOG, 0, reinterpret_cast<LPARAM>(s))) delete s;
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

// UI thread: which window is in front right now.
std::wstring FocusState() {
    HWND fg = GetForegroundWindow();
    if (IsIconic(g_wnd)) return L"MINIMIZED fg=" + (fg ? ProcessNameOfWindow(fg) : L"(none)");
    if (fg && GetAncestor(fg, GA_ROOT) == g_wnd) return L"SELF-FOCUSED";
    return L"NOT-FOCUSED fg=" + (fg ? ProcessNameOfWindow(fg) : L"(none)");
}

struct WaitScope {  // marks a blocking sensor call for the heartbeat
    WaitScope() { g_waitingForTouch = true; }
    ~WaitScope() { g_waitingForTouch = false; }
};

bool LoadBaseline(std::set<unsigned>& out) {
    std::ifstream f(g_baselinePath);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("subfactor=", 0) == 0) {
            out.insert(static_cast<unsigned>(std::stoul(line.substr(10))));
        }
    }
    return true;
}

bool AppendRecord(WINBIO_UNIT_ID unit) {
    FILE* f = _wfsopen(g_recordPath.c_str(), L"ab", _SH_DENYWR);
    if (!f) return false;
    std::fprintf(f, "subfactor=%u %s unit=%lu enrolled_by_app=true created=%s\n",
                 static_cast<unsigned>(g_subFactor), Utf8(g_fingerName).c_str(),
                 static_cast<unsigned long>(unit), Utf8(Now(true)).c_str());
    std::fclose(f);
    return true;
}

void ListEnrollments(const fk::bio::Session& s, WINBIO_UNIT_ID unit,
                     const WINBIO_IDENTITY& me, const wchar_t* label) {
    std::vector<WINBIO_BIOMETRIC_SUBTYPE> subs;
    HRESULT hr = fk::bio::EnumEnrollments(s, unit, me, subs);
    std::wstring line = std::wstring(label) + L" enrollments: ";
    if (FAILED(hr)) {
        line += L"FAILED " + fk::bio::DescribeHResult(hr);
    } else {
        for (auto sf : subs) {
            wchar_t buf[48];
            swprintf_s(buf, L"0x%02X(%s) ", static_cast<unsigned>(sf),
                       fk::bio::SubFactorName(sf).c_str());
            line += buf;
        }
        if (subs.empty()) line += L"(none)";
    }
    Post(line);
}

// Worker thread: the whole enrollment. Only communicates via Post().
void EnrollWorker() {
    using namespace fk::bio;
    auto done = [] { PostMessageW(g_wnd, WM_FK_DONE, 0, 0); };

    std::set<unsigned> baseline;
    if (!LoadBaseline(baseline)) {
        Post(L"STOP: baseline file not found (" + g_baselinePath + L"). Run fk_baseline first.");
        return done();
    }
    if (baseline.count(g_subFactor)) {
        Post(L"STOP: " + g_fingerName + L" is in the baseline (a sign-in finger). Refusing.");
        return done();
    }

    std::vector<UnitInfo> units;
    HRESULT hr = EnumUnits(units);
    WINBIO_UNIT_ID unit = 0;
    for (const auto& u : units) {
        if (u.poolType == WINBIO_POOL_SYSTEM) {
            unit = u.id;
            break;
        }
    }
    if (FAILED(hr) || unit == 0) {
        Post(L"STOP: no system-pool fingerprint unit: " + DescribeHResult(hr));
        return done();
    }

    Session session;
    hr = session.OpenSystemPool();
    if (FAILED(hr)) {
        Post(L"STOP: WinBioOpenSession: " + DescribeHResult(hr));
        return done();
    }
    WINBIO_IDENTITY me{};
    GetCurrentUserIdentity(me);

    std::vector<WINBIO_BIOMETRIC_SUBTYPE> before;
    hr = EnumEnrollments(session, unit, me, before);
    if (FAILED(hr)) {
        Post(L"STOP: WinBioEnumEnrollments: " + DescribeHResult(hr));
        return done();
    }
    ListEnrollments(session, unit, me, L"BEFORE");
    for (auto sf : before) {
        if (sf == g_subFactor) {
            Post(L"STOP: " + g_fingerName + L" is already enrolled. Nothing to do.");
            return done();
        }
    }

    g_activeSession = session.Handle();
    if (g_cancelRequested) {
        g_activeSession = 0;
        Post(L"Canceled before starting.");
        return done();
    }

    hr = EnrollBegin(session, g_subFactor, unit);
    Post(L"WinBioEnrollBegin(" + g_fingerName + L", unit " + std::to_wstring(unit) +
         L"): " + DescribeHResult(hr));
    if (FAILED(hr)) {
        g_activeSession = 0;
        Post(L"STOP: app-driven enrollment refused. Fallback: enroll via Windows Settings, "
             L"then link by touch. Please report this HRESULT.");
        return done();
    }

    Post(L">>> Touch your " + g_fingerName + L" finger on the sensor now. Lift and repeat "
         L"when asked.");
    int good = 0;
    bool ok = false;
    for (int attempt = 1; attempt <= kMaxCaptures; ++attempt) {
        WINBIO_REJECT_DETAIL rd = 0;
        {
            WaitScope wait;
            hr = EnrollCapture(session, rd);
        }
        if (hr == WINBIO_I_MORE_DATA) {
            ++good;
            Post(L"touch " + std::to_wstring(attempt) + L": accepted (" + std::to_wstring(good) +
                 L" good so far) - lift and touch again");
            continue;
        }
        if (hr == S_OK) {
            ++good;
            Post(L"touch " + std::to_wstring(attempt) + L": accepted - enough data collected (" +
                 std::to_wstring(good) + L" good touches)");
            ok = true;
            break;
        }
        if (hr == WINBIO_E_BAD_CAPTURE) {
            wchar_t buf[32];
            swprintf_s(buf, L" (reject 0x%lX)", static_cast<unsigned long>(rd));
            Post(L"touch " + std::to_wstring(attempt) + L": not usable - " + RejectHint(rd) + buf);
            continue;
        }
        Post(L"touch " + std::to_wstring(attempt) + L": ERROR " + DescribeHResult(hr));
        break;
    }

    if (!ok) {
        HRESULT dhr = EnrollDiscard(session);
        g_activeSession = 0;
        Post(L"Enrollment NOT completed. WinBioEnrollDiscard: " + DescribeHResult(dhr));
        ListEnrollments(session, unit, me, L"AFTER DISCARD");
        return done();
    }

    WINBIO_IDENTITY committed{};
    bool isNew = false;
    hr = EnrollCommit(session, committed, isNew);
    g_activeSession = 0;
    Post(L"WinBioEnrollCommit: " + DescribeHResult(hr) + L" isNewTemplate=" +
         (isNew ? L"true" : L"false") + L" identity=" +
         (SameSid(committed, me) ? L"ME" : L"NOT-ME/" + std::to_wstring(committed.Type)));
    if (FAILED(hr)) {
        EnrollDiscard(session);
        if (hr == WINBIO_E_DUPLICATE_ENROLLMENT || hr == WINBIO_E_DUPLICATE_TEMPLATE) {
            Post(L"This finger matches one that is already enrolled. Use a different finger.");
        } else if (hr == WINBIO_E_DATABASE_FULL) {
            Post(L"The sensor's fingerprint storage is full (max fingers reached).");
        }
        return done();
    }

    ListEnrollments(session, unit, me, L"AFTER");
    if (AppendRecord(unit)) {
        Post(L"Recorded in " + g_recordPath + L" as enrolled by FingerKeys.");
    } else {
        Post(L"WARNING: could not write " + g_recordPath + L" - note the finger manually.");
    }
    Post(L"DONE. " + g_fingerName + L" is enrolled and can also sign in to Windows.");
    done();
}

// Worker thread: read-only diagnostic. One WinBioIdentify call (waits for one touch).
void IdentifyWorker() {
    using namespace fk::bio;
    Session session;
    HRESULT hr = session.OpenSystemPool();
    if (FAILED(hr)) {
        Post(L"Identify test: WinBioOpenSession: " + DescribeHResult(hr));
        PostMessageW(g_wnd, WM_FK_DONE, 0, 0);
        return;
    }
    WINBIO_IDENTITY me{};
    GetCurrentUserIdentity(me);
    g_activeSession = session.Handle();
    Post(L">>> Identify test: touch ANY enrolled finger (e.g. finger A) now.");
    WINBIO_UNIT_ID unit = 0;
    WINBIO_IDENTITY id{};
    WINBIO_BIOMETRIC_SUBTYPE sf = 0;
    WINBIO_REJECT_DETAIL rd = 0;
    {
        WaitScope wait;
        hr = Identify(session, unit, id, sf, rd);
    }
    g_activeSession = 0;
    wchar_t buf[96];
    swprintf_s(buf, L" unit=%lu subfactor=0x%02X reject=0x%lX ", static_cast<unsigned long>(unit),
               static_cast<unsigned>(sf), static_cast<unsigned long>(rd));
    Post(L"Identify test result: " + DescribeHResult(hr) + buf +
         (SameSid(id, me) ? L"identity=ME" : L"identity=not me/none"));
    PostMessageW(g_wnd, WM_FK_DONE, 0, 0);
}

void StartWorker(void (*fn)(), const wchar_t* what) {
    g_cancelRequested = false;
    EnableWindow(g_start, FALSE);
    EnableWindow(g_identify, FALSE);
    EnableWindow(g_cancel, TRUE);
    LogUi(std::wstring(what) + L" clicked. Focus now: " + FocusState());
    SetTimer(g_wnd, kHeartbeatTimer, 3000, nullptr);
    g_worker = std::thread(fn);
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_start = CreateWindowExW(0, L"BUTTON", L"Start enrollment",
                                      WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 8, 8, 160, 30, h,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_START)),
                                      nullptr, nullptr);
            g_cancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_DISABLED,
                                       176, 8, 100, 30, h,
                                       reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_CANCEL)),
                                       nullptr, nullptr);
            g_identify = CreateWindowExW(0, L"BUTTON", L"Identify test (read-only)",
                                         WS_CHILD | WS_VISIBLE, 284, 8, 200, 30, h,
                                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_IDENTIFY)),
                                         nullptr, nullptr);
            g_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE |
                                         ES_AUTOVSCROLL | ES_READONLY,
                                     0, 46, 0, 0, h, nullptr, nullptr, nullptr);
            SendMessageW(g_edit, WM_SETFONT,
                         reinterpret_cast<WPARAM>(GetStockObject(ANSI_FIXED_FONT)), TRUE);
            SendMessageW(g_edit, EM_SETLIMITTEXT, 0, 0);
            return 0;
        }
        case WM_SIZE:
            MoveWindow(g_edit, 0, 46, LOWORD(lp), HIWORD(lp) - 46, TRUE);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == ID_START && !g_worker.joinable()) {
                StartWorker(EnrollWorker, L"Start enrollment");
            } else if (LOWORD(wp) == ID_IDENTIFY && !g_worker.joinable()) {
                StartWorker(IdentifyWorker, L"Identify test");
            } else if (LOWORD(wp) == ID_CANCEL) {
                g_cancelRequested = true;
                LogUi(L"Cancel requested: " +
                      fk::bio::DescribeHResult(fk::bio::CancelSession(g_activeSession)));
            }
            return 0;
        case WM_FK_LOG: {
            std::unique_ptr<std::wstring> s(reinterpret_cast<std::wstring*>(lp));
            LogUi(*s);
            return 0;
        }
        case WM_TIMER:
            if (wp == kHeartbeatTimer && g_waitingForTouch) {
                LogUi(L"  ...waiting for a touch | " + FocusState());
            }
            return 0;
        case WM_FK_DONE:
            if (g_worker.joinable()) g_worker.join();
            KillTimer(h, kHeartbeatTimer);
            EnableWindow(g_cancel, FALSE);
            EnableWindow(g_start, TRUE);
            EnableWindow(g_identify, TRUE);
            LogUi(L"(finished)");
            return 0;
        case WM_CLOSE:
            if (g_worker.joinable()) {
                g_cancelRequested = true;
                fk::bio::CancelSession(g_activeSession);
                LogUi(L"Closing: canceling enrollment first...");
                // Worker discards and posts WM_FK_DONE; close again after that.
                return 0;
            }
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(h, msg, wp, lp);
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::wstring logPath = L"enroll_log.txt";
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        bool hasNext = i + 1 < argc;
        if (a == L"--finger" && hasNext) {
            g_fingerName = argv[++i];
        } else if (a == L"--baseline" && hasNext) {
            g_baselinePath = argv[++i];
        } else if (a == L"--record" && hasNext) {
            g_recordPath = argv[++i];
        } else if (a == L"--log" && hasNext) {
            logPath = argv[++i];
        } else {
            g_fingerName.clear();
            break;
        }
    }
    if (!fk::bio::SubFactorFromName(g_fingerName, g_subFactor)) {
        std::printf("Usage: fk_enroll --finger <RH_THUMB..RH_LITTLE|LH_THUMB..LH_LITTLE> "
                    "[--baseline <path>] [--record <path>] [--log <path>]\n");
        return 1;
    }
    g_fingerName = fk::bio::SubFactorName(g_subFactor);
    g_log = _wfsopen(logPath.c_str(), L"ab", _SH_DENYWR);

    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_INFORMATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"FingerKeysEnroll";
    RegisterClassExW(&wc);
    std::wstring title = L"FingerKeys - enroll " + g_fingerName + L" (Phase 2)";
    g_wnd = CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1000, 500, nullptr, nullptr, inst,
                            nullptr);
    if (!g_wnd) return 1;
    ShowWindow(g_wnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_wnd);

    LogUi(L"=== FingerKeys enrollment test: " + g_fingerName + L" ===");
    LogUi(L"NOTE: a finger enrolled here is stored by Windows and CAN ALSO SIGN IN to Windows.");
    LogUi(L"Your existing fingers are not changed. Make sure your PIN sign-in works first.");
    LogUi(L"Keep this window focused, click 'Start enrollment', then follow the prompts.");

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (g_worker.joinable()) g_worker.join();
    if (g_log) std::fclose(g_log);
    return 0;
}
