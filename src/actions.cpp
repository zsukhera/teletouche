#include "actions.h"

#include "logger.h"
#include "util.h"

#include <shellapi.h>
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace fk::actions {

// ---- key name → VK ----------------------------------------------------------

struct KeyDef { const wchar_t* name; WORD vk; bool extended; };

static const KeyDef kKeys[] = {
    {L"space",       VK_SPACE,    false},
    {L"tab",         VK_TAB,      false},
    {L"enter",       VK_RETURN,   false},
    {L"esc",         VK_ESCAPE,   false},
    {L"backspace",   VK_BACK,     false},
    {L"home",        VK_HOME,     true},
    {L"end",         VK_END,      true},
    {L"pgup",        VK_PRIOR,    true},
    {L"pgdn",        VK_NEXT,     true},
    {L"ins",         VK_INSERT,   true},
    {L"del",         VK_DELETE,   true},
    {L"up",          VK_UP,       true},
    {L"down",        VK_DOWN,     true},
    {L"left",        VK_LEFT,     true},
    {L"right",       VK_RIGHT,    true},
    {L"plus",        VK_OEM_PLUS, false},
    // media: the names from the spec, plus the older names so old configs keep working
    {L"play_pause",  VK_MEDIA_PLAY_PAUSE,  true},
    {L"next",        VK_MEDIA_NEXT_TRACK,  true},
    {L"prev",        VK_MEDIA_PREV_TRACK,  true},
    {L"volume_up",   VK_VOLUME_UP,         true},
    {L"volume_down", VK_VOLUME_DOWN,       true},
    {L"mute",        VK_VOLUME_MUTE,       true},
    {L"next_track",  VK_MEDIA_NEXT_TRACK,  true},
    {L"prev_track",  VK_MEDIA_PREV_TRACK,  true},
    {L"vol_up",      VK_VOLUME_UP,         true},
    {L"vol_down",    VK_VOLUME_DOWN,       true},
    {L"vol_mute",    VK_VOLUME_MUTE,       true},
};

static bool LookupKey(const std::wstring& name, WORD& vk, bool& extended) {
    // Single letter a-z
    if (name.size() == 1 && name[0] >= L'a' && name[0] <= L'z') {
        vk = static_cast<WORD>(L'A' + (name[0] - L'a'));
        extended = false;
        return true;
    }
    // Single digit 0-9
    if (name.size() == 1 && name[0] >= L'0' && name[0] <= L'9') {
        vk = static_cast<WORD>(name[0]);
        extended = false;
        return true;
    }
    // F1-F24
    if (name.size() >= 2 && name[0] == L'f') {
        bool digits = true;
        for (size_t i = 1; i < name.size(); i++)
            if (!iswdigit(name[i])) { digits = false; break; }
        if (digits) {
            int n = _wtoi(name.c_str() + 1);
            if (n >= 1 && n <= 24) {
                vk = static_cast<WORD>(VK_F1 + n - 1);
                extended = false;
                return true;
            }
        }
    }
    for (const auto& k : kKeys) {
        if (name == k.name) { vk = k.vk; extended = k.extended; return true; }
    }
    return false;
}

bool IsMediaName(const std::wstring& name) {
    WORD vk = 0;
    bool ext = false;
    if (!LookupKey(name, vk, ext)) return false;
    return vk == VK_MEDIA_PLAY_PAUSE || vk == VK_MEDIA_NEXT_TRACK || vk == VK_MEDIA_PREV_TRACK ||
           vk == VK_VOLUME_UP || vk == VK_VOLUME_DOWN || vk == VK_VOLUME_MUTE;
}

static INPUT MakeKey(WORD vk, bool extended, bool up) {
    INPUT inp{};
    inp.type = INPUT_KEYBOARD;
    inp.ki.wVk = vk;
    inp.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (extended ? KEYEVENTF_EXTENDEDKEY : 0);
    return inp;
}

// ---- ParseCombo -------------------------------------------------------------

ParseResult ParseCombo(const std::wstring& combo) {
    ParseResult r;

    // Tokenise on '+', but treat "plus" as the literal plus key name.
    std::vector<std::wstring> parts;
    {
        std::wstring cur;
        for (wchar_t c : combo) {
            if (c == L'+') { parts.push_back(cur); cur.clear(); }
            else { cur += towlower(c); }
        }
        parts.push_back(cur);
    }

    // Modifiers
    bool hasCtrl = false, hasAlt = false, hasShift = false, hasWin = false;
    std::vector<std::pair<WORD, bool>> nonMod; // {vk, extended}

    for (const auto& p : parts) {
        if (p.empty()) continue;
        if (p == L"ctrl")  { hasCtrl  = true; continue; }
        if (p == L"shift") { hasShift = true; continue; }
        if (p == L"alt")   { hasAlt   = true; continue; }
        if (p == L"win")   { hasWin   = true; continue; }
        WORD vk; bool ext;
        if (!LookupKey(p, vk, ext)) {
            r.error = L"Unknown key: " + p;
            return r;
        }
        nonMod.push_back({vk, ext});
    }

    // Block win+l and ctrl+alt+del
    bool isWinL  = hasWin && !hasCtrl && !hasAlt && !hasShift &&
                   nonMod.size() == 1 && nonMod[0].first == L'L';
    bool isCAD   = hasCtrl && hasAlt && !hasWin && !hasShift &&
                   nonMod.size() == 1 && nonMod[0].first == VK_DELETE;
    if (isWinL) { r.error = L"win+l (lock screen) is not allowed."; return r; }
    if (isCAD)  { r.error = L"ctrl+alt+del is not allowed.";        return r; }

    if (nonMod.size() > 1) {
        r.error = L"Only one non-modifier key is allowed per combo.";
        return r;
    }

    // Build INPUT sequence: modifiers down, key down, key up, modifiers up.
    if (hasCtrl)  r.inputs.push_back(MakeKey(VK_CONTROL, false, false));
    if (hasShift) r.inputs.push_back(MakeKey(VK_SHIFT,   false, false));
    if (hasAlt)   r.inputs.push_back(MakeKey(VK_MENU,    false, false));
    if (hasWin)   r.inputs.push_back(MakeKey(VK_LWIN,    false, false));

    if (!nonMod.empty())
        r.inputs.push_back(MakeKey(nonMod[0].first, nonMod[0].second, false));

    if (!nonMod.empty())
        r.inputs.push_back(MakeKey(nonMod[0].first, nonMod[0].second, true));

    if (hasWin)   r.inputs.push_back(MakeKey(VK_LWIN,    false, true));
    if (hasAlt)   r.inputs.push_back(MakeKey(VK_MENU,    false, true));
    if (hasShift) r.inputs.push_back(MakeKey(VK_SHIFT,   false, true));
    if (hasCtrl)  r.inputs.push_back(MakeKey(VK_CONTROL, false, true));

    r.ok = true;
    return r;
}

// ---- Execute ----------------------------------------------------------------

static std::wstring ExpandEnv(const std::wstring& s) {
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (!n) return s;
    std::wstring out(n, L'\0');
    ExpandEnvironmentStringsW(s.c_str(), out.data(), n);
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

ExecResult Execute(const Action& a) {
    // Every action type except "none" needs something to open, send or press.
    if (a.type != ActionType::None) {
        bool blank = true;
        for (size_t i = 0; i < a.target.size(); i++) {
            if (a.target[i] != L' ' && a.target[i] != L'\t') {
                blank = false;
                break;
            }
        }
        if (blank) return {false, L"Nothing to run: the action has no target set."};
    }

    switch (a.type) {
        case ActionType::None:
            return {false, L"No action configured."};

        case ActionType::Launch: {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.fMask  = SEE_MASK_FLAG_NO_UI;
            sei.nShow  = SW_SHOWNORMAL;
            std::wstring target  = ExpandEnv(a.target);
            std::wstring args    = ExpandEnv(a.args);
            std::wstring workdir = ExpandEnv(a.workdir);
            sei.lpFile       = target.c_str();
            sei.lpParameters = args.empty()    ? nullptr : args.c_str();
            sei.lpDirectory  = workdir.empty() ? nullptr : workdir.c_str();
            if (!ShellExecuteExW(&sei))
                return {false, L"Launch failed: " + target};
            return {true, {}};
        }

        case ActionType::Url:
        case ActionType::Folder:
        case ActionType::Uri: {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.fMask  = SEE_MASK_FLAG_NO_UI;
            sei.nShow  = SW_SHOWNORMAL;
            std::wstring target = ExpandEnv(a.target);
            sei.lpFile = target.c_str();
            if (!ShellExecuteExW(&sei))
                return {false, L"Open failed: " + target};
            return {true, {}};
        }

        case ActionType::Keys: {
            auto pr = ParseCombo(a.target);
            if (!pr.ok) return {false, pr.error};
            UINT sent = SendInput(static_cast<UINT>(pr.inputs.size()), pr.inputs.data(),
                                  sizeof(INPUT));
            if (sent < pr.inputs.size()) {
                std::wstring msg = L"SendInput sent " + std::to_wstring(sent) + L" of " +
                                   std::to_wstring(pr.inputs.size()) + L" events (UIPI?)";
                log::Write(msg);
                return {false, msg};
            }
            return {true, {}};
        }

        case ActionType::Media: {
            if (!IsMediaName(a.target)) return {false, L"Unknown media key: " + a.target};
            auto pr = ParseCombo(a.target);
            if (!pr.ok) return {false, pr.error};
            UINT sent = SendInput(static_cast<UINT>(pr.inputs.size()), pr.inputs.data(),
                                  sizeof(INPUT));
            if (sent < pr.inputs.size()) {
                std::wstring msg = L"SendInput sent " + std::to_wstring(sent) + L" of " +
                                   std::to_wstring(pr.inputs.size()) + L" media key events";
                log::Write(msg);
                return {false, msg};
            }
            return {true, {}};
        }
    }
    return {false, L"Unknown action type."};
}

}  // namespace fk::actions
