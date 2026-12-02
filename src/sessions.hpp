#pragma once
// Shared seam between main.cpp (the engine) and overlay.cpp (the ImGui UI).
// Keep this header lean: GenSession + the few calls the overlay needs. The
// engine (AIGeneratorPopup) stays private to main.cpp.

#include <Geode/Geode.hpp>
#include <memory>
#include <string>
#include <vector>
#include "transcript_retention.hpp"

struct GenSession {
    enum class State { Running, AwaitingEditor, Staged, Done, Failed };
    struct Entry {
        enum class Kind { User, Assistant, Thinking, ToolCall, ToolResult, Status, Error, Review };
        Kind kind;
        std::string text;
    };
    // Durable conversation memory — unlike `transcript` (a display log with
    // status/tool noise), `chat` holds only the user/assistant turns and is
    // what a resumed session's AI context is rebuilt from after a restart.
    // chatPush() folds overflow into `chatSummary` so context never explodes.
    struct ChatMsg { int role = 0; std::string text; };  // 0 = user, 1 = assistant
    int                          id = 0;
    std::string                  title;
    State                        state = State::Running;
    std::vector<Entry>           transcript;
    std::vector<ChatMsg>         chat;
    std::string                  chatSummary;     // digest of folded-away turns
    // Durable user-facing phase for the generation/editing state machine.
    // Unlike liveStatus this changes only at meaningful boundaries and
    // survives restarts, so a session never just says "running" with no clue
    // whether it is researching, validating, repairing, or awaiting review.
    std::string                  flowPhase = "idle";
    std::string                  targetLevelName; // refreshed when renamed
    std::string                  targetLocalIdentity; // local save identity, independent of name
    std::string                  pendingEdit;     // edit follow-up waiting for its editor
    int                          pendingEditMode = 0;
    // The engine popup, type-erased to CCNode (complete type for Ref);
    // enginePtr is the typed alias — both always point at the same node.
    geode::Ref<cocos2d::CCNode>  engineRef;
    void*                        enginePtr = nullptr;
    // The level this generation targets. Adoption (and the go-to-level
    // button) match on this — entering any OTHER level's editor does
    // nothing; the session keeps waiting for its own level.
    geode::Ref<GJGameLevel>      targetLevel;
    int64_t                      startedAt = 0;
    bool                         needsRating = false;  // overlay shows 1-10 row

    // Feedback snapshot captured the moment the rating row is armed, so
    // rating an older session never picks up a newer generation's data
    // (the s_last* globals are last-write-wins across sessions).
    std::string fbPrompt, fbDifficulty, fbStyle, fbLength;
    std::string fbObjectsJson, fbEditedObjectsJson, fbEditSummary;
    bool        fbAccepted = false;
    int         fbRating   = 0;      // set by editoraiRateSession
    bool        fbShared   = false;  // telemetry Share already sent
    bool        archived   = false; // hidden from recent chats, recovery data retained
    bool        restored   = false;  // loaded from disk — engine context gone

    // Compact one-line summary of the level's working state, refreshed after
    // every generation/follow-up so the AI can answer "what did you change /
    // how's the level going?" accurately — including across restarts (it is
    // persisted with the session and re-injected into the AI context).
    std::string workingState;
    // Full authored draft, independent of bounded conversation/transcript.
    matjson::Value draftObjects = matjson::Value::array();
    matjson::Value draftMetadata = matjson::Value::object();
    int64_t draftRevision = 0;
    int conversationMode = 0; // build/edit, read-only plan, read-only chat
    std::vector<std::pair<std::string, std::string>> designNotes;
    std::string originalLevelString; // recovery snapshot before a fresh replacement
    matjson::Value originalMetadata = matjson::Value::object();
    std::string placedLevelString; // native staging/acceptance baseline, includes header and all properties
    std::string traceLevelString; // readback captured before the current playtest
    std::string reviewStatus = "No real-game verification yet";
    struct PlaySample { float t, x, y; double velocity; bool grounded, upsideDown; int mode, player; float size; bool held; };
    std::vector<PlaySample> playTrace;
    std::vector<PlaySample> playPhysicsTrace; // pre-command native state, separate command clock
    struct PlayInput { double time; int player,button; bool down; };
    std::vector<PlayInput> playInputs; // delivered before native command processing
    struct PlayMechanic { double time; std::string name; int player; float x,y; bool held; double gameTime=-1; };
    std::vector<PlayMechanic> playMechanics;
    bool traceMechanicsRecorded=false,traceMechanicsTruncated=false;
    bool traceReplayCommands=false; // false means only sampled human inputs are available
    bool traceActive = false, traceDied = false, traceTruncated = false;
    bool traceReset = false; // native clock restarted; partial attempt only
    bool traceDamageIgnored = false; // invulnerable attempts cannot qualify gameplay
    float traceTime = 0.f;
    int64_t traceRevision = -1;
    matjson::Value gameplayPlan = matjson::Value::object(); // durable phrase/style intent, independent of geometry revision
    matjson::Value specialistWork = matjson::Value::array(); // bounded task outcomes; restored running work becomes interrupted
    matjson::Value gameplayTrials = matjson::Value::array(); // bounded named native counterfactuals; revision-bound
    matjson::Value nativePathReviews = matjson::Value::array(); // advisory measured centerlines; kept out of automatic prompts
    bool traceDiagnostic = false; // a wrong-choice/control test cannot qualify intended gameplay
    std::string lastReplayPlan; // proposed full timed-input JSON, not observed commands
    int64_t lastReplayPlanRevision = -1;

    // One-line "what is happening right now" status. Written every tick, so
    // it must NOT go through push() — a per-second transcript entry would
    // flood the log and evict real messages from the 400-entry window.
    // Deliberately not persisted.
    std::string liveStatus;

    static bool isDialogue(Entry::Kind k) {
        return k==Entry::Kind::User || k==Entry::Kind::Assistant || k==Entry::Kind::Review || k==Entry::Kind::Error;
    }
    // Recover readable turns from durable chat in older sessions whose display
    // log was already displaced by tool activity before retention was fixed.
    std::vector<Entry> recoveredDialogue() const {
        if(std::any_of(transcript.begin(),transcript.end(),[](Entry const& e){return isDialogue(e.kind);})) return {};
        std::vector<Entry> out;
        for(auto const& message:chat) if(!message.text.empty())
            out.push_back({message.role==0?Entry::Kind::User:Entry::Kind::Assistant,message.text});
        if(out.empty() && !fbPrompt.empty()) out.push_back({Entry::Kind::User,fbPrompt});
        if(!workingState.empty()) out.push_back({Entry::Kind::Assistant,workingState});
        return out;
    }

    uint64_t transcriptVersion=0; // keeps UI updates flowing after the 400-entry cap
    void push(Entry::Kind k, std::string text) {
        editorai::history::reserveEntry(transcript,400,[](Entry const& e){return isDialogue(e.kind);});
        size_t cap=(k==Entry::Kind::User || k==Entry::Kind::Assistant || k==Entry::Kind::Review)?16000:1200;
        if (text.size() > cap) { utf8Trim(text, cap); text += " [...]"; }
        transcript.push_back({k, std::move(text)});
        ++transcriptVersion;
        void editoraiMarkSessionsDirty();      // fwd-decl; defined in main.cpp
        editoraiMarkSessionsDirty();
    }

    // The mod's own context manager: append a turn, then keep the live tail
    // under a fixed character budget by folding the oldest turns into
    // `chatSummary` (one digest line each). The summary itself is bounded by
    // keeping its head (the original request era) plus its newest tail —
    // so an arbitrarily long conversation always rebuilds into a prompt of
    // roughly summary + last-N-turns, never the whole history.
    // Trim to at most `cap` bytes without splitting a UTF-8 codepoint (a
    // half-codepoint garbles both the ImGui transcript and API payloads).
    static void utf8Trim(std::string& s, size_t cap) {
        if (s.size() <= cap) return;
        s.resize(cap);
        while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80)
            s.pop_back();
        if (!s.empty() && (unsigned char)s.back() >= 0xC0)
            s.pop_back();
    }

    void chatPush(int role, std::string text) {
        if (text.size() > 4000) { utf8Trim(text, 4000); text += " [...]"; }
        chat.push_back({role, std::move(text)});
        size_t total = 0;
        for (auto& m : chat) total += m.text.size() + 16;
        while (total > 36000 && chat.size() > 8) {
            // Fold a coherent user/assistant exchange when possible. Keeping
            // the request beside its outcome preserves decisions much better
            // than independently truncating whichever single message happens
            // to be oldest.
            size_t take = chat.size() > 1 && chat[0].role == 0 &&
                          chat[1].role == 1 ? 2 : 1;
            chatSummary += "Turn:\n";
            for (size_t i = 0; i < take; ++i) {
                auto& old = chat[i];
                total -= old.text.size() + 16;
                std::string digest = old.text;
                size_t cap = old.role == 0 ? 360 : 280;
                bool cut = digest.size() > cap;
                utf8Trim(digest, cap);
                chatSummary += old.role == 0 ? "  Request: " : "  Outcome: ";
                chatSummary += digest;
                if (cut) chatSummary += " ...";
                chatSummary += "\n";
            }
            chat.erase(chat.begin(), chat.begin() + take);
        }
        if (chatSummary.size() > 8000) {
            std::string head = chatSummary.substr(0, 2000);
            std::string tail = chatSummary.substr(chatSummary.size() - 5000);
            utf8Trim(head, 2000);
            // Drop the tail's possibly-split leading codepoint too.
            while (!tail.empty() && ((unsigned char)tail.front() & 0xC0) == 0x80)
                tail.erase(tail.begin());
            chatSummary = head + "[... earlier turns condensed ...]\n" + tail;
        }
        void editoraiMarkSessionsDirty();
        editoraiMarkSessionsDirty();
    }
    const char* stateName() const {
        switch (state) {
            case State::Running:        return "running";
            case State::AwaitingEditor: return "ready - open an editor";
            case State::Staged:         return "staged for review";
            case State::Done:           return flowPhase=="cancelled"?"stopped":"done";
            case State::Failed:         return "failed";
        }
        return "?";
    }
};

// Registry (defined in main.cpp).
std::vector<std::shared_ptr<GenSession>>& genSessions();

// Engine actions the overlay can invoke (defined in main.cpp; safe no-ops
// when the session/engine is gone). mode: 0 = edit (change the level),
// 1 = plan (plan only, no objects), 2 = chat (answer only, no script).
void editoraiSendFollowUp(const std::shared_ptr<GenSession>& session,
                          const std::string& text, int mode = 0);
void editoraiCancelSession(const std::shared_ptr<GenSession>& session);
bool editoraiCanResumeBuild(const std::shared_ptr<GenSession>& session);
bool editoraiResumeBuild(const std::shared_ptr<GenSession>& session, std::string& error);
// Opens a fresh generator session: only valid inside an editor; returns
// false (overlay shows a hint) otherwise.
bool editoraiOpenGenerator();
// Shared utility popups; palette/presets update the next creation brief.
bool editoraiOpenUtility(int index);

// True while a GD text box has keyboard focus (tracked in main.cpp) — the
// overlay hotkey must not fire mid-typing.
bool editoraiIsGDTextInputActive();

// ── Overlay-initiated generation (level targeting) ──────────────────────────
// target: -2 = create a brand-new level, -1 = current editor,
//         >= 0 = index into the local-levels list below.
struct LocalLevelInfo { std::string name; int objectCount = 0; };
std::vector<LocalLevelInfo> editoraiListLocalLevels();

// Ollama/Platinum model list for the overlay's provider selector. Fills `out`
// with the available model tags and returns a state code:
//   0 = not fetched yet   1 = loading   2 = fetched, none available
//   3 = have models       4 = fetch error
// The URL follows the current Platinum/local toggle. Call the refresh function
// to (re)fetch; it's a no-op while one is already in flight.
int  editoraiGetOllamaModels(std::vector<std::string>& out);
void editoraiRefreshOllamaModels();
// Starts (or queues) a generation against the chosen target. Opens the
// editor scene when needed; generation begins once the editor is ready.
// Returns false with a human-readable reason in err. For target >= 0 pass
// the level name shown in the list — the local-levels array can reorder
// between listing and use, so the name re-validates (and re-finds) the
// target instead of trusting a stale index.
// A fresh read-only conversation can research and plan without opening/altering a level.
bool editoraiBuildFromPlan(const std::shared_ptr<GenSession>& session,std::string& err);
bool editoraiStartReadOnly(const std::string& prompt,int mode,std::string& err);
bool editoraiStartGeneration(int target, const std::string& prompt,
                             bool replaceContents, std::string& err,
                             const std::string& expectedName = "");

// Manual provider (copy-paste with any chatbot): editoraiManualCopy builds the
// full prompt for the CURRENT editor and copies it to the clipboard; the user
// pastes it into any AI, copies the reply, then editoraiManualBuild reads the
// clipboard and stages it. editoraiManualPending gates the overlay's Build
// button. No network, no key. (Defined in main.cpp.)
bool editoraiManualCopy(const std::string& prompt, bool replaceContents,
                        std::string& err);
bool editoraiManualPending();
bool editoraiManualBuild(std::string& err);

// Inline rating from the overlay (replaces the old RatingPopup flow).
void editoraiRateSession(const std::shared_ptr<GenSession>& session, int rating);

// "Go to level" (the small bottom-right overlay button): opens the editor
// for the session's target level so a waiting blueprint can stage. Returns
// false when travel is not possible right now (already inside a level or
// another editor, or the target is gone).
bool editoraiGoToSessionLevel(const std::shared_ptr<GenSession>& session);

// Settings bridge for the overlay's Settings tab (thin wrappers over
// Mod::get()->getSettingValue/setSettingValue; defined in main.cpp).
std::string editoraiGetStr(const char* id);
void        editoraiSetStr(const char* id, const std::string& v);
bool        editoraiGetBool(const char* id);
void        editoraiSetBool(const char* id, bool v);
void        editoraiApplyQualityProfile(const std::string& name);
bool        editoraiQualityProfileMatches(const std::string& name);
int64_t     editoraiGetInt(const char* id);
void        editoraiSetInt(const char* id, int64_t v);

// Test-connection (Settings → provider row): kicks off a real authenticated
// probe of the current provider; poll the result with editoraiTestStatus().
void        editoraiTestProvider();
std::string editoraiTestStatus();

// Local-backend auto-detect: probes localhost for a running Ollama / LM Studio
// / llama.cpp (called once from the overlay). editoraiDetectedBackends returns
// the comma-joined names that responded.
void        editoraiProbeLocalBackends();
std::string editoraiDetectedBackends();

// Saved-value bridge (Geode saved.json — persists overlay inputs, theme
// colors, and anything else that isn't a mod.json setting).
std::string editoraiGetSavedStr(const char* key, const std::string& def = "");
void        editoraiSetSavedStr(const char* key, const std::string& v);
int64_t     editoraiGetSavedInt(const char* key, int64_t def = 0);
void        editoraiSetSavedInt(const char* key, int64_t v);

// ── Session persistence. Sessions survive game restarts fully conversable:
// the chat memory (chat + chatSummary) is serialized, and the engine is
// rebuilt lazily the next time the user sends a message ─────────────────────
void editoraiMarkSessionsDirty();
void editoraiPersistSessionsIfDirty();   // throttled; overlay ticks this

// Telemetry share (the overlay rating row's Share button; opt-in, 8+ only).
bool editoraiShareSession(const std::shared_ptr<GenSession>& session,
                          std::string& err);

// Export a session's transcript to a text file in the mod save dir
// (background write; the filename is returned in err on success).
bool editoraiExportSession(const std::shared_ptr<GenSession>& session,
                           std::string& err);

// ── Saved (online) levels — example/style reference pickers ────────────────
struct SavedLevelInfo { std::string name; int levelId = 0; };
std::vector<SavedLevelInfo> editoraiListSavedLevels();

// ── Headless OAuth (driven from the overlay's per-frame tick) ───────────────
bool        editoraiOAuthAvailable(const std::string& provider);
bool        editoraiOAuthStart(const std::string& provider);
void        editoraiOAuthTick(float dt);
std::string editoraiOAuthStatus();
bool        editoraiOAuthActive();

// Inspectable recovery artifacts, written off the game thread.
bool editoraiExportViews(const std::shared_ptr<GenSession>& session, std::string& error);
bool editoraiExportDraft(const std::shared_ptr<GenSession>& session, bool traceOnly, std::string& err, bool notify = true);
bool editoraiPlayDraft(const std::shared_ptr<GenSession>& session, std::string& err, bool authoringTool=false);
// Review decisions: 1 accept, 2 deny, 3 keep and edit manually.
bool editoraiReviewDraft(const std::shared_ptr<GenSession>& session, int decision, std::string& err);
bool editoraiRecoverOriginal(const std::shared_ptr<GenSession>& session, std::string& err);
