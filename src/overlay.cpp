// EditorAI overlay — the mod's primary UI (ImGui via gd-imgui-cocos).
// Two tabs: Chat (session list + conversations + the new-chat composer in
// one place) and Settings (full mod configuration, theme, OAuth).
// Opens with a user-bindable key on desktop (default E) or the floating
// bubble on touch devices; redrawn every frame, so nothing here can ever go
// stale. All inputs persist across restarts via Geode saved values.
#ifdef EDITORAI_HAS_IMGUI

#include "sessions.hpp"
#include "native_studio.hpp"
#include "ui_layout.hpp"
#include "game_replay.hpp"
#include <Geode/Geode.hpp>
#ifdef GEODE_IS_DESKTOP
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#endif
#include <imgui-cocos.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <unordered_set>
#include <cstring>
#include <unordered_map>

using namespace geode::prelude;

namespace {

// ── Theme ────────────────────────────────────────────────────────────────────
// User-tunable via Settings → Theme (persisted as hex in saved values).
// The non-themed semantic colors (dim/error/ok/warn) stay fixed.
ImVec4 COL_ACCENT {0.36f, 0.69f, 1.00f, 1.f};
ImVec4 COL_BG     {0.045f, 0.047f, 0.052f, 1.f};
ImVec4 COL_USER   {0.45f, 0.85f, 1.00f, 1.f};
ImVec4 COL_AI     {0.45f, 0.95f, 0.55f, 1.f};
ImVec4 COL_TOOL   {1.00f, 0.78f, 0.30f, 1.f};
constexpr ImVec4 COL_DIM  {0.62f, 0.62f, 0.66f, 1.f};
constexpr ImVec4 COL_ERR  {1.00f, 0.38f, 0.38f, 1.f};
constexpr ImVec4 COL_OK   {0.40f, 0.95f, 0.45f, 1.f};
constexpr ImVec4 COL_WARN {1.00f, 0.85f, 0.35f, 1.f};

struct ThemeSlot { const char* key; const char* label; ImVec4* col; ImVec4 def; };
ThemeSlot THEME_SLOTS[] = {
    {"ui-col-accent", "accent",      &COL_ACCENT, {0.36f, 0.69f, 1.00f, 1.f}},
    {"ui-col-bg",     "background",  &COL_BG,     {0.045f, 0.047f, 0.052f, 1.f}},
    {"ui-col-user",   "your messages", &COL_USER, {0.45f, 0.85f, 1.00f, 1.f}},
    {"ui-col-ai",     "AI messages", &COL_AI,     {0.45f, 0.95f, 0.55f, 1.f}},
    {"ui-col-tool",   "tool calls",  &COL_TOOL,   {1.00f, 0.78f, 0.30f, 1.f}},
};
bool g_themeLoaded = false;
ImGuiStyle g_baseStyle;
float g_uiScale = 1.f;
bool g_showArchived = false;
bool g_resetPanelSize = false;
bool g_historyOpen = true;
bool g_activityOpen = false;
int g_workspacePage = 0;
std::string g_actionNotice;
float g_actionNoticeTtl = 0.f;

std::string vecToHex(const ImVec4& v) {
    return fmt::format("{:02X}{:02X}{:02X}",
        (int)std::clamp(v.x * 255.f, 0.f, 255.f),
        (int)std::clamp(v.y * 255.f, 0.f, 255.f),
        (int)std::clamp(v.z * 255.f, 0.f, 255.f));
}
ImVec4 hexToVec(const std::string& hex, const ImVec4& def) {
    if (hex.size() != 6) return def;
    int v[3];
    for (int i = 0; i < 3; ++i) {
        auto r = geode::utils::numFromString<int>(hex.substr(i * 2, 2), 16);
        if (!r) return def;
        v[i] = r.unwrap();
    }
    return ImVec4(v[0] / 255.f, v[1] / 255.f, v[2] / 255.f, 1.f);
}
void loadTheme() {
    for (auto& s : THEME_SLOTS)
        *s.col = hexToVec(editoraiGetSavedStr(s.key, vecToHex(s.def)), s.def);
    g_themeLoaded = true;
}

// Derive every ImGui chrome color from the two user choices (bg + accent)
// each frame — keeps the whole window coherent however they tint it.
void applyThemeFrame() {
    auto lift = [](const ImVec4& c, float d, float a = 1.f) {
        return ImVec4(std::min(c.x + d, 1.f), std::min(c.y + d, 1.f),
                      std::min(c.z + d, 1.f), a);
    };
    auto dim = [](const ImVec4& c, float f, float a = 1.f) {
        return ImVec4(c.x * f, c.y * f, c.z * f, a);
    };
    auto* c = ImGui::GetStyle().Colors;
    c[ImGuiCol_WindowBg]       = ImVec4(COL_BG.x, COL_BG.y, COL_BG.z, 1.f);
    c[ImGuiCol_ChildBg]        = lift(COL_BG, 0.02f, 1.f);
    c[ImGuiCol_PopupBg]        = lift(COL_BG, 0.03f, 0.98f);
    c[ImGuiCol_FrameBg]        = lift(COL_BG, 0.07f);
    c[ImGuiCol_FrameBgHovered] = lift(COL_BG, 0.11f);
    c[ImGuiCol_FrameBgActive]  = lift(COL_BG, 0.14f);
    c[ImGuiCol_Button]         = lift(COL_BG, 0.09f);
    c[ImGuiCol_ButtonHovered]  = lift(COL_BG, 0.15f);
    c[ImGuiCol_ButtonActive]   = dim(COL_ACCENT, 0.55f);
    c[ImGuiCol_Header]         = dim(COL_ACCENT, 0.38f);
    c[ImGuiCol_HeaderHovered]  = dim(COL_ACCENT, 0.50f);
    c[ImGuiCol_HeaderActive]   = dim(COL_ACCENT, 0.60f);
    c[ImGuiCol_Tab]            = lift(COL_BG, 0.05f);
    c[ImGuiCol_TabHovered]     = dim(COL_ACCENT, 0.55f);
    c[ImGuiCol_TabSelected]    = dim(COL_ACCENT, 0.45f);
    c[ImGuiCol_TitleBgActive]  = lift(COL_BG, 0.015f);
    c[ImGuiCol_TitleBg]        = lift(COL_BG, 0.015f);
    c[ImGuiCol_Border]         = lift(COL_BG, 0.09f, .65f);
    c[ImGuiCol_Text]           = ImVec4(.90f,.93f,.97f,1.f);
    c[ImGuiCol_Separator]      = lift(COL_BG, .12f);
    c[ImGuiCol_CheckMark]      = COL_ACCENT;
    c[ImGuiCol_SliderGrab]     = COL_ACCENT;
    c[ImGuiCol_SliderGrabActive] = lift(COL_ACCENT, 0.15f);
}

// Every EditorAI ImGui text box opts into this callback. ImGui normally owns
// Ctrl+A and Shift-selection itself, but the game/backend can consume the
// physical keyboard event before the focused widget observes the modifier.
// The keyboard hook below mirrors modifiers into ImGui explicitly; this
// callback makes Select All deterministic for whichever field is active.
int textSelectionCallback(ImGuiInputTextCallbackData* data) {
    if (data && ImGui::GetIO().KeyCtrl &&
        ImGui::IsKeyPressed(ImGuiKey_A, false))
        data->SelectAll();
    return 0;
}

constexpr ImGuiInputTextFlags TEXT_SELECTION_FLAGS =
    ImGuiInputTextFlags_CallbackAlways;

// ── State ────────────────────────────────────────────────────────────────────
struct OverlayState {
    bool panelOpen = false;
    int  selectedSessionId = -1;
    char chatInput[2048] = {};
    int  chatMode = 0;              // 0 edit, 1 plan, 2 chat
    bool composing = false;         // right pane shows the new-chat composer
    // Composer ("+ new chat")
    char genPrompt[4096] = {};
    int  genTarget = -1;            // -1 current, -2 new, >=0 local index
    bool genReplace = false;
    int genMode = 0; // build / read-only plan / read-only chat
    std::string genError;
    float genErrorTtl = 0.f;        // seconds the error line stays visible
    std::vector<LocalLevelInfo> levels;
    bool levelsFresh = false;
    char styleLevelId[24] = {};     // style = "levelID" reference level
    bool diffCustom  = false;       // "custom..." picked in difficulty combo
    bool styleCustom = false;       // "custom..." picked in style combo
    bool persistedLoaded = false;   // saved-value inputs loaded once
    // Generate with a deferred target (new level / picked level) creates its
    // session only once the editor opens — until a session with id beyond
    // this marker appears, the chat pane must not latch onto an OLD session.
    int  pendingSelectAfter = -1;
};
OverlayState g_st;
float g_animT = 0.f;                // panel open/close animation (0..1)
float g_persistTimer = 0.f;         // session-persist throttle
bool  g_keyCapture = false;            // Settings is waiting for a new hotkey
std::vector<int> g_keyCapturePending;  // keys collected so far this capture (<=3)
std::vector<int> g_toggleSeqCache;     // hotkey sequence, re-read at most 1x/s
double g_toggleSeqCacheAt = -1e9;      // last cache refresh (steady seconds)

// The panel hotkey is user-bindable (Settings → Controls). cocos keycodes
// mirror Windows VK codes, so names derive from ranges + a few specials.
std::string keyDisplayName(int k) {
    if (k >= 'A' && k <= 'Z') return std::string(1, (char)k);
    if (k >= '0' && k <= '9') return std::string(1, (char)k);
    if (k >= 112 && k <= 123) return fmt::format("F{}", k - 111);
    switch (k) {
        case 8:   return "Backspace";
        case 9:   return "Tab";
        case 13:  return "Enter";
        case 32:  return "Space";
        case 35:  return "End";
        case 36:  return "Home";
        case 45:  return "Insert";
        case 46:  return "Delete";
        case 192: return "`";
    }
    return fmt::format("key {}", k);
}
std::string keySeqDisplayName(const std::vector<int>& seq) {
    if (seq.empty()) return "(none)";
    std::string out;
    for (size_t i = 0; i < seq.size(); ++i) {
        if (i) out += " > ";
        out += keyDisplayName(seq[i]);
    }
    return out;
}
double nowSeconds() {
    return std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
// The panel toggle is a SEQUENCE of 1-3 keys pressed in a row (default: just
// E). Stored as three saved ints (ov-toggle-key / -key2 / -key3; 0 = unused).
// Cached (read per-keypress AND per-frame) and refreshed at most 1x/s; the
// capture path rewrites the cache directly so a rebind takes effect at once.
const std::vector<int>& overlayToggleSeq() {
    double now = nowSeconds();
    if (g_toggleSeqCache.empty() || now - g_toggleSeqCacheAt > 1.0) {
        g_toggleSeqCacheAt = now;
        g_toggleSeqCache.clear();
        int k1 = (int)editoraiGetSavedInt("ov-toggle-key",
                    (int)cocos2d::enumKeyCodes::KEY_E);
        int k2 = (int)editoraiGetSavedInt("ov-toggle-key2", 0);
        int k3 = (int)editoraiGetSavedInt("ov-toggle-key3", 0);
        if (k1 > 0) g_toggleSeqCache.push_back(k1);
        if (k2 > 0) g_toggleSeqCache.push_back(k2);
        if (k3 > 0) g_toggleSeqCache.push_back(k3);
        if (g_toggleSeqCache.empty())   // never leave it un-toggleable
            g_toggleSeqCache.push_back((int)cocos2d::enumKeyCodes::KEY_E);
    }
    return g_toggleSeqCache;
}
// Persist a captured sequence (1-3 keys) and refresh the cache immediately.
void commitToggleSeq(const std::vector<int>& seq) {
    editoraiSetSavedInt("ov-toggle-key",  seq.size() > 0 ? seq[0] : (int)cocos2d::enumKeyCodes::KEY_E);
    editoraiSetSavedInt("ov-toggle-key2", seq.size() > 1 ? seq[1] : 0);
    editoraiSetSavedInt("ov-toggle-key3", seq.size() > 2 ? seq[2] : 0);
    g_toggleSeqCache = seq.empty()
        ? std::vector<int>{ (int)cocos2d::enumKeyCodes::KEY_E } : seq;
    g_toggleSeqCacheAt = nowSeconds();
}

// Inputs the user typed survive restarts (Geode saved values).
void loadPersistedInputs() {
    snprintf(g_st.genPrompt, sizeof(g_st.genPrompt), "%s",
             editoraiGetSavedStr("ov-gen-prompt").c_str());
    snprintf(g_st.styleLevelId, sizeof(g_st.styleLevelId), "%s",
             editoraiGetSavedStr("ov-style-id").c_str());
    g_st.genReplace = editoraiGetSavedInt("ov-gen-replace", 0) != 0;
    g_st.chatMode   = (int)std::clamp<int64_t>(
        editoraiGetSavedInt("ov-chat-mode", 0), 0, 2);
    g_st.persistedLoaded = true;
}

// Mobile-style UI? True only on real touch devices (compile-time). The
// floating-bubble layout and the gameplay guards key off this.
bool uiMobile() {
#ifdef GEODE_IS_MOBILE
    return true;
#else
    return false;
#endif
}

ImVec4 stateColor(GenSession::State s) {
    switch (s) {
        case GenSession::State::Running:        return COL_WARN;
        case GenSession::State::AwaitingEditor: return COL_ACCENT;
        case GenSession::State::Staged:         return COL_OK;
        case GenSession::State::Done:           return COL_OK;
        case GenSession::State::Failed:         return COL_ERR;
    }
    return ImVec4(1, 1, 1, 1);
}

void tipIfHovered(const char* tip) {
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", tip);
}

// ── Settings widgets (write-through to mod settings; every one has a tip) ───
void settingToggle(const char* label, const char* id, const char* tip = nullptr) {
    bool v = editoraiGetBool(id);
    if (ImGui::Checkbox(fmt::format("{}##{}", label, id).c_str(), &v))
        editoraiSetBool(id, v);
    tipIfHovered(tip);
}

void settingInt(const char* label, const char* id, int mn, int mx,
                const char* tip = nullptr, ImGuiSliderFlags flags = 0) {
    int v = (int)editoraiGetInt(id);
    ImGui::SetNextItemWidth(170.f);
    if (ImGui::SliderInt(fmt::format("{}##{}", label, id).c_str(), &v, mn, mx,
                         "%d", flags))
        editoraiSetInt(id, (int64_t)v);
    tipIfHovered(tip);
}

// Text settings keep a per-id edit buffer; the live value re-syncs whenever
// the field is not focused and writes back when editing ends — so external
// changes show up, but typing is never clobbered mid-keystroke.
// lastFrame: stamped when the field renders. The tab-bar cleanup only clears
// editing flags for fields NOT rendered this frame — settingText is used in
// BOTH tabs (composer's custom difficulty/style), and a blanket clear while
// the Chat tab renders one would clobber in-progress typing every frame.
struct TextBuf { std::array<char, 256> buf{}; bool editing = false; int lastFrame = -1; };
std::unordered_map<std::string, TextBuf>& textBufs() {
    static std::unordered_map<std::string, TextBuf> b;
    return b;
}

// Named BYOPAK profiles. Geode saved values live in this mod's local save
// directory; nothing here is synced or sent anywhere. A profile includes the
// key because endpoints commonly use different credentials, and loading a
// URL with the previous endpoint's key is both confusing and unsafe.
struct EndpointProfile {
    std::string name, url, model, auth, key;
};

std::vector<EndpointProfile> loadEndpointProfiles() {
    std::vector<EndpointProfile> out;
    auto raw = editoraiGetSavedStr("custom-endpoint-profiles", "");
    if (raw.empty()) return out;
    auto parsed = matjson::parse(raw);
    if (!parsed) return out;
    const auto root = parsed.unwrap();
    if (!root.isArray()) return out;
    for (size_t i = 0; i < root.size() && out.size() < 20; ++i) {
        const auto e = root[i];
        if (!e.isObject()) continue;
        EndpointProfile p;
        p.name  = e["name"].asString().unwrapOr("");
        p.url   = e["url"].asString().unwrapOr("");
        p.model = e["model"].asString().unwrapOr("");
        p.auth  = e["auth"].asString().unwrapOr("");
        p.key   = e["key"].asString().unwrapOr("");
        if (!p.name.empty() && !p.url.empty()) out.push_back(std::move(p));
    }
    return out;
}

void saveEndpointProfiles(const std::vector<EndpointProfile>& profiles) {
    auto arr = matjson::Value::array();
    for (auto& p : profiles) {
        auto e = matjson::Value::object();
        e["name"] = p.name; e["url"] = p.url; e["model"] = p.model;
        e["auth"] = p.auth; e["key"] = p.key;
        arr.push(std::move(e));
    }
    editoraiSetSavedStr("custom-endpoint-profiles", arr.dump());
}

void endpointProfilesWidget() {
    static std::string selected;
    static std::array<char, 64> newName{};
    auto profiles = loadEndpointProfiles();
    if (!selected.empty() && std::none_of(profiles.begin(), profiles.end(),
            [&](const EndpointProfile& p) { return p.name == selected; }))
        selected.clear();

    ImGui::TextColored(COL_DIM, "saved locally");
    ImGui::SetNextItemWidth(210.f);
    if (ImGui::BeginCombo("endpoint profile##custom-profiles",
                          selected.empty() ? "(none)" : selected.c_str())) {
        for (auto& p : profiles) {
            bool isSelected = selected == p.name;
            if (ImGui::Selectable(p.name.c_str(), isSelected)) selected = p.name;
            if (isSelected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(selected.empty());
    if (ImGui::SmallButton("Load")) {
        for (auto& p : profiles) if (p.name == selected) {
            editoraiSetStr("custom-provider-name", p.name);
            editoraiSetStr("custom-provider-url", p.url);
            editoraiSetStr("custom-provider-model", p.model);
            editoraiSetStr("custom-provider-auth", p.auth);
            editoraiSetStr("custom-provider-api-key", p.key);
            for (auto& [id, tb] : textBufs()) tb.editing = false;
            break;
        }
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Delete")) {
        profiles.erase(std::remove_if(profiles.begin(), profiles.end(),
            [&](const EndpointProfile& p) { return p.name == selected; }), profiles.end());
        saveEndpointProfiles(profiles);
        selected.clear();
    }
    ImGui::EndDisabled();

    ImGui::SetNextItemWidth(150.f);
    ImGui::InputTextWithHint("##endpoint-profile-name", "profile name",
        newName.data(), newName.size(), TEXT_SELECTION_FLAGS, textSelectionCallback);
    ImGui::SameLine();
    if (ImGui::SmallButton("Save current")) {
        std::string name = newName.data();
        if (name.empty()) name = editoraiGetStr("custom-provider-name");
        std::string url = editoraiGetStr("custom-provider-url");
        if (!name.empty() && !url.empty()) {
            EndpointProfile current{name, url,
                editoraiGetStr("custom-provider-model"),
                editoraiGetStr("custom-provider-auth"),
                editoraiGetStr("custom-provider-api-key")};
            auto it = std::find_if(profiles.begin(), profiles.end(),
                [&](const EndpointProfile& p) { return p.name == name; });
            if (it == profiles.end()) {
                if (profiles.size() < 20) profiles.push_back(std::move(current));
            } else *it = std::move(current);
            saveEndpointProfiles(profiles);
            selected = name;
            newName.fill(0);
        }
    }
    tipIfHovered("Saves name, URL, model, auth template and key only in this "
                 "mod's local Geode save data. Up to 20 profiles.");
}

// autoBypass: pasting an API key or model ID often contains characters GD's
// own text inputs would reject — turn both bypass settings on automatically
// so nothing downstream mangles them.
void settingText(const char* label, const std::string& id,
                 const char* hint = "", bool secret = false,
                 const char* tip = nullptr, bool autoBypass = false) {
    auto& tb = textBufs()[id];
    tb.lastFrame = ImGui::GetFrameCount();
    if (!tb.editing) {
        std::string cur = editoraiGetStr(id.c_str());
        snprintf(tb.buf.data(), tb.buf.size(), "%s", cur.c_str());
    }
    ImGui::SetNextItemWidth(std::min(280.f, ImGui::GetContentRegionAvail().x));
    ImGui::InputTextWithHint(fmt::format("{}##{}", label, id).c_str(), hint,
        tb.buf.data(), tb.buf.size(), TEXT_SELECTION_FLAGS |
        (secret ? ImGuiInputTextFlags_Password : ImGuiInputTextFlags_None),
        textSelectionCallback);
    tb.editing = ImGui::IsItemActive();
    tipIfHovered(tip);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        editoraiSetStr(id.c_str(), tb.buf.data());
        if (autoBypass && tb.buf[0]) {
            editoraiSetBool("bypass-char-filter", true);
            editoraiSetBool("bypass-char-limit", true);
        }
    }
}

void settingCombo(const char* label, const char* id,
                  const std::vector<const char*>& options,
                  const char* tip = nullptr) {
    std::string cur = editoraiGetStr(id);
    const char* preview = cur.empty() ? "(none)" : cur.c_str();
    ImGui::SetNextItemWidth(std::min(210.f, ImGui::GetContentRegionAvail().x));
    if (ImGui::BeginCombo(fmt::format("{}##{}", label, id).c_str(), preview)) {
        for (auto* opt : options) {
            bool sel = cur == opt;
            if (ImGui::Selectable(*opt ? opt : "(none)", sel))
                editoraiSetStr(id, opt);
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    tipIfHovered(tip);
}

// ── Quality presets ───────────────────────────────────────────────────────────
// One-click profiles that set the refinement / vision / self-check / two-pass
// options together so a new user never has to understand each knob. Picking a
// profile writes the underlying settings immediately; the individual toggles
// below stay fully adjustable afterward.
void applyQualityProfile(const std::string& name) {
    editoraiApplyQualityProfile(name);
}

bool qualityProfileMatches(const std::string& name) {
    return editoraiQualityProfileMatches(name);
}

// Combo + tip for the quality preset row.
void qualityProfileWidget() {
    static const std::vector<const char*> PROFILES = {"premium", "balanced", "fast"};
    std::string cur = editoraiGetStr("quality-profile");
    if (cur != "fast" && cur != "premium") cur = "balanced";
    if (!qualityProfileMatches(cur)) cur = "custom";
    const char* preview =
        cur == "fast"    ? "fast (cheaper)" :
        cur == "premium" ? "premium (best, default)" :
        cur == "custom"  ? "custom" : "balanced";
    ImGui::SetNextItemWidth(std::min(210.f, ImGui::GetContentRegionAvail().x));
    if (ImGui::BeginCombo("quality preset##qprofile", preview)) {
        for (auto* p : PROFILES) {
            bool sel = cur == p;
            const char* lbl =
                std::strcmp(p, "fast") == 0 ? "fast (cheaper)" :
                std::strcmp(p, "premium") == 0 ? "premium (best, default)" :
                "balanced";
            if (ImGui::Selectable(lbl, sel)) applyQualityProfile(p);
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    tipIfHovered("Premium does the most work. Choose a lighter preset only "
                 "when speed or cost matters more.");
}

// Getting-started hint: the ONE action still needed for the current provider,
// so a new user never has to read the whole settings page. Returns
// (message, ready) — ready=false renders it in the warning color.
std::pair<std::string, bool> setupHintFor(const std::string& p) {
    auto hasKey = [&](const char* keyId) {
        return !editoraiGetStr(keyId).empty();
    };
    if (p == "manual")
        return {"Manual: copy prompt, paste reply.", true};
    if (p == "ollama") {
        if (editoraiGetBool("use-platinum"))
            return {"Platinum selected. Pick a model and test it.", true};
        std::string det = editoraiDetectedBackends();
        if (det.find("ollama") != std::string::npos)
            return {"Ollama found. Pick a model and test it.", true};
        return {"No local Ollama found. Install it, run `ollama pull <model>`, "
                "or switch on Platinum above.", false};
    }
    if (p == "lm-studio" || p == "llama-cpp") {
        std::string det = editoraiDetectedBackends();
        if (det.find(p) != std::string::npos)
            return {p == "lm-studio" ? "LM Studio detected - set the model and "
                                       "press Test connection."
                                     : "llama.cpp detected - set the model and "
                                       "press Test connection.", true};
        return {p == "lm-studio" ? "LM Studio not detected - start its server "
                                   "(default port 1234), then Test connection."
                                 : "llama.cpp not detected - start its server "
                                   "(default port 8080), then Test connection.", false};
    }
    if (p == "custom") {
        bool haveUrl = !editoraiGetStr("custom-provider-url").empty();
        bool haveModel = !editoraiGetStr("custom-provider-model").empty();
        if (haveUrl && haveModel)
            return {"Endpoint ready. Test it.", true};
        return {"Enter an endpoint and model. Key optional.", false};
    }
    // Hosted providers — key check mirrors the *-api-key setting names.
    std::string keyId = p + "-api-key";
    if (hasKey(keyId.c_str()))
        return {"Key set. Test it.", true};
    return {"Paste your " + p + " API key below (or use 'Sign in with browser' "
            "where available).", false};
}


// Call IMMEDIATELY after an InputText holding a level ID: shows the user's
// saved (online) levels in a dropdown under the box. Typing an ID or a name
// narrows the list live; clicking an entry writes its ID into the buffer.
// Returns true the frame a level is picked.
bool savedLevelSuggest(char* buf, size_t bufSize) {
    // Never while the panel is fading out — this is a separate top-level
    // window, so the main panel's NoMouseInputs wouldn't cover it.
    if (!g_st.panelOpen) return false;
    static std::vector<SavedLevelInfo> s_cache;
    static double s_cacheAt = -1e9;
    static ImGuiID s_owner = 0;
    ImGuiID itemId = ImGui::GetItemID();
    bool active = ImGui::IsItemActive();
    if (ImGui::IsItemActivated()) {
        s_owner = itemId;
        if (ImGui::GetTime() - s_cacheAt > 5.0) {
            s_cache = editoraiListSavedLevels();
            s_cacheAt = ImGui::GetTime();
        }
    }
    if (s_owner != itemId) return false;

    std::string q = buf;
    for (auto& ch : q) ch = (char)std::tolower((unsigned char)ch);
    std::vector<const SavedLevelInfo*> matches;
    for (auto& l : s_cache) {
        if (!q.empty()) {
            std::string name = l.name;
            for (auto& ch : name) ch = (char)std::tolower((unsigned char)ch);
            if (name.find(q) == std::string::npos &&
                std::to_string(l.levelId).rfind(q, 0) != 0)
                continue;
        }
        matches.push_back(&l);
        if (matches.size() >= 8) break;
    }
    if (matches.empty()) {
        if (!active) s_owner = 0;
        return false;
    }

    ImVec2 pos = ImGui::GetItemRectMin();
    pos.y += ImGui::GetItemRectSize().y + 2.f;
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(
        ImVec2(std::max(ImGui::GetItemRectSize().x, 260.f), 0.f));
    bool picked = false;
    bool winHovered = false;
    if (ImGui::Begin("##lvlsuggest", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoMove)) {
        ImGui::TextColored(COL_DIM, "your saved levels:");
        for (auto* l : matches) {
            ImGui::PushID(l->levelId);
            if (ImGui::Selectable(
                    fmt::format("{}  ({})", l->name, l->levelId).c_str())) {
                snprintf(buf, bufSize, "%d", l->levelId);
                picked = true;
                s_owner = 0;
            }
            ImGui::PopID();
        }
        winHovered = ImGui::IsWindowHovered(
            ImGuiHoveredFlags_AllowWhenBlockedByActiveItem |
            ImGuiHoveredFlags_ChildWindows);
    }
    ImGui::End();
    if (!active && !winHovered && !picked) s_owner = 0;
    return picked;
}

// ── Markdown rendering ───────────────────────────────────────────────────────
// ImGui has no markdown renderer, so this is a small purpose-built one for
// exactly the subset LLMs emit: ATX headings, bullet/numbered lists, fenced
// code blocks, blockquotes, horizontal rules, and inline `code`/**bold**/
// *italic*. It is written to be safe on PARTIAL input (a stream can cut off
// mid-token) — every unterminated construct simply renders as plain text.
//
// Wrapping is done by hand instead of via TextWrapped because a single logical
// line mixes styles (bold spans etc.), and ImGui's wrapping applies per call.
namespace md {

// One styled run of text produced by the inline parser.
struct Span {
    std::string text;
    bool bold   = false;
    bool italic = false;
    bool code   = false;
};

// Split a line into styled spans. Unterminated markers are emitted literally,
// which is what makes this safe mid-stream.
std::vector<Span> inlineSpans(std::string_view line) {
    std::vector<Span> out;
    Span cur;
    bool bold = false, italic = false, code = false;
    auto flush = [&] {
        if (!cur.text.empty()) { out.push_back(cur); cur.text.clear(); }
    };
    auto restyle = [&] { cur.bold = bold; cur.italic = italic; cur.code = code; };
    restyle();
    size_t i = 0;
    while (i < line.size()) {
        // Inline code wins over emphasis (markdown rule) — inside a code span
        // asterisks are literal.
        if (line[i] == '`') {
            // Only open a code span if there is a closing backtick on this line.
            if (!code && line.find('`', i + 1) == std::string_view::npos) {
                cur.text += '`'; ++i; continue;
            }
            flush(); code = !code; restyle(); ++i; continue;
        }
        if (!code && line.compare(i, 2, "**") == 0) {
            if (!bold && line.find("**", i + 2) == std::string_view::npos) {
                cur.text += "**"; i += 2; continue;
            }
            flush(); bold = !bold; restyle(); i += 2; continue;
        }
        if (!code && (line[i] == '*' || line[i] == '_')) {
            char m = line[i];
            // Not emphasis when it's part of a word (snake_case identifiers).
            bool wordInner = i > 0 && (std::isalnum((unsigned char)line[i - 1]) ||
                                       line[i - 1] == '_');
            if (m == '_' && wordInner) { cur.text += m; ++i; continue; }
            if (!italic && line.find(m, i + 1) == std::string_view::npos) {
                cur.text += m; ++i; continue;
            }
            flush(); italic = !italic; restyle(); ++i; continue;
        }
        cur.text += line[i];
        ++i;
    }
    flush();
    return out;
}

// Draw one span run with manual word wrapping inside `wrapW`.
// `x0` is the left edge; the caller has already indented.
void drawSpans(const std::vector<Span>& spans, float wrapW,
               const ImVec4& baseCol)
{
    const ImVec4 codeCol {0.85f, 0.92f, 1.00f, 1.f};
    float startX = ImGui::GetCursorPosX();
    float lineLeft = wrapW;
    bool  atLineStart = true;

    auto newline = [&] {
        // NOTE: no ImGui::NewLine() here. After any Text* call ImGui has
        // already advanced the cursor to the next line (SameLine is what keeps
        // items together), so calling NewLine would insert a BLANK line and
        // double-space every wrapped paragraph. All we need is to restore the
        // left edge — Text resets CursorPos.x to the indent, which is not
        // necessarily our hanging-indent start.
        ImGui::SetCursorPosX(startX);
        lineLeft = wrapW;
        atLineStart = true;
    };

    for (auto& sp : spans) {
        // Split into words so wrapping can happen between them.
        size_t p = 0;
        while (p < sp.text.size()) {
            size_t sp1 = sp.text.find(' ', p);
            std::string word = sp.text.substr(
                p, sp1 == std::string::npos ? std::string::npos : sp1 - p);
            bool trailingSpace = sp1 != std::string::npos;
            p = (sp1 == std::string::npos) ? sp.text.size() : sp1 + 1;
            if (word.empty()) {
                if (trailingSpace && !atLineStart) {
                    float w = ImGui::CalcTextSize(" ").x;
                    if (lineLeft - w <= 0.f) { newline(); }
                    else {
                        ImGui::SameLine(0.f, 0.f);
                        ImGui::TextUnformatted(" ");
                        lineLeft -= w;
                    }
                }
                continue;
            }
            std::string draw = word + (trailingSpace ? " " : "");
            float w = ImGui::CalcTextSize(draw.c_str()).x;
            if (!atLineStart && w > lineLeft) newline();
            if (!atLineStart) ImGui::SameLine(0.f, 0.f);
            // Long unbreakable token (a URL or a base64 blob): hard-slice it
            // so it can never push the layout past the panel edge.
            if (w > wrapW && wrapW > 8.f) {
                std::string chunk;
                for (char ch : draw) {
                    chunk += ch;
                    if (ImGui::CalcTextSize(chunk.c_str()).x >= wrapW - 4.f) {
                        if (sp.code) {
                            ImGui::PushStyleColor(ImGuiCol_Text, codeCol);
                            ImGui::TextUnformatted(chunk.c_str());
                            ImGui::PopStyleColor();
                        } else {
                            ImGui::TextColored(baseCol, "%s", chunk.c_str());
                        }
                        ImGui::SetCursorPosX(startX);
                        chunk.clear();
                    }
                }
                if (!chunk.empty()) {
                    if (sp.code) {
                        ImGui::PushStyleColor(ImGuiCol_Text, codeCol);
                        ImGui::TextUnformatted(chunk.c_str());
                        ImGui::PopStyleColor();
                    } else {
                        ImGui::TextColored(baseCol, "%s", chunk.c_str());
                    }
                    lineLeft = wrapW - ImGui::CalcTextSize(chunk.c_str()).x;
                    atLineStart = false;
                } else {
                    lineLeft = wrapW;
                    atLineStart = true;
                }
                continue;
            }
            // Bold has no separate font here (one atlas), so it renders as a
            // brighter tint; italic dims slightly. Cheap, but readable.
            ImVec4 col = baseCol;
            if (sp.code) col = codeCol;
            else if (sp.bold) col = ImVec4(std::min(baseCol.x * 1.25f, 1.f),
                                           std::min(baseCol.y * 1.25f, 1.f),
                                           std::min(baseCol.z * 1.25f, 1.f), 1.f);
            else if (sp.italic) col = ImVec4(baseCol.x * 0.85f, baseCol.y * 0.85f,
                                             baseCol.z * 0.92f, 1.f);
            if (sp.code) {
                // Subtle plate behind inline code so it reads as code.
                ImVec2 pos = ImGui::GetCursorScreenPos();
                ImVec2 sz  = ImGui::CalcTextSize(draw.c_str());
                ImGui::GetWindowDrawList()->AddRectFilled(
                    ImVec2(pos.x - 1.f, pos.y),
                    ImVec2(pos.x + sz.x + 1.f, pos.y + sz.y),
                    ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 0.09f)), 2.f);
            }
            ImGui::TextColored(col, "%s", draw.c_str());
            lineLeft -= w;
            atLineStart = false;
            if (lineLeft <= 0.f) newline();
        }
    }
    // Nothing to close out: the final Text call already ended the line.
}

// Render a whole markdown document (or a partial one, mid-stream).
void render(std::string_view text, const ImVec4& baseCol, float wrapW) {
    if (wrapW < 40.f) wrapW = 40.f;
    bool inFence = false;
    std::string fenceLang;
    std::string codeAcc;
    float baseX = ImGui::GetCursorPosX();
    int fenceIdx = 0;   // distinct child IDs when a message has several blocks

    auto flushFence = [&] {
        if (codeAcc.empty() && fenceLang.empty()) return;
        // Code block: monospace-ish plate. One child so it scrolls its own
        // horizontal overflow instead of stretching the transcript.
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1.f, 1.f, 1.f, 0.05f));
        int lines = 1;
        for (char c : codeAcc) if (c == '\n') ++lines;
        float h = std::min((float)lines, 18.f) * ImGui::GetTextLineHeight()
                + ImGui::GetStyle().WindowPadding.y * 2.f;
        // EndChild is called unconditionally — required since ImGui 1.90 even
        // when BeginChild returns false (culled/collapsed).
        ImGui::BeginChild(ImGui::GetID(&codeAcc) + (ImGuiID)(++fenceIdx),
                          ImVec2(wrapW, h), ImGuiChildFlags_None,
                          ImGuiWindowFlags_HorizontalScrollbar);
        if (!fenceLang.empty())
            ImGui::TextColored(COL_DIM, "%s", fenceLang.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.82f, 0.94f, 0.82f, 1.f));
        ImGui::TextUnformatted(codeAcc.c_str());
        ImGui::PopStyleColor();
        ImGui::EndChild();
        ImGui::PopStyleColor();
        codeAcc.clear();
        fenceLang.clear();
    };

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t eol = text.find('\n', pos);
        std::string_view line = text.substr(
            pos, eol == std::string_view::npos ? std::string_view::npos : eol - pos);
        bool last = (eol == std::string_view::npos);
        pos = last ? text.size() + 1 : eol + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        // Fence toggling.
        std::string_view trimmed = line;
        while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t'))
            trimmed.remove_prefix(1);
        if (trimmed.rfind("```", 0) == 0 || trimmed.rfind("~~~", 0) == 0) {
            if (inFence) { flushFence(); inFence = false; }
            else {
                inFence = true;
                fenceLang = std::string(trimmed.substr(3));
            }
            continue;
        }
        if (inFence) {
            codeAcc.append(line);
            codeAcc += '\n';
            if (last) flushFence();   // unterminated fence mid-stream
            continue;
        }

        if (trimmed.empty()) { ImGui::Spacing(); continue; }

        // Horizontal rule.
        if (trimmed.size() >= 3 &&
            (trimmed.find_first_not_of('-') == std::string_view::npos ||
             trimmed.find_first_not_of('*') == std::string_view::npos ||
             trimmed.find_first_not_of('_') == std::string_view::npos)) {
            ImGui::Separator();
            continue;
        }

        // Headings: bigger visual weight via the accent color + spacing.
        int hashes = 0;
        while (hashes < (int)trimmed.size() && trimmed[hashes] == '#') ++hashes;
        if (hashes > 0 && hashes <= 6 && hashes < (int)trimmed.size() &&
            trimmed[hashes] == ' ') {
            std::string_view body = trimmed.substr(hashes + 1);
            ImGui::Spacing();
            ImGui::SetCursorPosX(baseX);
            auto spans = inlineSpans(body);
            for (auto& s : spans) s.bold = true;
            drawSpans(spans, wrapW, COL_ACCENT);
            if (hashes <= 2) {
                // Underline for h1/h2 so structure reads at a glance.
                ImVec2 p = ImGui::GetCursorScreenPos();
                ImGui::GetWindowDrawList()->AddLine(
                    ImVec2(p.x, p.y - 2.f), ImVec2(p.x + wrapW, p.y - 2.f),
                    ImGui::GetColorU32(ImVec4(COL_ACCENT.x, COL_ACCENT.y,
                                              COL_ACCENT.z, 0.35f)));
                ImGui::Spacing();
            }
            continue;
        }

        // Blockquote.
        if (trimmed.front() == '>') {
            std::string_view body = trimmed.substr(1);
            while (!body.empty() && body.front() == ' ') body.remove_prefix(1);
            ImVec2 top = ImGui::GetCursorScreenPos();
            ImGui::Indent(10.f);
            ImGui::SetCursorPosX(baseX + 10.f);
            drawSpans(inlineSpans(body), wrapW - 10.f, COL_DIM);
            ImGui::Unindent(10.f);
            float bot = ImGui::GetCursorScreenPos().y;
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2(top.x, top.y), ImVec2(top.x + 2.f, bot),
                ImGui::GetColorU32(COL_DIM), 1.f);
            continue;
        }

        // Bulleted / numbered list item.
        bool bullet = (trimmed.size() >= 2 &&
                       (trimmed[0] == '-' || trimmed[0] == '*' || trimmed[0] == '+') &&
                       trimmed[1] == ' ');
        size_t numLen = 0;
        while (numLen < trimmed.size() && std::isdigit((unsigned char)trimmed[numLen]))
            ++numLen;
        bool numbered = numLen > 0 && numLen + 1 < trimmed.size() &&
                        (trimmed[numLen] == '.' || trimmed[numLen] == ')') &&
                        trimmed[numLen + 1] == ' ';
        if (bullet || numbered) {
            std::string marker = bullet
                ? std::string("\u2022 ")
                : std::string(trimmed.substr(0, numLen + 1)) + " ";
            std::string_view body = trimmed.substr(bullet ? 2 : numLen + 2);
            ImGui::SetCursorPosX(baseX);
            ImGui::TextColored(COL_DIM, "%s", marker.c_str());
            ImGui::SameLine(0.f, 0.f);
            float markerW = ImGui::CalcTextSize(marker.c_str()).x;
            drawSpans(inlineSpans(body), std::max(wrapW - markerW, 40.f), baseCol);
            continue;
        }

        ImGui::SetCursorPosX(baseX);
        drawSpans(inlineSpans(trimmed), wrapW, baseCol);
    }
    if (inFence) flushFence();
}

} // namespace md

// (No example-level-IDs editor anymore: pinning reference level IDs by hand is
// gone. The AI finds references itself with the search_levels tool — ask for a
// style in words, e.g. "like Nine Circles", and it searches GD by title.)
bool isAllDigits(const char* s) {
    if (!*s) return false;
    for (; *s; ++s)
        if (*s < '0' || *s > '9') return false;
    return true;
}

// Model picker: a combo of presets PLUS a "custom..." entry. Picking a preset
// writes it immediately; picking "custom..." (or already holding a value that
// isn't a preset) reveals a text field so ANY model id can be typed. Gives
// every provider both quick presets and free custom entry.
void settingModelCombo(const char* id,
                       const std::vector<const char*>& presets,
                       const char* tip) {
    std::string cur = editoraiGetStr(id);
    bool curIsPreset = false;
    for (auto* opt : presets) if (cur == opt) { curIsPreset = true; break; }
    // "custom" sticky state: on once the value leaves the preset set, until a
    // preset is picked again. Per-setting so switching provider resets it.
    static std::unordered_map<std::string, bool> customMode;
    bool& custom = customMode[id];
    if (!cur.empty() && !curIsPreset) custom = true;

    const char* preview = custom ? "custom..."
                        : (cur.empty() ? "(none)" : cur.c_str());
    ImGui::SetNextItemWidth(210.f);
    if (ImGui::BeginCombo(fmt::format("model##{}", id).c_str(), preview)) {
        for (auto* opt : presets) {
            bool sel = !custom && cur == opt;
            if (ImGui::Selectable(opt, sel)) { editoraiSetStr(id, opt); custom = false; }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::Separator();
        if (ImGui::Selectable("custom...", custom)) custom = true;
        ImGui::EndCombo();
    }
    tipIfHovered(tip);
    if (custom)
        settingText("custom id", id, "type any model id", false,
                    "Any model id this provider accepts.", true);
}

// Ollama/Platinum model selector. A dropdown of the models the server
// actually has (fetched live) instead of a text box — with a loading state,
// an explicit "none available" message, and a Refresh button. Auto-fetches
// the first time it's shown. A custom-tag text field stays available for
// anyone pointing at a model the list doesn't surface.
void ollamaModelSelector() {
    static bool s_autoFetched = false;
    if (!s_autoFetched) { s_autoFetched = true; editoraiRefreshOllamaModels(); }

    bool platinum = editoraiGetBool("use-platinum");
    std::vector<std::string> models;
    int state = editoraiGetOllamaModels(models);   // 0 none,1 loading,2 empty,3 have,4 error
    std::string cur = editoraiGetStr("ollama-model");

    const char* preview = cur.empty() ? "(pick a model)" : cur.c_str();
    ImGui::SetNextItemWidth(210.f);
    if (ImGui::BeginCombo("model##ollama-model", preview)) {
        if (state == 3) {
            for (auto& m : models) {
                bool sel = (cur == m);
                if (ImGui::Selectable(m.c_str(), sel)) editoraiSetStr("ollama-model", m);
                if (sel) ImGui::SetItemDefaultFocus();
            }
        } else {
            ImGui::TextDisabled("%s",
                state == 1 ? "loading..." :
                state == 2 ? (platinum ? "no Platinum models available"
                                       : "no local models installed") :
                state == 4 ? "couldn't reach the server" :
                             "tap Refresh to load");
        }
        ImGui::EndCombo();
    }
    tipIfHovered("Which model to run. The list is fetched live from the "
                 "server - pick one, or type a custom tag below.");

    ImGui::SameLine();
    if (ImGui::SmallButton(state == 1 ? "..." : "Refresh"))
        editoraiRefreshOllamaModels();
    tipIfHovered("Re-fetch the model list from the server.");

    // Explicit empty/error line under the combo so it's visible without
    // opening the dropdown.
    if (state == 2)
        ImGui::TextColored(COL_WARN, platinum
            ? "No Platinum models available - the server may be down or idle."
            : "No local models - run `ollama pull <model>` first.");
    else if (state == 4)
        ImGui::TextColored(COL_ERR, "Couldn't reach the server. Check it's "
            "running, then Refresh.");

    // Custom tag escape hatch (auto-bypass on, like other model fields).
    settingText("custom tag", "ollama-model", "or type a model tag",
                false, "Use any tag the server has, even if it's not in the "
                "list above.", true);
}

// Model field per provider: preset combo + custom entry for hosted providers,
// free text for local/BYOPAK. Free-text model edits auto-enable char bypasses.
void providerModelWidget(const std::string& p) {
    const char* tip = "Which model this provider runs. Bigger = better "
                      "levels, slower and pricier. Pick 'custom...' to type "
                      "any model id.";
    if (p == "gemini")
        settingModelCombo("gemini-model",
            {"gemini-3.8-flash", "gemini-4-argon", "gemini-3.5-flash-lite", "gemini-3.1-pro-preview"}, tip);
    else if (p == "claude")
        settingModelCombo("claude-model",
            {"claude-sonnet-5-5", "claude-opus-5-5", "claude-haiku-5-5"}, tip);
    else if (p == "openai")
        settingModelCombo("openai-model",
            {"gpt-6.1-sol", "gpt-6-luna", "gpt-6.1-terra", "gpt-6-astra"}, tip);
    else if (p == "ministral")
        settingModelCombo("ministral-model",
            {"ministral-3b-2512", "ministral-8b-2512", "mistral-small-latest",
             "ministral-14b-2512", "mistral-large-latest"}, tip);
    else if (p == "deepseek")
        settingModelCombo("deepseek-model",
            {"deepseek-flash", "deepseek-v4-pro"}, tip);
    else if (p == "groq")
        settingModelCombo("groq-model",
            {"llama-3.3-70b-versatile", "llama-3.1-8b-instant",
             "openai/gpt-oss-120b", "openai/gpt-oss-20b"}, tip);
    else if (p == "huggingface")
        settingModelCombo("huggingface-model",
            {"Qwen/Qwen3.8-27B", "Qwen/Qwen3.5-9B"}, tip);
    else if (p == "openrouter")
        settingModelCombo("openrouter-model",
            {"google/gemini-3.8-flash", "anthropic/claude-sonnet-5.5",
             "openai/gpt-6.1-sol", "deepseek/deepseek-v4.1-flash"}, tip);
    else if (p == "ollama")
        ollamaModelSelector();
    else if (p == "lm-studio")
        settingText("model", "lm-studio-model", "default", false, tip, true);
    else if (p == "llama-cpp")
        settingText("model", "llama-cpp-model", "default", false, tip, true);
    else if (p == "manual") {}
    else
        settingText("model", "custom-provider-model", "model name", false, tip, true);
}

// ── Tab: Sessions ─────────────────────────────────────────────────────────────
// Width available for wrapped message bodies inside the transcript child.
float transcriptWrapW(float indent) {
    return std::max(ImGui::GetContentRegionAvail().x - indent - 6.f, 60.f);
}

// A "thinking" disclosure: the AI's reasoning, collapsed by default, rendered
// dim and in the same markdown as everything else. Used for both finished
// entries and the live stream.
//   forceOpen: nullptr = remember the user's click (finished entries).
//              non-null = drive the state every frame (the live block opens
//              while the model is only reasoning, then folds away once the
//              actual answer starts arriving).
void renderThinkingBlock(const char* label, const std::string& text,
                         const bool* forceOpen = nullptr)
{
    if (forceOpen) ImGui::SetNextItemOpen(*forceOpen);
    ImGui::PushStyleColor(ImGuiCol_Text, COL_DIM);
    bool open = ImGui::TreeNodeEx(label);
    ImGui::PopStyleColor();
    if (!open) return;
    md::render(text, COL_DIM, transcriptWrapW(ImGui::GetTreeNodeToLabelSpacing()));
    ImGui::TreePop();
}

void renderEntry(const GenSession::Entry& e, int idx) {
    using K = GenSession::Entry::Kind;
    ImGui::PushID(idx);
    switch (e.kind) {
        case K::User: case K::Assistant: case K::Review: {
            ImGui::Spacing();
            bool user = e.kind == K::User;
            ImGui::Indent(user ? 32.f * g_uiScale : 8.f * g_uiScale);
            ImGui::TextColored(COL_DIM, user ? "You" : e.kind==K::Review ? "Visual review · same model" : "EditorAI");
            if (!user) md::render(e.text, ImVec4(.93f,.93f,.94f,1.f), transcriptWrapW(10.f));
            else ImGui::TextWrapped("%s", e.text.c_str());
            ImGui::Unindent(user ? 32.f * g_uiScale : 8.f * g_uiScale);
            ImGui::Spacing();
            break;
        }
        case K::Thinking:
            renderThinkingBlock("thinking", e.text);
            break;
        case K::ToolCall:
            ImGui::TextColored(COL_TOOL, "> %s", e.text.substr(0, 90).c_str());
            if (ImGui::IsItemHovered() && e.text.size() > 90)
                ImGui::SetTooltip("%s", e.text.c_str());
            break;
        case K::ToolResult:
            if (ImGui::TreeNode(fmt::format("result ({} chars)", e.text.size()).c_str())) {
                ImGui::PushStyleColor(ImGuiCol_Text, COL_DIM);
                ImGui::TextWrapped("%s", e.text.c_str());
                ImGui::PopStyleColor();
                ImGui::TreePop();
            }
            break;
        case K::Status:
        {
            std::string brief = e.text;
            if (brief.size() > 140) {
                size_t cut = brief.find_first_of(".\n", 80);
                if (cut == std::string::npos || cut > 140) cut = 137;
                brief.resize(cut);
                brief += "...";
            }
            ImGui::PushStyleColor(ImGuiCol_Text, COL_DIM);
            ImGui::TextWrapped("- %s", brief.c_str());
            ImGui::PopStyleColor();
            if (brief != e.text && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", e.text.c_str());
            break;
        }
        case K::Error:
            ImGui::PushStyleColor(ImGuiCol_Text, COL_ERR);
            ImGui::TextWrapped("%s", e.text.c_str());
            ImGui::PopStyleColor();
            break;
    }
    ImGui::PopID();
}

void composerBody(float dt);   // the "+ new chat" pane (defined below)

void tabChat(float dt) {
    auto& sessions=genSessions();
    if(sessions.empty()) g_st.composing=true;
    if(g_st.pendingSelectAfter>=0) for(auto it=sessions.rbegin();it!=sessions.rend();++it) {
        if(*it && (*it)->id>g_st.pendingSelectAfter) {
            g_st.selectedSessionId=(*it)->id;g_st.pendingSelectAfter=-1;g_st.composing=false;
            memset(g_st.chatInput,0,sizeof(g_st.chatInput));break;
        }
    }
    if(g_historyOpen) {
        ImGui::BeginChild("history",ImVec2(std::min(210.f*g_uiScale,ImGui::GetContentRegionAvail().x*.28f),0));
        if(ImGui::Selectable("+  New chat",g_st.composing)) {g_st.composing=true;g_st.pendingSelectAfter=-1;memset(g_st.genPrompt,0,sizeof(g_st.genPrompt));editoraiSetSavedStr("ov-gen-prompt","");}
        ImGui::Spacing(); ImGui::Spacing();
        ImGui::TextColored(COL_DIM,"Conversations");
        ImGui::SameLine();
        if(ImGui::SmallButton("...##history")) ImGui::OpenPopup("History options");
        if(ImGui::BeginPopup("History options")) {
            ImGui::Checkbox("Show archived",&g_showArchived);
            if(ImGui::MenuItem("Archive finished chats")) {
                for(auto& item:sessions) if(item && (item->state==GenSession::State::Done || item->state==GenSession::State::Failed)) {
                    item->archived=true;item->enginePtr=nullptr;item->engineRef=nullptr;
                }
                editoraiMarkSessionsDirty();
            }
            ImGui::EndPopup();
        }
        ImGui::Spacing();
        for(auto it=sessions.rbegin();it!=sessions.rend();++it) {
            auto const& session=*it;if(!session || (session->archived && !g_showArchived)) continue;
            ImGui::PushID(session->id);
            std::string title=session->title.empty()?"Untitled":session->title;
            auto full=title;float width=std::max(30.f,ImGui::GetContentRegionAvail().x-18.f);
            while(title.size()>3 && ImGui::CalcTextSize((title+"...").c_str()).x>width)
                GenSession::utf8Trim(title,title.size()-1);
            if(title!=full) title+="...";
            if(ImGui::Selectable(title.c_str(),!g_st.composing && g_st.selectedSessionId==session->id)) {
                if(g_st.selectedSessionId!=session->id) memset(g_st.chatInput,0,sizeof(g_st.chatInput));
                g_st.selectedSessionId=session->id;g_st.composing=false;g_st.pendingSelectAfter=-1;
            }
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s",full.c_str(),session->stateName());
            ImGui::PopID();
        }
        ImGui::EndChild();ImGui::SameLine();
    }
    ImGui::BeginChild("conversation",ImVec2(0,0));
    // A bounded reading column leaves the whitespace that makes chat readable.
    float available=ImGui::GetContentRegionAvail().x;
    float inset=std::max(0.f,(available-760.f*g_uiScale)*.5f);
    if(inset>0) ImGui::SetCursorPosX(ImGui::GetCursorPosX()+inset);
    ImGui::BeginChild("reading-column",ImVec2(std::max(1.f,available-2*inset),0));
    if(g_st.composing) composerBody(dt);
    else {
        std::shared_ptr<GenSession> sel;
        for(auto const& session:sessions) if(session && session->id==g_st.selectedSessionId) sel=session;
        if(!sel && g_st.pendingSelectAfter<0) for(auto it=sessions.rbegin();it!=sessions.rend();++it) if(*it) {
            sel=*it;g_st.selectedSessionId=sel->id;memset(g_st.chatInput,0,sizeof(g_st.chatInput));break;
        }
        if(sel) {
            if(ImGui::SmallButton("Level ...")) ImGui::OpenPopup("Level actions");
            ImGui::SameLine();ImGui::TextColored(COL_DIM,"%s",sel->stateName());
            if(ImGui::BeginPopup("Level actions")) {
                ImGui::TextDisabled("Revision %lld / %zu objects",(long long)sel->draftRevision,sel->draftObjects.size());
                std::string result;
                if(editoraiCanResumeBuild(sel) && ImGui::MenuItem("Resume build")) {editoraiResumeBuild(sel,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(ImGui::MenuItem("Play draft")) {editoraiPlayDraft(sel,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(ImGui::MenuItem("Save draft")) {editoraiExportDraft(sel,false,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(ImGui::MenuItem("Save play trace")) {editoraiExportDraft(sel,true,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(ImGui::MenuItem("Save draft views")) {editoraiExportViews(sel,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(ImGui::MenuItem("Export conversation")) {editoraiExportSession(sel,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(!sel->originalLevelString.empty() && ImGui::MenuItem("Recover original as new level")) {editoraiRecoverOriginal(sel,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(ImGui::MenuItem("Use prompt in new chat")) {snprintf(g_st.genPrompt,sizeof(g_st.genPrompt),"%s",sel->fbPrompt.c_str());editoraiSetSavedStr("ov-gen-prompt",g_st.genPrompt);g_st.composing=true;}
                if(sel->needsRating && ImGui::BeginMenu("Rate generation")) {
                    for(int r=1;r<=10;++r) if(ImGui::MenuItem(fmt::format("{} / 10",r).c_str())) editoraiRateSession(sel,r);
                    if(ImGui::MenuItem("Skip")) {sel->needsRating=false;editoraiMarkSessionsDirty();}
                    ImGui::EndMenu();
                }
                if(!result.empty()) {g_actionNotice=result;g_actionNoticeTtl=8.f;}
                ImGui::Separator();ImGui::Checkbox("Show activity details",&g_activityOpen);
                ImGui::EndPopup();
            }
            if(sel->state==GenSession::State::Staged) {
                std::string result;
                bool resumable=editoraiCanResumeBuild(sel);
                ImGui::TextColored(COL_DIM,"%s",resumable?"Build interrupted":"Draft ready to review");ImGui::SameLine();
                if(resumable) {if(ImGui::SmallButton("Resume build"))editoraiResumeBuild(sel,result);ImGui::SameLine();}
                if(ImGui::SmallButton("Keep")) {editoraiReviewDraft(sel,1,result);sel->push(GenSession::Entry::Kind::Status,result);}
                ImGui::SameLine();if(ImGui::SmallButton("Discard")) {editoraiReviewDraft(sel,2,result);sel->push(GenSession::Entry::Kind::Status,result);}
                if(!result.empty()) {g_actionNotice=result;g_actionNoticeTtl=8.f;}
            }
            if(sel->flowPhase=="cancelled") ImGui::TextColored(COL_WARN,"Build stopped - draft unfinished");
            if(g_actionNoticeTtl>0.f) {g_actionNoticeTtl-=dt;ImGui::TextWrapped("%s",g_actionNotice.c_str());}
        }
        float footer=ImGui::GetFrameHeightWithSpacing()+12.f*g_uiScale;
        ImGui::BeginChild("transcript",ImVec2(0,-footer));
        if(sel) {
            static int modeSession=-1;if(modeSession!=sel->id){modeSession=sel->id;g_st.chatMode=sel->conversationMode;}
            bool pinBottom=ImGui::GetScrollY()>=ImGui::GetScrollMaxY()-4.f;
            auto recovered=sel->recoveredDialogue();
            for(size_t i=0;i<recovered.size();++i) renderEntry(recovered[i],-1-int(i));
            auto visible=[](GenSession::Entry const& e){return g_activityOpen || GenSession::isDialogue(e.kind);};
            size_t start=editorai::history::visibleTail(sel->transcript,150,visible);
            for(size_t i=start;i<sel->transcript.size();++i) {
                auto kind=sel->transcript[i].kind;
                if(!g_activityOpen && !GenSession::isDialogue(kind)) continue;
                renderEntry(sel->transcript[i],int(i));
            }
            if(sel->state==GenSession::State::Running) ImGui::TextColored(COL_DIM,"%s",sel->liveStatus.empty()?"Working...":sel->liveStatus.c_str());
            if(pinBottom) ImGui::SetScrollHereY(1.f);
        } else ImGui::TextDisabled("Opening level...");
        ImGui::EndChild();
        if(ImGui::Button("+##message")) ImGui::OpenPopup("Message options");
        if(ImGui::BeginPopup("Message options")) {
            static const char* modes[]{"Edit the level","Plan without changes","Chat without changes"};
            for(int i=0;i<3;++i) if(ImGui::MenuItem(modes[i],nullptr,g_st.chatMode==i)) {g_st.chatMode=i;if(sel){sel->conversationMode=i;editoraiMarkSessionsDirty();}editoraiSetSavedInt("ov-chat-mode",i);}
            if(sel && sel->draftObjects.size()==0 && sel->state!=GenSession::State::Running && ImGui::MenuItem("Build this plan in a new level")) {
                int maxID=0;for(auto const& session:genSessions())if(session)maxID=std::max(maxID,session->id);
                std::string error;if(!editoraiBuildFromPlan(sel,error)){g_actionNotice=error;g_actionNoticeTtl=8.f;}
                else {g_st.pendingSelectAfter=maxID;g_st.selectedSessionId=-1;}
            }
            if(ImGui::MenuItem("Paste")) {auto value=utils::clipboard::read();GenSession::utf8Trim(value,sizeof(g_st.chatInput)-1);snprintf(g_st.chatInput,sizeof(g_st.chatInput),"%s",value.c_str());}
            ImGui::EndPopup();
        }
        ImGui::SameLine();ImGui::SetNextItemWidth(std::max(40.f,ImGui::GetContentRegionAvail().x-76.f*g_uiScale));
        bool enter=ImGui::InputTextWithHint("##chat",g_st.chatMode==0?"Ask EditorAI to change your level":g_st.chatMode==1?"Plan your level":"Message EditorAI",g_st.chatInput,sizeof(g_st.chatInput),ImGuiInputTextFlags_EnterReturnsTrue|TEXT_SELECTION_FLAGS,textSelectionCallback);
        ImGui::SameLine();
        if(sel && sel->state==GenSession::State::Running) {if(ImGui::Button("Stop",ImVec2(68.f*g_uiScale,0))) editoraiCancelSession(sel);}
        else {
            bool can=sel && g_st.chatInput[0];ImGui::BeginDisabled(!can);
            if((ImGui::Button("Send",ImVec2(68.f*g_uiScale,0))||enter)&&can) {editoraiSendFollowUp(sel,g_st.chatInput,g_st.chatMode);memset(g_st.chatInput,0,sizeof(g_st.chatInput));}
            ImGui::EndDisabled();
        }
    }
    ImGui::EndChild();ImGui::EndChild();
}

// ── New-chat composer (the right pane of the Chat tab) ──────────────────────
// Chat-first: the message box is the primary control and everything else is a
// compact strip under it. You type what you want and press Ctrl+Enter (or the
// send button); the knobs are there when you want them, not in your way.
void composerBody(float dt) {
    // A main-menu conversation has no current editor to target. Keep an
    // explicit saved-level selection, otherwise offer a usable new level.
    if(g_st.genTarget==-1&&!LevelEditorLayer::get())g_st.genTarget=-2;
    if (!g_st.levelsFresh) {
        g_st.levels = editoraiListLocalLevels();
        g_st.levelsFresh = true;
        if (g_st.genTarget >= (int)g_st.levels.size()) g_st.genTarget = -1;
    }

    bool manualProv = editoraiGetStr("ai-provider") == "manual";
    float top=std::max(18.f*g_uiScale,ImGui::GetContentRegionAvail().y*.28f);
    ImGui::Dummy(ImVec2(0,top));
    const char* greeting="What would you like to create?";
    ImGui::SetCursorPosX(std::max(0.f,(ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize(greeting).x)*.5f));
    ImGui::TextUnformatted(greeting);ImGui::Spacing();ImGui::Spacing();
    float inputH=100.f*g_uiScale;
    bool sendNow = ImGui::InputTextMultiline("##prompt",
        g_st.genPrompt, sizeof(g_st.genPrompt), ImVec2(-1.f, inputH),
        ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_EnterReturnsTrue | TEXT_SELECTION_FLAGS,
        textSelectionCallback) &&
        ImGui::GetIO().KeyCtrl;
    bool typing = ImGui::IsItemActive();
    if (g_st.genPrompt[0] == '\0' && !typing) {
        // Hint drawn inside the empty box (InputTextMultiline has no hint API).
        ImVec2 r = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(r.x + 6.f, r.y + 5.f), ImGui::GetColorU32(COL_DIM),
            "Describe the level you want - theme, gamemodes, pacing, a song, "
            "a level to imitate...");
    }
    tipIfHovered("Plain words work best. Mention a BPM ('140 bpm') to sync to "
                 "beats, or name a level ('like Nine Circles') and the AI will "
                 "look it up. Ctrl+Enter sends.");
    if (ImGui::IsItemDeactivatedAfterEdit())
        editoraiSetSavedStr("ov-gen-prompt", g_st.genPrompt);

    // ── One-line context strip: where it goes + the knobs, inline ───────────
    std::string preview =
        g_st.genTarget == -1 ? "current editor" :
        g_st.genTarget == -2 ? "new level"      :
        (g_st.genTarget < (int)g_st.levels.size()
            ? g_st.levels[g_st.genTarget].name
            : "?");
    if(ImGui::Button("+##creation")) ImGui::OpenPopup("Creation options");
    if(ImGui::BeginPopup("Creation options")) {
        ImGui::TextDisabled("Conversation mode");
        for(int i=0;i<3;++i)if(ImGui::Selectable(i==0?"Build a level":i==1?"Plan without changes":"Chat without changes",g_st.genMode==i))g_st.genMode=i;
        ImGui::Separator();
        ImGui::TextDisabled("Build into");
        if(ImGui::Selectable("Current editor",g_st.genTarget==-1)) g_st.genTarget=-1;
        if(ImGui::Selectable("New level",g_st.genTarget==-2)) g_st.genTarget=-2;
        if(ImGui::BeginMenu("Choose saved level")) {
            for(int i=0;i<int(g_st.levels.size());++i) {
                ImGui::PushID(i);if(ImGui::MenuItem(g_st.levels[i].name.c_str(),nullptr,g_st.genTarget==i)) g_st.genTarget=i;ImGui::PopID();
            }
            if(ImGui::MenuItem("Refresh")) g_st.levelsFresh=false;
            ImGui::EndMenu();
        }
        if(g_st.genTarget!=-2 && ImGui::Checkbox("Replace existing objects",&g_st.genReplace)) editoraiSetSavedInt("ov-gen-replace",g_st.genReplace?1:0);
        ImGui::Separator();
        ImGui::Indent(8.f);
        // Difficulty: presets or a free-typed custom word.
        {
            static const std::vector<const char*> PRESETS =
                {"easy", "medium", "hard", "extreme"};
            std::string cur = editoraiGetStr("difficulty");
            bool isPreset = std::find_if(PRESETS.begin(), PRESETS.end(),
                [&](const char* p) { return cur == p; }) != PRESETS.end();
            ImGui::SetNextItemWidth(150.f);
            if (ImGui::BeginCombo("difficulty##diffsel",
                    (!isPreset || g_st.diffCustom) ? "custom..." : cur.c_str())) {
                for (auto* p : PRESETS)
                    if (ImGui::Selectable(p, cur == p)) {
                        editoraiSetStr("difficulty", p);
                        g_st.diffCustom = false;
                    }
                if (ImGui::Selectable("custom...", g_st.diffCustom || !isPreset))
                    g_st.diffCustom = true;
                ImGui::EndCombo();
            }
            tipIfHovered("How hard the level should be. 'custom...' lets you "
                         "type anything - e.g. 'insane demon' or 'chill auto'.");
            if (g_st.diffCustom || !isPreset) {
                ImGui::SameLine();
                settingText("##customdiff", "difficulty", "your difficulty",
                            false, "Free-form difficulty the AI aims for.");
            }
        }
        // Style: presets, a reference level, or a free-typed custom word.
        {
            static const std::vector<const char*> PRESETS =
                {"modern", "retro", "flow", "memory"};
            std::string cur = editoraiGetStr("style");
            bool isPreset = std::find_if(PRESETS.begin(), PRESETS.end(),
                [&](const char* p) { return cur == p; }) != PRESETS.end();
            bool isLevelId = cur == "levelID";
            ImGui::SetNextItemWidth(150.f);
            const char* stylePreview =
                isLevelId ? "levelID"
                          : ((g_st.styleCustom || !isPreset) ? "custom..." : cur.c_str());
            if (ImGui::BeginCombo("style##stylesel", stylePreview)) {
                for (auto* p : PRESETS)
                    if (ImGui::Selectable(p, cur == p)) {
                        editoraiSetStr("style", p);
                        g_st.styleCustom = false;
                    }
                if (ImGui::Selectable("levelID", isLevelId)) {
                    editoraiSetStr("style", "levelID");
                    g_st.styleCustom = false;
                }
                if (ImGui::Selectable("custom...", g_st.styleCustom))
                    g_st.styleCustom = true;
                ImGui::EndCombo();
            }
            tipIfHovered("Visual/gameplay style. 'levelID' copies the look of one "
                         "of your saved levels; 'custom...' takes any words. Or "
                         "just name a level in the prompt - the AI can search "
                         "for it itself.");
            if (isLevelId && !g_st.styleCustom) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(170.f);
                ImGui::InputTextWithHint("##stylelvl", "ID or saved-level name",
                    g_st.styleLevelId, sizeof(g_st.styleLevelId),
                    TEXT_SELECTION_FLAGS, textSelectionCallback);
                bool edited  = ImGui::IsItemDeactivatedAfterEdit();
                // Capture BEFORE the suggest window's Begin/End clobbers
                // LastItemData — else this tooltip can never fire.
                bool hovered = ImGui::IsItemHovered();
                if (savedLevelSuggest(g_st.styleLevelId, sizeof(g_st.styleLevelId))
                    || edited)
                    editoraiSetSavedStr("ov-style-id", g_st.styleLevelId);
                if (hovered)
                    ImGui::SetTooltip("Type to filter your saved levels, or pick "
                                      "from the dropdown. The AI downloads it "
                                      "and matches its style.");
            } else if (g_st.styleCustom || (!isPreset && !isLevelId)) {
                ImGui::SameLine();
                settingText("##customstyle", "style", "your style", false,
                            "Free-form style words the AI aims for.");
            } else if (g_st.styleLevelId[0] && !isLevelId) {
                // Style switched away — clear the reference so it can't silently
                // resurface on a later levelID generation.
                memset(g_st.styleLevelId, 0, sizeof(g_st.styleLevelId));
                editoraiSetSavedStr("ov-style-id", "");
            }
        }
        settingCombo("length", "length", {"short", "medium", "long", "xl", "xxl"},
            "Target level length. The mod enforces it - too-short drafts get "
            "extension rounds automatically.");
        {
            int v = (int)editoraiGetInt("target-object-count");
            ImGui::SetNextItemWidth(150.f);
            if (ImGui::InputInt("target objects##tgtobj", &v, 100, 1000))
                editoraiSetInt("target-object-count",
                               (int64_t)std::clamp(v, 0, 20000));
            tipIfHovered("Optional detail budget, not a quality score. The AI "
                         "reviews how to spend it on useful structure, lighting "
                         "and decoration. 0 = let the AI decide.");
        }
        ImGui::Unindent(8.f);
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if(ImGui::Button("Paste")) {auto value=utils::clipboard::read();GenSession::utf8Trim(value,sizeof(g_st.genPrompt)-1);snprintf(g_st.genPrompt,sizeof(g_st.genPrompt),"%s",value.c_str());editoraiSetSavedStr("ov-gen-prompt",g_st.genPrompt);}
    ImGui::SameLine();
    // ── Send row ────────────────────────────────────────────────────────────
    bool can = g_st.genPrompt[0] != '\0';
    ImGui::BeginDisabled(!can);
    // Send follows the user's accent color, not a hardcoded blue.
    ImGui::PushStyleColor(ImGuiCol_Button,
        ImVec4(COL_ACCENT.x * 0.55f, COL_ACCENT.y * 0.55f, COL_ACCENT.z * 0.55f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
        ImVec4(COL_ACCENT.x * 0.75f, COL_ACCENT.y * 0.75f, COL_ACCENT.z * 0.75f, 1.f));
    // Manual provider: "Send" becomes "Copy prompt for AI" (no network).
    const char* genLabel = manualProv ? "Copy prompt for AI" : "Send";
    bool clicked = ImGui::Button(genLabel, ImVec2((manualProv ? 180.f : 110.f) * g_uiScale, ImGui::GetFrameHeight()));
    if ((clicked || (sendNow && can)) && can) {
        std::string err;
        bool replace = g_st.genTarget == -2 ? true : g_st.genReplace;
        std::string expectName = g_st.genTarget >= 0 &&
            g_st.genTarget < (int)g_st.levels.size()
                ? g_st.levels[g_st.genTarget].name : std::string();
        std::string prompt = g_st.genPrompt;
        // style = "levelID": route the reference through the existing
        // "style: <id>" prompt directive (the engine pulls it back out and
        // injects the downloaded level's style brief). Skip when the user
        // already typed their own "style:" directive — no duplicates.
        if (g_st.styleLevelId[0] && isAllDigits(g_st.styleLevelId) &&
            editoraiGetStr("style") == "levelID" &&
            prompt.find("style:") == std::string::npos)
            prompt += fmt::format("\nstyle: {}", g_st.styleLevelId);
        if(manualProv && g_st.genMode>0) {g_st.genError="Plan and Chat need a connected provider.";g_st.genErrorTtl=6.f;}
        else if (manualProv) {
            // Copy the full prompt to the clipboard for the current editor; a
            // "Build from clipboard" button appears below once it's pending.
            if (editoraiManualCopy(prompt, replace, err)) g_st.genError.clear();
            else { g_st.genError = err; g_st.genErrorTtl = 6.f; }
        } else {
            // Snapshot the newest session id BEFORE starting: the "Current
            // editor" target creates its session SYNCHRONOUSLY inside
            // editoraiStartGeneration, so computing this afterward would equal
            // the new session's id and the "id > pendingSelectAfter" jump would
            // never match — leaving the chat pane stuck on the placeholder.
            int maxIdBefore = 0;
            for (auto& s : genSessions()) if (s) maxIdBefore = std::max(maxIdBefore, s->id);
            bool started=g_st.genMode>0?editoraiStartReadOnly(prompt,g_st.genMode,err):
                editoraiStartGeneration(g_st.genTarget,prompt,replace,err,expectName);
            if (started) {
                g_st.genError.clear();
                memset(g_st.genPrompt, 0, sizeof(g_st.genPrompt));
                editoraiSetSavedStr("ov-gen-prompt", "");
                // Select whatever session appears after the pre-call newest id —
                // works for both the synchronous current-editor path (already in
                // the list) and deferred targets (created when the editor opens).
                g_st.pendingSelectAfter = maxIdBefore;
                g_st.selectedSessionId  = -1;
                g_st.levelsFresh = false;          // a level was created/changed
                g_st.composing = false;            // jump to the live conversation
            } else {
                g_st.genError = err;
                g_st.genErrorTtl = 6.f;
            }
        }
    }
    ImGui::PopStyleColor(2);
    ImGui::EndDisabled();
    // Manual: once a prompt is copied, offer Build-from-clipboard.
    if (manualProv && editoraiManualPending()) {
        ImGui::SameLine();
        if (ImGui::Button("Build from clipboard", ImVec2(180.f * g_uiScale, ImGui::GetFrameHeight()))) {
            std::string err;
            if (editoraiManualBuild(err)) {
                g_st.pendingSelectAfter = 0;
                g_st.selectedSessionId  = -1;
                g_st.composing = false;            // jump to the conversation / preview
            } else { g_st.genError = err; g_st.genErrorTtl = 6.f; }
        }
        tipIfHovered("Reads your AI's reply from the clipboard and builds the level.");
    }
    tipIfHovered("Start building. You can close this panel - or even the "
                 "editor - while it runs. (Ctrl+Enter also sends.)");
    ImGui::SameLine();
    ImGui::TextColored(COL_DIM,"%s",g_st.genMode==1?"Plan only - no level changes":g_st.genMode==2?"Chat only - no level changes":preview.c_str());

    if (!g_st.genError.empty()) {
        if (g_st.genErrorTtl > 0.f) {
            g_st.genErrorTtl -= dt;
            ImGui::PushStyleColor(ImGuiCol_Text, COL_ERR);
            ImGui::TextWrapped("%s", g_st.genError.c_str());
            ImGui::PopStyleColor();
        } else {
            g_st.genError.clear();  // keep state self-consistent post-TTL
        }
    }
}

// ── Tab: Settings ─────────────────────────────────────────────────────────────
void tabSettings() {
    static const std::vector<const char*> PROVIDERS = {
        "gemini", "claude", "openai", "openrouter", "ministral",
        "huggingface", "deepseek", "groq", "ollama", "lm-studio", "llama-cpp",
        "custom", "manual"};


    static int category = 0;
    static const char* categories[] = {"Connection", "Creation", "Interface", "Advanced"};
    float categoryWidth = std::max(1.f, (ImGui::GetContentRegionAvail().x - 3.f * ImGui::GetStyle().ItemSpacing.x) / 4.f);
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::Selectable(categories[i], category == i, 0, ImVec2(categoryWidth, ImGui::GetFrameHeight()))) category = i;
    }
    ImGui::Separator();
    ImGui::BeginChild("settingsScroll", ImVec2(0, 0));

    if (category == 0 && ImGui::CollapsingHeader("Provider", ImGuiTreeNodeFlags_DefaultOpen)) {
        // Provider picker with local-backend auto-detect tags.
        {
            std::string detected = editoraiDetectedBackends();
            std::string curP = editoraiGetStr("ai-provider");
            const char* preview = curP.empty() ? "(none)" : curP.c_str();
            ImGui::SetNextItemWidth(210.f);
            if (ImGui::BeginCombo("provider##provider", preview)) {
                for (auto* opt : PROVIDERS) {
                    bool sel = curP == opt;
                    std::string label = opt;
                    if (detected.find(opt) != std::string::npos)
                        label += "  (detected)";
                    if (ImGui::Selectable(label.c_str(), sel))
                        editoraiSetStr("ai-provider", opt);
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            tipIfHovered("Which AI service generates levels. Ollama runs "
                         "locally (free); Platinum runs on community machines "
                         "(free); the rest need an account with that provider. "
                         "Local servers found on this machine are tagged "
                         "(detected).");
        }
        std::string p = editoraiGetStr("ai-provider");
        {
            // Getting-started nudge: the single action still needed for this
            // provider, so setup is one glance instead of a settings maze.
            auto [hint, ready] = setupHintFor(p);
            if (!hint.empty()) {
                ImGui::TextColored(ready ? COL_DIM : COL_WARN, "%s", hint.c_str());
                tipIfHovered("The one thing left to do before you can generate.");
                ImGui::Spacing();
            }
        }
        providerModelWidget(p);
        {
            // Test connection — a real authenticated probe of the current
            // provider (the same endpoints the AI generation calls).
            ImGui::SameLine();
            if (p!="manual" && ImGui::SmallButton("Test connection")) editoraiTestProvider();
            tipIfHovered("Sends a tiny authenticated request to this provider "
                         "to confirm the key/URL work before you generate.");
            std::string tstat = editoraiTestStatus();
            if (!tstat.empty()) {
                ImGui::SameLine();
                bool ok = tstat.rfind("✓", 0) == 0;
                ImGui::TextColored(ok ? COL_OK : COL_DIM, "%s", tstat.c_str());
            }
        }
        if (p == "ollama") {
            settingText("server URL", "ollama-url", "http://localhost:11434", false, "Use your computer server address on phones and tablets.", true);
            settingToggle("Use Platinum (community cloud)", "use-platinum",
                "Routes through the VLT GG-hosted volunteer network instead "
                "of localhost. Prompts run on donor machines - don't put "
                "personal info in them.");
            settingInt("timeout (s)", "ollama-timeout", 60, 1800,
                "How long to wait for the local/Platinum model before "
                "giving up. Big models on slow hardware need more.");
        } else if (p == "lm-studio") {
            settingText("server URL", "lm-studio-url", "http://localhost:1234",
                false, "Where your LM Studio server listens.", true);
        } else if (p == "llama-cpp") {
            settingText("server URL", "llama-cpp-url", "http://localhost:8080",
                false, "Where your llama.cpp server listens.", true);
        } else if (p == "custom") {
            endpointProfilesWidget();
            settingText("name", "custom-provider-name", "My Provider", false,
                "Display name for your endpoint.");
            settingText("endpoint URL", "custom-provider-url",
                "https://host/v1/chat/completions", false,
                "Any OpenAI-compatible chat-completions endpoint.", true);
            settingText("API key", "custom-provider-api-key", "", true,
                "Stored locally, only ever sent to YOUR endpoint.", true);
            settingText("auth header", "custom-provider-auth",
                "Authorization: Bearer ${KEY}", true,
                "How the key is attached. ${KEY} is replaced with it.");
        } else if (p == "manual") {
        } else {
            settingText("API key", p + "-api-key", "paste key", true,
                "Stored locally on this device and only sent to the "
                "provider itself.", true);
        }
        // One-click sign-in where the provider supports it — no key-copying.
        if (editoraiOAuthAvailable(p)) {
            ImGui::BeginDisabled(editoraiOAuthActive());
            if (ImGui::Button("Sign in with browser"))
                editoraiOAuthStart(p);
            ImGui::EndDisabled();
            tipIfHovered("Opens the provider's login page; the key/token is "
                         "fetched and saved automatically. No copy-pasting.");
            std::string st = editoraiOAuthStatus();
            if (!st.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(editoraiOAuthActive() ? COL_WARN : COL_DIM,
                                   "%s", st.c_str());
            }
        }
        ImGui::TextDisabled("The AI can request focused subagent reviews automatically.");
    }

    if (category == 1 && ImGui::CollapsingHeader("Placement & Editor")) {
        settingToggle("live block placement", "live-placement",
            "Blocks appear in the editor as the AI produces each round - "
            "you watch the level grow instead of waiting for the end. "
            "Accept/Deny still reviews the whole build when it finishes.");
        settingInt("spawn speed", "spawn-batch-size", 1, 100,
            "Ghost objects placed per tick while a blueprint appears. "
            "Higher = faster, choppier on weak devices.");
        settingInt("authoring row Y", "ai-ground-y", 15, 300,
            "Preferred object-center row. Native classic ground top is Y=90, grounded cube center Y=105 and a flush full block center Y=75. This does not move the game floor.");
        settingInt("edit workload target", "edit-target-ops", 0, 5000,
            "When the AI reworks an existing level it must total at least "
            "this many edits (objects moved + deleted + restyled + added) - "
            "it is asked to continue until it gets there. Small follow-up "
            "tweaks (under 30 edits) stage immediately. 0 = off.");
    }

    if (category == 1 && ImGui::CollapsingHeader("AI Behavior")) {
        qualityProfileWidget();
        ImGui::Separator();
        settingToggle("AI tools (search, level fetch, analysis)", "enable-ai-tools",
            "Lets the AI call tools mid-generation: web search, downloading "
            "reference levels, physics simulation, passability checks, song "
            "BPM/waveform analysis, scratch memory, and self-set goals. The "
            "AI runs as many tool rounds as it needs - there is no limit.");
        settingToggle("show AI goal & tasks", "show-goal-tasks",
            "When the AI sets itself a goal (set_goal tool), mirror its goal "
            "and task checklist in the status line and session log.");
        settingToggle("refine until done", "refine-until-done",
            "Keep polishing until the AI itself says the level is finished, "
            "instead of a fixed number of passes. There is no pass limit; "
            "Cancel remains available throughout.");
        if (!editoraiGetBool("refine-until-done"))
            settingInt("refinement rounds", "refinement-rounds", 0, 10,
                "Extra self-review passes after the first draft. More rounds = "
                "better quality, more tokens.");
        settingToggle("triggers & colors", "enable-advanced-features",
            "Allows the AI to place triggers (move, color, pulse, camera...) "
            "and assign color channels / groups.");
        settingToggle("two-pass (structure, then decoration)", "two-pass-generation",
            "First pass builds gameplay, second pass decorates. Slower, "
            "usually prettier.");
        settingToggle("final self-check", "enable-self-critique",
            "The AI rates its own level 1-10 before staging and applies "
            "fixes for every issue it finds. One extra AI call.");
        settingToggle("vision (model sees the level)", "enable-vision",
            "Image-capable models (Claude, Gemini, GPT-4o, LLaVA...) get a "
            "rendered snapshot of the level on review and follow-up turns - "
            "they fix what they can SEE, not just coordinates.");
        settingToggle("AI playtest & watch", "ai-playtest",
            "Lets the AI call an unlimited repeatable playtest pass combining "
            "physics, passability, difficulty analysis and a fresh visual render. "
            "The real user playtest remains authoritative.");
        settingToggle("copilot mode (auto-fix while editing)", "copilot-mode",
            "While you edit, the AI watches for impossible sections and "
            "proposes fixes when the editor goes idle.");
    }

    if (category == 3 && ImGui::CollapsingHeader("Workflow")) {
        settingToggle("check for updates", "check-updates",
            "Once a day, check GitHub for a newer EditorAI release and offer "
            "a one-click install. Nothing installs without confirmation.");
        settingToggle("rate generations", "enable-rating",
            "Ask for a 1-10 rating after each generation. Ratings become "
            "few-shot examples that teach the AI your taste.");
        settingInt("feedback examples", "max-feedback-examples", 1, 10,
            "How many of your past rated generations are shown to the AI "
            "as examples each time.");
        settingToggle("save AI output to file", "show-ai-output",
            "Writes each raw AI response to the mod folder - useful for "
            "debugging weird generations.");
        settingToggle("rate limiting", "enable-rate-limiting",
            "Minimum delay between generations, so a double-click can't "
            "fire two API calls.");
        settingInt("rate limit (s)", "rate-limit-seconds", 1, 60,
            "Seconds between allowed generations.");
    }

    if (category == 3 && ImGui::CollapsingHeader("Privacy")) {
        settingToggle("auto-share generations (opt-in telemetry)", "allow-telemetry",
            "While ON, EVERY generation uploads automatically to the "
            "community training collector: prompt + settings + objects + "
            "ratings (yours and the AI's own). Never identity, never keys. "
            "Highly-rated levels train the free community models.");
    }

    if (category == 2) {
        settingInt("Menu scale (%)", "menu-scale", 75, 150, "Text and controls resize together; the default adapts to the game window.");
        if (ImGui::Button("Reset menu size")) {
            g_resetPanelSize = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Use native touch menu")) {
            editoraiSetBool("native-interface", true); g_st.panelOpen=false; editoraiOpenNativeStudio();
        }
    }
    if (category == 3 && ImGui::CollapsingHeader("Editor tools")) {
        const char* names[]{"Palette designer","Prompt library","Generation history","Request inspector","Classic settings"};
        for(int i=0;i<5;++i) {
            if(ImGui::Button(names[i]) && editoraiOpenUtility(i)) g_st.panelOpen=false;
        }
        ImGui::TextWrapped("Palette and prompt choices apply to your next creation brief.");
    }
    if (category == 2 && ImGui::CollapsingHeader("Theme")) {
        ImGui::TextColored(COL_DIM, "Changes apply live.");
        for (auto& s : THEME_SLOTS) {
            float col[3] = {s.col->x, s.col->y, s.col->z};
            if (ImGui::ColorEdit3(fmt::format("{}##{}", s.label, s.key).c_str(),
                    col, ImGuiColorEditFlags_DisplayRGB)) {
                *s.col = ImVec4(col[0], col[1], col[2], 1.f);
                // Persist on every change: edits made inside the picker
                // POPUP never fire IsItemDeactivatedAfterEdit on this row,
                // so deferred saving would lose them. Saved values are
                // in-memory until Geode's save — per-change cost is nil.
                editoraiSetSavedStr(s.key, vecToHex(*s.col));
            }
            tipIfHovered("Click the swatch for a picker, or drag the R/G/B "
                         "numbers like sliders.");
        }
        if (ImGui::SmallButton("reset theme")) {
            for (auto& s : THEME_SLOTS) {
                *s.col = s.def;
                editoraiSetSavedStr(s.key, vecToHex(s.def));
            }
        }
        tipIfHovered("Back to the default EditorAI look.");
        settingInt("animation speed", "ui-anim-speed", 1, 10,
            "How fast this panel opens/closes. 1 = slow fade (2 s), "
            "10 = instant.");
    }

    if (category == 2 && ImGui::CollapsingHeader("Misc")) {
        settingToggle("online AI provenance badges", "show-ai-provenance",
            "Checks online level data for EditorAI's hidden marker. Hiding badges never clears a level's marker.");
#ifdef GEODE_IS_DESKTOP
        ImGui::TextColored(COL_DIM, "Controls");
        {
            // The hotkey is a sequence of up to 3 keys pressed in a row.
            // While capturing, the keyboard hook appends each key into
            // g_keyCapturePending; this UI shows progress and commits.
            if (!g_keyCapture) {
                if (ImGui::Button(fmt::format("panel hotkey:  {}",
                        keySeqDisplayName(overlayToggleSeq())).c_str())) {
                    g_keyCapture = true;
                    g_keyCapturePending.clear();
                }
                tipIfHovered("Click, then press up to 3 keys (e.g. E, or G "
                             "then D). Multi-key bindings fire when tapped in "
                             "a row OR held together. Default is E.");
                settingToggle("hotkey priority", "hotkey-priority",
                    "The panel hotkey wins over the editor's own keybinds and "
                    "other mods - EditorAI consumes the key. Text boxes still "
                    "type normally. Turn off to let the key also trigger "
                    "whatever else is bound to it.");
            } else {
                ImGui::TextColored(COL_ACCENT, "press up to 3 keys in a row...");
                ImGui::Text("so far:  %s",
                    g_keyCapturePending.empty()
                        ? "(none)" : keySeqDisplayName(g_keyCapturePending).c_str());
                // A 3-key sequence auto-commits in the hook; for 1-2 keys the
                // user clicks save. Esc (in the hook) or Cancel here aborts.
                ImGui::BeginDisabled(g_keyCapturePending.empty());
                if (ImGui::SmallButton("save")) {
                    commitToggleSeq(g_keyCapturePending);
                    g_keyCapturePending.clear();
                    g_keyCapture = false;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::SmallButton("cancel")) {
                    g_keyCapturePending.clear();
                    g_keyCapture = false;
                }
            }
        }
        ImGui::Separator();
#endif
        settingToggle("character filter bypass", "bypass-char-filter",
            "Lets GD text boxes accept characters they normally reject "
            "(auto-enabled when you paste API keys or model IDs).");
        settingToggle("character limit bypass", "bypass-char-limit",
            "Removes GD's length caps on text boxes (auto-enabled when you "
            "paste API keys or model IDs).");
    }

    ImGui::EndChild();
}

// ── Main draw ─────────────────────────────────────────────────────────────────
void drawOverlay() {
    float dt = ImGui::GetIO().DeltaTime;
    auto metrics = editorai::layout::desktop(ImGui::GetMainViewport()->WorkSize.x,
        ImGui::GetMainViewport()->WorkSize.y, int(editoraiGetInt("menu-scale")));
    g_uiScale = metrics.scale;
    auto& frameStyle = ImGui::GetStyle();
    frameStyle = g_baseStyle;
    frameStyle.ScaleAllSizes(g_uiScale);
    frameStyle.FontScaleMain = g_uiScale;
    if (!g_themeLoaded) loadTheme();
    if (!g_st.persistedLoaded) loadPersistedInputs();
    applyThemeFrame();
    if (editoraiUseNativeStudio()) { g_st.panelOpen = false; }
    static bool previousOpen=false;
    if(g_st.panelOpen && !previousOpen) loadPersistedInputs();
    previousOpen=g_st.panelOpen;

    // Background ticks that must run even with the panel closed.
    editoraiOAuthTick(dt);
    editoraiGameReplayTick();
    if (editoraiGetStr("ai-provider") != "manual") editoraiProbeLocalBackends();
    g_persistTimer += dt;
    if (g_persistTimer > 5.f) {
        g_persistTimer = 0.f;
        editoraiPersistSessionsIfDirty();
    }

    // Floating bubble — the touch-device way in (no E key there). Hidden
    // during gameplay: an always-on window would eat taps in its rect, and
    // mid-attempt is never the moment.
    if (uiMobile() && !PlayLayer::get()) {
        ImGui::SetNextWindowPos(ImVec2(8, 60), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("##eaibubble", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                ImGuiWindowFlags_NoCollapse)) {
            if (ImGui::Button("AI", ImVec2(44, 44)))
                g_st.panelOpen = !g_st.panelOpen;
        }
        ImGui::End();
    }

    // "Go to level" — a finished generation is waiting for its target level.
    // Tiny, pinned bottom-right, never over GD's own corner buttons; inert
    // (greyed) while the user is inside a level or another editor. On touch
    // devices it is suppressed during gameplay (same tap-eating rationale as
    // the bubble — the bottom-right corner is a jump-input area mid-attempt).
    if (!(uiMobile() && PlayLayer::get())) {
        std::shared_ptr<GenSession> waiting;
        auto& sessions = genSessions();
        for (int i = (int)sessions.size() - 1; i >= 0; --i)
            if (sessions[i] &&
                sessions[i]->state == GenSession::State::AwaitingEditor &&
                sessions[i]->targetLevel) { waiting = sessions[i]; break; }
        if (waiting) {
            auto& io = ImGui::GetIO();
            ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 6.f, io.DisplaySize.y - 6.f),
                                    ImGuiCond_Always, ImVec2(1.f, 1.f));
            ImGui::SetNextWindowBgAlpha(0.85f);
            if (ImGui::Begin("##eaigoto", nullptr,
                    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
                    ImGuiWindowFlags_NoFocusOnAppearing)) {
                bool blocked = PlayLayer::get() != nullptr ||
                               LevelEditorLayer::get() != nullptr;
                ImGui::BeginDisabled(blocked);
                if (ImGui::SmallButton("go to level"))
                    editoraiGoToSessionLevel(waiting);
                ImGui::EndDisabled();
                if (blocked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("Leave this level/editor first");
            }
            ImGui::End();
        }
    }

    // Never draw the big panel over LIVE gameplay on any platform — it eats
    // input mid-attempt and its rect is huge. Paused levels are fine (the
    // pause menu is exactly when you'd read/queue a generation). panelOpen
    // survives; the panel returns when the level pauses or ends.
    if (auto* pl = PlayLayer::get(); pl && !pl->m_isPaused) return;
    if (auto* editor = LevelEditorLayer::get(); editor && editor->m_playbackMode == PlaybackMode::Playing) return;

    // Open/close animation: alpha fade driven by the ui-anim-speed setting
    // (1 = 2 s fade, 10 = instant). The setting is re-read at most once a
    // second — not 120x/s.
    {
        static int   s_spd = 8;
        static float s_spdAge = 99.f;
        s_spdAge += dt;
        if (s_spdAge > 1.f) {
            s_spdAge = 0.f;
            s_spd = (int)std::clamp<int64_t>(editoraiGetInt("ui-anim-speed"), 1, 10);
        }
        float dur = s_spd >= 10 ? 0.f : 2.f * (float)(10 - s_spd) / 9.f;
        float target = g_st.panelOpen ? 1.f : 0.f;
        g_animT=editorai::layout::advanceAnimation(g_animT,target,dt,dur);
    }
    if (g_animT <= 0.05f && !g_st.panelOpen) {
        // Fully hidden — drop any mid-edit flags so Settings fields re-sync
        // from live values when it reopens. A hotkey capture left dangling
        // would silently eat the next keypress, so it dies here too.
        for (auto& [id, tb] : textBufs()) tb.editing = false;
        g_keyCapture = false;
        return;
    }
    float alpha = g_animT * g_animT * (3.f - 2.f * g_animT);  // smoothstep
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);

    // Desktop keeps a movable working panel. On phones, make this a genuine
    // full-screen surface: no tiny floating controls, no accidental editor
    // taps around the edges, and enough vertical room above the software
    // keyboard for the composer and settings controls.
    const auto* viewport = ImGui::GetMainViewport();
    bool mobile = uiMobile();
    if (mobile) {
        ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(viewport->WorkSize, ImGuiCond_Always);
    } else {
        ImGui::SetNextWindowSize(ImVec2(metrics.width, metrics.height), g_resetPanelSize ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
        g_resetPanelSize = false;
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(std::min(600.f * g_uiScale, viewport->WorkSize.x - 16.f), std::min(360.f * g_uiScale, viewport->WorkSize.y - 16.f)),
            ImVec2(std::max(1.f,viewport->WorkSize.x - 16.f), std::max(1.f,viewport->WorkSize.y - 16.f)));
    }
    // Center the window every time it (re)appears. The window is only
    // submitted while open, so Appearing fires on each open — this makes a
    // lost/off-screen position self-heal instead of rendering into nowhere.
    if (!mobile)
        ImGui::SetNextWindowPos(viewport->GetCenter(),
                                ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool open = true;
    // While fading OUT the window is visually gone but would still hit-test
    // (Alpha only affects rendering) — drop mouse input so it can't swallow
    // clicks meant for the game.
    ImGuiWindowFlags animFlags = !g_st.panelOpen ? ImGuiWindowFlags_NoMouseInputs : 0;
    if (mobile) animFlags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
    if (!ImGui::Begin("EditorAI Studio", &open, animFlags)) {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }
    if (!open) {                         // animate out; keep rendering
        g_st.panelOpen = false;
        g_keyCapture   = false;          // never leave a capture armed
    }

    if(ImGui::SmallButton(g_workspacePage?"< Chat":"Chats")) {
        if(g_workspacePage) g_workspacePage=0;else g_historyOpen=!g_historyOpen;
    }
    ImGui::SameLine();ImGui::TextColored(COL_DIM,"EditorAI");
    ImGui::SameLine();ImGui::TextDisabled("/ %s",editoraiGetStr("ai-provider").c_str());
    ImGui::SameLine(std::max(ImGui::GetCursorPosX()+12.f,ImGui::GetContentRegionMax().x-85.f*g_uiScale));
    if(ImGui::SmallButton("Settings")) g_workspacePage=g_workspacePage?0:1;
    ImGui::Spacing();ImGui::Separator();ImGui::Spacing();
    if (ImGui::BeginChild("##workspace",ImVec2(0,0),ImGuiChildFlags_None)) {
        if (g_workspacePage==0) {
            tabChat(dt);
            int nowFrame=ImGui::GetFrameCount();
            for (auto& [id,tb]:textBufs()) if(tb.lastFrame<nowFrame) tb.editing=false;
        } else tabSettings();
    }
    ImGui::EndChild();
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace

// Visible entry button on desktop as well as the configurable keyboard shortcut.
bool editoraiOpenOverlayStudio() {
    if(!ImGuiCocos::get().isInitialized())return false;
    if(auto* editor=LevelEditorLayer::get();editor&&editor->m_playbackMode==PlaybackMode::Playing)return false;
    g_st.panelOpen=true;g_keyCapture=false;
    return true;
}

#ifdef GEODE_IS_DESKTOP
// Keys currently held (cocos keycode set). Maintained unconditionally —
// including while text boxes are focused — so a key released inside an input
// can never get stuck "held"; it is only READ when the text-input guards pass.
static std::unordered_set<int> g_heldKeys;

// The single hotkey brain: capture flow + sequence/chord matching + toggle.
// Returns true when the key event must be CONSUMED (nothing else — GD editor,
// Custom Keybinds, other mods — may see it). Called from the raw GLFW hook on
// Windows and from the keyboard-dispatcher hook elsewhere / for keys the GLFW
// map doesn't cover.
static bool editoraiOverlayHandleKey(int key, bool down, bool repeat) {
    // Feed modifier state explicitly before the modal overlay consumes the
    // dispatcher event. gd-imgui-cocos also translates named keys, but on
    // some platform/input paths its per-frame modifier snapshot arrives too
    // late for Ctrl+A or Shift+Arrow in the currently focused text field.
    if (ImGuiCocos::get().isInitialized()) {
        auto k = static_cast<cocos2d::enumKeyCodes>(key);
        auto& io = ImGui::GetIO();
        if (k == cocos2d::enumKeyCodes::KEY_Control ||
            k == cocos2d::enumKeyCodes::KEY_LeftControl ||
            k == cocos2d::enumKeyCodes::KEY_RightContol)
            io.AddKeyEvent(ImGuiMod_Ctrl, down);
        if (k == cocos2d::enumKeyCodes::KEY_Shift ||
            k == cocos2d::enumKeyCodes::KEY_LeftShift ||
            k == cocos2d::enumKeyCodes::KEY_RightShift)
            io.AddKeyEvent(ImGuiMod_Shift, down);

        // Some gd-imgui-cocos/Proton paths deliver printable text through IME
        // but lose the named Backspace event before ImGui sees it. Mirror the
        // destructive/navigation keys while our modal panel is open so every
        // InputText (composer, chat, settings, endpoint profiles) edits
        // consistently. Repeated same-state AddKeyEvent calls are deduplicated
        // by ImGui, so this is safe even when the backend also supplies them.
        if (g_st.panelOpen || io.WantCaptureKeyboard) {
            if (key == 8)  io.AddKeyEvent(ImGuiKey_Backspace, down);
            if (key == 46) io.AddKeyEvent(ImGuiKey_Delete, down);
            if (key == 35) io.AddKeyEvent(ImGuiKey_End, down);
            if (key == 36) io.AddKeyEvent(ImGuiKey_Home, down);
            if (key == 37) io.AddKeyEvent(ImGuiKey_LeftArrow, down);
            if (key == 38) io.AddKeyEvent(ImGuiKey_UpArrow, down);
            if (key == 39) io.AddKeyEvent(ImGuiKey_RightArrow, down);
            if (key == 40) io.AddKeyEvent(ImGuiKey_DownArrow, down);
        }
    }

    // Held-key ledger for the chord matcher ("pressed together").
    if (!repeat) {
        if (down) g_heldKeys.insert(key);
        else      g_heldKeys.erase(key);
    }

    // ── Hotkey capture (Settings → Controls) ──────────────────────────────
    // Each key pressed appends to the pending sequence (up to 3); the 3rd
    // auto-commits, fewer are saved via the UI button. Esc cancels. Bare
    // modifiers are ignored so a shifted choice doesn't bind Shift. Only
    // while the panel is OPEN — a capture armed through the close fade would
    // silently rebind+swallow the next editor keypress.
    if (g_keyCapture && !g_st.panelOpen) { g_keyCapture = false; g_keyCapturePending.clear(); }
    if (g_keyCapture && down && !repeat) {
        if (key == 27) { g_keyCapture = false; g_keyCapturePending.clear(); return true; }  // Esc
        // Editor-critical keys are refused (still capturing): binding
        // Tab/Space/Delete/Enter/Backspace/arrows would steal them from
        // GD's editor (Tab toggles the build menu).
        bool refused = key == 8 || key == 9 || key == 13 || key == 32 || key == 46 ||
                       (key >= 37 && key <= 40);
        if (refused) return true;
        if (key == 16 || key == 17 || key == 18) return true;    // bare modifier — ignore
        g_keyCapturePending.push_back(key);
        if (g_keyCapturePending.size() >= 3) {                   // full sequence — commit
            commitToggleSeq(g_keyCapturePending);
            g_keyCapturePending.clear();
            g_keyCapture = false;
        }
        return true;
    }

    // ── Hotkey match: sequence OR chord ────────────────────────────────────
    // Two ways a multi-key binding fires:
    //   - sequence: the keys tapped in order, each gap under 1.2 s
    //     (ring of recent presses, tail-compared)
    //   - chord: all binding keys physically held at the same time, in ANY
    //     press order — "both pressed at once" just works
    // A 1-key binding fires immediately via the sequence path. Only evaluated
    // while the guards pass, so keys typed into a text box never accumulate
    // or toggle.
    if (down && !repeat) {
        bool guardsOk = ImGuiCocos::get().isInitialized() &&
                        !editoraiIsGDTextInputActive() &&
                        !ImGui::GetIO().WantCaptureKeyboard;
        if (guardsOk) {
            static std::vector<std::pair<int, double>> recent;  // (keycode, seconds)
            constexpr double SEQ_WINDOW = 1.2;  // max gap between keys in a row
            double now = nowSeconds();
            recent.push_back({key, now});
            if (recent.size() > 3) recent.erase(recent.begin());

            const auto& seq = overlayToggleSeq();
            bool fired = false;

            // Chord: this press is part of the binding and every binding key
            // is currently down.
            if (seq.size() >= 2) {
                bool keyInSeq = false, allHeld = true;
                for (int k : seq) {
                    if (k == key) keyInSeq = true;
                    if (!g_heldKeys.count(k)) allHeld = false;
                }
                fired = keyInSeq && allHeld;
            }

            // Sequence: the ring's tail equals the binding in order.
            if (!fired && !seq.empty() && recent.size() >= seq.size()) {
                size_t off = recent.size() - seq.size();
                bool match = true;
                for (size_t i = 0; i < seq.size() && match; ++i)
                    if (recent[off + i].first != seq[i]) match = false;
                // For multi-key sequences every consecutive gap must be
                // within the window (single-key has no gap to check).
                for (size_t i = off + 1; i < recent.size() && match; ++i)
                    if (recent[i].second - recent[i - 1].second > SEQ_WINDOW) match = false;
                fired = match;
            }

            if (fired) {
                // Refractory: GD can dispatch one physical press through here
                // more than once in some scenes — a re-fire within the window
                // would toggle the panel open and instantly closed again.
                static double s_lastFire = -10.0;
                if (now - s_lastFire > 0.25) {
                    s_lastFire = now;
                    if (editoraiUseNativeStudio()) editoraiOpenNativeStudio();
                    else g_st.panelOpen = !g_st.panelOpen;
                    if (!g_st.panelOpen) g_keyCapture = false;
                }
                recent.clear();             // don't double-fire on the next key
                // Priority ON: consume the completing key so GD's editor and
                // other mods never act on it. OFF: toggle but let the key
                // flow through to everything downstream.
                return editoraiGetBool("hotkey-priority");
            }
        }
    }
    // The overlay receives ImGui input independently, so when it is visible
    // the game must not also react to the same keystrokes. This makes typing,
    // shortcuts, and navigation truly modal instead of leaking into the
    // editor behind the window.
    return g_st.panelOpen;
}

// The hotkey hook. Runs at essentially-first priority so a matched toggle
// key is consumed before GD's editor keybinds and mods like Custom Keybinds
// (all of which live downstream of this function) can act on it.
class $modify(EAIOverlayKeys, CCKeyboardDispatcher) {
    static void onModify(auto self) {
        if (!self.setHookPriority(
                "cocos2d::CCKeyboardDispatcher::dispatchKeyboardMSG", -1'000'000'000))
            geode::log::warn("EditorAI: failed to prioritize the hotkey hook");
    }

    bool dispatchKeyboardMSG(cocos2d::enumKeyCodes key, bool down, bool repeat, double time) {
        if (editoraiOverlayHandleKey((int)key, down, repeat))
            return true;
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down, repeat, time);
    }
};
#endif

static void editoraiOverlaySetup() {
    ImGuiCocos::get().setup([] {
        auto& io = ImGui::GetIO();
        auto fontPath = (Mod::get()->getResourcesDir() / "EditorAI-Sans.ttf").string();
        if (auto* font = io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 17.f))
            io.FontDefault = font;
        auto& style = ImGui::GetStyle();
        // Card-like chrome: generous rounding, soft padding, no hard borders.
        style.FrameRounding     = 6.f;
        style.WindowRounding    = 12.f;
        style.ChildRounding     = 10.f;
        style.PopupRounding     = 8.f;
        style.GrabRounding      = 6.f;
        style.TabRounding       = 6.f;
        style.ScrollbarRounding = 10.f;
        style.ScrollbarSize     = 11.f;
        style.FramePadding      = ImVec2(10, 6);
        style.ItemSpacing       = ImVec2(12, 10);
        style.ItemInnerSpacing  = ImVec2(8, 6);
        style.WindowPadding     = ImVec2(22, 18);
        style.CellPadding       = ImVec2(8, 5);
        style.GrabMinSize       = 12.f;
        style.WindowTitleAlign  = ImVec2(0.f, 0.5f);
        style.SeparatorTextBorderSize = 2.f;
        style.SeparatorTextPadding    = ImVec2(18, 2);
        style.WindowBorderSize  = 0.f;
        style.ChildBorderSize   = 1.f;
        style.PopupBorderSize   = 0.f;
        style.FrameBorderSize   = 0.f;
        style.TabBarBorderSize  = 0.f;
        g_baseStyle = style;
        // Colors come from applyThemeFrame() every frame (user-tunable).
    }).draw([] {
        drawOverlay();
    });
    ImGuiCocos::get().setInputMode(ImGuiCocos::InputMode::Default);
    // The ImGuiCocos layer itself stays visible; panel visibility is our own
    // flag so the mobile bubble can render while the panel is closed.
    ImGuiCocos::get().setVisible(true);
}

$execute {
    editoraiOverlaySetup();
    geode::log::info("EditorAI overlay registered (E key / AI bubble)");
}

#endif
