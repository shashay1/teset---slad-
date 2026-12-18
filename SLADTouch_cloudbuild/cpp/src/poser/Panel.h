// The panel. In a scene, the panel key (G) with the show key (Left Alt) held opens a small box at the top right of
// the screen. A cursor of ours shows and stays after the show key is let go; the mouse and the wheel are the panel's
// while it is open (the camera holds still, no attacks), every other key stays the game's (InputRoute.h). On it:
//   - the plugin's title and a close x
//   - which profile is in use: "Profile 2 in use", "Profile 3, nothing saved here", "Profiles off", "Saved profiles are
//     off in the MCM" - a question or a result stands in its place for a few seconds
//   - Off 1 2 3 4 5: the one in use gold; a dot on each profile that holds something for the player's stage
//   - Save above each profile: what is locked now saved into it for this stage, the way the save key saves into the
//     profile in use - that profile is in use from then on
//   - Clear under each profile: it turns red, "Sure?", for a few seconds ("Clear profile 2 in every stage?" in the status
//     line) and takes no press for its first 0.5 s; pressed then, that profile is taken out of every stage - moved into a
//     backup folder, never deleted (ProfileFiles.h) - and the button turns into Undo while the panel stays open (again no
//     press for its first 0.5 s: a double click never clears and undoes)
// It closes on the x, Esc (while a Clear asks, Esc only takes the question back), the panel key, and at once on a game
// menu / the pause, the scene's end, a load, posing switched off, a fault (PanelBlocks; main.cpp).
//
// Everything here is in screen pixels (y down), the points' projector's space. Free of game types: the layout, hit-
// testing, the state machine, the view (what each of the panel's fixed slots shows), the plugin's own letters (the
// fallback when the game's font can't be had) and PanelCanvas, which lays a view into a movie through an Api (main.cpp:
// the points menu's movie; any other movie that implements the Api works the same).
//
// main.cpp's side, once a frame while the panel is open (PanelFrame, after the points' EndFrame, before Publish):
//   TakeCommands(): kSelect -> the profile in use (Alt+C's messages); kSave -> the save key's save into that profile +
//   SaveDone(...); kClear -> ClearProfileFiles + ClearDone(...) - only when PanelBlocks(world) gives no reason; kUndo ->
//   UndoClear + UndoDone(...); kClose -> g_panelDrop = true; then close when PanelBlocks(world) gives a reason or
//   PanelDrawWatch says nothing of it was drawn (Hide(), g_panelDrop = true, a log line); else g_panelBeatMs = now,
//   SetModel(the profile in use, cfg.profiles, the player's stage and its 5 slots), Tick(dt, W, H). Publish:
//   BuildPanelView(panel, SP_TITLE, CursorItem(panel.Cursor(), H, style, false), own letters, panelStyle, view) next to
//   the points' frame.
#pragma once

#include "PoseMath.h"   // V2
#include "UiCanvas.h"   // UiShape / ItemShapes / OverlayItem / UiRect: the cursor looks exactly like the points' cursor

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace SP
{
    // ------------------------------------------------------------------------------------------------ elements
    enum class PanelEl : std::uint8_t
    {
        kNone,
        kClose,
        kOff,
        kSlot1,
        kSlot2,
        kSlot3,
        kSlot4,
        kSlot5,
        kSave1,    // "Save" above each profile
        kSave2,
        kSave3,
        kSave4,
        kSave5,
        kClear1,   // "Clear" under each profile: "Sure?" while it asks, "Undo" after it cleared
        kClear2,
        kClear3,
        kClear4,
        kClear5,
        kCount
    };
    constexpr int     kPanelEls = int(PanelEl::kCount);
    constexpr int     SlotOf(PanelEl e) { return e >= PanelEl::kOff && e <= PanelEl::kSlot5 ? int(e) - int(PanelEl::kOff) : -1; }   // 0 off, 1..5
    constexpr PanelEl SlotEl(int a_profile) { return PanelEl(int(PanelEl::kOff) + a_profile); }
    constexpr int     SaveOf(PanelEl e) { return e >= PanelEl::kSave1 && e <= PanelEl::kSave5 ? int(e) - int(PanelEl::kSave1) + 1 : 0; }      // 1..5
    constexpr PanelEl SaveEl(int a_profile) { return PanelEl(int(PanelEl::kSave1) + a_profile - 1); }
    constexpr int     ClearOf(PanelEl e) { return e >= PanelEl::kClear1 && e <= PanelEl::kClear5 ? int(e) - int(PanelEl::kClear1) + 1 : 0; }   // 1..5
    constexpr PanelEl ClearEl(int a_profile) { return PanelEl(int(PanelEl::kClear1) + a_profile - 1); }

    struct PanelRect
    {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        bool  Has(const V2& p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
        V2    Centre() const { return { x + w * 0.5f, y + h * 0.5f }; }
        bool  Overlaps(const PanelRect& o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
        bool  Inside(const PanelRect& o) const { return x >= o.x && y >= o.y && x + w <= o.x + o.w && y + h <= o.y + o.h; }
    };

    // ------------------------------------------------------------------------------------------------ layout
    // in panel units: pixels at a 720-pixel-high screen (the movie's stage height); x screen height / 720 x the scale
    namespace PanelUnits
    {
        constexpr float kPad = 10, kGap = 6, kTitleH = 20, kTitleGap = 4, kStatusH = 16, kSlotH = 28;
        constexpr float kOffW = 40, kSlotW = 32, kSlotGap = 5, kRowW = kOffW + 5 * kSlotW + 5 * kSlotGap;   // 225
        constexpr float kSmallH = 16, kSmallGap = 3;   // the Save row over the profiles, the Clear row under them
        constexpr float kClose = 16;
        constexpr float kMarginRight = 24, kTop = 140;   // the panel's top-right corner, from the screen's right edge / top
        constexpr float kTitleSize = 15, kStatusSize = 12, kLabelSize = 13, kSmallSize = 10;
        constexpr float kMarkR = 2.2f;                   // the "saved here" dot
        constexpr float kCorner = 4;                     // rounded corners
        constexpr float kWidth = 2 * kPad + kRowW;       // 245
        constexpr float kHeight = kPad + kTitleH + kTitleGap + kStatusH + kGap + kSmallH + kSmallGap + kSlotH + kSmallGap + kSmallH + kPad;   // 132
    }

    struct PanelLayout
    {
        float                            unit = 1.0f;   // pixels per panel unit
        PanelRect                        panel, title, status;
        std::array<PanelRect, kPanelEls> el{};
        std::array<bool, kPanelEls>      shown{};
    };

    inline float SnapPx(float v) { return std::floor(v + 0.5f); }

    // where everything is - the same whatever the panel is doing (nothing moves under the cursor). Save sits over its
    // profile, Clear under it, both as wide as it
    inline PanelLayout LayoutPanel(float a_w, float a_h, float a_scale)
    {
        using namespace PanelUnits;
        PanelLayout L;
        const float u = std::max(0.25f, a_h / 720.0f * std::clamp(a_scale, 0.5f, 3.0f));
        L.unit = u;
        auto R = [&](float x, float y, float w, float h) { return PanelRect{ SnapPx(x), SnapPx(y), SnapPx(x + w) - SnapPx(x), SnapPx(y + h) - SnapPx(y) }; };
        const float w = kWidth * u, h = kHeight * u;
        // (on screen whatever the scale: a panel too tall for its place moves up)
        const float px = std::max(0.0f, a_w - kMarginRight * u - w), py = std::max(0.0f, std::min(kTop * u, a_h - h - kPad * u));
        L.panel = R(px, py, w, h);
        const float x0 = px + kPad * u;
        float       y = py + kPad * u;
        L.title = R(x0, y, (kRowW - kClose - 4) * u, kTitleH * u);
        L.el[int(PanelEl::kClose)] = R(px + w - (kPad + kClose) * u, y + (kTitleH - kClose) * 0.5f * u, kClose * u, kClose * u);
        y += (kTitleH + kTitleGap) * u;
        L.status = R(x0, y, kRowW * u, kStatusH * u);
        y += (kStatusH + kGap) * u;
        const float ySave = y, ySlot = y + (kSmallH + kSmallGap) * u, yClear = ySlot + (kSlotH + kSmallGap) * u;
        L.el[int(PanelEl::kOff)] = R(x0, ySlot, kOffW * u, kSlotH * u);
        float x = x0 + (kOffW + kSlotGap) * u;
        for (int s = 1; s <= 5; ++s, x += (kSlotW + kSlotGap) * u) {
            L.el[int(SlotEl(s))] = R(x, ySlot, kSlotW * u, kSlotH * u);
            L.el[int(SaveEl(s))] = R(x, ySave, kSlotW * u, kSmallH * u);
            L.el[int(ClearEl(s))] = R(x, yClear, kSlotW * u, kSmallH * u);
        }
        for (int e = int(PanelEl::kClose); e < kPanelEls; ++e) L.shown[e] = true;
        return L;
    }

    // the element under a pixel (kNone: a gap, a label, outside the panel)
    inline PanelEl HitTest(const PanelLayout& a_l, const V2& a_p)
    {
        if (!a_l.panel.Has(a_p)) return PanelEl::kNone;
        for (int e = 1; e < kPanelEls; ++e)
            if (a_l.shown[e] && a_l.el[e].Has(a_p)) return PanelEl(e);
        return PanelEl::kNone;
    }

    // ------------------------------------------------------------------------------------------------ when it can be up
    struct PanelWorld   // main.cpp, every frame
    {
        bool posingOn = true;     // posing on (the MCM / ini) and the input hook in
        bool inScene = true;      // the player is in a scene (PlayerInScene - not g_inScene, which a stage change can
                                  // blank for a frame)
        bool blocked = false;     // a game menu / the pause (MenuBlocks)
        bool menusShown = true;   // the game draws its menus (with them hidden the panel couldn't be seen)
        bool uiMenuOk = true;     // the points menu could be loaded and never faulted (g_uiMenuState < 2)
        bool panelOk = true;      // the panel never faulted this session (g_panelUiState != 3)
        bool faulted = false;     // g_faulted
        bool anywhere = false;    // kPanelAnywhere (InputRoute.h)
    };
    // why the panel can't be up now (nullptr: it can) - it closes at once for any of these, and g_panelReady is "nullptr"
    inline const char* PanelBlocks(const PanelWorld& w)
    {
        if (w.faulted) return "a fault";
        if (!w.posingOn) return "posing is off";
        if (w.blocked) return "a game menu is open";
        if (!w.inScene && !w.anywhere) return "the scene is over";
        if (!w.uiMenuOk) return "the UI menu can't be had";
        if (!w.panelOk) return "it faulted earlier this session";
        if (!w.menusShown) return "the game's menus are hidden";
        return nullptr;
    }

    // an open panel nothing of which reaches the screen (the points menu not there, its movie refusing the panel's
    // clip) would hold the mouse and Esc unseen: main.cpp closes it. Open() when it opens, Frame() once a frame while it
    // is open, both with GetTickCount() and the count of open panels the UI menu has laid into its movie (g_panelDraws);
    // true = close it now. It takes kFrames frames AND kMs without a draw - one long frame (a hitch) is never enough
    struct PanelDrawWatch
    {
        static constexpr int           kFrames = 30;
        static constexpr std::uint32_t kMs = 1000;
        std::uint32_t                  since = 0, seen = 0;   // the last draw seen (or the open), the count then
        int                            frames = 0;            // frames since then

        void Open(std::uint32_t a_nowMs, std::uint32_t a_draws) { since = a_nowMs, seen = a_draws, frames = 0; }
        bool Frame(std::uint32_t a_nowMs, std::uint32_t a_draws)
        {
            if (a_draws != seen) {
                since = a_nowMs, seen = a_draws, frames = 0;
                return false;
            }
            ++frames;
            return frames >= kFrames && std::int32_t(a_nowMs - since) >= std::int32_t(kMs);
        }
    };

    // ------------------------------------------------------------------------------------------------ the state
    struct PanelModel   // what the plugin tells the panel every frame
    {
        int                 profile = 0;          // in use: 0 off, 1..5
        bool                profilesOn = true;    // the MCM's "Saved profiles"
        bool                stageKnown = false;   // the player's scene has a stage: the dots mean something, Save saves it
        std::array<bool, 5> saved{};              // that stage holds something in profile i + 1
    };

    enum class PanelAction : std::uint8_t
    {
        kSelect,   // profile = 0 .. 5
        kSave,     // profile = 1 .. 5: the save key's save into it, then it is in use
        kClear,    // profile = 1 .. 5: taken out of every stage
        kUndo,     // profile = 1 .. 5: its clear undone
        kClose     // closed on the panel itself (the x, Esc) - main.cpp tells the input hook (g_panelDrop)
    };
    struct PanelCommand
    {
        PanelAction what = PanelAction::kSelect;
        int         profile = 0;
    };

    // a profile's Clear button
    enum class ClearStep : std::uint8_t
    {
        kIdle,       // "Clear"
        kAsk,        // "Sure?" in red, for askTime - no press for its first armDelay
        kClearing,   // asked for (ClearDone answers)
        kCleared,    // "Undo" - no press for its first armDelay
        kUndoing     // asked for (UndoDone answers)
    };

    // what the plugin made of a kSave (main.cpp ProfileSaveInto)
    enum class PanelSaved : std::uint8_t
    {
        kSaved,     // what is locked is in the profile now
        kEmptied,   // nothing was locked: the profile is empty for this stage (the save key's way)
        kNoStage,   // nobody posable is in a scene stage
        kNotYet,    // the stage isn't known yet (SexLab P+ names it a moment after it starts)
        kFailed,    // the file couldn't be written
        kOff,       // saved profiles are off in the MCM
        kNothing    // the panel's Save with nothing locked: the profile kept as it was (emptying it is Clear's)
    };

    struct PanelSettings
    {
        float scale = 1.0f;         // the panel's size (x screen height / 720)
        float cursorSpeed = 1.0f;   // mouse counts -> pixels (x screen height / 1080: the points' cursor's)
        float armDelay = 0.5f;      // s a Clear's "Sure?" and its Undo take no press
        float askTime = 4.0f;       // s a Clear asks before it turns back
        float noteTime = 4.0f;      // s a result line ("Profile 2 restored") shows
    };

    inline std::string PanelStages(int a_n) { return std::to_string(a_n) + (a_n == 1 ? " stage" : " stages"); }

    class Panel
    {
    public:
        PanelSettings cfg;

        bool               Open() const { return open_; }
        V2                 Cursor() const { return cursor_; }
        PanelEl            Hovered() const { return hovered_; }
        PanelEl            Pressed() const { return pressed_; }
        const PanelLayout& Layout() const { return layout_; }
        const PanelModel&  Model() const { return model_; }
        float              Width() const { return w_; }
        float              Height() const { return h_; }
        // a profile's Clear button (1..5)
        ClearStep Clearing(int a_profile) const { return InRange(a_profile) ? clear_[std::size_t(a_profile - 1)] : ClearStep::kIdle; }
        // the profile whose Clear asks now (0: none)
        int Asking() const { return ask_; }

        // opens (a_cursor: where the points' cursor was; else it starts on the profile in use)
        void Show(float a_w, float a_h, const PanelModel& a_m, const V2* a_cursor = nullptr)
        {
            open_ = true, pressed_ = PanelEl::kNone;
            cmds_.clear(), note_.clear(), noteFor_ = 0.0f;
            clear_.fill(ClearStep::kIdle), armFor_.fill(0.0f), ask_ = 0, askFor_ = 0.0f;
            w_ = std::max(1.0f, a_w), h_ = std::max(1.0f, a_h), model_ = a_m;
            model_.profile = std::clamp(model_.profile, 0, 5);
            Relayout();
            cursor_ = Clamp(a_cursor ? *a_cursor : layout_.el[int(SlotEl(model_.profile))].Centre());
            Hover();
        }
        // closed from outside (the panel key, a game menu, the scene's end, a load ...): no command. A question and an
        // Undo go with it
        void Hide()
        {
            open_ = false, pressed_ = hovered_ = PanelEl::kNone;
            clear_.fill(ClearStep::kIdle), armFor_.fill(0.0f), ask_ = 0, askFor_ = 0.0f;
        }

        void SetModel(const PanelModel& a_m)
        {
            model_ = a_m;
            model_.profile = std::clamp(model_.profile, 0, 5);
        }
        void Move(float a_dx, float a_dy)
        {
            if (!open_) return;
            const float k = cfg.cursorSpeed * h_ / 1080.0f;
            cursor_ = Clamp(cursor_ + V2{ a_dx * k, a_dy * k });
            Hover();
        }
        // the left button: a press on an element that can be used now, released on the same element, uses it. A
        // release without a press of the panel's (a button held while it opened) does nothing; right / middle nothing.
        // A press anywhere but on the Clear that asks takes its question back
        void Button(int a_button, bool a_down)
        {
            if (!open_ || a_button != 0) return;
            if (a_down) {
                if (ask_ && hovered_ != ClearEl(ask_)) EndAsk();
                pressed_ = Usable(hovered_) ? hovered_ : PanelEl::kNone;
                return;
            }
            const PanelEl e = std::exchange(pressed_, PanelEl::kNone);
            if (e != PanelEl::kNone && e == hovered_ && Usable(e)) Use(e);
        }
        // Esc: a Clear's question goes back; otherwise the panel closes
        void Esc()
        {
            if (!open_) return;
            if (ask_) return EndAsk();
            Close();
        }
        // every frame: the screen's size (a resize lays it out anew), the timers
        void Tick(float a_dt, float a_w, float a_h)
        {
            if (!open_) return;
            const float dt = std::isfinite(a_dt) ? std::max(0.0f, a_dt) : 0.0f;
            for (auto& a : armFor_) a = std::max(0.0f, a - dt);
            if (ask_ && (askFor_ -= dt) <= 0.0f) EndAsk();
            if (noteFor_ > 0.0f && (noteFor_ -= dt) <= 0.0f) note_.clear();
            if (a_w != w_ || a_h != h_) {
                w_ = std::max(1.0f, a_w), h_ = std::max(1.0f, a_h);
                Relayout();
                cursor_ = Clamp(cursor_);
            }
            Hover();
        }
        // what the plugin made of a kSave into a_profile: a line saying so; saved, that profile is lit at once (the
        // plugin's model confirms it next frame)
        void SaveDone(int a_profile, PanelSaved a_what)
        {
            if (!InRange(a_profile)) return;
            const std::string n = std::to_string(a_profile);
            switch (a_what) {
            case PanelSaved::kSaved: SetNote("Saved to profile " + n); break;
            case PanelSaved::kEmptied: SetNote("Profile " + n + " emptied for this stage"); break;
            case PanelSaved::kFailed: SetNote("Could not save, see the log"); break;
            case PanelSaved::kNoStage: return SetNote("No scene stage to save");
            case PanelSaved::kNotYet: return SetNote("This stage is not known yet");
            case PanelSaved::kOff: return SetNote("Saved profiles are off in the MCM");
            case PanelSaved::kNothing: return SetNote("Nothing locked to save");
            }
            model_.profile = a_profile;
        }
        // ... of a kClear (ClearResult's cleared / failed): cleared somewhere - Undo; nothing - back to Clear with a line
        // saying why
        void ClearDone(int a_profile, int a_cleared, int a_failed)
        {
            if (!InRange(a_profile) || clear_[std::size_t(a_profile - 1)] != ClearStep::kClearing) return;
            const std::size_t i = std::size_t(a_profile - 1);
            const std::string n = std::to_string(a_profile);
            if (a_cleared > 0) {
                clear_[i] = ClearStep::kCleared, armFor_[i] = cfg.armDelay;
                SetNote("Profile " + n + " cleared in " +
                        (a_failed > 0 ? std::to_string(a_cleared) + " of " + PanelStages(a_cleared + a_failed) : PanelStages(a_cleared)));
            } else {
                clear_[i] = ClearStep::kIdle;
                SetNote(a_failed > 0 ? "Could not clear, see the log" : "Nothing saved in profile " + n);
            }
        }
        // ... of a kUndo (UndoResult's back / kept / failed): Clear again
        void UndoDone(int a_profile, int a_back, int a_kept, int a_failed)
        {
            (void)a_back;
            if (!InRange(a_profile) || clear_[std::size_t(a_profile - 1)] != ClearStep::kUndoing) return;
            clear_[std::size_t(a_profile - 1)] = ClearStep::kIdle;
            SetNote(a_failed > 0 ? "Undo failed, see the log" : a_kept > 0 ? "Restored, newer saves kept" : "Profile " + std::to_string(a_profile) + " restored");
        }
        std::vector<PanelCommand> TakeCommands() { return std::exchange(cmds_, {}); }

        // the status line
        std::string Status() const
        {
            if (ask_) return "Clear profile " + std::to_string(ask_) + " in every stage?";
            for (int s = 1; s <= 5; ++s)
                if (clear_[std::size_t(s - 1)] == ClearStep::kClearing) return "Clearing profile " + std::to_string(s);   // (until the plugin answers)
            if (!note_.empty()) return note_;
            if (!model_.profilesOn) return "Saved profiles are off in the MCM";
            if (model_.profile == 0) return "Profiles off";
            if (model_.stageKnown && !model_.saved[std::size_t(model_.profile - 1)]) return "Profile " + std::to_string(model_.profile) + ", nothing saved here";
            return "Profile " + std::to_string(model_.profile) + " in use";
        }
        // the element can be used now
        bool Usable(PanelEl e) const
        {
            if (e == PanelEl::kNone || int(e) >= kPanelEls || !layout_.shown[int(e)]) return false;
            if (const int s = SlotOf(e); s >= 0) return model_.profilesOn && s != model_.profile;
            if (SaveOf(e) > 0) return model_.profilesOn && model_.stageKnown;
            if (const int s = ClearOf(e); s > 0) {
                switch (clear_[std::size_t(s - 1)]) {
                case ClearStep::kIdle: return true;   // (the files are there with saved profiles off too)
                case ClearStep::kAsk:
                case ClearStep::kCleared: return armFor_[std::size_t(s - 1)] <= 0.0f;
                default: return false;
                }
            }
            return true;
        }
        // a Clear that asks / an Undo takes a press now (false in its first armDelay)
        bool Armed(int a_profile) const { return InRange(a_profile) && armFor_[std::size_t(a_profile - 1)] <= 0.0f; }
        // a button's text
        std::string Label(PanelEl e) const;

    private:
        bool                      open_ = false;
        PanelLayout               layout_;
        PanelModel                model_;
        V2                        cursor_;
        PanelEl                   hovered_ = PanelEl::kNone, pressed_ = PanelEl::kNone;
        float                     w_ = 1920.0f, h_ = 1080.0f;
        std::vector<PanelCommand> cmds_;
        std::array<ClearStep, 5>  clear_{};
        std::array<float, 5>      armFor_{};   // s until that Clear's "Sure?" / Undo takes a press
        int                       ask_ = 0;    // the Clear that asks (0: none)
        float                     askFor_ = 0.0f;
        std::string               note_;
        float                     noteFor_ = 0.0f;

        static bool InRange(int a_profile) { return a_profile >= 1 && a_profile <= 5; }
        V2          Clamp(const V2& p) const { return { std::clamp(p.x, 0.0f, w_), std::clamp(p.y, 0.0f, h_) }; }
        void        Relayout() { layout_ = LayoutPanel(w_, h_, cfg.scale); }
        void        Hover() { hovered_ = open_ ? HitTest(layout_, cursor_) : PanelEl::kNone; }
        void        SetNote(std::string a_s) { note_ = std::move(a_s), noteFor_ = cfg.noteTime; }
        // the question taken back (its press too, if one is down on it)
        void EndAsk()
        {
            if (!ask_) return;
            clear_[std::size_t(ask_ - 1)] = ClearStep::kIdle;
            if (pressed_ == ClearEl(ask_)) pressed_ = PanelEl::kNone;
            ask_ = 0, askFor_ = 0.0f;
        }
        void Close()
        {
            Hide();
            cmds_.push_back({ PanelAction::kClose });
        }
        void Use(PanelEl e)
        {
            if (const int s = SlotOf(e); s >= 0) {
                cmds_.push_back({ PanelAction::kSelect, s });
                model_.profile = s;   // (lit at once; the plugin's model confirms it next frame)
                note_.clear();
                return;
            }
            if (const int s = SaveOf(e); s > 0) {
                cmds_.push_back({ PanelAction::kSave, s });
                note_.clear();
                return;
            }
            if (const int s = ClearOf(e); s > 0) {
                const std::size_t i = std::size_t(s - 1);
                switch (clear_[i]) {
                case ClearStep::kIdle:
                    EndAsk();   // (one question at a time)
                    clear_[i] = ClearStep::kAsk, ask_ = s, askFor_ = cfg.askTime, armFor_[i] = cfg.armDelay;
                    note_.clear();
                    return;
                case ClearStep::kAsk:
                    cmds_.push_back({ PanelAction::kClear, s });
                    clear_[i] = ClearStep::kClearing, ask_ = 0, askFor_ = 0.0f;
                    note_.clear();
                    return;
                case ClearStep::kCleared:
                    cmds_.push_back({ PanelAction::kUndo, s });
                    clear_[i] = ClearStep::kUndoing;
                    note_.clear();
                    return;
                default:
                    return;
                }
            }
            if (e == PanelEl::kClose) Close();
        }
    };

    inline std::string PanelLabel(PanelEl e, ClearStep a_step = ClearStep::kIdle)
    {
        if (e == PanelEl::kOff) return "Off";
        if (const int s = SlotOf(e); s > 0) return std::to_string(s);
        if (SaveOf(e) > 0) return "Save";
        if (ClearOf(e) > 0) return a_step == ClearStep::kAsk ? "Sure?" : a_step == ClearStep::kCleared || a_step == ClearStep::kUndoing ? "Undo" : "Clear";
        return {};
    }
    inline std::string Panel::Label(PanelEl e) const { return PanelLabel(e, Clearing(ClearOf(e))); }

    // ------------------------------------------------------------------------------------------------ own letters
    // The plugin's own letters, drawn for this panel (no font file): capitals, digits and a few marks, each a few
    // strokes on a grid 8 wide and 12 high (base line at 0, capitals 12 high), coordinates as one character each
    // (0-9, then A = 10, B = 11, C = 12; '-' = -2). Used when the game's font can't be had (or the ini asks for them).
    // Lower case is drawn as capitals.
    namespace OwnLetters
    {
        struct Glyph
        {
            char        c;
            const char* path;   // strokes separated by '|', points by ' ' as "xy"
        };
        // clang-format off
        inline constexpr Glyph kGlyphs[] = {
            { 'A', "00 4C 80|26 66" },
            { 'B', "00 0C 6C 8A 88 66 06|66 84 82 60 00" },
            { 'C', "8A 6C 2C 0A 02 20 60 82" },
            { 'D', "00 0C 4C 88 84 40 00" },
            { 'E', "8C 0C 00 80|06 66" },
            { 'F', "8C 0C 00|06 66" },
            { 'G', "8A 6C 2C 0A 02 20 60 82 86 46" },
            { 'H', "00 0C|80 8C|06 86" },
            { 'I', "2C 6C|4C 40|20 60" },
            { 'J', "8C 82 60 20 02" },
            { 'K', "00 0C|8C 04|26 80" },
            { 'L', "0C 00 80" },
            { 'M', "00 0C 46 8C 80" },
            { 'N', "00 0C 80 8C" },
            { 'O', "20 02 0A 2C 6C 8A 82 60 20" },
            { 'P', "00 0C 6C 8A 88 66 06" },
            { 'Q', "20 02 0A 2C 6C 8A 82 60 20|54 80" },
            { 'R', "00 0C 6C 8A 88 66 06|46 80" },
            { 'S', "8A 6C 2C 0A 08 26 66 84 82 60 20 02" },
            { 'T', "0C 8C|4C 40" },
            { 'U', "0C 02 20 60 82 8C" },
            { 'V', "0C 40 8C" },
            { 'W', "0C 20 48 60 8C" },
            { 'X', "00 8C|0C 80" },
            { 'Y', "0C 46 8C|46 40" },
            { 'Z', "0C 8C 00 80" },
            { '0', "20 02 0A 2C 6C 8A 82 60 20|22 6A" },
            { '1', "2A 4C 40|20 60" },
            { '2', "0A 2C 6C 8A 88 00 80" },
            { '3', "0A 2C 6C 8A 88 66 26|66 84 82 60 20 02" },
            { '4', "60 6C 04 84" },
            { '5', "8C 0C 06 66 84 82 60 00" },
            { '6', "8A 6C 2C 0A 02 20 60 82 84 66 06" },
            { '7', "0C 8C 20" },
            { '8', "26 08 0A 2C 6C 8A 88 66 26 04 02 20 60 82 84 66" },
            { '9', "86 26 08 0A 2C 6C 8A 82 60 20 02" },
            { '.', "40 41" },
            { ',', "41 3-" },
            { '?', "0A 2C 6C 8A 88 44 43|40 41" },
            { '!', "4C 44|40 41" },
            { '-', "26 66" },
            { ':', "48 49|42 43" },
            { '\'', "4C 49" },
        };
        // clang-format on
        constexpr float kAdvance = 11.0f;   // grid units per character (8 wide + 3 apart)
        constexpr float kSpace = 7.0f;      // a space
        constexpr float kCap = 12.0f;       // capital height in grid units

        inline float Coord(char c) { return c == '-' ? -2.0f : c <= '9' ? float(c - '0') : float(c - 'A' + 10); }
        inline const Glyph* Find(char c)
        {
            if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
            for (const auto& g : kGlyphs)
                if (g.c == c) return &g;
            return nullptr;
        }
        inline bool Has(char c) { return c == ' ' || Find(c) != nullptr; }
        // a string's width in grid units
        inline float Width(std::string_view a_s)
        {
            float w = 0.0f;
            for (char c : a_s) w += c == ' ' ? kSpace : kAdvance;
            return a_s.empty() ? 0.0f : w - (kAdvance - 8.0f);
        }
        // a string as strokes in pixels: capitals a_capPx high, laid in a_r (align 0 left, 1 centre, 2 right),
        // vertically centred; shrunk to fit a_r's width. Returns the size used (pixels per grid unit)
        inline float Strokes(std::string_view a_s, const PanelRect& a_r, float a_capPx, int a_align, std::vector<std::vector<V2>>& a_out)
        {
            float       k = a_capPx / kCap;
            const float w = Width(a_s);
            if (w * k > a_r.w && w > 0.0f) k = a_r.w / w;
            float       x = a_r.x + (a_align == 1 ? (a_r.w - w * k) * 0.5f : a_align == 2 ? a_r.w - w * k : 0.0f);
            const float base = a_r.y + (a_r.h + kCap * k) * 0.5f;   // (y down: the base line under the middle)
            for (char c : a_s) {
                if (c == ' ') {
                    x += kSpace * k;
                    continue;
                }
                if (const Glyph* g = Find(c)) {
                    std::vector<V2> line;
                    for (const char* p = g->path;; ++p) {
                        if (*p == '|' || *p == 0) {
                            if (line.size() >= 2) a_out.push_back(line);
                            line.clear();
                            if (*p == 0) break;
                            continue;
                        }
                        if (*p == ' ') continue;
                        line.push_back({ x + Coord(p[0]) * k, base - Coord(p[1]) * k });
                        ++p;
                    }
                }
                x += kAdvance * k;
            }
            return k;
        }
    }

    // ------------------------------------------------------------------------------------------------ the view
    // The panel's slots - fixed, back to front (a later slot draws over an earlier one): each slot is one clip (shapes)
    // or one text field, so a change draws only that slot again
    enum PanelSlot : int
    {
        kPsBack,
        kPsTitle,
        kPsStatus,
        kPsBox0,                           // + element: each button's box (kClose .. kClear5)
        kPsLabel0 = kPsBox0 + kPanelEls,   // + element: each button's label (the x is strokes in its box)
        kPsMark1 = kPsLabel0 + kPanelEls,  // + 0..4: the "saved here" dots
        kPsCursor = kPsMark1 + 5,
        kPanelSlots
    };

    struct PanelBox   // a rounded rectangle: filled, outlined (line 0 alpha: no outline)
    {
        PanelRect     r;
        std::uint32_t fill = 0, line = 0;   // 0xRRGGBB
        float         fillA = 0.0f, lineA = 0.0f, lineW = 1.0f, corner = 0.0f;   // alphas 0..1; pixels
    };
    struct PanelStroke   // an open polyline
    {
        std::vector<V2> pts;
        std::uint32_t   rgb = 0xFFFFFF;
        float           alpha = 1.0f, width = 1.0f;
    };
    struct PanelDraw
    {
        enum Kind : std::uint8_t
        {
            kHidden,
            kShapes,
            kText
        };
        Kind kind = kHidden;
        // shapes, in pixels of the panel's container, relative to the clip's origin (x, y)
        std::vector<PanelBox>    boxes;
        std::vector<PanelStroke> strokes;
        std::vector<UiShape>     circles;   // the cursor: discs / rings round the origin, radius and width x circleR
        float                    circleR = 0.0f;
        // a text field: at r, font size in pixels, colour, align 0 left / 1 centre / 2 right, weight 0 normal / 1 medium
        PanelRect     r;
        std::string   text;
        float         size = 12.0f;
        std::uint32_t rgb = 0xFFFFFF;
        float         alpha = 1.0f;
        std::uint8_t  align = 0, weight = 0;
        // where the clip goes (shapes; a text field sits at r)
        float x = 0.0f, y = 0.0f;

        // the look (everything but x, y): the same key = nothing to draw again
        std::uint64_t Key() const
        {
            std::uint64_t h = 1469598103934665603ull;
            auto          mix = [&](std::uint64_t v) { h ^= v, h *= 1099511628211ull; };
            auto          f = [&](float v) { mix(std::uint64_t(std::int64_t(std::lround(v * 100.0f)))); };
            mix(kind);
            for (auto& b : boxes) f(b.r.x), f(b.r.y), f(b.r.w), f(b.r.h), mix(b.fill), mix(b.line), f(b.fillA), f(b.lineA), f(b.lineW), f(b.corner);
            mix(0xB0);
            for (auto& s : strokes) {
                for (auto& p : s.pts) f(p.x), f(p.y);
                mix(s.rgb), f(s.alpha), f(s.width), mix(0x51);
            }
            for (auto& c : circles) mix(c.kind), f(c.radius), f(c.width), mix(c.rgb), f(c.alpha);
            f(circleR);
            if (kind == kText) {
                f(r.x), f(r.y), f(r.w), f(r.h), f(size), mix(rgb), f(alpha), mix(align), mix(weight);
                for (unsigned char c : text) mix(c);
            }
            return h;
        }
    };
    struct PanelView
    {
        bool                               open = false;
        std::array<PanelDraw, kPanelSlots> slots{};
    };

    // the colours (0xRRGGBB): the dark box, the profile in use in the torso points' gold, a Clear that asks in red
    struct PanelStyle
    {
        std::uint32_t back = 0x101012, edge = 0xFFFFFF, text = 0xFFFFFF, dim = 0xC8C8C8, gold = 0xFFD64D, red = 0xE04848, dark = 0x101012;
        float         backA = 0.72f, edgeA = 0.22f;
        float         cursorScale = 1.0f;   // the points' UI size (UiPointScale): the panel's cursor as big as theirs
    };

    // what to draw this frame. a_title: the plugin's title; a_cursor: the points' cursor look (Style.h CursorItem) at
    // the panel's cursor; a_ownLetters: the texts as strokes instead of the game's font
    inline void BuildPanelView(const Panel& a_p, std::string_view a_title, const OverlayItem& a_cursor, bool a_ownLetters, const PanelStyle& a_st, PanelView& a_out)
    {
        using namespace PanelUnits;
        a_out = PanelView{};
        if (!a_p.Open()) return;
        a_out.open = true;
        const auto& L = a_p.Layout();
        const float u = L.unit;
        auto text = [&](int a_slot, const PanelRect& r, std::string s, float size, std::uint32_t rgb, float alpha, std::uint8_t align, std::uint8_t weight) {
            auto& d = a_out.slots[std::size_t(a_slot)];
            if (a_ownLetters) {
                d.kind = PanelDraw::kShapes;
                std::vector<std::vector<V2>> lines;
                const float k = OwnLetters::Strokes(s, r, size * u * 0.62f, align, lines);
                for (auto& l : lines) d.strokes.push_back({ std::move(l), rgb, alpha, std::max(1.0f, k * 1.25f) });
            } else {
                d.kind = PanelDraw::kText;
                d.r = r, d.text = std::move(s), d.size = size * u, d.rgb = rgb, d.alpha = alpha, d.align = align, d.weight = weight;
            }
        };
        // the box
        {
            auto& d = a_out.slots[kPsBack];
            d.kind = PanelDraw::kShapes;
            d.boxes.push_back({ L.panel, a_st.back, a_st.edge, a_st.backA, a_st.edgeA, std::max(1.0f, u), kCorner * u });
        }
        text(kPsTitle, L.title, std::string(a_title), kTitleSize, a_st.text, 1.0f, 0, 1);
        text(kPsStatus, L.status, a_p.Status(), kStatusSize, a_st.dim, 1.0f, 0, 0);
        // the buttons
        const auto& m = a_p.Model();
        for (int e = int(PanelEl::kClose); e < kPanelEls; ++e) {
            if (!L.shown[std::size_t(e)]) continue;
            const PanelEl el = PanelEl(e);
            const auto&   r = L.el[std::size_t(e)];
            const bool    hover = a_p.Hovered() == el, down = hover && a_p.Pressed() == el, usable = a_p.Usable(el);
            const bool    inUse = SlotOf(el) >= 0 && SlotOf(el) == m.profile;
            const bool    lesser = SaveOf(el) > 0 || ClearOf(el) > 0;   // (Save / Clear: the small buttons)
            const bool    danger = ClearOf(el) > 0 && a_p.Clearing(ClearOf(el)) == ClearStep::kAsk;
            auto&         d = a_out.slots[std::size_t(kPsBox0 + e)];
            d.kind = PanelDraw::kShapes;
            PanelBox b{ r, 0xFFFFFF, 0xFFFFFF, lesser ? 0.06f : 0.08f, lesser ? 0.2f : 0.25f, std::max(1.0f, u), 3.0f * u };
            if (el == PanelEl::kClose) b.fillA = hover ? 0.18f : 0.0f, b.lineA = 0.0f;
            if (inUse) b.fill = a_st.gold, b.fillA = m.profilesOn ? 0.85f : 0.3f, b.line = a_st.gold, b.lineA = 0.9f;
            if (danger) b.fill = a_st.red, b.fillA = usable ? 0.55f : 0.2f, b.line = a_st.red, b.lineA = 0.9f;
            if (usable && hover) b.fillA = std::min(1.0f, b.fillA + (down ? 0.25f : 0.12f)), b.lineA = std::min(1.0f, b.lineA + 0.4f);
            if (!usable && !inUse && !danger && el != PanelEl::kClose) b.fillA *= 0.5f, b.lineA *= 0.5f;
            d.boxes.push_back(b);
            if (el == PanelEl::kClose) {   // the x: two strokes
                const float i = r.w * 0.3f;
                const float a = hover ? 1.0f : 0.75f;
                d.strokes.push_back({ { { r.x + i, r.y + i }, { r.x + r.w - i, r.y + r.h - i } }, a_st.text, a, std::max(1.0f, 1.6f * u) });
                d.strokes.push_back({ { { r.x + r.w - i, r.y + i }, { r.x + i, r.y + r.h - i } }, a_st.text, a, std::max(1.0f, 1.6f * u) });
                continue;
            }
            const std::uint32_t c = inUse ? a_st.dark : a_st.text;
            const float         alpha = usable || inUse || danger ? 1.0f : 0.4f;
            text(kPsLabel0 + e, r, a_p.Label(el), lesser ? kSmallSize : kLabelSize, c, alpha, 1, 1);
        }
        // the dots: what this stage holds
        if (m.stageKnown)
            for (int s = 1; s <= 5; ++s) {
                if (!m.saved[std::size_t(s - 1)]) continue;
                const auto& r = L.el[std::size_t(int(SlotEl(s)))];
                auto&       d = a_out.slots[std::size_t(kPsMark1 + s - 1)];
                d.kind = PanelDraw::kShapes;
                const float rr = kMarkR * u;
                d.boxes.push_back(
                    { PanelRect{ r.x + r.w * 0.5f - rr, r.y + r.h - 2.5f * u - 2 * rr, 2 * rr, 2 * rr }, s == m.profile ? a_st.dark : a_st.gold, 0, 0.9f, 0.0f, 0.0f, rr });
            }
        // the cursor: the points' own look
        {
            auto& d = a_out.slots[kPsCursor];
            d.kind = PanelDraw::kShapes;
            ItemShapes(a_cursor, d.circles);
            d.circleR = a_cursor.r * a_st.cursorScale;
            d.x = a_p.Cursor().x, d.y = a_p.Cursor().y;
        }
    }

    // ------------------------------------------------------------------------------------------------ the canvas
    // The game side (main.cpp: the points menu's movie, AS2 drawing calls through Invoke, as GfxClips does):
    //   bool  Container()            make the panel's container clip on _root (createEmptyMovieClip, depth 30000 -
    //                                over the points' clips at 1..n); false = refused, nothing else is asked this frame
    //   void  Frame(x, y, xs, ys, v) the container on the stage: at x, y, scaled xs / ys percent (pixels -> stage),
    //                                shown or hidden (_visible)
    //   bool  CreateClip(s, depth)   an empty clip "c<s>" in the container at that depth
    //   bool  CreateText(s, depth)   a text field "t<s>" in the container at that depth: embedFonts true, selectable,
    //                                multiline and wordWrap false
    //   void  DrawShapes(s, d)       clip s cleared, then drawn in its own pixels (origin = where Place put it):
    //                                d.boxes (beginFill d.fill / fillA x 100, lineStyle lineW / line / lineA x 100 when
    //                                lineA > 0, a rectangle with corners of radius corner as quadratic curves, endFill),
    //                                d.strokes (lineStyle width / rgb / alpha x 100, moveTo the first point, lineTo the
    //                                rest), d.circles (GfxClips::Redraw's discs / rings, radius shape.radius x
    //                                d.circleR, ring line max(1, shape.width x d.circleR)); the line style cleared after
    //   void  SetText(s, d)          field s at d.r (_x, _y, _width; one line high, centred in d.r's height), a
    //                                TextFormat: font "$EverywhereMediumFont" for d.weight >= 1 else "$EverywhereFont",
    //                                size d.size, color d.rgb, align left / center / right (d.align 0 / 1 / 2); the
    //                                text d.text; _alpha d.alpha x 100
    //   float TextWidth(s)           field s's textWidth (pixels) - read once, after the title's first SetText; 0 or
    //                                less (or not a number) = the game's font isn't there
    //   void  Place(s, x, y)         clip s's origin in the container's pixels
    //   void  Show(s, text, v)       slot s's clip (text false) or field (text true) shown / hidden
    // Slot s is a clip at depth 2s + 1, its field at 2s + 2. A slot is drawn again only when its look changes; a steady
    // frame only moves the cursor.
    template <class A>
    concept PanelApi = requires(A& a, const PanelDraw& d, int i, float f, bool b) {
        { a.Container() } -> std::convertible_to<bool>;
        a.Frame(f, f, f, f, b);
        { a.CreateClip(i, i) } -> std::convertible_to<bool>;
        { a.CreateText(i, i) } -> std::convertible_to<bool>;
        a.DrawShapes(i, d);
        a.SetText(i, d);
        { a.TextWidth(i) } -> std::convertible_to<float>;
        a.Place(i, f, f);
        a.Show(i, b, b);
    };

    template <PanelApi Api>
    class PanelCanvas
    {
    public:
        struct Stats
        {
            int drawn = 0, texts = 0, placed = 0, shown = 0, hidden = 0;
        };

        // false: the movie refused the container (nothing drawn)
        bool Update(Api& a_api, const PanelView& a_v, const UiRect& a_rect, float a_w, float a_h, Stats* a_stats = nullptr)
        {
            Stats st;
            if (!a_v.open) {
                if (frameShown_) a_api.Frame(0, 0, 100, 100, false), frameShown_ = false, ++st.hidden;
                if (a_stats) *a_stats = st;
                return true;
            }
            if (!container_ && !(container_ = a_api.Container())) return false;
            const float xs = (a_rect.right - a_rect.left) / std::max(1.0f, a_w) * 100.0f, ys = (a_rect.bottom - a_rect.top) / std::max(1.0f, a_h) * 100.0f;
            if (!frameShown_ || xs != xs_ || ys != ys_ || a_rect.left != fx_ || a_rect.top != fy_) {
                a_api.Frame(a_rect.left, a_rect.top, xs, ys, true);
                frameShown_ = true, xs_ = xs, ys_ = ys, fx_ = a_rect.left, fy_ = a_rect.top;
            }
            for (int s = 0; s < kPanelSlots; ++s) {
                const auto& d = a_v.slots[std::size_t(s)];
                auto&       c = slots_[std::size_t(s)];
                const bool  wantClip = d.kind == PanelDraw::kShapes, wantText = d.kind == PanelDraw::kText;
                if (c.clipShown && !wantClip) a_api.Show(s, false, false), c.clipShown = false, ++st.hidden;
                if (c.textShown && !wantText) a_api.Show(s, true, false), c.textShown = false, ++st.hidden;
                if (d.kind == PanelDraw::kHidden) continue;
                const std::uint64_t key = d.Key();
                if (wantClip) {
                    if (!c.clip && !(c.clip = a_api.CreateClip(s, 2 * s + 1))) continue;
                    if (c.clipKey != key) a_api.DrawShapes(s, d), c.clipKey = key, ++st.drawn;
                    if (!c.clipShown || c.x != d.x || c.y != d.y) a_api.Place(s, d.x, d.y), c.x = d.x, c.y = d.y, ++st.placed;
                    if (!c.clipShown) a_api.Show(s, false, true), c.clipShown = true, ++st.shown;
                } else {
                    if (!c.text && !(c.text = a_api.CreateText(s, 2 * s + 2))) continue;
                    if (c.textKey != key) {
                        a_api.SetText(s, d), c.textKey = key, ++st.texts;
                        if (s == kPsTitle && titleWidth_ < 0.0f) {
                            const float tw = float(a_api.TextWidth(s));
                            titleWidth_ = std::isfinite(tw) && tw > 0.0f ? tw : 0.0f;
                        }
                    }
                    if (!c.textShown) a_api.Show(s, true, true), c.textShown = true, ++st.shown;
                }
            }
            if (a_stats) *a_stats = st;
            return true;
        }
        // the title's width as the movie measured it the first time it was set (-1: not yet; 0: nothing - the font
        // isn't there, main.cpp then draws the plugin's own letters)
        float TitleWidth() const { return titleWidth_; }
        // the movie was made anew (its clips are gone)
        void Reset()
        {
            slots_ = {};
            container_ = frameShown_ = false;
        }

    private:
        struct Slot
        {
            bool          clip = false, text = false, clipShown = false, textShown = false;
            std::uint64_t clipKey = 0, textKey = 0;
            float         x = -1e9f, y = -1e9f;
        };
        std::array<Slot, kPanelSlots> slots_{};
        bool                          container_ = false, frameShown_ = false;
        float                         xs_ = 0, ys_ = 0, fx_ = 0, fy_ = 0;
        float                         titleWidth_ = -1.0f;
    };
}
