// The touch session.
//
// In a dialogue the start button (the middle mouse button) closes the talk and starts a session with who you talked to:
// a Prisma UI panel (PrismaUI\views\SLADTouch\index.html) with her arousal and displeasure, hot spots on her body, her
// clothes, tools, poses and an end button. The page reports what the mouse does on a hot spot; this file turns it into
// the two gauges, moves her breasts through the poser (Bridge.h) and her labia / anus bones directly, strips and
// dresses her, and tells the scripts (SLAD_Touch.psc) once a second - they keep OSL Aroused and Blush When Aroused in
// step, hold her in place and look up Soul Gem Oven.
//
// Everything that touches the game runs in Frame() - the poser's frame hook calls it once a frame on the main thread.
// The page's messages and the input hook only queue.
#include "PCH.h"

#include "Bridge.h"
#include "Sound.h"

#include <unordered_set>
#include "Touch.h"

#include "Json.h"
#include "PrismaUI_API.h"

namespace Touch
{
    namespace
    {
        namespace logger = SKSE::log;
        using json = nlohmann::json;

        // ------------------------------------------------------------------------------------------------ settings
        struct Settings
        {
            bool        enabled = true;
            int         targets = 1;        // 0 women only, 1 the other sex only, 2 anyone
            int         startButton = 2;    // mouse button (2 = middle)
            float       arousalGain = 1.0f;
            float       displeasureGain = 1.0f;
            bool        displeasure = true;
            bool        redress = true;
            bool        squirt = true;
            bool        squirtFx = true;    // TKL: Squirt FX (Nexus 200979, 1.1.0+): her squirt as its mod event 'SquirtFX_Squirt'
            bool        milk = true;
            bool        bones = true;
            float       lookSpeed = 1.0f;
            bool        gaze = true;        // TKL gaze: she looks toward the camera (eyes, the neck a little)
            float       gazeNeck = 6.0f, gazeShare = 0.3f, gazeEyeH = 0.4f, gazeEyeV = 0.4f, gazeSignH = 1.0f, gazeSignV = -1.0f;
            float       maxDistance = 350.0f;
            float       handLift = 1.2f;    // the hand bone this far off her skin (game units)
            float       handPalm = 3.5f;    // the palm's middle this far along the hand from its bone
            float       dildoScale = 1.7f;  // the dildo's size (1 = 10 units long)
            bool        camLight = true;    // a light at the camera while touching
            float       camLightStrength = 0.65f, camLightRadius = 420.0f;
            float       spreadFollow = 5.0f;   // her labia under the parting hand: so many times the travel of the hands
            bool        sounds = true;      // PPA's / SexLab's sound effects
            bool        voice = true;       // her voice and breathing (IVDT / SexLab)
            float       sfxVolume = 0.8f, voiceVolume = 1.0f;
            bool        sceneExpr = true;   // SexLab Scene Expression: her expressions, heart eyes, fluids, climax twitch
            bool        cumFx = true;       // his climax as SexLab's: cum layers, Fill Her Up, Soul Gem Oven
            float       handRange = 3.5f;   // the hand walks this far from where it was pressed, at most
            bool        debug = false;      // a read-out on the page and in the log, the hot spots drawn
            bool        reach = true;       // the player's hand goes to the spot (the poser's assistant)
            bool        startPose = true;   // she stands with her hands behind her back
            bool        autoFace = true;    // the view turns to her at the start
            bool        hideHud = true;
            bool        camera = true;      // the bust camera (the game's free camera, held on her)
            bool        hidePlayer = true;  // the player's own body isn't drawn during a session
            bool        showHands = true;   // ... but his hands are
            bool        stepClose = true;   // he steps up to her (so a hand reaches)
            bool        morphs = true;      // nipples / breasts stretch through body morphs
            bool        memory = true;
            std::string milkEvent = "SGO4.ActorSpawnMilk";
        } cfg;

        constexpr const char* kIniDefault = "Data\\MCM\\Config\\SLADTouch\\settings.ini";
        constexpr const char* kIniUser = "Data\\MCM\\Settings\\SLADTouch.ini";

        std::string IniText(const char* a_key, const char* a_def)
        {
            char buf[256]{};
            GetPrivateProfileStringA("Touch", a_key, a_def, buf, sizeof(buf), kIniDefault);
            const std::string base = buf;
            GetPrivateProfileStringA("Touch", a_key, base.c_str(), buf, sizeof(buf), kIniUser);
            return buf;
        }
        float IniFloat(const char* a_key, float a_def)
        {
            const auto t = IniText(a_key, "");
            if (t.empty()) return a_def;
            char*       end = nullptr;
            const float v = std::strtof(t.c_str(), &end);
            return end != t.c_str() && std::isfinite(v) ? v : a_def;
        }
        void LoadSettings()
        {
            Settings s;
            s.enabled = IniFloat("bTouchEnabled", 1.0f) != 0.0f;
            s.targets = std::clamp(int(IniFloat("iTargets", 1.0f)), 0, 2);
            s.startButton = std::clamp(int(IniFloat("iStartButton", 2.0f)), 0, 7);
            s.arousalGain = std::clamp(IniFloat("fArousalGain", 1.0f), 0.1f, 10.0f);
            s.displeasureGain = std::clamp(IniFloat("fDispleasureGain", 1.0f), 0.0f, 10.0f);
            s.displeasure = IniFloat("bDispleasure", 1.0f) != 0.0f;
            s.redress = IniFloat("bRedressOnEnd", 1.0f) != 0.0f;
            s.squirt = IniFloat("bSquirt", 1.0f) != 0.0f;
            s.squirtFx = IniFloat("bSquirtFX", 1.0f) != 0.0f;
            s.milk = IniFloat("bMilk", 1.0f) != 0.0f;
            s.bones = IniFloat("bBoneReactions", 1.0f) != 0.0f;
            s.lookSpeed = std::clamp(IniFloat("fLookSpeed", 1.0f), 0.1f, 5.0f);
            s.gaze = IniFloat("bGaze", 1.0f) != 0.0f;
            s.gazeNeck = std::clamp(IniFloat("fGazeNeck", 6.0f), 0.0f, 30.0f);
            s.gazeShare = std::clamp(IniFloat("fGazeShare", 0.3f), 0.0f, 1.0f);
            s.gazeEyeH = std::clamp(IniFloat("fGazeEyeH", 0.4f), 0.0f, 1.5f);
            s.gazeEyeV = std::clamp(IniFloat("fGazeEyeV", 0.4f), 0.0f, 1.5f);
            s.gazeSignH = IniFloat("fGazeEyeSignH", 1.0f) < 0.0f ? -1.0f : 1.0f;
            s.gazeSignV = IniFloat("fGazeEyeSignV", -1.0f) < 0.0f ? -1.0f : 1.0f;
            s.maxDistance = std::clamp(IniFloat("fEndDistance", 350.0f), 100.0f, 2000.0f);
            s.reach = IniFloat("bHandReach", 1.0f) != 0.0f;
            s.startPose = IniFloat("bStartPose", 1.0f) != 0.0f;
            s.autoFace = IniFloat("bAutoFace", 1.0f) != 0.0f;
            s.hideHud = IniFloat("bHideHud", 1.0f) != 0.0f;
            s.memory = IniFloat("bMemory", 1.0f) != 0.0f;
            s.camera = IniFloat("bBustCamera", 1.0f) != 0.0f;
            s.hidePlayer = IniFloat("bHidePlayer", 1.0f) != 0.0f;
            s.showHands = IniFloat("bShowHands", 1.0f) != 0.0f;
            s.stepClose = IniFloat("bStepClose", 1.0f) != 0.0f;
            s.morphs = IniFloat("bMeshMorphs", 1.0f) != 0.0f;
            s.handLift = std::clamp(IniFloat("fHandLift", 1.2f), -5.0f, 20.0f);
            s.handPalm = std::clamp(IniFloat("fHandPalm", 3.5f), 0.0f, 10.0f);
            s.handRange = std::clamp(IniFloat("fHandRange", 3.5f), 0.5f, 30.0f);
            s.dildoScale = std::clamp(IniFloat("fDildoScale", 1.7f), 0.3f, 6.0f);
            s.camLight = IniFloat("bCamLight", 1.0f) != 0.0f;
            s.camLightStrength = std::clamp(IniFloat("fCamLight", 0.65f), 0.05f, 3.0f);
            s.spreadFollow = std::clamp(IniFloat("fSpreadFollow", 5.0f), 0.5f, 15.0f);
            s.camLightRadius = std::clamp(IniFloat("fCamLightRadius", 420.0f), 50.0f, 2000.0f);
            s.sounds = IniFloat("bSounds", 1.0f) != 0.0f;
            s.voice = IniFloat("bVoice", 1.0f) != 0.0f;
            s.sfxVolume = std::clamp(IniFloat("fSfxVolume", 0.8f), 0.0f, 2.0f);
            s.voiceVolume = std::clamp(IniFloat("fVoiceVolume", 1.0f), 0.0f, 2.0f);
            s.sceneExpr = IniFloat("bSceneExpression", 1.0f) != 0.0f;
            s.cumFx = IniFloat("bCumEffects", 1.0f) != 0.0f;
            s.debug = IniFloat("bTouchDebug", 0.0f) != 0.0f;
            s.reach = false, s.stepClose = false;   // (the hand is set down on her now - PlaceHand; nothing reaches, nobody steps up)
            if (const auto e = IniText("sMilkEvent", "SGO4.ActorSpawnMilk"); !e.empty()) s.milkEvent = e;
            cfg = s;
        }

        // ------------------------------------------------------------------------------------------------ zones
        struct Anchor
        {
            const char*  bone;
            RE::NiPoint3 off;   // in her own space: x her right, y her front, z up
        };
        enum Facing : int
        {
            kAny,
            kFront,
            kBack
        };
        enum Cover : int
        {
            kNone,
            kChest,   // body armour, a bra
            kHips     // body armour, underwear
        };
        struct ZoneDef
        {
            const char*         id;
            int                 level;    // how intimate (her tolerance must reach it)
            float               gain;     // arousal a second at full intensity
            float               radius;   // game units
            Facing              facing;
            Cover               cover;
            int                 breast;   // -1, 0 left, 1 right: her breast under the hand
            bool                opening;  // something can go in
            std::vector<Anchor> anchors;  // the first bone she has
            int                 face = 0; // 0 not her face, 1 lips, 2 chin, 3 / 4 her left / right cheek, 5 the top of her head
            int                 snap = 0; // onto her skin: 0 no, 1 its outermost point in front of the bone (a breast's tip), 2 behind it,
                                          //   3 as 1 but drawn back toward the bone (the breast around its tip),
                                          //   4 her skin on the way from the bone toward the anchor's offset (a place on her face)
            float               walk = 0.0f;   // how far from its middle the hand may walk her skin (game units; 0: 1.3 x its radius)
            bool                penisOnly = false;   // a hot spot of the penis tool alone (her hand, her armpit)
        };
        const std::vector<ZoneDef>& Zones()
        {
            static const std::vector<ZoneDef> z = {
                { "head", 0, 0.5f, 5.5f, kAny, kNone, -1, false, { { "NPC Head [Head]", { 0.0f, 1.0f, 8.0f } } }, 5, 0, 12.0f },
                { "lips", 4, 3.0f, 1.4f, kFront, kNone, -1, false, { { "NPC Head [Head]", { 0.0f, 8.3f, -1.6f } } }, 1, 4 },
                { "chin", 2, 0.8f, 1.6f, kFront, kNone, -1, false, { { "NPC Head [Head]", { 0.0f, 7.6f, -4.4f } } }, 2, 4, 1.0f },
                { "cheekL", 1, 0.8f, 1.7f, kFront, kNone, -1, false, { { "NPC Head [Head]", { -3.6f, 6.6f, 0.3f } } }, 3, 4, 1.5f },
                { "cheekR", 1, 0.8f, 1.7f, kFront, kNone, -1, false, { { "NPC Head [Head]", { 3.6f, 6.6f, 0.3f } } }, 4, 4, 1.5f },
                { "breastL", 2, 2.5f, 5.0f, kFront, kChest, 0, false, { { "L Breast02", { 0.0f, 1.5f, 0.0f } }, { "NPC L Breast", { 0.0f, 4.0f, 0.0f } } }, 0, 3 },
                { "breastR", 2, 2.5f, 5.0f, kFront, kChest, 1, false, { { "R Breast02", { 0.0f, 1.5f, 0.0f } }, { "NPC R Breast", { 0.0f, 4.0f, 0.0f } } }, 0, 3 },
                { "nippleL", 3, 3.5f, 1.8f, kFront, kChest, 0, false, { { "L Breast03", { 0.0f, 2.2f, 0.0f } }, { "NPC L Breast", { 0.0f, 7.5f, 0.0f } } }, 0, 1, 2.0f },
                { "nippleR", 3, 3.5f, 1.8f, kFront, kChest, 1, false, { { "R Breast03", { 0.0f, 2.2f, 0.0f } }, { "NPC R Breast", { 0.0f, 7.5f, 0.0f } } }, 0, 1, 2.0f },
                { "cleavage", 2, 2.4f, 3.0f, kFront, kChest, -1, false, { { "NPC Spine2 [Spn2]", { 0.0f, 8.0f, -5.0f } } }, 0, 0, 0.0f, true },
                { "belly", 1, 1.2f, 6.0f, kFront, kChest, -1, false, { { "NPC Belly", { 0.0f, 4.0f, 0.0f } }, { "NPC Spine1 [Spn1]", { 0.0f, 8.0f, 0.0f } } }, 0, 1 },
                { "buttL", 2, 2.2f, 6.0f, kBack, kHips, -1, false, { { "NPC L Butt", { 0.0f, -3.0f, 0.0f } }, { "NPC Pelvis [Pelv]", { -6.0f, -7.0f, -2.0f } } }, 0, 2 },
                { "buttR", 2, 2.2f, 6.0f, kBack, kHips, -1, false, { { "NPC R Butt", { 0.0f, -3.0f, 0.0f } }, { "NPC Pelvis [Pelv]", { 6.0f, -7.0f, -2.0f } } }, 0, 2 },
                { "thighL", 1, 1.5f, 5.5f, kAny, kNone, -1, false, { { "NPC L Thigh [LThg]", { 0.0f, 2.0f, -17.0f } } } },
                { "thighR", 1, 1.5f, 5.5f, kAny, kNone, -1, false, { { "NPC R Thigh [RThg]", { 0.0f, 2.0f, -17.0f } } } },
                { "handL", 1, 0.8f, 3.2f, kAny, kNone, -1, false, { { "NPC L Hand [LHnd]", { 0.0f, 0.0f, -2.0f } } }, 0, 0, 0.0f, true },
                { "handR", 1, 0.8f, 3.2f, kAny, kNone, -1, false, { { "NPC R Hand [RHnd]", { 0.0f, 0.0f, -2.0f } } }, 0, 0, 0.0f, true },
                { "armpitL", 2, 0.8f, 3.2f, kAny, kNone, -1, false, { { "NPC L UpperArm [LUar]", { 2.5f, 0.0f, -3.5f } } }, 0, 0, 0.0f, true },
                { "armpitR", 2, 0.8f, 3.2f, kAny, kNone, -1, false, { { "NPC R UpperArm [RUar]", { -2.5f, 0.0f, -3.5f } } }, 0, 0, 0.0f, true },
                { "vagina", 4, 5.0f, 2.6f, kFront, kHips, -1, true,
                    { { "Clitoral1", { 0.0f, 0.6f, -0.8f } }, { "VaginaB1", { 0.0f, 1.0f, 0.5f } }, { "NPC Pelvis [Pelv]", { 0.0f, 4.5f, -9.0f } } } },
                { "anus", 4, 3.5f, 2.2f, kBack, kHips, -1, true,
                    { { "NPC Anus Deep1", { 0.0f, -1.5f, -0.5f } }, { "NPC Anus Deep2", { 0.0f, -2.5f, -0.5f } }, { "NPC Pelvis [Pelv]", { 0.0f, -5.5f, -8.5f } } } },
            };
            return z;
        }
        const ZoneDef* ZoneById(std::string_view a_id)
        {
            for (auto& z : Zones())
                if (a_id == z.id) return &z;
            return nullptr;
        }

        // ---- PPA (accurate-penetration.toml): her openings as it describes them
        struct PpaHole
        {
            bool                                           ok = false;
            std::vector<std::pair<std::string, RE::NiPoint3>> bones;   // each bone that parts her and the way it moves (its own units)
            float                                          scale = 1.5f, scaleMax = 3.0f;
            std::string                                    anchor;      // the entrance: this bone ...
            RE::NiPoint3                                   offset, way; // ... plus this, in the bone's space; the tunnel's way from there
        };
        PpaHole g_ppaVagina, g_ppaAnus;
        std::vector<std::pair<int, float>> g_mouthPhonemes;   // PPA's mouth preset: phoneme, value
        void LoadPpa()
        {
            g_ppaVagina = PpaHole{}, g_ppaAnus = PpaHole{};
            g_mouthPhonemes = { { 0, 0.75f }, { 1, 0.75f }, { 5, 1.0f }, { 6, 1.0f }, { 7, 1.0f }, { 9, 0.68f } };   // (PPA's own defaults)
            std::ifstream in("Data\\SKSE\\Plugins\\accurate-penetration.toml");
            if (!in) {
                logger::info("touch: PPA's settings not found - her openings by our own guess");
                return;
            }
            const auto trim = [](std::string t) {
                while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r')) t.pop_back();
                std::size_t i = 0;
                while (i < t.size() && (t[i] == ' ' || t[i] == '\t')) ++i;
                return t.substr(i);
            };
            const auto vec = [](const std::string& v, RE::NiPoint3& out) {
                const auto a = v.find('['), b = v.find(']');
                if (a == std::string::npos || b == std::string::npos) return false;
                float f[3]{};
                int   n = 0;
                const char* p = v.c_str() + a + 1;
                const char* e = v.c_str() + b;
                while (p < e && n < 3) {
                    char*       end = nullptr;
                    const float x = std::strtof(p, &end);
                    if (end == p) break;
                    f[n++] = x;
                    p = end;
                    while (p < e && (*p == ',' || *p == ' ')) ++p;
                }
                if (n < 3) return false;
                out = { f[0], f[1], f[2] };
                return true;
            };
            const auto text = [](const std::string& v) {
                const auto a = v.find('"'), b = v.rfind('"');
                return a != std::string::npos && b > a ? v.substr(a + 1, b - a - 1) : std::string();
            };
            std::string section, line;
            std::unordered_map<std::string, std::string>  names[2];
            std::unordered_map<std::string, RE::NiPoint3> ways[2];
            bool wayRead[2] = { false, false }, offsetRead[2] = { false, false };
            bool        preMouth = false;
            std::string effType;
            int         effIndex = -1;
            std::vector<std::pair<int, float>> mouth;
            while (std::getline(in, line)) {
                line = trim(line);
                if (line.empty() || line[0] == '#') continue;
                if (line[0] == '[') {
                    section = line;
                    if (section == "[[FacialPreset]]") preMouth = false;
                    if (section == "[[FacialPreset.Effects]]") effType.clear(), effIndex = -1;
                    continue;
                }
                const auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                const std::string key = trim(line.substr(0, eq));
                std::string       val = trim(line.substr(eq + 1));
                if (section == "[[FacialPreset]]") {
                    if (key == "Targets") preMouth = val.find("\"Mouth\"") != std::string::npos;
                } else if (section == "[[FacialPreset.Effects]]") {
                    if (key == "Type") effType = text(val);
                    else if (key == "Index") effIndex = int(std::strtol(val.c_str(), nullptr, 10));
                    else if (key == "TargetValue" && preMouth && effType == "Phoneme" && effIndex >= 0 && effIndex < 16) mouth.emplace_back(effIndex, std::strtof(val.c_str(), nullptr)), effIndex = -1;
                }
                for (int h = 0; h < 2; ++h) {
                    const std::string name = h == 0 ? "Vagina" : "Anus";
                    PpaHole&          hole = h == 0 ? g_ppaVagina : g_ppaAnus;
                    if (section == "[" + name + "]") {
                        if (key.starts_with("Node")) names[h][key.substr(4)] = text(val);
                        else if (key.starts_with("OpeningOffset")) {
                            RE::NiPoint3 v;
                            if (vec(val, v)) ways[h][key.substr(13)] = v;
                        } else if (key == "Scale") hole.scale = std::strtof(val.c_str(), nullptr);
                        else if (key == "ScaleMax") hole.scaleMax = std::strtof(val.c_str(), nullptr);
                    } else if (section == "[" + name + ".Position]") {
                        if (key == "Anchor") hole.anchor = text(val);
                        else if (key == "Offset" && !offsetRead[h]) offsetRead[h] = vec(val, hole.offset);
                    } else if (section == "[[" + name + ".Position.DepthWaypoints]]") {
                        if (key == "Offset" && !wayRead[h]) wayRead[h] = vec(val, hole.way);   // (the first waypoint: the way in from the entrance)
                    }
                }
            }
            for (int h = 0; h < 2; ++h) {
                PpaHole& hole = h == 0 ? g_ppaVagina : g_ppaAnus;
                for (auto& [k, bone] : names[h])
                    if (auto it = ways[h].find(k); it != ways[h].end() && !bone.empty()) hole.bones.emplace_back(bone, it->second);
                if (wayRead[h] && offsetRead[h]) hole.way = hole.way - hole.offset;   // (a waypoint is a place in the anchor's space: the way in leads to it)
                hole.ok = hole.bones.size() >= 2 && !hole.anchor.empty() && offsetRead[h] && wayRead[h] && hole.way.Unitize() > 1e-4f && hole.scaleMax > 0.1f;
                logger::info("touch: PPA's {} - {}", h == 0 ? "vagina" : "anus",
                    hole.ok ? std::format("{} bones part her, {:.1f} .. {:.1f} units; the entrance at {} + ({:.2f}, {:.2f}, {:.2f})", hole.bones.size(), hole.scale, hole.scaleMax,
                                  hole.anchor, hole.offset.x, hole.offset.y, hole.offset.z) :
                              std::string("not usable - our own guess"));
            }
            if (!mouth.empty()) g_mouthPhonemes = mouth;
            logger::info("touch: PPA's mouth preset - {} phonemes{}", g_mouthPhonemes.size(), mouth.empty() ? " (its defaults: none read)" : "");
        }
        const PpaHole* PpaOf(std::string_view a_zone)
        {
            const PpaHole* h = a_zone == "vagina" ? &g_ppaVagina : a_zone == "anus" ? &g_ppaAnus : nullptr;
            return h && h->ok ? h : nullptr;
        }
        bool PpaEntry(std::string_view a_zone, RE::NiAVObject* a_root, RE::NiPoint3& a_at, RE::NiPoint3& a_way);
        bool ShaftTool();   // his penis or the dildo (below, with the gauges)

        // bones this file moves itself (the poser has none of them): each group spreads away from its own middle
        struct SpreadGroup
        {
            const char*              zone;
            float                    reach;   // game units at full spread
            std::vector<const char*> bones;
        };
        const std::vector<SpreadGroup>& SpreadGroups()
        {
            static const std::vector<SpreadGroup> g = {
                { "vagina", 0.9f, { "NPC L Pussy02", "NPC R Pussy02" } },
                { "anus", 0.7f, { "NPC LB Anus2", "NPC RB Anus2", "NPC LT Anus2", "NPC RT Anus2" } },
            };
            return g;
        }

        // ------------------------------------------------------------------------------------------------ the session
        struct Moved
        {
            RE::NiPointer<RE::NiAVObject> node;
            RE::NiPoint3                  base;   // its own place before us
            RE::NiPoint3                  dir;    // away from its group's middle
        };
        struct Spread
        {
            std::string        zone;
            float              reach = 0.0f;
            float              now = 0.0f, want = 0.0f;
            std::vector<Moved> bones;
        };
        struct Stim
        {
            std::string zone, kind;
            float       speed = 0.0f, dx = 0.0f, dy = 0.0f;
            float       x = 0.5f, y = 0.5f;   // the cursor (0 .. 1 of the screen)
        };
        struct Session
        {
            bool            on = false;
            RE::ActorHandle target;
            RE::FormID      targetId = 0;
            std::string     name;
            float           arousal = 0.0f, displeasure = 0.0f;
            int             tolerance = 1;
            bool            lactating = false;
            bool            setup = false;       // the scripts answered (Setup)
            int             climaxes = 0;
            float           idle = 0.0f;         // s since the hand last did anything
            float           tick = 0.0f;         // s to the scripts' next tick
            float           uiTick = 0.0f, spotTick = 0.0f;
            float           milkWait = 0.0f, noteWait = 0.0f;
            float           afterglow = 0.0f;    // s since a climax (the gauge rests)
            float           age = 0.0f;
            bool            poseMode = false;
            std::string     tool = "hand";
            std::string     note;                // one line for the page (why something didn't work)
            int         persona = 0;         // SexLab Alpha Dialog's eight (0 = not known)
            float       press = 0.5f;        // how hard the hand presses (the wheel on a spot), 0 .. 1
            float       cursorX = 0.5f, cursorY = 0.5f, reachHold = 0.0f;   // the hand's reach: where, s it still lasts
            // her head: what the hand on her face asks of it, and her own moments
            std::array<float, 6> faceHold{};   // s since the hand was on each face zone (by ZoneDef::face), counting down
            float       chinPitch = 0.0f, chinYaw = 0.0f;   // where the hand on her chin leads her face
            float       stimHold = 0.0f;      // s the hand still counts as on her
            float       beatWait = 4.0f, beatLeft = 0.0f;   // to her next little moment; s of the one going on
            float       jerkNow = 0.0f;       // her climax' hip jerk this frame (degrees)
            int         beatKind = 0;         // 1 a shake of the head, 2 a nod, 3 a nuzzle, 4 her chin up
            float       awaySide = 1.0f;      // the side she turns away to
            bool        posed = false, kissZoom = false, hudHidden = false;
            // the bust camera: it circles a point between her head and her chest
            bool         camOn = false, camFree = false, playerHidden = false;
            float        camYaw = 0.0f, camPitch = 0.05f, camDist = 55.0f, camLift = 0.0f;
            RE::NiPoint3 camAt;
            bool         camAtSet = false, viewFront = true;
            // the hand set down on her: the zone under it, whether it shows this frame, where it was last (eased)
            std::string  handZone, handKind;
            // the hand walks her skin: where it is, her skin's way out there, its own right / up on her skin, world units per
            // screen height of mouse travel, the travel not yet walked
            bool         walkOn = false;
            RE::NiPoint3 walkAt, walkOut, walkRight, walkUp;
            float        walkScale = 0.0f, walkX = 0.0f, walkY = 0.0f;
            bool         cursorHidden = false;
            std::string  heldZone;            // the zone the button went down on: the touch stays its until the button comes up
            float        handPush = 0.0f;     // the hand moved this far out along her skin's normal to stay out of her
            RE::FormID   gloves = 0;          // his gloves, off for the session (the hand is his bare hand)
            float        breastPress = 0.0f, pressSent = 0.0f, staleTick = 0.0f;   // a pressed breast flattens (a morph)
            RE::NiPoint3 handNormal{ 0.0f, 0.0f, 0.0f };   // her skin's way out under the hand (eased); zero: not known
            // the snapped zones: where on her skin each sits, how big (found a few at a time)
            struct Snapped
            {
                RE::NiPoint3 at;
                float        radius = 0.0f;
                RE::NiPoint3 out, tip;   // her skin's way out there; the outermost point itself
            };
            std::unordered_map<std::string, Snapped> snapped;
            RE::NiPoint3 handAlong{ 0.0f, 0.0f, 0.0f };   // the fingers' way on her skin (eased; zero: not set)
            int          gloveTries = 0;
            bool         handsRebuilt = false, handsTold = false;
            float        rubPhase = 0.0f, rubSpeed = 0.0f;
            float        scratch = 0.0f;       // her vagina's rub: the two fingers bent to scratch (the wheel), 0 .. 1
            std::array<float, 3> tilt{};       // her whole body turned about her pelvis (the pose panel), degrees
            RE::NiPoint3 gripAt, gripOut;      // a pull: the breast's tip the hand holds (eased)
            bool         gripSet = false;
            float        partX = 0.0f;         // parting her: the mouse's sideways travel since the press
            float        hover = 0.0f;         // 1 at a press between her legs: the hand off her skin until the mouse has moved
            float        moveHold = 0.0f;      // > 0: the mouse moved a moment ago
            float        squeeze = 0.0f;       // a breast's rub: the wheel closes the hand on it (0 .. 1)
            RE::NiPoint3 gripL, gripOutL;      // a held tip in her steady bone's space (a pull, a nipple's rub, the penis on a nipple)
            bool         nipSet = false;
            float        nipX = 0.0f, nipY = 0.0f;   // ... and the little circle about it
            float        cum = 0.0f;           // the penis tool's own gauge (0 .. 100)
            float        mouthWant = 0.0f, mouthNow = 0.0f;
            bool         mouthWas = false;
            RE::NiPoint3 camOff;               // the view's middle moved by the keys
            std::vector<RE::FormID> myOff;     // what he took off for the penis tool
            float        toolAge = 0.0f;
            bool         erect = false;
            int          aim = 0;              // the penis held under the view: 1 following it, 2 left where it was
            bool         aimMode = false;      // the penis' "aim" toggle: under the view whenever no part is held
            bool         bothAll = false;      // the hand's "both" toggle
            float        mouthHeld = 0.0f;     // > 0: something is in her mouth (her head keeps still)
            float        mouthFinger = -9.0f, lastMouthFinger = -9.0f;
            float        twitchWait = 0.0f;
            float        jerkT = -1.0f;        // her climax' hip jerks: time since it began (< 0: none)
            std::vector<std::pair<float, float>> jerks;   // (start, degrees)
            RE::NiPoint3 aimBase, aimWay{ 0.0f, 1.0f, 0.0f };
            bool         shaftOn = false;      // the penis / dildo set down this frame
            float        shaftDepth = -9.0f;   // its tip past her entrance (units; < 0: before it)
            int          shaftHole = -1;       // 0 her vagina, 1 her anus, 2 her mouth, -1 elsewhere
            RE::NiPoint3 shaftTip, shaftWay;
            bool         shaftCovered = false;
            std::vector<RE::NiPointer<RE::NiAVObject>> graft;   // his genitals hung on his skeleton (his clothes cover his own)
            bool         graftTried = false;
            bool         cumFullTold = false;
            float        voiceWait = 2.0f, pendDelay = -1.0f;
            std::string  pendTopic;
            bool         teased = false;
            float        lastDepth = -9.0f, inSpeed = 0.0f, wetWait = 0.0f, rubSoundWait = 0.0f, deepPeak = 0.0f;
            bool         wasIn = false;
            bool         strIn = false;        // a tool in her last frame (the strands: OStrands)
            int          strHole = -1, strKey = 0;
            float        strRimHold = 0.0f, strWait = 0.0f, strRub = 1.0f;
            bool         strForce = false;     // the next tool out of her leaves strands for sure (a gem went in)
            int          strForceN = 2;        // ... this many
            bool         tightDone = false;    // the shaft's first way in got past the tight stretch (once a tool)
            float        tightGate = 0.10f, gemGate = 0.10f;   // how far in it may go now (0 .. 1 of the way)
            float        strain = 0.0f;        // held at the tight point: the hand / shaft shakes a little
            bool         tightPop = false, cervixPop = false;
            bool         tightFirst = true;    // the tool's first time in her (tighter)
            bool         canPenis = true;      // the player has a penis (male, or futanari by SexLab P+)
            bool         pierced[2] = { false, false };   // her vagina / anus taken by this tool once (its first time is tighter)
            bool         cervixPierced = false;   // past her cervix once this session (looser after)
            float        outGate = 0.0f, gemOutGate = 0.0f;   // pulling out: how far out it may go now (1 - t)
            float        gemNeed = 3.5f;       // how deep the gem must go (units, her scale in)
            float        gemLen = 3.0f;        // the gem in front of the finger: its length (units)
            bool         gemDeposited = false; // this press took it past the point it stays in her: the finger comes back empty
            float        fingerT0 = 0.3f, fingerT1 = 0.4f, fingerGate = 0.1f;   // a finger's tip at her entrance / past it; how far it may go
            float        cervixWait = 0.0f;    // her cervix's climax: not again at once
            bool         cervixCame = false;   // she came when her cervix was first pierced this session (only then)
            float        redressTick = 0.0f;
            float        gemT0 = 0.1f;         // where its front reaches her entrance (0 .. 1 of the drag)
            float        shaftT0 = 0.1f, shaftT1 = 0.2f;   // the shaft's tip at her entrance / just past it (0 .. 1 of the drag)
            float        rawSeen = 0.0f;       // the mouse's own travel came lately (the page's travel is then not used)
            float        shootT = 99.0f;       // since his climax (the shaft throbs)
            float        rawAcc = 0.0f, rawAdx = 0.0f, rawAdy = 0.0f;   // the raw travel since the last stim report (free drag)
            float        dragQuiet = 0.0f;     // a free drag with no stim report coming (the page let go): ended
            float        dragGrace = 0.0f;     // just after the focus went: the mouse's travel isn't taken (the handover's jump)
            float        mouthGate = 0.10f;    // her mouth (deep): how far in it may go now
            float        fingerSide = 0.0f;    // a finger in her: the mouse's sideways (-1 .. 1)
            RE::NiPoint3 fingerSideOff;
            bool         gemOutMode = false, gemGrab = false;   // the gem tool takes a gem out of her; one held between his fingers
            int          gemInside = 0;        // gems she carries (Soul Gem Oven; the scripts tell)
            RE::FormID   gemInsideForm = 0;    // what comes out
            float        shaftRubLast = -99.0f;
            float        fingerDepth = -999.0f, lastFinger = -999.0f;   // (-999: no finger in her)
            bool         fingerWas = false;
            float        exprTick = 0.0f;
            RE::NiMatrix3 headM;               // her head's frame to her root's at the first look (HeadOff)
            float        relAnnoy = 1.0f;      // how much she minds, by how close she is to him (Setup)
            float        shaftUp = 0.0f;       // at her lips: the wheel's shift of the shaft up / down (units, before her scale)
            std::vector<RE::NiPointer<RE::NiAVObject>> pullNodes;   // her bones a pull moves (each by its nearness)
            RE::NiAVObject* pullNodesRoot = nullptr;
            RE::FormID   pullId = 0;           // the piece of her gear being pulled off (strip panel)
            RE::NiPointer<RE::NiAVObject> pullBone;
            RE::NiPoint3 pullVec, pullNow;     // the drag so far (world), the bone's offset now
            float        pullLen = 0.0f;       // the drag's length (screen heights)
            float        springT = -1.0f;      // let go / come off: the wobble back (time; < 0 none)
            RE::NiPoint3 springFrom;
            int          gemRoom = 0;          // how many more gems she takes (Soul Gem Oven; the scripts tell)
            RE::FormID   gemSel = 0;           // the soul gem picked for the gem tool
            bool         gemIn = false;        // this press' gem is in her
            std::string  gemsSent, dildoSent;  // what the page was told last
            bool         headMSet = false;
            float        rubPos = 0.0f;        // between her legs: the hand's to and fro / in and out, by the mouse (-1 .. 1)
            bool         handBoth = false;     // both hands, one on each breast
            // the hand's place on her, in a steady bone's own space (her head / chest / pelvis): it goes with her, not with
            // her shaking skin; how far each finger was opened to stay out of her; her skin is asked while this runs
            RE::NiPoint3 walkLAt, walkLOut, walkLRight, walkLUp;
            RE::NiPoint3 walkLStart, crotchL;   // where it was pressed; the spot between her legs (in her pelvis' space)
            bool         measured = false;       // (debug) her skin was asked this frame
            // his body out of the picture: the geometries we hid (and only those are shown again), his bare hands' part
            std::vector<RE::NiPointer<RE::NiAVObject>> hidden;
            RE::NiPointer<RE::NiAVObject>              handPart;
            std::vector<RE::NiPointer<RE::NiAVObject>> handGeos;   // the geometries of his bare hands (found each frame)
            std::vector<RE::NiPointer<RE::NiAVObject>> penisGeos;  // ... of his genitals (the penis tool)
            bool         penisOn = false, penisSet = false, penisTold = false;
            RE::NiPoint3 penisAt;   // its tip (eased)
            float        penisSide = 0.0f;
            bool         handsLogged = false;
            bool         lookOff = false, camWrote = false;
            float        camWroteX = 0.0f, camWroteY = 0.0f, debugTick = 0.0f, debugLog = 0.0f;
            std::array<float, 5> fingerOpen{};
            float        handFresh = 0.0f;
            bool         handRight = true;
            std::size_t  snapTurn = 0;
            float        snapTick = 0.0f;
            RE::NiAVObject* snapRoot = nullptr;
            bool         handOn = false, handAtSet = false;
            RE::NiPoint3 handAt;
            std::vector<RE::NiPointer<RE::NiAVObject>> drawn;   // nodes we told to draw always
            // the player stepped up to her: where he stood before
            bool         stepped = false;
            RE::NiPoint3 stoodAt;
            float        stoodAngle = 0.0f;
            // her nipples / breasts stretched (body morphs): what the hand asks, what the scripts were last told
            float        nipPull = 0.0f, breastPull = 0.0f, nipSent = 0.0f, breastSent = 0.0f, morphWait = 0.0f, morphHold = 0.0f;
            float        gearTick = 0.0f;
            // her buttocks under the hand: pulled the way the mouse drags (world units), let go a moment after
            std::array<RE::NiPoint3, 2> buttWant{}, buttNow{};
            std::array<float, 2>        buttHold{};
            std::array<Moved, 2>        buttBone{};
            RE::NiAVObject*             buttRoot = nullptr;
            // her breasts under the hand
            std::array<Bridge::BreastAsk, 2> breast{};
            std::array<float, 2>             breastHold{};   // s it is still held
            // bones of her own we move
            std::vector<Spread> spreads;
            RE::NiAVObject*     spreadRoot = nullptr;        // the 3D they were found on (compared only)
            // what we took off her, to put back
            std::vector<RE::FormID> stripped;
            // the view
            float fovWorld = 0.0f, fovFirst = 0.0f, zoom = 0.0f;
            bool  fovSaved = false;
        } S;

        std::atomic<bool> g_active{ false }, g_poseMode{ false };
        std::atomic<RE::FormID> g_targetId{ 0 };
        std::atomic<bool> g_startAsked{ false }, g_poseOffAsked{ false };
        std::mutex        g_breastLock;
        // the gems Soul Gem Oven takes into her (its stage list: hers, else its global one) - the only ones the panel lists
        std::mutex              g_gemOkLock;
        std::vector<RE::FormID> g_gemOk;
        std::array<Bridge::BreastAsk, 2> g_breast{};
        std::array<bool, 2>              g_breastOn{};

        std::array<float, 3>     g_head{};      // (under g_breastLock)
        std::array<float, 3>     g_tilt{};
        std::array<float, 3>     g_tiltAdd{};
        std::mutex               g_rawLock;     // the mouse's raw travel since the last frame (the input hook adds)
        float                    g_rawX = 0.0f, g_rawY = 0.0f;
        std::atomic<bool>        g_dragFree{ false };   // a part held with the panel's focus let go (the hook keeps the input)
        std::atomic<bool>        g_dragEnd{ false }, g_dragRight{ false };
        std::atomic<int>         g_dragWheel{ 0 };      // the wheel while held: + down, - up (as the page's deltaY)   // the pose mode's whole body point, let go (the poser adds, the frame takes)
        bool                     g_tiltOn = false;
        bool                     g_tiltZero = false;   // (under g_breastLock) the poser reset her whole-body point
        std::atomic<bool>        g_poseReset{ false };  // the panel's pose reset, for the poser's frame
        bool                     g_headOn = false;
        float                    g_reachX = 0.5f, g_reachY = 0.5f;
        bool                     g_reachOn = false;

        std::mutex               g_actionLock;
        std::vector<std::string> g_actions;   // from the page

        // ------------------------------------------------------------------------------------------------ Prisma UI
        PRISMA_UI_API::IVPrismaUI1* g_api = nullptr;
        PrismaView                  g_view = 0;
        std::atomic<bool>           g_domReady{ false };

        bool UiUsable() { return g_api && g_view && g_api->IsValid(g_view); }
        void UiSend(const char* a_fn, const json& a_payload)
        {
            if (!UiUsable() || !g_domReady.load()) return;
            g_api->InteropCall(g_view, a_fn, Dump(a_payload).c_str());
        }
        // what the page is told many times a second: not again while it says the same (once a second all the same)
        struct Sent
        {
            std::string                           text;
            std::chrono::steady_clock::time_point at{};
        };
        void UiSendChanged(const char* a_fn, const json& a_payload, Sent& a_sent)
        {
            if (!UiUsable() || !g_domReady.load()) return;
            std::string text = Dump(a_payload);
            const auto  now = std::chrono::steady_clock::now();
            if (text == a_sent.text && now - a_sent.at < std::chrono::seconds(1)) return;
            a_sent.text = std::move(text), a_sent.at = now;
            g_api->InteropCall(g_view, a_fn, a_sent.text.c_str());
        }
        // a screen number as the page needs it (four decimals: a fifth of a pixel)
        double R4(float a_value) { return std::round(static_cast<double>(a_value) * 1e4) / 1e4; }
        void UiFocus(bool a_on)
        {
            if (!UiUsable()) return;
            const bool has = g_api->HasFocus(g_view);
            if (a_on && !has) {
                if (!g_api->Focus(g_view, false, false)) logger::warn("touch: the panel couldn't take the focus");
            } else if (!a_on && has) {
                g_api->Unfocus(g_view);
            }
        }
        void UiInit()
        {
            g_api = static_cast<PRISMA_UI_API::IVPrismaUI1*>(PRISMA_UI_API::RequestPluginAPI(PRISMA_UI_API::InterfaceVersion::V1));
            if (!g_api) {
                logger::error("touch: Prisma UI isn't there (PrismaUI.dll) - no touch sessions");
                return;
            }
            g_view = g_api->CreateView("SLADTouch/index.html", [](PrismaView) {
                g_domReady = true;
                SKSE::GetTaskInterface()->AddTask([] {
                    if (!S.on && UiUsable()) g_api->Hide(g_view);
                });
            });
            g_api->RegisterJSListener(g_view, "sladTouch", [](const char* a_arg) {
                if (!a_arg) return;
                std::scoped_lock l(g_actionLock);
                if (g_actions.size() < 512) g_actions.emplace_back(a_arg);
            });
            g_api->SetOrder(g_view, 20);
            g_api->Hide(g_view);   // hidden from the start (not only once its page has loaded): nothing of it shows at the main menu
            logger::info("touch: panel view {}", g_view);
        }

        // ------------------------------------------------------------------------------------------------ scripts
        RE::BSScript::Internal::VirtualMachine* VM() { return RE::BSScript::Internal::VirtualMachine::GetSingleton(); }
        void CallScript(const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
        {
            auto* vm = VM();
            if (!vm) {
                delete a_args;
                return;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
            vm->DispatchStaticCall("SLAD_Touch", a_fn, a_args, none);
        }

        // ------------------------------------------------------------------------------------------------ RaceMenu's body morphs
        // skee64's own interface (its IPluginInterface.h, declared here as it is there - the order is the table's): morphs are
        // set and laid on her mesh from here, with no script in between (a script call took a fifth of a second and more)
        namespace Skee
        {
            class IPluginInterface
            {
            public:
                virtual ~IPluginInterface() {}
                virtual std::uint32_t GetVersion() = 0;
                virtual void          Revert() = 0;
            };
            class IInterfaceMap
            {
            public:
                virtual IPluginInterface* QueryInterface(const char* a_name) = 0;
                virtual bool              AddInterface(const char* a_name, IPluginInterface* a_interface) = 0;
                virtual IPluginInterface* RemoveInterface(const char* a_name) = 0;
            };
            struct InterfaceExchangeMessage
            {
                enum : std::uint32_t
                {
                    kMessage_ExchangeInterface = 0x9E3779B9
                };
                IInterfaceMap* interfaceMap = nullptr;
            };
            class IBodyMorphInterface : public IPluginInterface
            {
            public:
                virtual void          SetMorph(RE::TESObjectREFR* a_actor, const char* a_morph, const char* a_key, float a_value) = 0;
                virtual float         GetMorph(RE::TESObjectREFR* a_actor, const char* a_morph, const char* a_key) = 0;
                virtual void          ClearMorph(RE::TESObjectREFR* a_actor, const char* a_morph, const char* a_key) = 0;
                virtual float         GetBodyMorphs(RE::TESObjectREFR* a_actor, const char* a_morph) = 0;
                virtual void          ClearBodyMorphNames(RE::TESObjectREFR* a_actor, const char* a_morph) = 0;
                virtual void          VisitMorphs(RE::TESObjectREFR* a_actor, void* a_visitor) = 0;
                virtual void          VisitKeys(RE::TESObjectREFR* a_actor, const char* a_name, void* a_visitor) = 0;
                virtual void          VisitMorphValues(RE::TESObjectREFR* a_actor, void* a_visitor) = 0;
                virtual void          ClearMorphs(RE::TESObjectREFR* a_actor) = 0;
                virtual void          ApplyVertexDiff(RE::TESObjectREFR* a_refr, RE::NiAVObject* a_root, bool a_erase = false) = 0;
                virtual void          ApplyBodyMorphs(RE::TESObjectREFR* a_refr, bool a_deferUpdate = true) = 0;
                virtual void          UpdateModelWeight(RE::TESObjectREFR* a_refr, bool a_immediate = false) = 0;
                virtual void          SetCacheLimit(std::uint64_t a_limit) = 0;
                virtual bool          HasMorphs(RE::TESObjectREFR* a_actor) = 0;
                virtual std::uint32_t EvaluateBodyMorphs(RE::TESObjectREFR* a_actor) = 0;
                virtual bool          HasBodyMorph(RE::TESObjectREFR* a_actor, const char* a_morph, const char* a_key) = 0;
                virtual bool          HasBodyMorphName(RE::TESObjectREFR* a_actor, const char* a_morph) = 0;
                virtual bool          HasBodyMorphKey(RE::TESObjectREFR* a_actor, const char* a_key) = 0;
                virtual void          ClearBodyMorphKeys(RE::TESObjectREFR* a_actor, const char* a_key) = 0;
            };
        }
        Skee::IBodyMorphInterface* g_morphs = nullptr;
        void ConnectSkee()
        {
            Skee::InterfaceExchangeMessage msg;
            if (auto* m = SKSE::GetMessagingInterface())
                m->Dispatch(Skee::InterfaceExchangeMessage::kMessage_ExchangeInterface, &msg, sizeof(Skee::InterfaceExchangeMessage*), "skee");
            if (msg.interfaceMap) g_morphs = static_cast<Skee::IBodyMorphInterface*>(msg.interfaceMap->QueryInterface("BodyMorph"));
            logger::info("touch: RaceMenu's body morphs {}",
                g_morphs ? std::format("found (interface version {})", g_morphs->GetVersion()) : std::string("not found - morphs go through the scripts (slower)"));
        }
        // her nipples / breasts stretched (0 .. 1 each): the morphs of the body she has (3BA and UBE names; one her body lacks does
        // nothing). Both sides together - the bodies' morphs have no sides. False: no interface (the scripts do it)
        bool MorphsNow(RE::Actor* a, float a_nipple, float a_breast, float a_pressed)
        {
            if (!g_morphs || !a) return false;
            static const char* key = "SLADTouch";
            if (a_nipple <= 0.0f && a_breast <= 0.0f && a_pressed <= 0.0f) {
                g_morphs->ClearBodyMorphKeys(a, key);
            } else {
                const std::pair<const char*, float> set[] = {
                    { "NippleLength", a_nipple * 0.55f }, { "NippleTip", a_nipple * 0.15f }, { "AreolaPull_v2", a_nipple * 0.125f },
                    { "NipplePerkiness", a_nipple * 0.1f + a_breast * 0.075f }, { "BreastPerkiness", a_breast * 2.2f }, { "BreastsFantasy", a_breast * 1.35f },
                    { "BreastsPressed_v2", a_pressed * 0.8f }, { "BreastFlatness", a_pressed * 0.35f },
                    { "NipplesPerkiness", a_nipple * 0.125f + a_breast * 0.075f }, { "AreolaErection", a_nipple * 0.225f }, { "Breasts_Perky", a_breast * 2.2f },
                    { "BreastFlat", a_pressed * 0.6f },
                };
                for (auto& [name, value] : set) g_morphs->SetMorph(a, name, key, value);
            }
            g_morphs->UpdateModelWeight(a, false);
            return true;
        }

        // ------------------------------------------------------------------------------------------------ helpers
        RE::Actor* Target()
        {
            auto p = S.target.get();
            return p ? p.get() : nullptr;
        }
        bool IsFemale(RE::Actor* a)
        {
            auto* b = a ? a->GetActorBase() : nullptr;
            return b && b->GetSex() == RE::SEX::kFemale;
        }
        // a bone by its name: looked for across the whole skeleton the first time only, kept per skeleton afterwards
        // (dozens of these a frame). A miss is looked for again a quarter second later, a bone taken out of its skeleton at once.
        struct BoneCache
        {
            struct Hash
            {
                using is_transparent = void;
                std::size_t operator()(std::string_view a_text) const noexcept { return std::hash<std::string_view>{}(a_text); }
            };
            struct Entry
            {
                RE::NiPointer<RE::NiAVObject>         bone;
                std::chrono::steady_clock::time_point looked{};
            };
            RE::NiPointer<RE::NiAVObject>                                  root;
            std::uint64_t                                                  used = 0;
            std::unordered_map<std::string, Entry, Hash, std::equal_to<>> bones;
        };
        double        g_costSum = 0.0, g_costWorst = 0.0;   // the session's own cost per frame
        std::uint64_t g_costFrames = 0;
        std::mutex    g_boneLock;
        BoneCache     g_boneCache[4];
        std::uint64_t g_boneUse = 0;
        void BonesForget()
        {
            std::scoped_lock l(g_boneLock);
            for (auto& c : g_boneCache) c.root.reset(), c.bones.clear(), c.used = 0;
        }
        RE::NiAVObject* Bone(RE::NiAVObject* a_root, const char* a_name)
        {
            if (!a_root || !a_name) return nullptr;
            std::scoped_lock l(g_boneLock);
            BoneCache* cache = nullptr;
            for (auto& c : g_boneCache)
                if (c.root.get() == a_root) cache = &c;
            if (!cache) {   // a skeleton not met yet: in the place of the one used longest ago
                cache = &g_boneCache[0];
                for (auto& c : g_boneCache)
                    if (c.used < cache->used) cache = &c;
                cache->root.reset(a_root), cache->bones.clear();
            }
            cache->used = ++g_boneUse;
            const std::string_view name(a_name);
            const auto             now = std::chrono::steady_clock::now();
            auto                   it = cache->bones.find(name);
            if (it != cache->bones.end()) {
                auto& e = it->second;
                if (e.bone && (e.bone->parent || e.bone.get() == a_root)) return e.bone.get();
                if (!e.bone && now - e.looked < std::chrono::milliseconds(250)) return nullptr;
            } else {
                it = cache->bones.emplace(std::string(name), BoneCache::Entry{}).first;
            }
            it->second.bone.reset(a_root->GetObjectByName(RE::BSFixedString(a_name)));
            it->second.looked = now;
            return it->second.bone.get();
        }
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        bool Covered(RE::Actor* a, Cover a_cover)
        {
            if (!a || a_cover == kNone) return false;
            if (a->GetWornArmor(Slot::kBody)) return true;
            if (a_cover == kChest) return a->GetWornArmor(Slot::kModChestPrimary) || a->GetWornArmor(Slot::kModChestSecondary);
            return a->GetWornArmor(Slot::kModPelvisPrimary) || a->GetWornArmor(Slot::kModPelvisSecondary);
        }

        // what she wears that can come off: no hidden pieces, nothing other mods lock on her
        bool Strippable(RE::TESObjectARMO* a_armor)
        {
            if (!a_armor) return false;
            if ((a_armor->GetFormFlags() & 0x4) != 0) return false;   // non-playable
            const char* n = a_armor->GetName();
            if (!n || !*n) return false;
            for (const char* k : { "SexLabNoStrip", "zad_Lockable", "zad_InventoryDevice", "zbfWornDevice" })
                if (a_armor->HasKeywordString(k)) return false;
            return true;
        }
        std::vector<RE::TESObjectARMO*> WornOf(RE::Actor* a)
        {
            std::vector<RE::TESObjectARMO*> out;
            if (!a) return out;
            auto inv = a->GetInventory([](RE::TESBoundObject& o) { return o.IsArmor(); });
            for (auto& [obj, data] : inv)
                if (data.second && data.second->IsWorn())
                    if (auto* armor = obj->As<RE::TESObjectARMO>(); Strippable(armor)) out.push_back(armor);
            return out;
        }
        json ItemsJson(RE::Actor* a)
        {
            json items = json::array();
            for (auto* armor : WornOf(a))
                items.push_back({ { "id", std::format("{:08X}", armor->GetFormID()) }, { "name", armor->GetName() }, { "worn", true } });
            for (auto id : S.stripped)
                if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id))
                    items.push_back({ { "id", std::format("{:08X}", id) }, { "name", armor->GetName() }, { "worn", false } });
            return items;
        }
        void Unequip(RE::Actor* a, RE::TESObjectARMO* a_armor)
        {
            if (auto* m = RE::ActorEquipManager::GetSingleton()) m->UnequipObject(a, a_armor, nullptr, 1, nullptr, false, false, false, true);
        }
        void Equip(RE::Actor* a, RE::TESObjectARMO* a_armor)
        {
            if (auto* m = RE::ActorEquipManager::GetSingleton()) m->EquipObject(a, a_armor, nullptr, 1, nullptr, false, false, false, true);
        }

        // an animation event sent to everything that listens to her animation graphs (the Milk add-on watches for
        // Soul Gem Oven's milking event)
        void FireAnimEvent(RE::Actor* a, const std::string& a_tag)
        {
            if (!a || a_tag.empty()) return;
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> mgr;
            if (!a->GetAnimationGraphManager(mgr) || !mgr) return;
            RE::BSAnimationGraphEvent ev{ RE::BSFixedString(a_tag), a, RE::BSFixedString("") };
            RE::BSSpinLockGuard       lock(mgr->GetRuntimeData().updateLock);
            for (auto& graph : mgr->graphs)
                if (graph) static_cast<RE::BSTEventSource<RE::BSAnimationGraphEvent>*>(graph.get())->SendEvent(&ev);
        }

        using SquirtFn = bool (*)(RE::Actor*, float);
        bool SquirtNow(RE::Actor* a, float a_strength)
        {
            if (!a) return false;
            static SquirtFn fn = [] {
                const HMODULE h = GetModuleHandleA("0_OStrands.dll");
                auto*         f = h ? reinterpret_cast<SquirtFn>(GetProcAddress(h, "OStrands_Squirt")) : nullptr;
                logger::info("touch: OStrands squirt {}", f ? "found" : "not found (needs the TKL OStrands build) - no squirt");
                return f;
            }();
            bool done = cfg.squirt && fn && fn(a, a_strength);
            // TKL: Squirt FX (Nexus 200979, since 1.1.0) squirts any woman on the mod event 'SquirtFX_Squirt' - the same as
            // akActor.SendModEvent("SquirtFX_Squirt") in Papyrus: no string, no number, the actor as the sender. Nothing
            // listens when the mod isn't installed, so this costs nothing then. Set bSquirtFX=0 for no event.
            if (cfg.squirtFx) {
                if (auto* src = SKSE::GetModCallbackEventSource()) {
                    SKSE::ModCallbackEvent ev{ "SquirtFX_Squirt", "", 0.0f, a };
                    src->SendEvent(&ev);
                    done = true;
                }
            }
            return done;
        }

        // ------------------------------------------------------------------------------------------------ her own bones
        void ShiftWorlds(RE::NiAVObject* a_obj, const RE::NiPoint3& a_d, int a_depth);
        void FindSpreads(RE::NiAVObject* a_root)
        {
            S.spreads.clear();
            S.spreadRoot = a_root;
            for (auto& g : SpreadGroups()) {
                if (const PpaHole* hole = PpaOf(g.zone)) {
                    // (as PPA parts her: its bones, each along its own way, up to its widest)
                    Spread sp;
                    sp.zone = g.zone, sp.reach = hole->scaleMax;
                    for (auto& [name, way] : hole->bones)
                        if (auto* b = Bone(a_root, name.c_str())) sp.bones.push_back({ RE::NiPointer<RE::NiAVObject>(b), b->local.translate, way });
                    if (sp.bones.size() >= 2) {
                        // PPA's file doesn't say which space its ways are in: the bone's own axes or its parent's. The
                        // reading that takes the bones apart from their middle is the right one; if neither does, our own.
                        RE::NiPoint3 mid;
                        for (auto& m : sp.bones) mid += m.base;
                        mid = mid * (1.0f / float(sp.bones.size()));
                        float asParent = 0.0f, asOwn = 0.0f;
                        for (auto& m : sp.bones) {
                            RE::NiPoint3 out = m.base - mid;
                            out.Unitize();
                            asParent += out.Dot(m.dir), asOwn += out.Dot(m.node->local.rotate * m.dir);
                        }
                        logger::info("touch: PPA's ways for her {} - apart by {:.2f} read in the parent's space, {:.2f} in the bone's own", sp.zone, asParent, asOwn);
                        if (std::max(asParent, asOwn) > 0.2f) {
                            if (asOwn > asParent)
                                for (auto& m : sp.bones) m.dir = m.node->local.rotate * m.dir;
                            S.spreads.push_back(std::move(sp));
                            continue;
                        }
                    }
                }
                Spread sp;
                sp.zone = g.zone, sp.reach = g.reach;
                RE::NiPoint3 mid;
                for (auto* n : g.bones)
                    if (auto* b = Bone(a_root, n)) {
                        sp.bones.push_back({ RE::NiPointer<RE::NiAVObject>(b), b->local.translate, {} });
                        mid += b->local.translate;
                    }
                if (sp.bones.size() < 2) continue;
                mid = mid * (1.0f / float(sp.bones.size()));
                bool ok = true;
                for (auto& m : sp.bones) {
                    m.dir = m.base - mid;
                    if (m.dir.Unitize() < 1e-3f) ok = false;
                }
                if (ok) S.spreads.push_back(std::move(sp));
            }
        }
        // PPA's bone queue (actor, std::string* bone name - moved out by it, world): what it lays on her bones, late in the frame
        using PpaQueueFn = void (*)(RE::Actor*, void*, const RE::NiTransform*);
        PpaQueueFn PpaQueue()
        {
            static PpaQueueFn fn = [] {
                PpaQueueFn found = nullptr;
                auto* base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(L"AccuratePenetration.dll"));
                if (!base) return found;
                const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
                const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
                if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->Signature != IMAGE_NT_SIGNATURE) return found;
                const auto* sec = IMAGE_FIRST_SECTION(nt);
                const std::uint8_t *text = nullptr, *end = nullptr;
                for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec)
                    if (std::memcmp(sec->Name, ".text", 6) == 0) text = base + sec->VirtualAddress, end = text + sec->Misc.VirtualSize;
                if (!text) return found;
                // lea r8,[rbx+7Ch] / mov rdx,rax / mov rcx,rdi / call queue  (PPA laying a bone's world)
                static constexpr std::uint8_t pat[] = { 0x4C, 0x8D, 0x43, 0x7C, 0x48, 0x8B, 0xD0, 0x48, 0x8B, 0xCF, 0xE8 };
                std::uintptr_t target = 0;
                bool           mixed = false;
                for (const auto* p = text; p + sizeof(pat) + 4 < end; ++p) {
                    if (std::memcmp(p, pat, sizeof(pat)) != 0) continue;
                    std::int32_t rel = 0;
                    std::memcpy(&rel, p + sizeof(pat), sizeof(rel));
                    const auto to = reinterpret_cast<std::uintptr_t>(p + sizeof(pat) - 1) + 5 + rel;
                    const auto* at = reinterpret_cast<const std::uint8_t*>(to);
                    const bool  inText = to >= reinterpret_cast<std::uintptr_t>(text) && to < reinterpret_cast<std::uintptr_t>(end);
                    // (or the TKL OStrands build's hook stub: jmp [rip+0] - it passes on to PPA)
                    const bool stub = !inText && at[0] == 0xFF && at[1] == 0x25 && at[2] == 0 && at[3] == 0 && at[4] == 0 && at[5] == 0;
                    if (!inText && !stub) continue;
                    if (target && target != to) mixed = true;
                    target = to;
                }
                if (target && !mixed) found = reinterpret_cast<PpaQueueFn>(target);
                logger::info("touch: PPA's bone queue {} - her labia part through PPA{}", found ? "found" : "not found",
                    found ? "" : " (not possible: parted by the bones alone)");
                return found;
            }();
            return fn;
        }
        // (a function found by its code: a fault in it must not take the game down)
        bool PpaQueueGuarded(PpaQueueFn a_fn, RE::Actor* a_her, void* a_name, const RE::NiTransform* a_world)
        {
            __try {
                a_fn(a_her, a_name, a_world);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
        bool g_ppaQueueBroken = false;
        void ApplySpreads(RE::NiAVObject* a_root, float a_dt, bool a_restore)
        {
            if (S.spreadRoot != a_root) {
                if (a_restore) {   // her 3D was rebuilt: the old bones are gone with what we did to them
                    S.spreads.clear(), S.spreadRoot = nullptr;
                    return;
                }
                FindSpreads(a_root);
            }
            for (auto& sp : S.spreads) {
                const float want = a_restore ? 0.0f : sp.want;
                sp.now += (want - sp.now) * std::clamp(a_dt * 9.0f, 0.0f, 1.0f);
                if (a_restore) sp.now = 0.0f;
                auto* her = sp.now > 0.01f && !a_restore ? RE::TESForm::LookupByID<RE::Actor>(S.targetId) : nullptr;
                PpaQueueFn queue = her && !g_ppaQueueBroken ? PpaQueue() : nullptr;
                for (auto& m : sp.bones) {
                    m.node->local.translate = m.base + m.dir * (sp.reach * sp.now);
                    if (auto* parent = m.node->parent) {
                        const RE::NiPoint3 world = parent->world.translate + parent->world.rotate * (m.node->local.translate * parent->world.scale);
                        ShiftWorlds(m.node.get(), world - m.node->world.translate, 0);
                    }
                    if (queue && m.node->name.c_str()) {   // (PPA lays it last: over CBPC / SMP and its own closing)
                        auto*                 name = new std::string(m.node->name.c_str());
                        const RE::NiTransform w = m.node->world;
                        if (PpaQueueGuarded(queue, her, name, &w)) {
                            delete name;
                        } else {   // (the name is left alone: PPA may hold a part of it)
                            g_ppaQueueBroken = true, queue = nullptr;
                            logger::error("touch: the bone queue of PPA failed - her labia part by the bones alone from now on (PPA version not the one this was made for?)");
                        }
                    }
                }
                sp.want = std::max(0.0f, sp.want - a_dt * std::max(1.5f, sp.want * 3.0f));   // closes again unless the hand keeps at it
            }
        }

        // a bone put where its own place plus a world offset is - this frame's place shifted (its children with it) and
        // its own offset kept for the frames the animation leaves it alone; the same result however often it runs
        void ShiftWorlds(RE::NiAVObject* a_obj, const RE::NiPoint3& a_d, int a_depth = 0)
        {
            if (!a_obj || a_depth > 32) return;
            a_obj->world.translate += a_d;
            if (auto* node = a_obj->AsNode())
                for (auto& child : node->GetChildren())
                    if (child) ShiftWorlds(child.get(), a_d, a_depth + 1);
        }
        void ApplyButt(RE::NiAVObject* a_root, float a_dt, bool a_restore)
        {
            static const char* names[2] = { "NPC L Butt", "NPC R Butt" };
            if (S.buttRoot != a_root) {
                S.buttRoot = a_restore ? nullptr : a_root;
                for (std::size_t b = 0; b < 2; ++b) {
                    auto* n = a_restore ? nullptr : Bone(a_root, names[b]);
                    S.buttBone[b] = Moved{ RE::NiPointer<RE::NiAVObject>(n), n ? n->local.translate : RE::NiPoint3{}, {} };
                }
                if (a_restore) return;
            }
            for (std::size_t b = 0; b < 2; ++b) {
                auto& m = S.buttBone[b];
                if (!m.node) continue;
                if (a_restore) {
                    m.node->local.translate = m.base;
                    continue;
                }
                S.buttHold[b] = std::max(0.0f, S.buttHold[b] - a_dt);
                if (S.buttHold[b] <= 0.0f) S.buttWant[b] = {};
                S.buttNow[b] += (S.buttWant[b] - S.buttNow[b]) * std::clamp(a_dt * 12.0f, 0.0f, 1.0f);
                auto* parent = m.node->parent;
                if (!parent) continue;
                const float        ps = parent->world.scale > 1e-4f ? parent->world.scale : 1.0f;
                const RE::NiPoint3 local = m.base + (parent->world.rotate.Transpose() * S.buttNow[b]) * (1.0f / ps);
                m.node->local.translate = local;
                const RE::NiPoint3 world = parent->world.translate + parent->world.rotate * (local * ps);
                ShiftWorlds(m.node.get(), world - m.node->world.translate);
            }
        }

        // ------------------------------------------------------------------------------------------------ the bust camera
        RE::FreeCameraState* FreeState()
        {
            auto* pc = RE::PlayerCamera::GetSingleton();
            if (!pc || !pc->currentState || pc->currentState->id != RE::CameraState::kFree) return nullptr;
            return static_cast<RE::FreeCameraState*>(pc->currentState.get());
        }
        // Is this geometry his bare hands? Skin (the skin-tint shader) that is skinned to finger bones and to nothing of his
        // trunk - his skin's hands mesh, wherever it hangs under his 3D (the biped's hands slot may still name a glove he took off)
        bool IsBareHands(RE::BSGeometry* g)
        {
            auto& rt = g->GetGeometryRuntimeData();
            auto* shader = rt.shaderProperty.get();
            auto* skin = rt.skinInstance.get();
            if (!shader || !skin || !skin->skinData || !skin->bones) return false;
            if (shader->GetMaterialType() != RE::BSShaderMaterial::Type::kLighting) return false;
            auto* material = static_cast<RE::BSLightingShaderMaterialBase*>(shader->GetBaseMaterial());
            if (!material || material->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGenRGBTint) return false;
            bool fingers = false;
            const std::uint32_t n = skin->skinData->GetBoneCount();
            for (std::uint32_t i = 0; i < n; ++i) {
                auto* bone = skin->bones[i];
                if (!bone) continue;
                const std::string_view name = bone->name.c_str();
                if (name.find("Finger") != std::string_view::npos) fingers = true;
                if (name.find("Spine") != std::string_view::npos || name.find("Pelvis") != std::string_view::npos || name.find("Thigh") != std::string_view::npos ||
                    name.find("Head") != std::string_view::npos)
                    return false;
            }
            return fingers;
        }
        // his genitals: skin that is skinned to "Genitals" bones (a schlong mod's own mesh)
        bool IsPenis(RE::BSGeometry* g)
        {
            auto& rt = g->GetGeometryRuntimeData();
            auto* shader = rt.shaderProperty.get();
            auto* skin = rt.skinInstance.get();
            if (!shader || !skin || !skin->skinData || !skin->bones) return false;
            if (shader->GetMaterialType() != RE::BSShaderMaterial::Type::kLighting) return false;
            auto* material = static_cast<RE::BSLightingShaderMaterialBase*>(shader->GetBaseMaterial());
            if (!material || material->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGenRGBTint) return false;
            int                 genital = 0, other = 0;
            const std::uint32_t n = skin->skinData->GetBoneCount();
            for (std::uint32_t i = 0; i < n; ++i)
                if (auto* bone = skin->bones[i]) {
                    const std::string_view name = bone->name.c_str();
                    if (name.find("Genitals") != std::string_view::npos || name.find("Gen0") != std::string_view::npos || name.find("Scrotum") != std::string_view::npos) ++genital;
                    else ++other;
                }
            return genital >= 3 && other <= 4;   // (his body mesh has them too, among dozens of others)
        }
        void FindPenis(RE::NiAVObject* a_obj, std::vector<RE::NiPointer<RE::NiAVObject>>& a_out, int a_depth = 0)
        {
            if (!a_obj || a_depth > 48) return;
            if (auto* g = a_obj->AsGeometry()) {
                if (IsPenis(g)) a_out.emplace_back(a_obj);
                return;
            }
            if (auto* node = a_obj->AsNode())
                for (auto& child : node->GetChildren())
                    if (child) FindPenis(child.get(), a_out, a_depth + 1);
        }
        void FindHands(RE::NiAVObject* a_obj, std::vector<RE::NiPointer<RE::NiAVObject>>& a_out, int a_depth = 0)
        {
            if (!a_obj || a_depth > 48) return;
            if (auto* g = a_obj->AsGeometry()) {
                if (IsBareHands(g)) a_out.emplace_back(a_obj);
                return;
            }
            if (auto* node = a_obj->AsNode())
                for (auto& child : node->GetChildren())
                    if (child) FindHands(child.get(), a_out, a_depth + 1);
        }
        void HideBelow(RE::NiAVObject* a_obj, bool a_hide, int a_depth = 0)
        {
            if (!a_obj || a_depth > 48) return;
            if (a_obj->AsGeometry()) {
                const bool hands = std::find_if(S.handGeos.begin(), S.handGeos.end(), [&](const auto& p) { return p.get() == a_obj; }) != S.handGeos.end();
                const bool penis = std::find_if(S.penisGeos.begin(), S.penisGeos.end(), [&](const auto& p) { return p.get() == a_obj; }) != S.penisGeos.end();
                const bool cull = a_hide && !(hands && S.handOn) && !(penis && S.penisOn);
                const auto it = std::find_if(S.hidden.begin(), S.hidden.end(), [&](const auto& p) { return p.get() == a_obj; });
                if (cull && !a_obj->GetAppCulled()) {
                    a_obj->SetAppCulled(true);
                    if (it == S.hidden.end()) S.hidden.emplace_back(a_obj);
                } else if (!cull && it != S.hidden.end()) {
                    a_obj->SetAppCulled(false);   // (only what we hid ourselves)
                    S.hidden.erase(it);
                }
                return;
            }
            if (auto* node = a_obj->AsNode())
                for (auto& child : node->GetChildren())
                    if (child) HideBelow(child.get(), a_hide, a_depth + 1);
        }
        void HidePlayer(bool a_hide)
        {
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (!pl) return;
            if (auto* o = pl->Get3D(true)) o->SetAppCulled(a_hide);
            if (auto* third = pl->Get3D(false)) {
                third->SetAppCulled(false);
                S.penisGeos.clear();
                FindPenis(third, S.penisGeos);
                S.handGeos.clear();
                if (cfg.showHands) {
                    FindHands(third, S.handGeos);
                    if (S.handGeos.empty())   // no bare hands in his 3D: whatever is in the hands' place (a glove rather than no hand)
                        if (const auto& biped = pl->GetBiped(false))
                            if (auto& part = biped->objects[std::size_t(RE::BIPED_OBJECT::kHands)].partClone) {
                                const std::function<void(RE::NiAVObject*, int)> all = [&](RE::NiAVObject* o, int depth) {
                                    if (!o || depth > 16) return;
                                    if (o->AsGeometry()) return void(S.handGeos.emplace_back(o));
                                    if (auto* node = o->AsNode())
                                        for (auto& child : node->GetChildren())
                                            if (child) all(child.get(), depth + 1);
                                };
                                all(part.get(), 0);
                            }
                    if (a_hide && !S.handsLogged && S.age > 1.0f) {
                        S.handsLogged = true;
                        std::string names;
                        for (auto& g : S.handGeos) names += std::string(names.empty() ? "" : ", ") + "'" + g->name.c_str() + "'";
                        logger::info("touch: his hand is drawn from {}", names.empty() ? std::string("nothing (no hands mesh found)") : names);
                    }
                }
                HideBelow(third, a_hide);
            }
            if (!a_hide) {
                for (auto& o : S.hidden)
                    if (o) o->SetAppCulled(false);
                S.hidden.clear();
                S.handGeos.clear();
            }
            S.playerHidden = a_hide;
        }
        // his gloves off / on through the scripts: the game changes his hand's mesh only on that way
        void Gloves(RE::TESObjectARMO* a_gloves, bool a_off)
        {
            RE::Actor*   who = RE::PlayerCharacter::GetSingleton();
            RE::TESForm* item = a_gloves;
            if (who && item) CallScript("OnGloves", RE::MakeFunctionArguments(std::move(who), std::move(item), std::move(a_off)));
        }

        // ---- the hand on her
        // A zone's place in the world (its first bone she has)
        // her face's own frame: the root's way at the first look of the session, turned with her head since - her face's
        // zones (her lips, her chin, her cheeks) go with her head
        // her head bone's rest in her root's frame: what a skinned mesh of hers says (skin-to-bone of the head); the head as
        // it is now only when no mesh says (it may be turned toward him then: a talk turns it)
        bool BindHeadM(RE::NiAVObject* a_root, RE::NiAVObject* a_head, RE::NiMatrix3& a_out)
        {
            bool found = false;
            const std::function<void(RE::NiAVObject*, int)> each = [&](RE::NiAVObject* o, int depth) {
                if (!o || found || depth > 48) return;
                if (auto* g = o->AsGeometry()) {
                    auto* skin = g->GetGeometryRuntimeData().skinInstance.get();
                    if (skin && skin->skinData && skin->bones)
                        for (std::uint32_t i = 0; i < skin->skinData->bones; ++i)
                            if (skin->bones[i] == a_head) {
                                a_out = skin->skinData->boneData[i].skinToBone.rotate;
                                found = true;
                                return;
                            }
                    return;
                }
                if (auto* n = o->AsNode())
                    for (auto& c : n->GetChildren())
                        if (c) each(c.get(), depth + 1);
            };
            each(a_root, 0);
            return found;
        }
        RE::NiPoint3 HeadOff(RE::NiAVObject* a_head, RE::NiAVObject* a_root, const RE::NiPoint3& a_off)
        {
            if (!S.headMSet) {
                RE::NiMatrix3      m;
                const RE::NiPoint3 front = a_root->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                // (taken when her face so made looks her body's way within a wide turn; else the head as it is)
                if (BindHeadM(a_root, a_head, m) && (a_head->world.rotate * (m * RE::NiPoint3{ 0.0f, 1.0f, 0.0f })).Dot(front) > 0.2f) {
                    S.headM = m;
                    logger::info("touch: her face's frame from her skin's bind pose");
                } else {
                    S.headM = a_head->world.rotate.Transpose() * a_root->world.rotate;
                    logger::info("touch: her face's frame from her head as it is (no skin of hers names it)");
                }
                S.headMSet = true;
            }
            return a_head->world.rotate * (S.headM * a_off);
        }
        RE::NiPoint3 AnchorOff(const char* a_bone, RE::NiAVObject* a_b, RE::NiAVObject* a_root, const RE::NiPoint3& a_off)
        {
            return std::string_view(a_bone) == "NPC Head [Head]" ? HeadOff(a_b, a_root, a_off) : a_root->world.rotate * a_off;
        }
        // her face's forward (out of her mouth) and up
        bool FaceAxes(RE::NiAVObject* a_root, RE::NiPoint3& a_fwd, RE::NiPoint3& a_up)
        {
            auto* head = Bone(a_root, "NPC Head [Head]");
            if (!head) return false;
            a_fwd = HeadOff(head, a_root, { 0.0f, 1.0f, 0.0f }), a_up = HeadOff(head, a_root, { 0.0f, 0.0f, 1.0f });
            return a_fwd.Unitize() > 1e-4f && a_up.Unitize() > 1e-4f;
        }
        bool ZoneAt(const ZoneDef& z, RE::NiAVObject* a_root, RE::NiPoint3& a_at, float* a_radius = nullptr)
        {
            if (a_radius) *a_radius = z.radius * a_root->world.scale;
            if (std::string_view(z.id) == "cleavage" && a_root == S.snapRoot) {   // (the middle of her two breasts as they are)
                const auto l = S.snapped.find("breastL"), r = S.snapped.find("breastR");
                if (l != S.snapped.end() && r != S.snapped.end()) {
                    a_at = (l->second.at + r->second.at) * 0.5f;
                    return true;
                }
            }
            if (z.snap && a_root == S.snapRoot)
                if (auto it = S.snapped.find(z.id); it != S.snapped.end()) {
                    a_at = it->second.at;
                    if (a_radius) *a_radius = it->second.radius;
                    return true;
                }
            for (auto& an : z.anchors)
                if (auto* b = Bone(a_root, an.bone)) {
                    a_at = b->world.translate + AnchorOff(an.bone, b, a_root, an.off * a_root->world.scale);
                    return true;
                }
            return false;
        }
        bool Screen(const RE::NiPoint3& a_at, float& a_x, float& a_y)
        {
            auto* cam = RE::Main::WorldRootCamera();
            if (!cam) return false;
            const auto& rt = cam->GetRuntimeData();
            if (rt.worldToCam[3][0] * a_at.x + rt.worldToCam[3][1] * a_at.y + rt.worldToCam[3][2] * a_at.z + rt.worldToCam[3][3] <= 1e-3f) return false;
            float x = 0, y = 0, d = 0;
            if (!RE::NiCamera::WorldPtToScreenPt3(rt.worldToCam, cam->GetRuntimeData2().port, a_at, x, y, d, 1e-5f)) return false;
            a_x = x, a_y = 1.0f - y;
            return std::isfinite(a_x) && std::isfinite(a_y);
        }
        RE::NiMatrix3 Columns(const RE::NiPoint3& a, const RE::NiPoint3& b, const RE::NiPoint3& c)
        {
            RE::NiMatrix3 m;
            m.entry[0][0] = a.x, m.entry[1][0] = a.y, m.entry[2][0] = a.z;
            m.entry[0][1] = b.x, m.entry[1][1] = b.y, m.entry[2][1] = b.z;
            m.entry[0][2] = c.x, m.entry[1][2] = c.y, m.entry[2][2] = c.z;
            return m;
        }
        // every bone under a_obj turned about a_pivot and moved to a_to (their places of this frame: the game lays them anew)
        void MoveWorlds(RE::NiAVObject* a_obj, const RE::NiMatrix3& a_r, const RE::NiPoint3& a_pivot, const RE::NiPoint3& a_to, float a_scale, int a_depth = 0)
        {
            if (!a_obj || a_depth > 16) return;
            a_obj->world.translate = a_to + (a_r * (a_obj->world.translate - a_pivot)) * a_scale;
            a_obj->world.rotate = a_r * a_obj->world.rotate;
            a_obj->world.scale *= a_scale;
            if (auto* node = a_obj->AsNode())
                for (auto& child : node->GetChildren())
                    if (child) MoveWorlds(child.get(), a_r, a_pivot, a_to, a_scale, a_depth + 1);
        }
        // nothing of the hand is left out of the picture because the rest of him is elsewhere
        void DrawAlways(RE::NiAVObject* a_from, RE::NiAVObject* a_top)
        {
            for (auto* o = a_from; o; o = o->parent) {
                if (!o->GetFlags().any(RE::NiAVObject::Flag::kAlwaysDraw)) {
                    o->GetFlags().set(RE::NiAVObject::Flag::kAlwaysDraw);
                    S.drawn.emplace_back(o);
                }
                if (o == a_top) break;
            }
        }
        void BoundBelow(RE::NiAVObject* a_obj, const RE::NiPoint3& a_center, float a_radius, int a_depth = 0)
        {
            if (!a_obj || a_depth > 16) return;
            a_obj->worldBound.center = a_center, a_obj->worldBound.radius = a_radius;
            if (auto* node = a_obj->AsNode())
                for (auto& child : node->GetChildren())
                    if (child) BoundBelow(child.get(), a_center, a_radius, a_depth + 1);
        }
        void DrawAsBefore()
        {
            for (auto& o : S.drawn)
                if (o) o->GetFlags().reset(RE::NiAVObject::Flag::kAlwaysDraw);
            S.drawn.clear();
        }

        RE::NiMatrix3 AxisTurn(const RE::NiPoint3& a_axis, float a_degrees)
        {
            const float   r = a_degrees * 0.01745329f, c = std::cos(r), n = std::sin(r), t = 1.0f - c;
            const float   x = a_axis.x, y = a_axis.y, z = a_axis.z;
            RE::NiMatrix3 m;
            m.entry[0][0] = c + x * x * t, m.entry[0][1] = x * y * t - z * n, m.entry[0][2] = x * z * t + y * n;
            m.entry[1][0] = y * x * t + z * n, m.entry[1][1] = c + y * y * t, m.entry[1][2] = y * z * t - x * n;
            m.entry[2][0] = z * x * t - y * n, m.entry[2][1] = z * y * t + x * n, m.entry[2][2] = c + z * z * t;
            return m;
        }
        void TurnWorlds(RE::NiAVObject* a_obj, const RE::NiMatrix3& a_r, const RE::NiPoint3& a_pivot, int a_depth = 0)
        {
            if (!a_obj || a_depth > 16) return;
            a_obj->world.translate = a_pivot + a_r * (a_obj->world.translate - a_pivot);
            a_obj->world.rotate = a_r * a_obj->world.rotate;
            if (auto* node = a_obj->AsNode())
                for (auto& child : node->GetChildren())
                    if (child) TurnWorlds(child.get(), a_r, a_pivot, a_depth + 1);
        }

        // The hand's shapes: how far each joint of the four fingers closes toward the palm (degrees, base to tip), the thumb
        // brought across the palm and bent, the whole hand tipped fingers-first toward her skin, and what of it rests on the spot
        struct HandShape
        {
            float index[3], middle[3], others[3];
            float thumbAcross, thumbBend[3];
            float tip;     // degrees: 0 the palm lies on her, 90 the fingers point into her
            int   rest;    // 0 the palm's middle, 1 between the thumb's and the index finger's tips, 2 the index and middle fingers' tips
            float lift;    // the resting part this far off her skin (- = into her)
            bool  cradle;  // the chin's hold: the palm up under it, the fingers toward her
            bool  vee = false;   // the index and middle fingers apart (they part her)
            float turn = 0.0f;   // degrees: the hand turned on her skin - 0 the forearm at 6 o'clock, 45 at half past four (a right hand)
            bool  roll = false;  // turned a quarter about its fingers: the thumb's side to the camera
            bool  together = false;   // the index and middle fingers pressed together
        };
        const HandShape kFlat{ { 4, 5, 4 }, { 4, 5, 4 }, { 6, 6, 5 }, 0, { 0, 4, 0 }, 0, 0, 0.0f, false };
        const HandShape kRub{ { 6, 10, 8 }, { 4, 8, 6 }, { 30, 40, 26 }, 14, { 10, 12, 6 }, 0, 2, 0.0f, false };   // under her, the two fingers along her
        const HandShape kCup{ { 26, 30, 22 }, { 28, 32, 24 }, { 32, 34, 26 }, 22, { 18, 18, 10 }, 12, 0, -0.2f, false };
        const HandShape kPinch{ { 38, 58, 32 }, { 72, 86, 60 }, { 78, 90, 64 }, 38, { 22, 30, 18 }, 55, 1, 0.1f, false };
        // rest: 0 the palm, 1 thumb + index tips, 2 index + middle tips, 3 the middle tip, 4 the index tip, 5 the thumb tip
        const HandShape kPoint{ { 2, 4, 3 }, { 62, 80, 56 }, { 70, 86, 60 }, 34, { 26, 30, 18 }, 38, 4, 0.1f, false, false, 45.0f };   // a pointing index finger
        const HandShape kNipPull{ { 38, 58, 32 }, { 72, 86, 60 }, { 78, 90, 64 }, 38, { 22, 30, 18 }, 40, 1, 0.1f, false, false, 45.0f, true };
        const HandShape kBelly{ { 4, 5, 4 }, { 4, 5, 4 }, { 6, 6, 5 }, 0, { 0, 4, 0 }, 0, 0, 0.0f, false, false, 75.0f };
        const HandShape kThumb{ { 8, 10, 6 }, { 10, 12, 8 }, { 14, 16, 10 }, 0, { 4, 6, 4 }, 0, 5, 0.0f, false };   // an open hand, its thumb on her: it parts her
        const HandShape kOneFinger{ { 70, 84, 58 }, { 0, 0, 0 }, { 78, 90, 62 }, 30, { 28, 32, 18 }, 80, 3, -1.0f, false };   // the middle finger alone
        const HandShape kVee{ { 4, 6, 4 }, { 4, 6, 4 }, { 70, 84, 58 }, 26, { 22, 26, 14 }, 0, 2, 0.0f, false, true };
        const HandShape kIndexOne{ { 0, 0, 0 }, { 72, 86, 60 }, { 78, 90, 64 }, 30, { 28, 32, 18 }, 80, 4, 0.0f, false };   // the index finger alone
        const HandShape kTwoFingers{ { 0, 2, 2 }, { 0, 2, 2 }, { 80, 92, 64 }, 30, { 30, 34, 20 }, 80, 2, -1.0f, false };
        const HandShape kTwoTogether = [] {
            HandShape h = kTwoFingers;
            h.together = true;
            return h;
        }();
        const HandShape kChin{ { 30, 34, 22 }, { 40, 40, 28 }, { 52, 48, 34 }, 30, { 14, 16, 10 }, 0, 1, 0.0f, true };

        // The player's right hand set down where the cursor touches her: everything below his elbow (the bones his hand mesh
        // is skinned to) is turned and moved as one piece, its fingers then closed into a shape. It rides her skin as it is
        // drawn (the poser's Surface.h): the spot is the skin under the cursor, the palm faces along the skin's own normal
        // there - so it tilts over her curves as it moves and never sinks in. His left arm's bones shrink into that spot, so the
        // other hand of the same mesh never shows. Without her skin (the hand system off, a fault): the zone's place and the view's way.
        // a steady bone for a zone: what the hand's place is kept in (never a bone her physics shake)
        RE::NiAVObject* SteadyBone(const ZoneDef& z, RE::NiAVObject* a_root)
        {
            const std::string_view id = z.id;
            const char*            name = z.face > 0                                       ? "NPC Head [Head]" :
                                          id.starts_with("breast") || id.starts_with("nipple") ? "NPC Spine2 [Spn2]" :
                                          id == "belly"                                    ? "NPC Spine1 [Spn1]" :
                                                                                             "NPC Pelvis [Pelv]";
            auto* b = Bone(a_root, name);
            return b ? b : a_root;
        }
        RE::NiPoint3 ToLocal(const RE::NiAVObject* b, const RE::NiPoint3& p) { return (b->world.rotate.Transpose() * (p - b->world.translate)) * (1.0f / std::max(b->world.scale, 1e-4f)); }
        RE::NiPoint3 ToWorld(const RE::NiAVObject* b, const RE::NiPoint3& p) { return b->world.translate + b->world.rotate * (p * b->world.scale); }
        RE::NiPoint3 DirLocal(const RE::NiAVObject* b, const RE::NiPoint3& d) { return b->world.rotate.Transpose() * d; }
        RE::NiPoint3 DirWorld(const RE::NiAVObject* b, const RE::NiPoint3& d) { return b->world.rotate * d; }

        // One of his hands set down: everything below that elbow turned so its fingers / palm point as asked, the fingers
        // shaped, and the part of it that rests moved to a_goal. a_scratch bends the index and middle fingers further (0 .. 1).
        // a_measure: its joints are measured against her skin - fingers inside her open (or, a_bendAway, bend further: under her
        // that takes them out of her), kept in S.fingerOpen; a_palmMove gets how far the palm should move along her skin's normal
        bool SetHand(RE::NiAVObject* a_mine, bool a_right, const RE::NiPoint3& a_fingers, const RE::NiPoint3& a_palm, const HandShape& a_shape,
            const RE::NiPoint3& a_goal, bool a_measure, float* a_palmMove, float a_scratch = 0.0f, bool a_bendAway = false, float a_grab = 0.0f, bool a_wrap = false)
        {
            const char  c = a_right ? 'R' : 'L';
            const float mirror = a_right ? 1.0f : -1.0f;
            const float ms = a_mine->world.scale;
            const auto  finger = [&](int a_finger, int a_joint) {
                return Bone(a_mine, std::format("NPC {} Finger{}{} [{}F{}{}]", c, a_finger, a_joint, c, a_finger, a_joint).c_str());
            };
            auto* forearm = Bone(a_mine, std::format("NPC {} Forearm [{}Lar]", c, c).c_str());
            auto* hand = Bone(a_mine, std::format("NPC {} Hand [{}Hnd]", c, c).c_str());
            auto* middle = finger(2, 0);
            auto* thumb = finger(0, 0);
            if (!forearm || !hand || !middle || !thumb) return false;
            const RE::NiPoint3& fingers = a_fingers;
            const RE::NiPoint3& palm = a_palm;
            const RE::NiPoint3  side = fingers.Cross(palm);

            // his hand as it is: fingers' way, the palm's way (a right hand: thumb x fingers; a left hand the other way)
            RE::NiPoint3 f = middle->world.translate - hand->world.translate;
            RE::NiPoint3 t = thumb->world.translate - hand->world.translate;
            if (f.Unitize() < 1e-4f) return false;
            RE::NiPoint3 was = t.Cross(f) * mirror;
            was = was - f * was.Dot(f);
            if (was.Unitize() < 1e-4f) return false;
            TurnWorlds(forearm, Columns(fingers, palm, side) * Columns(f, was, f.Cross(was)).Transpose(), hand->world.translate);

            // its fingers: each finger's first two bones are pointed where the shape bends them (whatever the animation had made
            // of them), its last bent on; the thumb comes across (about the fingers' way) and bends
            const auto aim = [&](RE::NiAVObject* a_bone, RE::NiAVObject* a_next, float a_degrees, bool a_exact = false) {
                if (!a_bone || !a_next) return;
                RE::NiPoint3 now = a_next->world.translate - a_bone->world.translate;
                if (now.Unitize() < 1e-4f) return;
                const float        r = a_degrees * 0.01745329f;
                const RE::NiPoint3 to = fingers * std::cos(r) + palm * std::sin(r);
                RE::NiPoint3       flat = a_exact ? now : now - side * now.Dot(side);   // (the sideways spread the finger has is kept: only its bend is set; a pointing finger exactly)
                if (flat.Unitize() < 1e-4f) return;
                RE::NiPoint3 axis = flat.Cross(to);
                const float  sine = axis.Unitize();
                if (sine < 1e-5f) return;
                TurnWorlds(a_bone, AxisTurn(axis, std::atan2(sine, flat.Dot(to)) * 57.29578f), a_bone->world.translate);
            };
            for (int n = 1; n <= 4; ++n) {
                const float* curl = n == 1 ? a_shape.index : n == 2 ? a_shape.middle : a_shape.others;
                const float  more = n <= 2 ? a_scratch * 38.0f : 0.0f;                      // (the two fingers bent to scratch)
                const float  grab = a_grab * 36.0f;   // (closed on her breast: the fingers go into it)
                const float  open = a_grab > 0.05f ? 0.0f : S.fingerOpen[std::size_t(n)] * (a_bendAway ? -1.0f : 1.0f);
                const bool   exact = (a_shape.rest == 3 && n == 2) || (a_shape.rest == 4 && n == 1);   // (the finger that points: straight on)
                aim(finger(n, 0), finger(n, 1), curl[0] - open + more * 0.4f + grab * 0.5f, exact);
                aim(finger(n, 1), finger(n, 2), curl[0] + curl[1] - open * 1.6f + more * 1.2f + grab * 1.2f, exact);
                if (auto* last = finger(n, 2); last && curl[2] + more + grab != 0.0f) TurnWorlds(last, AxisTurn(side, curl[2] + more * 0.6f + grab * 0.5f), last->world.translate);
            }
            if (a_shape.together) {   // the two fingers pressed together
                if (auto* b1 = finger(1, 0)) TurnWorlds(b1, AxisTurn(palm, -6.0f * mirror), b1->world.translate);
                if (auto* b2 = finger(2, 0)) TurnWorlds(b2, AxisTurn(palm, 6.0f * mirror), b2->world.translate);
            }
            if (a_shape.vee) {   // the two fingers apart
                if (auto* b1 = finger(1, 0)) TurnWorlds(b1, AxisTurn(palm, 13.0f * mirror), b1->world.translate);
                if (auto* b2 = finger(2, 0)) TurnWorlds(b2, AxisTurn(palm, -13.0f * mirror), b2->world.translate);
            }
            if (auto* t0 = finger(0, 0); t0 && a_shape.thumbAcross != 0.0f) TurnWorlds(t0, AxisTurn(fingers, -a_shape.thumbAcross * mirror), t0->world.translate);
            for (int q = 0; q < 3; ++q)
                if (auto* bone = finger(0, q); bone && a_shape.thumbBend[q] != 0.0f) TurnWorlds(bone, AxisTurn(palm, a_shape.thumbBend[q] * mirror), bone->world.translate);

            const auto tip = [&](int a_finger) {
                auto* last = finger(a_finger, 2);
                auto* before = finger(a_finger, 1);
                if (!last || !before) return hand->world.translate;
                RE::NiPoint3 way = last->world.translate - before->world.translate;
                way.Unitize();
                return last->world.translate + way * (1.3f * ms);
            };
            const RE::NiPoint3 rest = a_shape.rest == 1 ? (tip(0) + tip(1)) * 0.5f :
                                      a_shape.rest == 2 ? (tip(1) + tip(2)) * 0.5f :
                                      a_shape.rest == 3 ? tip(2) :
                                      a_shape.rest == 4 ? tip(1) :
                                      a_shape.rest == 5 ? tip(0) :
                                                          hand->world.translate + fingers * (cfg.handPalm * ms);
            ShiftWorlds(forearm, a_goal - rest);

            if (a_measure) {
                std::vector<float> pts;
                const auto         add = [&](const RE::NiPoint3& p) { pts.push_back(p.x), pts.push_back(p.y), pts.push_back(p.z); };
                for (int n = 1; n <= 4; ++n) {   // 0 .. 11: each finger's two outer joints and its tip
                    for (int q = 1; q < 3; ++q) add(finger(n, q) ? finger(n, q)->world.translate : hand->world.translate);
                    add(tip(n));
                }
                add(hand->world.translate);      // 12 ..: the palm
                for (int n = 1; n <= 4; ++n) add(finger(n, 0) ? finger(n, 0)->world.translate : hand->world.translate);
                add(hand->world.translate + fingers * (cfg.handPalm * ms));
                std::vector<float> depth(pts.size() / 3, 1e9f);
                if (Bridge::SkinDepths(S.targetId, pts.data(), int(depth.size()), depth.data())) {
                    const float room = 0.6f * ms;
                    for (int n = 1; n <= 4; ++n) {
                        const bool touching = (a_shape.rest == 1 && n == 1) || (a_shape.rest == 2 && (n == 1 || n == 2)) || (a_shape.rest == 3 && n == 2) ||
                                              (a_shape.rest == 4 && n == 1);
                        auto*      base = finger(n, 0);
                        if (touching || !base) continue;
                        const std::size_t at3 = std::size_t(n - 1) * 3;
                        const float       least = std::min({ depth[at3], depth[at3 + 1], depth[at3 + 2] });
                        if (least > 1e8f) continue;
                        const float length = std::max((tip(n) - base->world.translate).Length(), 1.0f);
                        float&      open = S.fingerOpen[std::size_t(n)];
                        // (a little a frame: it gives way, it never jumps)
                        if (least < room) open = std::min(open + std::clamp((room - least) / length, 0.0f, 0.25f) * 57.29578f * 0.5f, a_bendAway ? 60.0f : 80.0f);
                        else if (least > room + 0.6f * ms) open = std::max(a_wrap ? -38.0f : 0.0f, open - (a_wrap ? 2.5f : 1.5f));   // (wrapping: they close onto her)
                    }
                    float palmLeast = 1e9f;
                    for (std::size_t i = 12; i < depth.size(); ++i) palmLeast = std::min(palmLeast, depth[i]);
                    if (a_palmMove && palmLeast < 1e8f) {
                        float move = 0.9f * ms - palmLeast;                       // + out of her, - onto her
                        if (a_shape.rest != 0 && move < 0.0f) move = 0.0f;        // (resting on its fingertips: never pulled in)
                        *a_palmMove = move;
                    }
                }
            }
            return true;
        }

        // The player's hand on her. Everything below his elbow (the bones his hand mesh is skinned to) is turned and moved as
        // one piece and its fingers shaped (SetHand).
        //   A rub: the press picks her skin under the cursor; the mouse then walks the hand over her skin near there. Its place
        //     is kept in a steady bone's space and her skin is asked only while the mouse moves - nothing of her is moved.
        //   A pull (a breast, a nipple): the hand doesn't walk - it holds the breast's tip, found on her mesh every frame and
        //     eased, while the mouse pulls the breast.
        //   Between her legs: a hand of its own way (the palm up from her front / from behind her), moved to and fro by the mouse.
        void PlaceGem(RE::NiAVObject* a_herRoot, const RE::NiPoint3& a_tip, const RE::NiPoint3& a_way, const RE::NiPoint3& a_palm);   // (below)
        float GemSize(RE::FormID a_id);   // (below)
        float GemLength(RE::NiAVObject* a_herRoot, RE::FormID a_id);   // (below)
        void PlaceHand(RE::NiAVObject* a_herRoot, float a_dt)
        {
            S.handOn = false;
            S.moveHold = std::max(0.0f, S.moveHold - a_dt);
            auto* pl = RE::PlayerCharacter::GetSingleton();
            auto* mine = pl ? pl->Get3D(false) : nullptr;
            auto* cam = RE::Main::WorldRootCamera();
            const ZoneDef* z = ZoneById(S.handZone);
            if (!cfg.showHands || !cfg.hidePlayer || S.poseMode || S.stimHold <= 0.0f || !mine || !cam || !z || ShaftTool()) {
                S.handAtSet = false, S.handPush = 0.0f, S.walkOn = false, S.gripSet = false;
                if (!ShaftTool()) S.walkX = S.walkY = 0.0f;
                S.handAlong = {};
                S.fingerOpen.fill(0.0f);
                return;
            }
            // which hand: what is on her left is on the right of the picture - his right hand; on her right, his left (from behind
            // her the other way round); her middle, his right. Chosen when the hand comes down, kept while it stays
            if (!S.handAtSet) {
                const std::string_view id = z->id;
                const bool             herLeft = id.ends_with("L"), herRight = id.ends_with("R");
                S.handRight = herLeft ? true : herRight ? false : true;   // (as from before her, wherever the camera is)
            }
            const float mirror = S.handRight ? 1.0f : -1.0f;
            RE::NiPoint3 at;
            float        zr = 0.0f, ax = 0, ay = 0;
            if (!ZoneAt(*z, a_herRoot, at, &zr) || !Screen(at, ax, ay)) return;
            const float k = a_herRoot->world.scale;
            auto*       steady = SteadyBone(*z, a_herRoot);
            // between her legs everything is laid out in her pelvis' own frame: the hand turns with her
            const RE::NiMatrix3 hf = z->opening ? steady->world.rotate : a_herRoot->world.rotate;
            const RE::NiPoint3  hUp = hf * RE::NiPoint3{ 0.0f, 0.0f, 1.0f }, hFront = hf * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };

            // what a step in the world does on the screen there (in screen heights), turned round: the step for a move on screen
            const auto  size = RE::BSGraphics::Renderer::GetScreenSize();
            const float aspect = size.height > 0 ? float(size.width) / float(size.height) : 16.0f / 9.0f;
            float       j[2][3]{};
            const RE::NiPoint3 axes[3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
            for (int i = 0; i < 3; ++i) {
                float x = 0, y = 0;
                if (!Screen(at + axes[i] * 2.0f, x, y)) return;
                j[0][i] = (x - ax) * aspect / 2.0f, j[1][i] = (y - ay) / 2.0f;
            }
            const float a = j[0][0] * j[0][0] + j[0][1] * j[0][1] + j[0][2] * j[0][2];
            const float b = j[0][0] * j[1][0] + j[0][1] * j[1][1] + j[0][2] * j[1][2];
            const float d = j[1][0] * j[1][0] + j[1][1] * j[1][1] + j[1][2] * j[1][2];
            const float det = a * d - b * b;
            if (std::fabs(det) < 1e-12f) return;
            const auto world = [&](float sx, float sy) {   // the smallest step in the world that moves (sx, sy) on the screen
                const float u = (d * sx - b * sy) / det, v = (a * sy - b * sx) / det;
                return RE::NiPoint3{ j[0][0] * u + j[1][0] * v, j[0][1] * u + j[1][1] * v, j[0][2] * u + j[1][2] * v };
            };
            RE::NiPoint3 view = at - cam->world.translate;   // the way the camera looks at the spot (only to walk the hand)
            if (view.Unitize() < 1.0f) return;
            // as if seen from before her (from behind her at her buttocks / anus): how the hand is set down never follows the camera
            const bool         fromBack = std::string_view(z->id).starts_with("butt") || std::string_view(z->id) == "anus";
            const RE::NiPoint3 look = a_herRoot->world.rotate * RE::NiPoint3{ 0.0f, fromBack ? 1.0f : -1.0f, 0.0f };
            RE::NiPoint3 up = world(0.0f, -1.0f), right = world(1.0f, 0.0f);
            if (up.Unitize() < 1e-6f || right.Unitize() < 1e-6f) return;
            // the hand's own turn: as seen from before her, wherever the camera is (her up; her left is the picture's right)
            const RE::NiPoint3 fUp = a_herRoot->world.rotate * RE::NiPoint3{ 0.0f, 0.0f, 1.0f }, fRight = a_herRoot->world.rotate * RE::NiPoint3{ -1.0f, 0.0f, 0.0f };

            const bool crotch = z->opening;
            const bool inside = crotch && S.handKind == "insert";
            const bool parting = crotch && S.handKind == "spread";
            const bool nipple = std::string_view(z->id).starts_with("nipple");
            const bool grip = z->breast >= 0 && (S.handKind == "grope" || S.handKind == "pinch");   // a pull: the hand holds the tip
            const bool nipRub = nipple && !grip;                                                     // a nipple's rub: the fingertip circles its tip
            const bool mouthIn = z->face == 1;                                                       // two fingers in her mouth
            const bool pat = z->face == 5;
            const bool butt = std::string_view(z->id).starts_with("butt");
            RE::NiPoint3 spot, out;
            bool         measure = false;
            S.handFresh = std::max(0.0f, S.handFresh - a_dt);
            if (crotch) {
                // (its own bone moves with her physics and with the parting we do: the spot is kept in her pelvis' space from the
                // press on; going in, the spot is her opening - between the two bones that part her, behind her clitoris)
                if (!S.handAtSet) {
                    RE::NiPoint3 open = at;
                    if (std::string_view(z->id) == "vagina") {
                        auto* l = Bone(a_herRoot, "NPC L Pussy02");
                        auto* r = Bone(a_herRoot, "NPC R Pussy02");
                        const RE::NiPoint3 back = hFront * -1.0f;
                        if (inside) open = l && r ? (l->world.translate + r->world.translate) * 0.5f + back * (0.6f * k) : at + back * (2.2f * k);
                    }
                    RE::NiPoint3 entry, wayIn;
                    if (inside && PpaEntry(z->id, a_herRoot, entry, wayIn)) open = entry;   // (where PPA has her entrance)
                    S.crotchL = ToLocal(steady, open);
                }
                spot = ToWorld(steady, S.crotchL), out = hUp * -1.0f;
                S.walkOn = false;
                measure = !inside && !parting && (std::fabs(S.walkX) + std::fabs(S.walkY) > 1e-6f || S.handFresh > 0.0f);   // (the ring and little finger give way)
                if (inside || parting) S.fingerOpen.fill(0.0f);   // (a finger in her stays straight)
                if (inside && cfg.bones)   // (a finger in her keeps her open, still or moving)
                    for (auto& sp : S.spreads)
                        if (sp.zone == z->id) {
                            const PpaHole* hole = PpaOf(z->id);
                            if (std::string_view(z->id) != "vagina")   // (her vagina: VaginaOpening)
                                sp.want = std::max(sp.want, hole ? std::clamp(0.65f / hole->scaleMax, 0.05f, 1.0f) : 0.4f);
                        }
                S.walkX = S.walkY = 0.0f;
                if (!S.handAtSet) S.handFresh = 0.35f, S.fingerOpen.fill(0.0f);
            } else if (grip) {
                // the breast's tip as it is on her mesh this frame (the held zone is looked up every frame), eased: the breast is
                // pulled under the hand and the hand goes with it; the mouse doesn't move the hand itself
                RE::NiPoint3 tipAt = at, tipOut = look * -1.0f;
                if (auto it = S.snapped.find(z->id); it != S.snapped.end()) tipAt = it->second.tip, tipOut = it->second.out;
                // (only while the mouse moves: what her physics do to the breast under the hand - its push - is not chased)
                // (her mesh is not followed: the hand goes where the mouse pulls - as far as her breast is asked to go - and
                // her breast / nipple comes after it)
                if (!S.gripSet) S.gripL = ToLocal(steady, tipAt), S.gripOutL = DirLocal(steady, tipOut), S.gripSet = true;
                S.gripOut = DirWorld(steady, S.gripOutL);
                {
                    const std::size_t b = std::size_t(z->breast);
                    const auto&       ask = S.breast[b];
                    const float       outSign = (b == 0 ? 1.0f : -1.0f) * (S.viewFront ? 1.0f : -1.0f);
                    float             rb = 5.0f * k;   // (her breast's size: a small breast, a hand that stays closer)
                    if (auto it = S.snapped.find(b == 0 ? "breastL" : "breastR"); it != S.snapped.end()) rb = it->second.radius;
                    const float       range = rb * (nipple ? 0.35f : 0.5f);
                    const float       liftRange = range * (ask.lift > 0.0f ? 2.0f : 1.5f), sideRange = range * 1.6f;   // (as far as the poser now pulls her breast)
                    S.gripAt = ToWorld(steady, S.gripL) + right * (ask.side * outSign * sideRange) + up * (ask.lift * liftRange) +
                               S.gripOut * ((nipple ? S.nipPull * 1.3f : S.breastPull * 0.8f) * k);
                }
                spot = S.gripAt, out = S.gripOut;
                S.walkOn = false, S.walkX = S.walkY = 0.0f;
                S.fingerOpen.fill(0.0f), S.handPush = 0.0f;
            } else if (mouthIn) {
                if (!S.handAtSet) S.crotchL = ToLocal(steady, at);
                spot = ToWorld(steady, S.crotchL), out = look * -1.0f;
                S.walkOn = false, S.walkX = S.walkY = 0.0f;
                S.fingerOpen.fill(0.0f);
            } else if (nipRub) {
                RE::NiPoint3 tipAt = at, tipOut = look * -1.0f;
                if (auto it = S.snapped.find(z->id); it != S.snapped.end()) tipAt = it->second.tip, tipOut = it->second.out;
                if (!S.nipSet) S.gripL = ToLocal(steady, tipAt), S.gripOutL = DirLocal(steady, tipOut), S.nipSet = true, S.nipX = S.nipY = 0.0f;   // (her mesh is not followed)
                out = DirWorld(steady, S.gripOutL);
                S.nipX += S.walkX * 60.0f * k, S.nipY += S.walkY * 60.0f * k;
                if (const float len = std::hypot(S.nipX, S.nipY); len > 1.0f * k) S.nipX *= 1.0f * k / len, S.nipY *= 1.0f * k / len;
                RE::NiPoint3 r = right - out * right.Dot(out), u = up - out * up.Dot(out);
                r.Unitize(), u.Unitize();
                spot = ToWorld(steady, S.gripL) + r * S.nipX - u * S.nipY;
                S.walkOn = false, S.walkX = S.walkY = 0.0f;
                S.fingerOpen.fill(0.0f), S.handPush = 0.0f;
            } else if (!S.walkOn) {
                // the press: her skin under the cursor (without it: the zone's place, facing the camera); on a breast always
                // the same place - under it, where the hand lies well
                const float seed[3] = { at.x, at.y, at.z };
                float       hitP[3]{}, hitN[3]{};
                bool        fixed = false;
                if (z->breast >= 0 && !nipple)
                    if (auto it = S.snapped.find(z->id); it != S.snapped.end()) {
                        const RE::NiPoint3 q3 = it->second.at - steady->world.rotate * RE::NiPoint3{ 0.0f, 0.0f, zr * 0.55f };
                        const float        q[3] = { q3.x, q3.y, q3.z };
                        fixed = Bridge::SkinNearest(S.targetId, q, 7.0f * k, hitP, hitN);
                    }
                if (fixed) {
                    spot = { hitP[0], hitP[1], hitP[2] };
                    out = { hitN[0], hitN[1], hitN[2] };
                    if (out.Dot(look) > 0.3f) out = look * -1.0f;
                } else if (Bridge::SkinUnder(S.targetId, S.cursorX, S.cursorY, seed, zr * 1.6f + 8.0f * k, hitP, hitN)) {
                    spot = { hitP[0], hitP[1], hitP[2] };
                    out = { hitN[0], hitN[1], hitN[2] };
                    if (butt) {   // (lower on her buttock)
                        const float q[3] = { hitP[0], hitP[1], hitP[2] + 1.5f * k };
                        float       p2[3]{}, n2[3]{};
                        if (Bridge::SkinNearest(S.targetId, q, 6.0f * k, p2, n2)) spot = { p2[0], p2[1], p2[2] }, out = { n2[0], n2[1], n2[2] };
                    }
                    if (out.Dot(look) > 0.3f) out = look * -1.0f;   // (never a normal that faces away from where she is seen from)
                } else {
                    RE::NiPoint3 slide = world((S.cursorX - ax) * aspect, S.cursorY - ay);
                    if (const float len = slide.Length(); len > zr * 1.3f) slide = slide * (zr * 1.3f / len);
                    spot = at + slide, out = look * -1.0f;
                }
                RE::NiPoint3 r = right - out * right.Dot(out);
                if (r.Unitize() < 1e-4f) r = right;
                RE::NiPoint3 u = out.Cross(r) * -1.0f;
                if (u.Dot(up) < 0.0f) u = u * -1.0f;
                S.walkOn = true, S.walkX = S.walkY = 0.0f, S.walkScale = world(1.0f, 0.0f).Length();
                S.walkLAt = ToLocal(steady, spot), S.walkLOut = DirLocal(steady, out), S.walkLRight = DirLocal(steady, r), S.walkLUp = DirLocal(steady, u);
                S.walkLStart = S.walkLAt;
                S.handNormal = out, S.handPush = 0.0f, S.handFresh = 0.35f;
                S.fingerOpen.fill(0.0f);
                measure = true;
            } else {
                // where it was, in her steady bone's space: it goes with her. The mouse's travel since the last frame is walked
                // along her skin - a step in the hand's own right / up there, then the skin nearest where that leads; never far
                // from where it was pressed, never onto her face from her hair
                RE::NiPoint3 p = ToWorld(steady, S.walkLAt), n = DirWorld(steady, S.walkLOut), r = DirWorld(steady, S.walkLRight), u = DirWorld(steady, S.walkLUp);
                const float  take = std::clamp(a_dt * 12.0f, 0.0f, 1.0f);   // (a part of what is left each frame: the hand glides)
                const float  mx = S.walkX * take, my = S.walkY * take;
                S.walkX -= mx, S.walkY -= my;
                if (std::fabs(mx) + std::fabs(my) > 1e-6f) {
                    RE::NiPoint3 middle3 = ToWorld(steady, S.walkLStart);
                    const float  reach = z->breast >= 0 && !nipple ? std::max(zr * 1.8f, 10.0f * k) :   // (round her breast to its side)
                                                                             std::min(z->walk > 0.0f ? z->walk * k : zr * 1.3f, cfg.handRange * k);
                    const auto skinAt = [&](const RE::NiPoint3& a_q, RE::NiPoint3& a_p, RE::NiPoint3& a_n) {
                        const float q[3] = { a_q.x, a_q.y, a_q.z };
                        float       pp[3]{}, nn[3]{};
                        if (!Bridge::SkinNearest(S.targetId, q, 7.0f * k, pp, nn)) return false;
                        a_p = { pp[0], pp[1], pp[2] }, a_n = { nn[0], nn[1], nn[2] };
                        return true;
                    };
                    RE::NiPoint3 to = p + (r * mx - u * my) * S.walkScale, np, nn;
                    bool         ok = skinAt(to, np, nn);
                    if (ok) {
                        RE::NiPoint3 off = np - middle3;
                        if (const float len = off.Length(); len > reach) ok = skinAt(middle3 + off * (reach / len), np, nn);
                    }
                    if (ok && z->breast >= 0 && !nipple) {   // a breast's hand stays on its own side of her chest
                        const float lateral = (np - steady->world.translate).Dot(a_herRoot->world.rotate * RE::NiPoint3{ 1.0f, 0.0f, 0.0f });
                        if (z->breast == 0 ? lateral > -1.0f * k : lateral < 1.0f * k) ok = false;
                    }
                    if (ok && z->face == 5) {   // a pat stays on her hair: not down over her face
                        RE::NiPoint3 d3 = np - (at - RE::NiPoint3{ 0.0f, 0.0f, 4.0f * k });
                        d3.Unitize();
                        const RE::NiPoint3 front = a_herRoot->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                        if (d3.Dot(front) > 0.55f && d3.z < 0.55f) ok = false;
                    }
                    if (ok) {
                        p = np, n = nn;
                        r = r - n * r.Dot(n);   // its right / up go with it over the surface
                        if (r.Unitize() < 1e-4f) r = n.Cross(u);
                        u = u - n * u.Dot(n) - r * u.Dot(r);
                        if (u.Unitize() < 1e-4f) u = r.Cross(n);
                        S.walkLAt = ToLocal(steady, p), S.walkLOut = DirLocal(steady, n), S.walkLRight = DirLocal(steady, r), S.walkLUp = DirLocal(steady, u);
                    }
                    measure = true;   // (her skin is asked while the hand moves)
                }
                spot = p, out = n;
            }
            if (pat)
                if (auto* head = Bone(a_herRoot, "NPC Head [Head]")) {
                    RE::NiPoint3 round = spot - (head->world.translate + a_herRoot->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 4.0f } * k);
                    if (round.Unitize() > 1e-4f) out = round;
                    measure = true;   // (its fingers close onto her head every frame)
                }
            if (S.handFresh > 0.0f && !grip && !nipRub && !inside && !parting && !mouthIn) measure = true;
            S.measured = measure;
            if (S.handNormal.SqrLength() < 0.5f) S.handNormal = out;
            S.handNormal += (out - S.handNormal) * std::clamp(a_dt * 8.0f, 0.0f, 1.0f);
            if (S.handNormal.Unitize() < 1e-4f) S.handNormal = out;
            out = S.handNormal;

            const HandShape& shape = z->face == 2                             ? kChin :
                                     mouthIn                                  ? kIndexOne :
                                     inside                                   ? (S.tool == "gem" && S.gemOutMode ? kTwoTogether : kOneFinger) :
                                     parting                                  ? kThumb :
                                     crotch                                   ? kRub :
                                     nipple && S.handKind == "pinch"          ? kNipPull :
                                     nipple                                   ? kPoint :
                                     S.handKind == "pinch"                    ? kPinch :
                                     S.handKind == "grope"                    ? kCup :
                                     std::string_view(z->id) == "belly"       ? kBelly :
                                                                                kFlat;
            // the hand's frame: its fingers' way, its palm's way
            RE::NiPoint3 fingers, palm, sway;
            RE::NiPoint3 across = hf * RE::NiPoint3{ 1.0f, 0.0f, 0.0f };
            if (mouthIn) {        // her index finger into her mouth along her face, the palm down; at her lips' middle, not above it
                RE::NiPoint3 fwd, fup;
                if (!FaceAxes(a_herRoot, fwd, fup)) return;
                // along an arc: the fingertip up outside her mouth, down as it goes in
                const float t = S.rubPos * 0.5f + 0.5f, a = (25.0f - 37.0f * t) * 0.01745329f;
                spot = spot - fup * (0.5f * k);
                fingers = fwd * -std::cos(a) + fup * std::sin(a);
                palm = fup * -std::cos(a) - fwd * std::sin(a);
                S.mouthFinger = (-3.0f + (S.rubPos * 0.5f + 0.5f) * 7.5f) * k;
                sway = fingers * S.mouthFinger;
            } else if (shape.cradle) {   // her chin: the palm up under it, the fingers toward her
                palm = { 0.0f, 0.0f, 1.0f };
                fingers = look - palm * look.Dot(palm);
                if (fingers.Unitize() < 1e-4f) return;
            } else if (crotch) {
                // from her front (her vagina) or from behind her (her anus)
                RE::NiPoint3 along = hf * RE::NiPoint3{ 0.0f, std::string_view(z->id) == "vagina" ? -1.0f : 1.0f, 0.0f };
                const RE::NiPoint3 zUp = hUp;
                if (inside) {          // one finger upward (along PPA's tunnel where it says), the palm turned to where he reaches from
                    RE::NiPoint3 entry, wayIn;
                    fingers = PpaEntry(z->id, a_herRoot, entry, wayIn) ? wayIn : zUp * 0.93f + along * 0.36f;
                    fingers.Unitize();
                    {   // along an arc: tilted toward her front outside her, along her tunnel deep in
                        const float b = (1.0f - (S.rubPos * 0.5f + 0.5f)) * 0.45f;
                        fingers = fingers * std::cos(b) - along * std::sin(b);
                        fingers.Unitize();
                    }
                    palm = along * -1.0f;
                    palm = palm - fingers * palm.Dot(fingers);
                } else if (parting) {  // a hand on either side, upright (its wrist at 6 o'clock), its palm toward her: the thumbs part her
                    fingers = zUp;
                    palm = look - fingers * look.Dot(fingers);
                } else {               // the palm up between her legs, the two fingers along her
                    palm = zUp;
                    fingers = along - palm * along.Dot(palm);
                }
                if (inside && std::fabs(S.fingerSide) > 1e-3f) {   // (the mouse's sideways: it turns side to side in her, the gem with it)
                    const float q = S.fingerSide * 0.5f;
                    fingers = fingers * std::cos(q) + across * std::sin(q);
                    palm = palm - fingers * palm.Dot(fingers);
                }
                if (fingers.Unitize() < 1e-4f || palm.Unitize() < 1e-4f) return;
                // (a finger: from before her to deep in her; with a gem in front of it: from the gem outside her to as deep as its
                // size needs - a fragment / petty a little, grand / black a long way)
                float fs = -3.0f * k, fe = 5.0f * k;
                if (inside && S.tool == "gem") {
                    // the gem in front of the fingertip (its back at the tip): at the start all of it outside her and a fifth of
                    // its length between; in when the tip is 0.6 of its length past her entrance (a small gem a little, a big
                    // one a long way). Taking one out: the fingers start well outside her, it comes all the way out
                    const RE::FormID id = S.gemOutMode ? S.gemInsideForm : S.gemSel;
                    S.gemLen = GemLength(a_herRoot, id);
                    S.gemNeed = 0.6f * S.gemLen + 0.8f * k;
                    fs = S.gemOutMode ? -std::max(4.0f * k, 1.25f * S.gemLen) : -1.2f * S.gemLen;
                    fe = fs + (S.gemNeed - fs) / 0.93f;
                    S.gemT0 = std::clamp((-S.gemLen - fs) / (fe - fs), 0.0f, 0.9f);
                }
                const float fIn = fs + (S.rubPos * 0.5f + 0.5f) * (fe - fs);
                if (inside && fe - fs > 1e-3f) {   // (her entrance's place in the drag: the tip there .. just past it)
                    S.fingerT0 = std::clamp(-fs / (fe - fs), 0.02f, 0.9f);
                    S.fingerT1 = std::clamp((-fs + 1.0f * k) / (fe - fs), S.fingerT0 + 0.02f, 0.95f);
                }
                sway = fingers * (inside ? fIn : S.rubPos * 1.9f * k);
                if (inside && S.strain > 0.0f) sway += palm * (std::sin(S.age * 43.0f) * 0.07f * k * std::min(1.0f, S.strain * 4.0f));   // (pushing hard)
                S.fingerSideOff = RE::NiPoint3{};
                S.fingerSide *= std::exp(-a_dt * 1.2f);
                S.fingerDepth = inside ? fIn : -999.0f;
            } else {
                const RE::NiPoint3 into = out * -1.0f;
                // the fingers point up the screen, laid onto her skin - always: where her skin faces straight up or down (the top
                // of her head) the way they pointed last is kept, so the hand never turns upside down
                const RE::NiPoint3 upW = butt ? fUp * -1.0f : fUp;   // (on a buttock its wrist at 12 o'clock)
                RE::NiPoint3       along = upW - out * upW.Dot(out);
                if (along.Unitize() < 0.3f) {
                    along = S.handAlong - out * S.handAlong.Dot(out);
                    if (along.Unitize() < 1e-4f) {
                        along = look - out * look.Dot(out);   // (from above her: away from before her)
                        if (along.Unitize() < 1e-4f) return;
                    }
                }
                if (S.handAlong.SqrLength() > 0.5f) {
                    RE::NiPoint3 eased = S.handAlong + (along - S.handAlong) * std::clamp(a_dt * 6.0f, 0.0f, 1.0f);
                    eased = eased - out * eased.Dot(out);
                    if (eased.Unitize() > 1e-4f) along = eased;
                }
                S.handAlong = along;
                // the hand turned on her skin: the forearm from 6 o'clock toward half past four (a right hand; a left hand toward
                // half past seven) - the fingers swing the other way
                if (shape.turn != 0.0f) {
                    RE::NiPoint3 sideways = fRight - out * fRight.Dot(out);
                    if (sideways.Unitize() > 1e-4f) {
                        const float q = shape.turn * 0.01745329f;
                        along = along * std::cos(q) - sideways * (std::sin(q) * mirror);
                        along.Unitize();
                    }
                }
                const float r = shape.tip * 0.01745329f;
                fingers = along * std::cos(r) + into * std::sin(r);
                palm = into * std::cos(r) - along * std::sin(r);
                if (shape.roll) {   // a quarter about its fingers: the thumb's side toward the camera
                    palm = out.Cross(fingers) * mirror;
                    if (palm.Unitize() < 1e-4f) return;
                }
            }

            const bool         onSkin = !crotch && !shape.cradle && !grip && !nipRub && !mouthIn;
            const float        grab = onSkin && z->breast >= 0 ? S.squeeze : 0.0f;
            const float        lift = (shape.rest == 0 && !shape.cradle ? cfg.handLift + shape.lift : shape.lift) + (nipRub ? 0.9f : 0.0f) + (pat ? 1.6f : 0.0f);   // (above her hair)
            RE::NiPoint3       goal;
            if (mouthIn) {
                goal = spot + sway;
                S.mouthWant = std::max(S.mouthWant, 0.35f * std::clamp((S.mouthFinger + 2.0f * k) / (3.0f * k), 0.0f, 1.0f));   // (a finger: a little open)
                S.mouthHeld = 0.3f;
            } else if (shape.cradle) goal = spot + RE::NiPoint3{ 0.0f, 0.0f, -0.2f * k };
            else if (parting) {
                // each thumb on its side of her, further apart as she opens
                // (the mouse's sideways travel since the press parts her; the thumbs go with her flesh)
                const PpaHole* hole = PpaOf(z->id);
                const float    wide = std::clamp(0.25f + std::fabs(S.partX) * 6.0f, 0.0f, 1.6f) * (hole ? 1.0f : 0.6f) *
                                      (std::string_view(z->id) == "vagina" ? 1.0f / 3.0f : 1.0f);   // (her vagina: a third of the way)
                float          open = 0.0f;
                for (auto& sp : S.spreads)
                    if (sp.zone == z->id) {
                        // (her vagina: the bones go further than the hands - her skin opens a part of what they move)
                        const float follow = std::string_view(z->id) == "vagina" ? cfg.spreadFollow : 1.0f;
                        if (cfg.bones) sp.want = std::max(sp.want, wide * follow);
                        open = std::min(sp.now / follow, wide) * sp.reach;
                    }
                goal = spot + across * ((0.35f * k + open) * (S.handRight ? -1.0f : 1.0f)) + hUp * (0.2f * k);
            } else if (crotch) goal = spot + sway + (inside ? fingers * (0.4f * k) : hUp * (-0.4f * k) + fingers * (1.2f * k)) - hUp * (S.hover * 2.5f * k);
            else goal = spot + out * (lift * k) + out * S.handPush - out * (grab * 0.9f * k) + (nipRub ? out * (lift * k) - out * (S.squeeze * 5.2f * k) : RE::NiPoint3{});
            if (!S.handAtSet) S.handAt = goal, S.handAtSet = true;
            S.handAt += (goal - S.handAt) * std::clamp(a_dt * 15.0f, 0.0f, 1.0f);

            float palmMove = 0.0f;
            const bool underHer = crotch && !inside && !parting;
            if (!SetHand(mine, S.handRight, fingers, palm, shape, S.handAt, (onSkin || underHer) && measure, onSkin ? &palmMove : nullptr, underHer ? S.scratch : 0.0f, underHer, grab, pat)) return;
            if (onSkin && measure && palmMove != 0.0f) {
                // the palm onto her skin: taken over a few frames (never a jump), and only while her skin is asked
                const float step = std::clamp(palmMove, -4.0f * k, 6.0f * k) * std::clamp(a_dt * 8.0f, 0.0f, 1.0f);
                S.handPush = std::clamp(S.handPush + step, -6.0f * k, 10.0f * k);
            }
            const bool both = S.handBoth && ((z->breast >= 0 && (onSkin || grip || nipRub)) || (butt && onSkin) || parting);
            if (both) {
                // the other hand: this hand, mirrored across her middle (her other breast; the other side of her)
                const RE::NiPoint3 centre = steady->world.translate;
                const auto         flip = [&](const RE::NiPoint3& v) { return v - across * (2.0f * v.Dot(across)); };
                const RE::NiPoint3 twin = centre + flip(S.handAt - centre);
                SetHand(mine, !S.handRight, flip(fingers), flip(palm), shape, twin, false, nullptr, 0.0f, false, grab);
            } else if (auto* other = Bone(mine, S.handRight ? "NPC L Forearm [LLar]" : "NPC R Forearm [RLar]")) {
                MoveWorlds(other, RE::NiMatrix3(), other->world.translate, S.handAt, 0.001f);   // the other hand of the same mesh never shows
            }
            S.handOn = true;
            if (inside) PlaceGem(a_herRoot, S.handAt - S.fingerSideOff, fingers, palm);   // (the gem goes straight)
            // ... and nothing of it is left out of the picture because the rest of him is elsewhere: drawn always, its bounds where
            // the hand is this frame (the game measured them where he stands)
            {
                const float around = (both ? 70.0f : 40.0f) * k;
                for (auto& g : S.handGeos) {
                    if (!g) continue;
                    DrawAlways(g.get(), mine);
                    for (auto* o2 = g.get(); o2; o2 = o2->parent) {
                        o2->worldBound.center = S.handAt, o2->worldBound.radius = around;
                        if (o2 == mine) break;
                    }
                }
            }
        }

        float PenisGain(const ZoneDef& z);   // (below, with the gauges)
        bool  ShaftTool();                   // his penis or the dildo
        void  Note(const char* a_text);

        // her opening as PPA has it: the entrance and the tunnel's way from there (false: PPA's settings don't say)
        bool PpaEntry(std::string_view a_zone, RE::NiAVObject* a_root, RE::NiPoint3& a_at, RE::NiPoint3& a_way)
        {
            const PpaHole* hole = PpaOf(a_zone);
            auto*          anchor = hole ? Bone(a_root, hole->anchor.c_str()) : nullptr;
            if (!anchor) return false;
            a_at = anchor->world.translate + anchor->world.rotate * (hole->offset * anchor->world.scale);
            a_way = anchor->world.rotate * hole->way;
            return a_way.Unitize() > 1e-4f;
        }

        // The dildo: the model, loaded once and hung beside her (her 3D's parent) only while it is used
        RE::NiPointer<RE::NiAVObject> g_dildo;
        bool                          g_dildoFailed = false;
        void DropDildo()
        {
            if (g_dildo && g_dildo->parent) g_dildo->parent->DetachChild(g_dildo.get());
        }
        RE::NiAVObject* Dildo(RE::NiAVObject* a_herRoot)
        {
            if (!g_dildo && !g_dildoFailed) {
                RE::NiPointer<RE::NiNode>           model;
                RE::BSModelDB::DBTraits::ArgsType args;
                for (const char* path : { "meshes\\SLADTouch\\ivorydildo.nif", "SLADTouch\\ivorydildo.nif" }) {
                    const auto err = RE::BSModelDB::Demand(path, model, args);
                    logger::info("touch: the dildo - '{}' {}", path, model ? "loaded" : std::format("not loaded ({})", int(err)));
                    if (model) break;
                }
                if (auto* copy = model ? model->Clone() : nullptr) g_dildo.reset(static_cast<RE::NiAVObject*>(copy));
                if (!g_dildo) g_dildoFailed = true, Note("딜도 모델을 불러오지 못했다");
            }
            if (!g_dildo) return nullptr;
            auto* parent = a_herRoot->parent ? a_herRoot->parent : a_herRoot->AsNode();
            if (parent && g_dildo->parent != parent) {
                DropDildo();
                parent->AttachChild(g_dildo.get(), true);
                logger::info("touch: the dildo - hung beside her");
            }
            return g_dildo->parent ? g_dildo.get() : nullptr;
        }
        // set down: its handle's end at a_at, its shaft (+Y) along a_way, its top (+Z) along a_top
        void SetDildo(RE::NiAVObject* a_obj, const RE::NiPoint3& a_at, const RE::NiPoint3& a_way, const RE::NiPoint3& a_top, float a_scale, const RE::NiPoint3& a_boundAt)
        {
            RE::NiTransform w;
            w.rotate = Columns(a_way.Cross(a_top), a_way, a_top);
            w.translate = a_at;
            w.scale = a_scale;
            if (auto* p = a_obj->parent) {
                const RE::NiMatrix3 back = p->world.rotate.Transpose();
                const float         ps = p->world.scale > 1e-4f ? p->world.scale : 1.0f;
                a_obj->local.rotate = back * w.rotate;
                a_obj->local.translate = (back * (a_at - p->world.translate)) * (1.0f / ps);
                a_obj->local.scale = a_scale / ps;
            }
            const auto set = [&](auto&& self, RE::NiAVObject* o, int depth) -> void {
                o->world = w;   // (the model's own parts sit at its origin)
                o->worldBound.center = a_boundAt, o->worldBound.radius = 40.0f * a_scale;
                if (auto* node = depth < 4 ? o->AsNode() : nullptr)
                    for (auto& c : node->GetChildren())
                        if (c) self(self, c.get(), depth + 1);
            };
            set(set, a_obj, 0);
        }

        // her hand closed about what is put into it: each finger bent toward her palm, her thumb across
        void CloseHerHand(RE::NiAVObject* a_root, bool a_left, RE::NiAVObject* a_hand, float a_open)
        {
            const char  c = a_left ? 'L' : 'R';
            const float mirror = a_left ? -1.0f : 1.0f;
            const auto  finger = [&](int a_finger, int a_joint) {
                return Bone(a_root, std::format("NPC {} Finger{}{} [{}F{}{}]", c, a_finger, a_joint, c, a_finger, a_joint).c_str());
            };
            auto* middle = finger(2, 0);
            auto* thumb = finger(0, 0);
            if (!middle || !thumb) return;
            RE::NiPoint3 fingers = middle->world.translate - a_hand->world.translate;
            RE::NiPoint3 t = thumb->world.translate - a_hand->world.translate;
            if (fingers.Unitize() < 1e-4f) return;
            RE::NiPoint3 palm = t.Cross(fingers) * mirror;
            palm = palm - fingers * palm.Dot(fingers);
            if (palm.Unitize() < 1e-4f) return;
            const RE::NiPoint3 side = fingers.Cross(palm);
            const auto         aim = [&](RE::NiAVObject* a_bone, RE::NiAVObject* a_next, float a_degrees) {
                if (!a_bone || !a_next) return;
                RE::NiPoint3 now = a_next->world.translate - a_bone->world.translate;
                if (now.Unitize() < 1e-4f) return;
                const float        r = a_degrees * 0.01745329f;
                const RE::NiPoint3 to = fingers * std::cos(r) + palm * std::sin(r);
                RE::NiPoint3       flat = now - side * now.Dot(side);
                if (flat.Unitize() < 1e-4f) return;
                RE::NiPoint3 axis = flat.Cross(to);
                const float  sine = axis.Unitize();
                if (sine < 1e-5f) return;
                TurnWorlds(a_bone, AxisTurn(axis, std::atan2(sine, flat.Dot(to)) * 57.29578f), a_bone->world.translate);
            };
            // (about his shaft, not a fist: a_open 1 over the thicker glans)
            const float o = std::clamp(a_open, 0.0f, 1.0f);
            for (int n = 1; n <= 4; ++n) {
                aim(finger(n, 0), finger(n, 1), 40.0f - 14.0f * o);
                aim(finger(n, 1), finger(n, 2), 40.0f - 14.0f * o + 46.0f - 16.0f * o);
                if (auto* last = finger(n, 2)) TurnWorlds(last, AxisTurn(side, 28.0f - 10.0f * o), last->world.translate);
            }
            if (auto* t0 = finger(0, 0)) TurnWorlds(t0, AxisTurn(fingers, (-24.0f + 8.0f * o) * mirror), t0->world.translate);
            const float bend[3] = { 12.0f, 18.0f, 14.0f };
            for (int q = 0; q < 3; ++q)
                if (auto* bone = finger(0, q)) TurnWorlds(bone, AxisTurn(palm, bend[q] * mirror), bone->world.translate);
        }

        // his clothes for the penis tool: what covers his body comes off through the scripts (his own gear puts his penis
        // on then), and goes back on with the tool put away
        void MyClothes(bool a_off)
        {
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (!pl) return;
            if (a_off) {
                if (auto* worn = pl->GetWornArmor(Slot::kBody); worn && std::find(S.myOff.begin(), S.myOff.end(), worn->GetFormID()) == S.myOff.end()) {
                    S.myOff.push_back(worn->GetFormID());
                    Gloves(worn, true);
                    logger::info("touch: the penis tool - his {} ({:08X}) comes off", worn->GetName(), worn->GetFormID());
                }
            } else {
                for (auto id : S.myOff)
                    if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id)) Gloves(armor, false);
                if (!S.myOff.empty()) logger::info("touch: his clothes go back on");
                S.myOff.clear();
            }
        }

        // her mouth opened for what goes into it: PPA's own mouth preset (its phonemes), by how far in it is
        void ApplyMouth(float a_dt)
        {
            S.mouthNow += (S.mouthWant - S.mouthNow) * std::clamp(a_dt * 8.0f, 0.0f, 1.0f);
            // (her voice: the jaw goes with it - unless something is in her mouth)
            const float talk = S.mouthNow < 0.05f && Sfx::VoicePlaying() ? 0.18f + 0.22f * std::fabs(std::sin(S.age * 11.0f)) : 0.0f;
            const bool  on = S.mouthNow > 0.01f || talk > 0.0f;
            if (!on && !S.mouthWas) return;
            auto* a = RE::TESForm::LookupByID<RE::Actor>(S.targetId);
            auto* face = a ? a->GetFaceGenAnimationData() : nullptr;
            if (!face) return;
            RE::BSSpinLockGuard locker(face->lock);
            for (auto& [index, value] : g_mouthPhonemes) face->phenomeKeyFrame.SetValue(std::uint32_t(index), on ? value * S.mouthNow : 0.0f);
            if (talk > 0.0f) face->phenomeKeyFrame.SetValue(1, talk);   // (BigAah)
            S.mouthWas = on;
        }

        using SetTipFn = void (*)(RE::Actor*, const float*, const float*);
        void TipNow(RE::Actor* a_him, const RE::NiPoint3& a_tip, const RE::NiPoint3& a_way)
        {
            static SetTipFn fn = [] {
                const HMODULE h = GetModuleHandleA("0_OStrands.dll");
                return h ? reinterpret_cast<SetTipFn>(GetProcAddress(h, "OStrands_SetTip")) : nullptr;
            }();
            const float p[3] = { a_tip.x, a_tip.y, a_tip.z }, w[3] = { a_way.x, a_way.y, a_way.z };
            if (fn && a_him) fn(a_him, p, w);
        }

        // ---- wet strands as a tool leaves her (the TKL OStrands build; nothing without it)
        std::mt19937& Rng();
        // the mouse's push past a tight point (t: 0 .. 1 of the way in): pushing gains a_push of it, rubbing sideways
        // a_wiggle of the sideways travel; past a_hi it is through (a_done). Back out: always free
        // a soul gem's size: 0 a fragment (or anything else), 1 petty .. 5 grand, 6 black
        float GemSize(RE::FormID a_id)
        {
            switch (a_id) {
            case 0x2E500:
            case 0x2E504:
                return 6.0f;
            default:
                break;
            }
            auto* gem = RE::TESForm::LookupByID<RE::TESSoulGem>(a_id);
            return gem ? float(std::to_underlying(gem->GetMaximumCapacity())) : 0.0f;
        }
        struct Tight
        {
            float lo, hi, push, wiggle;
        };
        // the mouse's push into her past tight points (t: 0 .. 1 of the way): between them it slides; in one, pushing gains
        // push of the travel, rubbing sideways wiggle of the sideways travel. Out before a_close: tight again. a_gave: a
        // tight point gave this time
        float ResistZones(float a_was, float a_pos, float a_dx, float& a_gate, std::initializer_list<Tight> a_zones, float a_close, bool* a_gave)
        {
            const float tWas = a_was * 0.5f + 0.5f, t = a_pos * 0.5f + 0.5f;
            if (t < a_close) {
                a_gate = a_close;
                return a_pos;
            }
            const auto zoneAt = [&](float g) -> const Tight* {
                for (auto& z : a_zones)
                    if (g >= z.lo && g < z.hi) return &z;
                return nullptr;
            };
            const auto nextAfter = [&](float g) {
                float n = 2.0f;
                for (auto& z : a_zones)
                    if (z.lo > g) n = std::min(n, z.lo);
                return n;
            };
            float g = a_gate;
            float dx = std::fabs(a_dx);
            constexpr float kT = 1.0f / 3.0f;   // (all of it three times as tight)
            if (t <= g) {   // (held against it, rubbing sideways)
                if (tWas >= g - 0.01f)
                    if (const Tight* z = zoneAt(g)) {
                        const float was = g;
                        g = std::min(z->hi, g + dx * z->wiggle * kT);
                        S.strain = 0.35f;
                        if (a_gave && was < z->hi && g >= z->hi) *a_gave = true;
                    }
                a_gate = g;
                return a_pos;
            }
            for (int guard = 0; guard < 8 && g < t; ++guard) {
                const Tight* z = zoneAt(g);
                if (!z) {
                    g = std::min(t, nextAfter(g));
                    continue;
                }
                const float was = g;
                g = std::min(z->hi, g + ((t - g) * z->push + dx * z->wiggle) * kT);
                dx = 0.0f;
                if (g < z->hi) {
                    S.strain = 0.35f;
                    break;
                }
                if (a_gave && was < z->hi) *a_gave = true;
            }
            a_gate = g;
            return std::min(t, g) * 2.0f - 1.0f;
        }
        // pulling out past tight points: the same as pushing in, mirrored (t' = 1 - t; zones given in t'); the gate follows the
        // tool in as it goes deeper
        float ResistOut(float a_was, float a_pos, float a_dx, float& a_gate, std::initializer_list<Tight> a_zonesMirrored, bool* a_gave)
        {
            const float tp = 1.0f - (a_pos * 0.5f + 0.5f);
            if (a_gate > tp) a_gate = tp;
            return -ResistZones(-a_was, -a_pos, a_dx, a_gate, a_zonesMirrored, -1.0f, a_gave);
        }
        float Resist(float a_was, float a_pos, float a_dx, float& a_gate, float a_lo, float a_hi, float a_push, float a_wiggle, bool* a_done)
        {
            const float tWas = a_was * 0.5f + 0.5f, t = a_pos * 0.5f + 0.5f;
            a_gate = std::max(a_gate, a_lo);
            const bool pressing = t > a_gate || tWas >= a_gate - 0.01f;
            if (!pressing) return a_pos;
            a_gate += std::max(0.0f, t - std::max(tWas, a_gate)) * a_push + std::fabs(a_dx) * a_wiggle;
            if (a_gate >= a_hi) {
                a_gate = a_hi;
                if (a_done) *a_done = true;
                return a_pos;
            }
            if (t > a_gate) S.strain = 0.35f;
            return std::min(t, a_gate) * 2.0f - 1.0f;
        }
        // the mouse's travel while a part is held (screen heights): the hand walks, the shaft / a finger goes in and out past
        // her tight points, the gem with it
        void Travel(float dx, float dy)
        {
            S.walkX += dx, S.walkY += dy;
            S.moveHold = 0.5f, S.partX += dx;
            S.hover = std::max(0.0f, S.hover - (std::fabs(dx) + std::fabs(dy)) * 25.0f);
            const ZoneDef* hz = ZoneById(S.heldZone);
            bool           gave = false;
            if (ShaftTool()) {
                const bool deepMouth = S.heldZone == "lips" && S.handKind == "deep";
                float      pos = std::clamp(S.rubPos - dy * 7.0f, -1.0f, 1.0f);
                if (deepMouth) S.penisSide = 0.0f;   // (deep in her mouth: straight in and out)
                else S.penisSide = std::clamp(S.penisSide + dx * 3.0f, -1.0f, 1.0f);
                if (hz && hz->opening && S.aim == 0) {
                    const bool vagina = std::string_view(hz->id) == "vagina";
                    const int  h = vagina ? 0 : 1;
                    // her entrance: the first time with this tool tighter (her anus far tighter); her cervix (vagina) very tight
                    const float t0 = S.shaftT0, t1 = S.shaftT1;   // (her entrance: the tip there .. just past it)
                    const Tight entrance = S.pierced[h] ? Tight{ t0, t1, 0.15f, 0.9f } : vagina ? Tight{ t0, t1, 0.05f, 0.3f } : Tight{ t0, t1, 0.018f, 0.11f };
                    const Tight cervix = S.cervixPierced ? Tight{ 0.85f, 0.89f, 0.06f, 0.4f } : Tight{ 0.85f, 0.89f, 0.010f, 0.07f };
                    const float before = S.tightGate;
                    if (vagina) pos = ResistZones(S.rubPos, pos, dx, S.tightGate, { entrance, cervix }, t0 - 0.03f, &gave);
                    else pos = ResistZones(S.rubPos, pos, dx, S.tightGate, { entrance }, t0 - 0.03f, &gave);
                    if (gave) {
                        if (before < t1 && S.tightGate >= t1) S.pierced[h] = true, S.tightPop = true;
                        if (vagina && before < 0.89f && S.tightGate >= 0.89f) S.cervixPop = true, S.cervixPierced = true;   // (her cervix: she comes)
                    }
                    // back out through her cervix: tight as well (mirrored: 1 - 0.89 .. 1 - 0.85)
                    if (vagina && S.cervixPierced) {   // (back out through it: tight, and she comes again)
                        bool out = false;
                        pos = ResistOut(S.rubPos, pos, dx, S.outGate, { { 0.11f, 0.15f, 0.12f, 0.6f } }, &out);
                        if (out) S.cervixPop = true;
                    }
                } else if (deepMouth && S.aim == 0) {
                    pos = ResistZones(S.rubPos, pos, dx, S.mouthGate, { { S.shaftT0, S.shaftT0 + 0.08f, 0.30f, 1.2f }, { 0.70f, 0.80f, 0.04f, 0.25f } }, S.shaftT0 - 0.03f, &gave);
                    if (gave) S.tightPop = true;
                }
                S.rubPos = pos;
            } else if (hz && (hz->opening || hz->face == 1)) {   // (up: forward / in)
                float pos = std::clamp(S.rubPos - dy * 9.0f, -1.0f, 1.0f);
                if (hz->opening && S.handKind == "insert" && !(S.tool == "gem" && !S.gemOutMode && S.gemSel && !S.gemIn && !S.gemDeposited)) {
                    // a finger (or two): her entrance as for a shaft - the first time with this tool tighter, her anus far tighter
                    const int   h = std::string_view(hz->id) == "vagina" ? 0 : 1;
                    const float t0 = S.fingerT0, t1 = S.fingerT1;
                    const Tight entrance = S.pierced[h] ? Tight{ t0, t1, 0.15f, 0.9f } : h == 0 ? Tight{ t0, t1, 0.05f, 0.3f } : Tight{ t0, t1, 0.018f, 0.11f };
                    const float before = S.fingerGate;
                    bool        g3 = false;
                    pos = ResistZones(S.rubPos, pos, dx, S.fingerGate, { entrance }, t0 - 0.03f, &g3);
                    if (g3 && before < t1 && S.fingerGate >= t1) S.pierced[h] = true, S.tightPop = true;
                }
                if (hz->opening && S.tool == "gem" && S.handKind == "insert") {
                    if (!S.gemOutMode && S.gemSel && !S.gemIn && !S.gemDeposited) {
                        // a gem in: tight all the way by its size, her cervix (80-87 %) extremely; one push in, so far tighter than a shaft
                        const float size = GemSize(S.gemSel);
                        const float before = S.gemGate;
                        const float t0 = std::min(S.gemT0, 0.75f);   // (its front at her entrance)
                        pos = ResistZones(S.rubPos, pos, dx, S.gemGate,
                            { { t0, 0.80f, 0.22f - 0.025f * size, 1.4f - 0.12f * size }, { 0.80f, 0.87f, 0.010f, 0.09f }, { 0.87f, 2.0f, 0.40f, 1.0f } }, -1.0f, &gave);
                        if (before < 0.87f && S.gemGate >= 0.87f) S.cervixPop = true;
                    } else if (S.gemOutMode) {
                        if (!S.gemGrab) pos = ResistZones(S.rubPos, pos, dx, S.gemGate, { { 0.80f, 0.87f, 0.25f, 1.0f } }, -1.0f, nullptr);   // (reaching in for it)
                        else {   // out with it: 80 -> 70 % extremely tight, the rest very tight
                            bool g2 = false;
                            pos = ResistOut(S.rubPos, pos, dx, S.gemOutGate, { { 0.0f, 0.20f, 0.30f, 1.0f }, { 0.20f, 0.30f, 0.010f, 0.09f }, { 0.30f, 2.0f, 0.10f, 0.7f } }, &g2);
                            if (g2 && S.gemOutGate >= 0.30f) S.cervixPop = true;   // (out through her cervix: she comes)
                        }
                    }
                }
                if (hz->opening && S.handKind == "insert") S.fingerSide = std::clamp(S.fingerSide + dx * 4.0f, -1.0f, 1.0f);   // (a finger in her: it turns side to side too)
                S.rubPos = pos;
            }
        }
        // the wheel while a part is held and the page has no focus: what the page would send (n: + down, - up)
        void WheelHeld(int n)
        {
            const std::string_view z = S.heldZone, md = S.handKind;
            const auto base = [&](std::string_view b) { return z.starts_with(b); };
            const float sign = n > 0 ? 1.0f : -1.0f;
            for (int i = 0; i < std::abs(n); ++i) {
                if (base("vagina") && md == "stroke") S.scratch = std::clamp(S.scratch + 0.2f * sign, 0.0f, 1.0f);
                else if (base("breast") && S.tool == "hand" && (md == "stroke" || md == "both")) S.squeeze = std::clamp(S.squeeze + 0.2f * sign, 0.0f, 1.0f);
                else if (base("nipple") && S.tool == "hand" && md == "stroke") S.squeeze = std::clamp(S.squeeze + 0.2f * sign, 0.0f, 1.0f);
                else if (ShaftTool() && (base("nipple") || base("breast") || base("butt"))) S.squeeze = std::clamp(S.squeeze + 0.2f * sign, 0.0f, 1.0f);
                else if (ShaftTool() && base("lips")) S.shaftUp = std::clamp(S.shaftUp - 0.3f * sign, -2.5f, 2.5f);
            }
        }
        // the free drag over: the panel has the focus again and lets go of the part
        void EndDragFree()
        {
            if (!g_dragFree.exchange(false)) return;
            g_dragEnd = false, g_dragRight = false, g_dragWheel = 0;
            if (!S.poseMode) UiFocus(true);
            UiSend("touchDragEnd", json::object());
        }
        // a light at the camera while touching (she is lit whichever way she is seen); off: gone from the scene
        RE::NiPointer<RE::NiPointLight> g_camLight;
        void CamLight(bool a_on)
        {
            auto* ssn = RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
            if (!a_on || !cfg.camLight || !ssn) {
                if (g_camLight) {
                    if (ssn) ssn->RemoveLight(g_camLight.get());
                    g_camLight.reset();
                }
                return;
            }
            auto* cam = RE::Main::WorldRootCamera();
            if (!cam) return;
            if (!g_camLight) {
                auto* light = RE::NiPointLight::Create();
                if (!light) return;
                g_camLight.reset(light);
                auto& d = light->GetLightRuntimeData();
                d.ambient = { 0.0f, 0.0f, 0.0f };
                d.diffuse = { 1.0f, 0.95f, 0.88f };   // (a warm white)
                d.radius = { cfg.camLightRadius, cfg.camLightRadius, cfg.camLightRadius };
                d.fade = cfg.camLightStrength;
                light->SetLightAttenuation(cfg.camLightRadius);
                RE::ShadowSceneNode::LIGHT_CREATE_PARAMS p{};
                p.dynamic = true, p.shadowLight = false, p.portalStrict = false, p.affectLand = true, p.affectWater = false, p.neverFades = true;
                p.fov = 0.0f, p.falloff = 1.0f, p.nearDistance = 5.0f, p.depthBias = 0.0f, p.sceneGraphIndex = 0, p.restrictedNode = nullptr, p.lensFlareData = nullptr;
                ssn->AddLight(light, p);
                logger::info("touch: the camera light on (strength {:.2f}, radius {:.0f})", cfg.camLightStrength, cfg.camLightRadius);
            }
            const auto&        m = cam->world.rotate;   // (a camera looks along its x)
            const RE::NiPoint3 fwd{ m.entry[0][0], m.entry[1][0], m.entry[2][0] };
            g_camLight->local.translate = g_camLight->world.translate = cam->world.translate + fwd * 8.0f;
        }
        using AnchorFn = void (*)(int, const float*);
        using BridgeFn = bool (*)(RE::Actor*, int, int, float, int);
        void Climax(RE::Actor* a);   // (below)
        using VulvaFn = void (*)(RE::Actor*, const float*, const float*, const float*);
        void Strands(RE::Actor* a, RE::NiAVObject* a_root, float a_dt)
        {
            static AnchorFn anchor = nullptr;
            static BridgeFn bridge = nullptr;
            static VulvaFn  vulva = nullptr;
            static bool     looked = false;
            if (!looked) {
                looked = true;
                if (const HMODULE h = GetModuleHandleA("0_OStrands.dll")) {
                    anchor = reinterpret_cast<AnchorFn>(GetProcAddress(h, "OStrands_Anchor"));
                    bridge = reinterpret_cast<BridgeFn>(GetProcAddress(h, "OStrands_Bridge"));
                    vulva = reinterpret_cast<VulvaFn>(GetProcAddress(h, "OStrands_SetVulva"));
                }
                logger::info("touch: OStrands strands for the tools {}, her vulva for her squirt {}", anchor && bridge ? "found" : "not found",
                    vulva ? "found" : "not found (needs the TKL OStrands build)");
            }
            S.strain = std::max(0.0f, S.strain - a_dt);
            if (S.tightPop) {   // (the tight stretch gave: a squish, her voice)
                S.tightPop = false;
                if (cfg.sounds) Sfx::SexLab(Sfx::SL::kSquish, S.shaftTip, cfg.sfxVolume);
                S.pendTopic = "InsertionGeneric", S.pendDelay = 0.1f;
            }
            S.cervixWait = std::max(0.0f, S.cervixWait - a_dt);
            if (S.cervixPop) {   // (her cervix passed, in or out: a deep squish and she comes)
                S.cervixPop = false, S.strain = 0.0f;
                if (cfg.sounds) Sfx::SexLab(Sfx::SL::kSquish, S.shaftOn ? S.shaftTip : S.handAt, cfg.sfxVolume), Sfx::SexLab(Sfx::SL::kMixed, S.shaftOn ? S.shaftTip : S.handAt, cfg.sfxVolume);
                logger::info("touch: her cervix - passed ({})", S.shaftOn ? S.tool : "the gem");
                if (a && !S.cervixCame) S.cervixCame = true, Climax(a);   // (only the first time it is pierced)
            }
            if (!a || !a_root) return;
            const float k = a_root->world.scale;
            // her vulva as she is drawn (posed, turned): her squirt leaves from there
            if (vulva) {
                RE::NiPoint3 at, way;
                bool         ok = PpaEntry("vagina", a_root, at, way);
                if (!ok)
                    if (auto* pelvis = Bone(a_root, "NPC Pelvis [Pelv]")) {
                        auto* l = Bone(a_root, "NPC L Pussy02");
                        auto* r = Bone(a_root, "NPC R Pussy02");
                        RE::NiPoint3 zat;
                        const ZoneDef* vz = ZoneById("vagina");
                        if (l && r) at = (l->world.translate + r->world.translate) * 0.5f, ok = true;
                        else if (vz && ZoneAt(*vz, a_root, zat)) at = zat, ok = true;
                        way = pelvis->world.rotate * RE::NiPoint3{ 0.0f, -0.36f, 0.93f };
                    }
                if (ok)
                    if (auto* pelvis = Bone(a_root, "NPC Pelvis [Pelv]")) {
                        RE::NiPoint3 out = way * -1.0f;
                        out.Unitize();
                        const RE::NiPoint3 front = pelvis->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                        const float        c[3] = { at.x, at.y, at.z }, o[3] = { out.x, out.y, out.z }, f[3] = { front.x, front.y, front.z };
                        vulva(a, c, o, f);
                    }
            }
            if (!anchor || !bridge) return;
            const auto put = [&](int a_key, const RE::NiPoint3& a_p) {
                const float p[3] = { a_p.x, a_p.y, a_p.z };
                anchor(a_key, p);
            };
            // what is in her now: the shaft (his penis / the ivory), a finger in her, a finger in her mouth
            int          hole = -1, key = 0;
            float        depth = -9.0f;
            static float thick = 1.0f;   // (kept from the tool that was in her)
            if (S.shaftOn && S.shaftHole >= 0 && !S.shaftCovered && S.aim == 0) hole = S.shaftHole, key = 3, depth = S.shaftDepth, thick = S.tool == "dildo" ? 1.3f : 1.0f;
            else if (S.fingerDepth > -900.0f) hole = S.handZone == "anus" ? 1 : 0, key = 2, depth = S.fingerDepth, thick = 0.7f;
            else if (S.mouthFinger > -8.0f) hole = 2, key = 2, depth = S.mouthFinger, thick = 0.7f;
            const bool in = hole >= 0 && depth > 0.3f * k;
            // what rubs her vagina / anus without being in her: the hand, the shaft (over her clothes too)
            const bool atHer = S.stimHold > 0.0f && (S.handZone == "vagina" || S.handZone == "anus");
            int        rubHole = -1, rubKey = 0;
            float      rubThick = 0.6f;
            if (atHer && !in) {
                if (S.shaftOn && S.aim == 0) rubHole = S.handZone == "anus" ? 1 : 0, rubKey = 3, rubThick = S.tool == "dildo" ? 1.1f : 0.9f;
                else if (S.handOn && !ShaftTool()) rubHole = S.handZone == "anus" ? 1 : 0, rubKey = 2, rubThick = 0.6f;
            }
            // the tools' tips, every frame they are out (a strand follows the tool away from her)
            if (S.penisOn || S.shaftOn) put(3, S.shaftTip);
            if (S.handOn)
                if (auto* pl = RE::PlayerCharacter::GetSingleton(); pl && pl->Get3D(false))
                    if (auto* tip = Bone(pl->Get3D(false), S.handRight ? "NPC R Finger12 [RF12]" : "NPC L Finger12 [LF12]")) put(2, tip->world.translate);
            // her opening's rim (two points across it): while something is at / in her and a while after
            if (hole >= 0) S.strHole = hole, S.strRimHold = 6.0f;
            else if (rubHole >= 0) S.strHole = rubHole, S.strRimHold = 6.0f;
            S.strRimHold = std::max(0.0f, S.strRimHold - a_dt);
            if (S.strHole >= 0 && S.strRimHold > 0.0f) {
                RE::NiPoint3 l, r;
                bool         ok = false;
                if (S.strHole == 2) {
                    RE::NiPoint3 fwd, fup, at;
                    if (const ZoneDef* lips = ZoneById("lips"); lips && ZoneAt(*lips, a_root, at) && FaceAxes(a_root, fwd, fup)) {
                        RE::NiPoint3 side = fwd.Cross(fup);
                        side.Unitize();
                        l = at + side * (0.7f * k) - fup * (0.4f * k), r = at - side * (0.7f * k) - fup * (0.4f * k), ok = true;
                    }
                } else {
                    auto* bl = Bone(a_root, S.strHole == 0 ? "NPC L Pussy02" : "NPC LB Anus2");
                    auto* br = Bone(a_root, S.strHole == 0 ? "NPC R Pussy02" : "NPC RB Anus2");
                    if (bl && br) l = bl->world.translate, r = br->world.translate, ok = true;
                    else if (const ZoneDef* z = ZoneById(S.strHole == 0 ? "vagina" : "anus")) {
                        RE::NiPoint3 at;
                        if (ZoneAt(*z, a_root, at)) {
                            const RE::NiPoint3 across = a_root->world.rotate * RE::NiPoint3{ 1.0f, 0.0f, 0.0f };
                            l = at - across * (0.6f * k), r = at + across * (0.6f * k), ok = true;
                        }
                    }
                }
                if (ok) put(11, l), put(12, r);
            }
            const float                           ar = S.arousal / 100.0f;
            std::uniform_real_distribution<float> u(0.0f, 1.0f);
            // rubbing her: now and then a strand from her to what rubs her (the wetter, the more often), while it moves
            if (rubHole >= 0 && (S.moveHold > 0.0f || S.rubSpeed > 0.08f)) {
                S.strRub -= a_dt * (0.35f + 0.9f * ar);
                if (S.strRub <= 0.0f) {
                    bridge(a, u(Rng()) < 0.5f ? 11 : 12, rubKey, rubThick, rubHole);
                    S.strRub = 0.8f + 1.4f * u(Rng());
                }
            }
            // out of her: a strand or two from her rim to the tool's tip (more of them the wetter she is; after a gem: always)
            S.strWait = std::max(0.0f, S.strWait - a_dt);
            if (!in && S.strIn && S.strKey != 0 && S.strWait <= 0.0f) {
                if (S.strForce || u(Rng()) < 0.45f + 0.55f * ar) {
                    const int n = S.strForce ? S.strForceN : 1 + (u(Rng()) < 0.25f + 0.5f * ar ? 1 : 0);
                    const int first = u(Rng()) < 0.5f ? 11 : 12;
                    for (int i = 0; i < n; ++i) bridge(a, i % 2 == 0 ? first : 23 - first, S.strKey, thick * (S.strForce ? 1.0f + 0.15f * float(i % 3) : 1.0f), S.strHole);
                    S.strWait = 0.35f;
                }
                S.strForce = false, S.strForceN = 2;
            }
            if (hole >= 0) S.strKey = key;
            S.strIn = in;
        }

        using EjaculateInFn = bool (*)(RE::Actor*, RE::Actor*, int);
        bool EjaculateNow(RE::Actor* a_him, RE::Actor* a_onto);
        bool EjaculateIn(RE::Actor* a_him, RE::Actor* a_her, int a_hole)   // (inside her: it oozes from her opening)
        {
            static EjaculateInFn fn = [] {
                const HMODULE h = GetModuleHandleA("0_OStrands.dll");
                return h ? reinterpret_cast<EjaculateInFn>(GetProcAddress(h, "OStrands_EjaculateIn")) : nullptr;
            }();
            return fn ? fn(a_him, a_her, a_hole) : EjaculateNow(a_him, a_her);
        }
        // OStrands' frame after the poser has posed her this frame (its body, her openings, her squirt as she is drawn)
        void OStrandsFrame()
        {
            using FrameFn = void (*)();
            static FrameFn fn = [] {
                const HMODULE h = GetModuleHandleA("0_OStrands.dll");
                auto*         f = h ? reinterpret_cast<FrameFn>(GetProcAddress(h, "OStrands_Frame")) : nullptr;
                logger::info("touch: OStrands' frame after the poser {}", f ? "found" : "not found");
                return f;
            }();
            if (fn) fn();
        }
        using EjaculateFn = bool (*)(RE::Actor*, RE::Actor*);
        bool EjaculateNow(RE::Actor* a_him, RE::Actor* a_onto)
        {
            static EjaculateFn fn = [] {
                const HMODULE h = GetModuleHandleA("0_OStrands.dll");
                auto*         f = h ? reinterpret_cast<EjaculateFn>(GetProcAddress(h, "OStrands_Ejaculate")) : nullptr;
                logger::info("touch: OStrands semen {}", f ? "found" : "not found (needs the TKL OStrands build) - no semen");
                return f;
            }();
            return fn && a_him && fn(a_him, a_onto);
        }

        // His genitals while his clothes cover them: TNG leaves them out of his body under body armour, and the game does not
        // rebuild his body during a session (the gloves showed that). The model of his skin's genitals part (body slot 52) is
        // loaded, copied and hung on his skeleton, its skin bound to his own bones, its colour his hand's.
        void SkinBones(RE::NiAVObject* a_obj, std::unordered_set<std::string>& a_out)
        {
            if (!a_obj) return;
            if (auto* g = a_obj->AsGeometry()) {
                auto& skin = g->GetGeometryRuntimeData().skinInstance;
                if (skin && skin->skinData && skin->bones)
                    for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount(); ++i)
                        if (skin->bones[i]) a_out.insert(skin->bones[i]->name.c_str());
                return;
            }
            if (auto* n = a_obj->AsNode())
                for (auto& c : n->GetChildren()) SkinBones(c.get(), a_out);
        }
        bool GraftWanted(RE::NiAVObject* a_obj, const std::unordered_set<std::string>& a_bones)
        {
            if (!a_obj) return false;
            if (a_obj->AsGeometry() || a_bones.contains(a_obj->name.c_str())) return true;
            if (auto* n = a_obj->AsNode())
                for (auto& c : n->GetChildren())
                    if (GraftWanted(c.get(), a_bones)) return true;
            return false;
        }
        // the model walked alongside his skeleton: what his skeleton has is followed, the rest the skin needs moves over
        void GraftInto(RE::NiNode* a_src, RE::NiNode* a_dst, RE::NiAVObject* a_skel, const std::unordered_set<std::string>& a_bones)
        {
            std::vector<RE::NiPointer<RE::NiAVObject>> kids;
            for (auto& c : a_src->GetChildren())
                if (c) kids.emplace_back(c);
            for (auto& c : kids) {
                if (auto* cn = c->AsNode(); cn && !c->name.empty())
                    if (auto* found = a_skel->GetObjectByName(c->name); found && found->AsNode() && found != c.get()) {
                        GraftInto(cn, found->AsNode(), a_skel, a_bones);
                        continue;
                    }
                if (!GraftWanted(c.get(), a_bones)) continue;
                a_src->DetachChild(c.get());
                a_dst->AttachChild(c.get(), true);
                S.graft.push_back(c);
            }
        }
        void Rebind(RE::NiAVObject* a_obj, RE::NiAVObject* a_skel, int& a_missing)
        {
            if (!a_obj) return;
            if (auto* g = a_obj->AsGeometry()) {
                auto& skin = g->GetGeometryRuntimeData().skinInstance;
                if (skin && skin->skinData && skin->bones) {
                    for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount(); ++i) {
                        if (!skin->bones[i]) continue;
                        if (auto* b = a_skel->GetObjectByName(skin->bones[i]->name)) {
                            skin->bones[i] = b;
                            if (skin->boneWorldTransforms) skin->boneWorldTransforms[i] = &b->world;
                        } else {
                            ++a_missing;
                        }
                    }
                    skin->rootParent = a_skel;
                }
                return;
            }
            if (auto* n = a_obj->AsNode())
                for (auto& c : n->GetChildren()) Rebind(c.get(), a_skel, a_missing);
        }
        void DropGraft()
        {
            for (auto& g : S.graft)
                if (g && g->parent) g->parent->DetachChild(g.get());
            if (!S.graft.empty()) logger::info("touch: his borrowed genitals taken off again");
            S.graft.clear();
            S.graftTried = false;
        }
        std::string GenitalsModel(RE::Actor* a_him)
        {
            auto* npc = a_him->GetActorBase();
            auto* race = a_him->GetRace();
            for (RE::TESObjectARMO* skin : { npc ? npc->skin : nullptr, race ? race->skin : nullptr }) {
                if (!skin) continue;
                for (auto* arma : skin->armorAddons) {
                    if (!arma || !arma->HasPartOf(Slot::kModPelvisSecondary)) continue;
                    if (race && !arma->IsValidRace(race)) continue;
                    const std::string p = arma->bipedModels[0].GetModel();
                    if (!p.empty()) return p;
                }
            }
            return {};
        }
        RE::BSLightingShaderMaterialFacegenTint* TintOf(RE::NiAVObject* a_obj)
        {
            auto* g = a_obj ? a_obj->AsGeometry() : nullptr;
            auto* shader = g ? g->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
            if (!shader || shader->GetMaterialType() != RE::BSShaderMaterial::Type::kLighting) return nullptr;
            auto* material = static_cast<RE::BSLightingShaderMaterialBase*>(shader->GetBaseMaterial());
            return material && material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint ? static_cast<RE::BSLightingShaderMaterialFacegenTint*>(material) : nullptr;
        }
        void TintAll(RE::NiAVObject* a_obj, const RE::NiColor& a_color)
        {
            if (!a_obj) return;
            if (auto* t = TintOf(a_obj)) t->tintColor = a_color;
            if (auto* n = a_obj->AsNode())
                for (auto& c : n->GetChildren()) TintAll(c.get(), a_color);
        }
        bool GraftGenitals(RE::Actor* a_him)
        {
            if (S.graftTried) return !S.graft.empty();
            S.graftTried = true;
            auto* root = a_him->Get3D(false) ? a_him->Get3D(false)->AsNode() : nullptr;
            const std::string path = GenitalsModel(a_him);
            if (!root || path.empty()) {
                logger::warn("touch: the penis tool - his clothes cover his genitals and his skin names no genitals model");
                return false;
            }
            RE::NiPointer<RE::NiNode>         model;
            RE::BSModelDB::DBTraits::ArgsType args{};
            if (RE::BSModelDB::Demand(path.c_str(), model, args) != RE::BSResource::ErrorCode::kNone || !model) {
                logger::warn("touch: the penis tool - his genitals model '{}' did not load", path);
                return false;
            }
            auto*                         copyObj = model->Clone();
            RE::NiPointer<RE::NiAVObject> keep(copyObj ? static_cast<RE::NiAVObject*>(copyObj) : nullptr);
            auto*                         copy = keep ? keep->AsNode() : nullptr;
            if (!copy) return false;
            std::unordered_set<std::string> bones;
            SkinBones(copy, bones);
            GraftInto(copy, root, root, bones);
            int missing = 0;
            for (auto& g : S.graft) Rebind(g.get(), root, missing);
            if (missing > 0 || S.graft.empty()) {   // (a skin bone left pointing into the dropped copy would crash the renderer)
                logger::warn("touch: the penis tool - his genitals model '{}': {} skin bones not on his skeleton - not used", path, missing);
                DropGraft();
                S.graftTried = true;
                return false;
            }
            if (!S.handGeos.empty())
                if (auto* hand = TintOf(S.handGeos.front().get())) TintAll(copy, hand->tintColor);
            for (auto& g : S.graft) TintAll(g.get(), S.handGeos.empty() || !TintOf(S.handGeos.front().get()) ? RE::NiColor{ 1.0f, 1.0f, 1.0f } : TintOf(S.handGeos.front().get())->tintColor);
            RE::NiUpdateData ud;
            for (auto& g : S.graft) g->Update(ud);
            logger::info("touch: the penis tool - his clothes cover his genitals: '{}' hung on his skeleton ({} parts, {} skin bones)", path, S.graft.size(), bones.size());
            return true;
        }

        std::mt19937& Rng()
        {
            static std::mt19937 r{ std::random_device{}() };
            return r;
        }

        // whatever the tools changed outside this file's own state is put back (before a session's state is dropped)
        void DropDildo();
        void DropGem();
        void SwapOut();
        void EndTools()
        {
            DropDildo();
            DropGem();
            SwapOut();
            DropGraft();
            Sfx::VoiceStop();
            S.mouthWant = 0.0f, S.mouthNow = 0.0f;
            if (S.mouthWas) ApplyMouth(0.0f);
            MyClothes(false);
        }

        // His climax (a right click with the gauge full): OStrands' semen from the tip as it is, SexLab's cumshot sound, and as
        // SexLab would have it - her cum layers, Fill Her Up, Soul Gem Oven (the scripts' OnCum) - by where it went
        void Shoot(RE::Actor* a)
        {
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (S.tool != "penis" || !pl || !a) return;
            if (S.cum < 100.0f) return Note("아직이다");
            if (!S.penisOn) return Note("자지를 대고 있어야 한다");
            S.cum = 0.0f, S.cumFullTold = false, S.teased = false;
            S.shootT = 0.0f;   // (the shaft throbs with each spurt)
            int inHole = -1;
            if (auto* r3 = a->Get3D(false); r3 && S.shaftOn && S.shaftHole >= 0 && !S.shaftCovered && S.aim == 0 && S.shaftDepth > 0.3f * r3->world.scale) inHole = S.shaftHole;
            const bool shot = inHole >= 0 ? EjaculateIn(pl, a, inHole) : EjaculateNow(pl, a);
            if (cfg.sounds) Sfx::SexLab(Sfx::SL::kOrgasm, S.shaftTip, cfg.sfxVolume);
            // where it went: the part held, or (held under the view) what it points at
            int  fx = -1, hole = -1;   // fx: SexLab's cum layer (0 vaginal, 1 anal, 2 oral); hole: inside her (0 vagina, 1 anus, 2 mouth)
            auto* root = a->Get3D(false);
            if (S.aim > 0 && root) {
                const RE::NiPoint3 o = S.shaftTip, d = S.shaftWay;
                const RE::NiPoint3 front = root->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                float              bestT = 1e9f;
                const auto         test = [&](const char* a_bone, const RE::NiPoint3& a_off, int a_fx) {
                    auto* b = Bone(root, a_bone);
                    if (!b) return;
                    const RE::NiPoint3 p = b->world.translate + a_off;
                    const float        t = (p - o).Dot(d);
                    if (t < 0.0f || t > 400.0f) return;
                    if ((o + d * t - p).Length() < 14.0f * root->world.scale && t < bestT) bestT = t, fx = a_fx;
                };
                test("NPC Head [Head]", {}, 2);
                test("NPC Spine2 [Spn2]", {}, 2);
                test("NPC Pelvis [Pelv]", front * (6.0f * root->world.scale), d.Dot(front) < 0.0f ? 0 : 1);
                test("NPC Pelvis [Pelv]", front * (-8.0f * root->world.scale), 1);
            } else if (const ZoneDef* z = ZoneById(S.handZone)) {
                const std::string_view id = z->id;
                const bool             in = S.shaftDepth > 0.3f * (root ? root->world.scale : 1.0f) && !S.shaftCovered;
                if (id == "vagina") fx = 0, hole = in ? 0 : -1;
                else if (id == "anus") fx = 1, hole = in ? 1 : -1;
                else if (id == "lips") fx = 2, hole = in && S.handKind == "deep" ? 2 : -1;
                else if (z->breast >= 0) fx = 2;   // (her face / chest layer)
            }
            logger::info("touch: he comes - semen {}, cum layer {}, inside {}", shot ? "asked of OStrands" : "not available", fx, hole);
            S.arousal = std::min(100.0f, S.arousal + 6.0f);
            if (cfg.cumFx) {
                RE::Actor* who = a;
                RE::Actor* him = pl;
                CallScript("OnCum", RE::MakeFunctionArguments(std::move(who), std::move(him), std::move(fx), std::move(hole)));
            }
            S.pendTopic = hole == 0 ? "CameInPussy" : hole == 1 ? "CameInAss" : hole == 2 ? "CameInMouth" : "MaleOrgasmReactionSoft";
            S.pendDelay = 1.2f;
        }

        // her voice by how she takes it (IVDT's topics); the sounds of what goes on (PPA's impacts and wet sounds where
        // something goes in - Recoiling Buns ripples on PPA's impacts - SexLab's sucking / squishing)
        void Sounds(RE::Actor* a, float a_dt)
        {
            const float ar = S.arousal / 100.0f;
            S.twitchWait = std::max(0.0f, S.twitchWait - a_dt);
            // ---- what goes on
            if (cfg.sounds) {
                // a shaft in a hole
                if (S.shaftOn && S.shaftHole >= 0 && !S.shaftCovered) {
                    const float d = S.shaftDepth, v = a_dt > 1e-4f ? (d - S.lastDepth) / a_dt : 0.0f;
                    const bool  in = S.shaftHole == 2 ? d > -1.5f : d > 0.3f;   // (at her lips the kiss counts)
                    const auto  hole = S.shaftHole == 0 ? Sfx::Hole::kVagina : S.shaftHole == 1 ? Sfx::Hole::kAnus : Sfx::Hole::kMouth;
                    if (in && !S.wasIn) {   // going in
                        Sfx::SexLab(S.shaftHole == 2 ? Sfx::SL::kSuck : Sfx::SL::kSquish, S.shaftTip, cfg.sfxVolume * 0.8f);
                        if (S.shaftHole < 2) S.pendTopic = S.shaftHole == 1 ? "InsertionAnalSlow" : "InsertionGeneric", S.pendDelay = 0.15f;
                        S.deepPeak = 0.0f;
                    }
                    if (!in && S.wasIn && S.deepPeak > 4.0f && S.shaftHole < 2 && std::uniform_int_distribution<int>(0, 2)(Rng()) == 0)
                        S.pendTopic = "PullOut", S.pendDelay = 0.2f;
                    S.wasIn = in;
                    if (in) S.deepPeak = std::max(S.deepPeak, d);
                    // wet while it moves in her; an impact where a fast thrust stops deep in her
                    if (in && std::fabs(v) > 3.0f && (S.wetWait -= a_dt) <= 0.0f) {
                        Sfx::Ppa(hole, false, S.shaftTip, cfg.sfxVolume * std::clamp(std::fabs(v) / 30.0f, 0.3f, 1.0f));
                        S.wetWait = 0.12f + 0.25f * (1.0f - std::clamp(std::fabs(v) / 40.0f, 0.0f, 1.0f));
                    }
                    if (v > 0.0f) S.inSpeed = std::max(S.inSpeed, v);
                    else if (S.inSpeed > 0.0f) {
                        if (S.inSpeed > 10.0f && d > 2.0f) {
                            Sfx::Ppa(hole, true, S.shaftTip, cfg.sfxVolume * std::clamp(S.inSpeed / 60.0f, 0.4f, 1.2f));
                            static const bool sceneExpr = GetModuleHandleA("SLSceneExpression.dll") != nullptr;
                            if (cfg.sceneExpr && sceneExpr && S.shaftHole < 2 && S.twitchWait <= 0.0f) {   // (her waist gives a little)
                                S.twitchWait = 0.35f;
                                if (auto* vm = VM()) {
                                    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
                                    RE::Actor* who = a;
                                    float deg = std::clamp(S.inSpeed / 12.0f, 1.5f, 4.0f), gmin = 0.0f, gmax = 0.0f, rise = 0.05f, relax = 0.45f, hz = 3.5f, decay = 6.0f;
                                    std::int32_t count = 1;
                                    vm->DispatchStaticCall("SLBHeartEye", "TwitchOn",
                                        RE::MakeFunctionArguments(std::move(who), std::move(deg), std::move(count), std::move(gmin), std::move(gmax), std::move(rise), std::move(relax), std::move(hz), std::move(decay)), none);
                                }
                            }
                        }
                        S.inSpeed = 0.0f;
                    }
                    S.lastDepth = d;
                } else {
                    S.wasIn = false, S.inSpeed = 0.0f, S.lastDepth = -9.0f;
                }
                // a finger in her
                if (S.fingerDepth > -900.0f) {
                    const float d = S.fingerDepth, v = a_dt > 1e-4f ? (d - S.lastFinger) / a_dt : 0.0f;
                    const bool  in = d > 0.3f;
                    if (in && !S.fingerWas) S.pendTopic = "InsertionGeneric", S.pendDelay = 0.2f, Sfx::SexLab(Sfx::SL::kSquish, S.handAt, cfg.sfxVolume * 0.5f);
                    if (in && std::fabs(v) > 2.0f && (S.wetWait -= a_dt) <= 0.0f) {
                        Sfx::Ppa(S.handZone == "anus" ? Sfx::Hole::kAnus : Sfx::Hole::kVagina, false, S.handAt, cfg.sfxVolume * (0.25f + 0.45f * ar));
                        S.wetWait = 0.3f;
                    }
                    S.fingerWas = in, S.lastFinger = d;
                } else {
                    S.fingerWas = false, S.lastFinger = -999.0f;
                }
                // two fingers in her mouth
                if (S.mouthFinger > -8.0f) {
                    const float v = a_dt > 1e-4f ? (S.mouthFinger - S.lastMouthFinger) / a_dt : 0.0f;
                    if (S.mouthFinger > 0.3f && std::fabs(v) > 2.0f && (S.rubSoundWait -= a_dt) <= 0.0f) {
                        Sfx::Ppa(Sfx::Hole::kMouth, false, S.handAt, cfg.sfxVolume * 0.5f);
                        S.rubSoundWait = 0.5f;
                    }
                    S.lastMouthFinger = S.mouthFinger;
                }
                // a hand rubbing her wet
                if (S.handOn && S.stimHold > 0.0f && S.rubSpeed > 0.15f && ar > 0.3f && (S.handZone == "vagina" || S.handZone == "anus") && S.fingerDepth < -900.0f &&
                    (S.rubSoundWait -= a_dt) <= 0.0f) {
                    Sfx::Ppa(Sfx::Hole::kVagina, false, S.handAt, cfg.sfxVolume * (0.15f + 0.35f * ar));
                    S.rubSoundWait = 0.45f;
                }
                // his penis rubbing her elsewhere (her breasts, her hand, her armpit): a softer mixed sound now and then
                if (S.shaftOn && S.shaftHole < 0 && S.aim == 0) {
                    const float d = S.shaftDepth, v = a_dt > 1e-4f && S.shaftRubLast > -90.0f ? (d - S.shaftRubLast) / a_dt : 0.0f;
                    S.shaftRubLast = d;
                    if ((std::fabs(v) > 3.0f || S.rubSpeed > 0.1f) && (S.rubSoundWait -= a_dt) <= 0.0f) {
                        Sfx::SexLab(Sfx::SL::kMixed, S.shaftTip, cfg.sfxVolume * 0.45f);
                        S.rubSoundWait = 0.3f + 0.45f * (1.0f - std::clamp(std::fabs(v) / 40.0f, 0.0f, 1.0f));
                    }
                } else S.shaftRubLast = -99.0f;
            }
            // ---- her voice
            if (!cfg.voice || !a) return;
            if (S.pendDelay >= 0.0f && (S.pendDelay -= a_dt) < 0.0f) {
                if (!S.pendTopic.empty()) Sfx::Voice(a, S.pendTopic, cfg.voiceVolume, true);
                S.pendTopic.clear();
                S.voiceWait = 2.5f;
            }
            if ((S.voiceWait -= a_dt) > 0.0f || Sfx::VoicePlaying()) return;
            const bool touched = S.stimHold > 0.0f || (S.shaftOn && S.aim == 0);   // (held under the view is no touch)
            const bool inMouth = (S.shaftOn && S.shaftHole == 2 && S.aim == 0) || S.mouthFinger > 0.3f;   // (his penis at her lips, the kiss too: her mouth's sounds, not her moans)
            const bool inHer = (S.shaftOn && S.shaftHole >= 0 && S.shaftHole < 2 && S.shaftDepth > 0.3f) || S.fingerDepth > 0.3f;
            const auto pick = [](std::initializer_list<const char*> a_list) {
                std::vector<const char*> v(a_list);
                return std::string(v[std::uniform_int_distribution<std::size_t>(0, v.size() - 1)(Rng())]);
            };
            std::string topic;
            if (inMouth) topic = ar > 0.6f ? "BlowjobActionIntense" : "BlowjobActionSoft";
            else if (!touched) topic = ar >= 0.25f || (S.climaxes > 0 && S.afterglow < 8.0f) ? "BreathySoft" : "";   // (nothing on her: she only breathes)
            else if (cfg.displeasure && S.displeasure >= 60.0f) topic = "Unamused";
            else if (S.climaxes > 0 && S.afterglow < 8.0f) topic = "BreathyIntense";
            else if (ar >= 0.85f) topic = pick({ "NearOrgasmNoises", "NearOrgasmNoises", "NearOrgasmExclamations" });
            else if (ar >= 0.6f) topic = inHer ? pick({ "PenetrativeCommentsIntense", "BreathyIntense", "PenetrativeGrunts" }) : pick({ "ForeplayIntense", "BreathyIntense", "SensitivePleasure" });
            else if (ar >= 0.3f) topic = inHer ? pick({ "PenetrativeCommentsSoft", "BreathySoft", "BreathySoft" }) : pick({ "ForeplaySoft", "BreathySoft", "SensitivePleasure" });
            else topic = pick({ "BreathySoft", "Oh" });
            if (!topic.empty()) Sfx::Voice(a, topic, cfg.voiceVolume * (touched ? 1.0f : 0.7f), false);
            std::uniform_real_distribution<float> jitter(0.0f, 1.2f);
            S.voiceWait = (touched ? 4.5f - 2.7f * ar : 7.0f - 3.5f * ar) + jitter(Rng());
        }

        // His genitals' mesh drawn from bones of our own while the tool places it: its skin's bones are swapped for proxies no
        // one else writes (CBPC simulates his scrotum and set it back where he stands - the mesh stretched across the room)
        struct SkinSwap
        {
            RE::NiPointer<RE::NiAVObject>              geo;
            std::vector<RE::NiPointer<RE::NiAVObject>> real;
            std::vector<RE::NiPointer<RE::NiNode>>     proxy;
        };
        std::vector<SkinSwap> g_swaps;
        void SwapOut()
        {
            for (auto& w : g_swaps) {
                auto* geo = w.geo ? w.geo->AsGeometry() : nullptr;
                auto* skin = geo ? geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
                if (!skin || !skin->bones) continue;
                for (std::size_t i = 0; i < w.real.size(); ++i) {
                    skin->bones[i] = w.real[i].get();
                    if (skin->boneWorldTransforms && w.real[i]) skin->boneWorldTransforms[i] = &w.real[i]->world;
                }
            }
            g_swaps.clear();
        }
        SkinSwap* SwapIn(RE::NiAVObject* a_geo)
        {
            for (auto& w : g_swaps)
                if (w.geo.get() == a_geo) return &w;
            auto* geo = a_geo ? a_geo->AsGeometry() : nullptr;
            auto* skin = geo ? geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
            if (!skin || !skin->skinData || !skin->bones) return nullptr;
            SkinSwap           w;
            const std::uint32_t n = skin->skinData->GetBoneCount();
            w.geo.reset(a_geo);
            for (std::uint32_t i = 0; i < n; ++i) {
                RE::NiNode* p = RE::NiNode::Create(0);
                if (skin->bones[i]) p->world = skin->bones[i]->world, p->name = skin->bones[i]->name;
                w.real.emplace_back(skin->bones[i]);
                w.proxy.emplace_back(p);
            }
            for (std::uint32_t i = 0; i < n; ++i) {
                skin->bones[i] = w.proxy[i].get();
                if (skin->boneWorldTransforms) skin->boneWorldTransforms[i] = &w.proxy[i]->world;
            }
            g_swaps.push_back(std::move(w));
            return &g_swaps.back();
        }

        // The soul gem tool: the picked gem's model held at his finger going into her; deep in, Soul Gem Oven inserts it
        // (the scripts' OnGem: its own insertion, its own limit)
        RE::NiPointer<RE::NiAVObject> g_gemToy;
        RE::FormID                    g_gemToyId = 0;
        void DropGem()
        {
            if (g_gemToy && g_gemToy->parent) g_gemToy->parent->DetachChild(g_gemToy.get());
        }
        std::unordered_map<RE::FormID, float> g_gemRadius;   // a gem model's radius (its mesh bound, model units)
        std::unordered_map<RE::FormID, RE::NiPoint3> g_gemCentre;   // ... and its middle (a model's origin is not its middle)
        RE::NiAVObject* GemToy(RE::NiAVObject* a_herRoot, RE::FormID a_id);
        // the gem in front of the finger: its length in the world (as PlaceGem scales it)
        float GemLength(RE::NiAVObject* a_herRoot, RE::FormID a_id)
        {
            const float k = a_herRoot->world.scale;
            if (!a_id) return 3.0f * k;
            if (!g_gemRadius.contains(a_id)) (void)GemToy(a_herRoot, a_id);
            const auto it = g_gemRadius.find(a_id);
            const float r = it != g_gemRadius.end() && it->second > 0.1f ? it->second : 3.0f;
            return 2.0f * r * 0.55f * k;
        }
        RE::NiAVObject* GemToy(RE::NiAVObject* a_herRoot, RE::FormID a_id)
        {
            if (g_gemToyId != a_id) {
                DropGem();
                g_gemToy.reset(), g_gemToyId = a_id;
                auto* gem = RE::TESForm::LookupByID(a_id);
                auto* model = gem ? gem->As<RE::TESModel>() : nullptr;
                if (model && model->GetModel() && *model->GetModel()) {
                    RE::NiPointer<RE::NiNode>         node;
                    RE::BSModelDB::DBTraits::ArgsType args;
                    std::string                       path = std::string("meshes\\") + model->GetModel();
                    RE::BSModelDB::Demand(path.c_str(), node, args);
                    if (!node) RE::BSModelDB::Demand(model->GetModel(), node, args);
                    if (auto* copy = node ? node->Clone() : nullptr) g_gemToy.reset(static_cast<RE::NiAVObject*>(copy));
                    if (g_gemToy) {   // (its size: the largest mesh bound in it, from its origin)
                        float        r = 0.0f;
                        RE::NiPoint3 c;
                        const std::function<void(RE::NiAVObject*, int)> each = [&](RE::NiAVObject* o, int depth) {
                            if (!o || depth > 8) return;
                            if (auto* g = o->AsGeometry()) {   // (the biggest piece of it: the gem itself)
                                const auto& b = g->GetModelData().modelBound;
                                if (b.radius > r) r = b.radius, c = b.center;
                            }
                            if (auto* n = o->AsNode())
                                for (auto& c : n->GetChildren())
                                    if (c) each(c.get(), depth + 1);
                        };
                        each(g_gemToy.get(), 0);
                        g_gemRadius[a_id] = r, g_gemCentre[a_id] = c;
                        logger::info("touch: the gem tool - {:08X} measures {:.1f} (radius) about ({:.1f}, {:.1f}, {:.1f}) (model units)", a_id, r, c.x, c.y, c.z);
                    }
                    logger::info("touch: the gem tool - '{}' {}", model->GetModel(), g_gemToy ? "loaded" : "not loaded");
                }
            }
            if (!g_gemToy) return nullptr;
            auto* parent = a_herRoot->parent ? a_herRoot->parent : a_herRoot->AsNode();
            if (parent && g_gemToy->parent != parent) DropGem(), parent->AttachChild(g_gemToy.get(), true);
            return g_gemToy->parent ? g_gemToy.get() : nullptr;
        }
        void SetGem(RE::NiAVObject* a_obj, RE::FormID a_id, const RE::NiPoint3& a_tip, const RE::NiPoint3& a_way, const RE::NiPoint3& a_palm, float a_scale, float a_side)
        {
            const RE::NiPoint3 Y = a_palm * -1.0f, Z = a_way * -1.0f;   // (turned 180: its long axis against the way in)
            const RE::NiPoint3 X = Y.Cross(Z);
            const float        r = g_gemRadius.contains(a_id) ? g_gemRadius[a_id] : 3.0f;
            const RE::NiPoint3 c = g_gemCentre.contains(a_id) ? g_gemCentre[a_id] : RE::NiPoint3{};
            // its middle on the finger's line, its back at the tip
            const RE::NiPoint3 origin = a_tip + a_way * (r * a_scale) - (X * (c.x * a_side) + Y * (c.y * a_side) + Z * c.z) * a_scale;
            RE::NiTransform w;
            w.rotate = Columns(X * a_side, Y * a_side, Z);   // (thinner sideways: the columns across it shorter)
            w.translate = origin;
            w.scale = a_scale;
            if (auto* p = a_obj->parent) {
                const RE::NiMatrix3 back = p->world.rotate.Transpose();
                const float         ps = p->world.scale > 1e-4f ? p->world.scale : 1.0f;
                a_obj->local.rotate = back * w.rotate;
                a_obj->local.translate = (back * (origin - p->world.translate)) * (1.0f / ps);
                a_obj->local.scale = a_scale / ps;
            }
            const auto set = [&](auto&& self, RE::NiAVObject* o, int depth) -> void {
                o->world = w;
                o->worldBound.center = a_tip, o->worldBound.radius = 40.0f * a_scale;
                if (auto* node = depth < 4 ? o->AsNode() : nullptr)
                    for (auto& ch : node->GetChildren())
                        if (ch) self(self, ch.get(), depth + 1);
            };
            set(set, a_obj, 0);
        }
        void PlaceGem(RE::NiAVObject* a_herRoot, const RE::NiPoint3& a_tip, const RE::NiPoint3& a_way, const RE::NiPoint3& a_palm)
        {
            if (g_gemToy) g_gemToy->SetAppCulled(true);
            if (S.tool != "gem" || S.fingerDepth < -900.0f) {
                S.gemGrab = false;   // (let go in her: it stays there)
                return;
            }
            auto* her = RE::TESForm::LookupByID<RE::Actor>(S.targetId);
            if (!her) return;
            const float k = a_herRoot->world.scale;
            // (standing: its long axis along the way in; smaller the deeper it is - nothing shows through her belly)
            const float shrink = 1.0f - 0.65f * std::clamp(S.fingerDepth / std::max(S.gemNeed, 1.0f * k), 0.0f, 1.0f);
            if (S.gemOutMode) {   // two fingers in, the gem taken deep in her, pulled out
                if (S.gemInside <= 0 || !S.gemInsideForm) return;
                if (!S.gemGrab && S.fingerDepth > S.gemNeed) {
                    S.gemGrab = true, S.strForce = true, S.strForceN = 5;   // (a gem out of her: many strands)
                    if (cfg.sounds) Sfx::SexLab(Sfx::SL::kSquish, a_tip, cfg.sfxVolume);
                    logger::info("touch: the gem tool - a gem taken in her");
                }
                if (!S.gemGrab) return;
                auto* held = GemToy(a_herRoot, S.gemInsideForm);
                if (!held) return;
                held->SetAppCulled(false);
                const float inside = std::clamp((S.fingerDepth + S.gemLen) / std::max(S.gemLen, 0.1f), 0.0f, 1.0f);
                SetGem(held, S.gemInsideForm, a_tip, a_way, a_palm, 0.55f * k * shrink, 1.0f - (0.25f + 0.05f * GemSize(S.gemInsideForm)) * inside);
                return;   // (his when the mouse lets go with it all outside her: GemRelease)
            }
            if (!S.gemSel || S.gemIn) return;
            if (S.fingerDepth >= S.gemNeed && !S.gemDeposited) {   // (past the point it stays in her: left there, the finger comes back empty)
                S.gemDeposited = true;
                S.strForce = true, S.strForceN = 2;
                if (cfg.sounds) Sfx::SexLab(Sfx::SL::kSquish, a_tip, cfg.sfxVolume);
                logger::info("touch: the gem tool - {:08X} left deep in her (goes in when the mouse lets go)", S.gemSel);
            }
            if (S.gemDeposited) return;
            auto* toy = GemToy(a_herRoot, S.gemSel);
            if (!toy) return;
            toy->SetAppCulled(false);
            {   // (past her entrance thinner sideways - a big one more - so it doesn't show through her)
                const float inside = std::clamp((S.fingerDepth + S.gemLen) / std::max(S.gemLen, 0.1f), 0.0f, 1.0f);
                SetGem(toy, S.gemSel, a_tip, a_way, a_palm, 0.55f * k * shrink, 1.0f - (0.25f + 0.05f * GemSize(S.gemSel)) * inside);
            }
            // (in her when the mouse lets go with it deep enough: GemRelease)
        }
        // the mouse let go of the gem tool: a gem deep enough goes in; one taken out and all outside her is his; else it stays
        void GemRelease()
        {
            if (S.tool != "gem" || (S.fingerDepth < -900.0f && !S.gemDeposited)) return;
            auto* her = RE::TESForm::LookupByID<RE::Actor>(S.targetId);
            auto* him = RE::PlayerCharacter::GetSingleton();
            if (!her || !him) return;
            if (!S.gemOutMode && S.gemSel && !S.gemIn && (S.gemDeposited || S.fingerDepth >= S.gemNeed)) {
                S.gemIn = true, S.gemDeposited = false;
                if (g_gemToy) g_gemToy->SetAppCulled(true);
                RE::Actor*   who = her;
                RE::TESForm* gem = RE::TESForm::LookupByID(S.gemSel);
                RE::Actor*   me = him;
                CallScript("OnGem", RE::MakeFunctionArguments(std::move(who), std::move(gem), std::move(me)));
                if (cfg.sounds) Sfx::SexLab(Sfx::SL::kSquish, S.handAt, cfg.sfxVolume);
                logger::info("touch: the gem tool - {:08X} in her (let go deep enough)", S.gemSel);
            } else if (S.gemOutMode && S.gemGrab) {
                S.gemGrab = false;
                if (g_gemToy) g_gemToy->SetAppCulled(true);
                if (S.fingerDepth <= -S.gemLen) {   // (all of it outside her)
                    S.gemInside = std::max(0, S.gemInside - 1);
                    RE::Actor* who = her;
                    RE::Actor* me = him;
                    CallScript("OnGemOut", RE::MakeFunctionArguments(std::move(who), std::move(me)));
                    if (cfg.sounds) Sfx::SexLab(Sfx::SL::kSquish, S.handAt, cfg.sfxVolume);
                    logger::info("touch: the gem tool - a gem out of her (let go outside her)");
                } else logger::info("touch: the gem tool - let go of the gem still in her: it stays");
            }
        }

        // The penis tool: his own genitals set down at the held part. Every bone their mesh is skinned to is turned and moved
        // as one piece: the shaft (its base bone to its last) along the part's way into her, its top kept up. The mouse up /
        // down moves it in and out (S.rubPos), sideways a little (S.penisSide). Nothing of his body is drawn but this.
        void PlacePenis(RE::NiAVObject* a_herRoot, float a_dt)
        {
            S.penisOn = false, S.shaftOn = false, S.shaftHole = -1;
            struct SwapGuard   // (whatever way this returns without placing it, the mesh's own bones come back)
            {
                ~SwapGuard()
                {
                    if (!S.penisOn && !g_swaps.empty()) SwapOut();
                }
            } swapGuard;
            auto* pl = RE::PlayerCharacter::GetSingleton();
            auto* mine = pl ? pl->Get3D(false) : nullptr;
            auto* her = RE::TESForm::LookupByID<RE::Actor>(S.targetId);
            const ZoneDef* z = ZoneById(S.handZone);
            const bool dildo = S.tool == "dildo";
            const bool aiming = S.tool == "penis" && S.aim > 0;
            S.toolAge += a_dt;
            if (g_dildo) g_dildo->SetAppCulled(true);
            if (!ShaftTool() || (!dildo && !cfg.hidePlayer) || S.poseMode || !mine || !her ||
                (!aiming && (S.stimHold <= 0.0f || !z || PenisGain(*z) <= 0.0f))) {
                S.penisSet = false;
                return;
            }
            RE::NiAVObject* toy = dildo ? Dildo(a_herRoot) : nullptr;
            if (dildo && !toy) return;
            if (!dildo && S.penisGeos.empty()) {
                if (S.toolAge > 0.3f) GraftGenitals(pl);   // (his clothes cover his own: TNG's model hung on his skeleton; found next frame)
                if (!S.penisTold && S.toolAge > 3.0f) S.penisTold = true, Note("자지 메시를 찾지 못했다"), logger::warn("touch: the penis tool - no genitals mesh found on him");
                return;
            }
            // the shaft's bones, its base to its last
            std::vector<RE::NiAVObject*> chain;
            if (!dildo)
                for (const char* n : { "NPC GenitalsBase [GenBase]", "NPC Genitals01 [Gen01]", "NPC Genitals02 [Gen02]", "NPC Genitals03 [Gen03]", "NPC Genitals04 [Gen04]",
                         "NPC Genitals05 [Gen05]", "NPC Genitals06 [Gen06]" })
                    if (auto* bone = Bone(mine, n)) chain.push_back(bone);
            if (!dildo && chain.size() < 3) return;
            if (!dildo && !S.erect) {   // (his penis is there now: up)
                S.erect = true;
                pl->NotifyAnimationGraph("SOSFastErect");
            }
            const float  k = a_herRoot->world.scale;
            const bool   inMouth = !aiming && z && std::string_view(z->id) == "lips";
            const float  shrink = inMouth ? 0.7f : 1.0f;   // (in her mouth: smaller)
            const float  toyScale = cfg.dildoScale * k * shrink;
            RE::NiPoint3 axis{ 0.0f, 1.0f, 0.0f };
            float        chainLength = 0.0f;
            if (!dildo) {
                axis = chain.back()->world.translate - chain.front()->world.translate;
                axis.Unitize();
                for (std::size_t i = 1; i < chain.size(); ++i) chainLength += (chain[i]->world.translate - chain[i - 1]->world.translate).Length();
            }
            const float length = dildo ? 10.0f * toyScale : (chainLength + 3.5f * mine->world.scale) * shrink;   // (the glans is past the last bone)
            if (length < 3.0f) return;

            const RE::NiPoint3 front = a_herRoot->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            const RE::NiPoint3 across = a_herRoot->world.rotate * RE::NiPoint3{ 1.0f, 0.0f, 0.0f };
            const RE::NiPoint3 zUp{ 0.0f, 0.0f, 1.0f };
            RE::NiPoint3       at, into;          // where it enters / touches, the way in
            float              end = length * 0.85f;   // the tip's way past that with the mouse all the way up
            float              start = -4.0f * k;      // ... and all the way down (outside her)
            bool               circle = false;         // on her nipple: set down once, the mouse circles it
            bool               sumata = false;         // along her clothed crotch
            RE::NiAVObject*    fist = nullptr;         // her hand closed about it
            bool               fistLeft = false;
            const std::string_view id = aiming ? std::string_view("aim") : std::string_view(z->id);
            S.shaftCovered = !aiming && z->cover != kNone && Covered(her, z->cover);
            if (aiming) {
                // under the view, as if held there (the middle button); let go: where it was
                if (S.aim == 1)
                    if (auto* cam = RE::Main::WorldRootCamera()) {
                        const auto&        m = cam->world.rotate;   // (a camera looks along its x, its y is up)
                        const RE::NiPoint3 fwd{ m.entry[0][0], m.entry[1][0], m.entry[2][0] }, up{ m.entry[0][1], m.entry[1][1], m.entry[2][1] };
                        S.aimBase = cam->world.translate + fwd * (8.0f * k) - up * (13.0f * k);
                        RE::NiPoint3 way = cam->world.translate + fwd * 90.0f + up * 26.0f - S.aimBase;   // (its semen to the middle of the view: it falls on the way)
                        way.Unitize();
                        S.aimWay = way;
                    }
                into = S.aimWay, at = S.aimBase + into * length, start = end = 0.0f;
            } else {
                if (!ZoneAt(*z, a_herRoot, at)) return;
                if (id == "vagina") {
                    auto* l = Bone(a_herRoot, "NPC L Pussy02");
                    auto* r = Bone(a_herRoot, "NPC R Pussy02");
                    if (l && r) at = (l->world.translate + r->world.translate) * 0.5f - front * (0.6f * k);
                    into = zUp * 0.8f - front * 0.6f;
                    RE::NiPoint3 entry, wayIn;
                    if (PpaEntry(id, a_herRoot, entry, wayIn)) at = entry, into = wayIn;
                    S.shaftHole = 0;
                    if (S.shaftCovered)   // her clothes on: slid along her crotch, front to back, under it (as a hand rubs her)
                        if (auto* pel = Bone(a_herRoot, "NPC Pelvis [Pelv]")) {
                            const RE::NiPoint3 pUp = pel->world.rotate * RE::NiPoint3{ 0.0f, 0.0f, 1.0f }, pFront = pel->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                            at = at - pUp * (1.4f * k);
                            into = pFront * -1.0f;
                            start = -6.0f * k, end = 5.0f * k;
                            sumata = true;
                        }
                } else if (id == "anus") {
                    into = zUp * 0.7f + front * 0.7f;
                    RE::NiPoint3 entry, wayIn;
                    if (PpaEntry(id, a_herRoot, entry, wayIn)) at = entry, into = wayIn;
                    S.shaftHole = 1;
                } else if (id == "lips") {
                    RE::NiPoint3 fwd, fup;   // into her mouth: along her face, whichever way her head is turned
                    const bool face = FaceAxes(a_herRoot, fwd, fup);
                    into = face ? fwd * -1.0f : front * -1.0f;
                    // a kiss of its tip against her upper lip (shallow), or all of it from further out (deep) - the tip's own
                    // way past her lips either way, whatever the shaft's size
                    if (S.handKind == "deep") {
                        start = -7.0f * k, end = length * 0.85f;
                        if (face) at = at - fup * (1.0f * k);   // (a little lower)
                    }
                    else {
                        if (face) at = at + fup * ((dildo ? -2.0f : -1.0f) * k);   // (the ivory against her upper lip; his penis a little below her mouth's middle)
                        start = -3.0f * k, end = 0.6f * k;
                    }
                    if (face) at = at + fup * (S.shaftUp * k);   // (the wheel: up / down)
                    S.shaftHole = 2;
                } else if (id.starts_with("nipple") || id.starts_with("butt") || id.starts_with("breast")) {
                    // its tip on her nipple (her buttock), from her front (behind her): where it was at the press (her mesh isn't followed)
                    auto* chest = Bone(a_herRoot, id.starts_with("butt") ? "NPC Pelvis [Pelv]" : "NPC Spine2 [Spn2]");
                    if (!chest) chest = a_herRoot;
                    RE::NiPoint3 tipAt = at, tipOut = front;
                    if (auto it = S.snapped.find(z->id); it != S.snapped.end()) tipAt = it->second.tip, tipOut = it->second.out;
                    if (!S.nipSet) S.gripL = ToLocal(chest, tipAt), S.gripOutL = DirLocal(chest, tipOut), S.nipSet = true, S.nipX = S.nipY = 0.0f;
                    at = ToWorld(chest, S.gripL);
                    into = DirWorld(chest, S.gripOutL) * -1.0f + zUp * 0.3f;
                    circle = true;
                } else if (id == "cleavage") {
                    // in the middle of the two, close to her chest, along her chest's own up: from under them to above them
                    RE::NiPoint3 l = at, r = at;
                    if (auto it = S.snapped.find("breastL"); it != S.snapped.end()) l = it->second.at;
                    if (auto it = S.snapped.find("breastR"); it != S.snapped.end()) r = it->second.at;
                    auto*              chest = Bone(a_herRoot, "NPC Spine2 [Spn2]");
                    const RE::NiPoint3 cUp = chest ? chest->world.rotate * RE::NiPoint3{ 0.0f, 0.0f, 1.0f } : zUp;
                    const RE::NiPoint3 cFront = chest ? chest->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f } : front;
                    at = (l + r) * 0.5f - cUp * (6.0f * k) - cFront * ((S.shaftCovered ? -1.0f : 2.2f) * k);   // (over her clothes: on them)
                    into = cUp * 0.97f - cFront * 0.12f;
                    end = std::min(length * 1.1f, 22.0f * k), start = -3.0f * k;
                } else if (id.starts_with("hand")) {
                    // through her hand: along her forearm's way, toward her wrist
                    auto* fore = Bone(a_herRoot, id == "handL" ? "NPC L Forearm [LLar]" : "NPC R Forearm [RLar]");
                    auto* hand = Bone(a_herRoot, id == "handL" ? "NPC L Hand [LHnd]" : "NPC R Hand [RHnd]");
                    into = fore && hand ? fore->world.translate - hand->world.translate : front * -1.0f;
                    end = length * 0.7f;
                    // in her hand: across her palm, in front of it, away from the camera; her fingers close about it
                    const bool left = id == "handL";
                    const char c = left ? 'L' : 'R';
                    auto*      f1 = Bone(a_herRoot, std::format("NPC {} Finger10 [{}F10]", c, c).c_str());
                    auto*      f2 = Bone(a_herRoot, std::format("NPC {} Finger20 [{}F20]", c, c).c_str());
                    auto*      f4 = Bone(a_herRoot, std::format("NPC {} Finger40 [{}F40]", c, c).c_str());
                    auto*      t0 = Bone(a_herRoot, std::format("NPC {} Finger00 [{}F00]", c, c).c_str());
                    if (hand && f1 && f2 && f4 && t0) {
                        RE::NiPoint3 fd = f2->world.translate - hand->world.translate;
                        RE::NiPoint3 thru = f4->world.translate - f1->world.translate;
                        RE::NiPoint3 palmN = (t0->world.translate - hand->world.translate).Cross(fd) * (left ? -1.0f : 1.0f);
                        if (fd.Unitize() > 1e-4f && thru.Unitize() > 1e-4f) {
                            palmN = palmN - fd * palmN.Dot(fd);
                            if (palmN.Unitize() > 1e-4f) {
                                // (her fingers closed first: the shaft through the middle of them - between their roots and their tips)
                                CloseHerHand(a_herRoot, left, hand, std::clamp(1.0f - std::fabs(S.shaftDepth - 1.3f * k) / (1.8f * k), 0.0f, 1.0f));
                                auto* f12 = Bone(a_herRoot, std::format("NPC {} Finger12 [{}F12]", c, c).c_str());
                                auto* f42 = Bone(a_herRoot, std::format("NPC {} Finger42 [{}F42]", c, c).c_str());
                                const RE::NiPoint3 roots = (f1->world.translate + f4->world.translate) * 0.5f;
                                at = f12 && f42 ? (roots + (f12->world.translate + f42->world.translate) * 0.5f) * 0.5f + palmN * (0.3f * k) : roots + palmN * (1.8f * k);
                                at = at + (hand->world.translate - roots) * 0.35f;   // (nearer her wrist)
                                into = thru;
                                // (its way across her palm as her hand has it - never by the camera)
                                end = length * 0.75f;
                                fist = hand, fistLeft = left;
                            }
                        }
                    }
                } else {   // her armpit: from her front to her back, under her arm (lower than its zone)
                    into = front * -1.0f + zUp * 0.15f;
                    end = length * 0.7f;
                    at = at - zUp * (2.0f * k);
                    // her arm raised past 70 degrees: its tip circles in her armpit's hollow (as on a nipple)
                    const bool left = id == "armpitL";
                    auto*      upper = Bone(a_herRoot, left ? "NPC L UpperArm [LUar]" : "NPC R UpperArm [RUar]");
                    auto*      fore = Bone(a_herRoot, left ? "NPC L Forearm [LLar]" : "NPC R Forearm [RLar]");
                    auto*      chest = Bone(a_herRoot, "NPC Spine2 [Spn2]");
                    if (upper && fore && chest) {
                        RE::NiPoint3 arm = fore->world.translate - upper->world.translate;
                        if (arm.Unitize() > 1e-4f && arm.Dot(zUp * -1.0f) < 0.342f) {
                            at = upper->world.translate - zUp * (2.5f * k);
                            RE::NiPoint3 in = chest->world.translate - at;
                            in = in - zUp * in.Dot(zUp);
                            if (in.Unitize() > 1e-4f) into = in;
                            circle = true;
                        }
                    }
                }
                if (dildo) end = std::min(end, length * 0.78f);   // (its carved handle stays out)
                if (S.shaftCovered && S.shaftHole >= 0 && !sumata) end = -0.4f * k;   // (her clothes on: only its tip rubs her there)
            }
            if (into.Unitize() < 1e-4f) return;
            RE::NiPoint3 sideways = into.Cross(zUp);
            if (sideways.Unitize() < 1e-4f) sideways = across;

            // its tip: outside her with the mouse all the way down, as far in as it goes with it all the way up; a little sideways
            if (!aiming && !sumata && !S.shaftCovered && (S.shaftHole == 0 || S.shaftHole == 1 || (S.shaftHole == 2 && S.handKind == "deep")))
                start = std::min(start, -(0.2f * length + 1.5f * k));   // (all of it outside her and a fifth of it between)
            if (end - start > 1e-3f) {
                S.shaftT0 = std::clamp(-start / (end - start), 0.02f, 0.9f);
                S.shaftT1 = std::clamp((-start + 1.2f * k) / (end - start), S.shaftT0 + 0.02f, 0.95f);
            }
            const float  depth = aiming ? 0.0f : start + (end - start) * (S.rubPos * 0.5f + 0.5f);
            RE::NiPoint3 goal = at + into * depth + (aiming ? RE::NiPoint3{} : sideways * (S.penisSide * 0.7f * k));
            if (!aiming && S.strain > 0.0f) goal += sideways * (std::sin(S.age * 47.0f) * 0.12f * k * std::min(1.0f, S.strain * 4.0f));   // (pushing hard)
            if (circle) {
                S.nipX += S.walkX * 60.0f * k, S.nipY -= S.walkY * 60.0f * k;
                if (const float len = std::hypot(S.nipX, S.nipY); len > 1.4f * k) S.nipX *= 1.4f * k / len, S.nipY *= 1.4f * k / len;
                goal = at + sideways * S.nipX + sideways.Cross(into) * S.nipY + into * ((S.squeeze * 2.6f - 0.2f) * k);   // (the wheel presses it in)
            }
            S.walkX = S.walkY = 0.0f;
            if (id == "lips") S.mouthWant = std::clamp((depth + 0.6f * k) / (1.6f * k), 0.0f, 1.0f) * (S.handKind == "deep" ? 1.0f : 0.2f), S.mouthHeld = 0.3f;   // (opens as its tip arrives)   // (her mouth opens as it comes; a kiss: hardly)
            if (!S.penisSet || S.aim == 1) S.penisAt = goal, S.penisSet = true;
            S.penisAt += (goal - S.penisAt) * std::clamp(a_dt * 16.0f, 0.0f, 1.0f);
            // his climax: a spurt every half second or so, weaker each time - the shaft jerks up a little with each
            static constexpr float spurtAt[6] = { 0.05f, 0.62f, 1.18f, 1.78f, 2.42f, 3.10f }, spurtAmp[6] = { 1.0f, 0.9f, 0.75f, 0.6f, 0.45f, 0.3f };
            const auto spurt = [&](float a_t, float a_width) {
                float e = 0.0f;
                for (int j = 0; j < 6; ++j) e += spurtAmp[j] * std::exp(-((a_t - spurtAt[j]) / a_width) * ((a_t - spurtAt[j]) / a_width));
                return e;
            };
            if (S.shootT < 4.0f) S.shootT += a_dt;
            const RE::NiPoint3 jerk = S.shootT < 4.0f ? zUp * (0.35f * k * spurt(S.shootT, 0.06f)) : RE::NiPoint3{};
            const RE::NiPoint3 baseTo = S.penisAt + jerk - into * length;
            S.shaftOn = true, S.shaftDepth = depth, S.shaftTip = S.penisAt + jerk, S.shaftWay = into;

            // the turn: the shaft's way onto the way in, its top kept up (as much of "up" as is across the shaft)
            const auto frame = [&](const RE::NiPoint3& a_way, RE::NiMatrix3& a_out) {
                RE::NiPoint3 top = zUp - a_way * zUp.Dot(a_way);
                if (top.Unitize() < 0.2f) {
                    top = front - a_way * front.Dot(a_way);
                    if (top.Unitize() < 1e-4f) return false;
                }
                a_out = Columns(a_way, top, a_way.Cross(top));
                return true;
            };
            if (dildo) {
                RE::NiPoint3 top = zUp - into * zUp.Dot(into);
                if (top.Unitize() < 0.2f) {
                    top = front - into * front.Dot(into);
                    if (top.Unitize() < 1e-4f) return;
                }
                toy->SetAppCulled(false);
                SetDildo(toy, baseTo, into, top, toyScale, S.penisAt);   // (its curve upward)
                if (!S.penisTold) S.penisTold = true, logger::info("touch: the dildo - set down, {:.1f} units long", length);
                return;
            }
            RE::NiMatrix3 is, want;
            if (!frame(axis, is) || !frame(into, want)) return;
            const RE::NiMatrix3 turn = want * is.Transpose();
            const RE::NiPoint3  pivot = chain.front()->world.translate;

            // every bone his genitals' meshes are skinned to, once each
            std::vector<RE::NiAVObject*> bones;
            for (auto& g : S.penisGeos) {
                auto* geo = g ? g->AsGeometry() : nullptr;
                auto* skin = geo ? geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
                if (!skin || !skin->skinData || !skin->bones) continue;
                const std::uint32_t n = skin->skinData->GetBoneCount();
                for (std::uint32_t i = 0; i < n; ++i)
                    if (auto* bone = skin->bones[i]; bone && std::find(bones.begin(), bones.end(), bone) == bones.end()) bones.push_back(bone);
            }
            // (his penis laid straight: its bones one after the other along the way in, as far apart as they are)
            std::vector<RE::NiTransform> straight(chain.size());
            {
                float         along = 0.0f;
                RE::NiMatrix3 was = is;
                for (std::size_t i = 0; i < chain.size(); ++i) {
                    if (i > 0) along += (chain[i]->world.translate - chain[i - 1]->world.translate).Length() * shrink;
                    if (i + 1 < chain.size()) {   // (the last keeps the turn of the one before it)
                        RE::NiPoint3  part = chain[i + 1]->world.translate - chain[i]->world.translate;
                        RE::NiMatrix3 f;
                        if (part.Unitize() > 1e-4f && frame(part, f)) was = f;
                    }
                    straight[i].rotate = want * was.Transpose() * chain[i]->world.rotate;
                    straight[i].translate = baseTo + into * along;
                    straight[i].scale = chain[i]->world.scale * shrink;
                    if (S.shootT < 4.0f)   // (a bulge runs from his base to his tip with each spurt)
                        straight[i].scale *= 1.0f + 0.12f * spurt(S.shootT - 0.05f * float(i), 0.07f);
                }
            }
            (void)turn, (void)pivot;
            // the shaft's own bones too (others read his genitals' base: Recoiling Buns, PPA)
            for (std::size_t i = 0; i < chain.size(); ++i) chain[i]->world.translate = straight[i].translate, chain[i]->world.rotate = straight[i].rotate;
            // the mesh: from proxies - the shaft's bones straight, every other bone in its bind pose to the first shaft bone it has
            for (auto& g : S.penisGeos) {
                auto* geo = g ? g->AsGeometry() : nullptr;
                auto* skin = geo ? geo->GetGeometryRuntimeData().skinInstance.get() : nullptr;
                SkinSwap* w = skin && skin->skinData ? SwapIn(g.get()) : nullptr;
                if (!w) continue;
                const std::size_t n = w->real.size();
                int               ref = -1;
                RE::NiTransform   refT;
                for (std::size_t c = 0; c < chain.size() && ref < 0; ++c)
                    for (std::size_t i = 0; i < n; ++i)
                        if (w->real[i].get() == chain[c]) {
                            ref = int(i), refT = straight[c];
                            break;
                        }
                for (std::size_t i = 0; i < n; ++i) {
                    auto* real = w->real[i].get();
                    if (const auto it = std::find(chain.begin(), chain.end(), real); it != chain.end()) {
                        w->proxy[i]->world = straight[std::size_t(it - chain.begin())];
                    } else if (ref >= 0) {
                        // bind: bone i in skin space = inverse(skin-to-bone i); in the reference bone's space: S2B(ref) x inverse(S2B(i))
                        const RE::NiTransform rel = skin->skinData->boneData[ref].skinToBone * skin->skinData->boneData[i].skinToBone.Invert();
                        w->proxy[i]->world = refT * rel;
                    } else if (real) {
                        w->proxy[i]->world = real->world;
                    }
                }
            }
            S.penisOn = true;
            if (!S.handGeos.empty())   // (his skin's colour: under his clothes the genitals keep a plain one)
                if (auto* hand = TintOf(S.handGeos.front().get()))
                    for (auto& g : S.penisGeos) TintAll(g.get(), hand->tintColor);
            TipNow(pl, S.penisAt, into);   // (OStrands: his semen leaves from here)
            const float around = 50.0f * k;
            for (auto& g : S.penisGeos) {
                if (!g) continue;
                DrawAlways(g.get(), mine);
                for (auto* o2 = g.get(); o2; o2 = o2->parent) {
                    o2->worldBound.center = S.penisAt, o2->worldBound.radius = around;
                    if (o2 == mine) break;
                }
            }
            if (!S.penisTold) {
                S.penisTold = true;
                logger::info("touch: the penis tool - {} mesh(es), {} bones, shaft {:.1f} units", S.penisGeos.size(), bones.size(), length);
            }
        }

        // The hot spots that sit on her skin (a breast's tip, her belly, a buttock): one of them looked up every 0.1 s -
        // the outermost skin in front of (behind) its bone, so they are where her body really is, whatever its size
        void SnapZones(RE::NiAVObject* a_root, float a_dt)
        {
            if (S.snapRoot != a_root) S.snapped.clear(), S.snapRoot = a_root;
            const auto& zones = Zones();
            const bool  held = S.stimHold > 0.0f && !S.heldZone.empty() && ZoneById(S.heldZone);
            if (!held) {
                if ((S.snapTick -= a_dt) > 0.0f) return;
                S.snapTick = 0.1f;
            }
            for (std::size_t n = 0; n < zones.size(); ++n) {
                const auto& z = held ? *ZoneById(S.heldZone) : zones[(S.snapTurn + n) % zones.size()];
                if (!z.snap) {
                    if (held) return;
                    continue;
                }
                if (!held) S.snapTurn = (S.snapTurn + n + 1) % zones.size();
                RE::NiAVObject* bone = nullptr;
                for (auto& an : z.anchors)
                    if ((bone = Bone(a_root, an.bone)) != nullptr) break;
                if (!bone) return;
                const float        k = a_root->world.scale;
                RE::NiPoint3       way = a_root->world.rotate * RE::NiPoint3{ 0.0f, z.snap == 2 ? -1.0f : 1.0f, 0.0f };
                if (z.breast >= 0) {   // a breast, a nipple: the way her breast's own bone points (whatever her build, her pose, her clothes)
                    RE::NiPoint3 own = bone->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                    if (own.Unitize() > 1e-4f && own.Dot(way) > 0.0f) way = own;
                }
                if (z.snap == 4) {   // toward where the anchor says that part of her face is
                    way = AnchorOff(z.anchors.front().bone, bone, a_root, z.anchors.front().off);
                    if (way.Unitize() < 1e-4f) return;
                }
                const RE::NiPoint3 from = z.snap == 4 ? bone->world.translate : bone->world.translate - way * (2.0f * k);
                const float        o[3] = { from.x, from.y, from.z }, w[3] = { way.x, way.y, way.z };
                float              p[3]{}, nrm[3]{};
                if (!Bridge::SkinOutermost(S.targetId, o, w, 34.0f * k, p, nrm)) {
                    S.snapped.erase(z.id);   // (her skin can't be read now: the bone's place)
                    return;
                }
                const RE::NiPoint3 tipAt{ p[0], p[1], p[2] };
                const float        depth = (tipAt - bone->world.translate).Length();
                const RE::NiPoint3 normal{ nrm[0], nrm[1], nrm[2] };
                if (z.snap == 3) S.snapped[z.id] = { tipAt - way * (depth * 0.3f), std::max(z.radius * k, depth * 0.8f), normal, tipAt };
                else S.snapped[z.id] = { tipAt, z.radius * k, normal, tipAt };
                return;
            }
        }

        // he steps up to her, facing her (the camera is not his eyes during a session), and back at the end
        void StepClose(RE::Actor* a)
        {
            auto* pl = RE::PlayerCharacter::GetSingleton();
            auto* root = a ? a->Get3D(false) : nullptr;
            if (!cfg.stepClose || !pl || !root || !S.camOn) return;
            const RE::NiPoint3 front = root->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            RE::NiPoint3       to = a->GetPosition() + RE::NiPoint3{ front.x, front.y, 0.0f } * 38.0f;
            to.z = pl->GetPosition().z;
            if (std::fabs(to.z - a->GetPosition().z) > 40.0f) return;   // (not on her level: he stays)
            S.stoodAt = pl->GetPosition(), S.stoodAngle = pl->data.angle.z, S.stepped = true;
            pl->SetPosition(to, true);
            pl->data.angle.z = std::atan2(-front.x, -front.y);
        }
        void StepBack()
        {
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (!S.stepped || !pl) return;
            pl->SetPosition(S.stoodAt, true);
            pl->data.angle.z = S.stoodAngle;
            S.stepped = false;
        }
        void CameraStart(RE::NiAVObject* a_root)
        {
            auto* pc = RE::PlayerCamera::GetSingleton();
            if (!cfg.camera || !pc || !a_root) return;
            if (!FreeState()) {
                pc->ToggleFreeCameraMode(false);
                S.camFree = true;
            }
            const RE::NiPoint3 front = a_root->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            S.camYaw = std::atan2(front.x, front.y);   // in front of her
            S.camPitch = 0.05f, S.camDist = 55.0f, S.camLift = 0.0f, S.camAtSet = false;
            S.camOn = true, S.camWrote = false;
            if (auto* cm = RE::ControlMap::GetSingleton(); cm && cm->IsLookingControlsEnabled()) {
                cm->ToggleControls(RE::UserEvents::USER_EVENT_FLAG::kLooking, false, false);
                S.lookOff = true;
            }
        }
        void CameraFrame(RE::NiAVObject* a_root, float a_dt)
        {
            if (!S.camOn) return;
            auto* fs = FreeState();
            if (!fs) {   // someone else took the camera: it is theirs
                S.camOn = false, S.camFree = false;
                return;
            }
            // whatever turned the camera since we set it (the game's own look with a mouse button held) turns the orbit: it is
            // never set back against the user's hand - that fight was the shaking
            if (S.camWrote) {
                float dy = fs->rotation.y - S.camWroteY, dx = fs->rotation.x - S.camWroteX;
                while (dy > 3.14159f) dy -= 6.28318f;
                while (dy < -3.14159f) dy += 6.28318f;
                if (std::fabs(dy) > 1e-5f && std::fabs(dy) < 1.0f) S.camYaw += dy;
                if (std::fabs(dx) > 1e-5f && std::fabs(dx) < 1.0f) S.camPitch = std::clamp(S.camPitch + dx, -1.2f, 1.35f);
            }
            auto*        head = Bone(a_root, "NPC Head [Head]");
            auto*        chest = Bone(a_root, "NPC Spine2 [Spn2]");
            RE::NiPoint3 at = head && chest ? (head->world.translate + chest->world.translate) * 0.5f :
                              head          ? head->world.translate :
                                              a_root->world.translate + RE::NiPoint3{ 0.0f, 0.0f, 95.0f };
            {   // W A S D: the view's middle over the ground; Q / E and the mouse's side buttons: down / up
                DWORD pid = 0;
                GetWindowThreadProcessId(GetForegroundWindow(), &pid);
                if (pid == GetCurrentProcessId() && !S.poseMode) {
                    const auto  key = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0 ? 1.0f : 0.0f; };
                    const float step = 45.0f * a_dt;
                    const RE::NiPoint3 ahead{ -std::sin(S.camYaw), -std::cos(S.camYaw), 0.0f };
                    const RE::NiPoint3 aside{ ahead.y, -ahead.x, 0.0f };
                    S.camOff += ahead * ((key('W') - key('S')) * step) + aside * ((key('D') - key('A')) * step);
                    if (const float len = S.camOff.Length(); len > 220.0f) S.camOff = S.camOff * (220.0f / len);
                    S.camLift = std::clamp(S.camLift + (key('E') + key(VK_XBUTTON2) - key('Q') - key(VK_XBUTTON1)) * step, -115.0f, 60.0f);
                }
            }
            at.z += S.camLift;
            at += S.camOff;
            if (!S.camAtSet) S.camAt = at, S.camAtSet = true;
            S.camAt += (at - S.camAt) * std::clamp(a_dt * 4.0f, 0.0f, 1.0f);   // her own swaying isn't the view's
            const float        dist = S.camDist * (S.kissZoom ? 0.6f : 1.0f);
            const float        cp = std::cos(S.camPitch);
            const RE::NiPoint3 out{ std::sin(S.camYaw) * cp, std::cos(S.camYaw) * cp, std::sin(S.camPitch) };
            const RE::NiPoint3 pos = S.camAt + out * dist;
            const RE::NiPoint3 d = S.camAt - pos;
            fs->translation = pos;
            fs->rotation.y = std::atan2(d.x, d.y);
            fs->rotation.x = -std::atan2(d.z, std::hypot(d.x, d.y));
            S.camWrote = true, S.camWroteX = fs->rotation.x, S.camWroteY = fs->rotation.y;
        }
        void CameraEnd()
        {
            auto* pc = RE::PlayerCamera::GetSingleton();
            if (S.camFree && pc && FreeState()) pc->ToggleFreeCameraMode(false);
            if (S.lookOff)
                if (auto* cm = RE::ControlMap::GetSingleton()) cm->ToggleControls(RE::UserEvents::USER_EVENT_FLAG::kLooking, true, false);
            S.lookOff = false;
            S.camOn = false, S.camFree = false;
        }

        // ------------------------------------------------------------------------------------------------ the view
        void Look(float a_dx, float a_dy)
        {
            auto* pc = RE::PlayerCamera::GetSingleton();
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (!pc || !pl) return;
            const float k = 0.0025f * cfg.lookSpeed;
            if (S.camOn) {   // the bust camera circles her
                S.camYaw -= a_dx * k * 1.6f;
                S.camPitch = std::clamp(S.camPitch + a_dy * k * 1.6f, -1.2f, 1.35f);
                return;
            }
            if (pc->IsInFirstPerson()) {
                pl->data.angle.z += a_dx * k;
                pl->data.angle.x = std::clamp(pl->data.angle.x + a_dy * k, -1.45f, 1.45f);
            } else if (pc->currentState && pc->currentState->id == RE::CameraState::kThirdPerson) {
                auto* tps = static_cast<RE::ThirdPersonState*>(pc->currentState.get());
                tps->freeRotationEnabled = true;
                tps->freeRotation.x += a_dx * k;
                tps->freeRotation.y = std::clamp(tps->freeRotation.y + a_dy * k, -1.4f, 1.4f);
            }
        }
        void Zoom(int a_notches)
        {
            auto* pc = RE::PlayerCamera::GetSingleton();
            if (!pc) return;
            if (S.camOn) {
                S.camDist = std::clamp(S.camDist * (1.0f - 0.1f * float(a_notches)), 16.0f, 220.0f);
                return;
            }
            if (!pc->IsInFirstPerson() && pc->currentState && pc->currentState->id == RE::CameraState::kThirdPerson) {
                auto* tps = static_cast<RE::ThirdPersonState*>(pc->currentState.get());
                tps->targetZoomOffset = std::clamp(tps->targetZoomOffset - 0.08f * float(a_notches), -0.2f, 1.0f);
                return;
            }
            if (!S.fovSaved) S.fovWorld = pc->worldFOV, S.fovFirst = pc->firstPersonFOV, S.fovSaved = true;
            S.zoom = std::clamp(S.zoom + 0.08f * float(a_notches), 0.0f, 0.6f);
            pc->worldFOV = S.fovWorld * (1.0f - S.zoom);
            pc->firstPersonFOV = S.fovFirst * (1.0f - S.zoom);
        }
        void RestoreView()
        {
            auto* pc = RE::PlayerCamera::GetSingleton();
            if (pc && S.fovSaved) pc->worldFOV = S.fovWorld, pc->firstPersonFOV = S.fovFirst;
            S.fovSaved = false, S.zoom = 0.0f;
        }

        // the game's own HUD pieces, out of the way during a session (notifications and subtitles stay)
        constexpr const char* kHudElements[] = { "Crosshair", "CompassShoutMeterHolder", "HealthMeterLeft", "MagickaMeter", "StaminaMeterRight", "RolloverText",
            "RolloverInfoText", "RolloverGrayBar_mc", "RolloverNameInstance", "RolloverButton_tf", "ActivateButton_tf", "EnemyHealth_mc", "StealthMeterInstance" };
        std::unordered_map<std::string, bool> g_hudSaved;
        void ApplyHud(bool a_hide)
        {
            auto* ui = RE::UI::GetSingleton();
            auto  menu = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : nullptr;
            auto  movie = menu ? menu->uiMovie : nullptr;
            if (!movie) return;
            for (auto name : kHudElements) {
                const std::string path = std::string("_root.HUDMovieBaseInstance.") + name + "._visible";
                if (a_hide) {
                    RE::GFxValue cur;
                    if (!movie->GetVariable(&cur, path.c_str()) || !cur.IsBool()) continue;
                    if (!g_hudSaved.contains(name)) g_hudSaved[name] = cur.GetBool();
                    if (cur.GetBool()) movie->SetVariable(path.c_str(), RE::GFxValue(false));
                } else if (auto it = g_hudSaved.find(name); it != g_hudSaved.end()) {
                    movie->SetVariable(path.c_str(), RE::GFxValue(it->second));
                }
            }
            if (!a_hide) g_hudSaved.clear();
        }

        // the mouse cursor is out of sight while the hand is on her (the hand walks her skin - it is not where the cursor is)
        void ShowCursor(bool a_show)
        {
            if (auto* ui = RE::UI::GetSingleton())
                for (const char* name : { "Cursor Menu", "PrismaUI_FocusMenu" })
                    if (auto menu = ui->GetMenu(name); menu && menu->uiMovie) {
                        menu->uiMovie->SetVisible(a_show);
                        menu->uiMovie->SetVariable("_root._visible", RE::GFxValue(a_show));
                    }
            S.cursorHidden = !a_show;
        }

        // the view turned to her face (first person: the player himself; third person: its free rotation is left alone)
        void FaceHer(RE::Actor* a)
        {
            auto* pc = RE::PlayerCamera::GetSingleton();
            auto* pl = RE::PlayerCharacter::GetSingleton();
            auto* root = a ? a->Get3D(false) : nullptr;
            if (!pc || !pl || !root || !pc->IsInFirstPerson()) return;
            auto*              head = Bone(root, "NPC Head [Head]");
            const RE::NiPoint3 to = head ? head->world.translate : a->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, 100.0f };
            RE::NiPoint3       eye = pl->GetPosition();
            if (auto* pr = pl->Get3D(false))
                if (auto* ph = Bone(pr, "NPC Head [Head]")) eye = ph->world.translate;
            const RE::NiPoint3 d = to - eye;
            const float        flat = std::hypot(d.x, d.y);
            if (flat < 1.0f) return;
            pl->data.angle.z = std::atan2(d.x, d.y);
            pl->data.angle.x = std::clamp(-std::atan2(d.z - 12.0f, flat), -1.2f, 1.2f);   // (a little below her face: her chest in view)
        }

        // a place in the world on the screen (0 .. 1, y down) with a radius there; false = behind the camera
        bool Project(const RE::NiPoint3& a_at, float a_radius, float& a_x, float& a_y, float& a_r)
        {
            auto* cam = RE::Main::WorldRootCamera();
            if (!cam) return false;
            const auto& rt = cam->GetRuntimeData();
            const auto& port = cam->GetRuntimeData2().port;
            if (rt.worldToCam[3][0] * a_at.x + rt.worldToCam[3][1] * a_at.y + rt.worldToCam[3][2] * a_at.z + rt.worldToCam[3][3] <= 1e-3f) return false;
            float x = 0, y = 0, d = 0;
            if (!RE::NiCamera::WorldPtToScreenPt3(rt.worldToCam, port, a_at, x, y, d, 1e-5f)) return false;
            RE::NiPoint3 toCam = cam->world.translate - a_at;
            toCam.Unitize();
            float              x2 = 0, y2 = 0, d2 = 0;
            const RE::NiPoint3 across = a_at + RE::NiPoint3{ -toCam.y, toCam.x, 0.0f } * a_radius;
            a_r = 0.02f;
            if (RE::NiCamera::WorldPtToScreenPt3(rt.worldToCam, port, across, x2, y2, d2, 1e-5f)) a_r = std::hypot(x2 - x, y2 - y);
            a_x = x, a_y = 1.0f - y;
            a_r = std::clamp(a_r, 0.008f, 0.25f);
            return std::isfinite(a_x) && std::isfinite(a_y) && std::isfinite(a_r);
        }

        // where a worn piece sits on her: by the body slots it covers
        struct GearAt
        {
            std::uint32_t slots;
            const char*   bone;
            float         radius;
        };
        const std::vector<GearAt>& GearPlaces()
        {
            using S_ = std::uint32_t;
            static const std::vector<GearAt> g = {
                { S_(Slot::kHead) | S_(Slot::kHair) | S_(Slot::kLongHair) | S_(Slot::kCirclet) | S_(Slot::kEars), "NPC Head [Head]", 6.0f },
                { S_(Slot::kBody), "NPC Spine2 [Spn2]", 9.0f },
                { S_(Slot::kBody), "NPC Pelvis [Pelv]", 9.0f },
                { S_(Slot::kHands), "NPC L Hand [LHnd]", 3.5f },
                { S_(Slot::kHands), "NPC R Hand [RHnd]", 3.5f },
                { S_(Slot::kForearms), "NPC L Forearm [LLar]", 3.5f },
                { S_(Slot::kForearms), "NPC R Forearm [RLar]", 3.5f },
                { S_(Slot::kAmulet) | S_(Slot::kModNeck), "NPC Neck [Neck]", 3.0f },
                { S_(Slot::kRing), "NPC L Hand [LHnd]", 2.0f },
                { S_(Slot::kFeet), "NPC L Foot [Lft ]", 4.5f },
                { S_(Slot::kFeet), "NPC R Foot [Rft ]", 4.5f },
                { S_(Slot::kCalves), "NPC L Calf [LClf]", 4.5f },
                { S_(Slot::kCalves), "NPC R Calf [RClf]", 4.5f },
                { S_(Slot::kShield), "NPC L Forearm [LLar]", 5.0f },
                { S_(Slot::kModChestPrimary) | S_(Slot::kModChestSecondary), "NPC Spine2 [Spn2]", 6.0f },
                { S_(Slot::kModPelvisPrimary) | S_(Slot::kModPelvisSecondary), "NPC Pelvis [Pelv]", 6.0f },
                { S_(Slot::kModBack), "NPC Spine1 [Spn1]", 7.0f },
                { S_(Slot::kModLegRight), "NPC R Thigh [RThg]", 5.0f },
                { S_(Slot::kModLegLeft), "NPC L Thigh [LThg]", 5.0f },
                { S_(Slot::kModArmLeft) | S_(Slot::kModShoulder), "NPC L UpperArm [LUar]", 4.0f },
                { S_(Slot::kModArmRight), "NPC R UpperArm [RUar]", 4.0f },
            };
            return g;
        }
        json GearJson(RE::Actor* a, RE::NiAVObject* a_root)
        {
            json out = json::array();
            const auto& biped = a->GetBiped(false);
            for (auto* armor : WornOf(a)) {
                json pts = json::array();
                // the piece's own meshes: each geometry's bound as the game measured it this frame (any mod's armour is where
                // it is drawn, whatever body slots it names)
                if (biped)
                    for (auto& obj : biped->objects) {
                        if (obj.item != armor || !obj.partClone) continue;
                        const std::function<void(RE::NiAVObject*, int)> each = [&](RE::NiAVObject* o, int depth) {
                            if (!o || depth > 16) return;
                            if (o->AsGeometry()) {
                                float x = 0, y = 0, r = 0;
                                const float radius = std::clamp(o->worldBound.radius * 0.55f, 2.5f, 14.0f);
                                if (o->worldBound.radius > 0.5f && Project(o->worldBound.center, radius, x, y, r)) pts.push_back({ R4(x), R4(y), R4(r) });
                                return;
                            }
                            if (auto* node = o->AsNode())
                                for (auto& child : node->GetChildren())
                                    if (child) each(child.get(), depth + 1);
                        };
                        each(obj.partClone.get(), 0);
                    }
                if (pts.empty()) {   // nothing of it found in her 3D: by the body slots it covers
                    const auto mask = armor->GetSlotMask().underlying();
                    for (auto& g : GearPlaces()) {
                        if (!(mask & g.slots)) continue;
                        auto* b = Bone(a_root, g.bone);
                        float x = 0, y = 0, r = 0;
                        if (b && Project(b->world.translate, g.radius * a_root->world.scale, x, y, r)) pts.push_back({ R4(x), R4(y), R4(r) });
                    }
                }
                if (pts.empty()) {   // a slot with no place of its own: her middle
                    float x = 0, y = 0, r = 0;
                    if (auto* b = Bone(a_root, "NPC Spine1 [Spn1]"); b && Project(b->world.translate, 6.0f * a_root->world.scale, x, y, r)) pts.push_back({ R4(x), R4(y), R4(r) });
                }
                out.push_back({ { "id", std::format("{:08X}", armor->GetFormID()) }, { "name", armor->GetName() }, { "pts", pts } });
            }
            return out;
        }

        // her hot spots on the screen (0 .. 1, y down)
        json SpotsJson(RE::Actor* a, RE::NiAVObject* a_root)
        {
            json  spots = json::array();
            auto* cam = RE::Main::WorldRootCamera();
            if (!cam || !a_root) return spots;
            const auto&        rt = cam->GetRuntimeData();
            const auto&        port = cam->GetRuntimeData2().port;
            const RE::NiPoint3 camPos = cam->world.translate;
            const auto&        rot = a_root->world.rotate;
            const RE::NiPoint3 front = rot * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            S.viewFront = (camPos - a_root->world.translate).Dot(front) >= 0.0f;   // the camera is on her front side
            int  coveredKnown[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };   // (what she wears over a part: asked once per kind, not once per spot)
            auto covered = [&](Cover a_cover) {
                const int i = static_cast<int>(a_cover);
                if (i < 0 || i >= 8) return Covered(a, a_cover);
                if (!coveredKnown[i]) coveredKnown[i] = Covered(a, a_cover) ? 2 : 1;
                return coveredKnown[i] == 2;
            };
            for (auto& z : Zones()) {
                RE::NiPoint3 at;
                float        zr = 0.0f;
                if (!ZoneAt(z, a_root, at, &zr)) continue;
                RE::NiPoint3 toCam = camPos - at;
                const float  dist = toCam.Unitize();
                bool         vis = dist > 5.0f;
                if (z.facing == kFront) vis = vis && toCam.Dot(front) > -0.15f;
                if (z.facing == kBack) vis = vis && toCam.Dot(front) < 0.15f;
                // (a point behind the camera would come back as its mirror image)
                if (rt.worldToCam[3][0] * at.x + rt.worldToCam[3][1] * at.y + rt.worldToCam[3][2] * at.z + rt.worldToCam[3][3] <= 1e-3f) continue;
                float x = 0, y = 0, d = 0;
                if (!RE::NiCamera::WorldPtToScreenPt3(rt.worldToCam, port, at, x, y, d, 1e-5f)) continue;
                // its radius on screen: a second point a radius across the view
                float              x2 = 0, y2 = 0, d2 = 0;
                const RE::NiPoint3 across = at + RE::NiPoint3{ -toCam.y, toCam.x, 0.0f } * zr;
                float              r = 0.02f;
                if (RE::NiCamera::WorldPtToScreenPt3(rt.worldToCam, port, across, x2, y2, d2, 1e-5f)) r = std::hypot(x2 - x, y2 - y);
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(r)) continue;
                spots.push_back({ { "id", z.id }, { "x", R4(x) }, { "y", R4(1.0f - y) }, { "r", R4(std::clamp(r, 0.008f, 0.2f)) }, { "v", vis },
                    { "c", covered(z.cover) }, { "dist", R4(dist) }, { "po", z.penisOnly } });
            }
            return spots;
        }

        // ------------------------------------------------------------------------------------------------ gauges
        float ToolGain(const std::string& a_tool, const ZoneDef& z, const std::string& a_kind)
        {
            if (a_tool == "feather") return 0.8f;
            if (a_tool == "oil") return 1.15f;
            if (a_tool == "dildo") return z.opening && a_kind == "insert" ? 1.6f : 0.7f;
            if (a_tool == "vibrator") return z.level >= 3 ? 2.0f : 1.2f;
            return 1.0f;
        }
        float ToolAnnoy(const std::string& a_tool)
        {
            if (a_tool == "feather") return 0.3f;
            if (a_tool == "oil") return 0.6f;
            return 1.0f;
        }
        // where the penis tool works, and how much it stirs her there (0: not a part for it)
        bool ShaftTool() { return S.tool == "penis" || S.tool == "dildo"; }
        float PenisGain(const ZoneDef& z)
        {
            if (S.tool == "dildo" && z.penisOnly) return 0.0f;   // (her hand, her armpit: his penis alone)
            const std::string_view id = z.id;
            if (id == "vagina") return 2.2f;
            if (id == "anus") return 1.7f;
            if (id == "lips") return 1.2f;
            if (id == "cleavage") return S.tool == "dildo" ? 0.0f : 1.3f;
            if (id.starts_with("butt")) return 0.9f;
            if (z.breast >= 0 && id.starts_with("breast")) return S.tool == "dildo" ? 1.1f : 0.0f;   // (his penis: between them, "cleavage")
            if (id.starts_with("nipple")) return S.tool == "penis" ? 1.1f : 0.0f;
            if (id.starts_with("hand") || id.starts_with("armpit")) return 0.8f;
            return 0.0f;
        }
        float KindGain(const std::string& a_kind, const ZoneDef& z)
        {
            const std::string_view id = z.id;
            if (a_kind == "penis") return PenisGain(z);
            if (a_kind == "grope") return z.breast >= 0 || id.starts_with("butt") || id.starts_with("thigh") ? 1.3f : 0.8f;
            if (a_kind == "pinch") return id.starts_with("nipple") ? 1.5f : 0.6f;
            if (a_kind == "insert") return z.opening ? 1.4f : 0.0f;
            if (a_kind == "spread") return z.opening ? 1.2f : 0.0f;
            if (a_kind == "both") return z.breast >= 0 ? 1.7f : 1.0f;
            return 1.0f;
        }
        // SexLab Alpha Dialog's personalities: 1 shy 2 gloomy | 3 hearty 4 impish | 5 strict 6 prickly | 7 calm 8 motherly
        float PersonaArousal(int p)
        {
            static const float k[9] = { 1.0f, 1.1f, 0.9f, 1.0f, 1.2f, 0.9f, 0.9f, 1.0f, 1.0f };
            return k[std::clamp(p, 0, 8)];
        }
        float PersonaAnnoy(int p)
        {
            static const float k[9] = { 1.0f, 0.8f, 1.0f, 0.7f, 0.6f, 1.4f, 1.6f, 0.8f, 0.5f };
            return k[std::clamp(p, 0, 8)];
        }

        void Note(const char* a_text)
        {
            if (S.noteWait > 0.0f) return;
            S.note = a_text, S.noteWait = 2.0f;
        }

        void Milk(RE::Actor* a, int a_kind)
        {
            if (!cfg.milk || !S.lactating || S.milkWait > 0.0f || Covered(a, kChest)) return;
            S.milkWait = a_kind == 2 ? 0.4f : 1.2f;
            FireAnimEvent(a, cfg.milkEvent);
            CallScript("OnMilk", RE::MakeFunctionArguments(std::move(a), std::move(a_kind)));
        }

        void Climax(RE::Actor* a)
        {
            ++S.climaxes;
            S.arousal = 60.0f;
            S.displeasure = std::max(0.0f, S.displeasure - 25.0f);
            S.afterglow = 0.0f;
            logger::info("touch: {} climaxes ({})", S.name, S.climaxes);
            if ((cfg.squirt || cfg.squirtFx) && IsFemale(a) && !Covered(a, kHips)) SquirtNow(a, std::clamp(0.9f + 0.25f * float(S.climaxes), 0.9f, 2.0f));
            S.milkWait = 0.0f;
            Milk(a, 2);
            if (cfg.milk && S.lactating && (std::string_view(S.handZone).starts_with("breast") || std::string_view(S.handZone).starts_with("nipple") || S.handZone == "cleavage")) {
                RE::Actor* who = a;
                RE::Actor* him = RE::PlayerCharacter::GetSingleton();
                CallScript("OnMilkOut", RE::MakeFunctionArguments(std::move(who), std::move(him)));   // (as SGO's milking: her milk to him)
            }
            logger::info("touch: her climax - hand on '{}', milk {}, lactating {}, chest {} -> {}", S.handZone, cfg.milk ? "on" : "off", S.lactating,
                Covered(a, kChest) ? "covered" : "bare",
                cfg.milk && S.lactating && (std::string_view(S.handZone).starts_with("breast") || std::string_view(S.handZone).starts_with("nipple") || S.handZone == "cleavage") ?
                    "milked (OnMilkOut)" : "not milked");
            int n = S.climaxes;
            if (cfg.voice) Sfx::Voice(a, "Orgasm", cfg.voiceVolume, true), S.pendTopic = "AfterOrgasmExclamations", S.pendDelay = 4.0f;
            bool expr = cfg.sceneExpr;
            CallScript("OnClimax", RE::MakeFunctionArguments(std::move(a), std::move(n), std::move(expr)));
            UiSend("touchClimax", { { "count", S.climaxes } });
            {
                std::uniform_real_distribution<float> gap(0.55f, 1.1f), amp(5.0f, 8.0f);
                const int count = std::uniform_int_distribution<int>(4, 6)(Rng());
                S.jerks.clear(), S.jerkT = 0.0f;
                float at = 0.0f;
                for (int i = 0; i < count; ++i) S.jerks.emplace_back(at, -amp(Rng()) * (1.0f - 0.12f * float(i))), at += gap(Rng());
            }
        }

        void ApplyStim(RE::Actor* a, const Stim& st, float a_dt)
        {
            const ZoneDef* z = ZoneById(st.zone);
            if (!z) return;
            if (S.tool == "gem") {
                if (!z->opening) return;
                if (S.gemOutMode) {
                    if (S.gemInside <= 0) return Note("꺼낼 소울젬이 없다");
                } else {
                    if (!S.gemSel) return Note("소울젬을 골라야 한다");
                    if (S.gemRoom <= 0) {
                        logger::info("touch: the gem tool - no room in her (the scripts said)");
                        return Note("더는 들어가지 않는다");
                    }
                }
                if (Covered(a, z->cover)) return Note("옷이 가로막고 있다");
            }
            if (ShaftTool()) {
                if (PenisGain(*z) <= 0.0f) return Note("여기에는 쓸 수 없다");   // (over her clothes: its tip rubs her)
            } else if (z->penisOnly) {
                return;
            }
            S.idle = 0.0f;
            S.stimHold = 0.3f;
            S.cursorX = st.x, S.cursorY = st.y, S.reachHold = 0.3f;
            S.handZone = st.zone, S.handKind = st.kind;
            S.rubSpeed = st.speed;
            S.handBoth = ((st.kind == "both" || S.bothAll) && (z->breast >= 0 || std::string_view(z->id).starts_with("butt"))) || (st.kind == "spread" && z->opening);
            if (z->face > 1 && z->face < 6) S.faceHold[std::size_t(z->face)] = 0.5f;   // (her lips: something goes in - her head stays)
            if (z->face == 2) {   // the hand on her chin leads her face
                S.chinYaw = std::clamp(S.chinYaw + st.dx * 6.0f, -1.0f, 1.0f);
                S.chinPitch = std::clamp(S.chinPitch - st.dy * 6.0f, -0.6f, 1.0f);
            }
            const bool covered = Covered(a, z->cover);
            int        level = z->level;
            const bool penis = ShaftTool();
            float      kind = KindGain(penis ? std::string("penis") : st.kind, *z);
            if (penis && (z->opening || z->face == 1)) ++level;
            if (st.kind == "insert") {
                if (!z->opening && z->face != 1) return Note("여기에는 넣을 수 없다");
                if (covered) return Note("옷이 가로막고 있다");
                ++level;
            }
            if (S.tool == "feather") --level;
            const int   tol = S.tolerance + (S.arousal >= 90.0f ? 3 : S.arousal >= 70.0f ? 2 : S.arousal >= 40.0f ? 1 : 0);
            const bool  still = S.tool == "vibrator";   // it works without the hand moving
            const bool  kiss = z->face == 1;           // her lips: held is a kiss, no movement needed
            const float intensity = std::clamp((still || kiss ? 0.8f : 0.2f + st.speed * 2.2f) * (0.7f + 0.6f * S.press), 0.15f, 1.0f);
            const bool  rough = st.speed > 0.55f || st.kind == "pinch" || S.press > 0.85f;
            const float annoy = cfg.displeasureGain * PersonaAnnoy(S.persona) * ToolAnnoy(S.tool) * S.relAnnoy;   // (a lover hardly minds)
            float       gain = z->gain * kind * ToolGain(S.tool, *z, st.kind) * (covered ? 0.4f : 1.0f) * intensity * cfg.arousalGain * PersonaArousal(S.persona);
            if (level <= tol) {
                S.arousal += gain * a_dt * (S.afterglow < 4.0f ? 0.5f : 1.0f);
                S.displeasure -= 1.0f * a_dt;
            } else if (cfg.displeasure) {
                const int over = level - tol;
                S.displeasure += (4.0f + 6.0f * float(over)) * intensity * annoy * a_dt;
                if (S.arousal > 30.0f) S.arousal += 0.3f * gain * a_dt;
            } else {
                S.arousal += 0.6f * gain * a_dt;
            }
            if (S.tool == "penis") {   // his own gauge: full, he comes (OStrands' semen from his penis as it is)
                S.cum = std::min(100.0f, S.cum + PenisGain(*z) * (0.35f + 0.65f * intensity) * (covered ? 7.5f : 13.5f) * a_dt);
                if (S.cum >= 100.0f && !S.cumFullTold) S.cumFullTold = true, Note("가득 찼다 - 우클릭으로 사정");
                if (S.cum >= 85.0f && !S.teased) S.teased = true, S.pendTopic = "TeaseMaleCloseToOrgasmSoft", S.pendDelay = 0.3f;
            }
            if (z->breast >= 0 && !penis && (st.kind == "stroke" || st.kind == "both") && S.squeeze > 0.05f && !covered) {   // a squeezed breast
                S.breastPress = std::max(S.breastPress, S.squeeze), S.morphHold = 0.35f;
                if (S.squeeze > 0.6f) Milk(a, 0);
            }
            if (rough) {
                if (S.arousal >= 60.0f) S.arousal += 1.0f * cfg.arousalGain * a_dt;
                else if (cfg.displeasure) S.displeasure += 5.0f * annoy * a_dt;
            }
            // her breast under the hand follows it (a grope / a pinch drags it, a stroke only nudges it)
            if (penis && z->breast >= 0 && std::string_view(z->id).starts_with("nipple")) {
                // (his penis on her nipple: her breast is left alone)
            } else if (penis && std::string_view(z->id) == "cleavage") {   // between her breasts: both pressed together
                for (std::size_t bb = 0; bb < 2; ++bb) S.breast[bb].side = -0.85f, S.breast[bb].lift = 0.15f, S.breastHold[bb] = 0.35f;
            } else if (z->breast >= 0 && (st.kind == "grope" || st.kind == "pinch")) {   // (only a pull moves her breast - a rub moves the hand)
                const std::size_t b = std::size_t(z->breast);
                // dragged the way the mouse goes: up / down lifts it, sideways moves it out or in (seen from her front,
                // the screen's right is her left)
                const float       pull = st.kind == "pinch" ? 13.0f : 11.0f;
                const float       out = (b == 0 ? 1.0f : -1.0f) * (S.viewFront ? 1.0f : -1.0f);
                auto&             ask = S.breast[b];
                ask.lift = std::clamp(ask.lift - st.dy * pull, -1.0f, 1.0f);
                ask.side = std::clamp(ask.side + st.dx * pull * out, -1.0f, 1.0f);
                if (st.kind == "pinch") ask.twist = std::clamp(ask.twist + st.dx * 3.0f, -1.0f, 1.0f);
                S.breastHold[b] = 0.35f;
                if (S.handBoth) {
                    auto& twin = S.breast[1 - b];
                    twin.lift = ask.lift, twin.side = ask.side, twin.twist = -ask.twist;
                    S.breastHold[1 - b] = 0.35f;
                }
                if (!covered && st.kind != "pinch") S.breastPress = std::max(S.breastPress, std::clamp((S.press - 0.4f) / 0.6f, 0.0f, 1.0f)), S.morphHold = 0.35f;
                // ... and the mesh itself: a pinched nipple grows longer, a pulled breast more pointed (both sides: the body's morphs have no sides)
                if (!covered && (st.kind == "pinch" || st.kind == "grope")) {
                    const float drag = std::hypot(st.dx, st.dy);
                    if (std::string_view(z->id).starts_with("nipple")) S.nipPull = std::clamp(S.nipPull + drag * (st.kind == "pinch" ? 9.0f : 4.0f), 0.0f, 1.0f);
                    S.breastPull = std::clamp(std::max(S.breastPull, std::hypot(ask.lift, ask.side)), 0.0f, 1.0f);
                    S.morphHold = 0.35f;
                }
                if (!covered && (st.kind == "grope" || st.kind == "pinch") && intensity > 0.45f) Milk(a, st.kind == "pinch" ? 1 : 0);
            }
            // a buttock goes with the drag (across the view, in world units)
            if (const std::string_view id = z->id; cfg.bones && id.starts_with("butt")) {
                const std::size_t b = id == "buttL" ? 0 : 1;
                if (auto* cam = RE::Main::WorldRootCamera()) {
                    const auto&        m = cam->world.rotate;   // (a camera looks along its x, its y is up, its z right)
                    const RE::NiPoint3 up{ m.entry[0][1], m.entry[1][1], m.entry[2][1] }, right{ m.entry[0][2], m.entry[1][2], m.entry[2][2] };
                    RE::NiPoint3       w = S.buttWant[b] + (right * st.dx - up * st.dy) * 45.0f;
                    if (const float len = w.Length(); len > 5.0f) w = w * (5.0f / len);
                    S.buttWant[b] = w;
                    S.buttHold[b] = 0.35f;
                }
            }
            // her labia / anus open under a finger or a tool
            if (cfg.bones && z->opening && !covered)
                for (auto& sp : S.spreads)
                    if (sp.zone == z->id) {
                        const PpaHole* hole = PpaOf(z->id);
                        // (with PPA's measure: of its widest - a finger is about 1.3 units across, so each side gives 0.65)
                        const bool  own = std::string_view(z->id) == "vagina";   // (her vagina under a finger or a tool: VaginaOpening, each frame)
                        const float want = penis             ? (own ? 0.0f : hole ? std::clamp(hole->scale * (0.7f + 0.3f * (S.rubPos * 0.5f + 0.5f)) / hole->scaleMax, 0.0f, 1.0f) : 1.0f) :
                                           st.kind == "spread" ? 0.0f :   // (parted by the hands: PlaceHand, by the mouse)
                                           st.kind == "insert" ? (own ? 0.0f : hole ? std::clamp(0.65f / hole->scaleMax, 0.05f, 1.0f) : 0.4f) :
                                                                 (hole ? 0.015f : 0.04f);
                        sp.want = std::max(sp.want, want);
                    }   // (a rub hardly parts her)
        }

        // ------------------------------------------------------------------------------------------------ stripping by a pull
        // her gear off as SexLab's undressing does it here (Unequip), with what it costs her
        bool StripPiece(RE::Actor* a, RE::TESObjectARMO* a_armor)
        {
            if (!a || !a_armor || !Strippable(a_armor)) return false;
            if (std::find(S.stripped.begin(), S.stripped.end(), a_armor->GetFormID()) != S.stripped.end()) return false;
            Unequip(a, a_armor);
            S.stripped.push_back(a_armor->GetFormID());
            if (cfg.sounds)   // (the piece's own pickup sound, at her)
                if (auto* snd = a_armor->pickupSound ? a_armor->pickupSound : a_armor->putdownSound) Sfx::Descriptor(snd, a->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, 90.0f }, cfg.sfxVolume);
            if (cfg.displeasure) {
                const int tol = S.tolerance + (S.arousal >= 70.0f ? 2 : S.arousal >= 40.0f ? 1 : 0);
                S.displeasure += (tol >= 5 ? 0.0f : tol >= 3 ? 8.0f : 25.0f) * cfg.displeasureGain * S.relAnnoy;
            }
            S.idle = 0.0f;
            UiSend("touchItems", ItemsJson(a));
            return true;
        }
        void PullGrab(RE::Actor* a, RE::FormID a_id, float a_x, float a_y)
        {
            auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(a_id);
            auto* root = a ? a->Get3D(false) : nullptr;
            if (!armor || !root) return;
            // the bone it sits on: of its places, the nearest to the press on the screen
            RE::NiAVObject* best = nullptr;
            float           bestD = 1e9f;
            const auto      mask = armor->GetSlotMask().underlying();
            for (auto& g : GearPlaces()) {
                if (!(mask & g.slots)) continue;
                auto* b = Bone(root, g.bone);
                float x = 0, y = 0;
                if (!b || !Screen(b->world.translate, x, y)) continue;
                const float d = std::hypot(x - a_x, y - a_y);   // (Screen: y down, as the page's)
                if (d < bestD) bestD = d, best = b;
            }
            if (!best) best = Bone(root, "NPC Spine1 [Spn1]");
            if (!best) return;
            if (S.springT >= 0.0f && S.pullBone && S.pullBone.get() != best) S.springT = -1.0f;   // (a new pull: the last wobble ends)
            S.pullId = a_id, S.pullBone.reset(best), S.pullVec = {}, S.pullLen = 0.0f, S.springT = -1.0f;
        }
        void PullMove(RE::Actor* a, float a_dx, float a_dy)
        {
            if (!S.pullId) return;
            auto* cam = RE::Main::WorldRootCamera();
            if (!cam) return;
            const auto&        m = cam->world.rotate;   // (a camera looks along its x, its y is up, its z right)
            const RE::NiPoint3 up{ m.entry[0][1], m.entry[1][1], m.entry[2][1] }, right{ m.entry[0][2], m.entry[1][2], m.entry[2][2] };
            S.pullVec += right * a_dx - up * a_dy;
            S.pullLen += std::hypot(a_dx, a_dy);
            if (S.pullLen >= 0.42f) {   // pulled far enough: off it comes, she springs back
                auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(S.pullId);
                S.pullId = 0;
                S.springT = 0.0f, S.springFrom = S.pullNow;
                StripPiece(a, armor);
            }
        }
        void PullDrop()
        {
            if (!S.pullId) return;
            S.pullId = 0;
            S.springT = 0.0f, S.springFrom = S.pullNow;   // let go before it came off: back, with a smaller wobble
        }
        // every frame: the pulled bone (with what hangs on it) where the pull holds it, or wobbling back
        void ApplyPull(RE::NiAVObject* a_root, float a_dt)
        {
            if (!S.pullBone) return;
            const float k = a_root->world.scale;
            if (S.pullId) {
                RE::NiPoint3 way = S.pullVec;
                const float  len = way.Unitize();
                // the further, the harder: at most 4 units, most of it in the first part of the drag
                const RE::NiPoint3 want = len > 1e-5f ? way * (4.0f * k * (1.0f - std::exp(-S.pullLen / 0.16f))) : RE::NiPoint3{};
                S.pullNow += (want - S.pullNow) * std::clamp(a_dt * 10.0f, 0.0f, 1.0f);
            } else if (S.springT >= 0.0f) {
                S.springT += a_dt;
                const float t = S.springT;
                S.pullNow = S.springFrom * (std::exp(-4.5f * t) * std::cos(6.2831853f * 3.2f * t));
                if (t > 1.4f) S.springT = -1.0f, S.pullNow = {}, S.pullBone.reset();
            } else {
                S.pullNow = {}, S.pullBone.reset();
            }
            if (!S.pullBone || S.pullNow.SqrLength() < 1e-6f) return;
            // the bone held most, her other bones less the further they are from it (each by itself: nothing rigid)
            if (S.pullNodesRoot != a_root) {
                S.pullNodes.clear(), S.pullNodesRoot = a_root;
                const std::function<void(RE::NiAVObject*, int)> each = [&](RE::NiAVObject* o, int depth) {
                    if (!o || depth > 64) return;
                    auto* n = o->AsNode();
                    if (!n) return;
                    if (o != a_root) S.pullNodes.emplace_back(o);
                    for (auto& c : n->GetChildren())
                        if (c) each(c.get(), depth + 1);
                };
                each(a_root, 0);
            }
            const RE::NiPoint3 centre = S.pullBone->world.translate;
            const float        r2 = (10.0f * k) * (10.0f * k);
            for (auto& n : S.pullNodes) {
                if (!n) continue;
                const float d2 = (n->world.translate - centre).SqrLength();
                const float w = std::exp(-d2 / r2);
                if (w < 0.02f) continue;
                n->world.translate += S.pullNow * w;
            }
        }

        // ------------------------------------------------------------------------------------------------ start / end
        json PosesJson();
        const char* RefuseWhy(RE::Actor* a)
        {
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (!a || !pl) return "대상을 찾을 수 없다";
            if (a->IsChild()) return "아이에게는 할 수 없다";
            if (!a->HasKeywordString("ActorTypeNPC")) return "사람에게만 할 수 있다";
            if (a->IsDead() || a->IsInCombat() || pl->IsInCombat()) return "지금은 할 수 없다";
            if (!a->Get3D(false)) return "대상을 찾을 수 없다";
            const bool female = IsFemale(a);
            if (cfg.targets == 0 && !female) return "여성에게만 할 수 있다 (MCM)";
            if (cfg.targets == 1 && female == IsFemale(pl)) return "이성에게만 할 수 있다 (MCM)";
            return nullptr;
        }

        void PublishBreasts()
        {
            std::scoped_lock l(g_breastLock);
            for (std::size_t b = 0; b < 2; ++b) g_breast[b] = S.breast[b], g_breastOn[b] = S.on && S.breastHold[b] > 0.0f;
            g_reachOn = S.on && !S.poseMode && cfg.reach && (!S.playerHidden || cfg.showHands) && S.reachHold > 0.0f;   // (a hidden hand reaches for nothing)
            g_reachX = S.cursorX, g_reachY = S.cursorY;
            if (g_tiltZero) S.tilt = {}, g_tiltAdd = {}, g_tiltZero = false;
            for (std::size_t i = 0; i < 3; ++i)   // (the pose mode's whole body point, let go)
                if (g_tiltAdd[i] != 0.0f) S.tilt[i] = std::clamp(S.tilt[i] + g_tiltAdd[i], -180.0f, 180.0f), g_tiltAdd[i] = 0.0f;
            g_tilt = S.tilt;
            static auto jerkClock = std::chrono::steady_clock::now();
            const auto  jerkNow = std::chrono::steady_clock::now();
            const float jerkDt = std::clamp(std::chrono::duration<float>(jerkNow - jerkClock).count(), 0.0f, 0.1f);
            jerkClock = jerkNow;
            if (S.jerkT >= 0.0f) {   // her climax' hip jerks: each snaps in, then springs back
                S.jerkT += jerkDt;
                float deg = 0.0f;
                bool  running = false;
                for (auto& [st, amp] : S.jerks) {
                    const float t = S.jerkT - st;
                    if (t < 0.0f) {
                        running = true;
                        continue;
                    }
                    if (t < 0.07f) deg += amp * (1.0f - (1.0f - t / 0.07f) * (1.0f - t / 0.07f)), running = true;
                    else if (t < 1.0f) deg += amp * std::exp(-4.0f * (t - 0.07f)) * std::cos(6.2831853f * 2.6f * (t - 0.07f)) * std::clamp((1.0f - t) / 0.2f, 0.0f, 1.0f), running = true;
                }
                if (!running) S.jerkT = -1.0f;
                S.jerkNow = deg;   // (her face only: her body no longer jerks about her pelvis)
            }
            g_tiltOn = S.on && (g_tilt[0] != 0.0f || g_tilt[1] != 0.0f || g_tilt[2] != 0.0f);
        }

        // her head this frame: under the hand, turning away, her little moments
        void PublishHead(float a_dt)
        {
            float pitch = 0.0f, yaw = 0.0f, roll = 0.0f;
            bool  on = false;
            if (S.on && S.mouthHeld <= 0.0f) {   // (something in her mouth: her head keeps still)
                const auto face = [&](int f) { return S.faceHold[std::size_t(f)] > 0.0f; };
                const bool touched = S.stimHold > 0.0f;
                (void)touched;
                if (face(5)) pitch -= 0.3f + 0.2f * S.press, roll += 0.1f * std::sin(S.age * 1.6f), on = true;   // a pat: her head gives
                if (face(3)) roll -= 0.4f, yaw -= 0.15f, on = true;    // she leans her cheek into the hand
                if (face(4)) roll += 0.4f, yaw += 0.15f, on = true;
                if (face(1)) pitch += 0.3f, roll += 0.15f, on = true;  // a kiss: her chin up, her head tilted
                if (face(2)) pitch += S.chinPitch, yaw += S.chinYaw, roll += 0.3f * S.chinYaw, on = true;
                else S.chinPitch *= 1.0f - std::clamp(a_dt * 3.0f, 0.0f, 1.0f), S.chinYaw *= 1.0f - std::clamp(a_dt * 3.0f, 0.0f, 1.0f);
                if (S.jerkT >= 0.0f) pitch += S.jerkNow * 0.07f, on = true;   // her climax: her face jerks down with her hips
                if (S.beatLeft > 0.0f) {
                    const float t = S.beatLeft;
                    if (S.beatKind == 2) pitch -= 0.3f * std::fabs(std::sin(t * 7.0f));
                    else if (S.beatKind == 3) roll += 0.3f * std::sin(t * 4.0f), pitch -= 0.1f;
                    else if (S.beatKind == 4) pitch += 0.45f * std::sin(std::clamp(t, 0.0f, 1.0f) * 3.14159f);
                    on = true;
                }
            }
            std::scoped_lock l(g_breastLock);
            g_head = { std::clamp(pitch, -1.0f, 1.0f), std::clamp(yaw, -1.0f, 1.0f), std::clamp(roll, -1.0f, 1.0f) };
            g_headOn = on;
        }

        void EndDragFree();
        void SetPoseMode(bool a_on)
        {
            if (a_on) EndDragFree();
            if (S.poseMode == a_on) return;
            S.poseMode = a_on;
            g_poseMode = a_on;
            UiFocus(!a_on);   // the poser's points take the mouse; the panel stays on screen
            UiSend("touchPose", { { "on", a_on } });
        }

        void EndDragFree();
        void End(int a_reason)   // 0 the user, 1 she had enough, 2 she is gone
        {
            if (g_costFrames > 0)
                logger::info("touch: the session's own work took {:.3f} ms a frame, {:.2f} ms at worst, over {} frames (the poser's and OStrands' not counted)",
                    g_costSum / static_cast<double>(g_costFrames), g_costWorst, g_costFrames);
            g_costSum = 0.0, g_costWorst = 0.0, g_costFrames = 0;
            BonesForget();   // (the skeletons are let go with the session)
            CamLight(false);
            g_dragFree = false;   // (whatever the drag was: the hook lets the input through again)
            if (!S.on) return;
            auto* a = Target();
            auto* pl = RE::PlayerCharacter::GetSingleton();
            logger::info("touch: {} - over ({}), arousal {:.0f}, displeasure {:.0f}, {} climax(es)", S.name,
                a_reason == 0 ? "ended" : a_reason == 1 ? "she had enough" : "she is gone", S.arousal, S.displeasure, S.climaxes);
            SetPoseMode(false);
            if (S.cursorHidden) ShowCursor(true);
            if (S.tool == "penis")
                if (auto* me = RE::PlayerCharacter::GetSingleton()) me->NotifyAnimationGraph("SOSFlaccid");
            if (S.hudHidden) ApplyHud(false);
            if (a) {
                if (auto* root = a->Get3D(false)) ApplySpreads(root, 0.0f, true), ApplyButt(root, 0.0f, true);
                if (S.posed) a->NotifyAnimationGraph("IdleForceDefaultState");
                if (S.nipSent > 0.0f || S.breastSent > 0.0f || S.pressSent > 0.0f) {
                    RE::Actor* who = a;
                    float      zero = 0.0f, zero2 = 0.0f, zero3 = 0.0f;
                    if (!MorphsNow(a, 0.0f, 0.0f, 0.0f)) CallScript("OnMorph", RE::MakeFunctionArguments(std::move(who), std::move(zero), std::move(zero2), std::move(zero3)));
                }
                if (cfg.redress)
                    for (auto id : S.stripped)
                        if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id)) Equip(a, armor);
                int   reason = a_reason, n = S.climaxes;
                float ar = S.arousal;
                CallScript("OnEnd", RE::MakeFunctionArguments(std::move(a), std::move(reason), std::move(n), std::move(ar)));
            }
            Bridge::PoserScene(false, pl ? pl->GetFormID() : 0, S.targetId);
            RestoreView();
            CameraEnd();
            if (S.gloves && pl)
                if (auto* worn = RE::TESForm::LookupByID<RE::TESObjectARMO>(S.gloves)) {
                    Gloves(worn, false);
                    logger::info("touch: his gloves go back on");
                }
            S.handOn = false;
            DrawAsBefore();
            if (S.playerHidden) HidePlayer(false);
            StepBack();
            EndTools();
            S = Session{};
            g_active = false, g_targetId = 0;
            PublishBreasts();
            PublishHead(0.0f);
            UiSend("touchClose", { { "reason", a_reason } });
            if (UiUsable()) {
                UiFocus(false);
                g_api->Hide(g_view);
            }
        }

        void Start()
        {
            LoadSettings();
            auto* ui = RE::UI::GetSingleton();
            auto* mtm = RE::MenuTopicManager::GetSingleton();
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (S.on || !cfg.enabled || !ui || !mtm || !pl) return;
            if (!UiUsable()) {   // (Prisma UI is the panel: without it there is no session - the posing works on)
                if (auto* vm = VM()) {
                    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
                    RE::BSFixedString text("만지기: Prisma UI가 없어 열 수 없다");
                    vm->DispatchStaticCall("Debug", "Notification", RE::MakeFunctionArguments(std::move(text)), none);
                }
                logger::warn("touch: no Prisma UI panel - no session");
                return;
            }
            if (!ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return;
            auto ref = mtm->speaker.get();
            auto* a = ref ? ref->As<RE::Actor>() : nullptr;
            if (const char* why = RefuseWhy(a)) {
                RE::SendHUDMessage::ShowHUDMessage(why);
                return;
            }
            if (!UiUsable() || !g_domReady.load()) return RE::SendHUDMessage::ShowHUDMessage("만지기 화면을 열 수 없다 (Prisma UI)");
            if (!Bridge::PoserReady()) logger::warn("touch: the poser isn't running - no posing and no breast movement this session");
            if (auto* q = RE::UIMessageQueue::GetSingleton()) q->AddMessage(RE::DialogueMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);

            EndTools();
            S = Session{};
            S.on = true;
            S.target = a->GetHandle();
            S.targetId = a->GetFormID();
            S.name = a->GetDisplayFullName() ? a->GetDisplayFullName() : "?";
            g_active = true, g_targetId = S.targetId;
            if (auto* base = pl->GetActorBase()) S.canPenis = base->GetSex() != RE::SEX::kFemale;   // (the game's own sex until the scripts tell SexLab's)
            logger::info("touch: a session with {} ({:08X})", S.name, S.targetId);
            Bridge::PoserScene(true, pl->GetFormID(), S.targetId);
            if (cfg.autoFace) FaceHer(a);
            CameraStart(a->Get3D(false));
            if (cfg.hidePlayer && cfg.showHands)   // the hand on her is his bare hand
                if (auto* worn = pl->GetWornArmor(Slot::kHands)) {
                    S.gloves = worn->GetFormID();
                    Gloves(worn, true);
                    logger::info("touch: his gloves ({} {:08X}) come off for the session", worn->GetName(), S.gloves);
                }
            StepClose(a);
            if (cfg.hideHud) ApplyHud(true), S.hudHidden = true;
            S.awaySide = (S.targetId & 1) ? 1.0f : -1.0f;
            Sfx::VoiceReset();
            bool expr = cfg.sceneExpr;
            CallScript("OnStart", RE::MakeFunctionArguments(std::move(a), std::move(expr)));
            g_api->Show(g_view);
            UiFocus(true);
            UiSend("touchOpen", { { "name", S.name }, { "female", IsFemale(a) }, { "items", ItemsJson(a) }, { "poses", PosesJson() },
                                  { "sgo", RE::TESDataHandler::GetSingleton() && RE::TESDataHandler::GetSingleton()->LookupModByName("dse-soulgem-oven.esp") != nullptr } });
        }

        // ------------------------------------------------------------------------------------------------ poses
        struct Pose
        {
            std::string name, group, kind, value, who;   // kind: "event" (an animation event) / "idle" (a form "0x123|Plugin.esp")
        };
        std::vector<Pose> g_poses;
        void LoadPoses()
        {
            g_poses.clear();
            try {
                std::ifstream f("Data\\SKSE\\Plugins\\SLADTouch\\poses.json", std::ios::binary);
                if (!f) return;
                const json j = json::parse(f, nullptr, true, true);
                for (auto& p : j.at("poses")) {
                    Pose q;
                    q.name = p.value("name", ""), q.group = p.value("group", ""), q.kind = p.value("kind", "event"), q.value = p.value("value", ""), q.who = p.value("who", "her");
                    if (!q.name.empty() && !q.value.empty()) g_poses.push_back(std::move(q));
                }
            } catch (const std::exception& e) {
                logger::warn("touch: poses.json couldn't be read ({})", e.what());
            }
            logger::info("touch: {} pose(s) in the list", g_poses.size());
        }
        json PosesJson()
        {
            json out = json::array();
            for (std::size_t i = 0; i < g_poses.size(); ++i) out.push_back({ { "i", i }, { "name", g_poses[i].name }, { "g", g_poses[i].group }, { "who", g_poses[i].who } });
            return out;
        }
        void PlayPose(std::size_t a_index)
        {
            if (a_index >= g_poses.size()) return;
            const auto& p = g_poses[a_index];
            RE::Actor*  who = p.who == "me" ? static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()) : Target();
            if (!who) return;
            if (p.kind == "idle") {
                const auto  bar = p.value.find('|');
                RE::TESForm* idle = nullptr;
                if (bar != std::string::npos)
                    if (auto* dh = RE::TESDataHandler::GetSingleton())
                        idle = dh->LookupForm(RE::FormID(std::strtoul(p.value.substr(0, bar).c_str(), nullptr, 16)), p.value.substr(bar + 1));
                if (!idle) return Note("이 자세의 애니메이션이 없다");
                CallScript("OnPoseIdle", RE::MakeFunctionArguments(std::move(who), std::move(idle)));
            } else {
                who->NotifyAnimationGraph(RE::BSFixedString(p.value));
            }
        }

        // ------------------------------------------------------------------------------------------------ the page's messages
        std::vector<std::string> Split(const std::string& s, char a_sep)
        {
            std::vector<std::string> out;
            std::size_t              at = 0;
            for (;;) {
                const auto next = s.find(a_sep, at);
                out.push_back(s.substr(at, next == std::string::npos ? next : next - at));
                if (next == std::string::npos) break;
                at = next + 1;
            }
            return out;
        }
        float Num(const std::vector<std::string>& p, std::size_t i)
        {
            if (i >= p.size()) return 0.0f;
            const float v = std::strtof(p[i].c_str(), nullptr);
            return std::isfinite(v) ? v : 0.0f;
        }

        void HandleAction(const std::string& a_text, RE::Actor* a, float a_dt)
        {
            const auto p = Split(a_text, '|');
            if (p.empty()) return;
            const auto& cmd = p[0];
            if (cmd == "end") return End(0);
            if (!a) return;
            if (cmd == "stim" && p.size() >= 6) {
                Stim st{ p[1], p[2], std::clamp(Num(p, 3), 0.0f, 3.0f), std::clamp(Num(p, 4), -0.2f, 0.2f), std::clamp(Num(p, 5), -0.2f, 0.2f) };
                if (g_dragFree.load()) {   // (the page sees no movement without the focus: the mouse's own)
                    st.speed = std::clamp(S.rawAcc * 4.0f, 0.0f, 3.0f), st.dx = std::clamp(S.rawAdx, -0.2f, 0.2f), st.dy = std::clamp(S.rawAdy, -0.2f, 0.2f);
                    S.rawAcc = S.rawAdx = S.rawAdy = 0.0f, S.dragQuiet = 0.0f;
                }
                if (p.size() >= 8) st.x = std::clamp(Num(p, 6), 0.0f, 1.0f), st.y = std::clamp(Num(p, 7), 0.0f, 1.0f);
                // one press, one zone: whatever the page says later in the same press
                if (S.heldZone.empty() || S.stimHold <= 0.0f) {   // a press
                    S.heldZone = st.zone;
                    S.aim = 0;   // (no longer held under the view)
                    S.rubPos = ShaftTool() || st.kind == "insert" ? -1.0f : 0.0f;   // (an insertion: all the way out at first, wherever it was pressed; the rest as before)
                    S.hover = 1.0f, S.partX = 0.0f, S.nipSet = false, S.penisSet = false, S.gemIn = false, S.shaftUp = 0.0f;
                    S.gemGate = 0.10f, S.mouthGate = 0.10f, S.fingerSide = 0.0f, S.gemGrab = false;   // (tight from the start again)
                    S.outGate = 0.0f, S.gemOutGate = 0.0f, S.gemDeposited = false, S.fingerGate = 0.0f;
                }
                st.zone = S.heldZone;
                ApplyStim(a, st, 0.1f);   // (the page reports ten times a second while the button is down on a spot)
            } else if (cmd == "mv" && p.size() >= 3) {   // the page's travel while a part is held (screen heights): only without the raw one
                if (S.rawSeen <= 0.0f && !g_dragFree.load()) Travel(std::clamp(Num(p, 1), -0.2f, 0.2f), std::clamp(Num(p, 2), -0.2f, 0.2f));
            } else if (cmd == "dragstart") {
                if (!S.poseMode && UiUsable() && g_api->HasFocus(g_view)) {
                    g_api->Unfocus(g_view);
                    g_dragFree = true, g_dragEnd = false, g_dragRight = false, g_dragWheel = 0;
                    {   // (the focus handed over moves the game's cursor: that jump is not the user's travel)
                        std::scoped_lock l(g_rawLock);
                        g_rawX = g_rawY = 0.0f;
                    }
                    S.dragGrace = 0.25f;
                    S.rawAcc = S.rawAdx = S.rawAdy = 0.0f, S.dragQuiet = 0.0f;
                }
            } else if (cmd == "gemmode" && p.size() >= 2) {
                S.gemOutMode = Num(p, 1) != 0.0f, S.gemGrab = false;
            } else if (cmd == "gem" && p.size() >= 2) {
                S.gemSel = RE::FormID(std::strtoul(p[1].c_str(), nullptr, 16));
            } else if (cmd == "both" && p.size() >= 2) {
                S.bothAll = Num(p, 1) != 0.0f;
            } else if (cmd == "aimmode" && p.size() >= 2) {
                S.aimMode = Num(p, 1) != 0.0f;
            } else if (cmd == "cum") {
                Shoot(a);
            } else if (cmd == "aim" && p.size() >= 2) {   // the middle button: down, the penis under the view; up, left there
                if (S.tool == "penis") {
                    S.aim = Num(p, 1) != 0.0f ? 1 : (S.aim > 0 ? 2 : 0);
                    if (S.aim == 1) S.penisSet = false, S.stimHold = 0.0f, S.heldZone.clear();
                }
            } else if (cmd == "shaftup" && p.size() >= 2) {
                S.shaftUp = std::clamp(S.shaftUp + 0.3f * Num(p, 1), -2.5f, 2.5f);
            } else if (cmd == "squeeze" && p.size() >= 2) {
                S.squeeze = std::clamp(S.squeeze + 0.2f * Num(p, 1), 0.0f, 1.0f);
            } else if (cmd == "scratch" && p.size() >= 2) {
                S.scratch = std::clamp(S.scratch + 0.2f * Num(p, 1), 0.0f, 1.0f);
            } else if (cmd == "tilt" && p.size() >= 3) {
                const int axis = std::clamp(int(Num(p, 1)), 0, 2);
                S.tilt[std::size_t(axis)] = std::clamp(S.tilt[std::size_t(axis)] + Num(p, 2), -180.0f, 180.0f);
            } else if (cmd == "tiltreset") {
                S.tilt = {};
            } else if (cmd == "release") {
                GemRelease();   // (a gem in / out only now)
                S.heldZone.clear(), S.stimHold = 0.0f, S.walkOn = false, S.rubPos = 0.0f, S.scratch = 0.0f, S.gripSet = false, S.penisSide = 0.0f;
                S.nipSet = false, S.squeeze = 0.0f, S.partX = 0.0f, S.hover = 0.0f;
            } else if (cmd == "look" && p.size() >= 3) {
                Look(Num(p, 1), Num(p, 2));
            } else if (cmd == "pan" && p.size() >= 3) {
                if (S.camOn) S.camLift = std::clamp(S.camLift - Num(p, 2) * 0.12f * cfg.lookSpeed, -95.0f, 25.0f);
            } else if (cmd == "zoomd" && p.size() >= 2) {
                if (S.camOn) S.camDist = std::clamp(S.camDist * (1.0f + Num(p, 1) * 0.004f), 16.0f, 220.0f);
            } else if (cmd == "zoom" && p.size() >= 2) {
                Zoom(int(Num(p, 1)));
            } else if (cmd == "press" && p.size() >= 2) {
                (void)p;   // (the wheel no longer presses)
            } else if (cmd == "tool" && p.size() >= 2) {
                S.tool = p[1];
                if (S.tool == "penis" && !S.canPenis) S.tool = "hand";   // (a player without one)
                S.toolAge = 0.0f, S.penisTold = false, S.erect = false, S.aim = 0;
                S.tightDone = false, S.tightGate = 0.10f, S.tightFirst = true;   // (a tool's first way in is tight again)
                S.pierced[0] = S.pierced[1] = false;
                if (S.tool != "penis") DropGraft();
                if (auto* me = RE::PlayerCharacter::GetSingleton()) me->NotifyAnimationGraph(S.tool == "penis" ? "SOSFastErect" : "SOSFlaccid");
            } else if (cmd == "stripgrab" && p.size() >= 4) {
                PullGrab(a, RE::FormID(std::strtoul(p[1].c_str(), nullptr, 16)), Num(p, 2), Num(p, 3));
            } else if (cmd == "stripmv" && p.size() >= 3) {
                PullMove(a, std::clamp(Num(p, 1), -0.2f, 0.2f), std::clamp(Num(p, 2), -0.2f, 0.2f));
            } else if (cmd == "stripdrop") {
                PullDrop();
            } else if (cmd == "strip" && p.size() >= 2) {
                const auto id = RE::FormID(std::strtoul(p[1].c_str(), nullptr, 16));
                auto*      armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id);
                if (!armor) return;
                const auto it = std::find(S.stripped.begin(), S.stripped.end(), id);
                if (it != S.stripped.end()) {
                    Equip(a, armor);
                    S.stripped.erase(it);
                } else if (Strippable(armor)) {
                    Unequip(a, armor);
                    S.stripped.push_back(id);
                    // taking her clothes off is an act of its own: she minds it unless she is close or already aroused
                    if (cfg.displeasure) {
                        const int tol = S.tolerance + (S.arousal >= 70.0f ? 2 : S.arousal >= 40.0f ? 1 : 0);
                        S.displeasure += (tol >= 5 ? 0.0f : tol >= 3 ? 8.0f : 25.0f) * cfg.displeasureGain * S.relAnnoy;
                    }
                    S.idle = 0.0f;
                }
                UiSend("touchItems", ItemsJson(a));
            } else if (cmd == "stripall") {
                for (auto* armor : WornOf(a)) {
                    Unequip(a, armor);
                    S.stripped.push_back(armor->GetFormID());
                }
                if (cfg.displeasure) {
                    const int tol = S.tolerance + (S.arousal >= 70.0f ? 2 : S.arousal >= 40.0f ? 1 : 0);
                    S.displeasure += (tol >= 5 ? 0.0f : tol >= 3 ? 15.0f : 45.0f) * cfg.displeasureGain;
                }
                UiSend("touchItems", ItemsJson(a));
            } else if (cmd == "dressall") {
                for (auto id : S.stripped)
                    if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id)) Equip(a, armor);
                S.stripped.clear();
                UiSend("touchItems", ItemsJson(a));
            } else if (cmd == "pose" && p.size() >= 2) {
                PlayPose(std::size_t(std::max(0.0f, Num(p, 1))));
            } else if (cmd == "posereset") {
                a->NotifyAnimationGraph("IdleForceDefaultState");
                S.tilt = {};               // (her whole-body turn)
                g_poseReset.store(true);   // (and every point the pose mode set: the poser lets go of them)
            } else if (cmd == "posemode") {
                if (Bridge::PoserReady()) SetPoseMode(true);
                else Note("포즈 조정 기능이 꺼져 있다 (SLADTouch.log)");
            }
            (void)a_dt;
        }

        // how far her vagina opens under what is put in her, each frame, against the parting hands at their widest (the
        // measure): a finger 0.4 of it, the dildo as much, his penis 1.1, a soul gem by its size beside a lesser one
        // (about the dildo), while it passes her entrance
        void VaginaOpening(RE::Actor* a, RE::NiAVObject* a_root)
        {
            if (S.stimHold <= 0.0f || S.heldZone != "vagina" || S.aim != 0) return;
            const ZoneDef* z = ZoneById(S.heldZone);
            if (!z || Covered(a, z->cover)) return;
            const float k = a_root->world.scale;
            const float full = 1.6f / 3.0f * (PpaOf("vagina") ? 1.0f : 0.6f) * cfg.spreadFollow;
            float       want = 0.0f;
            if (ShaftTool()) {   // (from its tip at her entrance to just past it)
                const float t = S.rubPos * 0.5f + 0.5f;
                const float in = std::clamp((t - S.shaftT0 + 0.02f) / std::max(S.shaftT1 - S.shaftT0 + 0.02f, 0.02f), 0.0f, 1.0f);
                want = full * (S.tool == "penis" ? 1.1f : 1.0f) * in;
            } else if (S.handKind == "insert" && S.fingerDepth > -900.0f) {
                const bool two = S.tool == "gem" && S.gemOutMode;
                want = full * (two ? 0.55f : 0.4f) * std::clamp((S.fingerDepth + 0.3f * k) / (1.0f * k), 0.0f, 1.0f);
                const bool gemOn = S.tool == "gem" && (S.gemOutMode ? S.gemGrab : S.gemSel != 0 && !S.gemIn && !S.gemDeposited);
                if (gemOn && S.gemLen > 0.1f) {
                    const float lesser = GemLength(a_root, 0x0002E4E4);   // (a lesser soul gem: about the dildo)
                    const float size = std::clamp(lesser > 0.1f ? GemLength(a_root, S.gemOutMode ? S.gemInsideForm : S.gemSel) / lesser : 1.0f, 0.4f, 1.4f);
                    const float pass = (S.fingerDepth + S.gemLen) / S.gemLen;   // 0: its front at her entrance, 1: all of it in her
                    want = std::max(want, full * size * std::clamp(1.25f - std::fabs(pass - 0.5f) * 2.5f, 0.0f, 1.0f));
                }
            }
            for (auto& sp : S.spreads)
                if (std::string_view(sp.zone) == "vagina") sp.want = std::max(sp.want, want);
        }

        // ------------------------------------------------------------------------------------------------ the frame
        void FrameCpp()
        {
            static auto last = std::chrono::steady_clock::now();
            const auto  now = std::chrono::steady_clock::now();
            const float dt = std::clamp(std::chrono::duration<float>(now - last).count(), 0.0f, 0.1f);
            last = now;

            if (g_startAsked.exchange(false)) Start();
            std::vector<std::string> actions;
            {
                std::scoped_lock l(g_actionLock);
                actions.swap(g_actions);
            }
            if (!S.on) return;
            auto* ui = RE::UI::GetSingleton();
            auto* pl = RE::PlayerCharacter::GetSingleton();
            auto* a = Target();
            auto* root = a ? a->Get3D(false) : nullptr;
            if (!a || !root || !pl || a->IsDead() || a->IsDisabled()) return End(2);
            if (a->IsInCombat() || pl->IsInCombat() || a->GetPosition().GetDistance(pl->GetPosition()) > cfg.maxDistance) return End(2);
            if (g_poseOffAsked.exchange(false)) SetPoseMode(false);
            if (ui && ui->GameIsPaused()) return;   // a game menu over it: nothing moves

            for (auto& t : actions) {
                HandleAction(t, a, dt);
                if (!S.on) return;
            }

            S.age += dt, S.idle += dt, S.afterglow += dt;
            S.stimHold = std::max(0.0f, S.stimHold - dt), S.reachHold = std::max(0.0f, S.reachHold - dt);
            for (auto& f : S.faceHold) f = std::max(0.0f, f - dt);
            // her pose once the scripts have answered (after her talk's last gesture)
            if (cfg.startPose && S.setup && !S.posed && S.age > 0.6f) {
                S.posed = true;
                if (auto* idle = RE::TESForm::LookupByID(0x000B240A)) {   // IdleHandsBehindBack
                    RE::Actor* who = a;
                    CallScript("OnPoseIdle", RE::MakeFunctionArguments(std::move(who), std::move(idle)));
                }
            }
            // her little moments while the hand is on her: by how she takes it
            if (S.beatLeft > 0.0f) S.beatLeft = std::max(0.0f, S.beatLeft - dt);
            if (S.stimHold > 0.0f && (S.beatWait -= dt) <= 0.0f) {
                S.beatWait = 4.0f + 3.0f * float(std::rand() % 100) / 100.0f;
                S.beatKind = S.displeasure >= 20.0f ? -1 : S.arousal >= 75.0f ? 4 : S.arousal >= 40.0f ? 3 : 2;   // (no shaking or shrinking away)
                S.beatLeft = S.beatKind < 2 ? 0.0f : 1.0f;
                if (S.beatKind >= 0) UiSend("touchBeat", { { "kind", S.beatKind } });
            }
            S.milkWait = std::max(0.0f, S.milkWait - dt), S.noteWait = std::max(0.0f, S.noteWait - dt);
            // the hand rests: both gauges come down
            if (S.idle > 2.0f) {
                S.arousal -= 0.6f * dt;
                S.displeasure -= 1.5f * dt;
            }
            S.arousal = std::clamp(S.arousal, 0.0f, 100.0f);
            S.displeasure = std::clamp(S.displeasure, 0.0f, 100.0f);
            if (S.arousal >= 100.0f) Climax(a);
            if (cfg.displeasure && S.displeasure >= 100.0f) return End(1);

            // her breasts let go a moment after the hand does
            for (std::size_t b = 0; b < 2; ++b) {
                S.breastHold[b] = std::max(0.0f, S.breastHold[b] - dt);
                if (S.breastHold[b] <= 0.0f) S.breast[b] = Bridge::BreastAsk{};
            }
            PublishBreasts();
            PublishHead(dt);
            if (cfg.bones) VaginaOpening(a, root), ApplySpreads(root, dt, false), ApplyButt(root, dt, false);
            ApplyPull(root, dt);   // (her gear pulled at in the strip panel)
            // the player's own body is out of the picture (not while posing: his points are his to move)
            // still gloves on him (something put them back, or the first try was too early): off again, a few times at most
            if (cfg.hidePlayer && cfg.showHands && S.gloveTries < 5 && S.age > 0.5f * float(S.gloveTries + 1))
                if (auto* worn = pl->GetWornArmor(Slot::kHands)) {
                    ++S.gloveTries;
                    if (!S.gloves) S.gloves = worn->GetFormID();
                    Gloves(worn, true);
                    logger::info("touch: gloves still on him ({} {:08X}) - taken off again (try {})", worn->GetName(), worn->GetFormID(), S.gloveTries);
                }
            // his hand's part is still the glove's mesh although he no longer wears it (the game left his 3D as it was): his 3D
            // is built again, once. What the hand's part is made of goes into the log once, either way
            if (cfg.hidePlayer && cfg.showHands && S.age > 0.4f)
                if (const auto& biped = pl->GetBiped(false)) {
                    auto* item = biped->objects[std::size_t(RE::BIPED_OBJECT::kHands)].item;
                    auto* worn = pl->GetWornArmor(Slot::kHands);
                    if (!S.handsTold) {
                        S.handsTold = true;
                        logger::info("touch: his hand's part is {} ({:08X}); in the hands slot he wears {}", item && item->GetName() && *item->GetName() ? item->GetName() : "his skin / nothing",
                            item ? item->GetFormID() : 0, worn ? worn->GetName() : "nothing");
                    }
                    const bool gloveMesh = item && item->Is(RE::FormType::Armor) && Strippable(item->As<RE::TESObjectARMO>());
                    // (building his whole 3D again for this left him with no hand at all - not done; the scripts' own unequip
                    // call is what makes the game change his hand's mesh)
                    if (gloveMesh && !worn && !S.handsRebuilt && S.age > 2.0f) {
                        S.handsRebuilt = true;
                        logger::warn("touch: his hand's part is still the glove he took off ({})", item->GetName());
                    }
                }
            SnapZones(root, dt);
            S.mouthWant = 0.0f;   // (the hand and the shaft each open her mouth as far as they need)
            if (g_gemToy) g_gemToy->SetAppCulled(true);   // (shown only while the gem tool's finger holds it)
            PlaceHand(root, dt);
            S.mouthHeld = std::max(0.0f, S.mouthHeld - dt);
            S.aim = S.tool == "penis" && S.aimMode && S.stimHold <= 0.0f ? 1 : 0;
            if (S.mouthFinger > -8.0f && !(S.handOn && S.handZone == "lips")) S.mouthFinger = -9.0f;
            PlacePenis(root, dt);
            ApplyMouth(dt);
            Sounds(a, dt);
            {   // the mouse's own travel while a part is held (the cursor at the screen's edge doesn't stop it)
                float rx = 0.0f, ry = 0.0f;
                {
                    std::scoped_lock l(g_rawLock);
                    rx = g_rawX, ry = g_rawY, g_rawX = g_rawY = 0.0f;
                }
                S.rawSeen = std::max(0.0f, S.rawSeen - dt);
                if (S.dragGrace > 0.0f) S.dragGrace -= dt, rx = ry = 0.0f;               // (the handover's jump)
                if (std::fabs(rx) > 150.0f || std::fabs(ry) > 150.0f) rx = ry = 0.0f;   // (a jump of the cursor, not a hand's travel)
                if (S.stimHold > 0.0f && !S.heldZone.empty() && (rx != 0.0f || ry != 0.0f)) {
                    const float h = 1080.0f;   // (as the poser's cursor: a raw unit is a pixel of a 1080 high screen; down is +)
                    const float dx = std::clamp(rx / h, -0.2f, 0.2f), dy = std::clamp(ry / h, -0.2f, 0.2f);
                    Travel(dx, dy);
                    S.rawSeen = 0.3f;
                    S.rawAcc += std::hypot(dx, dy), S.rawAdx += dx, S.rawAdy += dy;
                }
                if (g_dragFree.load()) {
                    if (g_dragRight.exchange(false) && S.tool == "penis" && S.cum >= 100.0f) Shoot(a);   // (the right button: his climax)
                    if (const int w = g_dragWheel.exchange(0); w != 0) WheelHeld(w);
                    S.dragQuiet += dt;
                    if (g_dragEnd.exchange(false) || S.poseMode || S.dragQuiet > 1.5f) EndDragFree();
                }
            }
            Strands(a, root, dt);   // (OStrands' wet strands as a tool leaves her)
            OStrandsFrame();        // (OStrands reads her as she is posed now)
            if (S.fingerDepth > -900.0f && !(S.handOn && S.handKind == "insert")) S.fingerDepth = -999.0f;
            if (const bool hide = S.stimHold > 0.0f && !S.poseMode; hide != S.cursorHidden) ShowCursor(!hide);
            if (!S.handOn && !S.penisOn && !S.drawn.empty()) DrawAsBefore();
            if (const bool hide = cfg.hidePlayer; hide != S.playerHidden || hide) HidePlayer(hide);
            CameraFrame(root, dt);
            CamLight(true);   // (her lit from the camera, however it looks at her)
            // the stretched mesh: let go a moment after the hand, the scripts told when it changed enough (never more than 5 times a second)
            if (cfg.morphs) {
                S.morphHold = std::max(0.0f, S.morphHold - dt);
                if (S.morphHold <= 0.0f) {
                    S.nipPull = std::max(0.0f, S.nipPull - dt * 4.0f);
                    S.breastPress = std::max(0.0f, S.breastPress - dt * 4.0f);
                    S.breastPull = std::max(0.0f, S.breastPull - dt * 4.0f);
                }
                S.morphWait = std::max(0.0f, S.morphWait - dt);
                if (S.morphHold > 0.0f) S.breastPress = std::min(S.breastPress, std::clamp((S.press - 0.4f) / 0.6f, 0.0f, 1.0f));   // (the wheel eases it while the hand stays)
                const bool none = S.nipPull <= 0.0f && S.breastPull <= 0.0f && S.breastPress <= 0.0f;
                const bool changed = std::fabs(S.nipPull - S.nipSent) >= (g_morphs ? 0.035f : 0.08f) || std::fabs(S.breastPull - S.breastSent) >= (g_morphs ? 0.035f : 0.08f) ||
                                     std::fabs(S.breastPress - S.pressSent) >= (g_morphs ? 0.035f : 0.08f) || ((S.nipSent > 0.0f || S.breastSent > 0.0f || S.pressSent > 0.0f) && none);
                // her shape is changing: her skin is read again a few times a second, so the hand stays on it
                if ((S.nipSent > 0.0f || S.breastSent > 0.0f || S.pressSent > 0.0f) && (S.staleTick -= dt) <= 0.0f) S.staleTick = 0.2f, Bridge::SkinStale(S.targetId);
                if (changed && S.morphWait <= 0.0f) {
                    S.morphWait = g_morphs ? 0.08f : 0.2f;
                    S.nipSent = S.nipPull, S.breastSent = S.breastPull, S.pressSent = S.breastPress;
                    RE::Actor* who = a;
                    float      n = S.nipPull, b = S.breastPull, pr = S.breastPress;
                    if (!MorphsNow(a, n, b, pr)) CallScript("OnMorph", RE::MakeFunctionArguments(std::move(who), std::move(n), std::move(b), std::move(pr)));
                    Bridge::SkinStale(S.targetId);
                }
            }
            if ((S.redressTick -= dt) <= 0.0f && !S.stripped.empty()) {   // (something put a piece back on her: off again)
                S.redressTick = 0.3f;
                for (auto id : S.stripped)
                    if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id)) {
                        const std::uint32_t mask = armor->GetSlotMask().underlying();
                        for (std::uint32_t bit = 0; bit < 32; ++bit)
                            if ((mask >> bit) & 1u) {
                                if (a->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit)) == armor) {
                                    Unequip(a, armor);
                                    logger::info("touch: {} was put back on her during the session - off again", armor->GetName());
                                }
                                break;
                            }
                    }
            }
            if ((S.gearTick -= dt) <= 0.0f) {
                S.gearTick = 0.1f;
                static Sent sent;
                UiSendChanged("touchGear", GearJson(a, root), sent);
            }

            // the scripts once a second (OSL Aroused, Blush When Aroused), the page ten / thirty times
            if ((S.tick -= dt) <= 0.0f) {
                S.tick = 1.0f;
                if (auto* me = RE::PlayerCharacter::GetSingleton()) {
                    static RE::TESObjectMISC* ivory = nullptr;
                    if (!ivory)
                        if (auto* dh = RE::TESDataHandler::GetSingleton()) ivory = dh->LookupForm<RE::TESObjectMISC>(0x801, "SLADTouch.esl");
                    json                    gems = json::array();
                    int                     ivoryCount = 0;
                    std::vector<RE::FormID> ok;
                    {
                        std::scoped_lock l(g_gemOkLock);
                        ok = g_gemOk;
                    }
                    for (auto& [obj, count] : me->GetInventoryCounts()) {
                        if (!obj || count <= 0) continue;
                        if (obj == ivory) ivoryCount = count;
                        else if (S.gemRoom > 0 && std::find(ok.begin(), ok.end(), obj->GetFormID()) != ok.end()) gems.push_back({ { "id", std::format("{:08X}", obj->GetFormID()) }, { "name", obj->GetName() }, { "n", count } });
                    }
                    const std::string gs = gems.dump(), ds = ivory ? std::to_string(ivoryCount) : "none";
                    if (gs != S.gemsSent) S.gemsSent = gs, UiSend("touchGems", gems);
                    {   // (what she carries: the gem tool's "take out")
                        auto*             f = S.gemInsideForm ? RE::TESForm::LookupByID(S.gemInsideForm) : nullptr;
                        const std::string os = std::format("{}|{:08X}", S.gemInside, S.gemInsideForm);
                        static std::string outSent;
                        if (os != outSent) outSent = os, UiSend("touchGemOut", { { "n", S.gemInside }, { "name", f ? f->GetName() : "" } });
                    }
                    if (ds != S.dildoSent) S.dildoSent = ds, UiSend("touchIvory", { { "n", ivoryCount }, { "known", ivory != nullptr } });
                    if (S.tool == "dildo" && ivory && ivoryCount <= 0) S.tool = "hand";
                }
                float ar = S.arousal, di = S.displeasure;
                bool  expr = cfg.sceneExpr;
                CallScript("OnTick", RE::MakeFunctionArguments(std::move(a), std::move(ar), std::move(di), std::move(expr)));
            }
            if (cfg.debug && (S.debugTick -= dt) <= 0.0f) {
                S.debugTick = 0.1f;
                const ZoneDef* dz = ZoneById(S.handZone);
                RE::NiPoint3   zat;
                if (dz) ZoneAt(*dz, root, zat);
                const std::string text = std::format(
                    "zone {} ({})  kind {}  hand {}{}  held {:.2f}s\nhand at {:.1f} {:.1f} {:.1f}  zone at {:.1f} {:.1f} {:.1f}  apart {:.2f}\n"
                    "walk {}  skin asked {}  push {:.2f}  open {:.0f} {:.0f} {:.0f} {:.0f}\nrub {:.2f}  press {:.2f}  mouse left {:.4f} {:.4f}\n"
                    "breast ask L {:.2f}/{:.2f} R {:.2f}/{:.2f}  morph nip {:.2f} pull {:.2f} press {:.2f}\ncamera yaw {:.2f} pitch {:.2f} dist {:.0f} lift {:.0f}  look off {}",
                    S.handZone, S.heldZone, S.handKind, S.handOn ? (S.handRight ? "right" : "left") : "none", S.handBoth ? "+both" : "", S.stimHold,
                    S.handAt.x, S.handAt.y, S.handAt.z, zat.x, zat.y, zat.z, (S.handAt - zat).Length(), S.walkOn, S.measured, S.handPush, S.fingerOpen[1], S.fingerOpen[2],
                    S.fingerOpen[3], S.fingerOpen[4], S.rubPos, S.press, S.walkX, S.walkY, S.breast[0].lift, S.breast[0].side, S.breast[1].lift, S.breast[1].side, S.nipPull,
                    S.breastPull, S.breastPress, S.camYaw, S.camPitch, S.camDist, S.camLift, S.lookOff);
                UiSend("touchDebug", { { "text", text } });
                if (S.handOn && (S.debugLog -= 0.1f) <= 0.0f) {
                    S.debugLog = 0.5f;
                    std::string line = text;
                    std::replace(line.begin(), line.end(), '\n', ' ');
                    logger::info("touch debug: {}", line);
                }
            }
            if ((S.uiTick -= dt) <= 0.0f) {
                S.uiTick = 0.1f;
                json st = { { "a", S.arousal }, { "d", S.displeasure }, { "c", S.climaxes }, { "tol", S.tolerance }, { "milk", S.lactating },
                    { "pose", S.poseMode }, { "p", S.persona }, { "press", S.press }, { "dbg", cfg.debug },
                    { "cum", S.tool == "penis" ? S.cum : -1.0f }, { "aim", S.aim }, { "gemRoom", S.gemRoom }, { "penis", S.canPenis } };
                if (!S.note.empty()) st["note"] = S.note, S.note.clear();
                static Sent sent;
                UiSendChanged("touchState", st, sent);
            }
            if (!S.poseMode && (S.spotTick -= dt) <= 0.0f) {
                S.spotTick = 1.0f / 30.0f;
                static Sent sent;
                UiSendChanged("touchSpots", SpotsJson(a, root), sent);
            }
        }

        // ------------------------------------------------------------------------------------------------ Papyrus natives
        using Tag = RE::StaticFunctionTag;
        // her own SexLab voice (the scripts: sslVoiceSlots / sslBaseVoice): mild, medium, hot, her climax, muffled
        void N_SetVoice(RE::StaticFunctionTag*, RE::TESSound* a_mild, RE::TESSound* a_medium, RE::TESSound* a_hot, RE::TESSound* a_orgasm, RE::TESSound* a_muffled)
        {
            Sfx::SetSexLabVoice(a_mild, a_medium, a_hot, a_orgasm, a_muffled);
        }
        void N_GemForms(RE::StaticFunctionTag*, std::vector<RE::TESForm*> a_forms)
        {
            std::scoped_lock l(g_gemOkLock);
            g_gemOk.clear();
            for (auto* f : a_forms)
                if (f) g_gemOk.push_back(f->GetFormID());
        }
        // the player's sex as SexLab P+ has it: 0 male, 1 female, 2 futanari (3 / 4 creatures)
        // SexLab P+ (its scripts have SexLabRegistry) or the classic SexLab: asked of the script machine once a run
        bool N_SexLabPlus(RE::StaticFunctionTag*)
        {
            static std::atomic<int> known{ -1 };
            if (known.load() < 0) {
                auto*                                             vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
                const bool plus = vm && vm->GetScriptObjectType1("SexLabRegistry", type) && type;
                known = plus ? 1 : 0;
                logger::info("touch: SexLab {}", plus ? "P+ (SexLabRegistry is there)" : "classic, or none (no SexLabRegistry): the classic calls");
            }
            return known.load() == 1;
        }
        void N_PlayerSex(RE::StaticFunctionTag*, std::int32_t a_sex)
        {
            S.canPenis = a_sex == 0 || a_sex == 2 || a_sex == 3;
            if (!S.canPenis && S.tool == "penis") S.tool = "hand";
            logger::info("touch: the player - sex {} ({})", a_sex, S.canPenis ? "the penis tool" : "no penis tool");
        }
        void N_GemInside(RE::StaticFunctionTag*, std::int32_t a_count, RE::TESForm* a_gem)
        {
            S.gemInside = std::max(0, a_count), S.gemInsideForm = a_gem ? a_gem->GetFormID() : 0;
        }
        void N_GemRoom(RE::StaticFunctionTag*, std::int32_t a_room)
        {
            if (a_room < 0) S.note = "이 소울젬은 넣을 수 없다";
            else S.gemRoom = a_room;
        }
        void N_Setup(Tag*, RE::Actor* a_actor, float a_arousal, std::int32_t a_tolerance, bool a_lactating, std::int32_t a_persona, float a_displeasure)
        {
            SKSE::GetTaskInterface()->AddTask([id = a_actor ? a_actor->GetFormID() : 0, a_arousal, a_tolerance, a_lactating, a_persona, a_displeasure] {
                if (!S.on || id != S.targetId) return;
                S.arousal = std::clamp(a_arousal, 0.0f, 99.0f);
                S.tolerance = std::clamp(int(a_tolerance), 0, 6);
                {   // how much she minds, by how close she is to him (her tolerance as the scripts read it at the start)
                    constexpr float kRel[7] = { 1.8f, 1.4f, 1.0f, 0.6f, 0.35f, 0.1f, 0.05f };
                    S.relAnnoy = kRel[S.tolerance];
                }
                S.lactating = a_lactating;
                S.persona = std::clamp(int(a_persona), 0, 8);
                if (cfg.displeasure && cfg.memory) S.displeasure = std::clamp(a_displeasure, 0.0f, 80.0f);
                S.setup = true;
                logger::info("touch: {} - arousal {:.0f}, tolerance {}, {}", S.name, S.arousal, S.tolerance, a_lactating ? "carrying soul gems (milk)" : "no milk");
            });
        }
        bool        N_IsActive(Tag*) { return g_active.load(); }
        RE::Actor*  N_Target(Tag*) { return RE::TESForm::LookupByID<RE::Actor>(g_targetId.load()); }
        void        N_Stop(Tag*, std::int32_t a_reason)
        {
            SKSE::GetTaskInterface()->AddTask([a_reason] { End(a_reason); });
        }
        void N_Add(Tag*, float a_arousal, float a_displeasure)
        {
            SKSE::GetTaskInterface()->AddTask([a_arousal, a_displeasure] {
                if (S.on) S.arousal += a_arousal, S.displeasure += a_displeasure;
            });
        }
        bool N_Squirt(Tag*, RE::Actor* a_actor, float a_strength)
        {
            return SquirtNow(a_actor, a_strength);
        }
        void N_FireAnimEvent(Tag*, RE::Actor* a_actor, RE::BSFixedString a_tag)
        {
            SKSE::GetTaskInterface()->AddTask([h = a_actor ? a_actor->GetHandle() : RE::ActorHandle(), tag = std::string(a_tag.c_str())] {
                if (auto p = h.get()) FireAnimEvent(p.get(), tag);
            });
        }
        bool RegisterNatives(RE::BSScript::IVirtualMachine* a_vm)
        {
            a_vm->RegisterFunction("GemRoom", "SLAD_Touch", N_GemRoom);
            a_vm->RegisterFunction("GemForms", "SLAD_Touch", N_GemForms);
            a_vm->RegisterFunction("GemInside", "SLAD_Touch", N_GemInside);
            a_vm->RegisterFunction("PlayerSex", "SLAD_Touch", N_PlayerSex);
            a_vm->RegisterFunction("SexLabPlus", "SLAD_Touch", N_SexLabPlus);
            a_vm->RegisterFunction("SetVoice", "SLAD_Touch", N_SetVoice);
            a_vm->RegisterFunction("Setup", "SLAD_Touch", N_Setup);
            a_vm->RegisterFunction("IsActive", "SLAD_Touch", N_IsActive);
            a_vm->RegisterFunction("Target", "SLAD_Touch", N_Target);
            a_vm->RegisterFunction("Stop", "SLAD_Touch", N_Stop);
            a_vm->RegisterFunction("Add", "SLAD_Touch", N_Add);
            a_vm->RegisterFunction("Squirt", "SLAD_Touch", N_Squirt);
            a_vm->RegisterFunction("FireAnimEvent", "SLAD_Touch", N_FireAnimEvent);
            return true;
        }

        void OnMessage(std::uint32_t a_type)
        {
            switch (a_type) {
            case SKSE::MessagingInterface::kPostPostLoad:
                ConnectSkee();
                break;
            case SKSE::MessagingInterface::kDataLoaded:
                if (!g_morphs) ConnectSkee();
                LoadPpa();
                Sfx::Load();
                LoadSettings();
                LoadPoses();
                UiInit();
                break;
            case SKSE::MessagingInterface::kPostLoadGame:
                // someone a session held when the save was made is let go (the scripts know who)
                CallScript("OnGameLoad", RE::MakeFunctionArguments());
                break;
            case SKSE::MessagingInterface::kPreLoadGame:
                BonesForget();   // (no skeleton of the old world is kept)
                // the world goes away: nothing of the session is put back on anything
                CamLight(false);   // (the camera light out of the scene before the world goes)
                if (S.on) {
                    EndTools();
                    S = Session{};
                    g_active = false, g_targetId = 0, g_poseMode = false;
                    g_hudSaved.clear();
                    CameraEnd();
                    PublishBreasts();
                    PublishHead(0.0f);
                    if (UiUsable()) {
                        UiFocus(false);
                        g_api->Hide(g_view);
                    }
                }
                break;
            default:
                break;
            }
        }
    }

    void Load()
    {
        // (no message listener of its own: SKSE keeps one per plugin, and the poser's would replace it - Bridge::TouchMessage)
        if (auto* p = SKSE::GetPapyrusInterface()) p->Register(RegisterNatives);
    }

    // the poser's frame hook, once a frame on the main thread
    static void Frame()
    {
        try {
            if (!S.on) {
                FrameCpp();
            } else {   // (a session: what it costs each frame, for the log when it ends)
                const auto from = std::chrono::steady_clock::now();
                FrameCpp();
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
                g_costSum += ms, g_costWorst = std::max(g_costWorst, ms), ++g_costFrames;
            }
        } catch (const std::exception& e) {
            static int told = 0;
            if (told++ < 5) SKSE::log::error("touch: frame failed ({})", e.what());
        }
    }
}

namespace Bridge
{
    void TouchFrame() { Touch::Frame(); }
    void TouchMessage(std::uint32_t a_type) { Touch::OnMessage(a_type); }
    bool TouchActive() { return Touch::g_active.load(); }
    bool TouchHas(std::uint32_t a_id)
    {
        if (!Touch::g_active.load()) return false;
        auto* pl = RE::PlayerCharacter::GetSingleton();
        return a_id == Touch::g_targetId.load() || (pl && a_id == pl->GetFormID());
    }
    bool PoseMode() { return Touch::g_poseMode.load(); }
    bool BreastWanted(int a_side, BreastAsk& a_out)
    {
        if (a_side < 0 || a_side > 1) return false;
        std::scoped_lock l(Touch::g_breastLock);
        a_out = Touch::g_breast[std::size_t(a_side)];
        return Touch::g_breastOn[std::size_t(a_side)];
    }
    bool HeadWanted(float a_out[3])
    {
        std::scoped_lock l(Touch::g_breastLock);
        for (std::size_t i = 0; i < 3; ++i) a_out[i] = Touch::g_head[i];
        return Touch::g_headOn;
    }
    bool GazeWanted(GazeAsk& a_out)
    {
        if (!Touch::g_active.load() || Touch::g_poseMode.load() || !Touch::cfg.gaze) return false;
        a_out.neckDeg = Touch::cfg.gazeNeck, a_out.share = Touch::cfg.gazeShare;
        a_out.eyeH = Touch::cfg.gazeEyeH, a_out.eyeV = Touch::cfg.gazeEyeV;
        a_out.signH = Touch::cfg.gazeSignH, a_out.signV = Touch::cfg.gazeSignV;
        a_out.debug = Touch::cfg.debug;
        return true;
    }
    bool TouchDragFree() { return Touch::g_dragFree.load(); }
    void TouchDragButton(int a_device, int a_id, bool a_pressed, bool a_fresh)
    {
        if (!Touch::g_dragFree.load()) return;
        if (a_device == 1) {   // the mouse
            if (a_id == 0 && !a_pressed) Touch::g_dragEnd = true;                 // the left button up: the part is let go
            else if (a_id == 1 && a_fresh) Touch::g_dragRight = true;             // the right button
            else if ((a_id == 8 || a_id == 9) && a_fresh) Touch::g_dragWheel += a_id == 8 ? -1 : 1;   // the wheel (8 up, 9 down)
        } else if (a_device == 0 && a_id == 0x01 && a_fresh) Touch::g_dragEnd = true;   // Esc
    }
    void TouchMouse(float a_dx, float a_dy)
    {
        if (!Touch::g_active.load()) return;
        std::scoped_lock l(Touch::g_rawLock);
        Touch::g_rawX += a_dx, Touch::g_rawY += a_dy;
    }
    void TiltZero()
    {
        std::scoped_lock l(Touch::g_breastLock);
        Touch::g_tiltZero = true;
    }
    bool TakePoseReset() { return Touch::g_poseReset.exchange(false); }
    void TiltAdd(const float a_add[3])
    {
        std::scoped_lock l(Touch::g_breastLock);
        for (std::size_t i = 0; i < 3; ++i) Touch::g_tiltAdd[i] += a_add[i];
    }
    bool BodyTilt(float a_out[3])
    {
        std::scoped_lock l(Touch::g_breastLock);
        if (a_out)
            for (std::size_t i = 0; i < 3; ++i) a_out[i] = Touch::g_tilt[i];
        return Touch::g_tiltOn;
    }
    bool ReachWanted(float& a_x, float& a_y, int& a_side)
    {
        std::scoped_lock l(Touch::g_breastLock);
        a_x = Touch::g_reachX, a_y = Touch::g_reachY, a_side = 1;
        return Touch::g_reachOn;
    }
    bool InputSeen(bool a_move, int a_device, int a_id, bool a_fresh, bool a_panelOpen)
    {
        if (a_move || !a_fresh) return false;
        if (Touch::g_poseMode.load()) {
            // Esc / Tab leave the pose mode (not while the poser's own panel is open: Esc is its)
            if (a_device == 0 && !a_panelOpen && (a_id == 0x01 || a_id == 0x0F)) {
                Touch::g_poseOffAsked = true;
                return true;
            }
            return false;
        }
        if (a_device == 1 && a_id == Touch::cfg.startButton && !Touch::g_active.load()) {
            auto* ui = RE::UI::GetSingleton();
            if (ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) Touch::g_startAsked = true;
        }
        return false;
    }
}
