#include "app.h"

#include "actions.h"
#include "dispatch.h"
#include "logger.h"
#include "tray.h"
#include "util.h"

namespace fk {

static std::wstring Hex2(uint8_t v) {
    wchar_t buf[8];
    swprintf_s(buf, L"0x%02X", static_cast<unsigned>(v));
    return buf;
}

App::App(HWND hwnd) : m_hwnd(hwnd) {}

App::~App() { Shutdown(); }

void App::Init() {
    m_cfgPath = DataDir() + L"\\config.json";
    m_cfg = LoadConfig(m_cfgPath);
    log::Write(L"Config loaded from " + m_cfgPath + L" (" +
               std::to_wstring(m_cfg.fingers.size()) + L" linked fingers)");

    // Cache the logged in user's identity once; every touch is checked against it.
    HRESULT hr = bio::GetCurrentUserIdentity(m_userIdentity);
    if (FAILED(hr)) {
        log::Write(L"Could not read the current user's SID: " + bio::DescribeHResult(hr) +
                   L". All touches will be ignored.");
    }

    tray::SetListening(m_cfg.listening);
    EnumWindowsFingers();
    StartMonitor();
}

void App::Shutdown() {
    KillTimer(m_hwnd, kDoubleTouchTimerId);
    m_waiting = false;
    StopMonitor();
}

// ---- monitor ----------------------------------------------------------------

void App::StartMonitor() {
    m_monitorHr = m_monitor.Start(m_hwnd, WM_FK_TOUCH);
    if (FAILED(m_monitorHr)) {
        // Safety rule 6: report access/policy errors, never work around them.
        std::wstring msg = L"Sensor monitor failed: " + bio::DescribeHResult(m_monitorHr);
        log::Write(msg);
        SetStatus(msg);
        tray::Notify(L"Teletouche", msg, NIIF_ERROR);
    } else {
        log::Write(L"Monitor started");
    }
}

void App::StopMonitor() {
    m_monitor.Stop();
}

// ---- Windows enrollments (read-only) ----------------------------------------

void App::EnumWindowsFingers() {
    m_windowsFingers.clear();
    std::vector<bio::UnitInfo> units;
    m_enumHr = bio::EnumUnits(units);
    if (FAILED(m_enumHr)) {
        log::Write(L"EnumUnits failed: " + bio::DescribeHResult(m_enumHr));
        return;
    }
    bio::Session session;
    m_enumHr = session.OpenSystemPool();
    if (FAILED(m_enumHr)) {
        log::Write(L"OpenSession for enumeration failed: " + bio::DescribeHResult(m_enumHr));
        return;
    }
    for (size_t u = 0; u < units.size(); u++) {
        if (units[u].poolType != WINBIO_POOL_SYSTEM) continue;
        std::vector<WINBIO_BIOMETRIC_SUBTYPE> list;
        HRESULT hr = bio::EnumEnrollments(session, units[u].id, m_userIdentity, list);
        if (FAILED(hr)) {
            m_enumHr = hr;
            log::Write(L"EnumEnrollments(unit " + std::to_wstring(units[u].id) + L") failed: " +
                       bio::DescribeHResult(hr));
            continue;
        }
        for (size_t i = 0; i < list.size(); i++) {
            uint8_t sf = static_cast<uint8_t>(list[i]);
            if (IsUsableSubfactor(sf) && !IsEnrolledInWindows(sf)) {
                m_windowsFingers.push_back(sf);
            }
        }
    }
    std::wstring line = L"Windows fingers for this user:";
    for (size_t i = 0; i < m_windowsFingers.size(); i++) {
        line += L" " + Hex2(m_windowsFingers[i]);
    }
    log::Write(line);
}

bool App::IsEnrolledInWindows(uint8_t sf) const {
    for (size_t i = 0; i < m_windowsFingers.size(); i++) {
        if (m_windowsFingers[i] == sf) return true;
    }
    return false;
}

void App::RefreshWindowsFingers() {
    // Enumerate with the monitor stopped, then start it again.
    StopMonitor();
    EnumWindowsFingers();
    StartMonitor();
}

// ---- session / power ----------------------------------------------------------

void App::OnLock() {
    m_locked = true;
    CancelWaiting(L"session locked");
    log::Write(L"Session locked");
}

void App::OnUnlock() {
    m_locked     = false;
    m_unlockSeen = true;
    m_unlockTick = GetTickCount64();
    log::Write(L"Session unlocked, restarting monitor");
    RefreshWindowsFingers();
}

void App::OnResume() {
    log::Write(L"Power resume, restarting monitor");
    RefreshWindowsFingers();
}

// ---- UI feedback --------------------------------------------------------------

void App::SetStatus(const std::wstring& s) {
    m_status = s;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void App::Flash(const std::wstring& position) {
    m_flashPos   = position;
    m_flashUntil = GetTickCount64() + 2000;
}

std::wstring App::FlashPosition() const {
    if (GetTickCount64() > m_flashUntil) return std::wstring();
    return m_flashPos;
}

// ---- touches --------------------------------------------------------------------

void App::OnTouch(const bio::TouchEvent& ev) {
    if (!ev.hasEvent) {
        log::Write(L"Touch: no event data, " + bio::DescribeHResult(ev.status));
        return;
    }

    uint8_t sf = static_cast<uint8_t>(ev.subFactor);

    // A different finger touched while another one waits for its second touch:
    // the waiting one was a single touch, so run it now before handling this one.
    if (m_waiting && ev.status == S_OK && m_waitingSf != sf) {
        RunWaitingSingle();
    }

    ULONGLONG now = GetTickCount64();
    FingerEntry* f = m_cfg.FindBySubfactor(sf);

    TouchInput in;
    in.statusOk      = (ev.status == S_OK);
    in.locked        = m_locked;
    in.unlockSeen    = m_unlockSeen;
    in.msSinceUnlock = now - m_unlockTick;
    in.unlockGuardMs = kUnlockGuardMs;
    in.sameUser      = bio::SameSid(ev.identity, m_userIdentity);
    in.linkMode      = m_linkMode;
    in.testMode      = m_testMode;
    in.listening     = m_cfg.listening;
    in.linked        = (f != nullptr);
    in.hasAction     = (f != nullptr && f->action.type != ActionType::None);
    in.hasDoubleAction  = (f != nullptr && f->double_action.type != ActionType::None);
    in.waitingForSecond = (m_waiting && m_waitingSf == sf);
    in.firedBefore   = (m_lastFire[sf] != 0);
    in.msSinceLastFire = now - m_lastFire[sf];
    in.cooldownMs    = m_cfg.cooldown_ms;

    TouchDecision d = DecideTouch(in);

    std::wstring line = L"Touch " + Hex2(sf) + L" " + bio::DescribeHResult(ev.status) + L" -> " +
                        DecisionName(d);
    if (f) line += L" (" + f->position + L")";
    if (d == TouchDecision::IgnoreOtherUser) line += L" sid=" + bio::TruncatedSid(ev.identity);
    log::Write(line);

    switch (d) {
        case TouchDecision::IgnoreFailedStatus:
            if (m_linkMode || m_testMode) {
                std::wstring why = L"Finger not recognised.";
                if (ev.status == WINBIO_E_BAD_CAPTURE) {
                    why = L"Bad touch: " + bio::RejectHint(ev.rejectDetail);
                } else if (ev.status == WINBIO_E_UNKNOWN_ID) {
                    why = L"That finger is not enrolled in Windows. Register it first.";
                }
                SetStatus(why + L" Try again.");
            }
            return;

        case TouchDecision::Link: {
            std::wstring msg = LinkFinger(m_cfg, m_linkTarget, sf);
            SaveNow();
            log::Write(msg);
            Flash(m_linkTarget);
            SetStatus(msg);
            tray::Notify(L"Teletouche", msg);
            if (!IsEnrolledInWindows(sf)) m_windowsFingers.push_back(sf);
            m_linkMode = false;
            m_linkTarget.clear();
            return;
        }

        case TouchDecision::Test: {
            std::wstring msg;
            if (f) {
                Flash(f->position);
                msg = L"That touch was " + PositionLabel(f->position) + L" (" + Hex2(sf) + L").";
                if (!m_testTarget.empty() && f->position != m_testTarget) {
                    msg += L" Expected " + PositionLabel(m_testTarget) + L".";
                }
            } else {
                msg = L"That finger (" + Hex2(sf) + L") is enrolled in Windows but not linked.";
            }
            SetStatus(msg);
            m_testMode = false;
            m_testTarget.clear();
            return;
        }

        case TouchDecision::Run:
            RunAction(*f, sf, f->action, false);
            return;

        case TouchDecision::WaitForSecond:
            m_waiting   = true;
            m_waitingSf = sf;
            Flash(f->position);
            SetTimer(m_hwnd, kDoubleTouchTimerId, m_cfg.double_touch_ms, nullptr);
            return;

        case TouchDecision::RunDouble:
            KillTimer(m_hwnd, kDoubleTouchTimerId);
            m_waiting = false;
            RunAction(*f, sf, f->double_action, true);
            return;

        default:
            return;  // ignored; already logged
    }
}

// ---- double touch -----------------------------------------------------------------

void App::OnDoubleTouchTimer() {
    // No second touch came in time: it was a single touch.
    RunWaitingSingle();
}

void App::RunWaitingSingle() {
    KillTimer(m_hwnd, kDoubleTouchTimerId);
    if (!m_waiting) return;
    m_waiting = false;
    uint8_t sf = m_waitingSf;

    if (m_locked || !m_cfg.listening) {
        log::Write(L"Single touch " + Hex2(sf) + L" dropped: locked or paused while waiting");
        return;
    }
    FingerEntry* f = m_cfg.FindBySubfactor(sf);
    if (!f) {
        log::Write(L"Single touch " + Hex2(sf) + L" dropped: finger was unlinked while waiting");
        return;
    }
    if (f->action.type == ActionType::None) {
        log::Write(L"Single touch " + Hex2(sf) + L" (" + f->position + L"): no single action set");
        return;
    }
    log::Write(L"Single touch " + Hex2(sf) + L" (" + f->position + L") -> run");
    RunAction(*f, sf, f->action, false);
}

void App::CancelWaiting(const wchar_t* why) {
    if (!m_waiting) return;
    KillTimer(m_hwnd, kDoubleTouchTimerId);
    m_waiting = false;
    log::Write(L"Waiting touch " + Hex2(m_waitingSf) + L" cancelled: " + why);
}

// ---- running actions -----------------------------------------------------------------

void App::RunAction(FingerEntry& f, uint8_t sf, const Action& a, bool isDouble) {
    m_lastFire[sf] = GetTickCount64();
    Flash(f.position);

    std::wstring what = PositionLabel(f.position) + (isDouble ? L" x2" : L"") + L" \u2192 " +
                        ActionSummary(a);
    actions::ExecResult r = actions::Execute(a);
    if (r.ok) {
        log::Write(L"Action ok: " + what);
        if (m_cfg.notifications) tray::Notify(L"Teletouche", what);
    } else {
        // Failures are always shown, and never stop the listener.
        log::Write(L"Action failed: " + what + L": " + r.message);
        tray::Notify(L"Teletouche: action failed", what + L"\n" + r.message, NIIF_ERROR);
    }
}

// ---- link / test ----------------------------------------------------------------

void App::StartLink(const std::wstring& position) {
    m_testMode = false;
    m_testTarget.clear();
    m_linkMode   = true;
    m_linkTarget = position;
    SetStatus(L"Touch the sensor with your " + PositionLabel(position) + L" to link it.");
    log::Write(L"Link mode: waiting for " + position);
}

void App::CancelLink() {
    m_linkMode = false;
    m_linkTarget.clear();
    SetStatus(L"Link cancelled.");
}

void App::StartTest(const std::wstring& expectedPosition) {
    m_linkMode = false;
    m_linkTarget.clear();
    m_testMode   = true;
    m_testTarget = expectedPosition;
    SetStatus(L"Test: touch the sensor. The finger lights up on the hand. Nothing runs.");
}

void App::CancelTest() {
    m_testMode = false;
    m_testTarget.clear();
    SetStatus(L"Test cancelled.");
}

// ---- settings ---------------------------------------------------------------------

void App::SetListening(bool on) {
    m_cfg.listening = on;
    tray::SetListening(on);
    SaveNow();
    log::Write(on ? L"Listening enabled" : L"Listening paused");
}

void App::SaveNow() {
    if (!SaveConfig(m_cfg, m_cfgPath)) {
        log::Write(L"Config save failed: " + m_cfgPath);
        SetStatus(L"Could not save config.json. See the log.");
    }
}

}  // namespace fk
