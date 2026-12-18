// Fabulous Poser
//
// In an OStim or SexLab scene, hold the show key (Left Alt) and glowing points appear on everyone in the scene, a cursor
// appears and the camera holds still. Drag a point with the left button and the joint under it moves the way that
// point anatomically moves - the forehead nods the head through the neck, a cheek turns it, the top of the head tilts
// it, the middle of a thigh raises / spreads it at the hip (the leg and foot follow), the shin bends the knee, the
// foot points / turns at the ankle, the toes curl, the chest bends / twists the upper body, a breast lifts / moves,
// the upper arm raises / swings at the shoulder, the forearm bends the elbow, the hand bends the wrist, the fingers
// close the hand; a man's lower back (the kneel) moves his hips up / down and forward / back while he stands, his feet
// staying put (on his knees, lying or sitting his height stays the animation's). Your own character gets every
// point anyone of his / her sex gets (the MCM: none / the arms and hands / the whole body); with the camera in your
// own head (first person) your own head points are hidden. Let go and a point eases back into the
// animation; the right button keeps it where it is; the middle button resets it (held on empty space: every point);
// the mouse wheel moves the part under the cursor (its own wheel movement, mostly a twist; the kneel's wheel moves his hips
// forward / back a unit a notch). With the show key held, the save key (X) keeps what is locked as a profile of this
// stage, the profile key (C) moves through profiles 1-5 and off, the freeze key (V) holds the scene still / lets it
// play (Freeze.h). How far joints go: anatomical / loose / free (the MCM or the ini).
// In a scene, the panel key (G) with the show key held opens the panel (Panel.h): the profile in use, Off / 1-5, a
// Save over each profile and a Clear under it (the profile taken out of every stage, moved into a backup folder, Undo while
// the panel stays open). A log-only skin probe
// (Surface.h) runs when the plugin's ini asks for it ([Debug] SurfaceProbe = 1).
// A hand you pose (its hand, forearm or upper-arm point) can rest on someone's skin the way a hand would (HandContact.h):
// flat on a belly, around a neck or a thigh, cupped on a butt's side or a breast; each finger closes until it touches -
// the posing assistant (below) puts it there. Let it go and it eases back like every point; the right button keeps it
// (and a profile saves it). An experimental feature: the MCM's "Hands rest on skin" switches it on / off.
// The posing assistant (Assist.h) - drag a hand, forearm or upper-arm point and put the cursor on someone: the
// whole body reaches the hand there (the arm, the spine, the head, a standing man's hips) and the hand takes hold of her where the
// cursor is (only the assistant makes a hand take hold); the right button keeps all of it, the middle button resets it. And bodies
// block each other: no drag pushes anyone into a partner (it slides along instead). The MCM: "Posing assistant", "Bodies block
// each other".
// The assistant brings the arm the way a real arm comes (anatomical templates, the hand relaxed and its fingers
// closing together), places a hand on its owner's own body too (her own breast cupped from beneath, her head, her face, his own
// chest...), and the aim is on from the drag's first frame - the cursor drawn on the spot it holds. A locked hand stays on its spot
// whatever else is dragged (what would pull it away is held back), and nothing the assistant or the block does moves a locked
// movement.
//
// Pieces (each header is pure math / logic, free of game types - it also runs outside the game):
//   Anatomy.h      what each point moves, its axes (from the real XPMSE bind pose) and anatomical limits
//   PoseEngine.h   the offsets on top of the animation, every frame, no double application, no drift
//   Kneel.h        the kneel's legs - feet / knees kept where they hold him as his hips go up / down, forward / back
//   Interaction.h  hover / drag / lock / wheel, the screen-to-joint mapping
//   Overlay.h      the glowing points (D3D11, drawn in Present, device state saved and restored)
//   UiCanvas.h     the same points as part of the game's UI (a Scaleform menu of our own) - where auto
//                  draws them on every setup
//   InputRoute.h   the input hook's decision (what is taken out of the game's input, what we are told)
//   Panel.h        the panel - its layout, state, look and its drawing into our UI menu
//   ProfileFiles.h clearing one saved profile out of every stage into a backup folder, and the undo
//   Surface.h      the skin probe (log only); someone's skin and clothes as the game draws them (what a hand rests on)
//   HandContact.h  a posed hand resting on someone's skin - the arm and the fingers solved onto it every frame
// This file wires them into the game:
//   - frame hook: the once-per-frame main-thread call in Main::Update (+0x748 SE) that Accurate Penetration (PPA)
//     also uses; installed in the player's first update after a load, in front of PPA (PPA aims the penis at the
//     head / hips we moved) and behind plugins that hooked it earlier. SMP runs after Main::Update, so the breast and
//     hair physics see the posed bones.
//   - input hook: BSInputDeviceManager::PollInputDevices' event dispatch (+0x7B; Improved Camera, SKSE Menu
//     Framework and OAR hook the same call): while the overlay is up the mouse movement / buttons / wheel and our
//     keys are taken out of the event list (the camera holds still); a key press we take is taken until its release.
//     While the panel is open its mouse, wheel, buttons and Esc too (InputRoute.h decides).
//   - Present (swap chain vtable): the overlay drawn from what the frame hook published - or our UI menu's
//     AdvanceMovie lays the same items into its clips.
//   - the actors' animation step (characters' and the player's table, slot 0x79): a time step of 0 for whoever the
//     freeze key holds still.
//   - OStim NG plugin interface: who is in an OStim scene.
//   - SexLab (classic SexLab 1.6x and SexLab P+): its threads' scene events (SKSE's mod events) and its animating faction
//     (SexLab.h; the SexLab section below).

#include "PCH.h"

#include "Freeze.h"
#include "Interaction.h"
#include "PoseEngine.h"
#include "Profiles.h"
#include "SexLab.h"
#include "Style.h"
#include "UiCanvas.h"
// the panel, the skin probe, hands resting on skin; the posing assistant, bodies that block each other
#include "Assist.h"
#include "HandContact.h"
#include "InputRoute.h"
#include "Panel.h"
#include "ProfileFiles.h"
#include "Surface.h"

// TKL: OStim's plugin interface is not built in (OStimStub.h holds the few names this file uses; never connected)
#include "OStimStub.h"
#include "../Bridge.h"

// the plugin's name (its DLL, ini and log are named after it), its title in the log and its author - the build sets
// them (CMakeLists.txt); these are the defaults
#ifndef SP_NAME
#    define SP_NAME "SLADTouch"
#endif
#ifndef SP_TITLE
#    define SP_TITLE "SexLab Alpha Touching (poser)"
#endif
#ifndef SP_AUTHOR
#    define SP_AUTHOR ""
#endif
#ifndef SP_VERSION   // "major.minor.patch" and its parts (CMake's project version)
#    define SP_VERSION "1.3.0"
#    define SP_VERSION_MAJOR 1
#    define SP_VERSION_MINOR 3
#    define SP_VERSION_PATCH 0
#endif

namespace SPGame
{
    using namespace SP;
    using Node = RE::NiAVObject*;
    constexpr const char* kVersion = SP_VERSION;
    constexpr const char* kIni = "Data/SKSE/Plugins/" SP_NAME ".ini";

    // ------------------------------------------------------------------------------------------------ config
    struct Config
    {
        bool  enabled = true;
        int   showKey = 0x38;          // Left Alt (DirectInput)
        int   lockKey = 0;             // a key that locks like the right button (0 = none: X is the save key)
        // your own character's points - 0 none, 1 arms and hands, 2 the
        // whole body (every point anyone of your sex gets). An older settings file's PlayerArms = 0 (and no PlayerPoints) is 0
        int   playerPoints = 2;
        bool  keepOnRelease = false;   // every point stays where it is let go (as if locked)
        bool  notifications = false;   // HUD lines: lock / unlock / reset, profiles, the freeze, the hands, the start tip
        float dragSpeed = 0.6f;        // 0.6 by default (1 = the point follows the cursor exactly)
        float cursorSpeed = 1.0f;
        float pointSize = 1.0f;
        float opacity = 0.30f;         // a point's body (0.30 = 70% transparent)
        float glow = 0.32f;
        bool  showHead = true, showTorso = true, showBreasts = true, showArms = true, showHands = true, showFingers = true;
        bool  showLegs = true, showFeet = true, showToes = true;
        bool  showKneel = true;        // a man's kneel (his hips up / down, forward / back; a man player's legs too)
        float dragFollow = 0.035f;
        float returnSpeed = 9.0f;
        float maxDistance = 2500.0f;   // actors farther than this from the camera get no points
        // where the points are drawn - 0 auto, 1 over the swap chain, 2 in the game's UI (our own menu)
        int   drawWith = 0;
        float uiSize = 1.0f;           // the UI points' sizes x this
        // Fabulous Poser 1.1
        int   saveKey = 0x2D;          // X, with the show key held: the locked points become a profile of this stage
        int   cycleKey = 0x2E;         // C, with the show key held: the next profile (1 .. 5, then off)
        int   freezeKey = 0x2F;        // V, with the show key held: the scene's animation stops / plays on (Freeze.h)
        int   freedom = 0;             // how far joints go: 0 anatomical, 1 loose, 2 free (PoseEngine.h Freedom)
        bool  profiles = true;         // saved profiles on
        int   startProfile = 0;        // the profile at game start (0 = off)
        // the panel (Panel.h)
        int   panelKey = 0x22;         // G, with the show key held in a scene: the panel opens / closes (0 = no panel)
        int   panelLetters = 0;        // its texts: 0 auto (the game's font, else our own letters), 1 the game's font, 2 our own letters
        bool  surfaceProbe = false;    // [Debug] SurfaceProbe = 1 - the skin probe's log lines (log only)
        // hands resting on skin (HandContact.h) - on / off, how near someone's skin a palm may take hold (the snap), and
        // [Debug] HandsLog = 1: every shape's role as it is read, each hand's state in the 10 s status
        bool  handsOnSkin = false;   // an experimental feature: off unless the settings switch it on
        float snapDistance = 0.8f;
        bool  handsLog = false;
        bool  assistant = false;     // the posing assistant (Assist.h) - experimental, as the hands on skin
        bool  bodiesBlock = false;   // a drag can't push anyone into a partner - experimental, as the hands on skin
    } cfg;
    // what the input thread reads (cfg itself belongs to the main thread, which reloads it)
    std::atomic<bool> g_enabled{ true };
    std::atomic<int>  g_showKey{ 0x38 }, g_lockKey{ 0 }, g_saveKey{ 0x2D }, g_cycleKey{ 0x2E }, g_freezeKey{ 0x2F };
    std::atomic<int>  g_panelKey{ 0x22 };   // the panel key
    FrozenSet         g_frozen;   // who is held still (read by the animation update, any thread)

    std::string Trim(std::string s)
    {
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
        std::size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        return s.substr(i);
    }

    // Fabulous Poser 1.1: the settings come from the plugin's own ini (optional), then the MCM's defaults, then what the MCM
    // saved - a later file wins. The MCM names its keys with a type letter in front (iShowKey, bEnabled, fDragSpeed);
    // the ini's keys have none
    const char* const kMcmDefaults = "Data/MCM/Config/" SP_NAME "/settings.ini";
    const char* const kMcmUser = "Data/MCM/Settings/" SP_NAME ".ini";
    const char* const kSettingFiles[] = { kIni, kMcmDefaults, kMcmUser };

    std::string NormKey(std::string k)
    {
        if (k.size() >= 2 && std::strchr("bifsu", k[0]) && std::isupper(static_cast<unsigned char>(k[1]))) k.erase(0, 1);
        return k;
    }

    bool ReadSettings(const char* a_path, Config& c)
    {
        std::ifstream in(a_path);
        if (!in) return false;
        std::string line;
        bool        sawPlayerPoints = false, playerArmsOff = false;   // this file's own (an older file's PlayerArms = 0)
        while (std::getline(in, line)) {
            line = Trim(line);
            if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const auto key = NormKey(Trim(line.substr(0, eq)));
            auto       val = Trim(line.substr(eq + 1));
            if (const auto sc = val.find(';'); sc != std::string::npos) val = Trim(val.substr(0, sc));
            if (key == "DrawPointsWith") {   // auto | direct | ui, or the MCM's 0 / 1 / 2
                std::string v = val;
                for (auto& ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (v == "1" || v == "2" || v == "0") c.drawWith = v[0] - '0';
                else c.drawWith = v == "direct" ? 1 : (v == "ui" || v == "truehud") ? 2 : 0;
                continue;
            }
            float f = 0.0f;
            try {
                f = (val.size() > 2 && val[0] == '0' && (val[1] == 'x' || val[1] == 'X')) ? float(std::stoul(val, nullptr, 16)) : std::stof(val);
            } catch (...) {
                continue;
            }
            const bool b = f != 0.0f;
            if (key == "Enabled") c.enabled = b;
            else if (key == "ShowKey") c.showKey = std::clamp(int(f), 1, 255);
            else if (key == "LockKey") c.lockKey = std::clamp(int(f), 0, 255);   // 0 = none
            else if (key == "SaveKey") c.saveKey = std::clamp(int(f), 0, 255);
            else if (key == "CycleKey") c.cycleKey = std::clamp(int(f), 0, 255);
            else if (key == "FreezeKey") c.freezeKey = std::clamp(int(f), 0, 255);
            else if (key == "Freedom") c.freedom = std::clamp(int(f), 0, 2);
            else if (key == "Profiles") c.profiles = b;
            else if (key == "StartProfile") c.startProfile = std::clamp(int(f), 0, kProfileSlots);
            else if (key == "PlayerPoints") c.playerPoints = std::clamp(int(f), 0, 2), sawPlayerPoints = true;   // your own points
            else if (key == "PlayerArms") playerArmsOff = !b;   // the older switch - off means none (below)
            else if (key == "PanelKey") c.panelKey = std::clamp(int(f), 0, 255);   // 0 = no panel
            else if (key == "PanelLetters") c.panelLetters = std::clamp(int(f), 0, 2);
            else if (key == "SurfaceProbe") c.surfaceProbe = b;
            else if (key == "HandsOnSkin") c.handsOnSkin = b;   // hands resting on skin
            else if (key == "SnapDistance") c.snapDistance = std::clamp(f, 0.2f, 3.0f);
            else if (key == "HandsLog") c.handsLog = b;
            else if (key == "PosingAssistant") c.assistant = b;   // the posing assistant
            else if (key == "BodiesBlock") c.bodiesBlock = b;
            else if (key == "KeepPoseOnRelease") c.keepOnRelease = b;
            else if (key == "Notifications") c.notifications = b;
            else if (key == "DragSpeed") c.dragSpeed = std::clamp(f, 0.1f, 5.0f);
            else if (key == "CursorSpeed") c.cursorSpeed = std::clamp(f, 0.1f, 5.0f);
            else if (key == "PointSize") c.pointSize = std::clamp(f, 0.3f, 3.0f);
            else if (key == "PointOpacity") c.opacity = std::clamp(f, 0.05f, 1.0f);
            else if (key == "Glow") c.glow = std::clamp(f, 0.0f, 1.0f);
            else if (key == "ShowHead") c.showHead = b;
            else if (key == "ShowTorso") c.showTorso = b;
            else if (key == "ShowBreasts") c.showBreasts = b;
            else if (key == "ShowArms") c.showArms = b;
            else if (key == "ShowHands") c.showHands = b;
            else if (key == "ShowFingers") c.showFingers = b;
            else if (key == "ShowLegs") c.showLegs = b;
            else if (key == "ShowFeet") c.showFeet = b;
            else if (key == "ShowToes") c.showToes = b;
            else if (key == "ShowKneel") c.showKneel = b;
            else if (key == "DragFollow") c.dragFollow = std::clamp(f, 0.005f, 0.5f);
            else if (key == "ReturnSpeed") c.returnSpeed = std::clamp(f, 1.0f, 40.0f);
            else if (key == "MaxDistance") c.maxDistance = std::clamp(f, 200.0f, 20000.0f);
            else if (key == "UiPointScale" || key == "TrueHudPointScale") c.uiSize = std::clamp(f, 0.2f, 5.0f);
        }
        // a file from before PlayerPoints (MCM Helper keeps what was set in the MCM) that switched the player's
        // own arms off: no points of your own (PlayerArms = 1 changes nothing)
        if (playerArmsOff && !sawPlayerPoints) c.playerPoints = 0;
        return true;
    }

    void LoadConfig()
    {
        Config      c;
        std::string from;
        for (const char* p : kSettingFiles)
            if (ReadSettings(p, c)) from += std::string(from.empty() ? "" : ", ") + p;
        if (from.empty()) SKSE::log::info("no settings ({} / {} / {}) - defaults", kIni, kMcmDefaults, kMcmUser);
        else SKSE::log::info("config: read {}", from);
        // every key does one job: one that is taken already is switched off (the log says so)
        auto clash = [](int& a_key, std::initializer_list<int> a_taken, const char* a_what) {
            for (int t : a_taken)
                if (a_key && a_key == t) {
                    SKSE::log::warn("{} {:#x} is another key of ours already - {} off", a_what, a_key, a_what);
                    a_key = 0;
                    return;
                }
        };
        clash(c.saveKey, { c.showKey }, "SaveKey");
        clash(c.cycleKey, { c.showKey, c.saveKey }, "CycleKey");
        clash(c.freezeKey, { c.showKey, c.saveKey, c.cycleKey }, "FreezeKey");
        clash(c.lockKey, { c.showKey, c.saveKey, c.cycleKey, c.freezeKey }, "LockKey");
        clash(c.panelKey, { c.showKey, c.saveKey, c.cycleKey, c.freezeKey, c.lockKey }, "PanelKey");   // the panel key last
        if (c.panelKey == kEscKey) {   // (Esc is the open panel's own way out)
            SKSE::log::warn("PanelKey {:#x} is Esc - PanelKey off", c.panelKey);
            c.panelKey = 0;
        }
        cfg = c;
        g_enabled = cfg.enabled, g_showKey = cfg.showKey, g_lockKey = cfg.lockKey, g_saveKey = cfg.saveKey, g_cycleKey = cfg.cycleKey, g_freezeKey = cfg.freezeKey;
        g_panelKey = cfg.panelKey;
        SKSE::log::info("config: enabled {}, show key {:#x}, save key {:#x}, profile key {:#x}, freeze key {:#x}, lock key {:#x}, panel key {:#x}, your own points {}, "
                        "keep on release {}, notifications {}",
            cfg.enabled, cfg.showKey, cfg.saveKey, cfg.cycleKey, cfg.freezeKey, cfg.lockKey, cfg.panelKey,
            cfg.playerPoints == 0 ? "none" : cfg.playerPoints == 1 ? "arms and hands" : "the whole body", cfg.keepOnRelease, cfg.notifications);
        SKSE::log::info("config: joints {}, saved profiles {} (at start: {})", cfg.freedom == 2 ? "free" : cfg.freedom == 1 ? "loose" : "anatomical",
            cfg.profiles ? "on" : "off", cfg.startProfile ? std::format("profile {}", cfg.startProfile) : std::string("off"));
        SKSE::log::info("config: drag speed {:.2f}, cursor speed {:.2f}, point size {:.2f}, opacity {:.2f}, glow {:.2f}, follow {:.3f} s, return {:.1f}/s, max distance {:.0f}",
            cfg.dragSpeed, cfg.cursorSpeed, cfg.pointSize, cfg.opacity, cfg.glow, cfg.dragFollow, cfg.returnSpeed, cfg.maxDistance);
        SKSE::log::info("config: points shown - head {} torso {} breasts {} arms {} hands {} fingers {} legs {} feet {} toes {} kneel {}", cfg.showHead, cfg.showTorso,
            cfg.showBreasts, cfg.showArms, cfg.showHands, cfg.showFingers, cfg.showLegs, cfg.showFeet, cfg.showToes, cfg.showKneel);
        SKSE::log::info("config: points drawn {} (UI sizes x{:.2f})", cfg.drawWith == 1 ? "over the swap chain" : cfg.drawWith == 2 ? "in the game's UI" : "auto (in the game's UI)",
            cfg.uiSize);
        SKSE::log::info("config: the panel's texts {}; skin probe {}",   // the panel, the probe
            cfg.panelLetters == 1 ? "in the game's font" : cfg.panelLetters == 2 ? "in our own letters" : "auto (the game's font, else our own letters)",
            cfg.surfaceProbe ? "on (log only)" : "off");
        // hands resting on skin
        SKSE::log::info("config: hands rest on skin {} (snap distance {:.2f}), hands log {}", cfg.handsOnSkin ? "on" : "off", cfg.snapDistance, cfg.handsLog ? "on" : "off");
        SKSE::log::info("config: posing assistant {}, bodies block each other {}", cfg.assistant ? "on" : "off", cfg.bodiesBlock ? "on" : "off");
    }

    std::atomic<bool> configChanged{ false };
    void MaybeReloadConfig()
    {
        // every settings file's time (a file that isn't there counts as "none"; one appearing - the MCM's first save -
        // is a change too)
        static std::int64_t                                                     next = 0;
        static bool                                                             first = true;
        static std::array<std::filesystem::file_time_type, std::size(kSettingFiles)> stamps{};
        const auto                                                              now = static_cast<std::int64_t>(GetTickCount64());
        if (now < next) return;
        next = now + 1000;
        bool changed = false;
        for (std::size_t i = 0; i < std::size(kSettingFiles); ++i) {
            std::error_code ec;
            auto            t = std::filesystem::last_write_time(kSettingFiles[i], ec);
            if (ec) t = std::filesystem::file_time_type{};
            if (t != stamps[i]) changed = true, stamps[i] = t;
        }
        if (first) {
            first = false;
            return;
        }
        if (changed) {
            SKSE::log::info("settings changed - reloading");
            LoadConfig();
            configChanged = true;
        }
    }

    // ------------------------------------------------------------------------------------------------ helpers
    std::string NameOf(RE::Actor* a)
    {
        if (!a) return "?";
        const char* n = a->GetDisplayFullName();
        return std::format("{} ({:08X})", n && *n ? n : "?", a->GetFormID());
    }

    M3 ToM3(const RE::NiMatrix3& n)
    {
        M3 m;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) m.m[r][c] = n.entry[r][c];
        return m;
    }
    RE::NiMatrix3 ToNi(const M3& m)
    {
        RE::NiMatrix3 n;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) n.entry[r][c] = m.m[r][c];
        return n;
    }
    V3 ToV3(const RE::NiPoint3& p) { return { p.x, p.y, p.z }; }

    // turn a subtree rigidly (world transforms only: what physics / PPA put in the children rides along)
    void RotateWorlds(RE::NiAVObject* a_obj, const RE::NiPoint3& a_pivot, const RE::NiMatrix3& a_r, int a_depth = 0)
    {
        if (!a_obj || a_depth > 96) return;
        a_obj->world.translate = a_pivot + a_r * (a_obj->world.translate - a_pivot);
        a_obj->world.rotate = a_r * a_obj->world.rotate;
        if (auto* node = a_obj->AsNode())
            for (auto& child : node->GetChildren())
                if (child) RotateWorlds(child.get(), a_pivot, a_r, a_depth + 1);
    }

    // the kneel: shift a subtree rigidly (world transforms only, like RotateWorlds)
    void TranslateWorlds(RE::NiAVObject* a_obj, const RE::NiPoint3& a_d, int a_depth = 0)
    {
        if (!a_obj || a_depth > 96) return;
        a_obj->world.translate += a_d;
        if (auto* node = a_obj->AsNode())
            for (auto& child : node->GetChildren())
                if (child) TranslateWorlds(child.get(), a_d, a_depth + 1);
    }

    SkelAccess<Node> GameAccess()
    {
        SkelAccess<Node> a{};
        a.worldR = [](Node n) { return ToM3(n->world.rotate); };
        a.worldT = [](Node n) { return ToV3(n->world.translate); };
        a.worldS = [](Node n) { return n->world.scale; };
        a.localR = [](Node n) { return ToM3(n->local.rotate); };
        a.setLocalR = [](Node n, const M3& r) { n->local.rotate = ToNi(r); };
        a.parent = [](Node n) -> Node { return n->parent; };
        a.rotateSubtree = [](Node n, const V3& p, const M3& q) { RotateWorlds(n, RE::NiPoint3{ p.x, p.y, p.z }, ToNi(q)); };
        a.localT = [](Node n) { return ToV3(n->local.translate); };
        a.setLocalT = [](Node n, const V3& t) { n->local.translate = RE::NiPoint3{ t.x, t.y, t.z }; };
        a.translateSubtree = [](Node n, const V3& d) { TranslateWorlds(n, RE::NiPoint3{ d.x, d.y, d.z }); };
        return a;
    }

    // ------------------------------------------------------------------------------------------------ shared state
    // written by the main thread, read by the input thread
    std::atomic<bool>          g_inScene{ false };   // someone is posable: the show key is ours
    std::atomic<bool>          g_blocked{ false };   // paused / a menu: nothing is taken
    std::atomic<bool>          g_dropOwnership{ false };
    // the panel (InputRoute.h): the main thread can show it now; it closed it itself (the hook lets go of the mouse
    // at its next poll); when it last drew it (GetTickCount, written only while it is open)
    std::atomic<bool>          g_panelReady{ false }, g_panelDrop{ false };
    std::atomic<std::uint32_t> g_panelBeatMs{ 0 };
    // written by Present, read by the main thread
    std::atomic<std::uint32_t> g_screenW{ 0 }, g_screenH{ 0 };
    // the overlay to draw (main thread -> Present)
    std::mutex                 g_drawLock;
    OverlayFrame               g_drawFrame;
    std::atomic<bool>          g_drawAny{ false };
    // the thread that runs the game's frame (our frame hook, = the thread plugins load on): the game's frames are
    // presented on it, and only there is the device's immediate context ours to use. The start-up / loading screens
    // present the same swap chain from threads of their own (the first Present after the data load comes from one)
    std::atomic<DWORD>         g_frameThread{ 0 };
    DWORD                      g_loadThread = 0;
    // Present's counts (never reset; the status takes the differences)
    std::atomic<std::uint32_t> g_presentsHere{ 0 }, g_presentsElsewhere{ 0 }, g_framesDrawn{ 0 }, g_uiFramesDrawn{ 0 }, g_uiRedraws{ 0 };
    // the game's swap chain is an upscaler's stand-in (what is drawn over it in Present never reaches the screen)
    std::atomic<bool>          g_upscaled{ false };
    // ENB's d3d11.dll (a d3d11.dll outside the system folder) presents the game's frames: Present is its
    std::atomic<bool>          g_enbPresent{ false };
    std::atomic<std::uint32_t> g_winW{ 0 }, g_winH{ 0 };   // the game window's client area (Present-hook install)
    // what our UI menu draws (main thread -> the menu's AdvanceMovie, same thread; the lock keeps it whole)
    std::mutex                 g_uiLock;
    UiFrame                    g_uiFrame;
    std::atomic<int>           g_uiMenuState{ 0 };   // 0 not made yet, 1 its movie is up, 2 its movie couldn't be loaded, 3 a fault while drawing into it
    // the panel's look (main thread -> the menu's AdvanceMovie, under g_uiLock), in the pixel space it was laid out in
    PanelView                  g_panelView;
    float                      g_panelW = 1920.0f, g_panelH = 1080.0f;
    std::atomic<int>           g_panelUiState{ 0 };      // 3: a fault while drawing the panel (it stays off for the session, the points go on)
    std::atomic<float>         g_panelTitleW{ -1.0f };   // the panel's title as the movie measured it (-1 not yet; 1 px or less: no game font)
    // open panels laid into the movie (PanelDrawWatch: an open panel never drawn closes); a fault's last look of the
    // panel couldn't be taken off the movie (the main thread closes the menu - a new one has none of it)
    std::atomic<std::uint32_t> g_panelDraws{ 0 };
    std::atomic<bool>          g_panelStale{ false };

    // the back buffer we draw into is smaller than the window - an upscaler builds the picture on the screen
    // from elsewhere. (Its swap chain's own description can say otherwise: ENB's wrapper in front of an upscaler's
    // stand-in can report the window's size while handing out the stand-in's smaller buffer.)
    bool SmallerThanWindow(std::uint32_t a_w, std::uint32_t a_h)
    {
        const std::uint32_t ww = g_winW.load(), wh = g_winH.load();
        return a_w && a_h && ww && wh && (a_w + 8 < ww || a_h + 8 < wh);
    }
    std::atomic<DWORD>         g_lastElsewhere{ 0 };
    std::atomic<int>           g_renderState{ 0 };   // 0 not set up yet, 1 ready, 2 off (a failure / fault)

    enum class InKind : std::uint8_t
    {
        kShowDown,
        kShowUp,
        kLockDown,
        kLockUp,
        kSave,    // Fabulous Poser 1.1: the save key (with the show key held)
        kCycle,   // ... the profile key
        kFreeze,  // ... the freeze key
        kButton,
        kWheel,
        kMove,
        kPanel,     // a = PanelSay (InputRoute.h)
        kPanelEsc   // Esc while the panel is open
    };
    // InKind is InputRoute.h's Out, one to one (the input hook passes Out's values on as they are)
    static_assert(int(InKind::kShowDown) == int(Out::kShowDown) && int(InKind::kShowUp) == int(Out::kShowUp) && int(InKind::kLockDown) == int(Out::kLockDown) &&
                  int(InKind::kLockUp) == int(Out::kLockUp) && int(InKind::kSave) == int(Out::kSave) && int(InKind::kCycle) == int(Out::kCycle) &&
                  int(InKind::kFreeze) == int(Out::kFreeze) && int(InKind::kButton) == int(Out::kButton) && int(InKind::kWheel) == int(Out::kWheel) &&
                  int(InKind::kMove) == int(Out::kMove) && int(InKind::kPanel) == int(Out::kPanel) && int(InKind::kPanelEsc) == int(Out::kPanelEsc));
    struct InEvent
    {
        InKind kind;
        int    a = 0;
        bool   down = false;
        float  x = 0.0f, y = 0.0f;
    };
    std::mutex           g_inLock;
    std::vector<InEvent> g_inQueue;

    void PushInput(const InEvent& e)
    {
        std::scoped_lock l(g_inLock);
        if (e.kind == InKind::kMove && !g_inQueue.empty() && g_inQueue.back().kind == InKind::kMove) {
            g_inQueue.back().x += e.x, g_inQueue.back().y += e.y;
            return;
        }
        if (g_inQueue.size() < 1024) g_inQueue.push_back(e);
    }

    // ------------------------------------------------------------------------------------------------ OStim
    OStim::ThreadInterface* threads = nullptr;
    struct SceneEvent
    {
        int                     kind = 0;   // 0 start / changed, 1 stop
        std::int32_t            thread = -1;
        std::vector<RE::FormID> actors;     // in the framework's order: the index is the position in the scene
        std::string             stage;      // Fabulous Poser 1.1: the stage now (OStim's scene node id, lower case; SexLab's stage key, SexLab.h)
        Framework               framework = Framework::kOStim;   // who runs the scene
        bool                    newStage = false;   // SexLab P+: another stage starts, its key comes later ("" until then)
    };
    std::mutex              g_sceneLock;
    std::vector<SceneEvent> g_sceneEvents;

    std::atomic<bool> g_faulted{ false };   // after a fault nothing is queued any more (nobody drains it)

    void QueueThread(OStim::Thread* a_thread, int a_kind)
    {
        if (!a_thread || g_faulted.load()) return;
        SceneEvent e;
        e.kind = a_kind;
        e.thread = a_thread->getThreadID();
        for (std::uint32_t i = 0; i < a_thread->getActorCount(); ++i) {
            auto* ta = a_thread->getActor(i);
            auto* a = ta ? static_cast<RE::Actor*>(ta->getGameActor()) : nullptr;
            e.actors.push_back(a ? a->GetFormID() : 0);   // (0 keeps the positions of the others right)
        }
        if (a_kind == 0)
            if (auto* n = a_thread->getCurrentNode())
                if (const char* id = n->getNodeID()) e.stage = id;
        std::scoped_lock l(g_sceneLock);
        g_sceneEvents.push_back(std::move(e));
    }
    struct StartListener : OStim::ThreadEventListener
    {
        void listen(OStim::Thread* a_thread) override { QueueThread(a_thread, 0); }
    } startListener;
    struct NodeListener : OStim::ThreadEventListener
    {
        void listen(OStim::Thread* a_thread) override { QueueThread(a_thread, 0); }   // someone may have joined
    } nodeListener;
    struct StopListener : OStim::ThreadEventListener
    {
        void listen(OStim::Thread* a_thread) override { QueueThread(a_thread, 1); }
    } stopListener;

    void ConnectOStim()
    {
        OStim::InterfaceExchangeMessage msg;
        auto*                           messaging = SKSE::GetMessagingInterface();
        messaging->Dispatch(OStim::InterfaceExchangeMessage::MESSAGE_TYPE, &msg, sizeof(msg), "OStim");
        if (!msg.interfaceMap) messaging->Dispatch(OStim::InterfaceExchangeMessage::MESSAGE_TYPE, &msg, sizeof(msg), nullptr);
        if (!msg.interfaceMap) {
            SKSE::log::info("OStim's plugin interface not found (OStim Standalone 7.5+) - no OStim scenes (a \"Failed to dispatch message to OStim\" line right above means OStim's plugin isn't loaded - normal without OStim)");
            return;
        }
        threads = static_cast<OStim::ThreadInterface*>(msg.interfaceMap->queryInterface(OStim::ThreadInterface::NAME));
        if (!threads) {
            SKSE::log::error("OStim has no '{}' interface - no OStim scenes", OStim::ThreadInterface::NAME);
            return;
        }
        const auto v = threads->getVersion();
        SKSE::log::info("OStim thread interface v{}.{}.{}.{}", (v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 4) & 0xFFF, v & 0xF);
        threads->registerThreadStartListener(&startListener);
        threads->registerNodeChangedListener(&nodeListener);
        threads->registerThreadStopListener(&stopListener);
    }

    // ------------------------------------------------------------------------------------------------ SexLab
    // Classic SexLab (1.6x) and SexLab P+ (2.x) run each scene on a thread quest (SexLab.esm's SexLabThread00 .. 14, script
    // sslThreadController - in each version checked: classic SE 1.63, classic AE 1.66d, P+ 2.18.1). Each step of a scene
    // goes out as SendModEvent(<step>, <thread number>) (SexLab.h), which comes to us as SKSE's mod event, sent from the
    // thread's own script while it runs - so the thread's variables are read right there (the names as in the compiled
    // scripts):
    //   classic  ::Positions_var (who stands where), ::Stage_var (1, 2 ...) and ::Animation_var's ::Registry_var, all set
    //            before the step goes out
    //   P+       _Positions. Its stage is a scene id / stage id pair kept in P+'s own plugin (its native GetActiveScene /
    //            GetActiveStage) and set only after its StageStart went out: asked for with calls of our own from the main
    //            thread, 4 times a second after a step until the stage is taken (once P+ has set it - an answer naming
    //            the stage before doesn't count - the same pair twice: SexLab.h PlusStagePoll), every 2 s after that
    // Whether someone is still in a SexLab scene is SexLab's own test (SexLabFramework.IsActorActive: its animating
    // faction), with a rank of 1 or more (SexLab sets 0 as it unlocks them at the end, -1 as it clears them).
    RE::TESFaction*   g_slFaction = nullptr;   // SexLab.esm 00E50F SexLabAnimatingFaction (the same id in classic and P+)
    std::atomic<bool> g_slOn{ false };         // SexLab is here (and nothing went wrong reading it)

    bool SexLabActive(RE::Actor* a_actor)
    {
        return g_slFaction && a_actor && a_actor->GetFactionRank(g_slFaction, a_actor->IsPlayerRef()) >= 1;
    }

    struct SlPlus   // a SexLab P+ scene whose stage we ask for
    {
        RE::FormID              quest = 0;
        std::vector<RE::FormID> actors;
        PlusStagePoll           poll;            // when it is asked, what its answers make of it (SexLab.h)
        bool                    canAsk = false;  // its script has GetActiveScene and GetActiveStage
        bool                    checked = false;
    };
    struct SlAnswer
    {
        int           thread = -1;
        std::uint32_t round = 0;
        int           what = 0;   // 0 the scene id, 1 the stage id
        std::string   value;
    };
    // lock order: g_slLock, then g_sceneLock (a P+ step's event and a stage taken go out in the order the stage changed)
    std::mutex                      g_slLock;
    std::unordered_map<int, SlPlus> g_slPlus;      // by thread number
    std::vector<SlAnswer>           g_slAnswers;   // from the Papyrus threads
    std::uint32_t                   g_slRounds = 0;

    // a P+ stage call's answer (on a Papyrus thread)
    class SlReply : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        SlReply(int a_thread, std::uint32_t a_round, int a_what) : thread(a_thread), round(a_round), what(a_what) {}
        void operator()(RE::BSScript::Variable a_result) override
        {
            // after a fault (ours, or reading SexLab) nothing of ours is locked again - a Papyrus thread never waits on us
            if (g_faulted.load(std::memory_order_relaxed) || !g_slOn.load(std::memory_order_relaxed)) return;
            SlAnswer a{ thread, round, what, a_result.IsString() ? std::string(a_result.GetString()) : std::string() };
            std::scoped_lock l(g_slLock);
            if (g_slAnswers.size() < 256) g_slAnswers.push_back(std::move(a));
        }
        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

    private:
        int           thread;
        std::uint32_t round;
        int           what;
    };

    // a thread quest's script (none: not a SexLab thread)
    RE::BSTSmartPointer<RE::BSScript::Object> ThreadScript(RE::TESForm* a_form)
    {
        RE::BSTSmartPointer<RE::BSScript::Object> obj;
        auto* quest = a_form ? a_form->As<RE::TESQuest>() : nullptr;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!quest || !policy) return obj;
        const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
        if (!handle || !vm->FindBoundObject(handle, "sslThreadController", obj)) obj.reset();
        return obj;
    }

    // the script has this function (its own or one of the scripts it extends)
    bool HasFunction(RE::BSScript::Object* a_obj, std::string_view a_name)
    {
        for (auto* t = a_obj ? a_obj->GetTypeInfo() : nullptr; t; t = t->GetParent()) {
            const auto* f = t->GetMemberFuncIter();
            for (std::uint32_t i = 0; f && i < t->GetNumMemberFuncs(); ++i) {
                const char* n = f[i].func ? f[i].func->GetName().c_str() : nullptr;
                if (n && detail::SameName(n, a_name)) return true;
            }
        }
        return false;
    }

    // who an Actor[] holds, in its order (0 for an empty place: the others keep their positions)
    std::vector<RE::FormID> ScriptActors(const RE::BSScript::Variable* a_var)
    {
        std::vector<RE::FormID> out;
        if (!a_var || !a_var->IsArray()) return out;
        const auto arr = a_var->GetArray();
        if (!arr) return out;
        for (std::uint32_t i = 0; i < arr->size() && i < 16; ++i) {
            auto* a = (*arr)[i].Unpack<RE::Actor*>();
            out.push_back(a ? a->GetFormID() : 0);
        }
        return out;
    }

    // a SexLab thread's step (on the Papyrus thread its script runs on, inside its SendModEvent)
    void SexLabStepCpp(const SKSE::ModCallbackEvent& a_event)
    {
        const char* name = a_event.eventName.c_str();
        const auto  step = ClassifySexLabStep(name ? name : "");
        if (step == SexLabStep::kOther) return;
        const char* arg = a_event.strArg.c_str();
        const int   thread = SexLabThreadNumber(arg ? arg : "");
        if (thread < 0 || !a_event.sender) return;
        auto obj = ThreadScript(a_event.sender);
        if (!obj) return;   // another mod's event of the same name
        SceneEvent e;
        e.kind = step == SexLabStep::kEnd ? 1 : 0;
        e.thread = SexLabSceneId(thread);
        e.framework = Framework::kSexLab;
        if (const auto* pos = obj->GetVariable("_Positions")) {   // SexLab P+
            e.actors = ScriptActors(pos);
            // a new stage's step: the last stage in P+'s stage history now is the stage before (P+ adds the new one
            // only after this step - SexLab.h PlusStagePoll)
            std::string last;
            if (step == SexLabStep::kNewStage)
                if (const auto* h = obj->GetVariable("_StageHistory"); h && h->IsArray())
                    if (const auto arr = h->GetArray())
                        for (auto i = arr->size(); i > 0 && last.empty(); --i)
                            if ((*arr)[i - 1].IsString()) last = (*arr)[i - 1].GetString();
            const bool       canAsk = HasFunction(obj.get(), "GetActiveScene") && HasFunction(obj.get(), "GetActiveStage");
            const auto        now = static_cast<std::int64_t>(GetTickCount64());
            const RE::FormID  quest = a_event.sender->GetFormID();   // (the game's memory: read before our lock)
            const std::string stepName(name ? name : "");
            std::scoped_lock  l(g_slLock);
            if (step == SexLabStep::kEnd) {
                g_slPlus.erase(thread);
            } else {
                auto& p = g_slPlus[thread];
                p.quest = quest;
                p.actors = e.actors;
                if (!p.checked) {
                    p.checked = true, p.canAsk = canAsk;
                    if (!canAsk) SKSE::log::warn("SexLab P+ thread {}: its script has no GetActiveScene / GetActiveStage - its stages stay unknown (no saved profiles)", thread);
                }
                if (step == SexLabStep::kPlaces) {
                    e.stage = p.poll.confirm.current;   // the stage stays (as far as it is known)
                } else {
                    p.poll.Step(now, step == SexLabStep::kNewStage, std::move(last));   // asked for until it is taken
                    e.newStage = step == SexLabStep::kNewStage;
                }
            }
            SKSE::log::info("SexLab P+ thread {}: {} - {} in the scene{}", thread, stepName, e.actors.size(), e.stage.empty() ? "" : ", stage " + e.stage);
            if (e.actors.empty()) return;
            std::scoped_lock s(g_sceneLock);
            g_sceneEvents.push_back(std::move(e));
            return;
        }
        e.actors = ScriptActors(obj->GetVariable("::Positions_var"));   // classic SexLab
        if (e.kind == 0) {
            const auto* st = obj->GetVariable("::Stage_var");
            const auto* an = obj->GetVariable("::Animation_var");
            std::string registry;
            if (an && an->IsObject())
                if (const auto ao = an->GetObject())
                    if (const auto* reg = ao->GetVariable("::Registry_var"); reg && reg->IsString()) registry = reg->GetString();
            e.stage = SexLabStageKey(registry, st && st->IsInt() ? st->GetSInt() : 0);
        }
        SKSE::log::info("SexLab thread {}: {} - {} in the scene{}", thread, name, e.actors.size(), e.stage.empty() ? "" : ", stage " + e.stage);
        if (e.actors.empty()) return;
        std::scoped_lock s(g_sceneLock);
        g_sceneEvents.push_back(std::move(e));
    }

    // P+'s stage calls for one scene (the main thread). The VM copies the argument values while dispatching; the small
    // argument object is deliberately not freed afterwards (a few bytes, no guessing about who owns it).
    bool AskStage(RE::FormID a_quest, int a_thread, std::uint32_t a_round)
    {
        auto  obj = ThreadScript(RE::TESForm::LookupByID(a_quest));
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!obj || !vm) return false;
        static const char* const kCalls[2] = { "GetActiveScene", "GetActiveStage" };
        for (int w = 0; w < 2; ++w) {
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new SlReply(a_thread, a_round, w) };
            if (!vm->DispatchMethodCall(obj, RE::BSFixedString(kCalls[w]), RE::MakeFunctionArguments(), cb)) return false;
        }
        return true;
    }

    // the main thread, every frame: P+'s answers (a stage that came back twice becomes its scene's - the event goes out
    // with it), then whoever is due is asked again. A scene none of whose actors SexLab still has is dropped. The game's
    // own code (the form lookups, SexLab's faction) runs with none of our locks held: a fault in there (caught by the
    // frame's fault net) leaves nothing of ours locked - a lock held at a fault would stay held for good
    struct SlDue
    {
        int                     thread = -1;
        std::vector<RE::FormID> actors;
        bool                    anyone = false;   // one of them is still in a SexLab scene
    };
    void PollSexLabPlus()
    {
        if (!g_slOn.load()) return;
        const auto                                               now = static_cast<std::int64_t>(GetTickCount64());
        std::vector<SlDue>                                       due;
        std::vector<std::tuple<RE::FormID, int, std::uint32_t>> ask;
        {
            std::scoped_lock l(g_slLock);
            if (g_slPlus.empty()) {
                g_slAnswers.clear();
                return;
            }
            for (auto& a : g_slAnswers) {
                auto it = g_slPlus.find(a.thread);
                if (it == g_slPlus.end()) continue;
                auto&       p = it->second;
                std::string key;
                if (!p.poll.Answer(a.round, a.what, std::move(a.value), now, key)) continue;
                SKSE::log::info("SexLab P+ thread {}: stage {} (scene {}, its stage {})", a.thread, key, p.poll.scene, p.poll.stage);
                SceneEvent e;
                e.kind = 0;
                e.thread = SexLabSceneId(a.thread);
                e.actors = p.actors;
                e.stage = key;
                e.framework = Framework::kSexLab;
                std::scoped_lock s(g_sceneLock);
                g_sceneEvents.push_back(std::move(e));
            }
            g_slAnswers.clear();
            for (auto& [thread, p] : g_slPlus)
                if (p.canAsk && p.poll.Due(now)) due.push_back({ thread, p.actors });
        }
        if (due.empty()) return;
        for (auto& d : due)   // (no lock held: the game's code)
            for (auto id : d.actors) d.anyone = d.anyone || SexLabActive(RE::TESForm::LookupByID<RE::Actor>(id));
        {
            std::scoped_lock l(g_slLock);
            for (auto& d : due) {
                // a step came meanwhile (the scene ended, moved on, or its actors changed): looked at again next frame
                auto it = g_slPlus.find(d.thread);
                if (it == g_slPlus.end() || !it->second.poll.Due(now) || it->second.actors != d.actors) continue;
                if (!d.anyone) {
                    SKSE::log::info("SexLab P+ thread {}: none of its actors is in a SexLab scene any more - not asked again", d.thread);
                    g_slPlus.erase(it);
                    continue;
                }
                auto& p = it->second;
                if (++g_slRounds == 0) ++g_slRounds;   // (a round is never 0)
                p.poll.Asked(now, g_slRounds);
                ask.emplace_back(p.quest, d.thread, g_slRounds);
            }
        }
        for (auto& [quest, thread, round] : ask)
            if (!AskStage(quest, thread, round)) {
                static int told = 0;
                if (told++ < 5) SKSE::log::warn("SexLab P+ thread {}: its stage couldn't be asked for (its script isn't bound?)", thread);
            }
    }

    // ------------------------------------------------------------------------------------------------ actors
    namespace SF = SP::Surface;
    namespace HC = SP::Hands;

    // one shape of someone's 3D as the hands see it (the hands-on-skin section below): the geometry and its skin
    // partition held (compared, and read only while the shape is still in her 3D), the role its own data gives it, the scan
    // going on and the last finished one - in use while a new one is scanned - with its skinning of this frame
    struct SurfShape
    {
        RE::NiPointer<RE::BSGeometry>      geom;
        RE::NiPointer<RE::NiSkinPartition> part;
        std::uintptr_t                     data = 0, buffer = 0;   // partition 0's vertex data / buffer when scanned (compared only)
        std::string                        name, shader;
        SF::Role                           first = SF::Role::kUnreadable;   // FirstRole
        SF::Role                           settled = SF::Role::kUnreadable; // ... and as the last settle left it
        std::string                        settledWhy;
        bool                               haveSettled = false;
        SF::ShapeScan                      scan;
        SF::SurfaceMesh                    mesh;
        bool                               have = false;     // mesh is a finished scan
        bool                               logged = false;   // its line is in the log
        bool                               seen = false;     // (a look at her shapes)
        SF::Posed                          posed;            // its skinning this frame (one per mesh: it learns how far a pose stretches it)
        SF::ScanKey                        key;
        std::uint64_t                      sig = 0;
        double                             ms = 0.0;         // the scan's cost
        int                                steps = 0;
        int                                swaps = 0, rereads = 0;   // (the log: its vertex data swapped, read again)
        std::vector<SF::Xf>                live, worlds;     // (scratch)
    };
    // someone's skin and clothes, read from her 3D (once per 3D, looked at again every second); her own hands' shape
    struct SurfaceCache
    {
        RE::NiAVObject*                         root = nullptr;   // the 3D it is read from (compared only)
        std::vector<std::unique_ptr<SurfShape>> shapes;
        std::vector<SF::Layer>                  layers;           // what a hand rests on: her finished layers ...
        std::vector<SurfShape*>                 layerShapes;      // ... their shapes
        std::array<HC::HandShape, 2>            hands{};          // her own hands, from her hand mesh
        bool                                    ready = false;    // every shape read once: the layers and hands are there
        bool                                    dirty = true;     // a shape changed: its roles settle again once none is being read
        float                                   look = 0.0f;      // s to the next look at her shapes
        std::size_t                             sigTurn = 0;      // whose rest positions are compared next
        double                                  ms = 0.0;         // the first read's cost ...
        int                                     frames = 0;       // ... over this many frames
        std::uint64_t                           frameSeen = 0;
        std::array<SF::Xf, kBoneCount>          trackedLive{}, trackedPost{};
        std::array<std::uint8_t, kBoneCount>    trackedOk{};
    };

    struct Tracked
    {
        RE::FormID                                            id = 0;
        RE::ActorHandle                                       handle;
        std::string                                           name;
        bool                                                  player = false, female = false;
        bool                                                  ending = false;
        float                                                 endingFor = 0.0f;
        std::unique_ptr<Rig<Node>>                            rig;
        RE::NiPointer<RE::NiAVObject>                         root;   // the 3D the rig was resolved on (kept alive)
        std::array<RE::NiPointer<RE::NiAVObject>, kBoneCount> keep;   // the bones (kept alive while we hold pointers)
        int                                                   brokenFrames = 0;
        bool                                                  distant = false;   // too far from the camera for points
        // for the log: frames in a row the game didn't animate her (our mark still on her pelvis - PoseEngine.h
        // UndrawnMark), and whether she was on screen when it stopped
        int                                                   stillFrames = 0, stillLogs = 0;
        float                                                 stillTime = 0.0f;
        bool                                                  stillOnScreen = false;
        V3                                                    stillAt{ -1.0f, -1.0f, -1.0f };   // her head on screen then (x, y, depth)
        // Fabulous Poser 1.1: where she is (the profiles are per stage and position in the scene)
        std::int32_t                                          thread = -1;
        int                                                   position = -1;
        std::string                                           stage;
        bool                                                  profilePending = false;   // her stage's profile goes on her once her rig is there
        Framework                                             framework = Framework::kOStim;   // who runs her scene
        // the skin probe (compared only, never dereferenced): the 3D waited on, the 3D last probed
        RE::NiAVObject*                                       probeRoot = nullptr;
        RE::NiAVObject*                                       probedRoot = nullptr;
        float                                                 probeWait = 0.0f;
        // hands resting on skin - each hand's contact (kept over a 3D rebuild: its spot is in an engine bone's
        // space), and her skin as a hand finds it (read anew on a new 3D)
        std::array<HC::HandContact, 2>                        contacts{};
        // TKL: a touch session's pose that lifts her off the ground lets her sink back onto it (TouchGround)
        float                                                 drop = 0.0f, groundBase = 0.0f;
        bool                                                  groundKnown = false;
        std::unique_ptr<SurfaceCache>                         surface;
    };
    std::uint64_t g_frameNo = 0;   // main thread: RunFrame's count
    std::vector<std::unique_ptr<Tracked>> tracked;   // main thread only

    std::array<RE::BSFixedString, kBoneCount>& BoneNames()
    {
        static std::array<RE::BSFixedString, kBoneCount> names = [] {
            std::array<RE::BSFixedString, kBoneCount> n;
            for (int b = 0; b < kBoneCount; ++b) n[b] = GetAnatomy().boneNames[b].c_str();
            return n;
        }();
        return names;
    }

    bool CategoryShown(const HandleDef& h, int a_id)
    {
        switch (h.cat) {
        case Category::kHead:
            return cfg.showHead;
        case Category::kTorso:
            return cfg.showTorso;
        case Category::kBreast:
            return cfg.showBreasts;
        case Category::kArm:
            return cfg.showArms;
        case Category::kHand:
            return (a_id == SH(0, hFingers) || a_id == SH(1, hFingers)) ? cfg.showFingers && cfg.showHands : cfg.showHands;
        case Category::kLeg:
            return cfg.showLegs;
        case Category::kFoot:
            return (a_id == SH(0, hToes) || a_id == SH(1, hToes)) ? cfg.showToes && cfg.showFeet : cfg.showFeet;
        case Category::kHips:
            return cfg.showKneel;
        default:
            return true;
        }
    }

    // which of the player's own points there are (PlayerPoints): none (not posable at all), the whole body (every
    // point anyone of his / her sex has), or the older set - the arms and hands, a man also his kneel (ShowKneel) and with it
    // his thighs, knees and feet (when ShowLegs / ShowFeet shows them, as everyone's)
    std::string OwnPointsText(bool a_female)
    {
        if (cfg.playerPoints == 0) return "no points";
        if (cfg.playerPoints == 2) return "the whole body";
        const bool kneel = !a_female && cfg.showKneel, thighs = kneel && (cfg.showLegs || cfg.showFeet);
        if (!kneel) return "arms and hands";
        return thighs ? "arms, hands, legs and the kneel" : "arms, hands and the kneel";
    }

    void DecideFor(Tracked& t)
    {
        auto&       r = *t.rig;
        const auto& an = GetAnatomy();
        r.playerWhole = t.player && cfg.playerPoints == 2;   // before DecideCapabilities, which reads it
        r.touch = t.framework == Framework::kTouch;          // TKL: her whole body point
        DecideCapabilities(r, an);
        // None - not one point of the player's own; the older rule "the kneel switched off takes a man player's
        // thighs, knees and feet too" only with Arms and hands (with the whole body ShowKneel is the kneel's switch, as on
        // anyone)
        const bool ownOff = t.player && cfg.playerPoints == 0;
        for (int h = 0; h < kHandleCount; ++h) {
            const auto& def = an.handles[h];
            const bool  thighsOff = t.player && cfg.playerPoints == 1 && !cfg.showKneel && def.playerMale;
            if (!CategoryShown(def, h) || ownOff || thighsOff) r.handleOk[h] = false;
        }
        // what no point shows any more is let go (it eases back into the animation; no profile sets it again): the kneel's
        // movements on anyone, and every movement of the player's own (a setting switched mid-scene)
        for (int d = 0; d < kDofCount; ++d)
            if (r.dofOk[d] && (d == kHipHeight || d == kHipForward || t.player) && !Posable(r, an, d)) r.dof[d].locked = false, r.dof[d].held = false;
    }

    // (re)build the rig on a new 3D: bones by name, who is under whom, the XPMSE layout check; the user's movements
    // carry over (a rebuilt 3D mid-scene keeps her pose)
    void Resolve(Tracked& t, RE::NiAVObject* a_root)
    {
        const auto& an = GetAnatomy();
        std::array<DofState, kDofCount> keepDofs{};
        StanceWindow                    keepStance{}, keepKneelStance{};   // how steadily he has stood (the kneel's gate); knelt
        if (t.rig) keepDofs = t.rig->dof, keepStance = t.rig->stance, keepKneelStance = t.rig->kneelStance;
        t.rig = std::make_unique<Rig<Node>>();
        t.surface.reset();   // the skin is read anew on a new 3D (never a cache by a root address alone)
        t.root.reset(a_root);
        auto& r = *t.rig;
        r.dof = keepDofs;
        r.stance = keepStance, r.kneelStance = keepKneelStance;
        r.player = t.player, r.female = t.female;
        auto& names = BoneNames();
        int   found = 0;
        for (int b = 0; b < kBoneCount; ++b) {
            auto* o = a_root->GetObjectByName(names[b]);
            r.node[b] = o;
            t.keep[b].reset(o);
            found += o != nullptr;
        }
        // XPMSE layout: each limb's next bone lies along the bone's +z (the axes in Anatomy.h assume it)
        struct Pair
        {
            int parent, child;
        };
        std::vector<Pair> pairs = { { kNeck, kHead } };
        for (int s = 0; s < 2; ++s) {
            pairs.push_back({ SB(s, sThigh), SB(s, sCalf) });
            pairs.push_back({ SB(s, sCalf), SB(s, sFoot) });
            pairs.push_back({ SB(s, sFoot), SB(s, sToe) });
            pairs.push_back({ SB(s, sUpperArm), SB(s, sForearm) });
            pairs.push_back({ SB(s, sForearm), SB(s, sHand) });
            for (int f = 0; f < 5; ++f)
                for (int j = 0; j < 2; ++j) pairs.push_back({ Finger(s, f, j), Finger(s, f, j + 1) });
        }
        std::string bad;
        for (auto& p : pairs) {
            auto* c = r.node[p.child];
            if (!r.node[p.parent] || !c) continue;
            const V3 d = Norm(ToV3(c->local.translate));
            if (d.z < 0.85f) {
                bad += std::format("{}{}", bad.empty() ? "" : ", ", an.boneNames[p.child]);
                // that joint and everything after it is left to the animation
                for (int b = 0; b < kBoneCount; ++b) {
                    bool below = false;
                    for (auto* x = r.node[b]; x; x = x->parent)
                        if (x == c) {
                            below = true;
                            break;
                        }
                    if (below) r.node[b] = nullptr;
                }
            }
        }
        for (int a = 0; a < kBoneCount; ++a)
            for (int b = 0; b < kBoneCount; ++b) {
                if (!r.node[a] || !r.node[b]) continue;
                for (auto* x = r.node[b]; x; x = x->parent)
                    if (x == r.node[a]) {
                        r.sub[a][b] = true;
                        break;
                    }
            }
        DecideFor(t);
        int dofs = 0, points = 0;
        for (int d = 0; d < kDofCount; ++d) dofs += r.dofOk[d];
        for (int h = 0; h < kHandleCount; ++h) points += r.handleOk[h];
        SKSE::log::info("{}: skeleton read - {} of {} bones, {} of {} movements, {} points ({}){}", t.name, found, kBoneCount, dofs, kDofCount, points,
            t.player ? std::format("the player, {} - {}", t.female ? "female" : "male", OwnPointsText(t.female)) : std::string(t.female ? "female" : "male"),
            bad.empty() ? "" : " - not the XPMSE layout, left alone: " + bad);
    }

    void Track(RE::FormID a_id)
    {
        for (auto& t : tracked)
            if (t->id == a_id) {
                if (t->ending) {
                    t->ending = false;   // back in a scene
                    SKSE::log::info("{}: in a scene again", t->name);
                }
                return;
            }
        auto* a = RE::TESForm::LookupByID<RE::Actor>(a_id);
        if (!a) return;
        auto*      base = a->GetActorBase();
        const bool female = base && base->GetSex() == RE::SEX::kFemale;
        // the player: for his / her own points - none of them (PlayerPoints = 0), not posable at all
        if (a->IsPlayerRef() && cfg.playerPoints == 0) return;
        auto t = std::make_unique<Tracked>();
        t->id = a_id;
        t->handle = a->GetHandle();
        t->name = NameOf(a);
        t->player = a->IsPlayerRef();
        t->female = female;
        SKSE::log::info("{}: in a scene - posable{}", t->name, t->player ? " (your own points: " + OwnPointsText(t->female) + ")" : std::string());
        tracked.push_back(std::move(t));
    }

    void LetGo(Tracked& t, const char* a_why)
    {
        if (t.ending) return;
        t.ending = true;
        t.endingFor = 0.0f;
        g_frozen.Remove(t.id);   // never left frozen
        if (t.rig)
            for (auto& d : t.rig->dof) d.locked = false, d.held = false;
        SKSE::log::info("{}: {} - easing back into the animation", t.name, a_why);
    }

    // the 0.5 s check (a missed stop event): is she still in a scene of the framework that runs hers
    bool StillInScene(const Tracked& t, RE::Actor* a)
    {
        if (t.framework == Framework::kTouch) return Bridge::TouchHas(t.id);   // TKL
        if (t.framework == Framework::kSexLab) return g_slOn.load() && SexLabActive(a);
        return !threads || threads->getActor(a) != nullptr;
    }
    // the player is in a scene (of either)
    bool PlayerInScene(RE::Actor* a_player)
    {
        if (!a_player) return false;
        if (Bridge::TouchActive()) return true;   // TKL
        return (threads && threads->getActor(a_player) != nullptr) || (g_slOn.load() && SexLabActive(a_player));
    }

    // ------------------------------------------------------------------------------------------------ the frame
    Interaction<Node> ui;
    std::array<bool, 9> touchHeld{};   // TKL: breast (0-5) and head (6-8) movements the touch session holds (TouchBreasts)
    bool                reachWas = false;   // TKL: the touch session's reach drags the player's hand point this frame
    Style             style;
    bool              showDown = false;   // the show key is held (as far as the main thread knows)
    int               keyUpFrames = 0;
    float             keyUpFor = 0.0f;
    bool              tipShown = false;
    double            worstMs = 0.0;
    std::int64_t      nextStatus = 0;
    RE::NiCamera*     camera = nullptr;
    // the panel (main thread): its state, its look, each profile's last clear (what its Undo puts back), and what
    // can keep it down this frame (set at the top of each of RunFrame's ways through, before the frame's input)
    Panel                      panel;
    PanelStyle                 panelStyle;
    std::array<ClearResult, 5> lastClear;   // [0] = profile 1
    PanelWorld                 panelWorld;
    PanelDrawWatch             panelWatch;   // an open panel the UI menu never draws closes

    // ------------------------------------------------------------------------------------------------ profiles (1.1)
    // Saved alignments per scene stage (OStim's scene nodes, SexLab's stages - SexLab.h; Profiles.h): one file per stage
    // in Documents\My Games\Skyrim Special Edition\SKSE\<name>\Profiles. The profile in use (1 .. 5, 0 = off) goes on
    // everyone as they enter a stage; the save key writes what is locked into it, the profile key moves to the next one
    // (off after 5) and puts that on everyone. Off: stages put nothing on anyone (the locks stay as they are, as before 1.1).
    int                                            g_profile = 0;   // main thread
    std::unordered_map<std::string, StageProfiles> g_stages;        // what each stage's file holds (read once)

    std::filesystem::path ProfileDir()
    {
        auto dir = SKSE::log::log_directory();
        return dir ? *dir / SP_NAME / "Profiles" : std::filesystem::path{};
    }

    StageProfiles& StageData(const std::string& a_stage)
    {
        auto it = g_stages.find(a_stage);
        if (it != g_stages.end()) return it->second;
        StageProfiles sp;
        if (const auto dir = ProfileDir(); !dir.empty()) {
            std::ifstream in(dir / StageFileName(a_stage), std::ios::binary);
            if (in) {
                const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (ParseStage(text, sp)) SKSE::log::info("profiles: stage {} - read its file", a_stage);
            }
        }
        return g_stages.emplace(a_stage, std::move(sp)).first->second;
    }

    bool WriteStageFile(const std::string& a_stage, const StageProfiles& a_sp)
    {
        const auto dir = ProfileDir();
        if (dir.empty()) return false;
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const auto path = dir / StageFileName(a_stage), tmp = dir / (StageFileName(a_stage) + ".tmp");
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) return false;
            out << WriteStage(SP_TITLE, a_stage, a_sp);
            if (!out) return false;
        }
        std::filesystem::rename(tmp, path, ec);   // whole or not at all (never a half-written file)
        return !ec;
    }

    // "1 movement", "3 movements"
    std::string Movements(std::size_t a_n) { return std::format("{} movement{}", a_n, a_n == 1 ? "" : "s"); }

    bool HandsOn();   // (below, with the hands' fault switch)

    // hands resting on skin in a profile: the scene position of whoever has this id in t's scene (-1: nobody there) ...
    int PositionIn(const Tracked& a_t, std::uint32_t a_id)
    {
        for (auto& tp : tracked)
            if (tp->id == a_id && tp->thread == a_t.thread && !tp->ending) return tp->position;
        return -1;
    }
    // ... and who stands at a position of t's scene (0: nobody)
    std::uint32_t IdAt(const Tracked& a_t, int a_position)
    {
        if (a_position < 0) return 0;
        for (auto& tp : tracked)
            if (tp->position == a_position && tp->thread == a_t.thread && !tp->ending) return tp->id;
        return 0;
    }

    // her stage's profile on her (off: nothing; a_offLetsGo: off lets every lock go - the profile key reaching "off").
    // with the hands it saved resting on whoever stands where they rested (Profiles.h ApplyContacts); a hand resting
    // on someone the profile doesn't have lets go
    void ApplyProfileTo(Tracked& t, bool a_offLetsGo)
    {
        if (!t.rig || t.position < 0 || t.stage.empty()) return;
        const auto& an = GetAnatomy();
        // (with hands on skin off nobody is there to put a hand back on - the log says none was, and its grips let go)
        auto        idAt = [&](int a_position) { return HandsOn() ? IdAt(t, a_position) : 0u; };
        int         letGo = 0;
        if (g_profile == 0) {
            if (a_offLetsGo) {
                Apply(*t.rig, an, t.position, {});
                ApplyContacts(t.contacts, *t.rig, an, t.position, {}, t.id, idAt, &letGo);
                if (letGo) SKSE::log::info("{}: profiles off - {} hand{} let go", t.name, letGo, letGo == 1 ? "" : "s");
            }
            return;
        }
        const auto& slot = StageData(t.stage).slots[std::size_t(g_profile - 1)];
        const int   set = Apply(*t.rig, an, t.position, slot);
        const int   put = ApplyContacts(t.contacts, *t.rig, an, t.position, slot, t.id, idAt, &letGo);
        // (the same words for anyone, men and women alike)
        SKSE::log::info("{}: profile {} of stage {} put on (position {}, {}{}{})", t.name, g_profile, t.stage, t.position, Movements(std::size_t(set)),
            put ? std::format(", {} hand{} put back on skin", put, put == 1 ? "" : "s") : std::string(),
            letGo ? std::format(", {} hand{} let go", letGo, letGo == 1 ? "" : "s") : std::string());
    }

    // the save key's save, into profile a_slot (1..5) - the profile in use, or 1 while off (ProfileSave); the
    // panel's Save buttons, into the profile over which it was pressed. Saved, that profile is in use from then on (what
    // it holds for this stage is what is locked now: nothing changes on anyone). What came of it, for the panel
    // a_panel - the panel's Save: with nothing locked it keeps the profile as it was (emptying it is Clear's, which has an Undo)
    PanelSaved ProfileSaveInto(int a_slot, bool a_panel = false)
    {
        if (!cfg.profiles) return ui.messages.push_back("saved profiles are off (MCM)"), PanelSaved::kOff;
        a_slot = std::clamp(a_slot, 1, kProfileSlots);
        // every stage someone posable is in (usually one): its profile becomes what is locked on the people in it now. A
        // stage two scenes play at once (two couples nearby) is saved from ONE of them - the player's, else the first
        std::map<std::string, std::int32_t> sceneOf;
        for (auto& tp : tracked) {
            auto& t = *tp;
            if (!t.rig || t.ending || t.position < 0 || t.stage.empty()) continue;
            const auto it = sceneOf.find(t.stage);
            if (it == sceneOf.end()) sceneOf.emplace(t.stage, t.thread);
            else if (t.player) it->second = t.thread;
        }
        std::map<std::string, std::vector<ProfileValue>> byStage;
        for (auto& tp : tracked) {
            auto& t = *tp;
            if (!t.rig || t.ending || t.position < 0 || t.stage.empty() || sceneOf[t.stage] != t.thread) continue;
            auto v = Capture(*t.rig, GetAnatomy(), t.position);
            // and the hands resting locked on someone of the scene (where, on whom: Profiles.h CaptureContacts)
            const auto hands = CaptureContacts(*t.rig, t.contacts, GetAnatomy(), t.position, [&](std::uint32_t a_id) { return PositionIn(t, a_id); });
            v.insert(v.end(), hands.begin(), hands.end());
            auto& dst = byStage[t.stage];
            dst.insert(dst.end(), v.begin(), v.end());
        }
        if (byStage.empty()) {
            // nothing saved: nothing changes (profiles stay off when they were - the stage's profile, put on once its key
            // comes, must not take the pose). SexLab P+ names a new stage a moment after it starts
            bool unknown = false;
            for (auto& tp : tracked)
                unknown = unknown || (tp->rig && !tp->ending && tp->position >= 0 && tp->stage.empty() && tp->framework == Framework::kSexLab);
            if (!unknown) return ui.messages.push_back("no scene stage to save"), PanelSaved::kNoStage;
            ui.messages.push_back(g_profile == 0 ? std::string("this stage isn't known yet - save again in a moment") :
                                                   std::format("this stage isn't known yet - its profile {} goes on in a moment, save after that", g_profile));
            return PanelSaved::kNotYet;
        }
        if (a_panel) {
            bool any = false;
            for (const auto& [stage, values] : byStage) any = any || !values.empty();
            if (!any) return ui.messages.push_back(std::format("nothing locked to save - profile {} kept as it was", a_slot)), PanelSaved::kNothing;
        }
        g_profile = a_slot;   // (saving while off: into profile 1, which is then in use)
        bool anySaved = false, anyFailed = false;
        for (auto& [stage, values] : byStage) {
            auto& sp = StageData(stage);
            sp.slots[std::size_t(g_profile - 1)] = values;
            const bool ok = WriteStageFile(stage, sp);
            // the movements (a hand's contact lines aren't movements) and the hands resting on skin
            std::size_t moves = 0, hands = 0;
            for (const auto& v : values) {
                if (!IsContactLine(v)) ++moves;
                else if (v.movement == HC::ContactName(0, "kind") || v.movement == HC::ContactName(1, "kind")) ++hands;   // (one a hand)
            }
            const std::string what = Movements(moves) + (hands ? std::format(", {} hand{} on skin", hands, hands == 1 ? "" : "s") : std::string());
            SKSE::log::info("profiles: stage {} - profile {} {} ({}){}", stage, g_profile, values.empty() ? "cleared" : "saved", what, ok ? "" : " - the file could NOT be written");
            ui.messages.push_back(!ok ? std::format("profile {} could not be saved (see the log)", g_profile) :
                                  values.empty() ? std::format("profile {} cleared for this stage", g_profile) :
                                                   std::format("profile {} saved for this stage ({})", g_profile, what));
            anySaved = anySaved || !values.empty(), anyFailed = anyFailed || !ok;
        }
        return anyFailed ? PanelSaved::kFailed : anySaved ? PanelSaved::kSaved : PanelSaved::kEmptied;
    }
    // the save key: into the profile in use (off: into profile 1)
    void ProfileSave() { (void)ProfileSaveInto(g_profile == 0 ? 1 : g_profile); }

    // the profile in use becomes a_profile (0 = off) and goes on everyone (the profile key's and the panel's)
    void SetProfile(int a_profile)
    {
        if (!cfg.profiles) return ui.messages.push_back("saved profiles are off (MCM)");
        g_profile = std::clamp(a_profile, 0, kProfileSlots);
        bool saved = false;
        for (auto& tp : tracked) {
            ApplyProfileTo(*tp, true);
            if (g_profile && !tp->stage.empty() && !StageData(tp->stage).slots[std::size_t(g_profile - 1)].empty()) saved = true;
        }
        ui.messages.push_back(g_profile == 0 ? std::string("profiles off") :
                              saved          ? std::format("profile {}", g_profile) :
                                               std::format("profile {} (empty here: the plain animation)", g_profile));
    }

    void ProfileCycle() { SetProfile(g_profile >= kProfileSlots ? 0 : g_profile + 1); }

    // after the panel's Clear of a profile (or its Undo): the cache of what the files hold dropped, and - when that
    // profile is the one in use - it put on everyone again: cleared, it is empty now, so what it locked eases back into the
    // animation (undone, it goes on again). Another profile in use is left alone: nothing of the cleared one is on anyone,
    // and putting it on again would let go of the locks made by hand since
    void ReapplyProfiles(int a_changed)
    {
        g_stages.clear();
        if (cfg.profiles && g_profile != 0 && g_profile == a_changed)
            for (auto& tp : tracked) ApplyProfileTo(*tp, true);
    }

    // the panel's Clear: profile a_slot taken out of every stage file - each file it was in moved into Cleared
    // profiles\<now> profile N as it was, the file without it in its place (ProfileFiles.h); the other profiles stay
    void ClearProfile(int a_slot)
    {
        if (a_slot < 1 || a_slot > kProfileSlots) return;
        auto&      last = lastClear[std::size_t(a_slot - 1)];
        const auto dir = ProfileDir();
        last = {};
        if (dir.empty()) {
            SKSE::log::error("panel: clear profile {} - no profiles folder (no log directory), nothing moved", a_slot);
            panel.ClearDone(a_slot, 0, 1);
            return;
        }
        SYSTEMTIME st{};
        GetLocalTime(&st);
        last = ClearProfileFiles(dir, dir.parent_path() / "Cleared profiles", BackupStamp(st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond), a_slot);
        const auto& c = last;
        if (c.found == 0) SKSE::log::info("panel: clear profile {} - no stage holds it", a_slot);
        else
            SKSE::log::info("panel: clear profile {} - taken out of {} of {} stage file{}, the files as they were moved into {}{}{}", a_slot, c.cleared, c.found,
                c.found == 1 ? "" : "s", c.backup.empty() ? std::string("nowhere") : PathText(c.backup),
                c.failed ? std::format(", {} could NOT be cleared", c.failed) : std::string(), c.error.empty() ? std::string() : " - " + c.error);
        if (!c.files.empty()) ReapplyProfiles(a_slot);   // (nothing changed: nothing let go)
        panel.ClearDone(a_slot, c.cleared, c.failed);
    }

    // ... and its Undo while the panel stays open (one per clear)
    void UndoClearProfile(int a_slot)
    {
        if (a_slot < 1 || a_slot > kProfileSlots) return;
        auto&            last = lastClear[std::size_t(a_slot - 1)];
        const UndoResult u = UndoClear(ProfileDir(), last);
        SKSE::log::info("panel: undo the clear of profile {} - {} stage file{} back{}{}{}", a_slot, u.back, u.back == 1 ? "" : "s",
            u.kept ? std::format(", {} kept as they are (saved again since)", u.kept) : std::string(), u.failed ? std::format(", {} could NOT be put back", u.failed) : std::string(),
            u.error.empty() ? std::string() : " - " + u.error);
        last = {};   // (one undo per clear)
        if (u.back > 0) ReapplyProfiles(a_slot);
        panel.UndoDone(a_slot, u.back, u.kept, u.failed);
    }

    // ------------------------------------------------------------------------------------------------ freeze (1.1)
    // The freeze key holds the player's scene still (Freeze.h): everyone in it with points, and the player. Anyone
    // leaving the scene, the scene ending, a load, posing switched off or a fault lets them play on - nobody is ever left
    // frozen.
    void Unfreeze(const char* a_why)
    {
        if (!g_frozen.Any()) return;
        g_frozen.Clear();
        SKSE::log::info("freeze: the scene plays on ({})", a_why);
    }

    void FreezeToggle()
    {
        if (g_frozen.Any()) {
            Unfreeze("the freeze key");
            ui.messages.push_back("scene playing");
            return;
        }
        std::int32_t scene = -1;   // the player's scene (others nearby play on)
        for (auto& tp : tracked)
            if (tp->player && tp->thread >= 0) scene = tp->thread;
        for (auto& tp : tracked)
            if (!tp->ending && (scene < 0 || tp->thread == scene)) g_frozen.Add(tp->id);
        if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && g_inScene.load()) g_frozen.Add(pc->GetFormID());
        SKSE::log::info("freeze: {} held still (scene {})", g_frozen.Count(), scene);
        ui.messages.push_back(g_frozen.Any() ? "scene frozen" : "nothing to freeze here");
    }

    // what keeps the overlay down right now ("" = nothing): the game paused, or a menu the cursor / keys belong to
    const char* MenuBlocks()
    {
        auto* u = RE::UI::GetSingleton();
        if (!u) return "no UI";
        if (u->GameIsPaused()) return "the game is paused";
        static const RE::BSFixedString console{ "Console" }, dialogue{ "Dialogue Menu" }, loading{ "Loading Menu" }, fader{ "Fader Menu" },
            mapMenu{ "MapMenu" }, journal{ "Journal Menu" }, inventory{ "InventoryMenu" }, tween{ "TweenMenu" };
        for (auto* n : { &console, &dialogue, &loading, &fader, &mapMenu, &journal, &inventory, &tween })
            if (u->IsMenuOpen(*n)) return n->c_str();
        return "";
    }

    std::string KeyName(int a_dik)
    {
        switch (a_dik) {
        case 0x38: return "Left Alt";
        case 0xB8: return "Right Alt";
        case 0x1D: return "Left Ctrl";
        case 0x9D: return "Right Ctrl";
        case 0x2A: return "Left Shift";
        case 0x36: return "Right Shift";
        case 0x39: return "Space";
        case 0x0F: return "Tab";
        case 0x3A: return "Caps Lock";
        default: break;
        }
        static const char* row1 = "QWERTYUIOP", * row2 = "ASDFGHJKL", * row3 = "ZXCVBNM";
        if (a_dik >= 0x10 && a_dik <= 0x19) return std::string(1, row1[a_dik - 0x10]);
        if (a_dik >= 0x1E && a_dik <= 0x26) return std::string(1, row2[a_dik - 0x1E]);
        if (a_dik >= 0x2C && a_dik <= 0x32) return std::string(1, row3[a_dik - 0x2C]);
        return std::format("key {:#x}", a_dik);
    }

    // world -> pixels with the game's own camera transform
    Projector MakeProjector()
    {
        Projector p;
        const float W = float(g_screenW.load() ? g_screenW.load() : RE::BSGraphics::Renderer::GetScreenSize().width);
        const float H = float(g_screenH.load() ? g_screenH.load() : RE::BSGraphics::Renderer::GetScreenSize().height);
        p.width = W > 0 ? W : 1920.0f, p.height = H > 0 ? H : 1080.0f;
        p.camPos = camera ? ToV3(camera->world.translate) : V3{};
        auto*       cam = camera;
        const float w = p.width, h = p.height;
        const V3    cp = p.camPos;
        p.project = [cam, w, h, cp](const V3& a_p, V2& a_out, float& a_depth) {
            if (!cam) return false;
            // a point behind the camera is not on screen (the engine's own call would place its mirror image -
            // Interaction.h AheadOfCamera); the screen point's y is the same for every camera pose (EngineScreenToPixels)
            if (!AheadOfCamera(cam->GetRuntimeData().worldToCam, a_p)) return false;
            float x = 0, y = 0, z = 0;
            if (!RE::NiCamera::WorldPtToScreenPt3(cam->GetRuntimeData().worldToCam, cam->GetRuntimeData2().port, RE::NiPoint3{ a_p.x, a_p.y, a_p.z }, x, y, z, 1e-5f))
                return false;
            if (!std::isfinite(x) || !std::isfinite(y)) return false;
            a_out = EngineScreenToPixels(x, y, w, h);
            a_depth = Len(a_p - cp);
            return a_depth > 1.0f;
        };
        return p;
    }

    // her head on screen right now? (a_at = the game's own normalized screen x, y and depth; false when it isn't in front
    // of the camera or lies outside the frame) - for the log
    bool HeadOnScreen(const Rig<Node>& r, V3& a_at)
    {
        a_at = { -1.0f, -1.0f, -1.0f };
        if (!camera || !r.Has(kHead)) return false;
        const V3& h = r.pre.t[kHead];
        float     x = -1.0f, y = -1.0f, z = -1.0f;
        if (!RE::NiCamera::WorldPtToScreenPt3(camera->GetRuntimeData().worldToCam, camera->GetRuntimeData2().port, RE::NiPoint3{ h.x, h.y, h.z }, x, y, z, 1e-5f))
            return false;
        a_at = { x, y, z };
        return std::isfinite(x) && std::isfinite(y) && x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f;
    }

    // for the log only - nothing depends on it (the projector has no convention left to measure): once, the camera
    // as seen at someone's head - up in the world up on screen, how many pixels 10 units are there, how far away. Someone
    // other than the player first (in first person the player's own head sits at the lens)
    void CheckScreenY(const std::vector<ActorEntry<Node>>& a_shown)
    {
        static bool told = false;
        if (told || !camera || a_shown.empty()) return;
        const Projector p = MakeProjector();
        for (int pass = 0; pass < 2; ++pass)
            for (auto& e : a_shown) {
                const auto& r = *e.rig;
                if (!r.Has(kHead) || r.player != (pass == 1)) continue;
                const V3 head = r.post.t[kHead];
                V2       a, b;
                float    da = 0.0f, db = 0.0f;
                if (!p.project(head, a, da) || !p.project(head + V3{ 0, 0, 10 }, b, db)) continue;
                if (std::fabs(a.y - b.y) < 2.0f) continue;   // a view straight down: another head, or later
                told = true;
                SKSE::log::info("screen check: {} ({:.0f} px for 10 units at a head {:.0f} units from the camera; screen {:.0f} x {:.0f})",
                    b.y < a.y ? "up in the world is up on screen, as expected" : "up in the world is DOWN on screen", a.y - b.y, da, p.width, p.height);
                return;
            }
    }

    // ---- the panel on the main thread (Panel.h; its input InputRoute.h)
    void EnsureUiMenu(bool a_now = false);   // (below)

    // the screen's pixel space (the projector's)
    V2 ScreenSizeNow()
    {
        const float W = float(g_screenW.load() ? g_screenW.load() : RE::BSGraphics::Renderer::GetScreenSize().width);
        const float H = float(g_screenH.load() ? g_screenH.load() : RE::BSGraphics::Renderer::GetScreenSize().height);
        return { W > 0 ? W : 1920.0f, H > 0 ? H : 1080.0f };
    }

    // what the panel shows: the profile in use, and which profiles hold something for the player's stage (else the stage
    // of the first one posable)
    PanelModel PanelModelNow()
    {
        PanelModel m;
        m.profile = g_profile;
        m.profilesOn = cfg.profiles;
        const Tracked* who = nullptr;
        for (auto& tp : tracked) {
            if (tp->ending || tp->stage.empty()) continue;
            if (!who || (tp->player && !who->player)) who = tp.get();
        }
        if (who) {
            const auto& sp = StageData(who->stage);
            m.stageKnown = true;
            for (std::size_t s = 0; s < m.saved.size() && s < sp.slots.size(); ++s) m.saved[s] = !sp.slots[s].empty();
        }
        return m;
    }

    // the panel closes from outside (a game menu, the scene's end, posing off, a load, the panel key ...): what it was
    // asked this frame is dropped, and the input hook lets go of the mouse and Esc at its next poll
    void PanelHide(const char* a_why)
    {
        (void)panel.TakeCommands();
        g_panelDrop = true;
        if (!panel.Open()) return;
        panel.Hide();
        {
            std::scoped_lock l(g_uiLock);
            g_panelView.open = false;   // (gone from the menu at once, whatever this frame publishes)
        }
        SKSE::log::info("panel: closed ({})", a_why);
    }
    // ... and can't be opened now either (RunFrame's ways that don't pose: posing off, nobody posable, a menu)
    void PanelDown(const char* a_why)
    {
        // (the hook can have opened it only while it was ready: an open may still be on its way)
        if (g_panelReady.exchange(false) || panel.Open()) PanelHide(a_why);
    }

    // what the input hook said about the panel (in the order it happened)
    void PanelSaid(int a_say)
    {
        if (a_say == kPanelOpened || a_say == kPanelRefused) {
            const char* why = PanelBlocks(panelWorld);
            if (a_say == kPanelRefused || why) {
                if (a_say == kPanelOpened) g_panelDrop = true;   // (the hook opened it: it lets go at its next poll)
                SKSE::log::info("panel: asked for, but it can't be shown now - {}", why ? why : "not ready yet");
                if (why && panelWorld.inScene && !panelWorld.blocked) ui.messages.push_back(std::format("the panel can't be shown now: {}", why));
                return;
            }
            g_panelDrop = false;   // (a drop still pending was for the panel closed before this one opened - both in one frame)
            V2         at;
            const bool fromPoints = ui.Active();   // the panel's cursor starts where the points' cursor was
            if (fromPoints) at = ui.Cursor();
            ui.SetActive(false);
            (void)panel.TakeCommands();
            lastClear = {};   // (an Undo is the panel's while it stays open; the backups stay)
            panel.cfg.cursorSpeed = cfg.cursorSpeed;
            const V2 size = ScreenSizeNow();
            panel.Show(size.x, size.y, PanelModelNow(), fromPoints ? &at : nullptr);
            panelWatch.Open(std::uint32_t(GetTickCount()), g_panelDraws.load());
            EnsureUiMenu(true);
            SKSE::log::info("panel: open");
            return;
        }
        // kPanelClosed (the panel key), kPanelDropped (the hook let go of it: a game menu, the pause, no frame of it lately)
        if (panel.Open()) PanelHide(a_say == kPanelClosed ? "the panel key" : "the input hook let go of it");
    }

    void DrainInput()
    {
        std::vector<InEvent> evs;
        {
            std::scoped_lock l(g_inLock);
            evs.swap(g_inQueue);
        }
        for (auto& e : evs) {
            switch (e.kind) {
            case InKind::kShowDown:
                showDown = true, keyUpFrames = 0, keyUpFor = 0.0f;
                break;
            case InKind::kShowUp:
                showDown = false;
                break;
            default:
                break;
            }
            // the overlay goes on / off in the order things happened (a click right after the key counts); not
            // while the panel is open (the mouse is the panel's)
            const bool can = (showDown || reachWas) && g_inScene.load() && !g_blocked.load() && !panel.Open();   // TKL: reachWas
            ui.SetActive(can);
            // the save / profile / freeze keys also with the panel open (the show key held in the scene)
            const bool keys = ui.Active() || (panel.Open() && showDown && g_inScene.load());
            switch (e.kind) {
            case InKind::kLockDown:
                ui.LockKey(true);
                break;
            case InKind::kLockUp:
                ui.LockKey(false);
                break;
            case InKind::kSave:
                if (keys) ProfileSave();
                break;
            case InKind::kCycle:
                if (keys) ProfileCycle();
                break;
            case InKind::kFreeze:
                if (keys) FreezeToggle();
                break;
            case InKind::kButton:
                if (panel.Open()) panel.Button(e.a, e.down);
                else ui.Button(e.a, e.down);
                break;
            case InKind::kWheel:
                if (!panel.Open()) ui.Wheel(e.a);
                break;
            case InKind::kMove:
                if (panel.Open()) panel.Move(e.x, e.y);
                else ui.MouseMove(e.x, e.y);
                break;
            case InKind::kPanel:
                PanelSaid(e.a);
                break;
            case InKind::kPanelEsc:
                panel.Esc();   // (the confirm step steps back; else it closes - PanelFrame tells the hook)
                break;
            default:
                break;
            }
        }
    }

    // the show key really still down? (a lost focus / missed release must not leave the overlay up)
    void CheckShowKey(float a_dt)
    {
        if (!showDown) return;
        if (Bridge::PoseMode()) return;   // TKL: held by the touch session, not by a key
        bool down = true;
        bool focus = true;
        auto* rd = RE::BSGraphics::Renderer::GetRendererDataSingleton();
        const HWND hwnd = rd ? reinterpret_cast<HWND>(rd->renderWindows[0].hWnd) : nullptr;
        if (hwnd && GetForegroundWindow() != hwnd) down = false, focus = false;
        if (auto* dm = RE::BSInputDeviceManager::GetSingleton())
            if (auto* kb = dm->GetKeyboard()) down = down && (kb->GetRuntimeData().curState[cfg.showKey & 0xFF] & 0x80) != 0;
        keyUpFrames = down ? 0 : keyUpFrames + 1;
        keyUpFor = down ? 0.0f : keyUpFor + a_dt;
        // the release event comes within a frame; this only catches one that never came (the focus went away): a
        // quarter of a second of "up", never a one-frame hiccup of the key state / the focus (3 frames = 25 ms at 120 fps)
        if (keyUpFrames >= 3 && keyUpFor >= 0.25f) {
            showDown = false;
            g_dropOwnership = true;
            SKSE::log::info("the show key isn't down any more ({}) - overlay off", focus ? "its release was missed" : "the game lost the focus");
        }
    }

    // ---- the points as part of the game's UI - a Scaleform menu of our own over an empty 1280x720 movie
    // (Interface\<SP_NAME>.swf, the same frame as TrueHUD's and Better Third Person Selection's overlay movies), set up
    // the way TrueHUD sets up its HUD menu (always open, no input context, no mouse cursor, a see-through background)
    // and drawn with Scaleform's drawing API the way TrueHUD draws its debug shapes (lineStyle / beginFill / moveTo /
    // curveTo / endFill). Only we show or hide it: TrueHUD's own menu hides itself whenever the game's input context
    // isn't plain gameplay - as in an OStim scene.
    // Each item has a clip of its own (UiCanvas.h): drawn once, then only moved / scaled / faded.
    constexpr const char* kUiMenu = SP_NAME "Points";

    // UiCanvas's Api on the menu's movie (the menu's AdvanceMovie only - the main thread)
    struct GfxClips
    {
        RE::GFxMovieView*         movie = nullptr;
        RE::GFxValue              root;
        std::vector<RE::GFxValue> clips;

        bool CreateClip(int a_index, int a_depth)
        {
            if (!movie || !root.IsDisplayObject()) return false;
            // (_root.createEmptyMovieClip(name, depth) - through Invoke, the one way into the movie this plugin uses, as
            // TrueHUD does for all of its drawing)
            RE::GFxValue args[2];
            movie->CreateString(&args[0], std::format("p{}", a_index).c_str());
            args[1] = double(a_depth);
            RE::GFxValue clip;
            if (!root.Invoke("createEmptyMovieClip", &clip, args, 2) || !clip.IsDisplayObject()) return false;
            if (clips.size() <= std::size_t(a_index)) clips.resize(std::size_t(a_index) + 1);
            clips[std::size_t(a_index)] = clip;
            return true;
        }
        // a circle path of radius a_r round the clip's origin: 8 quadratic arcs (TrueHUD's DrawPoint2D)
        static void Circle(RE::GFxValue& a_clip, double a_r)
        {
            RE::GFxValue start[2]{ a_r, 0.0 };
            a_clip.Invoke("moveTo", nullptr, start, 2);
            constexpr double kStep = 3.14159265358979323846 / 4.0;
            const double     controlR = a_r / std::cos(kStep * 0.5);
            for (int i = 1; i <= 8; ++i) {
                const double a = kStep * i, m = a - kStep * 0.5;
                RE::GFxValue seg[4]{ controlR * std::cos(m), controlR * std::sin(m), a_r * std::cos(a), a_r * std::sin(a) };
                a_clip.Invoke("curveTo", nullptr, seg, 4);
            }
        }
        void Redraw(int a_index, const std::vector<UiShape>& a_shapes)
        {
            auto& c = clips[std::size_t(a_index)];
            c.Invoke("clear");
            for (const auto& s : a_shapes) {
                const double r = double(s.radius) * kUiUnit;
                if (s.kind == UiShape::kDisc) {
                    RE::GFxValue noLine[3]{ 0.0, 0.0, 0.0 };
                    c.Invoke("lineStyle", nullptr, noLine, 3);
                    RE::GFxValue fill[2]{ double(s.rgb), double(s.alpha) * 100.0 };   // (AS2: alpha 0 - 100)
                    c.Invoke("beginFill", nullptr, fill, 2);
                    Circle(c, r);
                    c.Invoke("endFill");
                } else {
                    RE::GFxValue line[3]{ std::max(1.0, double(s.width) * kUiUnit), double(s.rgb), double(s.alpha) * 100.0 };
                    c.Invoke("lineStyle", nullptr, line, 3);
                    Circle(c, r);
                }
            }
            RE::GFxValue noLine[3]{ 0.0, 0.0, 0.0 };
            c.Invoke("lineStyle", nullptr, noLine, 3);
        }
        void SwapDepths(int a_index, int a_depth)
        {
            RE::GFxValue d{ double(a_depth) };
            clips[std::size_t(a_index)].Invoke("swapDepths", nullptr, &d, 1);
        }
        void Place(int a_index, float a_x, float a_y, float a_scalePct, float a_alphaPct)
        {
            RE::GFxValue::DisplayInfo di;   // (x / y in stage units, scale and alpha in percent - TrueHUD's widgets' units)
            di.SetPosition(a_x, a_y);
            di.SetScale(a_scalePct, a_scalePct);
            di.SetAlpha(a_alphaPct);
            di.SetVisible(true);
            clips[std::size_t(a_index)].SetDisplayInfo(di);
        }
        void Hide(int a_index)
        {
            RE::GFxValue::DisplayInfo di;
            di.SetVisible(false);
            clips[std::size_t(a_index)].SetDisplayInfo(di);
        }
    };

    // PanelCanvas's Api (Panel.h) on the same movie: the panel in a container clip of its own over the points'
    // clips, its texts in text fields made at runtime with the game's own font (the textWidth check: Panel.h TitleWidth)
    struct GfxPanel
    {
        RE::GFxMovieView*                     movie = nullptr;
        RE::GFxValue                          root, box;
        std::array<RE::GFxValue, kPanelSlots> clips, texts;

        bool Container()
        {
            if (!movie || !root.IsDisplayObject()) return false;
            RE::GFxValue a[2];
            movie->CreateString(&a[0], "fpPanel");
            a[1] = 30000.0;   // over the points' clips (depths 1..n)
            return root.Invoke("createEmptyMovieClip", &box, a, 2) && box.IsDisplayObject();
        }
        void Frame(float x, float y, float xs, float ys, bool v)
        {
            RE::GFxValue::DisplayInfo di;
            di.SetPosition(x, y);
            di.SetScale(xs, ys);
            di.SetVisible(v);
            box.SetDisplayInfo(di);
        }
        bool CreateClip(int s, int depth)
        {
            RE::GFxValue a[2];
            movie->CreateString(&a[0], std::format("c{}", s).c_str());
            a[1] = double(depth);
            return box.Invoke("createEmptyMovieClip", &clips[std::size_t(s)], a, 2) && clips[std::size_t(s)].IsDisplayObject();
        }
        bool CreateText(int s, int depth)
        {
            const std::string name = std::format("t{}", s);
            RE::GFxValue      a[6];
            movie->CreateString(&a[0], name.c_str());
            a[1] = double(depth), a[2] = 0.0, a[3] = 0.0, a[4] = 10.0, a[5] = 10.0;
            auto& t = texts[std::size_t(s)];
            box.Invoke("createTextField", &t, a, 6);
            if (!t.IsDisplayObject()) box.GetMember(name.c_str(), &t);   // (AS2 before Flash 8 returns nothing: the field by its name)
            if (!t.IsDisplayObject()) return false;
            t.SetMember("embedFonts", RE::GFxValue(true));
            t.SetMember("selectable", RE::GFxValue(false));
            t.SetMember("multiline", RE::GFxValue(false));
            t.SetMember("wordWrap", RE::GFxValue(false));
            return true;
        }
        void SetText(int s, const PanelDraw& d)
        {
            auto&        t = texts[std::size_t(s)];
            const double lineH = double(d.size) * 1.25 + 4.0;   // (a text field's 2-pixel gutters)
            t.SetMember("_x", RE::GFxValue(double(d.r.x)));
            t.SetMember("_y", RE::GFxValue(double(d.r.y) + (double(d.r.h) - lineH) * 0.5));
            t.SetMember("_width", RE::GFxValue(double(d.r.w)));
            t.SetMember("_height", RE::GFxValue(lineH));
            RE::GFxValue fmt, font, align;
            movie->CreateObject(&fmt, "TextFormat");
            movie->CreateString(&font, d.weight ? "$EverywhereMediumFont" : "$EverywhereFont");
            movie->CreateString(&align, d.align == 1 ? "center" : d.align == 2 ? "right" : "left");
            fmt.SetMember("font", font);
            fmt.SetMember("size", RE::GFxValue(double(d.size)));
            fmt.SetMember("color", RE::GFxValue(double(d.rgb)));
            fmt.SetMember("align", align);
            t.Invoke("setNewTextFormat", nullptr, &fmt, 1);
            t.SetText(d.text.c_str());
            t.Invoke("setTextFormat", nullptr, &fmt, 1);
            t.SetMember("_alpha", RE::GFxValue(double(d.alpha) * 100.0));
        }
        float TextWidth(int s)
        {
            RE::GFxValue w;
            return texts[std::size_t(s)].GetMember("textWidth", &w) && w.IsNumber() ? float(w.GetNumber()) : -1.0f;
        }
        // a rectangle with rounded corners (quadratic curves)
        static void RoundRect(RE::GFxValue& c, const PanelRect& r, float a_corner)
        {
            const double k = std::clamp(double(a_corner), 0.0, std::min(double(r.w), double(r.h)) * 0.5);
            const double x0 = r.x, y0 = r.y, x1 = double(r.x) + r.w, y1 = double(r.y) + r.h;
            auto         moveTo = [&](double x, double y) {
                RE::GFxValue p[2]{ x, y };
                c.Invoke("moveTo", nullptr, p, 2);
            };
            auto lineTo = [&](double x, double y) {
                RE::GFxValue p[2]{ x, y };
                c.Invoke("lineTo", nullptr, p, 2);
            };
            auto curveTo = [&](double cx, double cy, double x, double y) {
                RE::GFxValue p[4]{ cx, cy, x, y };
                c.Invoke("curveTo", nullptr, p, 4);
            };
            moveTo(x0 + k, y0);
            lineTo(x1 - k, y0), curveTo(x1, y0, x1, y0 + k);
            lineTo(x1, y1 - k), curveTo(x1, y1, x1 - k, y1);
            lineTo(x0 + k, y1), curveTo(x0, y1, x0, y1 - k);
            lineTo(x0, y0 + k), curveTo(x0, y0, x0 + k, y0);
        }
        void DrawShapes(int s, const PanelDraw& d)
        {
            auto& c = clips[std::size_t(s)];
            c.Invoke("clear");
            RE::GFxValue noLine[3]{ 0.0, 0.0, 0.0 };
            for (const auto& b : d.boxes) {
                if (b.lineA > 0.0f) {
                    RE::GFxValue line[3]{ double(b.lineW), double(b.line), double(b.lineA) * 100.0 };
                    c.Invoke("lineStyle", nullptr, line, 3);
                } else {
                    c.Invoke("lineStyle", nullptr, noLine, 3);
                }
                RE::GFxValue fill[2]{ double(b.fill), double(b.fillA) * 100.0 };
                c.Invoke("beginFill", nullptr, fill, 2);
                RoundRect(c, b.r, b.corner);
                c.Invoke("endFill");
            }
            for (const auto& l : d.strokes) {
                if (l.pts.size() < 2) continue;
                RE::GFxValue line[3]{ double(l.width), double(l.rgb), double(l.alpha) * 100.0 };
                c.Invoke("lineStyle", nullptr, line, 3);
                RE::GFxValue p[2]{ double(l.pts[0].x), double(l.pts[0].y) };
                c.Invoke("moveTo", nullptr, p, 2);
                for (std::size_t i = 1; i < l.pts.size(); ++i) {
                    RE::GFxValue q[2]{ double(l.pts[i].x), double(l.pts[i].y) };
                    c.Invoke("lineTo", nullptr, q, 2);
                }
            }
            for (const auto& sh : d.circles) {   // GfxClips::Redraw's shapes, in pixels: radius x circleR
                const double r = double(sh.radius) * d.circleR;
                if (sh.kind == UiShape::kDisc) {
                    c.Invoke("lineStyle", nullptr, noLine, 3);
                    RE::GFxValue fill[2]{ double(sh.rgb), double(sh.alpha) * 100.0 };
                    c.Invoke("beginFill", nullptr, fill, 2);
                    GfxClips::Circle(c, r);
                    c.Invoke("endFill");
                } else {
                    RE::GFxValue line[3]{ std::max(1.0, double(sh.width) * d.circleR), double(sh.rgb), double(sh.alpha) * 100.0 };
                    c.Invoke("lineStyle", nullptr, line, 3);
                    GfxClips::Circle(c, r);
                }
            }
            c.Invoke("lineStyle", nullptr, noLine, 3);
        }
        void Place(int s, float x, float y)
        {
            RE::GFxValue::DisplayInfo di;
            di.SetPosition(x, y);
            clips[std::size_t(s)].SetDisplayInfo(di);
        }
        void Show(int s, bool text, bool v)
        {
            RE::GFxValue::DisplayInfo di;
            di.SetVisible(v);
            (text ? texts : clips)[std::size_t(s)].SetDisplayInfo(di);
        }
    };
    static_assert(PanelApi<GfxPanel>);

    class PointsMenu : public RE::IMenu
    {
    public:
        PointsMenu()
        {
            depthPriority = 0;   // under every game menu (TrueHUD's); at 3 it sat over the Tab menu and froze it
            menuFlags.set(RE::UI_MENU_FLAGS::kAlwaysOpen);
            menuFlags.set(RE::UI_MENU_FLAGS::kRequiresUpdate);
            menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
            inputContext = Context::kNone;
            auto* sm = RE::BSScaleformManager::GetSingleton();
            // the loader TrueHUD loads its HUD movie with (this very overload) - Interface\<SP_NAME>.swf
            const bool ok = sm && sm->LoadMovieEx(this, SP_NAME, [](RE::GFxMovieDef*) {}) && uiMovie;
            if (ok) {
                uiMovie->SetMouseCursorCount(0);   // no input (TrueHUD's way)
                uiMovie->SetBackgroundAlpha(0.0f);
                uiMovie->GetVariable(&api_.root, "_root");
                api_.movie = uiMovie.get();
                panelApi_.root = api_.root;   // the panel's container goes on the same _root
                panelApi_.movie = uiMovie.get();
            }
            g_uiMenuState = ok && api_.root.IsDisplayObject() ? 1 : 2;
            g_panelStale = false;   // a new movie holds nothing of an old panel
            const RE::GRectF r = ok ? uiMovie->GetVisibleFrameRect() : RE::GRectF{};
            if (g_uiMenuState.load() == 1)
                SKSE::log::info("overlay: the points menu is up (Interface\\{}.swf, visible stage {:.0f},{:.0f} - {:.0f},{:.0f})", SP_NAME, r.left, r.top, r.right, r.bottom);
            else
                SKSE::log::error("overlay: Interface\\{}.swf couldn't be loaded as the points menu - the points can't be drawn in the UI", SP_NAME);
        }
        static RE::IMenu* Creator() { return new PointsMenu(); }

        void AdvanceMovie(float a_interval, std::uint32_t a_currentTime) override
        {
            if (g_uiMenuState.load() == 1 && !DrawSafe()) {
                g_uiMenuState = 3;
                SKSE::log::error("overlay: a fault while laying the points into the UI menu - drawn over the swap chain from now on");
                PanelOff();   // the panel isn't drawn any more either - its last look goes
            }
            // the panel, under a guard of its own - a fault there turns the panel off for the session, the points go on
            if (g_uiMenuState.load() == 1 && g_panelUiState.load() != 3 && !PanelSafe()) {
                g_panelUiState = 3;
                SKSE::log::error("panel: a fault while laying the panel into the UI menu - the panel is off for this session (the points go on)");
                PanelOff();
            }
            if (uiMovie) uiMovie->Advance(a_interval);
            (void)a_currentTime;
        }

    private:
        void Draw()
        {
            if (g_faulted.load()) {
                // after a fault in our frame nothing more is published: the last points go (and g_uiLock isn't
                // taken - the fault may have left it held)
                frame_ = UiFrame{};
            } else {
                std::scoped_lock l(g_uiLock);
                frame_ = g_uiFrame;
            }
            const RE::GRectF r = uiMovie->GetVisibleFrameRect();
            const UiRect     rect{ r.left, r.top, r.right, r.bottom };
            UiCanvas<GfxClips>::Stats st;
            canvas_.Update(api_, frame_, rect, &st);
            if (st.placed) ++g_uiFramesDrawn;
            if (st.redrawn) g_uiRedraws += std::uint32_t(st.redrawn);
            if (st.placed && !told_) {
                told_ = true;
                SKSE::log::info("overlay: {} points laid into the UI menu (stage {:.0f} x {:.0f}, from {:.0f} x {:.0f} pixels)", st.placed, rect.right - rect.left,
                    rect.bottom - rect.top, frame_.width, frame_.height);
            }
        }
        // a C++ exception stays here (destructors run); a fault in the movie is caught by DrawSafe. (g_uiLock is let go
        // before the first call into the movie - a fault never leaves it held.)
        bool DrawCatch()
        {
            try {
                Draw();
                return true;
            } catch (...) {
                return false;
            }
        }
        bool DrawSafe()
        {
            __try {
                return DrawCatch();
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        // the panel - its look copied under g_uiLock (let go before the movie is touched), laid into its own clips
        void DrawPanel()
        {
            if (g_faulted.load()) {   // (as Draw: nothing more comes, the lock isn't taken)
                panelView_.open = false;
            } else {
                std::scoped_lock l(g_uiLock);
                if (g_panelView.open) panelView_ = g_panelView, panelW_ = g_panelW, panelH_ = g_panelH;
                else panelView_.open = false;   // (closed: nothing copied)
            }
            if (!panelView_.open && !panelUp_) return;   // (never opened, or hidden already: not a call into the movie)
            const RE::GRectF r = uiMovie->GetVisibleFrameRect();
            const UiRect     rect{ r.left, r.top, r.right, r.bottom };
            if (!panelCanvas_.Update(panelApi_, panelView_, rect, panelW_, panelH_)) {
                if (!panelRefused_) panelRefused_ = true, SKSE::log::error("panel: the UI menu's movie refused the panel's clip - it can't be drawn");
                return;
            }
            panelUp_ = panelView_.open;
            if (panelUp_) ++g_panelDraws;   // (PanelDrawWatch)
            if (const float tw = panelCanvas_.TitleWidth(); tw >= 0.0f && g_panelTitleW.load() < 0.0f) g_panelTitleW = tw;
        }
        bool PanelCatch()
        {
            try {
                DrawPanel();
                return true;
            } catch (...) {
                return false;
            }
        }
        bool PanelSafe()
        {
            __try {
                return PanelCatch();
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        // after a fault the panel is never drawn again: its container is hidden so no last (half-drawn) look of it
        // stays on screen - under a guard of its own; if even that faults, the main thread closes the menu (g_panelStale)
        void HideBox()
        {
            RE::GFxValue::DisplayInfo di;
            di.SetVisible(false);
            panelApi_.box.SetDisplayInfo(di);
        }
        bool HideBoxSafe()
        {
            __try {
                HideBox();
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
        void PanelOff()
        {
            panelUp_ = false;
            if (!panelApi_.box.IsDisplayObject()) return;   // (never made: nothing of it on screen)
            if (HideBoxSafe()) {
                SKSE::log::info("panel: its container is hidden");
                return;
            }
            g_panelStale = true;
            SKSE::log::error("panel: its container couldn't be hidden either - the UI menu closes");
        }

        GfxClips           api_;
        UiCanvas<GfxClips> canvas_;
        UiFrame            frame_;
        bool               told_ = false;
        // the panel's
        GfxPanel              panelApi_;
        PanelCanvas<GfxPanel> panelCanvas_;
        PanelView             panelView_;
        float                 panelW_ = 1920.0f, panelH_ = 1080.0f;
        bool                  panelUp_ = false, panelRefused_ = false;
    };

    // the menu is open (it is opened the first time the points go to the UI; a load may close it - opened again)
    // a_now - at once (the panel opening), not once a second
    void EnsureUiMenu(bool a_now)
    {
        auto* u = RE::UI::GetSingleton();
        if (!u || u->IsMenuOpen(kUiMenu)) return;
        static std::int64_t next = 0;
        const auto          now = static_cast<std::int64_t>(GetTickCount64());
        if (now < next && !a_now) return;
        next = now + 1000;
        if (auto* q = RE::UIMessageQueue::GetSingleton()) q->AddMessage(kUiMenu, RE::UI_MESSAGE_TYPE::kShow, nullptr);
    }

    // ... and closed again once nobody is posable (a scene over). Left open after a scene it could freeze the game's
    // Tab menu (no way into the magic / inventory menus); with nobody posable the menu doesn't exist at all (TrueHUD
    // closes its own the same way)
    void CloseUiMenu(const char* a_why)
    {
        auto* u = RE::UI::GetSingleton();
        if (!u || !u->IsMenuOpen(kUiMenu)) return;
        static std::int64_t next = 0;
        const auto          now = static_cast<std::int64_t>(GetTickCount64());
        if (now < next) return;
        next = now + 500;
        if (auto* q = RE::UIMessageQueue::GetSingleton()) q->AddMessage(kUiMenu, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        SKSE::log::info("overlay: the points menu closes ({})", a_why);
    }

    // where this frame's points go: 1 = over the swap chain (in Present), 2 = in our UI menu. Auto = the UI - it
    // shows on every setup (an upscaler's stand-in swap chain, ENB, other overlays in Present alike); over the swap chain
    // only when chosen, when the menu can't be had - or, in auto, while the game's menus are hidden (tm: the UI isn't
    // drawn at all then) on a setup where Present reaches the screen
    int DrawPathNow()
    {
        int  path = cfg.drawWith == 0 ? 2 : cfg.drawWith;
        bool menusHidden = false;
        if (path == 2 && g_uiMenuState.load() >= 2) path = 1;   // the menu couldn't be made / faulted
        if (path == 2 && cfg.drawWith == 0 && !g_upscaled.load() && !g_enbPresent.load())
            if (auto* u = RE::UI::GetSingleton(); u && !u->IsShowingMenus()) path = 1, menusHidden = true;
        static int told = 0;
        if (const int now = path * 2 + (menusHidden ? 1 : 0); now != told) {
            told = now;
            const char* setup = g_upscaled.load() ? ", an upscaler's stand-in swap chain" : g_enbPresent.load() ? ", ENB presents the frames" : "";
            SKSE::log::info("overlay: the points are drawn {}{}", path == 2 ? (cfg.drawWith == 0 ? "in the game's UI (auto" : "in the game's UI (DrawPointsWith = ui") :
                                                                  menusHidden       ? "over the swap chain in Present (auto - the game's menus are hidden" :
                                                                  cfg.drawWith == 1 ? "over the swap chain in Present (DrawPointsWith = direct" :
                                                                                      "over the swap chain in Present (the UI menu can't be had",
                std::string(setup) + ")");
        }
        return path;
    }

    // the panel's texts in our own letters (PanelLetters 2; auto: once the game's font measured the title at 1 px
    // or less - the font isn't there)
    bool PanelOwnLetters()
    {
        if (cfg.panelLetters != 0) return cfg.panelLetters == 2;
        const float w = g_panelTitleW.load();
        return w >= 0.0f && w <= 1.0f;
    }

    // the panel's frame (after the points' EndFrame, before Publish): what it was used for this frame, then -
    // unless something keeps it down now - the heartbeat the input hook watches, what it shows, its timers
    void PanelFrame(float a_dt)
    {
        // a confirmed Clear runs only while the panel stays up to show its result and offer Undo (closed this frame
        // - for a reason, or on the panel right after - it is dropped: nothing is moved); a Save only while nothing keeps
        // the panel down; Undo runs whenever asked (it only puts files back)
        const char* why = PanelBlocks(panelWorld);
        for (const auto& c : panel.TakeCommands()) {
            switch (c.what) {
            case PanelAction::kSelect:
                SetProfile(c.profile);   // (the profile key's messages)
                break;
            case PanelAction::kSave:
                if (!why) {
                    const int        was = g_profile;
                    const PanelSaved r = ProfileSaveInto(c.profile, true);   // (the save key's messages)
                    if (g_profile != was) SKSE::log::info("panel: saved into profile {} - it is in use now (was {})", g_profile, was ? std::to_string(was) : "off");
                    panel.SaveDone(c.profile, r);
                } else {
                    ui.messages.push_back(std::format("nothing saved - the panel closed ({})", why));   // (logged with the messages)
                }
                break;
            case PanelAction::kClear:
                if (!why && panel.Open()) ClearProfile(c.profile);
                else ui.messages.push_back(std::format("nothing cleared - the panel closed ({})", why ? why : "on the panel"));   // (logged with the messages)
                break;
            case PanelAction::kUndo:
                UndoClearProfile(c.profile);
                break;
            case PanelAction::kClose:   // its x, or Esc: the hook lets go at its next poll
                g_panelDrop = true;
                SKSE::log::info("panel: closed (on the panel)");
                break;
            }
        }
        if (!panel.Open()) return;
        if (why) return PanelHide(why);
        // open, but nothing of it reached the screen for a second (PanelDrawWatch): closed, not left holding the
        // mouse and Esc unseen
        if (panelWatch.Frame(std::uint32_t(GetTickCount()), g_panelDraws.load())) {
            ui.messages.push_back("the panel can't be shown now: it couldn't be drawn");
            return PanelHide("it couldn't be drawn - nothing of it reached the UI menu for a second");
        }
        g_panelBeatMs = std::uint32_t(GetTickCount());   // (only here: the hook lets go of an open panel once this is old)
        const V2 size = ScreenSizeNow();
        panel.cfg.cursorSpeed = cfg.cursorSpeed;
        panel.SetModel(PanelModelNow());
        panel.Tick(a_dt, size.x, size.y);
        EnsureUiMenu();   // (a load may have closed it)
        static bool toldWidth = false;
        if (const float tw = g_panelTitleW.load(); !toldWidth && tw >= 0.0f) {
            toldWidth = true;
            SKSE::log::info("panel: the title measures {:.0f} px{}", tw,
                tw > 1.0f                ? " - the game's font" :
                cfg.panelLetters == 1    ? " - the game's font is NOT there (PanelLetters = 2 draws our own letters)" :
                cfg.panelLetters == 0    ? " - the game's font is NOT there: our own letters from now on" :
                                           "");
        }
    }

    // for the log: the player's own head points hidden / shown again (first person - Interaction.h OwnHeadHidden)
    void NoteOwnHead(const std::vector<ActorEntry<Node>>& a_shown)
    {
        static int was = -1, told = 0;
        int        now = -1;
        float      away = 0.0f;
        const V3   cam = camera ? ToV3(camera->world.translate) : V3{};
        for (auto& e : a_shown) {
            const auto& r = *e.rig;
            if (!r.player || !r.handleLive[hForehead] || !r.Has(kHead)) continue;
            now = OwnHeadHidden(r, GetAnatomy().handles[hForehead], cam, ui.cfg) ? 1 : 0;
            away = Len(r.post.t[kHead] - cam);
        }
        if (now < 0 || now == was) return;
        if ((was >= 0 || now == 1) && told < 20) {
            ++told;
            SKSE::log::info("first person: your own head points are {} (the camera {:.1f} units from your head)", now ? "hidden" : "shown again", away);
        }
        was = now;
    }

    void Publish()
    {
        OverlayFrame f;
        if (ui.Fade() > 0.0f && !(reachWas && !showDown)) {   // TKL: the reach shows no points
            style.opacity = cfg.opacity, style.glow = cfg.glow, style.size = cfg.pointSize;
            BuildOverlay(ui.Points(), ui.Cursor(), ui.Active(), ui.Dragging(), ui.Fade(), float(g_screenH.load() ? g_screenH.load() : 1080), style, f);
        }
        // the UI menu draws them (in the pixel space the projector measured them in); Present draws nothing
        UiFrame uf;
        if (!f.items.empty() && DrawPathNow() == 2) {
            const float W = float(g_screenW.load() ? g_screenW.load() : RE::BSGraphics::Renderer::GetScreenSize().width);
            const float H = float(g_screenH.load() ? g_screenH.load() : RE::BSGraphics::Renderer::GetScreenSize().height);
            uf.frame = std::move(f);
            uf.width = W > 0 ? W : 1920.0f, uf.height = H > 0 ? H : 1080.0f, uf.scale = cfg.uiSize;
            f = OverlayFrame{};
            EnsureUiMenu();
        }
        // the panel's look - in our UI menu whatever draws the points (the panel's cursor is the points' cursor)
        static bool panelPublished = false;   // (what was published last is an open panel)
        PanelView   pv;
        if (panel.Open()) {
            panelStyle.cursorScale = cfg.uiSize;
            BuildPanelView(panel, SP_TITLE, CursorItem(panel.Cursor(), panel.Height(), style, false), PanelOwnLetters(), panelStyle, pv);
        }
        {
            std::scoped_lock l(g_uiLock);
            g_uiFrame = std::move(uf);   // (empty: the menu hides every clip)
            if (pv.open || panelPublished) {
                panelPublished = pv.open;
                g_panelW = panel.Width(), g_panelH = panel.Height();
                g_panelView = std::move(pv);
            }
        }
        std::scoped_lock l(g_drawLock);
        g_drawFrame = std::move(f);
        g_drawAny = !g_drawFrame.items.empty();
    }

    void ProcessSceneEvents(bool a_track)
    {
        std::vector<SceneEvent> evs;
        {
            std::scoped_lock l(g_sceneLock);
            evs.swap(g_sceneEvents);
        }
        for (auto& e : evs) {
            if (e.kind == 0) {
                if (!a_track) continue;
                for (std::size_t i = 0; i < e.actors.size(); ++i) {
                    const auto id = e.actors[i];
                    if (!id) continue;
                    Track(id);
                    // her stage and position; a new one gets the profile in use put on her (once her rig is there)
                    for (auto& t : tracked)
                        if (t->id == id) {
                            // (SexLab P+: a new stage is "moved" at once - its key, and so its profile, comes later)
                            const bool moved = e.newStage || t->stage != e.stage || t->position != int(i) || t->thread != e.thread;
                            // (SexLab P+: the key of the stage she is already in, arriving ~0.5 s after its step - the same
                            // stage: a freeze pressed in between holds)
                            const bool named = e.framework == Framework::kSexLab && !e.newStage && t->stage.empty() && !e.stage.empty() &&
                                               t->thread == e.thread && t->position == int(i);
                            t->thread = e.thread, t->position = int(i), t->stage = e.stage, t->framework = e.framework;
                            // the scene moved on (another stage, places swapped): a freeze lets go, so the new
                            // animation plays - nothing posed or saved from here belongs to the old, frozen pose
                            if (moved && !named && g_frozen.Has(id)) {
                                Unfreeze("the scene moved to another stage");
                                ui.messages.push_back("the scene moved on - playing");
                            }
                            if (moved && cfg.profiles && g_profile != 0 && !e.stage.empty()) t->profilePending = true;
                        }
                }
            } else {
                // (SexLab: only who is still in THAT scene - its late end, AnimationEnd waits up to 15 s for its actors
                // to reset, must not let go of someone already in her next scene)
                for (auto id : e.actors)
                    for (auto& t : tracked)
                        if (id && t->id == id && (e.framework != Framework::kSexLab || t->thread == e.thread)) LetGo(*t, "the scene ended");
            }
        }
    }

    // nothing drawn from now on, at once (no fade-out over a menu / the pause / a load)
    void HideNow()
    {
        ui.Hide();
        {
            std::scoped_lock l(g_uiLock);
            g_uiFrame = UiFrame{};
            g_panelView.open = false;   // the panel itself is closed by its caller (PanelDown / PanelHide)
        }
        std::scoped_lock l(g_drawLock);
        g_drawFrame.items.clear();
        g_drawAny = false;
    }

    // ------------------------------------------------------------------------------------------------ the skin probe
    // Log only, when the plugin's ini asks for it ([Debug] SurfaceProbe = 1; off by default): once per 3D, 2 s after it
    // appeared (the body's morphs and the outfit are on by then), each skinned shape of everyone posable is read straight
    // from the bytes the engine keeps for it (Surface.h): its layout, its weights, its rest positions' hash and extent, its
    // triangles - one line per shape and one per actor, with the cost. Nothing is written, nothing is drawn. Under a
    // fault guard of its own: a fault turns the probe off for the session, posing goes on. (SF: Surface.h, above)

    std::uint64_t DescBits(const RE::BSGraphics::VertexDesc& a_desc)
    {
        std::uint64_t v;
        std::memcpy(&v, &a_desc, sizeof(v));
        return v;
    }

    // a dynamic shape's dynamic data, copied under its own lock. A fault while copying still lets the lock go (a lock
    // guard's destructor would not run on a hardware fault: the game would hang on the lock)
    std::uint32_t CopyDynamicLocked(RE::BSDynamicTriShape* a_d, std::uint8_t* a_dst, std::uint32_t a_cap)
    {
        auto&         rd = a_d->GetDynamicTrishapeRuntimeData();
        std::uint32_t n = 0;
        rd.lock.Lock();
        __try {
            if (rd.dynamicData && rd.dataSize <= a_cap) {
                n = rd.dataSize;
                std::memcpy(a_dst, rd.dynamicData, n);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            n = 0;
        }
        rd.lock.Unlock();
        return n;
    }

    struct ProbeTally
    {
        int           read = 0, skipped = 0;
        std::string   skips;   // the reasons, each once
        std::uint64_t vertices = 0;
    };

    void ProbeShapeOf(RE::BSGeometry* g, const std::string& a_who, ProbeTally& a_tally)
    {
        const auto  t0 = std::chrono::steady_clock::now();
        const char* name = g->name.c_str() ? g->name.c_str() : "";
        auto&       grd = g->GetGeometryRuntimeData();
        auto*       skin = grd.skinInstance.get();
        const RE::NiPointer<RE::NiSkinPartition> part(skin ? skin->skinPartition.get() : nullptr);   // held while read
        const bool skinned = skin && skin->skinData && skin->bones && part && part->numPartitions > 0;
        bool       hairOrEyes = false;
        if (auto* lsp = g->lightingShaderProp_cast(); lsp && lsp->material) {
            const auto f = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material)->GetFeature();
            hairOrEyes = f == RE::BSShaderMaterial::Feature::kHairTint || f == RE::BSShaderMaterial::Feature::kEye;
        }
        if (const char* why = SF::SkipReason(name, g->GetFlags().any(RE::NiAVObject::Flag::kHidden), skinned, hairOrEyes, skinned ? part->vertexCount : 0)) {
            ++a_tally.skipped;
            if (a_tally.skips.find(why) == std::string::npos) a_tally.skips += (a_tally.skips.empty() ? "" : ", ") + std::string(why);
            return;
        }
        auto*                           dism = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
        std::vector<SF::PartitionInput> parts(part->numPartitions);
        for (std::uint32_t p = 0; p < part->numPartitions; ++p) {
            const auto& pt = part->partitions[p];
            auto&       pi = parts[p];
            if (auto* bd = pt.buffData) {   // the vertex data and its descriptor, read together (never cached)
                pi.raw = bd->rawVertexData;
                pi.desc = DescBits(bd->vertexDesc);
                pi.indices = bd->rawIndexData;
            } else {
                pi.desc = DescBits(pt.vertexDesc);
            }
            if (!pi.indices) pi.indices = pt.triList;
            pi.triangles = pt.triangles;
            if (dism) {
                const auto& rd = dism->GetRuntimeData();
                if (rd.partitions && static_cast<std::int32_t>(p) < rd.numPartitions) pi.visible = rd.partitions[p].visible /* TKL: this CommonLib names it visible */;
            }
        }
        SF::ShapeInput in;
        in.name = name;
        in.vertices = part->vertexCount;
        in.bones = skin->skinData->GetBoneCount();
        in.partitions = parts;
        std::vector<std::uint8_t> dyn;
        if (auto* d = g->AsDynamicTriShape()) {
            in.dynamic = true;
            in.dynamicVertices = d->GetTrishapeRuntimeData().vertexCount;
            const std::uint32_t cap = d->GetDynamicTrishapeRuntimeData().dataSize;
            dyn.resize(cap);
            const std::uint32_t got = cap ? CopyDynamicLocked(d, dyn.data(), cap) : 0;
            in.dynamicData = got ? dyn.data() : nullptr;
            in.dynamicSize = got;
        }
        const SF::ShapeReport r = SF::ProbeShape(in);
        const double          ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        SKSE::log::info("surface probe: {} - {}", a_who, SF::ShapeLine(r, ms));
        ++a_tally.read;
        a_tally.vertices += part->vertexCount;
    }

    bool ProbeActorCpp(RE::NiAVObject* a_root, const std::string& a_who)
    {
        try {
            const auto t0 = std::chrono::steady_clock::now();
            ProbeTally tally;
            RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* g) {
                if (g) ProbeShapeOf(g, a_who, tally);
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            SKSE::log::info("surface probe: {} - {}", a_who, SF::ActorLine(tally.read, tally.skipped, tally.skips, tally.vertices, ms));
            return true;
        } catch (const std::exception& e) {
            SKSE::log::warn("surface probe: {} - {}", a_who, e.what());
        } catch (...) {
            SKSE::log::warn("surface probe: {} - an unknown exception", a_who);
        }
        return false;
    }

    bool           g_probeOff = false;   // main thread: a fault switched the probe off for the session
    DWORD          g_probeFaultCode = 0;
    std::uintptr_t g_probeFaultAt = 0;
    int            ProbeFaultFilter(EXCEPTION_POINTERS* a_ep)
    {
        g_probeFaultCode = a_ep->ExceptionRecord->ExceptionCode;
        g_probeFaultAt = reinterpret_cast<std::uintptr_t>(a_ep->ExceptionRecord->ExceptionAddress);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    // 1 = read, 0 = a C++ exception, -1 = a hardware fault (inside the frame's own guard: this one catches first)
    int ProbeActorSafe(RE::NiAVObject* a_root, const std::string& a_who)
    {
        __try {
            return ProbeActorCpp(a_root, a_who) ? 1 : 0;
        } __except (ProbeFaultFilter(GetExceptionInformation())) {
            return -1;
        }
    }

    std::string ModuleOf(std::uintptr_t a_addr, std::uintptr_t* a_base);   // (the hooks, below)

    // RunFrame's per-actor loop, right after the rig is (re)built on the actor's 3D
    void ProbeSurface(Tracked& t, RE::NiAVObject* a_root, float a_dt)
    {
        if (!cfg.surfaceProbe || g_probeOff || !a_root || t.probedRoot == a_root) return;
        if (t.probeRoot != a_root) {
            t.probeRoot = a_root;
            t.probeWait = 0.0f;
            return;
        }
        if ((t.probeWait += a_dt) < 2.0f) return;
        t.probedRoot = a_root;
        if (ProbeActorSafe(a_root, t.name) < 0) {
            g_probeOff = true;
            std::uintptr_t base = 0;
            const auto     where = ModuleOf(g_probeFaultAt, &base);
            SKSE::log::error("surface probe: a fault {:08X} at {}+{:X} - the probe is off for this session; posing goes on", static_cast<std::uint32_t>(g_probeFaultCode), where,
                g_probeFaultAt - base);
        }
    }

    // ------------------------------------------------------------------------------------------------ hands on skin
    // A posed hand the posing assistant puts on someone's skin (ContactSettings::trigger: its ask alone) rests on it
    // (HandContact.h): its arm and fingers are solved onto her live skin every frame, between the engine's two halves - the
    // pose everyone would have (PostFrameA), the hands, then everyone drawn (PostFrameB). The actors of a scene are each
    // other's partners.
    // Her skin is what the game draws: each shape of her 3D read from the bytes the engine keeps for it (Surface.h: the body
    // morphs are in them; a FaceGen head's positions are its dynamic data, copied under its lock) - once per 3D, spread over
    // frames (2 ms a frame at most), and looked at again every second: a shape gone, new, rebuilt, shown or hidden is read
    // again (the copy before stays in use meanwhile); vertex data swapped by another plugin (another layout,
    // the same positions) is the same mesh while its triangles and rest positions are; one shape a look has its rest
    // positions compared (a morph applied in place). A frame skins only what is within a posed hand's reach, on the pose as
    // it will be drawn. Every read of the game's memory checks that her 3D is the one read and the shape still in it, under
    // a fault guard: a fault switches the hands off for the session, posing goes on.
    bool           g_handsOff = false;   // main thread: a fault switched the hands off for this session
    DWORD          g_handsFaultCode = 0;
    std::uintptr_t g_handsFaultAt = 0;
    int            HandsFaultFilter(EXCEPTION_POINTERS* a_ep)
    {
        g_handsFaultCode = a_ep->ExceptionRecord->ExceptionCode;
        g_handsFaultAt = reinterpret_cast<std::uintptr_t>(a_ep->ExceptionRecord->ExceptionAddress);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    void HandsFault(const char* a_where)
    {
        if (g_handsOff) return;
        g_handsOff = true;
        std::uintptr_t base = 0;
        const auto     where = ModuleOf(g_handsFaultAt, &base);
        SKSE::log::error("hands: a fault {:08X} at {}+{:X} {} - hands on skin are off for this session; posing goes on", static_cast<std::uint32_t>(g_handsFaultCode), where,
            g_handsFaultAt - base, a_where);
    }
    void HandsException(const char* a_what, const char* a_where)
    {
        if (g_handsOff) return;
        g_handsOff = true;
        SKSE::log::error("hands: {} {} - hands on skin are off for this session; posing goes on", a_what, a_where);
    }
    bool HandsOn() { return cfg.handsOnSkin && !g_handsOff; }

    // the 10 s status line's
    struct HandsTally
    {
        int    frames = 0, busy = 0;      // frames, ... with a hand engaging or resting on someone
        double busyMs = 0.0, worst = 0.0;  // the pass' cost in those, its worst
        double prepare = 0.0, solve = 0.0, check = 0.0, grasp = 0.0;
        double scanMs = 0.0, scanWorst = 0.0;   // reading skin
        int    placed = 0, engaging = 0;  // the most at once
        int    looking = 0, riding = 0, still = 0;   // hand frames resting on someone: looked at her skin, rode her, stayed still
    } g_handsTally;

    Tracked* TrackedById(std::uint32_t a_id)
    {
        for (auto& tp : tracked)
            if (tp->id == a_id) return tp.get();
        return nullptr;
    }

    SF::Xf SurfXf(const RE::NiTransform& a_t)
    {
        SF::Xf x;
        x.R = ToM3(a_t.rotate);
        x.t = ToV3(a_t.translate);
        x.s = a_t.scale;
        return x;
    }

    std::string FeatureText(RE::BSShaderMaterial::Feature a_f)
    {
        using F = RE::BSShaderMaterial::Feature;
        switch (a_f) {
        case F::kDefault: return "default";
        case F::kFaceGen: return "facegen";
        case F::kFaceGenRGBTint: return "skin tint";
        case F::kHairTint: return "hair tint";
        case F::kEye: return "eye";
        default: return std::format("feature {}", static_cast<int>(a_f));
        }
    }

    // what a shape's own data says it is (Surface.h ShapeTraits): hidden (itself or a node above it in her 3D), skinned, its
    // shader's kind and alpha (a_shader: the same in words, for the log)
    SF::ShapeTraits TraitsOf(RE::BSGeometry* g, RE::NiAVObject* a_root, bool a_skinned, std::string& a_shader)
    {
        SF::ShapeTraits t;
        t.skinned = a_skinned;
        int depth = 0;
        for (RE::NiAVObject* o = g; o && depth < 96; o = o == a_root ? nullptr : o->parent, ++depth)
            if (o->GetFlags().any(RE::NiAVObject::Flag::kHidden)) t.hidden = true;
        auto* sp = g->GetGeometryRuntimeData().shaderProperty.get();
        if (!sp) {
            t.invisible = true;
            a_shader = "no shader";
            return t;
        }
        if (auto* lsp = g->lightingShaderProp_cast(); lsp && lsp->material) {
            const auto* mat = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
            const auto  f = mat->GetFeature();
            using F = RE::BSShaderMaterial::Feature;
            t.hairOrEyes = f == F::kHairTint || f == F::kEye;
            t.skinTint = f == F::kFaceGenRGBTint;
            t.faceGen = f == F::kFaceGen;
            t.invisible = !(mat->materialAlpha > 0.01f);
            a_shader = std::format("lighting shader, {}, alpha {:.2f}", FeatureText(f), mat->materialAlpha);
        } else {
            const auto* rtti = sp->GetRTTI();
            a_shader = rtti && rtti->GetName() ? rtti->GetName() : "another shader";
        }
        return t;
    }

    // a shape's scan input, read now: every partition's vertex data with its layout (read together, never kept - another
    // plugin may swap both and free the old), its triangles, whether the game shows it; a dynamic shape's positions copied
    // under its lock. False: it isn't the shape it was (out of her 3D, another skin partition)
    struct ShapeRead
    {
        std::vector<SF::PartitionInput> parts;
        std::vector<std::uint8_t>       dyn;
        SF::ShapeInput                  in;
        RE::NiSkinInstance*             skin = nullptr;
        std::uintptr_t                  data = 0, buffer = 0;   // partition 0's (compared only)
    };
    // a_o is in the 3D under a_root - its parents up to it (96 at most): a shape detached higher up (an outfit taken off
    // that something still holds) is no part of her any more
    bool InRoot(const RE::NiAVObject* a_o, const RE::NiAVObject* a_root)
    {
        int d = 0;
        for (const RE::NiAVObject* o = a_o; o && a_root && d < 96; o = o->parent, ++d)
            if (o == a_root) return true;
        return false;
    }
    bool ReadShape(SurfShape& s, ShapeRead& r, const RE::NiAVObject* a_root)
    {
        auto* g = s.geom.get();
        if (!g || !InRoot(g, a_root)) return false;
        auto* skin = g->GetGeometryRuntimeData().skinInstance.get();
        auto* part = skin ? skin->skinPartition.get() : nullptr;
        if (!skin || !part || part != s.part.get() || !skin->skinData || !skin->bones || part->numPartitions == 0) return false;
        auto* dism = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
        r.parts.assign(part->numPartitions, SF::PartitionInput{});
        r.data = r.buffer = 0;
        for (std::uint32_t p = 0; p < part->numPartitions; ++p) {
            const auto& pt = part->partitions[p];
            auto&       pi = r.parts[p];
            if (auto* bd = pt.buffData) {   // the vertex data and its descriptor, read together
                pi.raw = bd->rawVertexData;
                pi.desc = DescBits(bd->vertexDesc);
                pi.indices = bd->rawIndexData;
                if (p == 0) r.data = reinterpret_cast<std::uintptr_t>(bd->rawVertexData), r.buffer = reinterpret_cast<std::uintptr_t>(bd->vertexBuffer);
            } else {
                pi.desc = DescBits(pt.vertexDesc);
            }
            if (!pi.indices) pi.indices = pt.triList;
            pi.triangles = pt.triangles;
            if (dism) {
                const auto& rd = dism->GetRuntimeData();
                if (rd.partitions && static_cast<std::int32_t>(p) < rd.numPartitions) pi.visible = rd.partitions[p].visible /* TKL: this CommonLib names it visible */;
            }
        }
        r.in = SF::ShapeInput{};
        r.in.name = s.name;
        r.in.vertices = part->vertexCount;
        r.in.bones = skin->skinData->GetBoneCount();
        r.in.partitions = r.parts;
        r.dyn.clear();
        if (auto* d = g->AsDynamicTriShape()) {
            r.in.dynamic = true;
            r.in.dynamicVertices = d->GetTrishapeRuntimeData().vertexCount;
            const std::uint32_t cap = d->GetDynamicTrishapeRuntimeData().dataSize;
            r.dyn.resize(cap);
            const std::uint32_t got = cap ? CopyDynamicLocked(d, r.dyn.data(), cap) : 0;
            r.in.dynamicData = got ? r.dyn.data() : nullptr;
            r.in.dynamicSize = got;
        }
        r.skin = skin;
        return true;
    }

    // its skin's bones: what each moves with and what a hand on it rides (its nearest tracked / animated bone - Surface.h
    // ClassifyBone, from the names up the live scene graph); false when one isn't there
    bool BonesOf(RE::NiSkinInstance* a_skin, std::uint32_t a_n, std::vector<SF::SkinBone>& a_out)
    {
        const auto&                        an = GetAnatomy();
        const std::span<const std::string> names(an.boneNames.data(), an.boneNames.size());
        std::vector<std::string_view>      chain;
        a_out.clear();
        for (std::uint32_t i = 0; i < a_n; ++i) {
            RE::NiAVObject* b = a_skin->bones[i];
            if (!b) return false;
            chain.clear();
            int depth = 0;
            for (RE::NiAVObject* p = b->parent; p && depth < 96; p = p->parent, ++depth) chain.push_back(p->name.c_str() ? p->name.c_str() : "");
            a_out.push_back(SF::ClassifyBone(b->name.c_str() ? b->name.c_str() : "", chain, names, SurfXf(a_skin->skinData->GetBoneDataSkinToBone(i))));
        }
        return true;
    }

    // (re)starts a shape's scan; the mesh it has stays in use until the new one is done
    void BeginScan(SurfShape& s, ShapeRead& r)
    {
        std::vector<SF::SkinBone> bones;
        if (!BonesOf(r.skin, r.in.bones, bones)) bones.clear();   // (Begin fails it: its bones weren't all given)
        s.scan.Begin(r.in, s.first, bones);
        s.ms = 0.0, s.steps = 0, s.logged = false;
    }

    // one step of a shape's scan, on a fresh read; true when a new mesh is done (it takes the old one's place)
    bool StepScan(SurfShape& s, std::uint32_t a_units, const RE::NiAVObject* a_root)
    {
        ShapeRead r;
        if (!ReadShape(s, r, a_root)) {   // (gone, or another partition: the next look settles it)
            s.scan = SF::ShapeScan{};
            return false;
        }
        ++s.steps;
        const auto st = s.scan.Step(r.in, a_units);
        if (st == SF::ShapeScan::Status::kChanged) {
            BeginScan(s, r);
            return false;
        }
        if (st != SF::ShapeScan::Status::kDone) return false;
        s.mesh = std::move(s.scan.mesh);
        s.have = true;
        // (the role the last settle gave it, until the next one: a body double read again is no layer meanwhile)
        if (s.haveSettled) s.mesh.role = s.settled, s.mesh.roleWhy = s.settledWhy;
        s.posed = SF::Posed{};
        s.key = SF::KeyOf(r.in);
        s.sig = SF::RestSignature(r.in);
        s.data = r.data, s.buffer = r.buffer;
        s.scan = SF::ShapeScan{};
        return true;
    }

    // a layer a hand rests on: read, a layer's role - and not a third or more her own hands or genitals (hands are never a
    // surface, the genitals are left to the animation: what is left of such a shape - a separate genital piece inside the
    // body's own skin there - is an open strip whose far side reads as inside; typical shares on body meshes: the body 0.3 %,
    // a genital piece 45 %, the hands 95 %)
    bool MostlyLeftOut(const SF::SurfaceMesh& m) { return (std::uint64_t(m.leftHands) + m.leftGenitals + m.unusable) * 3 >= m.Vertices(); }
    void RebuildLayers(SurfaceCache& c)
    {
        c.layers.clear(), c.layerShapes.clear();
        for (auto& s : c.shapes) {
            // (and only once a settle gave it its role - a shape new to a read 3D is no layer before: a body double
            // arriving with an outfit while a bigger shape is still being read)
            if (!s->have || !s->haveSettled || !SF::IsLayer(s->mesh.role) || MostlyLeftOut(s->mesh)) continue;
            c.layers.push_back({ &s->mesh, &s->posed });
            c.layerShapes.push_back(s.get());
        }
    }

    // a look at someone's shapes: new ones read, gone ones dropped, a rebuilt / shown / hidden one read again; the read
    // ones' vertex data swapped (the same triangles and rest positions: the same mesh) and one shape's rest positions
    // compared, in turn
    void Look(Tracked& t, SurfaceCache& c)
    {
        auto* root = t.root.get();
        for (auto& s : c.shapes) s->seen = false;
        bool changed = false;
        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* g) {
            if (!g) return RE::BSVisit::BSVisitControl::kContinue;
            auto*          skin = g->GetGeometryRuntimeData().skinInstance.get();
            auto*          part = skin ? skin->skinPartition.get() : nullptr;
            const bool     skinned = skin && skin->skinData && skin->bones && part && part->numPartitions > 0;
            std::string    shader;
            const auto     traits = TraitsOf(g, root, skinned, shader);
            const char*    nm = g->name.c_str();
            const SF::Role role = SF::FirstRole(nm ? nm : "", traits, skinned ? part->vertexCount : 0, g->AsDynamicTriShape() != nullptr);
            SurfShape*     s = nullptr;
            for (auto& x : c.shapes)
                if (x->geom.get() == g) s = x.get();
            if (s && s->part.get() == part && s->first == role) {
                s->seen = true, s->shader = std::move(shader);
                if (SF::IsLayer(role) && !s->have && s->scan.status == SF::ShapeScan::Status::kIdle) {   // (a read cut short: again)
                    ShapeRead r;
                    if (ReadShape(*s, r, root)) BeginScan(*s, r), changed = true;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            if (!s) s = c.shapes.emplace_back(std::make_unique<SurfShape>()).get();
            s->seen = true;
            s->geom.reset(g);
            s->part.reset(part);
            s->name = nm ? nm : "";
            s->shader = std::move(shader);
            s->first = role;
            s->have = false, s->haveSettled = false, s->logged = false;
            s->mesh = SF::SurfaceMesh{};
            s->posed = SF::Posed{};
            s->scan = SF::ShapeScan{};
            if (SF::IsLayer(role)) {
                ShapeRead r;
                if (ReadShape(*s, r, root)) BeginScan(*s, r);
            }
            changed = true;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        const auto before = c.shapes.size();
        std::erase_if(c.shapes, [](const std::unique_ptr<SurfShape>& s) { return !s->seen; });   // (gone from her 3D)
        changed = changed || c.shapes.size() != before;
        std::size_t n = 0, k = 0;
        for (auto& s : c.shapes) n += s->have ? 1 : 0;
        const std::size_t turn = n ? c.sigTurn++ % n : 0;
        for (auto& sp : c.shapes) {
            auto& s = *sp;
            if (!s.have) continue;
            const bool mine = k++ == turn;
            if (s.scan.status == SF::ShapeScan::Status::kMore) continue;   // (being read again already)
            ShapeRead r;
            if (!ReadShape(s, r, root)) continue;   // (gone: the next look)
            const bool  moved = r.data != s.data || r.buffer != s.buffer;
            const char* why = nullptr;
            if (!(SF::KeyOf(r.in) == s.key)) why = "its triangles changed";
            // (not a dynamic shape's - a FaceGen head's positions are its face's expression and speech, rewritten all
            // through a scene: its rest is a snapshot of a moving face anyway, and it would be read again every few seconds)
            else if (!r.in.dynamic && (moved || mine) && SF::RestSignature(r.in) != s.sig) why = moved ? "its vertex data was swapped for other positions" : "its rest positions changed";
            if (why) {
                if (cfg.handsLog && (++s.rereads <= 5 || s.rereads % 50 == 0)) SKSE::log::info("hands: {} - '{}' read again: {} [{} time(s)]", t.name, s.name, why, s.rereads);
                BeginScan(s, r);
            } else if (moved) {
                if (cfg.handsLog && ++s.swaps <= 3)
                    SKSE::log::info("hands: {} - '{}': its vertex data was swapped (another layout, the same positions) - the same mesh", t.name, s.name);
                s.data = r.data, s.buffer = r.buffer;
            }
        }
        if (changed) {
            c.dirty = true;
            RebuildLayers(c);   // (a shape gone is in no layer any more)
        }
    }

    // every shape read (none being read): the roles that need all of them (Surface.h SettleRoles: a body double is no layer),
    // the layers, her own hands' shape (HandContact.h HandShapeOf); with HandsLog each shape's line once, and the summary
    // once per 3D
    void Settle(Tracked& t, SurfaceCache& c)
    {
        const auto&                   an = GetAnatomy();
        std::vector<SF::SurfaceMesh*> meshes;
        for (auto& s : c.shapes)
            if (s->have) {
                s->mesh.role = s->first, s->mesh.roleWhy.clear();
                meshes.push_back(&s->mesh);
            }
        SF::SettleRoles(std::span<SF::SurfaceMesh* const>(meshes));
        std::vector<const SF::SurfaceMesh*> own;
        for (auto& s : c.shapes) {
            if (!s->have) continue;
            s->settled = s->mesh.role, s->settledWhy = s->mesh.roleWhy, s->haveSettled = true;
            if (SF::IsLayer(s->mesh.role)) own.push_back(&s->mesh);
        }
        RebuildLayers(c);
        for (int side = 0; side < 2; ++side) c.hands[std::size_t(side)] = HC::HandShapeOf(std::span<const SF::SurfaceMesh* const>(own), side, an);
        c.dirty = false;
        if (cfg.handsLog)
            for (auto& s : c.shapes) {
                if (s->logged) continue;
                s->logged = true;
                if (s->have)
                    SKSE::log::info("hands: {} - {}; {}{}", t.name, SF::MeshLine(s->mesh, s->ms), s->shader,
                        SF::IsLayer(s->mesh.role) && MostlyLeftOut(s->mesh) ? "; mostly hands or genitals: never touched" : "");
                else if (s->scan.status == SF::ShapeScan::Status::kFailed)
                    SKSE::log::info("hands: {} - '{}' {}: not read - {}; {}", t.name, s->name, SF::RoleText(s->first), s->scan.why ? s->scan.why : "?", s->shader);
                else
                    SKSE::log::info("hands: {} - '{}' {}; {}", t.name, s->name, SF::RoleText(s->first), s->shader);
            }
        if (!c.ready) {
            c.ready = true;
            std::size_t vertices = 0;
            for (auto* s : c.layerShapes) vertices += s->mesh.Vertices();
            auto hand = [&](int a_side) {
                const auto& h = c.hands[std::size_t(a_side)];
                return h.ok ? std::format("{} vertices", h.vertices) : std::string("none, our own hand shape");
            };
            SKSE::log::info("hands: {} - {} layer{} to rest on ({} vertices) of {} shapes, read in {:.1f} ms over {} frame{}; own hands from the hand mesh: left {}, right {}",
                t.name, c.layers.size(), c.layers.size() == 1 ? "" : "s", vertices, c.shapes.size(), c.ms, c.frames, c.frames == 1 ? "" : "s", hand(0), hand(1));
        }
    }

    // the frame's reading of skin (before the hands): a look at each one's shapes once a second (at once on a new 3D), then
    // the reads going on, in turn, until 2 ms of this frame are used; a 3D whose shapes are all read settles
    void ScanSurfacesCpp(float a_dt)
    {
        using Clock = std::chrono::steady_clock;
        const auto t0 = Clock::now();
        auto       used = [&] { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
        for (auto& tp : tracked) {
            auto& t = *tp;
            if (!t.rig || !t.root || t.ending) continue;
            if (!t.surface || t.surface->root != t.root.get()) {   // (a new 3D: everything read anew)
                t.surface = std::make_unique<SurfaceCache>();
                t.surface->root = t.root.get();
            }
            auto& c = *t.surface;
            if ((c.look -= a_dt) > 0.0f) continue;
            c.look = 1.0f;
            const double l0 = used();
            Look(t, c);
            if (!c.ready) c.ms += used() - l0;
        }
        constexpr double kBudget = 2.0;   // ms a frame
        for (bool more = true; more && used() < kBudget;) {
            more = false;
            for (auto& tp : tracked) {
                auto* c = tp->surface.get();
                if (!c || !tp->rig || c->root != tp->root.get()) continue;
                for (auto& s : c->shapes) {
                    if (s->scan.status != SF::ShapeScan::Status::kMore || used() >= kBudget) continue;
                    const double s0 = used();
                    if (StepScan(*s, 4096, tp->root.get())) c->dirty = true;
                    const double d = used() - s0;
                    s->ms += d;
                    if (!c->ready) {
                        c->ms += d;
                        if (c->frameSeen != g_frameNo) c->frameSeen = g_frameNo, ++c->frames;
                    }
                    more = true;
                }
            }
        }
        for (auto& tp : tracked) {
            auto* c = tp->surface.get();
            if (!c || !tp->rig || c->root != tp->root.get() || !c->dirty) continue;
            bool reading = false;
            for (auto& s : c->shapes) reading = reading || s->scan.status == SF::ShapeScan::Status::kMore;
            if (!reading) Settle(*tp, *c);
        }
        const double ms = used();
        g_handsTally.scanMs += ms;
        g_handsTally.scanWorst = (std::max)(g_handsTally.scanWorst, ms);
    }
    bool ScanSurfacesTry(float a_dt)
    {
        try {
            ScanSurfacesCpp(a_dt);
            return true;
        } catch (const std::exception& e) {
            HandsException(e.what(), "reading someone's skin");
        } catch (...) {
            HandsException("an unknown exception", "reading someone's skin");
        }
        return false;
    }
    // 1 = read, 0 = a C++ exception (logged), -1 = a hardware fault
    int ScanSurfacesSafe(float a_dt)
    {
        __try {
            return ScanSurfacesTry(a_dt) ? 1 : 0;
        } __except (HandsFaultFilter(GetExceptionInformation())) {
            return -1;
        }
    }
    void ScanSurfaces(float a_dt)
    {
        if (!HandsOn()) return;
        if (ScanSurfacesSafe(a_dt) < 0) HandsFault("reading someone's skin");
    }

    // a partner's skin within the hands' reach this frame (HandContact.h ContactActor::prepare): each layer skinned on her
    // pose as it will be drawn - each skin bone carried with her nearest tracked bone from where it is now to where the
    // engine puts it this frame (Surface.h CarriedWorlds; a partner not drawn this frame: where she is). A layer no longer
    // in her 3D sits this frame out; false: her 3D isn't the one read
    bool PrepareCpp(Tracked& t, std::span<const SF::Sphere> a_reach, bool a_asSheIs = false)   // TKL: a_asSheIs - her bones as they are now (after the frame's pose and her settling)
    {
        auto* c = t.surface.get();
        if (!c || !t.rig || !t.root || c->root != t.root.get()) return false;
        const auto a = t.handle.get();
        if (!a || a->Get3D(false) != t.root.get()) return false;
        const auto& r = *t.rig;
        for (int b = 0; b < kBoneCount; ++b) {
            c->trackedOk[std::size_t(b)] = r.Has(b) ? 1 : 0;
            if (!r.Has(b)) continue;
            c->trackedLive[std::size_t(b)] = SurfXf(r.node[b]->world);
            c->trackedPost[std::size_t(b)] = a_asSheIs ? c->trackedLive[std::size_t(b)] : SF::Xf{ r.post.R[b], r.post.t[b], r.post.s[b] };
        }
        std::uint32_t cap = SF::kSkinCap;
        for (auto* s : c->layerShapes) {
            auto*      g = s->geom.get();
            const bool in = g && InRoot(g, t.root.get());
            if (g && !in) c->look = 0.0f;   // a layer gone from her 3D (an outfit taken off): the next frame looks at once
            auto*             skin = in ? g->GetGeometryRuntimeData().skinInstance.get() : nullptr;
            const std::size_t nb = s->mesh.bones.size();
            bool ok = skin && skin->skinPartition.get() == s->part.get() && skin->bones && skin->skinData && skin->skinData->GetBoneCount() == nb;
            s->live.resize(nb);
            for (std::size_t i = 0; ok && i < nb; ++i) {
                RE::NiAVObject* bone = skin->bones[i];
                if (!bone) ok = false;
                else s->live[i] = SurfXf(bone->world);
            }
            if (!ok) {
                s->posed.verts.clear();   // (nothing of it this frame: the queries pass it by)
                s->posed.bonesFrame = 0;  // (nor a vertex of it skinned alone - SkinnedAt: its bones aren't this frame's)
                continue;
            }
            SF::CarriedWorlds(s->mesh, s->live, c->trackedLive, c->trackedPost, c->trackedOk, s->worlds);
            cap -= (std::min)(SF::Skin(s->mesh, s->worlds, a_reach, cap, s->posed), cap);
        }
        return true;
    }
    int PrepareTry(Tracked& t, std::span<const SF::Sphere> a_reach)
    {
        try {
            return PrepareCpp(t, a_reach) ? 1 : 0;
        } catch (const std::exception& e) {
            HandsException(e.what(), "skinning someone's skin");
        } catch (...) {
            HandsException("an unknown exception", "skinning someone's skin");
        }
        return 0;
    }
    int PrepareSafe(Tracked& t, std::span<const SF::Sphere> a_reach)
    {
        __try {
            return PrepareTry(t, a_reach);
        } __except (HandsFaultFilter(GetExceptionInformation())) {
            return -1;
        }
    }
    bool PrepareThunk(const void* a_ctx, std::span<const SF::Sphere> a_reach)
    {
        if (g_handsOff) return false;
        const int r = PrepareSafe(*static_cast<Tracked*>(const_cast<void*>(a_ctx)), a_reach);
        if (r < 0) HandsFault("skinning someone's skin");
        return r == 1;
    }

    // hands the mouse let go of (a reset of a hand, forearm or upper-arm point; every point let go): off whoever they rest
    // on, before the pass (Interaction.h contactDrops, Profiles.h DropContact)
    void DropHands()
    {
        for (const auto& d : ui.contactDrops)
            if (Tracked* t = TrackedById(d.actor); t && t->rig && d.side < 2) DropContact(t->contacts[d.side], *t->rig, d.side, true);
        ui.contactDrops.clear();
    }

    const char* PhaseText(HC::Phase a_p)
    {
        switch (a_p) {
        case HC::Phase::kEngaging: return "taking hold";
        case HC::Phase::kPlaced: return "resting";
        case HC::Phase::kReleasing: return "letting go";
        default: return "off";
        }
    }

    // the frame's hands (RunFrame: after every actor's PostFrameA, before every PostFrameB). The actors of a scene (one
    // thread) are each other's partners; a hand of someone not drawn this frame stays as it is (and she is still her skin,
    // exactly). Off (the MCM, a fault): every hand lets go at once, nothing is read. What happened goes to the log, a hand
    // that can't reach to the HUD
    void HandsPassCpp(const std::vector<ActorEntry<Node>>& a_entries, float a_dt, const Tuning& a_tu)
    {
        using Clock = std::chrono::steady_clock;
        const auto          t0 = Clock::now();
        const auto&         an = GetAnatomy();
        HC::ContactSettings cs;
        cs.enabled = HandsOn();
        cs.engage = cfg.snapDistance;
        cs.trigger = cfg.assistant ? 1 : 2;   // a hand takes hold where the assistant asks - none with it off
        std::vector<Tracked*> who;
        for (auto& e : a_entries)
            if (Tracked* t = TrackedById(e.id); t && t->rig.get() == e.rig) who.push_back(t);
        std::vector<char>                   done(who.size(), 0);
        std::vector<HC::ContactActor<Node>> list;
        std::vector<HC::ContactEvent>       events;
        HC::ContactStats                    sum;
        for (std::size_t i = 0; i < who.size(); ++i) {
            if (done[i]) continue;
            list.clear();
            for (std::size_t j = i; j < who.size(); ++j) {
                if (done[j] || who[j]->thread != who[i]->thread) continue;
                done[j] = 1;
                Tracked&               t = *who[j];
                HC::ContactActor<Node> e;
                e.rig = t.rig.get(), e.id = t.id, e.contacts = &t.contacts;
                if (const SurfaceCache* c = t.surface.get(); c && c->ready && c->root == t.root.get()) {
                    for (std::size_t s = 0; s < 2; ++s) e.shape[s] = c->hands[s].ok ? &c->hands[s] : nullptr;
                    if (cs.enabled && !c->layers.empty()) e.layers = c->layers, e.ctx = &t, e.prepare = &PrepareThunk;
                }
                list.push_back(e);
            }
            HC::ContactStats st;
            HC::ContactPass<Node>(std::span<HC::ContactActor<Node>>(list), an, cs, a_dt, a_tu, &events, &st);
            sum.partners += st.partners, sum.engaging += st.engaging, sum.placed += st.placed, sum.releasing += st.releasing;
            sum.prepareMs += st.prepareMs, sum.solveMs += st.solveMs, sum.checkMs += st.checkMs, sum.graspMs += st.graspMs;
            sum.looking += st.looking, sum.riding += st.riding, sum.still += st.still;
        }
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        auto&        h = g_handsTally;
        ++h.frames;
        h.worst = (std::max)(h.worst, ms);
        if (sum.engaging + sum.placed > 0) {
            ++h.busy, h.busyMs += ms;
            h.prepare += sum.prepareMs, h.solve += sum.solveMs, h.check += sum.checkMs, h.grasp += sum.graspMs;
            h.looking += sum.looking, h.riding += sum.riding, h.still += sum.still;
        }
        h.placed = (std::max)(h.placed, sum.placed), h.engaging = (std::max)(h.engaging, sum.engaging);
        for (const auto& ev : events) {
            const Tracked* o = TrackedById(ev.owner);
            const Tracked* p = TrackedById(ev.partner);
            std::string    line = HC::EventLine(ev, o ? o->name : std::string("?"), p ? p->name : std::string("?"));
            if (cfg.handsLog && o && ev.side < 2) {
                const auto& c = o->contacts[ev.side];
                line += std::format(" [palm {:.2f} off its spot, deepest {:+.2f} (probe {}), {} iterations]", c.palmMiss, c.deepest, c.deepProbe, c.iterations);
            }
            SKSE::log::info("hands: {}", line);
            if (const auto hud = HC::HudLine(ev, p && p->female); !hud.empty() && cfg.notifications) RE::SendHUDMessage::ShowHUDMessage(("Posing: " + hud).c_str());
        }
    }
    bool HandsPassTry(const std::vector<ActorEntry<Node>>& a_entries, float a_dt, const Tuning& a_tu)
    {
        try {
            HandsPassCpp(a_entries, a_dt, a_tu);
            return true;
        } catch (const std::exception& e) {
            HandsException(e.what(), "placing a hand");
        } catch (...) {
            HandsException("an unknown exception", "placing a hand");
        }
        return false;
    }
    int HandsPassSafe(const std::vector<ActorEntry<Node>>& a_entries, float a_dt, const Tuning& a_tu)
    {
        __try {
            return HandsPassTry(a_entries, a_dt, a_tu) ? 1 : 0;
        } __except (HandsFaultFilter(GetExceptionInformation())) {
            return -1;
        }
    }
    void HandsPass(const std::vector<ActorEntry<Node>>& a_entries, float a_dt, const Tuning& a_tu)
    {
        const int r = HandsPassSafe(a_entries, a_dt, a_tu);
        if (r == 1) return;
        if (r < 0) HandsFault("placing a hand");
        // nothing of a pass cut short is drawn: every hand as the user posed it (a weight of 0 draws exactly that). A baked
        // hand's grips let go first (on no one they are a fist); its arm stays as locked
        for (auto& e : a_entries) e.rig->hand = {};
        for (auto& tp : tracked) {
            if (tp->rig)
                for (int s = 0; s < 2; ++s)
                    if (tp->contacts[std::size_t(s)].locked) HC::LetGoGrips(*tp->rig, s, tp->contacts[std::size_t(s)]);
            tp->contacts = {};
        }
    }

    // the posing assistant and bodies that block each other (Assist.h) - after every actor's PostFrameA, before the
    // hands' pass, on the dragged one's scene: its partners' skin read along the cursor's ray and round his hands, the assistant's
    // held targets, the block's cut. What it did goes to the log (a line a spot; the drag's cuts once it ends), a new spot to the HUD
    SP::Assist::State g_assist;
    bool              g_assistOff = false;   // a fault: off until the game is restarted
    struct AssistTally
    {
        bool   dragging = false;
        int    frames = 0, held = 0, cuts = 0;
        double worst = 0.0, sum = 0.0;
        std::uint32_t actor = 0;
        std::uint8_t  handle = 0;
    } g_assistTally;

    void AssistLetGo()
    {
        for (auto& tp : tracked)
            for (auto& c : tp->contacts) c.assistPartner = 0;
        ui.SetAssist(false, -1, {});
        auto& a = g_assistTally;
        if (a.dragging && (a.cuts > 0 || a.held > 0) && cfg.handsLog) {
            const Tracked* t = TrackedById(a.actor);
            SKSE::log::info("assistant: {}'s {} let go - {} frames, the assistant held it {}, the body blocked {}; {:.2f} ms a frame, worst {:.2f}", t ? t->name : std::string("?"),
                a.handle < kHandleCount ? GetAnatomy().handles[a.handle].name : std::string("?"), a.frames, a.held, a.cuts, a.frames ? a.sum / a.frames : 0.0, a.worst);
        }
        a = AssistTally{};
    }

    void AssistPassCpp(const std::vector<ActorEntry<Node>>& a_entries, float a_dt)
    {
        namespace AS = SP::Assist;
        AS::AssistSettings as;
        as.assistant = cfg.assistant;
        as.block = cfg.bodiesBlock;
        AS::DragInfo drag;
        drag.on = ui.DragOf(drag.actor, drag.handle);
        const Tracked* owner = drag.on ? TrackedById(drag.actor) : nullptr;
        // (with both off as well - a hand locked on someone still keeps its spot through the drag: Assist.h KeepHand)
        if (!owner || !HandsOn()) {
            g_assist = AS::State{};
            AssistLetGo();
            return;
        }
        drag.aim = ui.Aim(), drag.travel = ui.AimTravel(), drag.dofs = ui.DragDofs();
        std::vector<AS::Body<Node>> scene;
        for (auto& e : a_entries) {
            Tracked* t = TrackedById(e.id);
            if (!t || t->rig.get() != e.rig || t->thread != owner->thread) continue;
            AS::Body<Node> b;
            b.rig = t->rig.get(), b.id = t->id, b.contacts = &t->contacts;
            if (const SurfaceCache* c = t->surface.get(); c && c->ready && c->root == t->root.get()) {
                for (std::size_t s = 0; s < 2; ++s) b.shape[s] = c->hands[s].ok ? &c->hands[s] : nullptr;
                if (!c->layers.empty()) b.layers = c->layers, b.ctx = t, b.prepare = &PrepareThunk;
            }
            scene.push_back(b);
        }
        std::vector<AS::Event> events;
        const AS::Result r = AS::Frame<Node>(std::span<AS::Body<Node>>(scene), GetAnatomy(), as, MakeProjector(), drag, g_assist, a_dt, &events);
        ui.SetAssist(r.engaged, r.side, r.held, r.marker ? &r.markerPx : nullptr);   // (the aim drawn on the spot)
        auto& a = g_assistTally;
        if (!a.dragging || a.actor != drag.actor || a.handle != drag.handle) {
            if (a.dragging) AssistLetGo();
            a.dragging = true, a.actor = drag.actor, a.handle = drag.handle;
        }
        ++a.frames, a.held += r.engaged ? 1 : 0, a.cuts += g_assist.cuts;
        a.sum += g_assist.ms, a.worst = (std::max)(a.worst, g_assist.ms);
        for (const auto& ev : events) {
            const Tracked* o = TrackedById(ev.owner);
            const Tracked* p = TrackedById(ev.partner);
            SKSE::log::info("{}", AS::EventLine(ev, o ? o->name : std::string("?"), p ? p->name : std::string("?")));
            if (cfg.notifications) RE::SendHUDMessage::ShowHUDMessage(("Posing: " + AS::HudLine(ev, p && p->female)).c_str());
        }
    }
    bool AssistPassTry(const std::vector<ActorEntry<Node>>& a_entries, float a_dt)
    {
        try {
            AssistPassCpp(a_entries, a_dt);
            return true;
        } catch (const std::exception& e) {
            SKSE::log::error("assistant: {} - the posing assistant is off until the game is restarted", e.what());
        } catch (...) {
            SKSE::log::error("assistant: an unknown exception - the posing assistant is off until the game is restarted");
        }
        return false;
    }
    int AssistPassSafe(const std::vector<ActorEntry<Node>>& a_entries, float a_dt)
    {
        __try {
            return AssistPassTry(a_entries, a_dt) ? 1 : 0;
        } __except (HandsFaultFilter(GetExceptionInformation())) {
            return -1;
        }
    }
    void AssistPass(const std::vector<ActorEntry<Node>>& a_entries, float a_dt)
    {
        if (g_assistOff) return;
        const int r = AssistPassSafe(a_entries, a_dt);
        if (r == 1) return;
        if (r < 0) SKSE::log::error("assistant: a fault - the posing assistant is off until the game is restarted");
        g_assistOff = true;
        g_assist = SP::Assist::State{};
        for (auto& tp : tracked)
            for (auto& c : tp->contacts) c.assistPartner = 0;
        ui.SetAssist(false, -1, {});
    }

    // the 10 s status line's hands (then the tally starts again)
    std::string HandsStatus()
    {
        auto&       h = g_handsTally;
        std::string s;
        if (!cfg.handsOnSkin) s = "hands on skin off";
        else if (g_handsOff) s = "hands on skin off after a fault";
        else {
            int people = 0, layers = 0, reading = 0;
            for (auto& tp : tracked) {
                const auto* c = tp->surface.get();
                if (!c || c->root != tp->root.get()) continue;
                people += c->ready ? 1 : 0, layers += int(c->layers.size());
                for (auto& sh : c->shapes) reading += sh->scan.status == SF::ShapeScan::Status::kMore ? 1 : 0;
            }
            const double b = h.busy ? 1.0 / h.busy : 0.0;
            s = std::format("hands: {} resting / {} taking hold at most, {:.3f} ms a frame with a hand on someone ({} frames: skin {:.3f}, arm {:.3f}, check {:.3f}, "
                            "fingers {:.3f}), worst {:.3f} ms; resting hands' frames: {} looked at her skin, {} rode her, {} still; skin of {} read ({} layers{}), reading {:.1f} ms "
                            "(worst frame {:.2f} ms)",
                h.placed, h.engaging, h.busyMs * b, h.busy, h.prepare * b, h.solve * b, h.check * b, h.grasp * b, h.worst, h.looking, h.riding, h.still, people, layers,
                reading ? std::format(", {} shapes being read", reading) : std::string(), h.scanMs, h.scanWorst);
        }
        h = HandsTally{};
        return s;
    }
    // ... and with HandsLog each hand that is on someone, a line of its own
    void HandLines()
    {
        if (cfg.handsLog)
            for (auto& tp : tracked)
                for (int side = 0; side < 2; ++side) {
                    const auto& c = tp->contacts[std::size_t(side)];
                    if (c.phase == HC::Phase::kOff) continue;
                    const Tracked* p = TrackedById(c.partner);
                    SKSE::log::info("status: {}'s {} hand - {} on {}'s {} ({}{}), weight {:.2f}, palm {:.2f} off its spot, deepest {:+.2f} (probe {}), slipped {:.2f}, "
                                    "{} iterations{}",
                        tp->name, side == 0 ? "left" : "right", PhaseText(c.phase), p ? p->name : std::string("?"), HC::RegionOf(c.anchor), HC::KindText(c.kind),
                        c.kind == HC::Kind::kWrap ? (c.around ? ", fingers around" : ", fingers along") : "", c.weight, c.palmMiss, c.deepest, c.deepProbe, Len(c.slip),
                        c.iterations, c.locked ? ", locked" : "");
                }
    }

    bool inputHookOn = false;
    bool wasEnabled = true;

    // TKL: a pose that takes both her feet off the ground (legs crossed, knees drawn up) leaves her floating where the
    // animation holds her hips. Her lowest part's height over the ground she stands on, compared with what it was
    // before anything was posed, is how far she floats; she comes down at a steady speed and is set back up quickly.
    // Her bones' places are this frame's (the game lays them anew every frame it animates her), so nothing adds up.
    void ShiftBounds(RE::NiAVObject* a_obj, float a_dz, int a_depth = 0)
    {
        if (!a_obj || a_depth > 64) return;
        a_obj->worldBound.center.z += a_dz;
        if (auto* node = a_obj->AsNode())
            for (auto& child : node->GetChildren())
                if (child) ShiftBounds(child.get(), a_dz, a_depth + 1);
    }
    // TKL: what TouchGround laid into her root bone's local last (to take it back on a frame the animation leaves it)
    struct RootBake
    {
        bool            wrote = false;
        RE::NiTransform local, anim;
        RE::NiMatrix3   turn;
        RE::NiPoint3    pivot;
        float           drop = 0.0f;
    };
    std::unordered_map<std::uint32_t, RootBake> g_rootBake;
    bool SameXf(const RE::NiTransform& a_a, const RE::NiTransform& a_b)
    {
        return std::memcmp(&a_a.rotate, &a_b.rotate, sizeof(a_a.rotate)) == 0 && std::memcmp(&a_a.translate, &a_b.translate, sizeof(a_a.translate)) == 0 &&
               a_a.scale == a_b.scale;
    }
    RE::NiMatrix3 Identity3()
    {
        RE::NiMatrix3 m;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) m.entry[i][j] = i == j ? 1.0f : 0.0f;
        return m;
    }

    void TouchGround(Tracked& t, float a_dt)
    {
        auto  a = t.handle.get();
        auto& r = *t.rig;
        auto* root = r.node[kRoot];
        if (!a || !root || r.undrawn) return;
        // her whole body turned about a point: her bones, her points, the bounds the game decides by what is in view
        const auto turnAll = [&](const RE::NiMatrix3& a_R, const RE::NiPoint3& a_pivot) {
            RotateWorlds(root, a_pivot, a_R);
            for (auto& p : r.hpos) {
                const RE::NiPoint3 q = a_pivot + a_R * (RE::NiPoint3{ p.x, p.y, p.z } - a_pivot);
                p = { q.x, q.y, q.z };
            }
            if (t.root) {
                const std::function<void(RE::NiAVObject*, int)> turnBounds = [&](RE::NiAVObject* o, int depth) {
                    if (!o || depth > 64) return;
                    o->worldBound.center = a_pivot + a_R * (o->worldBound.center - a_pivot);
                    if (auto* node = o->AsNode())
                        for (auto& child : node->GetChildren())
                            if (child) turnBounds(child.get(), depth + 1);
                };
                turnBounds(t.root.get(), 0);
            }
        };
        const auto dropAll = [&](float a_dz) {   // (down by a_dz)
            TranslateWorlds(root, RE::NiPoint3{ 0.0f, 0.0f, -a_dz });
            for (auto& p : r.hpos) p.z -= a_dz;
            if (t.root) ShiftBounds(t.root.get(), -a_dz);
        };
        // last frame's turn / drop still in her root's local bit for bit (the animation didn't draw her): taken back first
        auto& bake = g_rootBake[t.id];
        if (bake.wrote) {
            if (SameXf(root->local, bake.local)) {
                if (bake.drop > 0.0f) dropAll(-bake.drop);
                turnAll(bake.turn.Transpose(), bake.pivot);
                root->local = bake.anim;
            }
            bake.wrote = false;
        }
        bake.anim = root->local;   // (the animation's)
        RE::NiMatrix3 turned = Identity3();
        RE::NiPoint3  turnedAt;
        bool          anyTurn = false;
        // ... and this frame's laid into it, so whatever recomputes her skeleton later keeps her so
        const auto bakeNow = [&](float a_drop) {
            auto* parent = root->parent;
            if ((!anyTurn && a_drop <= 0.0f) || !parent) return;
            const float     ps = parent->world.scale > 1e-4f ? parent->world.scale : 1.0f;
            RE::NiTransform l = root->local;
            l.rotate = parent->world.rotate.Transpose() * root->world.rotate;
            l.translate = (parent->world.rotate.Transpose() * (root->world.translate - parent->world.translate)) * (1.0f / ps);
            root->local = l;
            bake.wrote = true, bake.local = root->local, bake.turn = turned, bake.pivot = turnedAt, bake.drop = a_drop;
        };
        // TKL: her whole body turned about her pelvis (the pose panel's tilt): forward / back, sideways, about her own up -
        // on this frame's bones, before her height over the ground is taken
        {
            float      tilt[3] = { 0.0f, 0.0f, 0.0f };
            const bool tiltOn = Bridge::BodyTilt(tilt);
            // TKL round 26: her whole body point on top (up = back, her right, about her up); let go unlocked, what it set
            // stays in the session's tilt (the pose panel's)
            // (handed over only the frame the mouse lets go of it unlocked - a reset / an unlock lets it ease back to none)
            float       add[3] = { 0.0f, 0.0f, 0.0f };
            bool        moved = false, handed = false;
            static bool wasHeld[3] = { false, false, false };
            for (int i = 0; i < 3; ++i) {
                const int d = kBodyTiltBase + i;
                if (!r.dofOk[d]) continue;
                auto&       st = r.dof[d];
                const bool  letGo = wasHeld[i] && !st.held && !st.locked;
                wasHeld[i] = st.held;
                const float deg = st.smooth * 57.29578f * (i == 0 ? -1.0f : 1.0f);
                if (std::fabs(deg) < 1e-3f) continue;
                tilt[i] += deg, moved = true;
                if (letGo) add[i] = deg, st.smooth = st.target = st.vel = 0.0f, handed = true;
            }
            if (handed) Bridge::TiltAdd(add);
            if ((tiltOn || moved) && r.node[kPelvis]) {
                const auto turn = [](const RE::NiPoint3& a_axis, float a_degrees) {
                    const float   q = a_degrees * 0.01745329f, c = std::cos(q), n = std::sin(q), u = 1.0f - c;
                    const float   x = a_axis.x, y = a_axis.y, z = a_axis.z;
                    RE::NiMatrix3 m;
                    m.entry[0][0] = c + x * x * u, m.entry[0][1] = x * y * u - z * n, m.entry[0][2] = x * z * u + y * n;
                    m.entry[1][0] = y * x * u + z * n, m.entry[1][1] = c + y * y * u, m.entry[1][2] = y * z * u - x * n;
                    m.entry[2][0] = z * x * u - y * n, m.entry[2][1] = z * y * u + x * n, m.entry[2][2] = c + z * z * u;
                    return m;
                };
                const auto&         base = t.root ? t.root->world.rotate : root->world.rotate;
                const RE::NiPoint3  side = base * RE::NiPoint3{ 1.0f, 0.0f, 0.0f }, fwd = base * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                const RE::NiMatrix3 R = turn({ 0.0f, 0.0f, 1.0f }, tilt[2]) * turn(fwd, tilt[1]) * turn(side, tilt[0]);
                const RE::NiPoint3  pivot = r.node[kPelvis]->world.translate;
                turnAll(R, pivot);   // (her points and her bounds go with her)
                turned = R, turnedAt = pivot, anyTurn = true;
            }
        }
        const float ground = a->GetPosition().z;
        float       low = 1e9f;
        const auto  see = [&](int a_bone, float a_radius) {
            if (auto* n = r.node[a_bone]) low = (std::min)(low, n->world.translate.z - a_radius);
        };
        for (int s = 0; s < 2; ++s) see(SB(s, sToe), 0.0f), see(SB(s, sFoot), 0.0f), see(SB(s, sCalf), 3.0f), see(SB(s, sThigh), 6.5f), see(SB(s, sHand), 1.0f);
        see(kPelvis, 12.0f);   // (her bottom is well below the bone)
        see(kSpine2, 8.0f), see(kHead, 6.0f);   // (lying: her back and her head rest on the ground too)
        if (low > 1e8f) return bakeNow(0.0f);
        const float clear = low - ground;
        if (!t.groundKnown && !r.AnyActive() && !Bridge::BodyTilt(nullptr)) t.groundKnown = true, t.groundBase = clear;   // as the animation alone holds her
        const float want = t.groundKnown ? (std::max)(0.0f, clear - t.groundBase - 0.5f) : 0.0f;
        if (want > t.drop) t.drop = (std::min)(want, t.drop + 35.0f * a_dt);
        else t.drop = (std::max)(want, t.drop - 150.0f * a_dt);
        // her points are where she is; so are the bounds the game decides by what is in view (her face left the picture without this)
        if (t.drop > 0.01f) dropAll(t.drop);
        bakeNow(t.drop > 0.01f ? t.drop : 0.0f);
    }

    // TKL gaze (2026-11-19, user): while a touch session is on and the session holds nothing of her head (a pat, a kiss
    // ...), she looks toward the camera: her head turns a small share of the way (the assistant's Look, at most fGazeNeck
    // degrees from her head as it was when the gaze began), her eyes the rest (her face's eye heading / pitch, each frame)
    struct GazeState
    {
        bool                   on = false;
        Values                 ref{};
        std::bitset<kDofCount> held;
        float                  eh = 0.0f, ev = 0.0f;
        float                  logIn = 0.0f;
        RE::FormID             id = 0;
    } gaze;

    void GazeLetGo(Rig<Node>* r, bool a_keepHeld)
    {
        if (r && !a_keepHeld)
            for (int d = 0; d < kDofCount; ++d)
                if (gaze.held.test(std::size_t(d)) && r->dofOk[d]) r->dof[d].held = false;
        gaze = GazeState{};
    }

    void TouchGaze(Tracked& tp, float a_dt)
    {
        auto&             r = *tp.rig;
        Bridge::GazeAsk   ask;
        float             hw[3] = { 0.0f, 0.0f, 0.0f };
        const bool        headBusy = Bridge::HeadWanted(hw);
        auto*             cam = RE::PlayerCamera::GetSingleton();
        RE::NiAVObject*   croot = cam && cam->cameraRoot ? cam->cameraRoot.get() : nullptr;
        auto              ap = tp.handle.get();
        RE::Actor*        a = ap.get();
        if (!Bridge::GazeWanted(ask) || headBusy || !croot || !a || !r.Has(kHead) || !r.node[kHead]) {
            if (gaze.on) GazeLetGo(&r, headBusy);   // (the session's head movement holds the head now: left to it)
            return;
        }
        if (gaze.on && gaze.id != tp.id) gaze = GazeState{};   // (another session, another woman: the old hold is gone)
        if (!gaze.on) {
            gaze.on = true;
            gaze.id = tp.id;
            gaze.ref = CurrentValues(r);
        }
        const auto& an = GetAnatomy();
        const V3    cp{ croot->world.translate.x, croot->world.translate.y, croot->world.translate.z };
        // the neck: a small share of the way, held
        if (ask.neckDeg > 0.01f && ask.share > 0.001f) {
            SP::Assist::AssistSettings as;
            as.lookShare = ask.share;
            as.lookMost = Deg(ask.neckDeg);
            std::bitset<kDofCount> held;
            SP::Assist::Look(r, an, cp, as, a_dt, held, &gaze.ref);
            gaze.held |= held;
        }
        // the eyes: where the camera is, seen from her head (its face direction), as heading / pitch
        const auto&        hw2 = r.node[kHead]->world;
        const V3           face = an.handles[hForehead].facing;
        RE::NiPoint3       F = hw2.rotate * RE::NiPoint3{ face.x, face.y, face.z };
        const float        fl = F.Length();
        if (!(fl > 0.5f)) return;
        F = F * (1.0f / fl);
        RE::NiPoint3       D = croot->world.translate - hw2.translate;
        const float        dl = D.Length();
        if (!(dl > 1.0f)) return;
        D = D * (1.0f / dl);
        RE::NiPoint3       right = F.Cross(RE::NiPoint3{ 0.0f, 0.0f, 1.0f });
        if (right.Length() < 0.1f) return;
        right = right * (1.0f / right.Length());
        const RE::NiPoint3 up = right.Cross(F);
        const float        fwd = D.Dot(F);
        const float        th = std::clamp(std::atan2(D.Dot(right), fwd) * ask.signH, -ask.eyeH, ask.eyeH);
        const float        tv = std::clamp(std::atan2(D.Dot(up), std::sqrt((std::max)(0.0f, 1.0f - D.Dot(up) * D.Dot(up)))) * ask.signV, -ask.eyeV, ask.eyeV);
        const float        k = (std::min)(1.0f, a_dt * ask.eyeRate);
        gaze.eh += (th - gaze.eh) * k;
        gaze.ev += (tv - gaze.ev) * k;
        if (auto* fg = a->GetFaceGenAnimationData()) {
            RE::BSSpinLockGuard lk(fg->lock);
            fg->eyesHeadingBase = gaze.eh;
            fg->eyesPitchBase = gaze.ev;
            fg->eyesHeading = gaze.eh + fg->eyesHeadingOffset;
            fg->eyesPitch = gaze.ev + fg->eyesPitchOffset;
        }
        if (ask.debug && (gaze.logIn -= a_dt) <= 0.0f) {
            gaze.logIn = 2.0f;
            SKSE::log::info("TKL gaze: camera {:.0f} from her head, eyes heading {:.2f} pitch {:.2f} (wanted {:.2f} / {:.2f}, in front {:.2f})", dl, gaze.eh, gaze.ev, th, tv, fwd);
        }
    }

    // TKL: the touch session's breasts - what Touch.cpp asks of them (-1 .. 1 of each range), held while it asks
    void TouchBreasts(Rig<Node>& r)
    {
        {
            float       want[3] = { 0.0f, 0.0f, 0.0f };
            const bool  on = Bridge::HeadWanted(want);
            const int   dofs[3] = { kHeadPitch, kHeadYaw, kHeadRoll };
            want[0] *= GetAnatomy().dofs[kHeadPitch].upSign > 0 ? 1.0f : -1.0f;   // (asked chin-up positive)
            for (int i = 0; i < 3; ++i) {
                const int d = dofs[i];
                if (!r.dofOk[d]) continue;
                auto& st = r.dof[d];
                if (st.locked) continue;
                if (on) {
                    const float lim = want[i] >= 0.0f ? r.hi[d] : -r.lo[d];
                    st.target = std::clamp(want[i], -1.0f, 1.0f) * lim;
                    st.held = true, st.touched = true;
                    touchHeld[std::size_t(6 + i)] = true;
                } else if (touchHeld[std::size_t(6 + i)]) {
                    st.held = false;
                    touchHeld[std::size_t(6 + i)] = false;
                }
            }
        }
        for (int s = 0; s < 2; ++s) {
            Bridge::BreastAsk ask;
            const bool        on = Bridge::BreastWanted(s, ask);
            const int         dofs[3] = { SD(s, dBreastLift), SD(s, dBreastSide), SD(s, dBreastTwist) };
            const float       want[3] = { ask.lift, ask.side, ask.twist };
            for (int i = 0; i < 3; ++i) {
                const int d = dofs[i];
                if (!r.dofOk[d]) continue;
                auto& st = r.dof[d];
                if (st.locked) continue;   // the user's own pose of it stays
                if (on) {
                    const float lim = want[i] >= 0.0f ? r.hi[d] : -r.lo[d];
                    // TKL round 22: a hand pulls her breast past its posing range (up most of all: it was the weakest)
                    const float gain = i == 0 ? (want[i] > 0.0f ? 3.0f : 2.0f) : i == 1 ? 2.2f : 1.0f;   // (round 24: further still)
                    st.target = std::clamp(want[i], -1.0f, 1.0f) * lim * gain;
                    st.held = true, st.touched = true;
                    touchHeld[std::size_t(s * 3 + i)] = true;
                } else if (touchHeld[std::size_t(s * 3 + i)]) {
                    st.held = false;
                    touchHeld[std::size_t(s * 3 + i)] = false;
                }
            }
        }
    }

    void RunFrame()
    {
        static auto last = std::chrono::steady_clock::now();
        const auto  now = std::chrono::steady_clock::now();
        const float dt = std::clamp(std::chrono::duration<float>(now - last).count(), 0.0f, 0.1f);
        last = now;
        MaybeReloadConfig();   // first: Enabled = 1 must be read again after Enabled = 0
        const bool enabled = cfg.enabled && inputHookOn;
        if (enabled != wasEnabled) {
            wasEnabled = enabled;
            g_dropOwnership = true;   // no key press stays "ours" across the switch
            showDown = false;
            if (!enabled) {
                for (auto& t : tracked) LetGo(*t, "posing switched off in the ini");
                if (!inputHookOn) SKSE::log::error("posing off - the input hook isn't in (see the input hook line above)");
                else SKSE::log::info("posing off (ini) - everyone eases back into the animation");
            } else {
                SKSE::log::info("posing on (ini)");
            }
        }
        if (!enabled && tracked.empty()) {
            ProcessSceneEvents(false);   // drained, not replayed when posing comes back on
            g_inScene = false;
            Unfreeze("posing is off");
            PanelDown("posing is off");   // (before the input queue goes unread)
            if (g_drawAny.load() || ui.Fade() > 0.0f) {
                ui.SetActors({}, GetAnatomy());
                HideNow();
            }
            CloseUiMenu("posing is off");   // no empty menu of ours left behind
            std::scoped_lock l(g_inLock);
            g_inQueue.clear();
            return;
        }
        const char* why = MenuBlocks();
        const bool  blocked = *why != 0;
        g_blocked = blocked;
        static bool loggedBlock = false;
        if (blocked && showDown && !loggedBlock) {
            loggedBlock = true;
            SKSE::log::info("the show key is held but the overlay stays down: {}", why);
        } else if (!blocked) {
            loggedBlock = false;
        }
        PollSexLabPlus();   // (its stages taken go out as scene events, read right below)
        ProcessSceneEvents(enabled);
        if (tracked.empty()) {
            g_inScene = false;
            Unfreeze("nobody is in a scene");
            // the panel is for a scene (before the input below: an open still in it is refused)
            panelWorld = PanelWorld{};
            panelWorld.inScene = false, panelWorld.blocked = blocked, panelWorld.faulted = g_faulted.load();
            PanelDown("nobody is posable");
            if (!showDown && ui.Fade() <= 0.0f) CloseUiMenu("nobody is posable");
            if (showDown || ui.Active() || ui.Fade() > 0.0f) {
                ui.SetActors({}, GetAnatomy());   // first: nothing in the interaction refers to a rig any more
                DrainInput();
                ui.SetActive(false);
                ui.EndFrame(MakeProjector(), dt);
                Publish();
            } else {
                std::scoped_lock l(g_inLock);
                g_inQueue.clear();
            }
            return;
        }
        if (blocked) {
            // nothing animates (or a menu is up): leave the skeletons as they are, nothing drawn over the menu
            g_inScene = false;
            panelWorld = PanelWorld{};   // the panel closes at once (before the input: an open still in it is refused)
            panelWorld.blocked = true, panelWorld.faulted = g_faulted.load();
            PanelDown("a game menu is open or the game is paused");
            DrainInput();
            HideNow();
            return;
        }
        const auto t0 = std::chrono::steady_clock::now();
        const auto& an = GetAnatomy();
        const auto  acc = GameAccess();
        camera = RE::Main::WorldRootCamera();
        Tuning tu;
        tu.dragFollow = cfg.dragFollow, tu.returnSpeed = cfg.returnSpeed;
        if (configChanged.exchange(false))
            for (auto& t : tracked)
                if (t->rig) DecideFor(*t);
        ui.cfg.dragSpeed = cfg.dragSpeed, ui.cfg.cursorSpeed = cfg.cursorSpeed, ui.cfg.pointSize = cfg.pointSize, ui.cfg.keepOnRelease = cfg.keepOnRelease;
        ui.cfg.aimArms = cfg.assistant && HandsOn() && !g_assistOff;   // a hand point's drag aims from its first frame while the assistant runs

        // every 0.5 s: anyone no longer in an OStim / SexLab scene lets go (a missed stop event)
        static std::int64_t nextCheck = 0;
        const auto          ms = static_cast<std::int64_t>(GetTickCount64());
        const bool          check = ms >= nextCheck;
        if (check) nextCheck = ms + 500;

        // 1. per actor: 3D, rig, undo / snapshot / measure
        std::vector<ActorEntry<Node>> entries;
        for (auto it = tracked.begin(); it != tracked.end();) {
            auto& t = **it;
            auto  a = t.handle.get();
            if (!a || a->IsDeleted() || a->IsDisabled()) {
                SKSE::log::info("{}: gone", t.name);
                it = tracked.erase(it);
                continue;
            }
            if (check && !t.ending && !StillInScene(t, a.get())) LetGo(t, t.framework == Framework::kTouch ? "the touch session is over" : t.framework == Framework::kSexLab ? "not in a SexLab scene any more" : "not in an OStim scene any more");
            auto* root = a->Get3D(false);
            if (!root) {   // no 3D (unloaded): nothing of ours is on anything
                // (her skin's cache too - it holds the old 3D's shapes, and a new 3D at the old root's address would take it
                // for its own)
                t.rig.reset(), t.root.reset(), t.surface.reset();
                for (auto& k : t.keep) k.reset();
                if (t.ending) {
                    it = tracked.erase(it);
                    continue;
                }
                ++it;
                continue;
            }
            if (root != t.root.get()) Resolve(t, root);
            ProbeSurface(t, root, dt);                            // the skin probe (log only; [Debug] SurfaceProbe = 1)
            t.rig->freedom = Freedom(cfg.freedom);                // how far her joints may go (before the ranges are measured)
            const bool ok = PreFrame(*t.rig, acc, an, dt, tu);    // (a frame the game didn't animate her: she is left as she is)
            // for the log: the game didn't animate her this frame (our mark still on her pelvis - what is
            // posed on her stays exactly as it is, PreFrame)
            if (t.rig->undrawn) {
                if (t.stillFrames++ == 0) {
                    t.stillTime = 0.0f;
                    t.stillOnScreen = ok && HeadOnScreen(*t.rig, t.stillAt);
                }
                t.stillTime += dt;
            } else if (t.stillFrames > 0) {
                if (t.stillFrames >= 20 && (++t.stillLogs <= 5 || t.stillLogs % 50 == 0))
                    SKSE::log::info("{}: the game didn't animate her for {} frames ({:.1f} s) - when it stopped her head was {} (screen {:.2f}, {:.2f}, depth {:.3f}); "
                                    "what was posed on her was kept exactly [{} time(s)]",
                        t.name, t.stillFrames, t.stillTime, t.stillOnScreen ? "on screen" : "off screen", t.stillAt.x, t.stillAt.y, t.stillAt.z, t.stillLogs);
                t.stillFrames = 0;
            }
            if (t.ending) {
                t.endingFor += dt;
                if (!ok || !t.rig->AnyActive() || t.endingFor > 2.0f) {
                    // PreFrame just gave every bone we had written back exactly what it had before us (stale ones) or
                    // the animation has (fresh ones), and nothing is applied this frame: drop her clean. (On a
                    // frame the game didn't animate her PreFrame left her as she was - what of ours is still exactly
                    // ours goes back now, the bones no animation drives included)
                    if (t.rig->undrawn) UndoStale(*t.rig, acc);
                    SKSE::log::info("{}: back to the animation - no longer posed", t.name);
                    it = tracked.erase(it);
                    continue;
                }
            }
            if (!ok) {
                if (t.brokenFrames++ % 300 == 0) {
                    const auto& r = *t.rig;
                    const auto  bone = r.brokenBone >= 0 ? GetAnatomy().boneNames[r.brokenBone] : std::string("?");
                    const auto  why = r.brokenKind == 1 ? std::format("{} is not a finite transform", bone) :
                                      r.brokenKind == 2 ? std::format("{} is flung {:.3g} units off her body", bone, r.brokenValue) :
                                      r.brokenKind == 3 ? std::format("the root is scaled to {:.3g}", r.brokenValue) :
                                      r.brokenKind == 4 ? std::format("{}'s rotation isn't a rotation any more (off by {:.3g})", bone, r.brokenValue) :
                                                          std::string("?");
                    SKSE::log::warn("{}: her skeleton is broken this frame ({}) - not posed", t.name, why);
                }
                ++it;
                continue;
            }
            t.brokenFrames = 0;
            if (t.profilePending && !t.ending) {   // her new stage's profile (eases in from here)
                t.profilePending = false;
                ApplyProfileTo(t, false);
            }
            t.distant = camera && Len(t.rig->pre.t[kRoot] - ToV3(camera->world.translate)) > cfg.maxDistance;
            entries.push_back({ t.id, t.rig.get(), { t.contacts[0].Placed(), t.contacts[1].Placed() } });   // (its hands' look)
            ++it;
        }
        // who the mouse can reach this frame: near and still in a scene. A rig it can't reach (out of range, letting
        // go) holds nothing - whatever was held on it eases back (or stays, if locked)
        std::vector<ActorEntry<Node>> shown;
        for (auto& e : entries) {
            bool reach = false;
            for (auto& t : tracked)
                if (t->id == e.id && !t->distant && !t->ending && !(t->player && t->framework == Framework::kTouch && Bridge::PoseMode())) reach = true;   // TKL: a touch session poses her only
            if (reach) shown.push_back(e);
            else Interaction<Node>::LetGoOf(*e.rig, cfg.keepOnRelease);
        }
        // the show key is ours only while the PLAYER is in a scene (Left Alt is sprint everywhere else, also next to
        // an NPC-only scene)
        auto*      player = RE::PlayerCharacter::GetSingleton();
        const bool playerInScene = PlayerInScene(player);
        // a freeze holds only while you are in the scene, and only on who is still in it (Freeze.h)
        if (g_frozen.Any()) {
            const auto inScene = [](std::uint32_t a_id) {
                for (auto& tp : tracked)
                    if (tp->id == a_id && !tp->ending) return true;
                return false;
            };
            if (const int n = SyncFrozen(g_frozen, enabled, playerInScene, player ? player->GetFormID() : 0, inScene); n > 0)
                SKSE::log::info("freeze: {} let go - {}", n, !enabled ? "posing is off" : !playerInScene ? "you left the scene" : "no longer in the scene");
        }
        bool       anyPoints = false;
        if (enabled && playerInScene)
            for (auto& e : shown)
                for (int h = 0; h < kHandleCount; ++h) anyPoints |= e.rig->handleLive[h];
        g_inScene = anyPoints;
        // what can keep the panel down now (it opens only in a scene, never over a menu, only in our UI menu)
        {
            auto* u = RE::UI::GetSingleton();
            panelWorld = PanelWorld{};
            panelWorld.posingOn = enabled, panelWorld.inScene = playerInScene, panelWorld.blocked = false;
            panelWorld.menusShown = u && u->IsShowingMenus();
            panelWorld.uiMenuOk = g_uiMenuState.load() < 2, panelWorld.panelOk = g_panelUiState.load() != 3, panelWorld.faulted = g_faulted.load();
            g_panelReady = PanelBlocks(panelWorld) == nullptr;
        }

        // 2. input: the frame's events, in order (only the reachable actors are in the interaction)
        ui.SetActors(shown, an);
        DrainInput();
        CheckShowKey(dt);
        // TKL: the touch session's reach - the player's hand point dragged for the user, its aim where the page's cursor is
        // (the posing assistant brings the hand there); only without the show key and with the hand system on
        {
            float      rx = 0.0f, ry = 0.0f;
            int        side = 1;
            const bool reach = !showDown && anyPoints && cfg.assistant && HandsOn() && !g_assistOff && player && Bridge::ReachWanted(rx, ry, side);
            ui.SetActive((showDown || reach) && anyPoints && !panel.Open());   // the mouse is the panel's while it is open
            if (reach) {
                const Projector pj = MakeProjector();
                ui.cfg.aimArms = true;
                if (ui.ForceDrag(player->GetFormID(), SH(side, hHand))) ui.ForceAim({ rx * pj.width, ry * pj.height });
                reachWas = true;
            } else if (reachWas) {
                ui.ForceEnd();
                reachWas = false;
            }
        }
        if (Bridge::TakePoseReset()) ui.ResetAll();   // TKL: the touch panel's pose reset
        ui.ApplyInput(dt);
        if (ui.tiltReset) ui.tiltReset = false, Bridge::TiltZero();   // TKL: her whole-body point reset: its kept turn too
        DropHands();   // hands the mouse let go of (a reset, every point let go) - off whoever they rest on

        // 3. per actor: smooth / apply / points. In two halves with the hands in between - the pose everyone would
        // have (PostFrameA, nothing written), the hands resting on skin (on that pose: skin read within budget first), then
        // everyone drawn (PostFrameB: with a hand's weight 0, bit for bit the pose before)
        ScanSurfaces(dt);
        for (auto& tp : tracked)   // TKL: the touch session's hold on her breasts (targets set before the pose is laid)
            if (tp->rig && tp->framework == Framework::kTouch && !tp->player) TouchBreasts(*tp->rig), TouchGaze(*tp, dt);
        for (auto& e : entries) PostFrameA(*e.rig, an, dt, tu);
        AssistPass(entries, dt);   // the posing assistant, bodies that block each other (the dragged one's scene)
        HandsPass(entries, dt, tu);
        for (auto& e : shown)
            if (const Tracked* t = TrackedById(e.id))
                for (int s = 0; s < 2; ++s) ui.SetPlaced(e.id, s, t->contacts[std::size_t(s)].Placed());
        for (auto& e : entries) PostFrameB(*e.rig, acc, an);
        for (auto& tp : tracked)   // TKL: no floating over the ground in a touch session's pose
            if (tp->rig && tp->framework == Framework::kTouch && !tp->player && !tp->ending) TouchGround(*tp, dt);

        // 4. points on screen, picking, finishing a grab; the panel; then the overlay for Present
        CheckScreenY(shown);
        ui.EndFrame(MakeProjector(), dt);
        NoteOwnHead(shown);
        if (g_panelStale.load()) CloseUiMenu("a fault left the panel's last look in it");   // (a new menu holds none)
        PanelFrame(dt);
        Publish();

        // the overlay is up but Present hasn't drawn a frame of it in a second: say why, once (the log has the answer)
        static bool          wasUp = false, toldNoDraw = false;
        static float         upFor = 0.0f;
        static std::uint32_t drawnAtUp = 0;
        if (g_drawAny.load()) {
            if (!wasUp) wasUp = true, upFor = 0.0f, drawnAtUp = g_framesDrawn.load();
            upFor += dt;
            if (!toldNoDraw && upFor >= 1.0f && g_framesDrawn.load() == drawnAtUp) {
                toldNoDraw = true;
                const int rs = g_renderState.load();
                SKSE::log::error("overlay: up for a second but nothing was drawn - Presents on the frame thread ({}): {}, elsewhere: {} (last from thread {}); renderer {}",
                    GetCurrentThreadId(), g_presentsHere.load(), g_presentsElsewhere.load(), g_lastElsewhere.load(), rs == 1 ? "ready" : rs == 2 ? "off" : "not set up");
            }
        } else {
            wasUp = false;
        }
        // the same for the UI menu - points published for a second, none laid into its clips
        static bool          uiWasUp = false, uiToldNoDraw = false;
        static float         uiUpFor = 0.0f;
        static std::uint32_t uiDrawnAtUp = 0;
        bool                 uiWanted = false;
        {
            std::scoped_lock l(g_uiLock);
            uiWanted = !g_uiFrame.frame.items.empty();
        }
        if (uiWanted) {
            if (!uiWasUp) uiWasUp = true, uiUpFor = 0.0f, uiDrawnAtUp = g_uiFramesDrawn.load();
            uiUpFor += dt;
            if (!uiToldNoDraw && uiUpFor >= 1.0f && g_uiFramesDrawn.load() == uiDrawnAtUp) {
                uiToldNoDraw = true;
                auto*     u = RE::UI::GetSingleton();
                const int ms2 = g_uiMenuState.load();
                SKSE::log::error("overlay: up for a second but nothing was laid into the UI menu - the menu {}, its movie {}", u && u->IsMenuOpen(kUiMenu) ? "is open" : "is NOT open",
                    ms2 == 1 ? "is loaded (its AdvanceMovie isn't called?)" : ms2 == 2 ? "couldn't be loaded" : ms2 == 3 ? "faulted" : "isn't made yet");
            }
        } else {
            uiWasUp = false;
        }

        if (!ui.messages.empty()) {
            for (auto& m : ui.messages) {
                SKSE::log::info("{}", m);
                if (cfg.notifications) RE::SendHUDMessage::ShowHUDMessage(("Posing: " + m).c_str());
            }
            ui.messages.clear();
        }
        if (!tipShown && anyPoints) {
            tipShown = true;
            if (cfg.notifications) RE::SendHUDMessage::ShowHUDMessage(std::format(SP_TITLE ": hold {} for the points", KeyName(cfg.showKey)).c_str());
        }

        const double cost = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        worstMs = std::max(worstMs, cost);
        if (ms >= nextStatus) {
            nextStatus = ms + 10000;
            int locked = 0, moved = 0, stale = 0;
            for (auto& e : entries) {
                stale += e.rig->staleJoints;
                for (auto& d : e.rig->dof) locked += d.locked, moved += std::fabs(d.smooth) > 1e-3f;
            }
            static std::uint32_t lastDrawn = 0, lastHere = 0, lastElsewhere = 0, lastUi = 0, lastRedraws = 0;
            const std::uint32_t  drawn = g_framesDrawn.load(), here = g_presentsHere.load(), elsewhere = g_presentsElsewhere.load(), uiDrawn = g_uiFramesDrawn.load(),
                                redraws = g_uiRedraws.load();
            SKSE::log::info("status: {} posable, {} away from the animation ({} locked), {} stale joint{} this frame, worst frame cost {:.3f} ms, overlay {}; "
                            "last 10 s: {} frames drawn, {} Presents on the frame thread, {} elsewhere{}; {}",
                entries.size(), Movements(std::size_t(moved)), locked, stale, stale == 1 ? "" : "s", worstMs, ui.Active() ? "on" : panel.Open() ? "off (the panel is open)" : "off",
                drawn - lastDrawn, here - lastHere, elsewhere - lastElsewhere,
                uiDrawn != lastUi ? std::format(", {} frames drawn in the UI menu ({} points drawn anew)", uiDrawn - lastUi, redraws - lastRedraws) : "",
                HandsStatus());   // the hands and their cost
            HandLines();
            lastDrawn = drawn, lastHere = here, lastElsewhere = elsewhere, lastUi = uiDrawn, lastRedraws = redraws;
            worstMs = 0.0;
            // each man's kneel - up / down and forward / back: how far (of what was asked: it waits while he isn't
            // standing), its range now, how much he stands, how his legs hold him
            for (auto& tp : tracked) {
                if (!tp->rig || !tp->rig->dofOk[kHipHeight]) continue;
                const auto& r = *tp->rig;
                const auto& st = r.dof[kHipHeight];
                const auto& sf = r.dof[kHipForward];
                const float k = st.smooth, asked = st.held || st.locked ? st.target : 0.0f;
                const float f = sf.smooth, askedF = sf.held || sf.locked ? sf.target : 0.0f;
                if (std::fabs(k) < 1e-3f && std::fabs(asked) < 1e-3f && std::fabs(f) < 1e-3f && std::fabs(askedF) < 1e-3f) continue;
                auto leg = [&](int s) {
                    return r.legKneels[s] ? std::format("stands {:.2f} / kneels {:.2f}", r.holds[s].stand, r.holds[s].kneel) : std::string("not there (moves with him)");
                };
                SKSE::log::info("status: {} - kneel {:+.1f} of {:+.1f} asked, laid {:+.1f} (range {:+.1f} .. {:+.1f}){}, forward {:+.1f} of {:+.1f} asked (range {:+.1f} .. "
                                "{:+.1f}){}; standing {:.2f} now, gate {:.2f}; kneeling {:.2f} now, gate {:.2f}, arc {:+.2f}; left leg {}, right leg {}",
                    tp->name, k, asked, r.kneelHeight, r.lo[kHipHeight], r.hi[kHipHeight], st.locked ? ", locked" : "", f, askedF, r.lo[kHipForward], r.hi[kHipForward],
                    sf.locked ? ", locked" : "", r.standing, r.stance.gate, r.kneeling, r.kneelStance.gate, r.kneelArc, leg(0), leg(1));
            }
        }
    }

    // ------------------------------------------------------------------------------------------------ hooks
    std::string ModuleAt(std::uintptr_t a_addr)
    {
        auto* p = reinterpret_cast<const std::uint8_t*>(a_addr);
        if (p && p[0] == 0xFF && p[1] == 0x25 && *reinterpret_cast<const std::int32_t*>(p + 2) == 0) a_addr = *reinterpret_cast<const std::uintptr_t*>(p + 6);
        HMODULE mod = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(a_addr), &mod) || !mod)
            return std::format("{:X} (no module)", a_addr);
        char path[MAX_PATH]{};
        GetModuleFileNameA(mod, path, MAX_PATH);
        return std::filesystem::path(path).filename().string();
    }

    // the module an address lies in, WITHOUT reading the address (it may be the bad pointer a fault came from)
    std::string ModuleOf(std::uintptr_t a_addr, std::uintptr_t* a_base = nullptr)
    {
        HMODULE mod = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(a_addr), &mod) || !mod)
            return std::format("{:X} (no module)", a_addr);
        if (a_base) *a_base = reinterpret_cast<std::uintptr_t>(mod);
        char path[MAX_PATH]{};
        GetModuleFileNameA(mod, path, MAX_PATH);
        return std::filesystem::path(path).filename().string();
    }

    bool           frameHookOn = false;
    bool           faulted = false;   // a hardware fault happened in our frame: our objects are not touched again
    DWORD          faultCode = 0;
    std::uintptr_t faultAt = 0;

    bool RunFrameCpp()
    {
        try {
            RunFrame();
            return true;
        } catch (const std::exception& e) {
            SKSE::log::error("frame: {} - posing switched off for this session", e.what());
        } catch (...) {
            SKSE::log::error("frame: an unknown exception - posing switched off for this session");
        }
        return false;
    }
    int FaultFilter(EXCEPTION_POINTERS* a_ep)
    {
        faultCode = a_ep->ExceptionRecord->ExceptionCode;
        faultAt = reinterpret_cast<std::uintptr_t>(a_ep->ExceptionRecord->ExceptionAddress);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    // a fault in our frame must not take the game down: posing switches itself off instead (and says where).
    // 1 = ran, 0 = a C++ exception (our state is consistent), -1 = a hardware fault (our state may not be)
    int RunFrameSafe()
    {
        __try {
            return RunFrameCpp() ? 1 : 0;
        } __except (FaultFilter(GetExceptionInformation())) {
            return -1;
        }
    }

    // ---- SexLab's steps (above) come on its Papyrus threads: a fault reading them must not take the game down either -
    // SexLab scenes switch off instead (its actors are let go by the 0.5 s check), and the log says where
    DWORD          g_slFaultCode = 0;
    std::uintptr_t g_slFaultAt = 0;
    bool           SexLabStepTry(const SKSE::ModCallbackEvent& a_event)
    {
        try {
            SexLabStepCpp(a_event);
            return true;
        } catch (const std::exception& e) {
            SKSE::log::error("SexLab: {} - SexLab scenes switched off for this session", e.what());
        } catch (...) {
            SKSE::log::error("SexLab: an unknown exception - SexLab scenes switched off for this session");
        }
        return false;
    }
    int SexLabFaultFilter(EXCEPTION_POINTERS* a_ep)
    {
        g_slFaultCode = a_ep->ExceptionRecord->ExceptionCode;
        g_slFaultAt = reinterpret_cast<std::uintptr_t>(a_ep->ExceptionRecord->ExceptionAddress);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    int SexLabStepSafe(const SKSE::ModCallbackEvent& a_event)
    {
        __try {
            return SexLabStepTry(a_event) ? 1 : 0;
        } __except (SexLabFaultFilter(GetExceptionInformation())) {
            return -1;
        }
    }
    struct SexLabSink : RE::BSTEventSink<SKSE::ModCallbackEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
        {
            if (!a_event || !g_slOn.load(std::memory_order_relaxed) || g_faulted.load(std::memory_order_relaxed)) return RE::BSEventNotifyControl::kContinue;
            if (const int r = SexLabStepSafe(*a_event); r != 1) {
                g_slOn = false;
                if (r < 0) {
                    std::uintptr_t base = 0;
                    const auto     where = ModuleOf(g_slFaultAt, &base);
                    SKSE::log::error("SexLab: fault {:08X} at {}+{:X} reading a scene step - SexLab scenes switched off for this session", g_slFaultCode, where, g_slFaultAt - base);
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    } sexLabSink;

    // at the data load: SexLab.esm and its animating faction there = its scenes are followed
    void ConnectSexLab()
    {
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh || !dh->LookupModByName("SexLab.esm")) {
            SKSE::log::info("SexLab.esm isn't loaded - no SexLab scenes");
            return;
        }
        g_slFaction = dh->LookupForm<RE::TESFaction>(0x00E50F, "SexLab.esm");
        auto* src = SKSE::GetModCallbackEventSource();
        if (!g_slFaction || !src) {
            SKSE::log::error("SexLab.esm is loaded, but {} - no SexLab scenes", !g_slFaction ? "its animating faction (00E50F) isn't there" : "SKSE's mod events aren't");
            return;
        }
        src->AddEventSink(&sexLabSink);
        g_slOn = true;
        SKSE::log::info("SexLab: its scenes are followed - classic SexLab or SexLab P+ (its animating faction {:08X})", g_slFaction->GetFormID());
    }

    struct FrameHook
    {
        static void thunk()
        {
            g_frameThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
            ++g_frameNo;
            if (frameHookOn) {
                const int r = RunFrameSafe();
                if (r != 1) {
                    frameHookOn = false;
                    g_frozen.Clear();   // the scene plays on (a few atomics: safe after any fault)
                    // the input thread lets go of everything: the keys and the mouse are the game's again
                    g_inScene = false;
                    g_dropOwnership = true;
                    g_panelReady = false, g_panelDrop = true;   // the panel's mouse / Esc too
                    g_drawAny = false;   // Present stops drawing (it checks this before it takes the lock)
                    if (r == 0) {
                        // a clean exception: the interaction is consistent - empty it the safe way round
                        ui.SetActors({}, GetAnatomy());
                        (void)panel.TakeCommands(), panel.Hide();   // the panel too (HideNow takes its look off the menu)
                        HideNow();
                    } else {
                        faulted = true;   // no lock / object of ours is touched again (the fault may sit inside one)
                        g_faulted = true;
                        std::uintptr_t base = 0;
                        const auto     where = ModuleOf(faultAt, &base);
                        SKSE::log::error("frame: fault {:08X} at {}+{:X} - posing switched off for this session", faultCode, where, faultAt - base);
                    }
                }
            }
            Bridge::TouchFrame();   // TKL: the touch session's frame (Touch.cpp)
            func();
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // TKL: the hooks below sit at fixed offsets inside two game functions, measured on SE 1.5.97 and AE 1.6.1170. AE
    // 1.6.1130 is the same code recompiled, so its offsets can sit a few bytes off: if the measured offset doesn't show
    // the expected bytes, look in a narrow window around it, and use the spot only when exactly one place there has
    // the whole shape. Nothing found = nothing hooked, as before.
    template <class Shape>
    std::uintptr_t FindHookSite(std::uintptr_t a_fn, std::uintptr_t a_off, std::uintptr_t a_window, Shape a_shape)
    {
        auto at = [&](std::uintptr_t o) { return a_shape(reinterpret_cast<const std::uint8_t*>(a_fn + o)); };
        if (at(a_off)) return a_fn + a_off;
        std::uintptr_t       found = 0;
        int                  n = 0;
        const std::uintptr_t lo = a_off > a_window + 16 ? a_off - a_window : 16;
        for (std::uintptr_t o = lo; o <= a_off + a_window; ++o)
            if (at(o)) {
                found = a_fn + o;
                ++n;
            }
        return n == 1 ? found : 0;
    }

    void InstallFrameHook()
    {
        static bool done = false;
        if (done) return;
        done = true;
        REL::Relocation<std::uintptr_t> fn{ REL::RelocationID(35565, 36564) };
        const std::uintptr_t            wantOff = REL::Module::IsVR() ? 0x7EE : (REL::Module::IsAE() ? 0xC26 : 0x748);
        // the call's neighbourhood, as measured on the decrypted executables (tools\ae_check.cpp): SE +0x748 = the
        // empty per-frame call, a call before it, "mov rcx, [rip+x]" after it; AE 1.6.1170 +0xC26 = the call right
        // before AE's empty one (the same moment in the frame: only thread-local bookkeeping in between), then that
        // call, then the same "mov rcx, [rip+x]". Anything else is a build we haven't measured: nothing is touched
        const bool isAE = REL::Module::IsAE();
        auto       shapeAt = [isAE](const std::uint8_t* p) {
            return isAE ? p[-5] == 0xE8 && p[0] == 0xE8 && p[5] == 0xE8 && p[10] == 0x48 && p[11] == 0x8B && p[12] == 0x0D
                        : p[-5] == 0xE8 && p[0] == 0xE8 && p[5] == 0x48 && p[6] == 0x8B && p[7] == 0x0D;
        };
        const std::uintptr_t site = FindHookSite(fn.address(), wantOff, 0x200, shapeAt);
        if (!site) {
            const auto* q = reinterpret_cast<const std::uint8_t*>(fn.address() + wantOff);
            SKSE::log::error("frame hook: Main::Update+{:X} isn't the call it is in the game builds I know (bytes {:02X} {:02X} {:02X}) - posing off, nothing touched", wantOff,
                q[-5], q[0], q[5]);
            return;
        }
        const std::uintptr_t off = site - fn.address();
        const auto*          p = reinterpret_cast<const std::uint8_t*>(site);
        if (off != wantOff) SKSE::log::info("frame hook: the call sits at Main::Update+{:X} on this build (+{:X} on the builds measured)", off, wantOff);
        const std::uintptr_t before = site + 5 + *reinterpret_cast<const std::int32_t*>(p + 1);
        FrameHook::func = SKSE::GetTrampoline().write_call<5>(site, FrameHook::thunk);
        frameHookOn = true;
        SKSE::log::info("frame hook: Main::Update+{:X} chained; the call went to {} before (thread {}, plugins loaded on {})", off, ModuleAt(before), GetCurrentThreadId(), g_loadThread);
    }

    // the input dispatch: our keys / the mouse out of the event list while the overlay is up (or the panel is
    // open). What is taken is decided by InputRoute.h's Route (with the panel closed exactly the decision this hook made
    // before the panel); here only the game's events are read into its facts
    struct InputHook
    {
        static inline std::mutex lock;
        static inline RouteState rs;   // what we hold: the presses we took, the show key, the panel (under lock)

        static void Push(const OutEv& o) { PushInput({ InKind(int(o.kind)), o.a, o.down }); }

        // an event as Route reads it: a mouse move, or a button of the keyboard / the mouse; anything else (a gamepad, a
        // thumbstick, a char, a device connecting) is the game's
        static InFacts Facts(RE::InputEvent* e)
        {
            switch (e->GetEventType()) {
            case RE::INPUT_EVENT_TYPE::kMouseMove: {
                auto* m = static_cast<RE::MouseMoveEvent*>(e);
                return MoveFacts(float(m->mouseInputX), float(m->mouseInputY));
            }
            case RE::INPUT_EVENT_TYPE::kButton: {
                auto*      b = e->AsButtonEvent();
                const auto d = b->GetDevice();
                return ButtonFacts(d == RE::INPUT_DEVICE::kKeyboard ? InDev::kKeyboard : d == RE::INPUT_DEVICE::kMouse ? InDev::kMouse : InDev::kOther, b->GetIDCode(),
                    b->Value(), b->HeldDuration());
            }
            default:
                return InFacts{};
            }
        }

        static void thunk(RE::BSTEventSource<RE::InputEvent*>* a_src, RE::InputEvent* const* a_events)
        {
            if (!g_enabled.load() || !a_events || !*a_events) return func(a_src, a_events);
            RE::InputEvent* head = nullptr;
            bool            changed = false;
            {
                std::scoped_lock l(lock);
                BeginPoll(rs, g_dropOwnership.exchange(false), g_panelDrop.exchange(false), Push);
                InWorld w;
                w.scene = g_inScene.load(), w.blocked = g_blocked.load();
                w.panelReady = g_panelReady.load() && !g_faulted.load();
                w.nowMs = std::uint32_t(GetTickCount()), w.beatMs = g_panelBeatMs.load();
                w.showKey = g_showKey.load(), w.lockKey = g_lockKey.load(), w.saveKey = g_saveKey.load(), w.cycleKey = g_cycleKey.load(), w.freezeKey = g_freezeKey.load();
                w.panelKey = g_faulted.load() ? 0 : g_panelKey.load();
                RE::InputEvent* tail = nullptr;
                float           mx = 0.0f, my = 0.0f;
                // TKL: the touch session's pose mode holds the show key for the user
                static bool poseWas = false;
                const bool  pose = Bridge::PoseMode();
                if (pose && !rs.showHeld) rs.showHeld = true, Push(OutEv{ Out::kShowDown });
                if (!pose && poseWas) rs.showHeld = false, Push(OutEv{ Out::kShowUp });
                poseWas = pose;
                for (RE::InputEvent* e = *a_events; e;) {
                    RE::InputEvent* next = e->next;
                    const InFacts tf = Facts(e);
                    if (e->GetEventType() == RE::INPUT_EVENT_TYPE::kMouseMove) {   // TKL: the touch session's drags follow the mouse itself
                        auto* mm = static_cast<RE::MouseMoveEvent*>(e);
                        Bridge::TouchMouse(float(mm->mouseInputX), float(mm->mouseInputY));
                    }
                    if (Bridge::TouchDragFree()) {   // TKL: a free drag - nothing reaches the game (the session reads the buttons)
                        if (!tf.move) Bridge::TouchDragButton(tf.dev == InDev::kMouse ? 1 : tf.dev == InDev::kKeyboard ? 0 : 2, tf.id, tf.pressed, tf.fresh);
                        changed = true;
                        e = next;
                        continue;
                    }
                    if (Bridge::InputSeen(tf.move, int(tf.dev), tf.id, tf.fresh, rs.panelOpen)) {   // TKL: a key of the touch session
                        changed = true;
                        e = next;
                        continue;
                    }
                    if (pose && !tf.move && tf.dev == InDev::kKeyboard && tf.id == w.showKey) {   // (the real key can't let go of it)
                        changed = true;
                        e = next;
                        continue;
                    }
                    if (Route(tf, w, rs, mx, my, Push)) {
                        changed = true;
                    } else {
                        if (tail) tail->next = e;
                        else head = e;
                        tail = e;
                    }
                    e = next;
                }
                if (tail) tail->next = nullptr;
                if (mx != 0.0f || my != 0.0f) PushInput({ InKind::kMove, 0, false, mx, my });
            }
            if (!changed) return func(a_src, a_events);
            RE::InputEvent* list = head;
            func(a_src, &list);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    void InstallInputHook()
    {
        REL::Relocation<std::uintptr_t> fn{ REL::RelocationID(67315, 68617) };
        const std::uintptr_t            wantOff = REL::Module::IsVR() ? 0x81 : 0x7B;
        // SE and AE 1.6.1170 alike: "mov rcx, rsi", the dispatch call, "mov rcx, [rip+x]" (tools\ae_check.cpp)
        auto shapeAt = [](const std::uint8_t* p) {
            return p[-3] == 0x48 && p[-2] == 0x8B && p[-1] == 0xCE && p[0] == 0xE8 && p[5] == 0x48 && p[6] == 0x8B && p[7] == 0x0D;
        };
        const std::uintptr_t site = FindHookSite(fn.address(), wantOff, 0x80, shapeAt);
        if (!site) {
            SKSE::log::error("input hook: PollInputDevices+{:X} isn't the call it is in the game builds I know (byte {:02X}) - the camera would turn with the mouse, so posing stays off",
                wantOff, *reinterpret_cast<const std::uint8_t*>(fn.address() + wantOff));
            inputHookOn = false;
            return;
        }
        const std::uintptr_t off = site - fn.address();
        const auto*          p = reinterpret_cast<const std::uint8_t*>(site);
        if (off != wantOff) SKSE::log::info("input hook: the call sits at PollInputDevices+{:X} on this build (+{:X} on the builds measured)", off, wantOff);
        const std::uintptr_t before = site + 5 + *reinterpret_cast<const std::int32_t*>(p + 1);
        InputHook::func = SKSE::GetTrampoline().write_call<5>(site, InputHook::thunk);
        inputHookOn = true;
        SKSE::log::info("input hook: PollInputDevices+{:X} chained; the call went to {} before", off, ModuleAt(before));
    }

    // ---- Present: the overlay
    OverlayRenderer       renderer;
    std::atomic<bool>     renderOff{ false };
    std::atomic<bool>     drawFaulted{ false };
    IDXGISwapChain*       gameSwapChain = nullptr;
    OverlayFrame          drawCopy;   // the frame thread's Present only

    // (drawCopy is filled by the caller, outside the fault guard: no lock is ever held in here); true = drawn
    bool DrawOverlay(IDXGISwapChain* a_sc)
    {
        SwapDrawInfo   info;
        const SwapDraw r = DrawOnSwapChain(renderer, a_sc, drawCopy, info);
        if (info.width && info.height) g_screenW = info.width, g_screenH = info.height;
        if (!g_upscaled.load() && SmallerThanWindow(info.width, info.height)) {
            g_upscaled = true;
            SKSE::log::info("overlay: the back buffer drawn into is {}x{} in a {}x{} window - an upscaler's stand-in: the points go to the game's UI from now on",
                info.width, info.height, g_winW.load(), g_winH.load());
        }
        if (info.madeRenderer) {
            g_renderState = 1;
            SKSE::log::info("overlay: renderer ready (back buffer {}x{}, format {}, Present on thread {})", info.width, info.height, int(info.format), GetCurrentThreadId());
        }
        static bool toldBuffer = false, toldView = false;
        switch (r) {
        case SwapDraw::kNoBuffer:
            if (!toldBuffer) toldBuffer = true, SKSE::log::error("overlay: the swap chain gave no back buffer (error {:08X}) - points can't be drawn", std::uint32_t(info.hr));
            break;
        case SwapDraw::kNoRenderer:
            SKSE::log::error("overlay: the renderer couldn't be set up on this device - points won't show");
            renderOff = true;
            g_renderState = 2;
            break;
        case SwapDraw::kNoView:
            if (!toldView) toldView = true, SKSE::log::error("overlay: no render target view on the back buffer (format {}, error {:08X})", int(info.format), std::uint32_t(info.hr));
            break;
        default:
            break;
        }
        return r == SwapDraw::kDrawn;
    }

    // a fault in the overlay must not take the game down: it switches the overlay off instead
    bool DrawOverlaySafe(IDXGISwapChain* a_sc)
    {
        __try {
            return DrawOverlay(a_sc);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            renderOff = true;
            drawFaulted = true;
            g_renderState = 2;
            return false;
        }
    }

    struct PresentHook
    {
        using Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
        static inline Fn original = nullptr;
        static HRESULT STDMETHODCALLTYPE thunk(IDXGISwapChain* a_sc, UINT a_sync, UINT a_flags)
        {
            if (a_sc != gameSwapChain) return original(a_sc, a_sync, a_flags);
            // the device's immediate context is only ever touched on the thread that runs the game's frame (where the
            // game itself renders and presents). The start-up / loading screens present this swap chain from threads
            // of their own - nothing of ours is drawn there (and nothing is up to draw: a load hides the overlay)
            const DWORD tid = GetCurrentThreadId();
            const DWORD frameTid = g_frameThread.load(std::memory_order_relaxed);
            if (tid != frameTid) {
                ++g_presentsElsewhere;
                g_lastElsewhere = tid;
                if (frameTid) {
                    static bool once = false;
                    if (!once) once = true, SKSE::log::info("overlay: a Present from thread {} (the game's frame thread is {}: a loading screen) - nothing drawn there", tid, frameTid);
                }
                if (!g_screenW.load()) {
                    DXGI_SWAP_CHAIN_DESC d{};
                    if (SUCCEEDED(a_sc->GetDesc(&d))) g_screenW = d.BufferDesc.Width, g_screenH = d.BufferDesc.Height;
                }
                return original(a_sc, a_sync, a_flags);
            }
            ++g_presentsHere;
            static bool told = false;
            if (!told) told = true, SKSE::log::info("overlay: the game's frames are presented on its frame thread ({}) - the points are drawn there", tid);
            if (!(a_flags & DXGI_PRESENT_TEST) && !renderOff.load() && g_drawAny.load()) {
                {
                    std::scoped_lock l(g_drawLock);
                    drawCopy.items.assign(g_drawFrame.items.begin(), g_drawFrame.items.end());
                    drawCopy.fade = g_drawFrame.fade;
                }
                if (DrawOverlaySafe(a_sc)) ++g_framesDrawn;
                if (drawFaulted.load()) {
                    static bool once = false;
                    if (!once) once = true, SKSE::log::error("overlay: a fault while drawing - points switched off for this session");
                }
            } else if (!g_screenW.load()) {
                DXGI_SWAP_CHAIN_DESC d{};
                if (SUCCEEDED(a_sc->GetDesc(&d))) g_screenW = d.BufferDesc.Width, g_screenH = d.BufferDesc.Height;
            }
            return original(a_sc, a_sync, a_flags);
        }
        static void Install()
        {
            auto* rd = RE::BSGraphics::Renderer::GetRendererDataSingleton();
            auto* sc = rd ? reinterpret_cast<IDXGISwapChain*>(rd->renderWindows[0].swapChain) : nullptr;
            if (!sc) {
                SKSE::log::error("overlay: no swap chain - points won't show");
                return;
            }
            gameSwapChain = sc;
            void** vt = *reinterpret_cast<void***>(sc);
            DWORD  old{};
            if (!VirtualProtect(&vt[8], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
                SKSE::log::error("overlay: the swap chain's table can't be written - points won't show");
                return;
            }
            original = reinterpret_cast<Fn>(vt[8]);
            vt[8] = reinterpret_cast<void*>(&thunk);
            VirtualProtect(&vt[8], sizeof(void*), old, &old);
            SKSE::log::info("overlay: Present hooked (it went to {} before)", ModuleAt(reinterpret_cast<std::uintptr_t>(original)));
            // an upscaler's stand-in swap chain (DLSS / FSR / frame generation): its back buffer is smaller than
            // the window (the game renders at the lower resolution), or its table lives in the upscaler. The picture
            // that reaches the screen is built from it elsewhere - points drawn over it in Present never show
            DXGI_SWAP_CHAIN_DESC d{};
            RECT                 rc{};
            const bool           haveDesc = SUCCEEDED(sc->GetDesc(&d));
            HWND                 hwnd = haveDesc ? d.OutputWindow : nullptr;
            if (!hwnd)
                if (auto* rd2 = RE::BSGraphics::Renderer::GetRendererDataSingleton()) hwnd = reinterpret_cast<HWND>(rd2->renderWindows[0].hWnd);
            const bool haveRect = hwnd && GetClientRect(hwnd, &rc);
            g_winW = haveRect ? UINT(rc.right - rc.left) : 0, g_winH = haveRect ? UINT(rc.bottom - rc.top) : 0;
            // the size of the buffer itself (the description can be a wrapper's)
            UINT             bufW = 0, bufH = 0;
            ID3D11Texture2D* back = nullptr;
            if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back))) && back) {
                D3D11_TEXTURE2D_DESC td{};
                back->GetDesc(&td);
                bufW = td.Width, bufH = td.Height;
                back->Release();
            }
            const std::string owner = ModuleOf(reinterpret_cast<std::uintptr_t>(vt));
            std::string       low = owner;
            for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            const bool smaller = SmallerThanWindow(bufW, bufH) || (haveDesc && SmallerThanWindow(d.BufferDesc.Width, d.BufferDesc.Height));
            const bool upscalerTable = low.find("upscal") != std::string::npos;
            g_upscaled = smaller || upscalerTable;
            // ENB (its d3d11.dll exports ENBGetSDKVersion) builds the picture on the screen in its own Present:
            // what is drawn before it doesn't reliably reach the screen; the game's UI does
            HMODULE    enb = GetModuleHandleA("d3d11.dll");
            HMODULE    tableMod = nullptr;
            const bool haveTableMod = GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(vt), &tableMod) && tableMod;
            g_enbPresent = (enb && GetProcAddress(enb, "ENBGetSDKVersion")) || (haveTableMod && GetProcAddress(tableMod, "ENBGetSDKVersion"));
            SKSE::log::info("overlay: the game's swap chain is {}x{} (its back buffer {}x{}) in a {}x{} window, its table in {}{}{}", d.BufferDesc.Width, d.BufferDesc.Height,
                bufW, bufH, g_winW.load(), g_winH.load(), owner, g_upscaled.load() ? " - an upscaler's stand-in" : "", g_enbPresent.load() ? " - ENB presents the frames" : "");
        }
    };

    // the player's first update once the world runs (after the data load, a load or a new game): the frame hook goes
    // in there (main thread, outside the hooked call)
    std::atomic<bool> frameHookWanted{ false };
    struct PlayerUpdateHook
    {
        static void thunk(RE::PlayerCharacter* a_this, float a_delta)
        {
            if (frameHookWanted.load() && frameHookWanted.exchange(false)) InstallFrameHook();
            func(a_this, a_delta);
        }
        static inline REL::Relocation<decltype(thunk)> func;
        static void Install()
        {
            REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
            func = vtbl.write_vfunc(REL::Module::IsVR() ? 0xAF : 0xAD, thunk);
        }
    };

    // the freeze (Freeze.h). Each actor's animation update fills in its time step, then asks the actor itself to
    // adjust it - ModifyAnimationUpdateData, table slot 0x79, called through the actor's table (tools\vcall_scan.cpp:
    // 2 call sites on SE 1.5.97, 3 on AE 1.6.1170, every one builds the data, calls the slot, then updates the graphs).
    // Whoever is frozen gets a step of 0 after the game's own adjustment. A step of 0 is safe: the engine gives a graph a
    // step of 0 itself (its distance LOD clamps to 0 and still updates), and foot IK only multiplies its gains by it -
    // nothing divides by it (read in the SE 1.5.97 code). Characters and the player have their own function in that slot
    // (the player's calls the characters' first): both are hooked, the player's own points included.
    template <int K>
    struct FreezeHook
    {
        static void thunk(RE::Actor* a_this, RE::BSAnimationUpdateData& a_data)
        {
            func(a_this, a_data);
            if (g_frozen.Any() && a_this && g_frozen.Has(a_this->GetFormID())) a_data.deltaTime = 0.0f;
        }
        static inline REL::Relocation<decltype(thunk)> func;
        static void Install(REL::VariantID a_vtable)
        {
            REL::Relocation<std::uintptr_t> vtbl{ a_vtable };
            func = vtbl.write_vfunc(0x79, thunk);
        }
    };

    // our points menu and the game's menus (left open after a scene, our menu took the Tab menu's input: Tab
    // froze the game). A game menu opening while ours is up outside a scene closes ours at once (the scene's
    // end closes it too - CloseUiMenu); ours opening / closing, and any menu opening over it, is logged with the menus on
    // the game's stack, the player's control switches and what of ours is on
    struct MenuWatch : RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (!a_e || faulted) return RE::BSEventNotifyControl::kContinue;
            auto* u = RE::UI::GetSingleton();
            if (!u) return RE::BSEventNotifyControl::kContinue;
            const bool mine = a_e->menuName == kUiMenu, mineOpen = u->IsMenuOpen(kUiMenu);
            if (!mine && (!mineOpen || !a_e->opening)) return RE::BSEventNotifyControl::kContinue;
            if (!mine && !g_inScene.load()) {
                static const RE::BSFixedString cursor{ "Cursor Menu" }, hud{ "HUD Menu" };
                if (a_e->menuName != cursor && a_e->menuName != hud) CloseUiMenu("a game menu opened outside a scene");
            }
            std::string stack;
            for (auto& m : u->menuStack) {
                std::string n = "?";
                for (auto& [key, entry] : u->menuMap)
                    if (entry.menu.get() == m.get()) {
                        n = key.c_str();
                        break;
                    }
                stack += (stack.empty() ? "" : ", ") + n;
            }
            std::uint32_t enabled = 0, stored = 0;
            if (auto* cm = RE::ControlMap::GetSingleton()) cm->GetControlsState(enabled, stored);
            int  held = 0;
            bool showHeld = false, panelHeld = false;
            {
                std::scoped_lock l(InputHook::lock);
                for (bool o : InputHook::rs.owned) held += o;
                showHeld = InputHook::rs.showHeld, panelHeld = InputHook::rs.panelOpen;
            }
            SKSE::log::info("menu: {} {} - paused {} ({}), stack [{}]; player controls {:#x} (stored {:#x}); ours: points menu {}, in a scene {}, blocked {}, frozen {}, "
                            "show key {} / {}, keys held {}, panel {} / {}",
                a_e->menuName.c_str(), a_e->opening ? "opens" : "closes", u->GameIsPaused(), u->numPausesGame, stack, enabled, stored, u->IsMenuOpen(kUiMenu),
                g_inScene.load(), g_blocked.load(), g_frozen.Count(), showDown, showHeld, held, panel.Open(), panelHeld);
            return RE::BSEventNotifyControl::kContinue;
        }
        static MenuWatch* Get()
        {
            static MenuWatch w;
            return &w;
        }
    };

    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        Bridge::TouchMessage(a_msg->type);   // TKL: SKSE keeps one listener per plugin - the touch session's messages come through here
        switch (a_msg->type) {
        case SKSE::MessagingInterface::kPostPostLoad:
            // TKL: no OStim connection in this build (OStimStub.h)
            break;
        case SKSE::MessagingInterface::kInputLoaded:
            InstallInputHook();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            BoneNames();
            ConnectSexLab();
            PresentHook::Install();
            if (auto* u = RE::UI::GetSingleton()) {
                u->Register(kUiMenu, PointsMenu::Creator);   // opened when the points first go to the UI
                u->AddEventSink<RE::MenuOpenCloseEvent>(MenuWatch::Get());   // MenuWatch, above
            }
            // also armed here: a world entered without a load or a new game (coc from the main menu) sends neither
            // message. Still after every data-load hook (PPA's): the player only updates once the world runs
            frameHookWanted = true;
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            frameHookWanted = true;
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            g_frozen.Clear();   // (also after a fault)
            showDown = false;
            g_inScene = false;
            g_dropOwnership = true;
            g_panelReady = false, g_panelDrop = true;   // the panel closes on a load
            // SexLab P+'s scenes of the game before (answers still out are dropped) - not after a fault: its lock may be
            // the one the fault left held (nothing reads them then anyway)
            if (!faulted && g_slOn.load()) {
                std::scoped_lock s(g_slLock);
                g_slPlus.clear();
                g_slAnswers.clear();
            }
            if (!faulted) {
                // the interaction lets go of every rig FIRST (it must never touch a freed one), then the rigs go
                ui.SetActors({}, GetAnatomy());
                PanelHide("a load");   // the panel too
                HideNow();
                std::scoped_lock l(g_sceneLock);
                g_sceneEvents.clear();
                tracked.clear();   // the world goes away: nothing of ours is touched
            } else {
                g_drawAny = false;   // after a fault nothing of ours is touched at all (a few node references stay held)
            }
            break;
        default:
            break;
        }
    }

    void InitLog()
    {
        auto path = SKSE::log::log_directory();
        if (!path) return;
        *path /= SP_NAME ".log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
        auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] %v");
    }
}

// TKL: the poser's side of the bridge (src\Bridge.h) - a touch session is a scene of its own kind
void Bridge::PoserScene(bool a_start, RE::FormID a_player, RE::FormID a_partner)
{
    if (SPGame::g_faulted.load()) return;
    SPGame::SceneEvent e;
    e.kind = a_start ? 0 : 1;
    e.thread = 9000;
    e.actors = { a_player, a_partner };
    e.stage = "touch";
    e.framework = SP::Framework::kTouch;
    std::scoped_lock l(SPGame::g_sceneLock);
    SPGame::g_sceneEvents.push_back(std::move(e));
}
// TKL: her skin as it is drawn this frame, for the touch session (after the poser's frame, on the main thread).
// SkinUnder - the first skin on the way from the camera through a point of the screen (0 .. 1), looked for around a seed;
// SkinOutermost - the outermost skin along a line from a point. Both give the spot and the skin's outward normal there.
namespace SPGame
{
    bool TouchSkinCpp(std::uint32_t a_actor, int a_kind, float a_x, float a_y, const float a_seed[3], const float a_dir[3], float a_reach, float a_point[3], float a_normal[3])
    {
        if (!HandsOn() || g_faulted.load()) return false;
        Tracked* t = TrackedById(a_actor);
        auto*    c = t ? t->surface.get() : nullptr;
        if (!t || !c || !c->ready || c->layers.empty()) return false;
        const V3 seed{ a_seed[0], a_seed[1], a_seed[2] };
        V3       dir{ a_dir[0], a_dir[1], a_dir[2] };
        SF::Sphere sphere;
        sphere.r = a_reach;
        SF::SkinHit hit;
        if (a_kind == 0) {
            const Projector pj = MakeProjector();
            if (!SP::Assist::RayThrough(pj, V2{ a_x * pj.width, a_y * pj.height }, seed, dir)) return false;
            // (the ray's point nearest the seed: the skin is looked for around it)
            const V3 closest = pj.camPos + dir * Dot(seed - pj.camPos, dir);
            sphere.c = closest;
            if (!PrepareCpp(*t, std::span<const SF::Sphere>(&sphere, 1), true)) return false;
            // along the ray from in front of her: steps as long as the skin is far (its distance is signed)
            V3 p = closest - dir * a_reach;
            for (int i = 0; i < 48; ++i) {
                const SF::SkinHit h = SF::NearestOf(c->layers, p, 6.0f);
                if (h.ok && h.dist <= 0.25f) {
                    hit = h;
                    break;
                }
                p = p + dir * (h.ok ? (std::max)(h.dist * 0.8f, 0.25f) : 3.0f);
                if (Dot(p - closest, dir) > a_reach) break;
            }
        } else if (a_kind == 2) {   // the skin nearest a point
            sphere.c = seed, sphere.r = a_reach + 4.0f;
            if (!PrepareCpp(*t, std::span<const SF::Sphere>(&sphere, 1), true)) return false;
            hit = SF::NearestOf(c->layers, seed, a_reach);
        } else {
            dir = Norm(dir);
            sphere.c = seed + dir * (a_reach * 0.5f), sphere.r = a_reach * 0.5f + 4.0f;
            if (!PrepareCpp(*t, std::span<const SF::Sphere>(&sphere, 1), true)) return false;
            hit = SF::OutermostAlong(c->layers, seed, dir, 0.0f, a_reach);
        }
        if (!hit.ok) return false;
        a_point[0] = hit.point.x, a_point[1] = hit.point.y, a_point[2] = hit.point.z;
        a_normal[0] = hit.normal.x, a_normal[1] = hit.normal.y, a_normal[2] = hit.normal.z;
        return true;
    }
    int TouchSkinTry(std::uint32_t a_actor, int a_kind, float a_x, float a_y, const float a_seed[3], const float a_dir[3], float a_reach, float a_point[3], float a_normal[3])
    {
        try {
            return TouchSkinCpp(a_actor, a_kind, a_x, a_y, a_seed, a_dir, a_reach, a_point, a_normal) ? 1 : 0;
        } catch (...) {
            return 0;
        }
    }
    int TouchSkinSafe(std::uint32_t a_actor, int a_kind, float a_x, float a_y, const float a_seed[3], const float a_dir[3], float a_reach, float a_point[3], float a_normal[3])
    {
        __try {
            return TouchSkinTry(a_actor, a_kind, a_x, a_y, a_seed, a_dir, a_reach, a_point, a_normal);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return -1;
        }
    }
}
// TKL: how far the nearest of some points is outside her skin (- = inside); her skin read again at the next frame
namespace SPGame
{
    bool TouchClearCpp(std::uint32_t a_actor, const float* a_points, int a_count, float& a_least, float* a_each = nullptr)
    {
        if (!HandsOn() || g_faulted.load() || a_count <= 0) return false;
        Tracked* t = TrackedById(a_actor);
        auto*    c = t ? t->surface.get() : nullptr;
        if (!t || !c || !c->ready || c->layers.empty()) return false;
        V3 mid{};
        for (int i = 0; i < a_count; ++i) mid = mid + V3{ a_points[i * 3], a_points[i * 3 + 1], a_points[i * 3 + 2] };
        mid = mid * (1.0f / float(a_count));
        SF::Sphere sphere;
        sphere.c = mid, sphere.r = 16.0f;
        if (!PrepareCpp(*t, std::span<const SF::Sphere>(&sphere, 1), true)) return false;
        bool any = false;
        a_least = 1e9f;
        for (int i = 0; i < a_count; ++i) {
            const SF::SkinHit h = SF::NearestOf(c->layers, V3{ a_points[i * 3], a_points[i * 3 + 1], a_points[i * 3 + 2] }, 8.0f);
            if (a_each) a_each[i] = h.ok ? h.dist : 1e9f;
            if (!h.ok) continue;
            any = true;
            a_least = (std::min)(a_least, h.dist);
        }
        return any;
    }
    int TouchClearTry(std::uint32_t a_actor, const float* a_points, int a_count, float& a_least, float* a_each)
    {
        try {
            return TouchClearCpp(a_actor, a_points, a_count, a_least, a_each) ? 1 : 0;
        } catch (...) {
            return 0;
        }
    }
    int TouchClearSafe(std::uint32_t a_actor, const float* a_points, int a_count, float& a_least, float* a_each = nullptr)
    {
        __try {
            return TouchClearTry(a_actor, a_points, a_count, a_least, a_each);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return -1;
        }
    }
}
bool Bridge::SkinClear(std::uint32_t a_actor, const float* a_points, int a_count, float& a_least)
{
    static bool off = false;
    if (off) return false;
    const int r = SPGame::TouchClearSafe(a_actor, a_points, a_count, a_least);
    if (r < 0) off = true, SKSE::log::error("touch: measuring the hand against her skin faulted - not done again in this session of the game");
    return r == 1;
}
bool Bridge::SkinDepths(std::uint32_t a_actor, const float* a_points, int a_count, float* a_each)
{
    static bool off = false;
    if (off) return false;
    float     least = 0.0f;
    const int r = SPGame::TouchClearSafe(a_actor, a_points, a_count, least, a_each);
    if (r < 0) off = true, SKSE::log::error("touch: measuring the hand against her skin faulted - not done again in this session of the game");
    return r == 1;
}
void Bridge::SkinStale(std::uint32_t a_actor)
{
    if (SPGame::g_faulted.load()) return;
    if (auto* t = SPGame::TrackedById(a_actor); t && t->surface) t->surface->look = 0.0f;   // (her shapes are looked at again at once)
}

bool Bridge::SkinUnder(std::uint32_t a_actor, float a_x, float a_y, const float a_seed[3], float a_reach, float a_point[3], float a_normal[3])
{
    static bool   off = false;
    const float   none[3] = { 0.0f, 0.0f, 0.0f };
    if (off) return false;
    const int r = SPGame::TouchSkinSafe(a_actor, 0, a_x, a_y, a_seed, none, a_reach, a_point, a_normal);
    if (r < 0) off = true, SKSE::log::error("touch: reading her skin faulted - the hand goes by her bones for the rest of this session of the game");
    return r == 1;
}
bool Bridge::SkinNearest(std::uint32_t a_actor, const float a_at[3], float a_reach, float a_point[3], float a_normal[3])
{
    static bool off = false;
    const float none[3] = { 0.0f, 0.0f, 1.0f };
    if (off) return false;
    const int r = SPGame::TouchSkinSafe(a_actor, 2, 0.0f, 0.0f, a_at, none, a_reach, a_point, a_normal);
    if (r < 0) off = true, SKSE::log::error("touch: reading her skin faulted - the hand stays where it is pressed for the rest of this session of the game");
    return r == 1;
}
bool Bridge::SkinOutermost(std::uint32_t a_actor, const float a_from[3], const float a_dir[3], float a_reach, float a_point[3], float a_normal[3])
{
    static bool off = false;
    if (off) return false;
    const int r = SPGame::TouchSkinSafe(a_actor, 1, 0.0f, 0.0f, a_from, a_dir, a_reach, a_point, a_normal);
    if (r < 0) off = true, SKSE::log::error("touch: reading her skin faulted - the hot spots go by her bones for the rest of this session of the game");
    return r == 1;
}

bool Bridge::PoserReady()
{
    return SPGame::frameHookOn && !SPGame::g_faulted.load();
}
void Bridge::PoserFrameHookWanted()
{
    SPGame::frameHookWanted = true;
}

bool Bridge::PoserLoad(const SKSE::LoadInterface* a_skse)
{
    // TKL: SKSE::Init is src\main.cpp's
    SPGame::g_loadThread = GetCurrentThreadId();   // plugins load on the game's main thread
    SPGame::InitLog();   // after Init: NG's SKSE::Init installs its own logger
    SKSE::log::info(SP_TITLE " {}", SPGame::kVersion);   // no build date / time (the same source builds the same text)
    // its hooks sit at offsets inside the game's functions: measured for SE 1.5.97 and AE 1.6.1170 (tools\ae_check.cpp
    // on both executables) - on any other game version nothing is hooked at all
    // TKL: AE 1.6.1130 is accepted too: its two call sites are looked for (FindHookSite) and only used when the bytes around them match
    if (const auto ver = a_skse->RuntimeVersion();
        ver != SKSE::RUNTIME_SSE_1_5_97 && ver != SKSE::RUNTIME_SSE_1_6_1130 && ver != SKSE::RUNTIME_SSE_1_6_1170) {
        SKSE::log::error("this is Skyrim {} - " SP_TITLE " is made for Skyrim Special Edition 1.5.97 and Anniversary Edition 1.6.1130 / 1.6.1170 and stays off (nothing hooked)",
            ver.string("."));
        return true;   // loaded, but nothing of ours is ever called
    }
    try {
        const auto& an = SP::GetAnatomy();
        for (auto& n : an.notes) SKSE::log::info("anatomy: {}", n);
        SKSE::log::info("anatomy: {} movements, {} points, built from the XPMSE bind pose", SP::kDofCount, SP::kHandleCount);
    } catch (const std::exception& e) {
        SKSE::log::error("anatomy couldn't be built: {} - posing off", e.what());
        return true;
    }
    SKSE::AllocTrampoline(64);    // 2 calls (14 bytes each)  TKL: the only allocation of the plugin
    SPGame::LoadConfig();
    SPGame::g_profile = SPGame::cfg.startProfile;   // the profile in use at start (the profile key changes it)
    SPGame::PlayerUpdateHook::Install();
    SPGame::FreezeHook<0>::Install(RE::VTABLE_Character[0]);        // the freeze key's hold
    SPGame::FreezeHook<1>::Install(RE::VTABLE_PlayerCharacter[0]);
    SKSE::log::info("freeze: the animation step of characters and the player is hooked");
    SKSE::GetMessagingInterface()->RegisterListener(SPGame::OnMessage);
    return true;
}
