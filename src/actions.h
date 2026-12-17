#pragma once
#include "config.h"

#include <string>
#include <vector>
#include <windows.h>

namespace fk::actions {

struct ParseResult {
    bool ok = false;
    std::wstring error;
    std::vector<INPUT> inputs;   // non-empty only on success
};

// Parse "ctrl+shift+t" etc.  Returns error on win+l, ctrl+alt+del, bad names.
// Keys names: a-z, 0-9, f1-f24, home/end/pgup/pgdn/ins/del/up/down/left/right,
//             space, tab, enter, esc, backspace, plus (literal '+' key).
// Modifiers: ctrl, shift, alt, win.
// Media: play_pause, next, prev, volume_up, volume_down, mute
//        (older names next_track, prev_track, vol_up, vol_down, vol_mute also accepted).
ParseResult ParseCombo(const std::wstring& combo);

// True for the media key names listed above (either naming).
bool IsMediaName(const std::wstring& name);

struct ExecResult { bool ok; std::wstring message; };

// Dispatch one action.  Returns error text on failure (empty on success).
ExecResult Execute(const Action& action);

}  // namespace fk::actions
