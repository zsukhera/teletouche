#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fk {

enum class ActionType { None, Launch, Url, Folder, Uri, Keys, Media };

struct Action {
    ActionType type = ActionType::None;
    std::wstring target;    // path/url/uri/keys/media
    std::wstring args;      // for Launch only
    std::wstring workdir;   // for Launch only
};

struct FingerEntry {
    std::wstring position;        // "RH_INDEX" etc.  Key of the "fingers" object in JSON
    uint8_t subfactor = 0;        // value Windows reported for this finger (e.g. 0xF5)
    bool    enrolled_by_app = false;  // always false: the app never enrolls (Phase 2 result)
    Action  action;                   // single touch
    Action  double_action;            // same finger twice within double_touch_ms (optional)
};

struct Config {
    unsigned cooldown_ms           = 800;
    unsigned double_touch_ms       = 1500;
    bool     notifications         = true;
    bool     listening             = true;
    bool     register_notice_shown = false;
    std::vector<FingerEntry> fingers;

    // Return nullptr when not found.
    FingerEntry* FindByPosition(const std::wstring& pos);
    FingerEntry* FindBySubfactor(uint8_t sf);
    const FingerEntry* FindByPosition(const std::wstring& pos) const;
    const FingerEntry* FindBySubfactor(uint8_t sf) const;
};

// The ten hand positions, in a fixed order: LH little to thumb, then RH thumb to little.
const std::vector<std::wstring>& AllPositions();
bool IsValidPosition(const std::wstring& pos);

// "RH_THUMB" -> "Right thumb".  Unknown names are returned unchanged.
std::wstring PositionLabel(const std::wstring& pos);

// Short text for notifications and the finger list, e.g. "youtube.com", "wt.exe",
// "ctrl+shift+t", "play_pause".
std::wstring ActionSummary(const Action& a);

// SubFactor values that can name a real finger (0 = no information, 0xFF = any).
bool IsUsableSubfactor(uint8_t sf);

// Links `sf` to `position`.  If that SubFactor was linked to another position, the entry
// (and its action) moves to `position`.  If `position` already held a different finger,
// that old link is dropped.  Returns a one line description of what changed.
std::wstring LinkFinger(Config& cfg, const std::wstring& position, uint8_t sf);

// Unlink only.  Never touches Windows.  Returns true if something was removed.
bool UnlinkFinger(Config& cfg, const std::wstring& position);

// Clamp range for cooldown_ms.
const unsigned kMinCooldownMs = 0;
const unsigned kMaxCooldownMs = 60000;

// Clamp range for double_touch_ms.
const unsigned kMinDoubleTouchMs = 300;
const unsigned kMaxDoubleTouchMs = 3000;

// Loads from path.  Missing file: default Config.  Corrupt file: renamed to
// config.json.bad-<timestamp>, default Config returned.  Invalid finger entries
// (bad position, unusable SubFactor, duplicates) are skipped and logged.
// Accepts both "fingers" as an object keyed by position (current) and as an array (older).
Config LoadConfig(const std::wstring& path);
bool   SaveConfig(const Config& cfg, const std::wstring& path);

}  // namespace fk
