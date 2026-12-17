#include "biometric.h"

#include <sddl.h>

#include <cstdio>
#include <cwchar>
#include <new>

namespace fk::bio {

namespace {

std::wstring FromFixed(const WCHAR* s, size_t cap) {
    size_t n = 0;
    while (n < cap && s[n] != L'\0') ++n;
    return std::wstring(s, n);
}

struct NamedCode {
    HRESULT code;
    const wchar_t* name;
};

const NamedCode kKnownCodes[] = {
    {S_OK, L"S_OK"},
    {WINBIO_I_MORE_DATA, L"WINBIO_I_MORE_DATA"},
    {WINBIO_E_SELECTION_REQUIRED, L"WINBIO_E_SELECTION_REQUIRED"},
    {E_ACCESSDENIED, L"E_ACCESSDENIED"},
    {E_INVALIDARG, L"E_INVALIDARG"},
    {E_POINTER, L"E_POINTER"},
    {E_OUTOFMEMORY, L"E_OUTOFMEMORY"},
    {E_NOTIMPL, L"E_NOTIMPL"},
    {WINBIO_E_UNSUPPORTED_FACTOR, L"WINBIO_E_UNSUPPORTED_FACTOR"},
    {WINBIO_E_INVALID_UNIT, L"WINBIO_E_INVALID_UNIT"},
    {WINBIO_E_UNKNOWN_ID, L"WINBIO_E_UNKNOWN_ID"},
    {WINBIO_E_CANCELED, L"WINBIO_E_CANCELED"},
    {WINBIO_E_NO_MATCH, L"WINBIO_E_NO_MATCH"},
    {WINBIO_E_CAPTURE_ABORTED, L"WINBIO_E_CAPTURE_ABORTED"},
    {WINBIO_E_ENROLLMENT_IN_PROGRESS, L"WINBIO_E_ENROLLMENT_IN_PROGRESS"},
    {WINBIO_E_BAD_CAPTURE, L"WINBIO_E_BAD_CAPTURE"},
    {WINBIO_E_DEVICE_BUSY, L"WINBIO_E_DEVICE_BUSY"},
    {WINBIO_E_DATABASE_FULL, L"WINBIO_E_DATABASE_FULL"},
    {WINBIO_E_DUPLICATE_ENROLLMENT, L"WINBIO_E_DUPLICATE_ENROLLMENT"},
    {WINBIO_E_DUPLICATE_TEMPLATE, L"WINBIO_E_DUPLICATE_TEMPLATE"},
    {WINBIO_E_LOCK_VIOLATION, L"WINBIO_E_LOCK_VIOLATION"},
    {WINBIO_E_INVALID_DEVICE_STATE, L"WINBIO_E_INVALID_DEVICE_STATE"},
    {WINBIO_E_SENSOR_UNAVAILABLE, L"WINBIO_E_SENSOR_UNAVAILABLE"},
    {WINBIO_E_DISABLED, L"WINBIO_E_DISABLED"},
    {WINBIO_E_INCORRECT_SENSOR_POOL, L"WINBIO_E_INCORRECT_SENSOR_POOL"},
    {WINBIO_E_INCORRECT_SESSION_TYPE, L"WINBIO_E_INCORRECT_SESSION_TYPE"},
    {WINBIO_E_UNSUPPORTED_POOL_TYPE, L"WINBIO_E_UNSUPPORTED_POOL_TYPE"},
    {WINBIO_E_INVALID_SUBFACTOR, L"WINBIO_E_INVALID_SUBFACTOR"},
    {WINBIO_E_SESSION_BUSY, L"WINBIO_E_SESSION_BUSY"},
    {WINBIO_E_EVENT_MONITOR_ACTIVE, L"WINBIO_E_EVENT_MONITOR_ACTIVE"},
    {WINBIO_E_NOT_ACTIVE_CONSOLE, L"WINBIO_E_NOT_ACTIVE_CONSOLE"},
    {WINBIO_E_INVALID_OPERATION, L"WINBIO_E_INVALID_OPERATION"},
    {WINBIO_E_DEVICE_FAILURE, L"WINBIO_E_DEVICE_FAILURE"},
    {WINBIO_E_ENROLLMENT_CANCELED_BY_SUSPEND, L"WINBIO_E_ENROLLMENT_CANCELED_BY_SUSPEND"},
    {WINBIO_E_DATABASE_NO_RESULTS, L"WINBIO_E_DATABASE_NO_RESULTS"},
    {WINBIO_E_DATABASE_CANT_FIND, L"WINBIO_E_DATABASE_CANT_FIND"},
};

}  // namespace

HRESULT EnumUnits(std::vector<UnitInfo>& out) {
    out.clear();
    WINBIO_UNIT_SCHEMA* schemas = nullptr;
    SIZE_T count = 0;
    HRESULT hr = WinBioEnumBiometricUnits(WINBIO_TYPE_FINGERPRINT, &schemas, &count);
    if (FAILED(hr)) return hr;

    for (SIZE_T i = 0; i < count; ++i) {
        const WINBIO_UNIT_SCHEMA& s = schemas[i];
        UnitInfo u;
        u.id = s.UnitId;
        u.poolType = s.PoolType;
        u.sensorSubType = s.SensorSubType;
        u.capabilities = s.Capabilities;
        u.deviceInstanceId = FromFixed(s.DeviceInstanceId, ARRAYSIZE(s.DeviceInstanceId));
        u.description = FromFixed(s.Description, ARRAYSIZE(s.Description));
        u.manufacturer = FromFixed(s.Manufacturer, ARRAYSIZE(s.Manufacturer));
        u.model = FromFixed(s.Model, ARRAYSIZE(s.Model));
        u.serialNumber = FromFixed(s.SerialNumber, ARRAYSIZE(s.SerialNumber));
        u.firmwareMajor = s.FirmwareVersion.MajorVersion;
        u.firmwareMinor = s.FirmwareVersion.MinorVersion;
        out.push_back(std::move(u));
    }
    if (schemas) WinBioFree(schemas);
    return S_OK;
}

Session::~Session() { Close(); }

HRESULT Session::OpenSystemPool() {
    Close();
    return WinBioOpenSession(WINBIO_TYPE_FINGERPRINT, WINBIO_POOL_SYSTEM, WINBIO_FLAG_DEFAULT,
                             nullptr, 0, WINBIO_DB_DEFAULT, &handle_);
}

void Session::Close() {
    if (handle_ != 0) {
        WinBioCloseSession(handle_);
        handle_ = 0;
    }
}

HRESULT GetCurrentUserIdentity(WINBIO_IDENTITY& out) {
    ZeroMemory(&out, sizeof(out));
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    HRESULT hr = S_OK;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buffer(size);
    if (size == 0 || !GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) {
        hr = HRESULT_FROM_WIN32(GetLastError());
    } else {
        PSID sid = reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid;
        DWORD sidLen = GetLengthSid(sid);
        if (sidLen > sizeof(out.Value.AccountSid.Data)) {
            hr = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        } else if (!CopySid(sidLen, out.Value.AccountSid.Data, sid)) {
            hr = HRESULT_FROM_WIN32(GetLastError());
        } else {
            out.Type = WINBIO_ID_TYPE_SID;
            out.Value.AccountSid.Size = sidLen;
        }
    }
    CloseHandle(token);
    return hr;
}

HRESULT EnumEnrollments(const Session& session, WINBIO_UNIT_ID unit,
                        const WINBIO_IDENTITY& identity,
                        std::vector<WINBIO_BIOMETRIC_SUBTYPE>& out) {
    out.clear();
    WINBIO_IDENTITY id = identity;  // API takes a non-const pointer.
    WINBIO_BIOMETRIC_SUBTYPE* subFactors = nullptr;
    SIZE_T count = 0;
    HRESULT hr = WinBioEnumEnrollments(session.Handle(), unit, &id, &subFactors, &count);
    if (hr == WINBIO_E_UNKNOWN_ID) {
        // No templates for this identity on this unit.
        if (subFactors) WinBioFree(subFactors);
        return S_OK;
    }
    if (SUCCEEDED(hr)) {
        out.assign(subFactors, subFactors + count);
    }
    if (subFactors) WinBioFree(subFactors);
    return hr;
}

bool SameSid(const WINBIO_IDENTITY& a, const WINBIO_IDENTITY& b) {
    if (a.Type != WINBIO_ID_TYPE_SID || b.Type != WINBIO_ID_TYPE_SID) return false;
    if (a.Value.AccountSid.Size != b.Value.AccountSid.Size) return false;
    return EqualSid(const_cast<BYTE*>(a.Value.AccountSid.Data),
                    const_cast<BYTE*>(b.Value.AccountSid.Data)) != FALSE;
}

Monitor::~Monitor() { Stop(); }

HRESULT Monitor::Start(HWND target, UINT message) {
    Stop();
    target_ = target;
    message_ = message;
    HRESULT hr = session_.OpenSystemPool();
    if (FAILED(hr)) return hr;
    hr = WinBioRegisterEventMonitor(session_.Handle(), WINBIO_EVENT_FP_UNCLAIMED_IDENTIFY,
                                    &Monitor::Callback, this);
    if (FAILED(hr)) {
        session_.Close();
        return hr;
    }
    registered_ = true;
    return S_OK;
}

void Monitor::Stop() {
    if (registered_) {
        WinBioUnregisterEventMonitor(session_.Handle());
        registered_ = false;
    }
    session_.Close();
}

VOID CALLBACK Monitor::Callback(PVOID context, HRESULT status, PWINBIO_EVENT event) {
    // WinBio worker thread: copy the result, post it, free the event, return. Nothing else.
    auto* self = static_cast<Monitor*>(context);
    auto* te = new (std::nothrow) TouchEvent();
    if (te) {
        te->status = status;
        if (event) {
            te->hasEvent = true;
            te->type = event->Type;
            if (event->Type == WINBIO_EVENT_FP_UNCLAIMED_IDENTIFY) {
                te->subFactor = event->Parameters.UnclaimedIdentify.SubFactor;
                te->rejectDetail = event->Parameters.UnclaimedIdentify.RejectDetail;
                te->identity = event->Parameters.UnclaimedIdentify.Identity;
            }
        }
        if (!self || !PostMessageW(self->target_, self->message_, 0,
                                   reinterpret_cast<LPARAM>(te))) {
            delete te;
        }
    }
    if (event) WinBioFree(event);
}

HRESULT EnrollBegin(const Session& session, WINBIO_BIOMETRIC_SUBTYPE subFactor,
                    WINBIO_UNIT_ID unit) {
    return WinBioEnrollBegin(session.Handle(), subFactor, unit);
}

HRESULT EnrollCapture(const Session& session, WINBIO_REJECT_DETAIL& rejectDetail) {
    rejectDetail = 0;
    return WinBioEnrollCapture(session.Handle(), &rejectDetail);
}

HRESULT EnrollCommit(const Session& session, WINBIO_IDENTITY& identity, bool& isNewTemplate) {
    BOOLEAN isNew = FALSE;
    ZeroMemory(&identity, sizeof(identity));
    HRESULT hr = WinBioEnrollCommit(session.Handle(), &identity, &isNew);
    isNewTemplate = isNew != FALSE;
    return hr;
}

HRESULT EnrollDiscard(const Session& session) { return WinBioEnrollDiscard(session.Handle()); }

HRESULT CancelSession(WINBIO_SESSION_HANDLE handle) {
    return handle ? WinBioCancel(handle) : S_FALSE;
}

HRESULT Identify(const Session& session, WINBIO_UNIT_ID& unit, WINBIO_IDENTITY& identity,
                 WINBIO_BIOMETRIC_SUBTYPE& subFactor, WINBIO_REJECT_DETAIL& rejectDetail) {
    unit = 0;
    subFactor = WINBIO_SUBTYPE_NO_INFORMATION;
    rejectDetail = 0;
    ZeroMemory(&identity, sizeof(identity));
    return WinBioIdentify(session.Handle(), &unit, &identity, &subFactor, &rejectDetail);
}

std::wstring RejectHint(WINBIO_REJECT_DETAIL detail) {
    switch (detail) {
        case WINBIO_FP_TOO_HIGH: return L"finger too high - press a bit lower";
        case WINBIO_FP_TOO_LOW: return L"finger too low - press a bit higher";
        case WINBIO_FP_TOO_LEFT: return L"finger too far left - move it right";
        case WINBIO_FP_TOO_RIGHT: return L"finger too far right - move it left";
        case WINBIO_FP_TOO_FAST: return L"too fast - hold a moment longer";
        case WINBIO_FP_TOO_SLOW: return L"too slow - lift sooner";
        case WINBIO_FP_POOR_QUALITY: return L"poor quality - lift and touch again with the full pad";
        case WINBIO_FP_TOO_SKEWED: return L"finger at an angle - keep it straight";
        case WINBIO_FP_TOO_SHORT: return L"too short a touch - hold it on the sensor";
        case WINBIO_FP_MERGE_FAILURE: return L"could not merge - lift and touch again";
        default: return L"lift and touch again";
    }
}

bool SubFactorFromName(const std::wstring& name, WINBIO_BIOMETRIC_SUBTYPE& out) {
    for (WINBIO_BIOMETRIC_SUBTYPE s = WINBIO_ANSI_381_POS_RH_THUMB;
         s <= WINBIO_ANSI_381_POS_LH_LITTLE_FINGER; ++s) {
        if (_wcsicmp(SubFactorName(s).c_str(), name.c_str()) == 0) {
            out = s;
            return true;
        }
    }
    return false;
}

std::wstring DescribeHResult(HRESULT hr) {
    wchar_t buf[64];
    swprintf_s(buf, L"0x%08X", static_cast<unsigned>(hr));
    std::wstring text = buf;
    for (const auto& c : kKnownCodes) {
        if (c.code == hr) {
            text += L" ";
            text += c.name;
            break;
        }
    }
    wchar_t* msg = nullptr;
    DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS,
                               nullptr, static_cast<DWORD>(hr), 0,
                               reinterpret_cast<LPWSTR>(&msg), 0, nullptr);
    if (len > 0 && msg) {
        std::wstring m(msg, len);
        while (!m.empty() && (m.back() == L'\r' || m.back() == L'\n' || m.back() == L' ')) {
            m.pop_back();
        }
        text += L" (" + m + L")";
    }
    if (msg) LocalFree(msg);
    return text;
}

std::wstring SubFactorName(WINBIO_BIOMETRIC_SUBTYPE subFactor) {
    switch (subFactor) {
        case WINBIO_ANSI_381_POS_RH_THUMB: return L"RH_THUMB";
        case WINBIO_ANSI_381_POS_RH_INDEX_FINGER: return L"RH_INDEX";
        case WINBIO_ANSI_381_POS_RH_MIDDLE_FINGER: return L"RH_MIDDLE";
        case WINBIO_ANSI_381_POS_RH_RING_FINGER: return L"RH_RING";
        case WINBIO_ANSI_381_POS_RH_LITTLE_FINGER: return L"RH_LITTLE";
        case WINBIO_ANSI_381_POS_LH_THUMB: return L"LH_THUMB";
        case WINBIO_ANSI_381_POS_LH_INDEX_FINGER: return L"LH_INDEX";
        case WINBIO_ANSI_381_POS_LH_MIDDLE_FINGER: return L"LH_MIDDLE";
        case WINBIO_ANSI_381_POS_LH_RING_FINGER: return L"LH_RING";
        case WINBIO_ANSI_381_POS_LH_LITTLE_FINGER: return L"LH_LITTLE";
        case WINBIO_SUBTYPE_NO_INFORMATION: return L"NO_INFORMATION";
        case WINBIO_SUBTYPE_ANY: return L"ANY";
        default: {
            wchar_t buf[32];
            swprintf_s(buf, L"SUBFACTOR_0x%02X", static_cast<unsigned>(subFactor));
            return buf;
        }
    }
}

const wchar_t* PoolTypeName(WINBIO_POOL_TYPE pool) {
    switch (pool) {
        case WINBIO_POOL_SYSTEM: return L"system";
        case WINBIO_POOL_PRIVATE: return L"private";
        case WINBIO_POOL_UNASSIGNED: return L"unassigned";
        default: return L"unknown";
    }
}

std::wstring TruncatedSid(const WINBIO_IDENTITY& identity) {
    if (identity.Type != WINBIO_ID_TYPE_SID) return L"(not a SID)";
    LPWSTR str = nullptr;
    if (!ConvertSidToStringSidW(const_cast<BYTE*>(identity.Value.AccountSid.Data), &str)) {
        return L"(invalid SID)";
    }
    std::wstring full = str;
    LocalFree(str);

    // Keep the authority prefix (first 3 dashes) and the final RID only.
    size_t dashes = 0, prefixEnd = std::wstring::npos;
    for (size_t i = 0; i < full.size(); ++i) {
        if (full[i] == L'-' && ++dashes == 4) {
            prefixEnd = i;
            break;
        }
    }
    size_t lastDash = full.rfind(L'-');
    if (prefixEnd == std::wstring::npos || lastDash <= prefixEnd) return full.substr(0, 8) + L"...";
    return full.substr(0, prefixEnd) + L"-..." + full.substr(lastDash);
}

}  // namespace fk::bio
