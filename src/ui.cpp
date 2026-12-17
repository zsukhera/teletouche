#include "ui.h"

#include "actions.h"
#include "autostart.h"
#include "biometric.h"
#include "logger.h"
#include "util.h"

#include <imgui.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace fk::ui {

// ---- small helpers -----------------------------------------------------------

static std::string U8(const std::wstring& w) { return fk::Utf8(w); }
static std::wstring W(const char* s) { return fk::Wide(std::string(s)); }

static std::string Hex2(uint8_t v) {
    char buf[8];
    snprintf(buf, sizeof(buf), "0x%02X", static_cast<unsigned>(v));
    return buf;
}

// Copies text into a fixed ImGui buffer, always null terminated.
static void CopyToBuf(char* buf, size_t cap, const std::string& text) {
    size_t n = text.size();
    if (n > cap - 1) n = cap - 1;
    for (size_t i = 0; i < n; i++) buf[i] = text[i];
    buf[n] = '\0';
}

static std::wstring PickPath(bool folder) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IFileOpenDialog, reinterpret_cast<void**>(&dlg));
    if (FAILED(hr)) return result;
    if (folder) {
        FILEOPENDIALOGOPTIONS opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS);
    }
    if (SUCCEEDED(dlg->Show(nullptr))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                result = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return result;
}

static void OpenFingerprintSettings() {
    ShellExecuteW(nullptr, L"open", L"ms-settings:signinoptions-launchfingerprintenrollment",
                  nullptr, nullptr, SW_SHOWNORMAL);
}

// ---- name --------------------------------------------------------------------------

// Shown in the header and on the welcome screen.  Change here to rename the app's UI.
static const char* kAppName = "Teletouche";
static const char* kTagline = "Your fingerprints, your shortcuts.";

// ---- theme -------------------------------------------------------------------------

static float  g_scale     = 1.0f;
static ImFont* g_fontBody  = nullptr;
static ImFont* g_fontBold  = nullptr;
static ImFont* g_fontTitle = nullptr;
static ImFont* g_fontHero  = nullptr;   // welcome screen name

static float S(float v) { return v * g_scale; }

static ImVec4 Hex(unsigned rgb, float a = 1.0f) {
    float r = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
    float g = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
    float b = static_cast<float>(rgb & 0xFF) / 255.0f;
    return ImVec4(r, g, b, a);
}
static ImU32 HexU(unsigned rgb, float a = 1.0f) { return ImGui::ColorConvertFloat4ToU32(Hex(rgb, a)); }

// Palette
static const unsigned kBg        = 0x131519;
static const unsigned kCard      = 0x1B1E24;
static const unsigned kFrame     = 0x262A32;
static const unsigned kFrameHov  = 0x2F343E;
static const unsigned kFrameAct  = 0x383E4A;
static const unsigned kBorder    = 0x2C3038;
static const unsigned kText      = 0xE6E8EB;
static const unsigned kTextDim   = 0x8B919C;
static const unsigned kAccent    = 0x4C8DFF;
static const unsigned kGreen     = 0x3FB27F;
static const unsigned kAmber     = 0xE0A63A;
static const unsigned kRed       = 0xE5534B;
static const unsigned kYellow    = 0xF5CF4A;
static const unsigned kPalm      = 0x2A2E37;
static const unsigned kEmptyTip  = 0x4A505C;

static ImFont* TryFont(const char* path, float px) {
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return nullptr;
    ImGuiIO& io = ImGui::GetIO();
    return io.Fonts->AddFontFromFileTTF(path, px, nullptr, io.Fonts->GetGlyphRangesDefault());
}

void Setup(float scale) {
    g_scale = scale;
    ImGuiIO& io = ImGui::GetIO();

    g_fontBody = TryFont("C:\\Windows\\Fonts\\segoeui.ttf", S(15.0f));
    if (!g_fontBody) g_fontBody = io.Fonts->AddFontDefault();
    g_fontBold = TryFont("C:\\Windows\\Fonts\\seguisb.ttf", S(15.0f));
    if (!g_fontBold) g_fontBold = g_fontBody;
    g_fontTitle = TryFont("C:\\Windows\\Fonts\\seguisb.ttf", S(21.0f));
    if (!g_fontTitle) g_fontTitle = g_fontBold;
    g_fontHero = TryFont("C:\\Windows\\Fonts\\seguisb.ttf", S(30.0f));
    if (!g_fontHero) g_fontHero = g_fontTitle;
    io.FontDefault = g_fontBody;

    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowPadding     = ImVec2(S(16.0f), S(14.0f));
    st.FramePadding      = ImVec2(S(10.0f), S(6.0f));
    st.ItemSpacing       = ImVec2(S(10.0f), S(8.0f));
    st.ItemInnerSpacing  = ImVec2(S(8.0f), S(6.0f));
    st.CellPadding       = ImVec2(S(8.0f), S(5.0f));
    st.ScrollbarSize     = S(12.0f);
    st.GrabMinSize       = S(12.0f);
    st.WindowRounding    = 0.0f;
    st.ChildRounding     = S(12.0f);
    st.FrameRounding     = S(7.0f);
    st.PopupRounding     = S(10.0f);
    st.GrabRounding      = S(7.0f);
    st.ScrollbarRounding = S(7.0f);
    st.WindowBorderSize  = 0.0f;
    st.ChildBorderSize   = 1.0f;
    st.PopupBorderSize   = 1.0f;
    st.FrameBorderSize   = 0.0f;
    st.SeparatorTextBorderSize = 1.0f;
    st.SeparatorTextPadding    = ImVec2(0.0f, S(4.0f));

    ImVec4* c = st.Colors;
    c[ImGuiCol_Text]                 = Hex(kText);
    c[ImGuiCol_TextDisabled]         = Hex(kTextDim);
    c[ImGuiCol_WindowBg]             = Hex(kBg);
    c[ImGuiCol_ChildBg]              = Hex(kCard);
    c[ImGuiCol_PopupBg]              = Hex(0x20242B);
    c[ImGuiCol_Border]               = Hex(kBorder);
    c[ImGuiCol_FrameBg]              = Hex(kFrame);
    c[ImGuiCol_FrameBgHovered]       = Hex(kFrameHov);
    c[ImGuiCol_FrameBgActive]        = Hex(kFrameAct);
    c[ImGuiCol_Button]               = Hex(kFrame);
    c[ImGuiCol_ButtonHovered]        = Hex(kFrameHov);
    c[ImGuiCol_ButtonActive]         = Hex(kFrameAct);
    c[ImGuiCol_Header]               = Hex(kFrame);
    c[ImGuiCol_HeaderHovered]        = Hex(kFrameHov);
    c[ImGuiCol_HeaderActive]         = Hex(kFrameAct);
    c[ImGuiCol_CheckMark]            = Hex(kAccent);
    c[ImGuiCol_SliderGrab]           = Hex(kAccent);
    c[ImGuiCol_SliderGrabActive]     = Hex(0x6AA2FF);
    c[ImGuiCol_Separator]            = Hex(kBorder);
    c[ImGuiCol_TableHeaderBg]        = Hex(kCard);
    c[ImGuiCol_TableBorderLight]     = Hex(kBorder);
    c[ImGuiCol_TableBorderStrong]    = Hex(kBorder);
    c[ImGuiCol_TableRowBg]           = Hex(kCard, 0.0f);
    c[ImGuiCol_TableRowBgAlt]        = Hex(0xFFFFFF, 0.025f);
    c[ImGuiCol_ScrollbarBg]          = Hex(kCard, 0.0f);
    c[ImGuiCol_ScrollbarGrab]        = Hex(kFrameHov);
    c[ImGuiCol_ModalWindowDimBg]     = Hex(0x000000, 0.55f);
    c[ImGuiCol_NavCursor]         = Hex(kAccent);
}

// ---- small widgets -------------------------------------------------------------------

static void BoldText(const char* text) {
    ImGui::PushFont(g_fontBold);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
}

static void SectionTitle(const char* text) {
    ImGui::PushFont(g_fontBold);
    ImGui::SeparatorText(text);
    ImGui::PopFont();
}

// A rounded pill with a coloured dot, e.g. "● Listening".
static void Pill(const char* text, unsigned color) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 ts = ImGui::CalcTextSize(text);
    float padX = S(10.0f);
    float padY = S(3.0f);
    float dot  = S(4.0f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 size(padX * 2.0f + dot * 2.0f + S(7.0f) + ts.x, padY * 2.0f + ts.y);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), HexU(color, 0.16f), size.y * 0.5f);
    dl->AddCircleFilled(ImVec2(p.x + padX + dot, p.y + size.y * 0.5f), dot, HexU(color));
    dl->AddText(ImVec2(p.x + padX + dot * 2.0f + S(7.0f), p.y + padY), HexU(color), text);
    ImGui::Dummy(size);
}

static bool ColoredButton(const char* label, unsigned color) {
    ImGui::PushStyleColor(ImGuiCol_Button, Hex(color, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Hex(color, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Hex(color, 0.70f));
    ImGui::PushStyleColor(ImGuiCol_Text, Hex(0xFFFFFF));
    bool pressed = ImGui::Button(label);
    ImGui::PopStyleColor(4);
    return pressed;
}

static bool DangerButton(const char* label) {
    ImGui::PushStyleColor(ImGuiCol_Button, Hex(kRed, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Hex(kRed, 0.30f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Hex(kRed, 0.45f));
    ImGui::PushStyleColor(ImGuiCol_Text, Hex(0xFF8A84));
    bool pressed = ImGui::Button(label);
    ImGui::PopStyleColor(4);
    return pressed;
}

// Width of a row of buttons, so they can be right aligned.
static float ButtonsWidth(const char* const* labels, int count) {
    ImGuiStyle& st = ImGui::GetStyle();
    float w = 0.0f;
    for (int i = 0; i < count; i++) {
        w += ImGui::CalcTextSize(labels[i], nullptr, true).x + st.FramePadding.x * 2.0f;
        if (i > 0) w += st.ItemSpacing.x;
    }
    return w;
}

// Places buttons one after another at exact positions on one row, right aligned.
// Every button gets the same y, so they can't drift apart the way SameLine() lets them
// when the row also holds bigger title text.
struct ButtonRow {
    float x;
    float y;
};

static ButtonRow RightAlignedRow(const char* const* labels, int count, float rowLeft, float rowWidth,
                                 float y) {
    ButtonRow row;
    row.x = rowLeft + rowWidth - ButtonsWidth(labels, count);
    row.y = y;
    return row;
}

// Call right before each button of the row.
static void PlaceButton(ButtonRow& row, const char* label) {
    ImGui::SetCursorPos(ImVec2(row.x, row.y));
    row.x += ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f +
             ImGui::GetStyle().ItemSpacing.x;
}

// Height of a Pill() with the current font.
static float PillHeight() { return ImGui::GetTextLineHeight() + S(6.0f); }

// Form row: label on the left in a fixed column, the next widget fills the rest
// (minus `reserve` pixels for a button after it).
static void FormLabel(const char* label, float reserve = 0.0f) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine(S(120.0f));
    float w = ImGui::GetContentRegionAvail().x - reserve;
    if (w < S(80.0f)) w = S(80.0f);
    ImGui::SetNextItemWidth(w);
}

static void FormHint(const char* text) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(120.0f));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", text);
    ImGui::PopTextWrapPos();
}

// ---- finger state --------------------------------------------------------------------

enum class FingerState { Empty, Linked, LinkedMissing, RegisteredByApp };

static FingerState StateOf(App& app, const FingerEntry* fe) {
    if (!fe) return FingerState::Empty;
    if (fe->enrolled_by_app) return FingerState::RegisteredByApp;
    bool enumOk = SUCCEEDED(app.WindowsFingersResult());
    if (enumOk && !app.IsEnrolledInWindows(fe->subfactor)) return FingerState::LinkedMissing;
    return FingerState::Linked;
}

static const char* StateText(FingerState s) {
    switch (s) {
        case FingerState::Empty:           return "Not linked";
        case FingerState::Linked:          return "Linked";
        case FingerState::LinkedMissing:   return "Not in Windows anymore";
        case FingerState::RegisteredByApp: return "Registered by Teletouche";
    }
    return "?";
}

static unsigned StateColor(FingerState s) {
    switch (s) {
        case FingerState::Empty:           return kEmptyTip;
        case FingerState::Linked:          return kGreen;
        case FingerState::LinkedMissing:   return kAmber;
        case FingerState::RegisteredByApp: return 0x9B6BD6;
    }
    return kEmptyTip;
}

// ---- persistent UI state ---------------------------------------------------------------

static std::wstring g_selected;        // selected position, empty for none
static int g_recordingEditor = 0;      // which editor's key recorder is on: 0 none, 1 single, 2 double
static std::string g_actionError;      // text for the "Action failed" popup
static bool g_autostartKnown = false;
static bool g_autostart = false;

static void Select(const std::wstring& pos) {
    g_selected = pos;
    g_recordingEditor = 0;
}

// ---- key combo recorder --------------------------------------------------------------

struct RecKey { ImGuiKey key; std::string name; };

static const std::vector<RecKey>& RecordableKeys() {
    static std::vector<RecKey> keys;
    if (!keys.empty()) return keys;
    for (int i = 0; i < 26; i++) {
        keys.push_back({static_cast<ImGuiKey>(ImGuiKey_A + i), std::string(1, static_cast<char>('a' + i))});
    }
    for (int i = 0; i < 10; i++) {
        keys.push_back({static_cast<ImGuiKey>(ImGuiKey_0 + i), std::string(1, static_cast<char>('0' + i))});
    }
    for (int i = 0; i < 12; i++) {
        keys.push_back({static_cast<ImGuiKey>(ImGuiKey_F1 + i), "f" + std::to_string(i + 1)});
    }
    for (int i = 0; i < 12; i++) {
        keys.push_back({static_cast<ImGuiKey>(ImGuiKey_F13 + i), "f" + std::to_string(i + 13)});
    }
    keys.push_back({ImGuiKey_Space,      "space"});
    keys.push_back({ImGuiKey_Tab,        "tab"});
    keys.push_back({ImGuiKey_Enter,      "enter"});
    keys.push_back({ImGuiKey_Escape,     "esc"});
    keys.push_back({ImGuiKey_Backspace,  "backspace"});
    keys.push_back({ImGuiKey_Home,       "home"});
    keys.push_back({ImGuiKey_End,        "end"});
    keys.push_back({ImGuiKey_PageUp,     "pgup"});
    keys.push_back({ImGuiKey_PageDown,   "pgdn"});
    keys.push_back({ImGuiKey_Insert,     "ins"});
    keys.push_back({ImGuiKey_Delete,     "del"});
    keys.push_back({ImGuiKey_UpArrow,    "up"});
    keys.push_back({ImGuiKey_DownArrow,  "down"});
    keys.push_back({ImGuiKey_LeftArrow,  "left"});
    keys.push_back({ImGuiKey_RightArrow, "right"});
    keys.push_back({ImGuiKey_Equal,      "plus"});
    return keys;
}

// Returns true when a combo was captured into `out`.  Esc alone cancels.
static bool PollRecorder(std::string& out, bool& cancelled) {
    cancelled = false;
    ImGuiIO& io = ImGui::GetIO();
    const std::vector<RecKey>& keys = RecordableKeys();
    for (size_t i = 0; i < keys.size(); i++) {
        if (!ImGui::IsKeyPressed(keys[i].key, false)) continue;
        bool anyMod = io.KeyCtrl || io.KeyShift || io.KeyAlt || io.KeySuper;
        if (keys[i].key == ImGuiKey_Escape && !anyMod) {
            cancelled = true;
            return false;
        }
        std::string combo;
        if (io.KeyCtrl)  combo += "ctrl+";
        if (io.KeyShift) combo += "shift+";
        if (io.KeyAlt)   combo += "alt+";
        if (io.KeySuper) combo += "win+";
        combo += keys[i].name;
        out = combo;
        return true;
    }
    return false;
}

// ---- action editor ---------------------------------------------------------------------

static const char* kMediaKeys[]   = {"play_pause", "next", "prev", "volume_up", "volume_down", "mute"};
static const int kMediaCount = 6;

// Map older media names onto the current ones for the combo box.
static int MediaIndex(const std::wstring& target) {
    const char* older[] = {"play_pause", "next_track", "prev_track", "vol_up", "vol_down", "vol_mute"};
    for (int i = 0; i < kMediaCount; i++) {
        if (target == W(kMediaKeys[i]) || target == W(older[i])) return i;
    }
    return -1;
}


// ---- action editor ---------------------------------------------------------------------

// Same order as ActionType.
static const char* kActionLabels[] = {
    "Do nothing", "Open a program", "Open a website", "Open a folder",
    "Open an app link (URI)", "Press keys", "Media key",
};

// Edits `action` in place.  Returns true when the change should be saved now
// (a text field lost focus, a choice was made, a combo was recorded).
static bool ActionEditor(Action& action, int editorId) {
    bool commit = false;
    char buf[1024];
    float browseW = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2.0f +
                    ImGui::GetStyle().ItemSpacing.x;

    int typeIdx = static_cast<int>(action.type);
    FormLabel("Do this");
    if (ImGui::Combo("##type", &typeIdx, kActionLabels, 7)) {
        ActionType newType = static_cast<ActionType>(typeIdx);
        if (newType != action.type) {
            // A value for one type means nothing for another (a media key name is not a
            // website), so start the new type with empty fields.
            action.type = newType;
            action.target.clear();
            action.args.clear();
            action.workdir.clear();
            if (action.type == ActionType::Media) action.target = W(kMediaKeys[0]);
        }
        g_recordingEditor = 0;
        commit = true;
    }

    switch (action.type) {
        case ActionType::Launch: {
            FormLabel("Program", browseW);
            CopyToBuf(buf, sizeof(buf), U8(action.target));
            if (ImGui::InputTextWithHint("##prog", "wt.exe or C:\\Tools\\app.exe", buf, sizeof(buf))) {
                action.target = W(buf);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) commit = true;
            ImGui::SameLine();
            if (ImGui::Button("Browse...##prog")) {
                std::wstring p = PickPath(false);
                if (!p.empty()) { action.target = p; commit = true; }
            }

            FormLabel("Arguments");
            CopyToBuf(buf, sizeof(buf), U8(action.args));
            if (ImGui::InputTextWithHint("##args", "optional", buf, sizeof(buf))) action.args = W(buf);
            if (ImGui::IsItemDeactivatedAfterEdit()) commit = true;

            FormLabel("Start in", browseW);
            CopyToBuf(buf, sizeof(buf), U8(action.workdir));
            if (ImGui::InputTextWithHint("##wd", "optional", buf, sizeof(buf))) action.workdir = W(buf);
            if (ImGui::IsItemDeactivatedAfterEdit()) commit = true;
            ImGui::SameLine();
            if (ImGui::Button("Browse...##wd")) {
                std::wstring p = PickPath(true);
                if (!p.empty()) { action.workdir = p; commit = true; }
            }
            FormHint("%VARS% are expanded. Store apps like WhatsApp have no .exe: use "
                     "\"Open an app link\" with whatsapp: instead.");
            break;
        }
        case ActionType::Url: {
            FormLabel("Website");
            CopyToBuf(buf, sizeof(buf), U8(action.target));
            if (ImGui::InputTextWithHint("##url", "https://youtube.com", buf, sizeof(buf))) {
                action.target = W(buf);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) commit = true;
            break;
        }
        case ActionType::Folder: {
            FormLabel("Folder", browseW);
            CopyToBuf(buf, sizeof(buf), U8(action.target));
            if (ImGui::InputTextWithHint("##folder", "D:\\programming", buf, sizeof(buf))) {
                action.target = W(buf);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) commit = true;
            ImGui::SameLine();
            if (ImGui::Button("Browse...##folder")) {
                std::wstring p = PickPath(true);
                if (!p.empty()) { action.target = p; commit = true; }
            }
            break;
        }
        case ActionType::Uri: {
            FormLabel("Link");
            CopyToBuf(buf, sizeof(buf), U8(action.target));
            if (ImGui::InputTextWithHint("##uri", "whatsapp:", buf, sizeof(buf))) action.target = W(buf);
            if (ImGui::IsItemDeactivatedAfterEdit()) commit = true;
            FormHint("Examples: whatsapp:  spotify:  ms-settings:bluetooth");
            break;
        }
        case ActionType::Keys: {
            bool recording = (g_recordingEditor == editorId);
            float recW = ImGui::CalcTextSize("Record").x + ImGui::GetStyle().FramePadding.x * 2.0f +
                         ImGui::GetStyle().ItemSpacing.x;
            FormLabel("Keys", recW);
            CopyToBuf(buf, sizeof(buf), U8(action.target));
            if (ImGui::InputTextWithHint("##keys", "ctrl+shift+t", buf, sizeof(buf))) action.target = W(buf);
            if (ImGui::IsItemDeactivatedAfterEdit()) commit = true;
            ImGui::SameLine();
            if (!recording) {
                if (ImGui::Button("Record")) g_recordingEditor = editorId;
            } else {
                if (ColoredButton("Stop", kAccent)) g_recordingEditor = 0;
            }
            if (recording) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(120.0f));
                ImGui::TextColored(Hex(kAccent), "Press the combo now (Esc cancels).");
                std::string combo;
                bool cancelled = false;
                if (PollRecorder(combo, cancelled)) {
                    action.target = W(combo.c_str());
                    g_recordingEditor = 0;
                    commit = true;
                } else if (cancelled) {
                    g_recordingEditor = 0;
                }
            }
            if (!action.target.empty()) {
                actions::ParseResult pr = actions::ParseCombo(action.target);
                if (!pr.ok) {
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(120.0f));
                    ImGui::TextColored(Hex(0xFF8A84), "%s", U8(pr.error).c_str());
                }
            }
            FormHint("Keys can't reach apps running as administrator. win+l and ctrl+alt+del "
                     "can't be sent. Windows key combos run while you record them, so type "
                     "those by hand.");
            break;
        }
        case ActionType::Media: {
            int mi = MediaIndex(action.target);
            if (mi < 0) mi = 0;
            FormLabel("Media key");
            if (ImGui::Combo("##media", &mi, kMediaKeys, kMediaCount)) {
                action.target = W(kMediaKeys[mi]);
                commit = true;
            }
            break;
        }
        default:
            break;
    }

    if (action.type != ActionType::None) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(120.0f));
        if (ImGui::Button("Run it now")) {
            actions::ExecResult r = actions::Execute(action);
            if (!r.ok) {
                g_actionError = U8(r.message);
                ImGui::OpenPopup("Action failed");
            }
        }
    }
    if (ImGui::BeginPopupModal("Action failed", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(g_actionError.c_str());
        if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return commit;
}

// ---- hand diagram ------------------------------------------------------------------------

// Fingers drawn as a base point on the palm and a tip.  Coordinates are for the left
// hand (palms down: thumb on the right); the right hand is the mirror image.
struct FingerShape { const wchar_t* left; const wchar_t* right; float bx, by, tx, ty; char letter; };

static const FingerShape kFingers[5] = {
    {L"LH_LITTLE", L"RH_LITTLE",  38.0f, 116.0f,  28.0f,  60.0f, 'L'},
    {L"LH_RING",   L"RH_RING",    66.0f, 104.0f,  60.0f,  32.0f, 'R'},
    {L"LH_MIDDLE", L"RH_MIDDLE",  94.0f, 102.0f,  94.0f,  20.0f, 'M'},
    {L"LH_INDEX",  L"RH_INDEX",  122.0f, 104.0f, 128.0f,  34.0f, 'I'},
    {L"LH_THUMB",  L"RH_THUMB",  140.0f, 158.0f, 180.0f, 122.0f, 'T'},
};
static const float kHandW   = 200.0f;   // width of one hand's box
static const float kHandGap = 14.0f;
static const float kHandH   = 232.0f;   // including the "Left hand" label
static const float kFingerW = 26.0f;    // finger thickness
static const float kTipR    = 13.0f;    // tip marker radius

static void DrawOneHand(App& app, ImVec2 origin, bool right, const std::wstring& flash) {
    Config& cfg = app.GetConfig();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 palm = HexU(kPalm);

    // Mirror x for the right hand.
    float mirror = 196.0f;
    float px0 = right ? mirror - 152.0f : 20.0f;
    float px1 = right ? mirror - 20.0f : 152.0f;
    dl->AddRectFilled(ImVec2(origin.x + S(px0), origin.y + S(98.0f)),
                      ImVec2(origin.x + S(px1), origin.y + S(198.0f)), palm, S(32.0f));

    // Finger bodies first, so the tip markers sit on top.
    for (int i = 0; i < 5; i++) {
        const FingerShape& f = kFingers[i];
        float bx = right ? mirror - f.bx : f.bx;
        float tx = right ? mirror - f.tx : f.tx;
        ImVec2 b(origin.x + S(bx), origin.y + S(f.by));
        ImVec2 t(origin.x + S(tx), origin.y + S(f.ty));
        dl->AddLine(b, t, palm, S(kFingerW));
        dl->AddCircleFilled(b, S(kFingerW) * 0.5f, palm);
        dl->AddCircleFilled(t, S(kFingerW) * 0.5f, palm);
    }

    for (int i = 0; i < 5; i++) {
        const FingerShape& f = kFingers[i];
        std::wstring pos = right ? f.right : f.left;
        float tx = right ? mirror - f.tx : f.tx;
        ImVec2 t(origin.x + S(tx), origin.y + S(f.ty));
        const FingerEntry* fe = cfg.FindByPosition(pos);
        FingerState st = StateOf(app, fe);

        unsigned col = StateColor(st);
        if (app.IsLinkMode() && app.LinkTarget() == pos) col = kAccent;
        if (!flash.empty() && flash == pos) col = kYellow;

        ImGui::SetCursorScreenPos(ImVec2(t.x - S(kTipR + 4.0f), t.y - S(kTipR + 4.0f)));
        ImGui::PushID(right ? 10 + i : i);
        bool clicked = ImGui::InvisibleButton("##tip", ImVec2(S(kTipR + 4.0f) * 2.0f, S(kTipR + 4.0f) * 2.0f));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (clicked) Select(g_selected == pos ? std::wstring() : pos);

        float r = S(kTipR);
        if (hovered) r += S(1.5f);
        dl->AddCircleFilled(t, r, HexU(col), 32);
        if (g_selected == pos) {
            dl->AddCircle(t, r + S(4.0f), HexU(0xFFFFFF, 0.9f), 32, S(2.0f));
        }
        char letter[2] = {f.letter, '\0'};
        ImVec2 ts = ImGui::CalcTextSize(letter);
        ImU32 lc = (st == FingerState::Empty && col == kEmptyTip) ? HexU(0xC8CCD3) : HexU(0x0F1114);
        ImGui::PushFont(g_fontBold);
        ts = ImGui::CalcTextSize(letter);
        dl->AddText(ImVec2(t.x - ts.x * 0.5f, t.y - ts.y * 0.5f), lc, letter);
        ImGui::PopFont();

        if (hovered) {
            ImGui::BeginTooltip();
            BoldText(U8(PositionLabel(pos)).c_str());
            ImGui::TextDisabled("%s", StateText(st));
            if (fe) {
                ImGui::Text("SubFactor %s", Hex2(fe->subfactor).c_str());
                ImGui::Text("Touch: %s", U8(ActionSummary(fe->action)).c_str());
                if (fe->double_action.type != ActionType::None) {
                    ImGui::Text("Double touch: %s", U8(ActionSummary(fe->double_action)).c_str());
                }
            } else {
                ImGui::TextDisabled("Click to link this finger.");
            }
            ImGui::EndTooltip();
        }
    }

    const char* label = right ? "Right hand" : "Left hand";
    ImVec2 ls = ImGui::CalcTextSize(label);
    float cx = right ? mirror - 86.0f : 86.0f;
    dl->AddText(ImVec2(origin.x + S(cx) - ls.x * 0.5f, origin.y + S(206.0f)), HexU(kTextDim), label);
}

static void DrawHands(App& app) {
    ImVec2 o = ImGui::GetCursorScreenPos();
    float avail = ImGui::GetContentRegionAvail().x;
    float total = S(kHandW * 2.0f + kHandGap);
    float offset = (avail > total) ? (avail - total) * 0.5f : 0.0f;
    std::wstring flash = app.FlashPosition();

    DrawOneHand(app, ImVec2(o.x + offset, o.y), false, flash);
    DrawOneHand(app, ImVec2(o.x + offset + S(kHandW + kHandGap), o.y), true, flash);

    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(total > avail ? total : avail, S(kHandH)));

    // Legend
    struct LegendItem { unsigned col; const char* text; };
    const LegendItem legend[] = {
        {kEmptyTip, "not linked"}, {kGreen, "linked"}, {kAmber, "not in Windows"},
        {kAccent, "linking"}, {kYellow, "just touched"},
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(S(6.0f), S(6.0f)));
    for (int i = 0; i < 5; i++) {
        if (i > 0) ImGui::SameLine(0.0f, S(14.0f));
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = ImGui::GetTextLineHeight();
        dl->AddCircleFilled(ImVec2(p.x + h * 0.4f, p.y + h * 0.5f), h * 0.3f, HexU(legend[i].col));
        ImGui::Dummy(ImVec2(h * 0.8f, h));
        ImGui::SameLine();
        ImGui::TextDisabled("%s", legend[i].text);
    }
    ImGui::PopStyleVar();
}

// ---- left panel lists ----------------------------------------------------------------------

static void DrawLinkedList(App& app) {
    Config& cfg = app.GetConfig();
    SectionTitle("Linked fingers");
    if (cfg.fingers.empty()) {
        ImGui::TextDisabled("None yet. Click a finger on the hand to link it.");
        return;
    }
    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit |
                            ImGuiTableFlags_NoHostExtendX;
    if (ImGui::BeginTable("linked", 3, flags, ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {
        ImGui::TableSetupColumn("Finger", ImGuiTableColumnFlags_WidthFixed, S(110.0f));
        ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, S(44.0f));
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
        const std::vector<std::wstring>& all = AllPositions();
        for (size_t p = 0; p < all.size(); p++) {
            const FingerEntry* fe = cfg.FindByPosition(all[p]);
            if (!fe) continue;
            ImGui::TableNextRow(ImGuiTableRowFlags_None, S(26.0f));
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::PushID(static_cast<int>(p));
            if (ImGui::Selectable(U8(PositionLabel(fe->position)).c_str(), g_selected == fe->position,
                                  ImGuiSelectableFlags_SpanAllColumns)) {
                Select(fe->position);
            }
            bool rowHovered = ImGui::IsItemHovered();
            ImGui::PopID();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", Hex2(fe->subfactor).c_str() + 2);  // "F5"
            ImGui::TableNextColumn();
            std::string summary = U8(ActionSummary(fe->action));
            if (fe->double_action.type != ActionType::None) {
                summary += "   x2: " + U8(ActionSummary(fe->double_action));
            }
            if (fe->action.target.empty() && fe->action.type != ActionType::None) {
                ImGui::TextDisabled("not set");
            } else {
                ImGui::TextUnformatted(summary.c_str());
                if (rowHovered) ImGui::SetTooltip("%s", summary.c_str());
            }
        }
        ImGui::EndTable();
    }
}

static void DrawWindowsFingers(App& app) {
    Config& cfg = app.GetConfig();
    SectionTitle("Enrolled in Windows");
    if (FAILED(app.WindowsFingersResult())) {
        ImGui::TextColored(Hex(0xFF8A84), "Could not list: %s",
                           U8(bio::DescribeHResult(app.WindowsFingersResult())).c_str());
    } else {
        const std::vector<uint8_t>& wf = app.WindowsFingers();
        int unlinked = 0;
        std::string line;
        for (size_t i = 0; i < wf.size(); i++) {
            if (cfg.FindBySubfactor(wf[i])) continue;
            if (!line.empty()) line += ", ";
            line += Hex2(wf[i]);
            unlinked++;
        }
        ImGui::Text("%d finger(s) enrolled for your account.", static_cast<int>(wf.size()));
        if (unlinked > 0) {
            ImGui::TextColored(Hex(kAmber), "Not linked yet: %s", line.c_str());
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextDisabled("Windows doesn't say which finger these are. Click a finger on "
                                "the hand and link it.");
            ImGui::PopTextWrapPos();
        }
    }
    if (ImGui::Button("Refresh")) app.RefreshWindowsFingers();
    ImGui::SameLine();
    if (ImGui::Button("Add a finger in Windows...")) {
        if (!app.GetConfig().register_notice_shown) {
            ImGui::OpenPopup("Add a finger");
        } else {
            OpenFingerprintSettings();
        }
    }
    if (ImGui::BeginPopupModal("Add a finger", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Fingers added here can also sign in to Windows.");
        ImGui::TextUnformatted("When you're done, come back, press Refresh,");
        ImGui::TextUnformatted("pick the finger on the hand and link it.");
        ImGui::Spacing();
        if (ColoredButton("Open Windows Settings", kAccent)) {
            app.GetConfig().register_notice_shown = true;
            app.SaveNow();
            OpenFingerprintSettings();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// ---- right panel -----------------------------------------------------------------------------

static void DrawEmptySelection() {
    ImGui::Dummy(ImVec2(0.0f, S(30.0f)));
    ImGui::PushFont(g_fontTitle);
    ImGui::TextUnformatted("Pick a finger");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Click a finger on the hand to link it to a fingerprint or change what "
                        "it does. Hover a finger to see its action.");
    ImGui::PopTextWrapPos();
}

static void DrawSelected(App& app) {
    Config& cfg = app.GetConfig();
    if (g_selected.empty()) {
        DrawEmptySelection();
        return;
    }

    FingerEntry* fe = cfg.FindByPosition(g_selected);
    FingerState st = StateOf(app, fe);
    bool linking = app.IsLinkMode() && app.LinkTarget() == g_selected;

    // Title row: name, state pill, and the finger's buttons on the right.
    float rowX = ImGui::GetCursorPosX();
    float rowY = ImGui::GetCursorPosY();
    float rowW = ImGui::GetContentRegionAvail().x;
    ImGui::PushFont(g_fontTitle);
    ImGui::TextUnformatted(U8(PositionLabel(g_selected)).c_str());
    float titleH = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    ImGui::SameLine(0.0f, S(12.0f));
    ImGui::SetCursorPosY(rowY + (titleH - PillHeight()) * 0.5f);
    if (linking) {
        Pill("Waiting for touch", kAccent);
    } else {
        Pill(StateText(st), StateColor(st) == kEmptyTip ? kTextDim : StateColor(st));
    }

    if (fe && !linking) {
        const char* labels[] = {"Test", "Re-link", "Remove"};
        ButtonRow row = RightAlignedRow(labels, 3, rowX, rowW,
                                        rowY + (titleH - ImGui::GetFrameHeight()) * 0.5f);
        PlaceButton(row, "Test");
        if (app.IsTestMode()) {
            if (ColoredButton("Test", kAccent)) app.CancelTest();
        } else {
            if (ImGui::Button("Test")) app.StartTest(g_selected);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("The next touch lights up its finger on the hand. Nothing runs.");
        }
        PlaceButton(row, "Re-link");
        if (ImGui::Button("Re-link")) app.StartLink(g_selected);
        PlaceButton(row, "Remove");
        if (DangerButton("Remove")) ImGui::OpenPopup("Remove link");
    }
    // Back to the left edge, below the title row.
    ImGui::SetCursorPos(ImVec2(rowX, rowY + titleH + ImGui::GetStyle().ItemSpacing.y));

    if (fe) ImGui::TextDisabled("Fingerprint ID %s", Hex2(fe->subfactor).c_str());
    ImGui::Spacing();

    if (linking) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(Hex(kAccent), "Touch the sensor with your %s now.",
                           U8(PositionLabel(g_selected)).c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Cancel")) app.CancelLink();
        return;
    }

    if (!fe) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("This finger must already be enrolled in Windows. Press Link, then "
                            "touch the sensor once with it.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ColoredButton("Link this finger", kAccent)) app.StartLink(g_selected);
        return;
    }

    if (app.IsTestMode()) {
        ImGui::TextColored(Hex(kAccent), "Test: touch the sensor. Press Test again to stop.");
    }
    if (st == FingerState::LinkedMissing) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(Hex(kAmber), "Windows no longer lists this fingerprint. Add it again "
                                        "in Settings and re-link it.");
        ImGui::PopTextWrapPos();
    }

    SectionTitle("When touched");
    ImGui::PushID("single");
    if (ActionEditor(fe->action, 1)) app.SaveNow();
    ImGui::PopID();

    ImGui::Spacing();
    ImGuiTreeNodeFlags dflags = 0;
    if (fe->double_action.type != ActionType::None) dflags = ImGuiTreeNodeFlags_DefaultOpen;
    ImGui::PushFont(g_fontBold);
    bool open = ImGui::CollapsingHeader("When touched twice (optional)", dflags);
    ImGui::PopFont();
    if (open) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Touch twice within %u ms to run this instead. While this is set, "
                            "the single touch waits that long before it runs.", cfg.double_touch_ms);
        ImGui::PopTextWrapPos();
        ImGui::PushID("double");
        if (ActionEditor(fe->double_action, 2)) app.SaveNow();
        ImGui::PopID();
    }

    if (ImGui::BeginPopupModal("Remove link", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Unlink %s from Teletouche?", U8(PositionLabel(g_selected)).c_str());
        ImGui::TextDisabled("The fingerprint stays in Windows and still signs you in.");
        ImGui::Spacing();
        if (ColoredButton("Unlink", kRed)) {
            UnlinkFinger(cfg, g_selected);
            app.SaveNow();
            log::Write(L"Unlinked " + g_selected);
            g_recordingEditor = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

static void DrawSettings(App& app) {
    Config& cfg = app.GetConfig();
    SectionTitle("Settings");

    bool listening = cfg.listening;
    if (ImGui::Checkbox("Run actions on touch", &listening)) app.SetListening(listening);

    bool notif = cfg.notifications;
    if (ImGui::Checkbox("Show a notification on each touch", &notif)) {
        cfg.notifications = notif;
        app.SaveNow();
    }

    if (!g_autostartKnown) {
        g_autostart = autostart::IsEnabled();
        g_autostartKnown = true;
    }
    bool autorun = g_autostart;
    if (ImGui::Checkbox("Start with Windows (in the tray)", &autorun)) {
        bool ok = autorun ? autostart::Enable() : autostart::Disable();
        if (!ok) log::Write(L"Could not change the Start with Windows setting");
        g_autostart = autostart::IsEnabled();
    }

    ImGui::Spacing();
    FormLabel("Cooldown");
    int cd = static_cast<int>(cfg.cooldown_ms);
    if (ImGui::SliderInt("##cooldown", &cd, 100, 5000, "%d ms")) cfg.cooldown_ms = static_cast<unsigned>(cd);
    if (ImGui::IsItemDeactivatedAfterEdit()) app.SaveNow();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The same finger won't fire again within this time.");

    FormLabel("Double touch");
    int dt = static_cast<int>(cfg.double_touch_ms);
    if (ImGui::SliderInt("##double", &dt, static_cast<int>(kMinDoubleTouchMs),
                         static_cast<int>(kMaxDoubleTouchMs), "%d ms")) {
        cfg.double_touch_ms = static_cast<unsigned>(dt);
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) app.SaveNow();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("How long to wait for a second touch.");
}

// ---- header ------------------------------------------------------------------------------------

static void DrawHeader(App& app, bool& keepOpen) {
    Config& cfg = app.GetConfig();
    float rowX = ImGui::GetCursorPosX();
    float rowY = ImGui::GetCursorPosY();
    float rowW = ImGui::GetContentRegionAvail().x;

    ImGui::PushFont(g_fontTitle);
    ImGui::TextUnformatted(kAppName);
    float titleH = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    ImGui::SameLine(0.0f, S(14.0f));
    ImGui::SetCursorPosY(rowY + (titleH - PillHeight()) * 0.5f);
    if (app.IsLocked()) {
        Pill("Locked", kTextDim);
    } else if (!app.MonitorRunning()) {
        Pill("Sensor not available", kRed);
    } else if (!cfg.listening) {
        Pill("Paused", kAmber);
    } else {
        Pill("Listening", kGreen);
    }

    const char* pauseLabel = cfg.listening ? "Pause" : "Resume";
    // Buttons: one row, all at the same height, centred on the title.
    const char* labels[] = {pauseLabel, "Open log", "Hide to tray", "Exit"};
    float buttonY = rowY + (titleH - ImGui::GetFrameHeight()) * 0.5f;
    ButtonRow row = RightAlignedRow(labels, 4, rowX, rowW, buttonY);
    PlaceButton(row, pauseLabel);
    if (ImGui::Button(pauseLabel)) app.SetListening(!cfg.listening);
    PlaceButton(row, "Open log");
    if (ImGui::Button("Open log")) {
        ShellExecuteW(nullptr, L"open", log::Path().c_str(), nullptr, nullptr, SW_SHOW);
    }
    PlaceButton(row, "Hide to tray");
    if (ImGui::Button("Hide to tray")) ShowWindow(app.Hwnd(), SW_HIDE);
    PlaceButton(row, "Exit");
    if (ImGui::Button("Exit")) keepOpen = false;

    // Back to the left edge, below the title row.
    ImGui::SetCursorPos(ImVec2(rowX, rowY + titleH + ImGui::GetStyle().ItemSpacing.y));

    // Status line (fixed height so the layout doesn't jump).
    if (!app.MonitorRunning() && !app.IsLocked()) {
        ImGui::TextColored(Hex(0xFF8A84), "%s", U8(bio::DescribeHResult(app.MonitorResult())).c_str());
    } else if (!app.StatusLine().empty()) {
        ImGui::TextDisabled("%s", U8(app.StatusLine()).c_str());
    } else {
        ImGui::TextDisabled("Touch the sensor with a linked finger to run its action.");
    }
}

// ---- welcome screen --------------------------------------------------------------------------------

// Timeline in seconds.  Ridges draw in, a scan line sweeps down and the print turns
// green, the name fades in, then everything fades into the main screen.
static const float kRidgeStep   = 0.07f;   // delay between ridges
static const float kRidgeDraw   = 0.55f;   // time to draw one ridge
static const float kScanStart   = 0.95f;
static const float kScanTime    = 0.55f;
static const float kNameStart   = 1.25f;
static const float kFadeStart   = 2.45f;
static const float kFadeEnd     = 2.85f;
static const int   kRidgeCount  = 9;

static double g_splashStart = -1.0;
static bool   g_splashDone  = false;

static float Clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}
static float EaseOut(float t) {
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}
static ImU32 Mix(unsigned a, unsigned b, float t, float alpha) {
    ImVec4 ca = Hex(a);
    ImVec4 cb = Hex(b);
    ImVec4 c(ca.x + (cb.x - ca.x) * t, ca.y + (cb.y - ca.y) * t, ca.z + (cb.z - ca.z) * t, alpha);
    return ImGui::ColorConvertFloat4ToU32(c);
}

// One fingerprint ridge: an open ellipse drawn from a0 to a1 (radians, 0 = right,
// clockwise), only the first `progress` part of it.
static void Ridge(ImDrawList* dl, ImVec2 c, float rx, float ry, float a0, float a1,
                  float progress, ImU32 col, float thick) {
    if (progress <= 0.0f) return;
    int segments = 48;
    float end = a0 + (a1 - a0) * progress;
    for (int k = 0; k <= segments; k++) {
        float a = a0 + (end - a0) * static_cast<float>(k) / static_cast<float>(segments);
        dl->PathLineTo(ImVec2(c.x + rx * cosf(a), c.y + ry * sinf(a)));
    }
    dl->PathStroke(col, ImDrawFlags_None, thick);
}

static void DrawSplash(float t, float alpha) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImVec2 size = io.DisplaySize;
    dl->AddRectFilled(ImVec2(0.0f, 0.0f), size, HexU(kBg, alpha));

    ImVec2 c(size.x * 0.5f, size.y * 0.42f);
    float thick = S(3.2f);
    float pi = 3.14159265f;

    // Print colour: accent while drawing, green once the scan has passed.
    float green = Clamp01((t - (kScanStart + kScanTime * 0.6f)) / 0.3f);

    float maxRy = 0.0f;
    for (int i = 0; i < kRidgeCount; i++) {
        float rx = S(10.0f + 8.5f * static_cast<float>(i));
        float ry = rx * 1.28f;
        if (ry > maxRy) maxRy = ry;
        // Open at the bottom.  The gap, a twist and a small drop of the inner ridges
        // vary per ridge so the gaps don't line up and it looks like a real print.
        float fi    = static_cast<float>(i);
        float gap   = 0.30f + 0.07f * static_cast<float>((i * 5) % 3) + 0.04f * fi;
        float twist = 0.42f * sinf(fi * 2.3f);
        float a0 = pi * 0.5f + gap + twist;
        float a1 = pi * 2.5f - gap + twist * 0.4f;
        ImVec2 rc(c.x, c.y + S(1.6f) * (static_cast<float>(kRidgeCount - 1) - fi));
        float p  = EaseOut(Clamp01((t - kRidgeStep * fi) / kRidgeDraw));
        Ridge(dl, rc, rx, ry, a0, a1, p, Mix(kAccent, kGreen, green, 0.95f * alpha), thick);
    }

    // Scan line with a soft glow.
    float s = (t - kScanStart) / kScanTime;
    if (s > 0.0f && s < 1.0f) {
        float y = c.y - maxRy - S(8.0f) + (maxRy * 2.0f + S(16.0f)) * s;
        float half = S(110.0f);
        for (int g = 0; g < 6; g++) {
            float off = S(2.0f) * static_cast<float>(g);
            float ga = (0.22f - 0.035f * static_cast<float>(g)) * alpha;
            dl->AddRectFilled(ImVec2(c.x - half, y - off), ImVec2(c.x + half, y + off + S(1.0f)),
                              HexU(kAccent, ga));
        }
        dl->AddLine(ImVec2(c.x - half, y), ImVec2(c.x + half, y), HexU(0x9CC2FF, alpha), S(2.0f));
    }

    // Name and tagline.
    float na = EaseOut(Clamp01((t - kNameStart) / 0.5f)) * alpha;
    float rise = (1.0f - EaseOut(Clamp01((t - kNameStart) / 0.5f))) * S(10.0f);
    ImGui::PushFont(g_fontHero);
    ImVec2 ns = ImGui::CalcTextSize(kAppName);
    ImGui::PopFont();
    dl->AddText(g_fontHero, g_fontHero->FontSize,
                ImVec2(c.x - ns.x * 0.5f, c.y + maxRy + S(34.0f) + rise), HexU(kText, na), kAppName);
    float ta = EaseOut(Clamp01((t - kNameStart - 0.2f) / 0.5f)) * alpha;
    ImVec2 ts = ImGui::CalcTextSize(kTagline);
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y + maxRy + S(34.0f) + ns.y + S(8.0f) + rise),
                HexU(kTextDim, ta), kTagline);
}

// Returns true while the welcome screen still covers everything (main UI not drawn).
static bool SplashBlocksMain(float& t) {
    double now = ImGui::GetTime();
    if (g_splashStart < 0.0) g_splashStart = now;
    t = static_cast<float>(now - g_splashStart);

    // Click or key skips straight to the fade.
    bool skip = ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Space) ||
                ImGui::IsKeyPressed(ImGuiKey_Enter);
    if (skip && t < kFadeStart) {
        g_splashStart = now - static_cast<double>(kFadeStart);
        t = kFadeStart;
    }
    if (t >= kFadeEnd) g_splashDone = true;
    return t < kFadeStart;
}

// An invisible window over everything so clicks during the welcome screen don't
// reach the main UI.
static void SplashInputBlocker() {
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::Begin("##splash", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::End();
}

// ---- frame -----------------------------------------------------------------------------------------

static void DrawMain(App& app, bool& keepOpen);

void Draw(App& app, bool& keepOpen) {
    if (!g_splashDone) {
        float t = 0.0f;
        if (SplashBlocksMain(t)) {
            SplashInputBlocker();
            DrawSplash(t, 1.0f);
            return;
        }
        DrawMain(app, keepOpen);
        if (!g_splashDone) {
            SplashInputBlocker();
            DrawSplash(t, 1.0f - Clamp01((t - kFadeStart) / (kFadeEnd - kFadeStart)));
        }
        return;
    }
    DrawMain(app, keepOpen);
}

static void DrawMain(App& app, bool& keepOpen) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar |
                 ImGuiWindowFlags_NoScrollWithMouse);

    DrawHeader(app, keepOpen);
    ImGui::Spacing();

    float leftW = S(kHandW * 2.0f + kHandGap) + ImGui::GetStyle().WindowPadding.x * 2.0f + S(16.0f);
    float availH = ImGui::GetContentRegionAvail().y;
    ImGuiChildFlags cflags = ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding;

    ImGui::BeginChild("left", ImVec2(leftW, availH), cflags);
    DrawHands(app);
    ImGui::Spacing();
    DrawLinkedList(app);
    ImGui::Spacing();
    DrawWindowsFingers(app);
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("right", ImVec2(0.0f, availH), cflags);
    DrawSelected(app);
    ImGui::Spacing();
    ImGui::Spacing();
    DrawSettings(app);
    ImGui::EndChild();

    ImGui::End();
}

}  // namespace fk::ui
