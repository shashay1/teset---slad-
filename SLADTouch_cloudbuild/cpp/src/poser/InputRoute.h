// The input hook's decision (main.cpp InputHook), free of game types: for one event of the game's input list -
// taken out of it (the game never sees it) or left in - and what the main thread is told.
//
// With the panel closed, Route decides what the input hook decided before there was a panel - the same keys, buttons
// and mouse moves taken, in the same order. The panel (Panel.h):
//   - it opens with the panel key while the show key is held in a scene (scenes only: outside one Left Alt is sprint);
//     the panel key alone, while it is open, closes it
//   - while it is open the mouse moves, the wheel, every fresh mouse button press, Esc and the panel key are its; with
//     the show key held in the scene the show / save / profile / freeze keys stay ours too; every other key, and
//     the release of a press the game took before it opened, stays the game's
//   - three ways down that need no help from the panel: a game menu / the pause (blocked) at the very next event, the
//     main thread's drop (BeginPoll), and the heartbeat - the main thread writes g_panelBeatMs every frame its panel is
//     open; when that is older than kPanelBeatMs (a frame hook that stopped running, an open lost in the input queue)
//     the hook lets go of the mouse and Esc by itself and says so (kPanelDropped). Esc or the mouse can never stay
//     swallowed.
//
// main.cpp's side (the thunk, under InputHook::lock, where Decide was called):
//   RouteState rs;                                   (replaces owned / showHeld)
//   per poll:  BeginPoll(rs, g_dropOwnership.exchange(false), g_panelDrop.exchange(false), push)   (both exchanged)
//              InWorld w: scene = g_inScene, blocked = g_blocked, panelReady = g_panelReady && !g_faulted,
//              nowMs = GetTickCount(), beatMs = g_panelBeatMs, the keys from their atomics (panelKey 0 = no panel:
//              also while faulted); showKeyDown only matters with kPanelAnywhere
//   per event: kMouseMove -> MoveFacts(mouseInputX, mouseInputY); kButton -> ButtonFacts(kKeyboard / kMouse / else
//              kOther, GetIDCode(), Value(), HeldDuration()); any other event type -> InFacts{} (kOther: the game's).
//              taken = Route(f, w, rs, mx, my, push) - push turns OutEv into InEvent{ InKind(int(kind)), a, down }
//              (InKind's order is Out's: kPanel and kPanelEsc appended after kMove)
//   after the poll: one kMove with the poll's (mx, my) when not 0
// and on the main thread: kPanel opened -> g_panelDrop = false, then the panel shown (a drop still pending is for the
// panel the hook closed before it opened this one - a close and a new open in one frame's queue); refused -> g_panelDrop
// = true. kPanel closed / dropped -> the panel hidden. A branch that clears the input queue unread closes its panel
// first. g_panelBeatMs = GetTickCount() once a frame while the panel is open, never otherwise.
#pragma once

#include <array>
#include <cstdint>

namespace SP
{
    // the panel also outside a scene (the show key then read from the keyboard's own state): off - scenes only
    inline constexpr bool kPanelAnywhere = false;
    // the hook lets go of the panel once the main thread hasn't drawn it for this long. 1.5 s, not 0.3 s - one long
    // frame (a stage change, a body rebuilt) must not close an open panel; the real stuck cases have drops of their own
    inline constexpr std::uint32_t kPanelBeatMs = 1500;
    inline constexpr int           kEscKey = 0x01;

    enum class InDev : std::uint8_t
    {
        kKeyboard,
        kMouse,
        kOther   // a gamepad, a char, a thumbstick, ...: never ours
    };
    struct InFacts
    {
        bool  move = false;   // a mouse move (dx, dy); else a button event
        InDev dev = InDev::kOther;
        int   id = -1;        // the button's id code (the mouse wheel: 8 up, 9 down)
        bool  pressed = false, fresh = false;   // Value() > 0; pressed and HeldDuration() == 0
        float dx = 0.0f, dy = 0.0f;
    };
    inline InFacts MoveFacts(float a_dx, float a_dy)
    {
        InFacts f;
        f.move = true, f.dx = a_dx, f.dy = a_dy;
        return f;
    }
    // a button event as Decide read it: pressed = Value() > 0, fresh = pressed and HeldDuration() == 0
    inline InFacts ButtonFacts(InDev a_dev, std::uint32_t a_id, float a_value, float a_held)
    {
        InFacts f;
        f.dev = a_dev;
        f.id = a_id > 0xFFFFu ? -1 : int(a_id);   // (no key or button has such an id: none of ours either way)
        f.pressed = a_value > 0.0f;
        f.fresh = f.pressed && a_held == 0.0f;
        return f;
    }

    struct InWorld
    {
        bool          scene = false, blocked = false;   // g_inScene, g_blocked
        bool          showKeyDown = false;              // the show key down on the keyboard (its device state; kPanelAnywhere only)
        bool          panelReady = false;               // the main thread can show the panel now
        bool          anywhere = kPanelAnywhere;        // (main.cpp leaves it)
        std::uint32_t nowMs = 0, beatMs = 0;            // GetTickCount() now; g_panelBeatMs
        int           showKey = 0x38, lockKey = 0, saveKey = 0x2D, cycleKey = 0x2E, freezeKey = 0x2F, panelKey = 0x22;
    };
    // what the main thread is told - InKind's order (main.cpp)
    enum class Out : std::uint8_t
    {
        kShowDown,
        kShowUp,
        kLockDown,
        kLockUp,
        kSave,
        kCycle,
        kFreeze,
        kButton,   // a: the button, down
        kWheel,    // a: +1 up, -1 down
        kMove,     // (pushed by the caller once a poll)
        kPanel,    // a: PanelSay
        kPanelEsc
    };
    enum PanelSay : int
    {
        kPanelClosed = 0,    // the panel key closed it
        kPanelOpened = 1,
        kPanelRefused = 2,   // asked for, but the main thread can't show it now (g_panelReady)
        kPanelDropped = 3    // the hook let go of it: a game menu / the pause, or no heartbeat
    };
    struct OutEv
    {
        Out  kind = Out::kShowDown;
        int  a = 0;
        bool down = false;
    };
    struct RouteState
    {
        std::array<bool, 264> owned{};   // 0..255 keyboard, 256.. mouse buttons: a press we took (its release is ours)
        bool                  showHeld = false;
        bool                  panelOpen = false;   // the panel has the mouse
        std::uint32_t         openedMs = 0;        // when the hook opened it (the main thread's first frame of it is still to come)
    };

    // a tick count no older than kPanelBeatMs (or a little ahead of now: read in another order on another core)
    constexpr bool BeatFresh(std::uint32_t a_now, std::uint32_t a_beat)
    {
        const std::int32_t d = std::int32_t(a_now - a_beat);
        return d > -1000 && d < std::int32_t(kPanelBeatMs);
    }

    // g_dropOwnership (posing switched off, a load, a fault, a missed release): nothing stays ours
    inline void DropAll(RouteState& s)
    {
        s.owned.fill(false), s.showHeld = false, s.panelOpen = false;
    }
    // once per poll, before its events: the main thread's drops. g_panelDrop: it closed the panel itself (the x, Esc, a
    // menu ...) - nothing to tell. g_dropOwnership: everything goes, an open panel too - and the main thread is told
    // (kPanelDropped), since not every drop of ownership closes its panel (a missed release of the show key)
    template <class Push>
    void BeginPoll(RouteState& s, bool a_dropAll, bool a_dropPanel, Push&& a_push)
    {
        if (a_dropAll) {
            if (s.panelOpen) a_push(OutEv{ Out::kPanel, kPanelDropped });
            DropAll(s);
        }
        if (a_dropPanel) s.panelOpen = false;
    }

    // true = taken out of the game's list. a_mx / a_my gather the poll's mouse travel; a_push(OutEv) tells the main thread
    template <class Push>
    bool Route(const InFacts& f, const InWorld& w, RouteState& s, float& a_mx, float& a_my, Push&& a_push)
    {
        // a game menu / the pause, or a main thread that hasn't drawn the panel lately: the panel lets go at once
        if (s.panelOpen && (w.blocked || !(BeatFresh(w.nowMs, w.beatMs) || BeatFresh(w.nowMs, s.openedMs)))) {
            s.panelOpen = false;
            a_push(OutEv{ Out::kPanel, kPanelDropped });
        }
        const bool keys = s.showHeld && w.scene && !w.blocked;   // the show key held in a scene: our keys
        const bool overlay = keys && !s.panelOpen;               // the points have the mouse
        if (f.move) {
            if (!overlay && !s.panelOpen) return false;
            a_mx += f.dx, a_my += f.dy;
            return true;
        }
        if (f.dev == InDev::kOther) return false;
        int slot = -1;
        if (f.dev == InDev::kKeyboard && f.id >= 0 && f.id < 256) slot = f.id;
        else if (f.dev == InDev::kMouse && f.id >= 0 && f.id < 8) slot = 256 + f.id;
        if (slot >= 0 && s.owned[std::size_t(slot)]) {   // a press we took: its held / release events are ours too
            if (!f.pressed) {
                s.owned[std::size_t(slot)] = false;
                if (slot == w.showKey) s.showHeld = false, a_push(OutEv{ Out::kShowUp });
                else if (slot == w.lockKey) a_push(OutEv{ Out::kLockUp });
                else if (slot >= 256) a_push(OutEv{ Out::kButton, slot - 256, false });
            }
            return true;
        }
        if (f.dev == InDev::kMouse && (f.id == 8 || f.id == 9)) {   // the wheel: single events, no release
            if (s.panelOpen) return true;                         // (nothing on the panel; the game doesn't zoom)
            if (!overlay) return false;
            if (f.fresh || f.pressed) a_push(OutEv{ Out::kWheel, f.id == 8 ? 1 : -1 });
            return true;
        }
        if (!f.fresh || slot < 0) return false;   // a key that was down before: not ours
        // the panel key: with the show key held in a scene; alone while the panel is open. Never over a game menu
        if (w.panelKey > 0 && f.dev == InDev::kKeyboard && f.id == w.panelKey && !w.blocked &&
            (s.panelOpen || (w.anywhere ? (s.showHeld || w.showKeyDown) : (w.scene && s.showHeld)))) {
            s.owned[std::size_t(slot)] = true;
            if (s.panelOpen) s.panelOpen = false, a_push(OutEv{ Out::kPanel, kPanelClosed });
            else if (w.panelReady) s.panelOpen = true, s.openedMs = w.nowMs, a_push(OutEv{ Out::kPanel, kPanelOpened });
            else a_push(OutEv{ Out::kPanel, kPanelRefused });
            return true;
        }
        if (s.panelOpen) {
            if (f.dev == InDev::kKeyboard && f.id == kEscKey) {
                s.owned[std::size_t(slot)] = true;
                a_push(OutEv{ Out::kPanelEsc });
                return true;
            }
            if (f.dev == InDev::kMouse) {   // every mouse button is the panel's (the left one clicks; no attack, no block)
                s.owned[std::size_t(slot)] = true;
                if (f.id <= 2) a_push(OutEv{ Out::kButton, f.id, true });
                return true;
            }
        }
        if (f.dev == InDev::kKeyboard && f.id == w.showKey && w.scene && !w.blocked) {
            s.owned[std::size_t(slot)] = true, s.showHeld = true;
            a_push(OutEv{ Out::kShowDown });
            return true;
        }
        if (!keys) return false;
        // (the panel closed: overlay == keys, and from here on this is Decide's order exactly)
        if (overlay && f.dev == InDev::kKeyboard && f.id == w.lockKey) {
            s.owned[std::size_t(slot)] = true;
            a_push(OutEv{ Out::kLockDown });
            return true;
        }
        // save / next profile / freeze - only with the show key held (X, C and V are the game's otherwise); also while
        // the panel is open
        if (f.dev == InDev::kKeyboard && (f.id == w.saveKey || f.id == w.cycleKey || f.id == w.freezeKey)) {
            s.owned[std::size_t(slot)] = true;   // (its release is ours too, nothing else)
            a_push(OutEv{ f.id == w.saveKey ? Out::kSave : f.id == w.cycleKey ? Out::kCycle : Out::kFreeze });
            return true;
        }
        if (!overlay) return false;
        if (f.dev == InDev::kMouse && f.id <= 2) {
            s.owned[std::size_t(slot)] = true;
            a_push(OutEv{ Out::kButton, f.id, true });
            return true;
        }
        return false;
    }
}
