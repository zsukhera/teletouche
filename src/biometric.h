#pragma once
// All Windows Biometric Framework (WinBio) access for Teletouche lives in biometric.cpp.
// SAFETY: system pool only. No private pools, no database/unit configuration,
// no deletion of templates the app did not enroll.

#include <windows.h>
#include <winbio.h>

#include <string>
#include <vector>

namespace fk::bio {

struct UnitInfo {
    WINBIO_UNIT_ID id = 0;
    WINBIO_POOL_TYPE poolType = 0;
    WINBIO_BIOMETRIC_SENSOR_SUBTYPE sensorSubType = 0;
    WINBIO_CAPABILITIES capabilities = 0;
    std::wstring deviceInstanceId;
    std::wstring description;
    std::wstring manufacturer;
    std::wstring model;
    std::wstring serialNumber;
    ULONG firmwareMajor = 0;
    ULONG firmwareMinor = 0;
};

// Lists fingerprint sensors known to the Windows Biometric Service. Read-only.
HRESULT EnumUnits(std::vector<UnitInfo>& out);

// RAII wrapper around a system-pool fingerprint session.
class Session {
public:
    Session() = default;
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    HRESULT OpenSystemPool();
    void Close();
    bool IsOpen() const { return handle_ != 0; }
    WINBIO_SESSION_HANDLE Handle() const { return handle_; }

private:
    WINBIO_SESSION_HANDLE handle_ = 0;
};

// Builds a SID-type WinBio identity for the user running this process.
HRESULT GetCurrentUserIdentity(WINBIO_IDENTITY& out);

// Finger sub-factors enrolled for `identity` on `unit`. Read-only.
// Returns S_OK with an empty list when the identity has no enrollments on that unit.
HRESULT EnumEnrollments(const Session& session, WINBIO_UNIT_ID unit,
                        const WINBIO_IDENTITY& identity,
                        std::vector<WINBIO_BIOMETRIC_SUBTYPE>& out);

// True when both identities are SIDs and the SIDs are equal.
bool SameSid(const WINBIO_IDENTITY& a, const WINBIO_IDENTITY& b);

// One unclaimed-identify result, copied out of the WinBio event.
// Heap-allocated by the monitor callback and posted as the LPARAM of the target message;
// the receiver takes ownership: std::unique_ptr<TouchEvent>(reinterpret_cast<TouchEvent*>(lp)).
struct TouchEvent {
    HRESULT status = S_OK;          // OperationStatus from WinBio
    bool hasEvent = false;          // false when WinBio delivered no event structure
    WINBIO_EVENT_TYPE type = 0;
    WINBIO_BIOMETRIC_SUBTYPE subFactor = WINBIO_SUBTYPE_NO_INFORMATION;
    WINBIO_REJECT_DETAIL rejectDetail = 0;
    WINBIO_IDENTITY identity{};
};

// Watches the sensor for touches no app requested (WINBIO_EVENT_FP_UNCLAIMED_IDENTIFY).
// Touches requested by the lock screen or a Windows Hello prompt go to them, not here.
// The callback runs on a WinBio worker thread and only posts a TouchEvent to `target`.
class Monitor {
public:
    Monitor() = default;
    ~Monitor();
    Monitor(const Monitor&) = delete;
    Monitor& operator=(const Monitor&) = delete;

    HRESULT Start(HWND target, UINT message);  // opens its own system-pool session
    void Stop();
    bool Running() const { return registered_; }

private:
    static VOID CALLBACK Callback(PVOID context, HRESULT status, PWINBIO_EVENT event);
    Session session_;
    HWND target_ = nullptr;
    UINT message_ = 0;
    bool registered_ = false;
};

// --- Enrollment (system pool, current user). Blocking calls: run on a worker thread. ---
// The session must have no event monitor registered while enrolling.
HRESULT EnrollBegin(const Session& session, WINBIO_BIOMETRIC_SUBTYPE subFactor,
                    WINBIO_UNIT_ID unit);
// Returns WINBIO_I_MORE_DATA while more touches are needed, S_OK when enough were taken,
// WINBIO_E_BAD_CAPTURE (see rejectDetail) for a touch to retry, or another error.
HRESULT EnrollCapture(const Session& session, WINBIO_REJECT_DETAIL& rejectDetail);
HRESULT EnrollCommit(const Session& session, WINBIO_IDENTITY& identity, bool& isNewTemplate);
HRESULT EnrollDiscard(const Session& session);
// Thread-safe: aborts a blocking call in progress on that session (WINBIO_E_CANCELED).
HRESULT CancelSession(WINBIO_SESSION_HANDLE handle);

// Read-only diagnostic: waits for one touch and reports who it matched (WinBioIdentify).
HRESULT Identify(const Session& session, WINBIO_UNIT_ID& unit, WINBIO_IDENTITY& identity,
                 WINBIO_BIOMETRIC_SUBTYPE& subFactor, WINBIO_REJECT_DETAIL& rejectDetail);

// Short user hint for a fingerprint reject detail ("press a bit higher", ...).
std::wstring RejectHint(WINBIO_REJECT_DETAIL detail);

// "RH_RING" -> WINBIO_ANSI_381_POS_RH_RING_FINGER; returns false for unknown names.
bool SubFactorFromName(const std::wstring& name, WINBIO_BIOMETRIC_SUBTYPE& out);

// "0x80098003 WINBIO_E_UNKNOWN_ID" style text, with a system message when available.
std::wstring DescribeHResult(HRESULT hr);

// "RH_INDEX" etc. for ANSI 381 positions, otherwise "SUBFACTOR_0xNN".
std::wstring SubFactorName(WINBIO_BIOMETRIC_SUBTYPE subFactor);

// Human-readable pool type ("system", "private", ...).
const wchar_t* PoolTypeName(WINBIO_POOL_TYPE pool);

// Truncated SID for logs/files, e.g. "S-1-5-21-...-1001". Never the full SID.
std::wstring TruncatedSid(const WINBIO_IDENTITY& identity);

}  // namespace fk::bio
