// Lightweight unit tests: no framework, no sensor needed.
// Exit 0 = all pass, non-zero = failures.
#include "actions.h"
#include "config.h"
#include "dispatch.h"
#include "logger.h"
#include "util.h"

#include <windows.h>

#include <cstdio>
#include <string>

static int g_pass = 0;
static int g_fail = 0;

static void Check(bool cond, const char* label) {
    if (cond) {
        ++g_pass;
        printf("  PASS  %s\n", label);
    } else {
        ++g_fail;
        printf("  FAIL  %s\n", label);
    }
}

// A scratch folder under %TEMP%, so tests never touch the real %APPDATA%\Teletouche.
static std::wstring ScratchDir() {
    wchar_t tmp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = (n > 0) ? std::wstring(tmp) : std::wstring(L".\\");
    dir += L"fk_tests";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

static void WriteText(const std::wstring& path, const char* text) {
    FILE* f = nullptr;
    _wfopen_s(&f, path.c_str(), L"wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

// Counts files in `dir` whose names start with `prefix`, and deletes them.
static int CountAndDelete(const std::wstring& dir, const std::wstring& prefix) {
    int count = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\" + prefix + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        count++;
        DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return count;
}

// ---- config ------------------------------------------------------------------------

static void TestConfigRoundTrip(const std::wstring& dir) {
    printf("\n--- Config round trip ---\n");
    std::wstring path = dir + L"\\roundtrip.json";

    fk::Config c;
    c.cooldown_ms   = 500;
    c.notifications = false;
    c.listening     = true;

    fk::FingerEntry a;
    a.position      = L"RH_INDEX";
    a.subfactor     = 0xF5;
    a.action.type   = fk::ActionType::Keys;
    a.action.target = L"ctrl+c";
    c.fingers.push_back(a);

    fk::FingerEntry b;
    b.position       = L"RH_THUMB";
    b.subfactor      = 0xF6;
    b.action.type    = fk::ActionType::Launch;
    b.action.target  = L"wt.exe";
    b.action.args    = L"-p \"PowerShell\"";
    b.action.workdir = L"C:\\Users";
    c.fingers.push_back(b);

    Check(fk::SaveConfig(c, path), "SaveConfig succeeds");

    fk::Config c2 = fk::LoadConfig(path);
    Check(c2.cooldown_ms == 500,     "cooldown_ms round-trips");
    Check(c2.notifications == false, "notifications round-trips");
    Check(c2.fingers.size() == 2,    "two fingers round-trip");

    const fk::FingerEntry* ra = c2.FindByPosition(L"RH_INDEX");
    const fk::FingerEntry* rb = c2.FindByPosition(L"RH_THUMB");
    Check(ra != nullptr && rb != nullptr, "both positions found");
    if (ra && rb) {
        Check(ra->subfactor == 0xF5,                     "subfactor round-trips");
        Check(ra->action.type == fk::ActionType::Keys,   "action type round-trips");
        Check(ra->action.target == L"ctrl+c",            "action target round-trips");
        Check(rb->action.args == L"-p \"PowerShell\"",   "args with quotes round-trip");
        Check(rb->action.workdir == L"C:\\Users",        "workdir round-trips");
        Check(rb->enrolled_by_app == false,              "enrolled_by_app stays false");
    }
    DeleteFileW(path.c_str());
}

static void TestConfigSpecExample(const std::wstring& dir) {
    printf("\n--- Config: spec example format ---\n");
    std::wstring path = dir + L"\\spec.json";
    WriteText(path,
        "{ \"cooldown_ms\": 800, \"notifications\": true, \"fingers\": {"
        "  \"RH_INDEX\": { \"subfactor\": 2, \"enrolled_by_app\": false,"
        "                \"action\": { \"type\": \"launch\", \"target\": \"wt.exe\", \"args\": \"\" } },"
        "  \"RH_THUMB\": { \"subfactor\": 1, \"enrolled_by_app\": false,"
        "                \"action\": { \"type\": \"url\", \"target\": \"https://youtube.com\" } }"
        "} }");
    fk::Config c = fk::LoadConfig(path);
    Check(c.fingers.size() == 2, "object keyed by position loads");
    const fk::FingerEntry* t = c.FindByPosition(L"RH_THUMB");
    Check(t && t->action.type == fk::ActionType::Url && t->subfactor == 1, "RH_THUMB url entry");
    DeleteFileW(path.c_str());
}

static void TestConfigLegacyArray(const std::wstring& dir) {
    printf("\n--- Config: older array format ---\n");
    std::wstring path = dir + L"\\legacy.json";
    WriteText(path,
        "{ \"fingers\": [ { \"position\": \"LH_INDEX\", \"subfactor\": 245,"
        "  \"action\": { \"type\": \"media\", \"target\": \"vol_up\" } } ] }");
    fk::Config c = fk::LoadConfig(path);
    Check(c.fingers.size() == 1 && c.fingers[0].position == L"LH_INDEX", "array format loads");
    DeleteFileW(path.c_str());
}

static void TestConfigValidation(const std::wstring& dir) {
    printf("\n--- Config: validation ---\n");
    std::wstring path = dir + L"\\invalid.json";
    WriteText(path,
        "{ \"cooldown_ms\": 999999, \"fingers\": {"
        "  \"RH_INDEX\":  { \"subfactor\": 245 },"
        "  \"RH_MIDDLE\": { \"subfactor\": 245 },"   // duplicate subfactor
        "  \"RH_FOOT\":   { \"subfactor\": 10 },"    // unknown position
        "  \"LH_THUMB\":  { \"subfactor\": 0 },"     // no information
        "  \"LH_RING\":   { \"subfactor\": 255 },"   // 'any'
        "  \"LH_INDEX\":  { \"subfactor\": 300 }"    // out of range
        "} }");
    fk::Config c = fk::LoadConfig(path);
    Check(c.cooldown_ms == fk::kMaxCooldownMs, "cooldown_ms is clamped");
    Check(c.fingers.size() == 1, "only the one valid finger is kept");
    Check(c.FindByPosition(L"RH_INDEX") != nullptr, "first of a duplicate pair wins");
    DeleteFileW(path.c_str());
}

static void TestConfigCorrupt(const std::wstring& dir) {
    printf("\n--- Config: missing and corrupt ---\n");
    std::wstring missing = dir + L"\\does_not_exist.json";
    fk::Config m = fk::LoadConfig(missing);
    Check(m.fingers.empty() && m.cooldown_ms == 800, "missing file gives defaults");

    std::wstring path = dir + L"\\corrupt.json";
    CountAndDelete(dir, L"corrupt.json.bad-");
    WriteText(path, "not json!!!");
    fk::Config c = fk::LoadConfig(path);
    Check(c.fingers.empty(), "corrupt config returns empty fingers");
    Check(GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES, "corrupt file is moved away");
    Check(CountAndDelete(dir, L"corrupt.json.bad-") == 1, "one config.json.bad-<timestamp> backup");

    WriteText(path, "[1, 2, 3]");
    fk::Config c2 = fk::LoadConfig(path);
    Check(c2.fingers.empty(), "non-object top level treated as corrupt");
    CountAndDelete(dir, L"corrupt.json.bad-");
}

// ---- linking -----------------------------------------------------------------------

static void TestLinking() {
    printf("\n--- Link / unlink ---\n");
    fk::Config c;

    fk::LinkFinger(c, L"RH_INDEX", 0xF5);
    Check(c.fingers.size() == 1 && c.FindByPosition(L"RH_INDEX")->subfactor == 0xF5, "link new finger");

    c.FindByPosition(L"RH_INDEX")->action.type   = fk::ActionType::Url;
    c.FindByPosition(L"RH_INDEX")->action.target = L"https://example.com";

    // Same SubFactor to another position: moves, keeps the action.
    fk::LinkFinger(c, L"RH_THUMB", 0xF5);
    const fk::FingerEntry* t = c.FindByPosition(L"RH_THUMB");
    Check(c.fingers.size() == 1 && c.FindByPosition(L"RH_INDEX") == nullptr, "relink moves the entry");
    Check(t && t->action.type == fk::ActionType::Url, "relink keeps the action");

    // Another SubFactor onto an occupied position: replaces it.
    fk::LinkFinger(c, L"RH_THUMB", 0xF6);
    Check(c.fingers.size() == 1 && c.FindByPosition(L"RH_THUMB")->subfactor == 0xF6,
          "linking an occupied position replaces the old link");

    // Both cases at once: F6 on RH_THUMB, F5 on LH_INDEX, then move F5 to RH_THUMB.
    fk::LinkFinger(c, L"LH_INDEX", 0xF5);
    fk::LinkFinger(c, L"RH_THUMB", 0xF5);
    Check(c.fingers.size() == 1, "no duplicates after move onto occupied position");
    Check(c.FindBySubfactor(0xF5) && c.FindBySubfactor(0xF5)->position == L"RH_THUMB",
          "F5 ends on RH_THUMB");

    Check(fk::UnlinkFinger(c, L"RH_THUMB"), "unlink returns true");
    Check(c.fingers.empty(), "unlink removes the entry");
    Check(!fk::UnlinkFinger(c, L"RH_THUMB"), "unlink of missing returns false");
}

static void TestLabels() {
    printf("\n--- Labels ---\n");
    Check(fk::PositionLabel(L"RH_THUMB") == L"Right thumb", "Right thumb label");
    Check(fk::PositionLabel(L"LH_LITTLE") == L"Left little", "Left little label");
    Check(fk::AllPositions().size() == 10, "ten positions");

    fk::Action a;
    a.type = fk::ActionType::Url;
    a.target = L"https://www.youtube.com/";
    Check(fk::ActionSummary(a) == L"youtube.com", "url summary");
    a.type = fk::ActionType::Launch;
    a.target = L"C:\\Windows\\System32\\notepad.exe";
    Check(fk::ActionSummary(a) == L"notepad.exe", "launch summary");
    a.type = fk::ActionType::Folder;
    a.target = L"D:\\programming\\";
    Check(fk::ActionSummary(a) == L"programming", "folder summary");
}

// ---- key combos ---------------------------------------------------------------------

static void TestParse() {
    printf("\n--- ParseCombo ---\n");
    struct OkCase { const wchar_t* combo; size_t inputs; };
    const OkCase oks[] = {
        {L"a", 2}, {L"f5", 2}, {L"f24", 2}, {L"space", 2}, {L"del", 2}, {L"ctrl+a", 4},
        {L"ctrl+shift+t", 6}, {L"win+d", 4}, {L"CTRL+Shift+T", 6}, {L"ctrl+plus", 4},
        {L"play_pause", 2}, {L"volume_up", 2}, {L"vol_up", 2},
    };
    for (size_t i = 0; i < sizeof(oks) / sizeof(oks[0]); i++) {
        fk::actions::ParseResult r = fk::actions::ParseCombo(oks[i].combo);
        char label[128];
        snprintf(label, sizeof(label), "ParseCombo(\"%ls\") ok, %zu inputs", oks[i].combo, oks[i].inputs);
        Check(r.ok && r.inputs.size() == oks[i].inputs, label);
    }

    const wchar_t* bads[] = {L"win+l", L"WIN+L", L"ctrl+alt+del", L"a+b", L"ctrl+xyz", L"f25", L"f0"};
    for (size_t i = 0; i < sizeof(bads) / sizeof(bads[0]); i++) {
        fk::actions::ParseResult r = fk::actions::ParseCombo(bads[i]);
        char label[128];
        snprintf(label, sizeof(label), "ParseCombo(\"%ls\") rejected", bads[i]);
        Check(!r.ok, label);
    }
}

static void TestInputOrder() {
    printf("\n--- Input ordering ---\n");
    fk::actions::ParseResult r = fk::actions::ParseCombo(L"ctrl+shift+a");
    Check(r.ok && r.inputs.size() == 6, "ctrl+shift+a parses to 6 inputs");
    if (r.ok && r.inputs.size() == 6) {
        bool order =
            r.inputs[0].ki.wVk == VK_CONTROL && !(r.inputs[0].ki.dwFlags & KEYEVENTF_KEYUP) &&
            r.inputs[1].ki.wVk == VK_SHIFT   && !(r.inputs[1].ki.dwFlags & KEYEVENTF_KEYUP) &&
            r.inputs[2].ki.wVk == L'A'       && !(r.inputs[2].ki.dwFlags & KEYEVENTF_KEYUP) &&
            r.inputs[3].ki.wVk == L'A'       &&  (r.inputs[3].ki.dwFlags & KEYEVENTF_KEYUP) &&
            r.inputs[4].ki.wVk == VK_SHIFT   &&  (r.inputs[4].ki.dwFlags & KEYEVENTF_KEYUP) &&
            r.inputs[5].ki.wVk == VK_CONTROL &&  (r.inputs[5].ki.dwFlags & KEYEVENTF_KEYUP);
        Check(order, "keys released in reverse order");
    }
}

static void TestMedia() {
    printf("\n--- Media mapping ---\n");
    struct MediaCase { const wchar_t* name; WORD vk; };
    const MediaCase cases[] = {
        {L"play_pause", VK_MEDIA_PLAY_PAUSE}, {L"next", VK_MEDIA_NEXT_TRACK},
        {L"prev", VK_MEDIA_PREV_TRACK},       {L"volume_up", VK_VOLUME_UP},
        {L"volume_down", VK_VOLUME_DOWN},     {L"mute", VK_VOLUME_MUTE},
        {L"next_track", VK_MEDIA_NEXT_TRACK}, {L"vol_mute", VK_VOLUME_MUTE},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        fk::actions::ParseResult r = fk::actions::ParseCombo(cases[i].name);
        char label[80];
        snprintf(label, sizeof(label), "%ls -> VK 0x%04X", cases[i].name, cases[i].vk);
        Check(r.ok && !r.inputs.empty() && r.inputs[0].ki.wVk == cases[i].vk, label);
        Check(fk::actions::IsMediaName(cases[i].name), "  is a media name");
    }
    Check(!fk::actions::IsMediaName(L"ctrl+a"), "ctrl+a is not a media name");

    fk::Action bad;
    bad.type = fk::ActionType::Media;
    bad.target = L"ctrl+a";
    Check(!fk::actions::Execute(bad).ok, "media action refuses a non-media target");

    fk::Action none;
    Check(!fk::actions::Execute(none).ok, "action type none does not run");

    fk::Action empty;
    empty.type = fk::ActionType::Launch;
    empty.target = L"   ";
    Check(!fk::actions::Execute(empty).ok, "launch with an empty target fails instead of reporting ok");
    empty.type = fk::ActionType::Uri;
    empty.target = L"";
    Check(!fk::actions::Execute(empty).ok, "uri with an empty target fails");
}

// ---- touch decisions -----------------------------------------------------------------

static fk::TouchInput GoodTouch() {
    fk::TouchInput in;
    in.statusOk  = true;
    in.sameUser  = true;
    in.listening = true;
    in.linked    = true;
    in.hasAction = true;
    return in;
}

static void TestDispatch() {
    printf("\n--- Touch decisions ---\n");
    using fk::DecideTouch;
    using fk::TouchDecision;

    fk::TouchInput in = GoodTouch();
    Check(DecideTouch(in) == TouchDecision::Run, "linked finger runs");

    in = GoodTouch(); in.statusOk = false;
    Check(DecideTouch(in) == TouchDecision::IgnoreFailedStatus, "failed status ignored");

    in = GoodTouch(); in.locked = true;
    Check(DecideTouch(in) == TouchDecision::IgnoreLocked, "locked ignored");

    in = GoodTouch(); in.unlockSeen = true; in.msSinceUnlock = 500;
    Check(DecideTouch(in) == TouchDecision::IgnoreAfterUnlock, "touch 0.5 s after unlock ignored");
    in.msSinceUnlock = 2500;
    Check(DecideTouch(in) == TouchDecision::Run, "touch 2.5 s after unlock runs");
    in = GoodTouch(); in.unlockSeen = false; in.msSinceUnlock = 10;
    Check(DecideTouch(in) == TouchDecision::Run, "no unlock seen yet: no guard");

    in = GoodTouch(); in.sameUser = false;
    Check(DecideTouch(in) == TouchDecision::IgnoreOtherUser, "other user ignored");
    in.linkMode = true;
    Check(DecideTouch(in) == TouchDecision::IgnoreOtherUser, "other user cannot link");

    in = GoodTouch(); in.linkMode = true; in.listening = false; in.linked = false;
    Check(DecideTouch(in) == TouchDecision::Link, "link works while paused");

    in = GoodTouch(); in.testMode = true;
    Check(DecideTouch(in) == TouchDecision::Test, "test mode runs nothing");

    in = GoodTouch(); in.listening = false;
    Check(DecideTouch(in) == TouchDecision::IgnorePaused, "paused ignored");

    in = GoodTouch(); in.linked = false; in.hasAction = false;
    Check(DecideTouch(in) == TouchDecision::IgnoreNotLinked, "not linked ignored");

    in = GoodTouch(); in.hasAction = false;
    Check(DecideTouch(in) == TouchDecision::IgnoreNoAction, "linked without action ignored");

    in = GoodTouch(); in.firedBefore = true; in.msSinceLastFire = 300; in.cooldownMs = 800;
    Check(DecideTouch(in) == TouchDecision::IgnoreCooldown, "within cooldown ignored");
    in.msSinceLastFire = 900;
    Check(DecideTouch(in) == TouchDecision::Run, "after cooldown runs");
    in.firedBefore = false; in.msSinceLastFire = 0;
    Check(DecideTouch(in) == TouchDecision::Run, "first touch has no cooldown");
}

static void TestDoubleTouch() {
    printf("\n--- Double touch decisions ---\n");
    using fk::DecideTouch;
    using fk::TouchDecision;

    fk::TouchInput in = GoodTouch();
    in.hasDoubleAction = true;
    Check(DecideTouch(in) == TouchDecision::WaitForSecond, "finger with double action waits");

    in.waitingForSecond = true;
    Check(DecideTouch(in) == TouchDecision::RunDouble, "second touch runs the double action");

    in.firedBefore = true; in.msSinceLastFire = 100; in.cooldownMs = 800;
    Check(DecideTouch(in) == TouchDecision::RunDouble, "cooldown does not block the second touch");

    in = GoodTouch(); in.hasAction = false; in.hasDoubleAction = true;
    Check(DecideTouch(in) == TouchDecision::WaitForSecond, "double action alone still waits");

    in = GoodTouch(); in.hasDoubleAction = true; in.waitingForSecond = true; in.locked = true;
    Check(DecideTouch(in) == TouchDecision::IgnoreLocked, "locked beats a waiting finger");

    in = GoodTouch(); in.hasDoubleAction = true; in.waitingForSecond = true; in.listening = false;
    Check(DecideTouch(in) == TouchDecision::IgnorePaused, "paused beats a waiting finger");

    in = GoodTouch(); in.hasDoubleAction = true; in.firedBefore = true; in.msSinceLastFire = 100;
    Check(DecideTouch(in) == TouchDecision::IgnoreCooldown, "first touch still obeys cooldown");

    in = GoodTouch();
    Check(DecideTouch(in) == TouchDecision::Run, "no double action: runs at once, no waiting");
}

static void TestConfigDouble(const std::wstring& dir) {
    printf("\n--- Config: double touch ---\n");
    std::wstring path = dir + L"\\double.json";

    fk::Config c;
    c.double_touch_ms = 1200;
    fk::FingerEntry e;
    e.position = L"LH_INDEX";
    e.subfactor = 0xF5;
    e.action.type = fk::ActionType::Url;
    e.action.target = L"https://youtube.com";
    e.double_action.type = fk::ActionType::Media;
    e.double_action.target = L"play_pause";
    c.fingers.push_back(e);
    fk::SaveConfig(c, path);

    fk::Config c2 = fk::LoadConfig(path);
    const fk::FingerEntry* r = c2.FindByPosition(L"LH_INDEX");
    Check(c2.double_touch_ms == 1200, "double_touch_ms round-trips");
    Check(r && r->double_action.type == fk::ActionType::Media && r->double_action.target == L"play_pause",
          "double_action round-trips");

    WriteText(path, "{ \"double_touch_ms\": 50, \"fingers\": {} }");
    Check(fk::LoadConfig(path).double_touch_ms == fk::kMinDoubleTouchMs, "double_touch_ms clamped up");
    WriteText(path, "{ \"double_touch_ms\": 99999 }");
    Check(fk::LoadConfig(path).double_touch_ms == fk::kMaxDoubleTouchMs, "double_touch_ms clamped down");
    WriteText(path, "{ }");
    Check(fk::LoadConfig(path).double_touch_ms == 1500, "double_touch_ms defaults to 1500");
    DeleteFileW(path.c_str());
}

int main() {
    printf("Teletouche unit tests\n");
    std::wstring dir = ScratchDir();
    fk::log::Init(dir + L"\\tests.log");

    TestConfigRoundTrip(dir);
    TestConfigSpecExample(dir);
    TestConfigLegacyArray(dir);
    TestConfigValidation(dir);
    TestConfigCorrupt(dir);
    TestLinking();
    TestLabels();
    TestParse();
    TestInputOrder();
    TestMedia();
    TestDispatch();
    TestDoubleTouch();
    TestConfigDouble(dir);

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
