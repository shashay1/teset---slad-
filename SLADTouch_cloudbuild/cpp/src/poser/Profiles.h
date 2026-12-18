// Fabulous Poser 1.1: saved alignments per scene stage.
//
// A stage (an OStim scene node, a SexLab animation's stage - SexLab.h) has up to 5 profiles. A profile holds, for each
// position in the scene (the framework's actor index - whoever stands there), the movements that were LOCKED and where: saving keeps exactly what was locked,
// nothing that was only being dragged. Movements are kept by name (Anatomy.h), so a file stays good when movements
// are added later; a line this build can't read is skipped, the other profiles of a file are written back as they
// were read.
//
// Applying a profile to someone: every movement it names is locked at its value (the joint eases there, as a locked
// point does); every other locked movement is let go (it eases back into the animation); a movement the mouse holds
// right now is left to the mouse. An empty profile therefore means the plain animation.
//
// The file (one per stage):
//   ; Fabulous Poser - saved alignments of one scene stage: <stage>
//   [Profile 2]
//   0 head nod = 0.2618
//   1 left elbow = -0.35
// A hand resting LOCKED on someone (HandContact.h) is kept as lines of the very same form - numbers only, so an
// older build keeps them in the file and applies none of them (no movement has those names):
//   0 left hand on NPC Spine1 [Spn1] = 1      the bone of hers it rests on = her position in the scene
//   0 left hand on x = 1.25                   x y z, nx ny nz, fx fy fz: the spot, its normal, the fingers' way (that bone's space)
//   0 left hand on kind = 0                   0 flat, 1 wrap, 2 cup, 3 concave
// beside the arm, grips and spread the lock baked into the locked pose: those come back as any movement does, and they are
// the hand's pose wherever the contact can't be put back (an older build: always).
// No game types in here: it works on plain text and skeleton data only.
#pragma once

#include "HandContact.h"
#include "PoseEngine.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace SP
{
    constexpr int kProfileSlots = 5;

    struct ProfileValue
    {
        int         position = 0;   // the actor's index in the scene (OStim's / SexLab's)
        std::string movement;       // Anatomy.h's name ("head nod", "left elbow" ...)
        float       value = 0.0f;   // the offset on top of the animation (radians; finger curl units; game units for the kneel)
    };
    struct StageProfiles
    {
        std::array<std::vector<ProfileValue>, kProfileSlots> slots;   // [0] = profile 1
        bool Empty() const
        {
            for (auto& s : slots)
                if (!s.empty()) return false;
            return true;
        }
    };

    // a stage id as a file name. OStim's ids (its scene files' names, lower case) and classic SexLab's keys (SexLab.h) are used as they are; an id that has to
    // be changed for Windows - a character outside a-z 0-9 _ - ., a capital (Windows names ignore case), a device name
    // (con, nul ...), "" / "." / "..", over 100 characters - gets a fingerprint of the id itself, so two ids never share
    // a file
    inline std::string StageFileName(std::string_view a_stage)
    {
        std::string n;
        bool        changed = false;
        for (char c : a_stage) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
            n += ok ? c : (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : '_';
            changed |= !ok;
        }
        if (n.empty() || n.find_first_not_of('.') == std::string::npos) n = "_" + n, changed = true;   // never "", "." or ".."
        static const char* const kDevices[] = { "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2",
            "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9" };
        const std::string stem = n.substr(0, n.find('.'));
        for (const char* d : kDevices)
            if (stem == d) n = "_" + n, changed = true;
        if (n.size() > 100) n.resize(100), changed = true;
        if (changed) {
            std::uint32_t h = 2166136261u;   // FNV-1a of the id as it was given
            for (unsigned char c : a_stage) h = (h ^ c) * 16777619u;
            char buf[16];
            std::snprintf(buf, sizeof(buf), "~%08x", h);
            n += buf;
        }
        return n + ".ini";
    }

    namespace detail
    {
        inline std::string_view TrimView(std::string_view s)
        {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
            return s;
        }
        inline bool ParseInt(std::string_view s, int& a_out)
        {
            if (s.empty() || s.size() > 6) return false;
            int v = 0;
            for (char c : s) {
                if (c < '0' || c > '9') return false;
                v = v * 10 + (c - '0');
            }
            a_out = v;
            return true;
        }
        inline bool ParseFloat(std::string_view s, float& a_out)
        {
            if (s.empty() || s.size() > 40) return false;
            const std::string str(s);
            char*             end = nullptr;
            const float       v = std::strtof(str.c_str(), &end);
            if (end != str.c_str() + str.size() || !std::isfinite(v)) return false;
            a_out = v;
            return true;
        }
    }

    // reads a stage's file; lines it can't read are skipped (false = nothing usable in it)
    inline bool ParseStage(std::string_view a_text, StageProfiles& a_out)
    {
        a_out = {};
        int  slot = -1;
        bool any = false;
        while (!a_text.empty()) {
            const auto       nl = a_text.find('\n');
            std::string_view line = detail::TrimView(a_text.substr(0, nl));
            a_text.remove_prefix(nl == std::string_view::npos ? a_text.size() : nl + 1);
            if (line.empty() || line.front() == ';' || line.front() == '#') continue;
            if (line.front() == '[') {
                slot = -1;
                int n = 0;
                if (line.size() > 10 && line.back() == ']' && line.substr(0, 9) == "[Profile " && detail::ParseInt(detail::TrimView(line.substr(9, line.size() - 10)), n) && n >= 1 &&
                    n <= kProfileSlots)
                    slot = n - 1;
                continue;
            }
            if (slot < 0) continue;
            const auto eq = line.find('=');
            if (eq == std::string_view::npos) continue;
            const std::string_view left = detail::TrimView(line.substr(0, eq)), right = detail::TrimView(line.substr(eq + 1));
            const auto             sp = left.find_first_of(" \t");
            if (sp == std::string_view::npos) continue;
            ProfileValue v;
            if (!detail::ParseInt(left.substr(0, sp), v.position) || v.position > 32) continue;
            v.movement = std::string(detail::TrimView(left.substr(sp + 1)));
            if (v.movement.empty() || !detail::ParseFloat(right, v.value)) continue;
            a_out.slots[std::size_t(slot)].push_back(std::move(v));
            any = true;
        }
        return any;
    }

    inline std::string WriteStage(std::string_view a_title, std::string_view a_stage, const StageProfiles& a_p)
    {
        std::string out;
        out += "; ";
        out += a_title;
        out += " - saved alignments of one scene stage: ";
        out += a_stage;
        out += "\n; [Profile N], then per locked movement: <position in the scene> <movement> = <offset>\n";
        char buf[64];
        for (int s = 0; s < kProfileSlots; ++s) {
            if (a_p.slots[std::size_t(s)].empty()) continue;
            out += "\n[Profile " + std::to_string(s + 1) + "]\n";
            for (auto& v : a_p.slots[std::size_t(s)]) {
                std::snprintf(buf, sizeof(buf), "%.6g", double(v.value));
                out += std::to_string(v.position) + " " + v.movement + " = " + buf + "\n";
            }
        }
        return out;
    }

    // a movement this person can pose: one of their points (shown on them) drags or wheels it. A man has the breast
    // bones but no breast points; the player has the points the MCM gives him / her (none, the arm and hand points -
    // a man also his kneel, thighs, knees and feet - or the whole body)
    template <class N>
    bool Posable(const Rig<N>& a_rig, const Anatomy& a_an, int a_dof)
    {
        // a grip (a finger closing on what the hand rests on - set by the hand contact or a profile, never by a
        // point) is posable wherever its hand's point is shown
        if (const std::uint8_t o = a_an.dofs[a_dof].ownerHandle; o != kNoHandle) return a_rig.dofOk[a_dof] && a_rig.handleOk[o];
        if (!a_rig.dofOk[a_dof]) return false;
        for (int h = 0; h < kHandleCount; ++h) {
            if (!a_rig.handleOk[h]) continue;
            const auto& hd = a_an.handles[h];
            if (hd.wheel == a_dof) return true;
            for (int i = 0; i < hd.ndrag; ++i)
                if (hd.drag[i] == a_dof) return true;
        }
        return false;
    }

    // the locked movements of someone at a position
    template <class N>
    std::vector<ProfileValue> Capture(const Rig<N>& a_rig, const Anatomy& a_an, int a_position)
    {
        std::vector<ProfileValue> out;
        for (int d = 0; d < kDofCount; ++d) {
            const auto& st = a_rig.dof[d];
            if (!Posable(a_rig, a_an, d) || !st.locked || !std::isfinite(st.target) || std::fabs(st.target) < 1e-4f) continue;
            out.push_back({ a_position, a_an.dofs[d].name, st.target });
        }
        return out;
    }

    // a profile on someone at a position (see the top); the number of movements it set
    template <class N>
    int Apply(Rig<N>& a_rig, const Anatomy& a_an, int a_position, const std::vector<ProfileValue>& a_slot)
    {
        int set = 0;
        for (int d = 0; d < kDofCount; ++d) {
            auto& st = a_rig.dof[d];
            if (st.held) continue;   // the mouse has it
            const ProfileValue* v = nullptr;
            for (auto& x : a_slot)
                if (x.position == a_position && x.movement == a_an.dofs[d].name) v = &x;
            if (v && Posable(a_rig, a_an, d)) {
                st.locked = true, st.target = v->value, st.touched = true;
                ++set;
            } else if (st.locked) {
                st.locked = false;   // eases back into the animation (SmoothDof)
            }
        }
        return set;
    }

    // ------------------------------------------------------------------------------------------------ hand contacts
    // a profile line of a hand contact's (HandContact.h ContactLines), not a movement
    inline bool IsContactLine(const ProfileValue& a_v)
    {
        for (int s = 0; s < 2; ++s)
            if (a_v.movement.starts_with(Hands::ContactName(s, ""))) return true;
        return false;
    }

    // the hands of someone at a position that rest LOCKED on someone of the scene, as a profile's lines (their arm, grips and
    // spread are locked movements: Capture has them). a_positionOf(id): the scene position of who a hand rests on (its
    // ContactActor id), -1 when that one isn't in this scene
    template <class N, class PositionOf>
    std::vector<ProfileValue> CaptureContacts(const Rig<N>& a_rig, const std::array<Hands::HandContact, 2>& a_contacts, const Anatomy& a_an, int a_position,
        PositionOf&& a_positionOf)
    {
        std::vector<ProfileValue> out;
        for (int s = 0; s < 2; ++s) {
            const auto& c = a_contacts[std::size_t(s)];
            if (!a_rig.handleOk[SH(s, hHand)] || !c.Placed() || !c.locked) continue;
            Hands::SavedContact sc;
            if (!Hands::SavedOf(c, a_an, int(a_positionOf(c.partner)), sc)) continue;
            bool finite = true;
            for (const V3& v : { sc.u, sc.n, sc.f }) finite = finite && Finite(v);
            if (finite) Hands::ContactLines(out, a_position, s, sc);
        }
        return out;
    }

    // a hand's contact let go from outside the contact pass - the mouse's reset of a hand, forearm or upper-arm point and its
    // release-all (Interaction.h contactDrops; before the pass), a profile without it (ApplyContacts): it lifts off as the
    // pass' own let-go does, its weight easing back to 0, and takes hold again only once its palm has been off the skin.
    // a_unbake: the movements its lock baked let go too (the mouse); else they stay as they are (a profile just set them).
    // False: it wasn't on anyone
    // a baked hand's record is taken care of in every phase - one that rests on no one any more (it couldn't reach her,
    // she left) keeps its arm locked as baked until this unlocks it
    template <class N>
    bool DropContact(Hands::HandContact& a_c, Rig<N>& a_rig, int a_side, bool a_unbake)
    {
        if (a_c.locked) {
            if (a_unbake) Hands::Unbake(a_rig, a_side, a_c);
            else Hands::ForgetBake(a_c);
        }
        if (a_c.phase == Hands::Phase::kOff) return false;
        a_c.armed = false;
        if (a_c.phase == Hands::Phase::kReleasing) return false;
        a_c.phase = Hands::Phase::kReleasing, a_c.why = Hands::Why::kLetGo;
        return true;
    }

    // after Apply on someone (a stage's profile, the profile key, the panel): each hand's saved contact put back on whoever
    // stands at its saved position now (a_idAt(position): that one's ContactActor id, 0 = nobody) - the spot carried by her
    // bone, laid again onto her live skin within 4 units and solved again, locked (HandContact.h RestoreContact: the pass
    // does it). The arm and spread Apply just locked are the hand's pose wherever it can't be put back (its grips let
    // go - nothing to close on; so do they when the pass can't put it back on her). A hand
    // resting there already (the same profile put on again) stays as it is. A hand resting on someone the profile doesn't
    // have lets go (the profile's rule: every other lock lets go) - the locks the profile set stay. A hand whose arm the
    // mouse holds right now is left to the mouse. The hands put back (a_letGo: the hands let go)
    template <class N, class IdAt>
    int ApplyContacts(std::array<Hands::HandContact, 2>& a_contacts, Rig<N>& a_rig, const Anatomy& a_an, int a_position, const std::vector<ProfileValue>& a_slot,
        std::uint32_t a_self, IdAt&& a_idAt, int* a_letGo = nullptr)
    {
        int put = 0, gone = 0;
        for (int s = 0; s < 2; ++s) {
            auto& c = a_contacts[std::size_t(s)];
            bool  held = false, locked = false;
            for (int k = 0; k < 7; ++k) {
                const auto& st = a_rig.dof[ArmDof(s, k)];
                held = held || st.held, locked = locked || st.locked;
            }
            if (held) continue;   // the mouse has this arm
            Hands::SavedContact sc;
            std::uint32_t       partner = 0;
            if (Hands::ParseContactLines(a_slot, a_position, s, a_an, sc)) partner = std::uint32_t(a_idAt(sc.partner));
            // a hand on its owner's own body is put back too (its saved position is the owner's own: a_self)
            (void)a_self;
            if (partner == 0 || !locked || !a_rig.handleOk[SH(s, hHand)]) {
                gone += DropContact(c, a_rig, s, false);
                // a hand put back on no one: the grips Apply locked let go (they close on someone - on nothing they are a fist)
                for (int f = 0; f < 5; ++f) a_rig.dof[GD(s, f)].locked = false;
                a_rig.dof[TD(s)].locked = false;   // (and the thumb's spread)
                a_rig.dof[HS(s)].locked = false;   // (and the hand's shape)
                continue;
            }
            std::uint8_t bone = kNoBone;
            for (int b = 0; b < kBoneCount; ++b)
                if (sc.bone == a_an.boneNames[std::size_t(b)]) bone = std::uint8_t(b);
            if (c.phase == Hands::Phase::kPlaced && c.locked && c.partner == partner && c.anchor == bone && Len(c.u - sc.u) <= 1.0f) {
                for (int k = 0; k < 7; ++k) c.lockedArm[std::size_t(k)] = a_rig.dof[ArmDof(s, k)].locked;   // (as Apply left them)
                continue;
            }
            Hands::RestoreContact(c, sc, partner, a_rig, a_an, s);
            ++put;
        }
        if (a_letGo) *a_letGo = gone;
        return put;
    }
}
