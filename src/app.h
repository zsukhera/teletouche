#pragma once
#include "biometric.h"
#include "config.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fk {

// Message the sensor monitor posts to the main window (LPARAM = TouchEvent*).
const UINT WM_FK_TOUCH = WM_APP + 2;

// Timer on the main window that ends the double touch wait.
const UINT_PTR kDoubleTouchTimerId = 7;

class App {
public:
    explicit App(HWND hwnd);
    ~App();

    void Init();
    void Shutdown();
    void OnTouch(const bio::TouchEvent& ev);
    void OnLock();
    void OnUnlock();
    void OnResume();
    void OnDoubleTouchTimer();   // WM_TIMER with kDoubleTouchTimerId

    HWND    Hwnd() const             { return m_hwnd; }
    Config& GetConfig()              { return m_cfg; }
    bool    IsLocked() const         { return m_locked; }
    bool    MonitorRunning() const   { return m_monitor.Running(); }
    HRESULT MonitorResult() const    { return m_monitorHr; }

    // Link: the next recognised touch is stored for `position`.
    void StartLink(const std::wstring& position);
    void CancelLink();
    bool IsLinkMode() const                { return m_linkMode; }
    const std::wstring& LinkTarget() const { return m_linkTarget; }

    // Test: the next recognised touch is highlighted on the hand.  Nothing runs.
    void StartTest(const std::wstring& expectedPosition);
    void CancelTest();
    bool IsTestMode() const                { return m_testMode; }
    const std::wstring& TestTarget() const { return m_testTarget; }

    // Finger to flash on the hand diagram (empty when none).  Cleared after ~2 s.
    std::wstring FlashPosition() const;

    // Last feedback line for the UI ("Right index linked to 0xF5." etc.).
    const std::wstring& StatusLine() const { return m_status; }

    // SubFactors enrolled in Windows for this user (read-only WinBioEnumEnrollments).
    const std::vector<uint8_t>& WindowsFingers() const { return m_windowsFingers; }
    HRESULT WindowsFingersResult() const               { return m_enumHr; }
    bool IsEnrolledInWindows(uint8_t sf) const;
    void RefreshWindowsFingers();

    void SetListening(bool on);
    void SaveNow();

private:
    void StartMonitor();
    void StopMonitor();
    void EnumWindowsFingers();
    void SetStatus(const std::wstring& s);
    void Flash(const std::wstring& position);
    void RunAction(FingerEntry& f, uint8_t sf, const Action& a, bool isDouble);
    void CancelWaiting(const wchar_t* why);
    void RunWaitingSingle();

    HWND            m_hwnd = nullptr;
    Config          m_cfg;
    std::wstring    m_cfgPath;
    bio::Monitor    m_monitor;
    HRESULT         m_monitorHr = S_OK;
    WINBIO_IDENTITY m_userIdentity{};   // cached at Init for SameSid checks

    bool m_locked     = false;
    bool m_unlockSeen = false;
    ULONGLONG m_unlockTick = 0;
    static const ULONGLONG kUnlockGuardMs = 2000;

    bool m_linkMode = false;
    std::wstring m_linkTarget;
    bool m_testMode = false;
    std::wstring m_testTarget;

    std::wstring m_status;
    std::wstring m_flashPos;
    ULONGLONG m_flashUntil = 0;

    std::vector<uint8_t> m_windowsFingers;
    HRESULT m_enumHr = S_OK;

    ULONGLONG m_lastFire[256]{};

    // Double touch: a finger with a double action waits here after its first touch.
    bool    m_waiting   = false;
    uint8_t m_waitingSf = 0;
};

}  // namespace fk
