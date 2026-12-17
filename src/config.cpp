#include "config.h"

#include "logger.h"
#include "util.h"

#include <nlohmann/json.hpp>
#include <windows.h>

#include <cwctype>
#include <fstream>
#include <stdexcept>

using json = nlohmann::json;

namespace fk {

// ---- helpers ----------------------------------------------------------------

static std::string ActionTypeName(ActionType t) {
    switch (t) {
        case ActionType::Launch: return "launch";
        case ActionType::Url:    return "url";
        case ActionType::Folder: return "folder";
        case ActionType::Uri:    return "uri";
        case ActionType::Keys:   return "keys";
        case ActionType::Media:  return "media";
        default:                 return "none";
    }
}
static ActionType ActionTypeFrom(const std::string& s) {
    if (s == "launch") return ActionType::Launch;
    if (s == "url")    return ActionType::Url;
    if (s == "folder") return ActionType::Folder;
    if (s == "uri")    return ActionType::Uri;
    if (s == "keys")   return ActionType::Keys;
    if (s == "media")  return ActionType::Media;
    return ActionType::None;
}

static json ActionToJson(const Action& a) {
    json j;
    j["type"] = ActionTypeName(a.type);
    if (!a.target.empty())  j["target"]  = Utf8(a.target);
    if (!a.args.empty())    j["args"]    = Utf8(a.args);
    if (!a.workdir.empty()) j["workdir"] = Utf8(a.workdir);
    return j;
}
static Action ActionFromJson(const json& j) {
    Action a;
    if (!j.is_object()) return a;
    a.type = ActionTypeFrom(j.value("type", std::string("none")));
    a.target  = Wide(j.value("target",  std::string()));
    a.args    = Wide(j.value("args",    std::string()));
    a.workdir = Wide(j.value("workdir", std::string()));
    return a;
}

// ---- positions and labels ---------------------------------------------------

const std::vector<std::wstring>& AllPositions() {
    static const std::vector<std::wstring> kPositions = {
        L"LH_LITTLE", L"LH_RING", L"LH_MIDDLE", L"LH_INDEX", L"LH_THUMB",
        L"RH_THUMB",  L"RH_INDEX", L"RH_MIDDLE", L"RH_RING", L"RH_LITTLE",
    };
    return kPositions;
}

bool IsValidPosition(const std::wstring& pos) {
    const std::vector<std::wstring>& all = AllPositions();
    for (size_t i = 0; i < all.size(); i++) {
        if (all[i] == pos) return true;
    }
    return false;
}

std::wstring PositionLabel(const std::wstring& pos) {
    if (!IsValidPosition(pos)) return pos;
    std::wstring hand = (pos[0] == L'R') ? L"Right " : L"Left ";
    std::wstring finger = pos.substr(3);  // after "RH_" / "LH_"
    std::wstring lower;
    for (size_t i = 0; i < finger.size(); i++) {
        lower += static_cast<wchar_t>(towlower(finger[i]));
    }
    return hand + lower;
}

static std::wstring LastPathPart(const std::wstring& s) {
    std::wstring trimmed = s;
    while (!trimmed.empty() && (trimmed.back() == L'\\' || trimmed.back() == L'/')) {
        trimmed.pop_back();
    }
    size_t cut = std::wstring::npos;
    for (size_t i = 0; i < trimmed.size(); i++) {
        if (trimmed[i] == L'\\' || trimmed[i] == L'/') cut = i;
    }
    if (cut == std::wstring::npos) return trimmed;
    return trimmed.substr(cut + 1);
}

static bool StartsWithNoCase(const std::wstring& s, const std::wstring& prefix) {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); i++) {
        if (towlower(s[i]) != towlower(prefix[i])) return false;
    }
    return true;
}

std::wstring ActionSummary(const Action& a) {
    switch (a.type) {
        case ActionType::None:
            return L"no action";
        case ActionType::Launch:
        case ActionType::Folder:
            return LastPathPart(a.target);
        case ActionType::Url: {
            std::wstring s = a.target;
            if (StartsWithNoCase(s, L"https://"))     s = s.substr(8);
            else if (StartsWithNoCase(s, L"http://")) s = s.substr(7);
            if (StartsWithNoCase(s, L"www."))         s = s.substr(4);
            while (!s.empty() && s.back() == L'/') s.pop_back();
            return s;
        }
        case ActionType::Uri:
        case ActionType::Keys:
        case ActionType::Media:
            return a.target;
    }
    return a.target;
}

bool IsUsableSubfactor(uint8_t sf) {
    return sf != 0x00 && sf != 0xFF;
}

// ---- Config methods ---------------------------------------------------------

FingerEntry* Config::FindByPosition(const std::wstring& pos) {
    for (size_t i = 0; i < fingers.size(); i++) {
        if (fingers[i].position == pos) return &fingers[i];
    }
    return nullptr;
}
FingerEntry* Config::FindBySubfactor(uint8_t sf) {
    for (size_t i = 0; i < fingers.size(); i++) {
        if (fingers[i].subfactor == sf) return &fingers[i];
    }
    return nullptr;
}
const FingerEntry* Config::FindByPosition(const std::wstring& pos) const {
    for (size_t i = 0; i < fingers.size(); i++) {
        if (fingers[i].position == pos) return &fingers[i];
    }
    return nullptr;
}
const FingerEntry* Config::FindBySubfactor(uint8_t sf) const {
    for (size_t i = 0; i < fingers.size(); i++) {
        if (fingers[i].subfactor == sf) return &fingers[i];
    }
    return nullptr;
}

static std::wstring Hex2(uint8_t v) {
    wchar_t buf[8];
    swprintf_s(buf, L"0x%02X", static_cast<unsigned>(v));
    return buf;
}

bool UnlinkFinger(Config& cfg, const std::wstring& position) {
    bool removed = false;
    std::vector<FingerEntry> kept;
    for (size_t i = 0; i < cfg.fingers.size(); i++) {
        if (cfg.fingers[i].position == position) {
            removed = true;
        } else {
            kept.push_back(cfg.fingers[i]);
        }
    }
    cfg.fingers = kept;
    return removed;
}

std::wstring LinkFinger(Config& cfg, const std::wstring& position, uint8_t sf) {
    FingerEntry* bySf = cfg.FindBySubfactor(sf);
    if (bySf && bySf->position == position) {
        return PositionLabel(position) + L" was already linked to " + Hex2(sf) + L".";
    }

    std::wstring note;
    FingerEntry* byPos = cfg.FindByPosition(position);
    if (byPos) {
        note += L" Replaced the old link (" + Hex2(byPos->subfactor) + L").";
        UnlinkFinger(cfg, position);
    }

    bySf = cfg.FindBySubfactor(sf);  // pointer may have moved after UnlinkFinger
    if (bySf) {
        std::wstring oldPos = bySf->position;
        bySf->position = position;  // keep its action
        note += L" Moved from " + PositionLabel(oldPos) + L", action kept.";
    } else {
        FingerEntry e;
        e.position  = position;
        e.subfactor = sf;
        cfg.fingers.push_back(e);
    }
    return PositionLabel(position) + L" linked to " + Hex2(sf) + L"." + note;
}

// ---- I/O --------------------------------------------------------------------

// Reads one finger entry.  Returns false (and a reason) when it must be skipped.
static bool ReadFinger(const std::wstring& position, const json& fj, const Config& soFar,
                       FingerEntry& out, std::wstring& reason) {
    if (!fj.is_object()) { reason = L"entry is not an object"; return false; }
    if (!IsValidPosition(position)) { reason = L"unknown position"; return false; }

    int sf = fj.value("subfactor", 0);
    if (sf < 0 || sf > 255 || !IsUsableSubfactor(static_cast<uint8_t>(sf))) {
        reason = L"unusable subfactor " + std::to_wstring(sf);
        return false;
    }
    if (soFar.FindByPosition(position)) { reason = L"duplicate position"; return false; }
    if (soFar.FindBySubfactor(static_cast<uint8_t>(sf))) {
        reason = L"duplicate subfactor";
        return false;
    }

    out = FingerEntry{};
    out.position        = position;
    out.subfactor       = static_cast<uint8_t>(sf);
    out.enrolled_by_app = fj.value("enrolled_by_app", false);
    if (fj.contains("action")) out.action = ActionFromJson(fj["action"]);
    if (fj.contains("double_action")) out.double_action = ActionFromJson(fj["double_action"]);
    return true;
}

static void AddFingerOrLog(Config& cfg, const std::wstring& position, const json& fj) {
    FingerEntry e;
    std::wstring reason;
    if (ReadFinger(position, fj, cfg, e, reason)) {
        cfg.fingers.push_back(e);
    } else {
        log::Write(L"Config: skipped finger '" + position + L"': " + reason);
    }
}

Config LoadConfig(const std::wstring& path) {
    Config cfg;
    bool corrupt = false;
    std::string errMsg;
    {
        std::ifstream f(path);
        if (!f.is_open()) return cfg;  // missing file: empty config is fine
        try {
            json j = json::parse(f);
            if (!j.is_object()) throw std::runtime_error("top level is not an object");

            long long cd = j.value("cooldown_ms", 800LL);
            if (cd < static_cast<long long>(kMinCooldownMs)) cd = kMinCooldownMs;
            if (cd > static_cast<long long>(kMaxCooldownMs)) cd = kMaxCooldownMs;
            cfg.cooldown_ms           = static_cast<unsigned>(cd);

            long long dt = j.value("double_touch_ms", 1500LL);
            if (dt < static_cast<long long>(kMinDoubleTouchMs)) dt = kMinDoubleTouchMs;
            if (dt > static_cast<long long>(kMaxDoubleTouchMs)) dt = kMaxDoubleTouchMs;
            cfg.double_touch_ms       = static_cast<unsigned>(dt);
            cfg.notifications         = j.value("notifications", true);
            cfg.listening             = j.value("listening", true);
            cfg.register_notice_shown = j.value("register_notice_shown", false);

            if (j.contains("fingers")) {
                const json& fingers = j["fingers"];
                if (fingers.is_object()) {
                    for (auto it = fingers.begin(); it != fingers.end(); ++it) {
                        AddFingerOrLog(cfg, Wide(it.key()), it.value());
                    }
                } else if (fingers.is_array()) {
                    // Older format: [{ "position": "RH_INDEX", ... }, ...]
                    for (size_t i = 0; i < fingers.size(); i++) {
                        const json& fj = fingers[i];
                        std::wstring pos;
                        if (fj.is_object()) pos = Wide(fj.value("position", std::string()));
                        AddFingerOrLog(cfg, pos, fj);
                    }
                } else {
                    throw std::runtime_error("\"fingers\" is neither an object nor an array");
                }
            }
        } catch (const std::exception& ex) {
            corrupt = true;
            errMsg  = ex.what();
            cfg     = Config{};
        }
    }  // the ifstream closes here, before the rename

    if (corrupt) {
        std::wstring ts = TimestampNow();
        for (size_t i = 0; i < ts.size(); i++) {
            if (ts[i] == L':' || ts[i] == L' ') ts[i] = L'-';
        }
        std::wstring bad = path + L".bad-" + ts;
        if (!MoveFileExW(path.c_str(), bad.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            log::Write(L"Config corrupt and could not be renamed: " + path);
        } else {
            log::Write(L"Config corrupt, moved to " + bad + L": " + Wide(errMsg));
        }
    }
    return cfg;
}

bool SaveConfig(const Config& cfg, const std::wstring& path) {
    json j;
    j["cooldown_ms"]           = cfg.cooldown_ms;
    j["double_touch_ms"]       = cfg.double_touch_ms;
    j["notifications"]         = cfg.notifications;
    j["listening"]             = cfg.listening;
    j["register_notice_shown"] = cfg.register_notice_shown;

    json fingers = json::object();
    for (size_t i = 0; i < cfg.fingers.size(); i++) {
        const FingerEntry& e = cfg.fingers[i];
        json fj;
        fj["subfactor"]       = e.subfactor;
        fj["enrolled_by_app"] = e.enrolled_by_app;
        fj["action"]          = ActionToJson(e.action);
        if (e.double_action.type != ActionType::None) {
            fj["double_action"] = ActionToJson(e.double_action);
        }
        fingers[Utf8(e.position)] = fj;
    }
    j["fingers"] = fingers;

    // Write to a temp file, then rename over the real one.
    std::wstring tmp = path + L".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) return false;
        f << j.dump(2);
        if (!f) return false;
    }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

}  // namespace fk
