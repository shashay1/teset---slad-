// Fabulous Poser: the posing assistant, and bodies that block each other.
//
// THE ASSISTANT. While the user drags a hand, forearm or upper-arm point of someone in a scene with a partner, the cursor says
// where that hand should go: its ray (the camera through the cursor) laid onto the partner's live skin (Surface.h: the outermost
// layer seen there; no hit - her skin nearest the ray within a few pixels, a magnet). That spot, the part of her it is (the
// region: the bone it moves with and the way her skin faces on her body there) and a grip for that part (around a throat, a
// thigh, an arm; flat on a belly, a back, a chest; a cup on a butt, a hip, a breast; a gentle cupped palm on a face; over the top
// of a shoulder) give the hand's wanted frame: the palm on the spot facing it, the fingers the grip's way - of its two ways the
// one nearer the hand's own (the least wrist twist). The whole body reaches for it: the arm's 7 movements, the spine's bend,
// twist and side and - a man whose kneel is open - his hips forward and up / down, solved together (projected Levenberg-
// Marquardt inside this frame's ranges; the arm cheapest, then the spine, then the hips; drawn toward the pose he had when it
// took over), his arm and torso kept out of her body (her skin's capsules). Warm started, a few iterations a frame within a
// budget. What it finds is written as HELD targets of those movements - the user's own layer, as if the user had posed them:
// drawn by the engine as any drag, eased back when let go unlocked, locked by the right button, reset by the middle one
// (Interaction.h SetAssist). The hand contact (HandContact.h) takes hold of her at the spot once the palm is there (asked:
// HandContact::assistPartner). His head turns a little toward it.
//
// The arm a real arm is. Each reach is drawn toward an anatomical template of how an arm brings its hand to that
// part of a body (TemplateFor: the elbow's place about the shoulder-wrist line, the forearm's twist, the wrist, the fingers' way,
// how far the body helps) and walled inside its comfortable ranges; the assistant's arm keeps its anatomical ranges whatever the
// joints' freedom, the body's help is capped about where it was. The cursor on the dragged one's OWN body (a hand point's drag) places
// his hand there (her own breast cupped from below - from its outer side where her partner leaves no room under it -, her hand on her
// own head, cheek, neck, belly, hip, thigh, his own chest) - his arm alone
// moves (a little lean of the spine for a thigh), kept out of his own skin. The reaching arm and hand are kept out of real skin
// (his own, hers: read once a frame round them). The cursor's spot holds: another part or another body under the cursor takes
// over only once it stays there. LOCK RULE: nothing the assistant or the block writes ever changes a movement the user locked (an
// arm with a locked movement is no arm the assistant poses: its drag is the user's own), and a hand locked on someone keeps its palm
// on its spot - a drag that would take its shoulder out of its arm's reach of the spot, sink it in her, lift it off her or slide it
// over her is held back instead (KeepHand; the contact's own look a frame on), and meanwhile it never eases back (keepOn).
//
// BODIES BLOCK EACH OTHER. Every drag of any point: the change the user asks for must not push the dragged one's body into a
// partner's - his body as capsules on his bones (their radii from his own skin's capsules), hers as her skin's own capsules,
// his hands' probes on her real skin. Only what the drag ADDS counts (the animation's own clipping is the animation's): a frame
// whose drag would add more than allowIn is cut back to the most of it that adds no more - each movement alone first (what
// runs along her surface is kept: the point slides on), then the rest of the step halved - never through her. (The same
// holds for his own body - a limb dragged into his own torso or legs stops there too.)
// No game types in here: it works on plain skeleton and mesh data only.
#pragma once

#include "HandContact.h"
#include "Interaction.h"
#include "Profiles.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SP::Assist
{
    namespace SF = SP::Surface;
    namespace HC = SP::Hands;

    // ------------------------------------------------------------------------------------------------ settings
    struct AssistSettings
    {
        bool  assistant = true;        // the MCM's "Posing assistant"
        bool  block = true;            // the MCM's "Bodies block each other"
        float magnetPx = 25.0f;        // no hit: her skin this near the cursor's ray on screen (pixels at 1080p)
        int   magnetSamples = 12;      // ... read at this many points along the ray at most a frame
        float blockBudgetMs = 0.45f;   // the block's time a frame (out of it: what was let through so far is kept)
        // the drag's travel before the assistant reads the cursor (pixels at 1080p) - a hand point's (its aim is the user's from
        // the press: a nudge, never a click or a held press), a forearm's or an upper arm's (their aim rides the point)
        float startPx = 4.0f;
        float startPxArm = 12.0f;
        bool  selfArms = false;        // a forearm's or an upper arm's drag places the hand on the owner's own body too (else a hand's alone)
        float clearance = 0.3f;        // the palm aimed this far off her skin (the contact lays it on)
        float allowIn = 0.25f;         // the most a drag may push someone into a partner (what the animation does not)
        float budgetMs = 0.5f;         // the solve's time a frame (her skin read along the cursor's ray besides)
        int   iterations = 3;          // ... and its iterations a frame, at most
        float lookShare = 0.3f;        // the head turns this share of the way toward the spot ...
        float lookMost = Deg(12.0f);   // ... at most this much
        // the solve's costs - per radian squared (the hips: per unit squared) - and how fast its targets move (rad/s; units/s)
        float costArm = 2.0f, costSpine = 30.0f, costHips = 0.4f;
        float rateArm = 6.0f, rateSpine = 1.5f, rateHips = 40.0f;
        float nearBy = 60.0f;          // a partner farther than this (x her scale) from every bone of the one dragged: nothing read
        // the cursor on the dragged one's own skin names a part of his own body (his own hand on it: self placement),
        // and each reach is drawn toward its anatomical template (TemplateFor)
        bool  self = true;
        bool  templates = true;
        bool  selfCollide = true;   // ... his reaching arm kept out of his own body (its bone lines out of his skin's capsules)
        // the assistant's own arm inside its anatomical ranges whatever the joints' freedom (the user's drags keep theirs);
        // the body's help capped about where it was when the assistant took over (its spine's bend, twist, side; his hips)
        bool  anatomical = true;
        bool  caps = true;
        float capBend = Deg(35.0f), capTwist = Deg(22.0f), capSide = Deg(18.0f), capHips = 10.0f;
        // the cursor's spot holds (hysteresis): another part of the body under it takes over after kPendFrames frames,
        // another body after switchHold (his own body too, from nothing); the held body's magnet is magnetKeep times as wide
        bool  hold = true;
        float switchHold = 0.15f;
        float magnetKeep = 1.6f;
        // the reaching arm kept out of his own real skin and the hand out of hers (each read once a frame round them);
        // keepOutParts: bit 0 the arm, bit 1 the hand
        bool  keepOut = true;
        int   keepOutParts = 3;
        // a new spot's starts spread over frames within the solve's time (one forced after kStarve frames without)
        bool  amortize = true;
        // the contact asked to take hold once the palm is this near its goal (x his scale) and faces her this much
        float takeMiss = 1.6f, takeFacing = 0.4f;
        // bodies block each other - the user's drag stops at the dragged one's own body too
        bool  selfBlock = true;
    };

    // ------------------------------------------------------------------------------------------------ regions and grips
    enum class Region : std::uint8_t
    {
        kNone,
        kThroat,
        kNeck,
        kFace,
        kCheek,
        kHead,
        kShoulder,
        kUpperArm,
        kForearm,
        kChest,
        kBreast,
        kBelly,
        kWaist,
        kSide,
        kBack,
        kHip,
        kButt,
        kThigh,
        kCalf,
        kFoot
    };
    inline const char* RegionText(Region r)
    {
        switch (r) {
        case Region::kThroat: return "throat";
        case Region::kNeck: return "neck";
        case Region::kFace: return "face";
        case Region::kCheek: return "cheek";
        case Region::kHead: return "head";
        case Region::kShoulder: return "shoulder";
        case Region::kUpperArm: return "upper arm";
        case Region::kForearm: return "forearm";
        case Region::kChest: return "chest";
        case Region::kBreast: return "breast";
        case Region::kBelly: return "belly";
        case Region::kWaist: return "waist";
        case Region::kSide: return "side";
        case Region::kBack: return "back";
        case Region::kHip: return "hip";
        case Region::kButt: return "butt";
        case Region::kThigh: return "thigh";
        case Region::kCalf: return "calf";
        case Region::kFoot: return "foot";
        default: return "body";
        }
    }
    enum class Grip : std::uint8_t
    {
        kWrap,     // around it: the palm on it, the fingers round toward its far side
        kFlat,     // flat on it
        kCup,      // a grab following its curve
        kGentle,   // a gentle cupped palm
        kOver      // over the top
    };
    inline const char* GripText(Grip g)
    {
        switch (g) {
        case Grip::kWrap: return "wrap";
        case Grip::kFlat: return "flat";
        case Grip::kCup: return "cup";
        case Grip::kGentle: return "cupped palm";
        default: return "over the top";
        }
    }
    inline Grip GripFor(Region r)
    {
        switch (r) {
        case Region::kThroat:
        case Region::kNeck:
        case Region::kUpperArm:
        case Region::kForearm:
        case Region::kThigh:
        case Region::kCalf: return Grip::kWrap;
        case Region::kBreast:
        case Region::kButt:
        case Region::kHip: return Grip::kCup;
        case Region::kFace:
        case Region::kCheek:
        case Region::kHead: return Grip::kGentle;
        case Region::kShoulder: return Grip::kOver;
        default: return Grip::kFlat;
        }
    }

    // her body's own up (pelvis to neck), right (her left side to her right) and front, at her chest or (a_low) her hips
    struct BodyAxes
    {
        V3 up{ 0, 0, 1 }, fwd{ 0, 1, 0 }, right{ 1, 0, 0 };
    };
    template <class N>
    BodyAxes AxesOf(const Rig<N>& r, bool a_low)
    {
        BodyAxes    a;
        const Snap& p = r.post;
        auto        has = [&](int b) { return r.Has(b) && r.alive[b]; };
        V3          right{}, up{};
        if (a_low && has(SB(0, sThigh)) && has(SB(1, sThigh))) right = p.t[SB(1, sThigh)] - p.t[SB(0, sThigh)];
        else if (has(SB(0, sUpperArm)) && has(SB(1, sUpperArm))) right = p.t[SB(1, sUpperArm)] - p.t[SB(0, sUpperArm)];
        if (has(kNeck) && has(kPelvis)) up = p.t[kNeck] - p.t[kPelvis];
        if (Len(right) < 1e-3f || Len(up) < 1e-3f) return a;
        a.up = Norm(up);
        a.right = Norm(right - a.up * Dot(right, a.up), a.right);
        a.fwd = Norm(Cross(a.up, a.right), a.fwd);
        return a;
    }

    // the part of her a spot is: the bone her skin there moves with (a_anchor), the tracked bone it hangs from (a_carry: a breast's
    // root) and the way her skin faces there on her body
    template <class N>
    Region RegionAt(const Rig<N>& a_her, int a_anchor, int a_carry, const V3& a_p, const V3& a_n)
    {
        if (a_anchor < 0 || a_anchor >= kBoneCount) return Region::kNone;
        if (a_carry == kPreBreastL || a_carry == kPreBreastR) return Region::kBreast;
        const int      sb = a_anchor >= kSideBase ? (a_anchor - kSideBase) % kPerSide : -1;
        const bool     low = a_anchor == kPelvis || (sb >= sThigh && sb <= sToe);
        const BodyAxes ax = AxesOf(a_her, low);
        const float    f = Dot(a_n, ax.fwd), u = Dot(a_n, ax.up), sd = std::fabs(Dot(a_n, ax.right));
        const Snap&    p = a_her.post;
        const float    sc = (std::max)(a_her.Has(kRoot) ? std::fabs(p.s[kRoot]) : 1.0f, 0.2f);
        auto           has = [&](int b) { return a_her.Has(b) && a_her.alive[b]; };
        auto           above = [&](int b) { return has(b) ? Dot(a_p - p.t[b], ax.up) : 0.0f; };   // how far up her body from a bone
        // (her head's skin runs down her neck: below her head bone it is her throat / neck; her breasts' skin the chest's bone may
        // carry: within a breast's reach of its root it is a breast; her hips' skin up her waist: above her pelvis it is her waist)
        if (a_anchor == kHead && has(kNeck) && above(kHead) < -1.5f * sc) a_anchor = kNeck;
        if (a_anchor == kSpine2)
            for (int b : { int(kPreBreastL), int(kPreBreastR) })
                if (has(b) && Len(a_p - p.t[b]) < 7.0f * sc && f > 0.0f) return Region::kBreast;
        if (a_anchor == kPelvis && has(kSpine0) && above(kPelvis) > 0.6f * Len(p.t[kSpine0] - p.t[kPelvis]) + 3.0f * sc) a_anchor = kSpine0;
        switch (a_anchor) {
        case kNeck: return u > 0.7f ? Region::kShoulder : f > 0.3f ? Region::kThroat : Region::kNeck;
        case kHead: return f > 0.55f ? Region::kFace : (sd > 0.5f && f > -0.3f && u < 0.6f) ? Region::kCheek : Region::kHead;
        // (her sides: where her skin faces more sideways than front or back)
        case kSpine2: return u > 0.6f ? Region::kShoulder : sd >= std::fabs(f) ? Region::kSide : f > 0.0f ? Region::kChest : Region::kBack;
        case kSpine0:
        case kSpine1: return sd >= std::fabs(f) ? Region::kWaist : f > 0.0f ? Region::kBelly : Region::kBack;
        case kPelvis: return sd >= std::fabs(f) ? Region::kHip : f < 0.0f ? Region::kButt : Region::kBelly;
        case kPreBreastL:
        case kPreBreastR: return Region::kBreast;
        case kRoot:
        case kCOM: return Region::kNone;
        default: break;
        }
        switch (sb) {
        case sClavicle: return Region::kShoulder;
        case sUpperArm: return Region::kUpperArm;
        case sForearm:
        case sForearmTwist1:
        case sForearmTwist2: return Region::kForearm;
        case sThigh: return Region::kThigh;
        case sCalf: return Region::kCalf;
        case sFoot:
        case sToe: return Region::kFoot;
        default: return Region::kNone;   // (her hands: never a spot)
        }
    }

    // her own breast, upright, cupped from beneath - its palm on the breast's lower curve below the cursor's spot (from
    // under the breast's root, 45 % of the way to its front and half the cursor's way out to its side, down and forward 55 deg onto her
    // skin), her skin there facing down: the palm faces up into it, the wrist under it, the fingers round its front. None (a flat chest,
    // no breast's root, nothing facing down there): the caller's own way down her skin
    template <class N>
    SF::SkinHit UnderBreast(const Rig<N>& a_her, std::span<const SF::Layer> a_layers, const SF::SkinHit& a_hit, std::uint8_t a_skip)
    {
        int   b = -1;
        float best = 1e9f;
        for (int k : { int(kPreBreastL), int(kPreBreastR) })
            if (a_her.Has(k) && a_her.alive[std::size_t(k)])
                if (const float d = Len(a_her.post.t[k] - a_hit.point); d < best) best = d, b = k;
        if (b < 0) return {};
        const BodyAxes    ax = AxesOf(a_her, false);
        const float       sc = (std::max)(a_her.Has(kRoot) ? std::fabs(a_her.post.s[kRoot]) : 1.0f, 0.2f);
        const V3          B = a_her.post.t[b];
        const SF::SkinHit fr = SF::OutermostAlong(a_layers, B, ax.fwd, 0.0f, 30.0f * sc, a_skip);
        if (!fr.ok) return {};
        const V3    C = B + (fr.point - B) * 0.45f + ax.right * (0.5f * Dot(a_hit.point - B, ax.right));
        const float a = Deg(55.0f);
        SF::SkinHit u = SF::OutermostAlong(a_layers, C, Norm(ax.fwd * std::cos(a) - ax.up * std::sin(a), ax.fwd), 0.0f, 25.0f * sc, a_skip);
        if (!u.ok || Dot(u.normal, ax.up) > -0.15f || Len(u.point - a_hit.point) > 14.0f * sc) return {};
        return u;
    }

    // the fingers' way a grip wants on a spot (a unit tangent there): of the grip's two ways, the one nearer the hand's own (a_now)
    inline V3 FingersFor(Grip g, Region r, const SF::SkinHit& h, const BodyAxes& ax, const V3& a_now)
    {
        const V3 n = h.normal;
        auto     tang = [&](const V3& v) { return Norm(v - n * Dot(v, n)); };
        V3       axis;
        switch (g) {
        case Grip::kWrap:
            // around the limb: its bend's way where the skin is curved (t1: around a limb), else across its length
            if (h.curved && h.k1 > 1e-3f) axis = tang(h.t1);
            if (Len(axis) < 0.5f) axis = tang(Cross(n, (r == Region::kThroat || r == Region::kNeck) ? ax.up : h.t2));
            break;
        case Grip::kFlat: axis = (r == Region::kWaist || r == Region::kSide) ? tang(ax.fwd) : tang(ax.up); break;   // (a waist: round its side)
        case Grip::kCup:
        case Grip::kGentle: axis = tang(ax.up); break;
        case Grip::kOver: axis = tang(ax.fwd); break;   // over the top of a shoulder: down her front or her back
        }
        if (Len(axis) < 0.5f) axis = tang(a_now);
        if (Len(axis) < 0.5f) axis = tang(ax.right);
        if (Len(axis) < 0.5f) return { 0, 0, 1 };
        return Dot(axis, a_now) >= 0.0f ? axis : axis * -1.0f;
    }

    // ------------------------------------------------------------------------------------------------ the arm's templates
    // How a real arm brings its hand to each part of a body - a partner's or its own - in the body's own terms: where the elbow goes
    // about the shoulder-wrist line (its swivel), how far the forearm turns (palm up .. palm down), how the wrist sits, which way the
    // fingers lie on the skin, how far the elbow bends, how close the upper arm stays to the side, how much of the body helps. The
    // reach (Reach) is drawn toward its template and walled inside the template's comfortable ranges: the cursor's spot says where the
    // palm goes, the template how the arm brings it there - the solve only finds what the spot needs on top of it. Of the hand's
    // three turns on the skin the palm's two face it; the third (which way the fingers lie) is the arm's: they go on along the
    // forearm (a wrist near straight), round a limb, or up a cheek - never a wrist wrung to a way the arm doesn't come from.
    enum class Way : std::uint8_t
    {
        kArm,      // the fingers go on along the forearm's line (the wrist's own pull: nothing more)
        kAround,   // round a limb (a neck, a thigh, an arm): across its length
        kUp        // up the head (a cheek, a face): toward the temple
    };
    struct ArmTemplate
    {
        // each: the wanted value (deg), its pull (per rad) and its comfortable range (a wall past it)
        float swivel = 30.0f, swivelW = 0.8f, swLo = -40.0f, swHi = 100.0f;   // the elbow about the shoulder-wrist line: 0 down, + out, 180 up
        float pron = 5.0f, pronW = 0.6f, pronLo = -50.0f, pronHi = 50.0f;     // the forearm's twist: + pronation (palm down), - supination
        float flex = -8.0f, dev = 3.0f, wristW = 1.2f;                         // the wrist: + toward the palm, + toward the little finger
        float flexLo = -35.0f, flexHi = 35.0f, devLo = -16.0f, devHi = 18.0f;
        float rotLo = -45.0f, rotHi = 70.0f;                                   // the upper arm's twist (+ internal: the forearm in)
        float elbow = -1.0f, elbowW = 0.0f, elbowHi = 135.0f;                  // the elbow's bend (-1: none wanted) and its most
        float raiseHi = 200.0f;                                                // the arm out to the side at most (her own breast: close)
        float swing = -999.0f, swingW = 0.0f;                                  // the arm forward (deg; -999: none wanted)
        Way   way = Way::kArm;
        float wayW = 0.0f, cone = 30.0f;                                       // the fingers' way: its pull past the cone (deg)
        float drop = 0.0f;       // the palm this far (x scale) down her body from the spot, on her skin: a cup from below
        float spine = 1.0f;      // the whole body's help: its cost x this
        float lean = 0.0f;       // her own head leans into the hand this much at most (deg): a hand on her own cheek, her head
        bool  self = false;
        // steeper walls: the forearm's and the wrist's walls steeper than the rest (per rad past them: a twisted
        // forearm, a wrist wrung, lose to the spot's own pull no more); the arm out to the side wanted (deg; -999: none) and the
        // elbow in front of the shoulder's frontal plane (units x his scale) - her own breast; his own body's lean (a hand on his own
        // thigh: the spine bends / leans sideways this much at most, deg)
        float pronWall = 19.0f, flexWall = 23.0f, devWall = 33.0f;
        float elbowWall = 8.0f, raiseWall = 8.0f;   // (the elbow's and the arm's out to the side: hard for her own breast)
        float raise = -999.0f, raiseW = 0.0f;
        float fwdLo = -999.0f, fwdHi = 999.0f, fwdW = 0.0f;
        float bendHi = 0.0f, sideHi = 0.0f;
        // the elbow no higher than a height the caller sets (Reach::elbowTop - her near shoulder's top: a throat held from behind
        // her, the forearm along her collarbone), a wall per unit past it; and drawn toward a place the caller sets (Reach::elbowAt - by
        // her near shoulder, out and a little in front of it), per unit
        float elbowTopW = 0.0f, elbowAtW = 0.0f;
    };
    inline constexpr float kWWallRest = 8.0f;   // the template's other walls (per rad past them)
    // her throat held from behind with her neck upright (a_behind 2) - disabled: from behind her, always the plain way (1)
    inline constexpr bool kBehindHold = false;
    // a_self: the owner's own body; a_cross: a part on the other side of it than the hand (her right hand on her left breast);
    // a_behind: a partner's throat or neck from behind her (his shoulder behind hers) - 1; 2: her neck upright and his shoulder
    // by hers or above it (kneeling or standing behind her): the throat held, the forearm along her collarbone
    inline ArmTemplate TemplateFor(Region r, bool a_self, bool a_cross, bool a_female, int a_behind = 0)
    {
        ArmTemplate t;
        t.self = a_self;
        if (!a_self) {
            switch (r) {
            case Region::kThroat:
            case Region::kNeck:
                if (a_behind == 2) {
                    // (from behind her, upright: his arm by her near shoulder, the elbow no higher than its top (Reach::elbowTop), the
                    // forearm across her collarbone, the palm on the front of her throat and the fingers on round its far side - the
                    // forearm's own line, the wrist near straight)
                    t.way = Way::kArm, t.wayW = 0.0f, t.pron = 0.0f, t.pronLo = -50.0f, t.pronHi = 50.0f;
                    t.swivel = 70.0f, t.swLo = 15.0f, t.swHi = 120.0f, t.elbow = 100.0f, t.elbowW = 0.8f;
                    t.flex = 0.0f, t.dev = 5.0f, t.elbowTopW = 3.0f, t.elbowAtW = 1.0f, t.swivelW = 0.3f;
                } else if (a_behind == 1) {
                    // (from behind her otherwise - her neck along the floor, his shoulder low: the elbow out, the wrist near straight)
                    t.way = Way::kArm, t.wayW = 0.0f, t.pron = 0.0f, t.pronLo = -50.0f, t.pronHi = 50.0f;
                    t.swivel = 40.0f, t.swLo = -20.0f, t.swHi = 110.0f, t.elbow = 100.0f, t.elbowW = 0.6f;
                    t.flex = 0.0f, t.dev = 5.0f;
                } else t.way = Way::kAround, t.wayW = 3.0f, t.cone = 25.0f, t.pron = 0.0f, t.swivel = 25.0f;
                break;
            case Region::kUpperArm:
            case Region::kForearm:
            case Region::kThigh:
            case Region::kCalf: t.way = Way::kAround, t.wayW = 2.0f, t.cone = 35.0f; break;
            case Region::kFace:
            case Region::kCheek: t.way = Way::kUp, t.wayW = 1.5f, t.cone = 35.0f, t.pron = 0.0f; break;
            default: break;
            }
            return t;
        }
        t.spine = 0.0f, t.swivelW = 1.5f, t.pronW = 1.2f;
        switch (r) {
        case Region::kBreast:
        case Region::kChest:
            if (a_female && r == Region::kBreast && !a_cross) {
                // a hand cupping her own breast: her elbow bent and her forearm brought in toward her torso,
                // her upper arm close to her side, her elbow a little forward and out, her forearm supinated (palm up), her wrist under
                // her breast - the elbow ~105 (walled at 120), the arm out ~12 (walled at 28), the forearm -55 (walled at -70), the
                // elbow 2 .. 8 in front of her shoulder
                t.elbow = 105.0f, t.elbowW = 1.5f, t.elbowHi = 120.0f, t.elbowWall = 25.0f;
                t.raise = 12.0f, t.raiseW = 1.2f, t.raiseHi = 28.0f, t.raiseWall = 25.0f, t.rotHi = 95.0f;
                t.pron = -55.0f, t.pronLo = -70.0f, t.pronHi = 5.0f;
                t.swivel = 40.0f, t.swLo = 10.0f, t.swHi = 95.0f;
                t.flex = -5.0f, t.dev = 0.0f;
                t.fwdLo = 2.0f, t.fwdHi = 8.0f, t.fwdW = 1.0f;
                t.drop = 3.0f;
            } else if (a_female && r == Region::kBreast) {
                // her other breast: the forearm across under the near one, the elbow down in front of her
                t.elbow = 115.0f, t.elbowW = 1.5f, t.elbowHi = 135.0f;
                t.raiseHi = 20.0f, t.rotHi = 95.0f;
                t.pron = -15.0f, t.pronLo = -80.0f, t.pronHi = 25.0f;
                t.swivel = 15.0f, t.swLo = -20.0f, t.swHi = 95.0f;
                t.flex = -5.0f, t.dev = 0.0f;
                t.swing = 18.0f, t.swingW = 4.0f;
                t.fwdLo = 1.0f, t.fwdW = 1.0f;
            } else {   // (his own chest: flat on it, the forearm across)
                t.elbow = 105.0f, t.elbowW = 1.0f, t.elbowHi = 130.0f, t.rotHi = 95.0f, t.raiseHi = 40.0f;
                t.pron = 15.0f, t.pronLo = -30.0f, t.pronHi = 60.0f, t.swivel = 25.0f, t.swLo = -15.0f;
            }
            break;
        case Region::kHead:   // the top / the back of her head: the arm up, the elbow out, the forearm over her head, palm down
            t.elbow = 110.0f, t.elbowW = 1.0f, t.elbowHi = 140.0f;
            t.swivel = 95.0f, t.swLo = 40.0f, t.swHi = 175.0f, t.pron = 20.0f, t.pronLo = -40.0f, t.pronHi = 75.0f, t.rotLo = -70.0f, t.rotHi = 80.0f;
            t.lean = 4.0f;
            break;
        case Region::kFace:
        case Region::kCheek:   // the elbow down in front of her, the forearm up, palm on her cheek, the fingers up toward her temple
            t.elbow = 125.0f, t.elbowW = 1.0f, t.elbowHi = 140.0f;
            t.swivel = 15.0f, t.swLo = -35.0f, t.swHi = 75.0f, t.pron = 0.0f, t.pronLo = -45.0f, t.pronHi = 45.0f, t.rotHi = 90.0f;
            t.way = Way::kUp, t.wayW = 1.2f, t.cone = 40.0f;
            t.lean = 6.0f;
            break;
        case Region::kThroat:
        case Region::kNeck:
            t.elbow = 120.0f, t.elbowW = 0.8f, t.elbowHi = 140.0f;
            t.swivel = 25.0f, t.swLo = -30.0f, t.swHi = 90.0f, t.pron = 10.0f, t.pronLo = -40.0f, t.pronHi = 55.0f, t.rotHi = 90.0f;
            t.lean = 3.0f;
            break;
        case Region::kShoulder:   // her other shoulder: the forearm across her chest, the elbow down and in front
            t.elbow = 125.0f, t.elbowW = 0.8f, t.elbowHi = 140.0f;
            t.swivel = 0.0f, t.swLo = -60.0f, t.swHi = 60.0f, t.pron = 25.0f, t.pronLo = -30.0f, t.pronHi = 70.0f, t.rotHi = 100.0f;
            t.flex = 0.0f;
            t.elbowTopW = 2.0f;   // (the elbow no higher than her chest - Frame's elbowTop: the forearm across it, below her collarbones)
            break;
        case Region::kBelly:
        case Region::kWaist:
        case Region::kSide:   // the elbow by her side, the forearm across her belly, palm on it
            t.elbow = 90.0f, t.elbowW = 0.8f;
            t.swivel = 20.0f, t.swLo = -25.0f, t.swHi = 80.0f, t.pron = 30.0f, t.pronLo = -20.0f, t.pronHi = 70.0f, t.rotHi = 95.0f;
            break;
        case Region::kHip:   // a hand on her hip: the elbow out to the side, palm on it, the fingers forward and down
            t.swivel = 80.0f, t.swLo = 25.0f, t.swHi = 130.0f, t.pron = 35.0f, t.pronLo = -15.0f, t.pronHi = 80.0f, t.rotLo = -70.0f;
            // ... bent there (~95 deg), the arm out from her side (~35) - a hand on the hip, not an arm hanging down her thigh
            t.elbow = 95.0f, t.elbowW = 1.0f, t.raise = 35.0f, t.raiseW = 0.8f;
            break;
        case Region::kButt:   // reaching back: the elbow out and back
            t.swivel = 60.0f, t.swLo = 0.0f, t.swHi = 130.0f, t.pron = 40.0f, t.pronLo = -20.0f, t.pronHi = 85.0f, t.rotLo = -80.0f;
            break;
        case Region::kThigh:
        case Region::kCalf:   // resting on her thigh: the forearm along it, palm on it - her spine bends a little toward it
            t.swivel = 20.0f, t.swLo = -30.0f, t.swHi = 90.0f, t.pron = 45.0f, t.pronLo = -10.0f, t.pronHi = 85.0f;
            t.bendHi = 20.0f, t.sideHi = 10.0f, t.spine = 1.0f;
            break;
        default: break;
        }
        // a hand on her own body never turns its palm by wringing the forearm past its comfortable middle (the partner's reach
        // keeps the same band: VarsOf's anatomical ranges) - the shoulder and the elbow bring it round instead
        t.pronHi = (std::min)(t.pronHi, 60.0f);
        return t;
    }

    namespace detail
    {
        // the arm's shape on a pose, in the terms of the templates (radians) - each as Anatomy.h measures it (the
        // movements' own measures), and the elbow's swivel and the upper arm's twist from the joints' places in the body's axes on
        // that very pose; each of those two with how far it means anything (0 .. 1: an arm too straight to tell); the elbow in front
        // of the shoulder (units / his scale)
        struct ArmShape
        {
            float elbow = 0.0f, pron = 0.0f, flex = 0.0f, dev = 0.0f, raise = 0.0f, swing = 0.0f;
            float rot = 0.0f, rotK = 0.0f, swivel = 0.0f, swivelK = 0.0f;
            float elbowFwd = 0.0f;
            bool  overhead = false;
        };
        template <class N>
        ArmShape ShapeOf(const Rig<N>& r, const Anatomy& an, int side, const Snap& s)
        {
            ArmShape  a;
            const int ua = SB(side, sUpperArm), fa = SB(side, sForearm), hd = SB(side, sHand);
            a.elbow = MeasureAngle(s, an.dofs[SD(side, dElbowFlex)].limit, nullptr);
            if (a.elbow < -0.5f * kPi) a.elbow += 2.0f * kPi;   // (bent past 180 - through the upper arm - not straightened backward)
            a.pron = MeasureAngle(s, an.dofs[SD(side, dForearmPron)].limit, nullptr);
            a.flex = MeasureAngle(s, an.dofs[SD(side, dWristFlex)].limit, nullptr);
            a.dev = MeasureAngle(s, an.dofs[SD(side, dWristDev)].limit, nullptr);
            {
                float fl = 0.0f, ab = 0.0f, c = 1.0f;
                BallAngles(an.balls[std::size_t(side * 2)], s, fl, ab, c);
                a.raise = ab, a.swing = fl;
            }
            BodyAxes ax;
            if (r.Has(SB(0, sUpperArm)) && r.Has(SB(1, sUpperArm)) && r.Has(kNeck) && r.Has(kPelvis)) {
                const V3 right = s.t[SB(1, sUpperArm)] - s.t[SB(0, sUpperArm)], up = s.t[kNeck] - s.t[kPelvis];
                if (Len(right) > 1e-3f && Len(up) > 1e-3f) {
                    ax.up = Norm(up);
                    ax.right = Norm(right - ax.up * Dot(right, ax.up), ax.right);
                    ax.fwd = Norm(Cross(ax.up, ax.right), ax.fwd);
                }
            }
            const V3 sh = s.t[ua], el = s.t[fa], wr = s.t[hd];
            const V3 out = side == 0 ? ax.right * -1.0f : ax.right, med = out * -1.0f;
            const V3 u = Norm(el - sh, ax.up * -1.0f), f = Norm(wr - el, u);
            a.overhead = Dot(wr - sh, ax.up) > 8.0f * (std::max)(std::fabs(s.s[ua]), 0.2f);
            a.elbowFwd = Dot(el - sh, ax.fwd) / (std::max)(std::fabs(s.s[ua]), 0.2f);
            {   // the upper arm's twist: the bent forearm's way about the upper arm, against the forward a hanging arm carries there
                const V3    down = ax.up * -1.0f, k = Cross(down, u);
                const float sn = Len(k), cs = Dot(down, u);
                auto        carry = [&](const V3& v) {
                    if (sn < 1e-5f) return cs > 0.0f ? v : ax.right * (2.0f * Dot(ax.right, v)) - v;
                    const V3    kk = k * (1.0f / sn);
                    const float ang = std::atan2(sn, cs);
                    return v * std::cos(ang) + Cross(kk, v) * std::sin(ang) + kk * (Dot(kk, v) * (1.0f - std::cos(ang)));
                };
                const V3    ref = carry(ax.fwd), mref = carry(med);
                const V3    fp = f - u * Dot(f, u);
                const float bent = std::acos(std::clamp(Dot(u, f), -1.0f, 1.0f));
                a.rotK = Smoothstep(Deg(18.0f), Deg(32.0f), bent) * Smoothstep(0.2f, 0.4f, Len(fp));
                if (Len(fp) > 1e-4f) a.rot = std::atan2(Dot(fp, mref), Dot(fp, ref));
            }
            {   // the elbow about the shoulder-wrist line
                const V3 ln = Norm(wr - sh, u);
                const V3 e = (el - sh) - ln * Dot(el - sh, ln);
                V3       dn = ax.up * -1.0f - ln * Dot(ax.up * -1.0f, ln);
                if (Len(dn) < 0.2f) dn = ax.fwd * -1.0f - ln * Dot(ax.fwd * -1.0f, ln);
                dn = Norm(dn);
                V3 o = out - ln * Dot(out, ln);
                o = Norm(o - dn * Dot(o, dn), Cross(ln, dn));
                const float sc = (std::max)(std::fabs(s.s[ua]), 0.2f);
                a.swivelK = Smoothstep(0.4f * sc, 1.2f * sc, Len(e));
                if (Len(e) > 1e-5f) a.swivel = std::atan2(Dot(e, o), Dot(e, dn));
            }
            return a;
        }
        // how far v is past [lo, hi] (0 inside)
        inline float Wall(float v, float lo, float hi) { return v < lo ? v - lo : v > hi ? v - hi : 0.0f; }
        inline float Wrap(float a) { return std::remainder(a, 2.0f * kPi); }

        // a skin's signed distance at a point (+ outside; a_max: none that near) and its outward way there - from the
        // nearest point over the layers (MeshDistance's): what a plane of that skin at the point is (the keep-out's, read once a frame)
        inline float SkinNear(std::span<const SF::Layer> a_layers, std::uint8_t a_skip, const V3& a_x, float a_max, V3& a_n)
        {
            float best = a_max;
            a_n = { 0, 0, 0 };
            for (const auto& l : a_layers) {
                if (!l.mesh || !l.posed || !SF::IsLayer(l.mesh->role)) continue;
                std::uint32_t t = 0xFFFFFFFFu;
                float         b[3]{};
                const float   d = HC::MeshDistance(*l.mesh, *l.posed, a_x, a_max, a_skip, &t, b);
                if (!(d < best) || t >= l.mesh->tris.size()) continue;
                const auto& c = l.mesh->tris[t];
                const auto& P = l.posed->p;
                if (std::size_t(c[0]) >= P.size() || std::size_t(c[1]) >= P.size() || std::size_t(c[2]) >= P.size()) continue;
                const V3 q = P[c[0]] * b[0] + P[c[1]] * b[1] + P[c[2]] * b[2];
                V3       n = a_x - q;
                if (Len(n) > 1e-4f) n = n * ((d >= 0.0f ? 1.0f : -1.0f) / Len(n));
                else n = Norm(Cross(P[c[1]] - P[c[0]], P[c[2]] - P[c[0]]), { 0, 0, 1 });
                if (!Finite(n)) continue;
                best = d, a_n = n;
            }
            return best;
        }
    }

    // ------------------------------------------------------------------------------------------------ the cursor's ray
    // the way from the camera through a pixel (x right, y down), by the projector alone: from a seed point's way, Newton steps
    // on where the projector puts it (any camera the projector models). False when it can't be found to within 1.5 pixels
    inline bool RayThrough(const Projector& a_p, const V2& a_px, const V3& a_seed, V3& a_dir)
    {
        if (!a_p.project) return false;
        V3          d = Norm(a_seed - a_p.camPos);
        const float D = (std::max)(Len(a_seed - a_p.camPos), 10.0f);
        if (Len(d) < 0.5f) return false;
        float err = 1e9f;
        for (int it = 0; it < 10; ++it) {
            V2    s;
            float z = 0.0f;
            if (!a_p.project(a_p.camPos + d * D, s, z)) return false;
            const V2 e = a_px - s;
            err = Len(e);
            if (err < 0.05f) break;
            const V3    u = Norm(Cross(d, { 0, 0, 1 }), { 1, 0, 0 });
            const V3    v = Cross(u, d);
            const float h = 1e-3f;
            V2          su, sv;
            float       zu = 0.0f, zv = 0.0f;
            if (!a_p.project(a_p.camPos + Norm(d + u * h) * D, su, zu) || !a_p.project(a_p.camPos + Norm(d + v * h) * D, sv, zv)) return false;
            const V2    ju = (su - s) * (1.0f / h), jv = (sv - s) * (1.0f / h);
            const float det = ju.x * jv.y - ju.y * jv.x;
            if (!(std::fabs(det) > 1e-6f)) return false;
            float a = (e.x * jv.y - e.y * jv.x) / det, b = (ju.x * e.y - ju.y * e.x) / det;
            const float step = std::sqrt(a * a + b * b);
            if (step > 0.5f) a *= 0.5f / step, b *= 0.5f / step;   // (never more than ~30 degrees a step)
            d = Norm(d + u * a + v * b, d);
        }
        V2    s;
        float z = 0.0f;
        if (!a_p.project(a_p.camPos + d * D, s, z) || Len(a_px - s) > 1.5f) return false;
        a_dir = d;
        return true;
    }

    // ------------------------------------------------------------------------------------------------ capsules
    struct Cap
    {
        V3    a, b;
        float r = 0.0f;
    };
    // the closest distance between two segments (Ericson, Real-Time Collision Detection 5.1.9)
    inline float SegSeg(const V3& p1, const V3& q1, const V3& p2, const V3& q2)
    {
        const V3    d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
        const float a = Dot(d1, d1), e = Dot(d2, d2), f = Dot(d2, r);
        float       s = 0.0f, t = 0.0f;
        if (a <= 1e-9f && e <= 1e-9f) return Len(p1 - p2);
        if (a <= 1e-9f) {
            t = std::clamp(f / e, 0.0f, 1.0f);
        } else {
            const float c = Dot(d1, r);
            if (e <= 1e-9f) {
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else {
                const float b = Dot(d1, d2), den = a * e - b * b;
                s = den > 1e-9f ? std::clamp((b * f - c * e) / den, 0.0f, 1.0f) : 0.0f;
                t = (b * s + f) / e;
                if (t < 0.0f) t = 0.0f, s = std::clamp(-c / a, 0.0f, 1.0f);
                else if (t > 1.0f) t = 1.0f, s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
        return Len((p1 + d1 * s) - (p2 + d2 * t));
    }

    // her skin's capsules this frame (the scan's, carried by this frame's skinning matrices: her prepare must have run this frame) -
    // her body and head, not her genitals
    // a_skip - bones of these categories left out too (his own body: his arms and hands); a_bones - each capsule's bone
    // (the tracked bone its skin bone is carried by; kNoBone: none)
    inline void SkinCapsules(std::span<const SF::Layer> a_layers, std::vector<Cap>& a_out, std::uint8_t a_skip = 0, std::vector<std::uint8_t>* a_bones = nullptr)
    {
        for (const auto& l : a_layers) {
            if (!l.mesh || !l.posed || (l.mesh->role != SF::Role::kSkin && l.mesh->role != SF::Role::kHead)) continue;
            const auto& m = *l.mesh;
            const auto& ps = *l.posed;
            if (ps.bonesFrame == 0 || ps.bonesFrame != ps.frame || ps.K.size() != m.bones.size() || m.capsule.size() != m.bones.size() || ps.scale.size() != m.bones.size()) continue;
            for (std::size_t i = 0; i < m.bones.size(); ++i) {
                const auto& c = m.capsule[i];
                if (!c.ok || (m.bones[i].category & (SF::kCatGenital | a_skip))) continue;
                const Cap k{ ps.K[i] * c.a, ps.K[i] * c.b, c.r * ps.scale[i] };
                if (Finite(k.a) && Finite(k.b) && std::isfinite(k.r) && k.r > 0.0f && k.r < 40.0f) {
                    a_out.push_back(k);
                    if (a_bones) a_bones->push_back(m.bones[i].carry < kBoneCount ? std::uint8_t(m.bones[i].carry) : kNoBone);
                }
            }
        }
    }

    // his body as capsules on his bones: the torso, the neck, the head, each arm and leg
    enum Seg : std::uint8_t
    {
        gLowTorso,
        gHighTorso,
        gChest,
        gNeck,
        gHead,
        gSideBase,   // + side * gPerSide
    };
    enum SideSeg : std::uint8_t
    {
        gUpperArm,
        gForearm,
        gHand,
        gThigh,
        gCalf,
        gFoot,
        gPerSide
    };
    inline constexpr int kSegs = gSideBase + 2 * gPerSide;
    struct SegDef
    {
        std::uint8_t a = kNoBone, b = kNoBone;
        float        r = 3.0f;   // his radius when his own skin has none (units, his scale 1)
        float        end = 1.0f; // the share of a -> b it runs (a head: a ball at a, lifted)
    };
    inline SegDef SegOf(int g)
    {
        switch (g) {
        case gLowTorso: return { kPelvis, kSpine1, 8.0f };
        case gHighTorso: return { kSpine1, kSpine2, 8.5f };
        case gChest: return { kSpine2, kNeck, 7.5f, 0.8f };
        case gNeck: return { kNeck, kHead, 3.2f, 0.6f };
        case gHead: return { kHead, kHead, 5.5f };
        default: break;
        }
        const int s = (g - gSideBase) / gPerSide, k = (g - gSideBase) % gPerSide;
        switch (k) {
        case gUpperArm: return { SB(s, sUpperArm), SB(s, sForearm), 3.0f };
        case gForearm: return { SB(s, sForearm), SB(s, sHand), 2.4f };
        case gHand: return { SB(s, sHand), Finger(s, 2, 1), 1.7f };
        case gThigh: return { SB(s, sThigh), SB(s, sCalf), 5.0f };
        case gCalf: return { SB(s, sCalf), SB(s, sFoot), 3.3f };
        default: return { SB(s, sFoot), SB(s, sToe), 2.2f };
        }
    }
    inline int SegSide(int g) { return g >= gSideBase ? (g - gSideBase) / gPerSide : -1; }
    inline int SegKind(int g) { return g >= gSideBase ? (g - gSideBase) % gPerSide : -1; }

    // his radii from his own skin's capsules (the bone's own, its scan's median radius; its twist bones' for a forearm): 0 where
    // his skin has none (SegOf's then)
    inline void SkinRadii(std::span<const SF::Layer> a_layers, std::array<float, kSegs>& a_out)
    {
        a_out.fill(0.0f);
        for (const auto& l : a_layers) {
            if (!l.mesh || (l.mesh->role != SF::Role::kSkin && l.mesh->role != SF::Role::kHead)) continue;
            const auto& m = *l.mesh;
            if (m.capsule.size() != m.bones.size()) continue;
            for (std::size_t i = 0; i < m.bones.size(); ++i) {
                const auto& c = m.capsule[i];
                const auto& b = m.bones[i];
                if (!c.ok || !b.carrySelf || b.carry >= kBoneCount) continue;
                const float r = c.r * std::fabs(b.skinToBone.s);
                if (!(r > 0.3f && r < 25.0f)) continue;
                int carry = b.carry;
                if (carry >= kSideBase) {
                    const int sb = (carry - kSideBase) % kPerSide, s = (carry - kSideBase) / kPerSide;
                    if (sb == sForearmTwist1 || sb == sForearmTwist2) carry = SB(s, sForearm);
                }
                for (int g = 0; g < kSegs; ++g)
                    if (SegOf(g).a == carry) a_out[std::size_t(g)] = (std::max)(a_out[std::size_t(g)], r);
            }
        }
    }

    // ------------------------------------------------------------------------------------------------ scene
    // one actor of the scene as the pass sees it
    template <class N>
    struct Body
    {
        Rig<N>*                             rig = nullptr;
        std::uint32_t                       id = 0;
        std::array<HC::HandContact, 2>*     contacts = nullptr;   // its hands' contacts (the assistant asks them to take hold)
        std::array<const HC::HandShape*, 2> shape{};              // its hands (null / not ok: none)
        std::span<const SF::Layer>          layers;               // its skin (Surface.h), as ContactActor's
        const void*                         ctx = nullptr;
        bool (*prepare)(const void* a_ctx, std::span<const SF::Sphere> a_reach) = nullptr;
    };

    // the mouse's drag this frame (Interaction.h)
    struct DragInfo
    {
        bool                   on = false;
        std::uint32_t          actor = 0;
        std::uint8_t           handle = 0;
        V2                     aim;            // the cursor as the user moves it (pixels)
        float                  travel = 0.0f;  // pixels the mouse moved since the grab (x 1080 / screen height: the caller's)
        std::bitset<kDofCount> dofs;           // the movements the drag itself holds
    };

    struct Event
    {
        std::uint32_t owner = 0, partner = 0;
        std::uint8_t  side = 0;
        Region        region = Region::kNone;
        Grip          grip = Grip::kFlat;
        float         leanDeg = 0.0f, turnDeg = 0.0f, bendDeg = 0.0f, hipsForward = 0.0f, hipsUp = 0.0f, miss = 0.0f;
        int           frames = 0;
        bool          female = true;   // the owner's (his own body: "her own breast", "his own chest")
    };
    // "assistant: <owner>'s right hand to <partner>'s throat (wrap) - leaned 9 deg forward, turned 5, hips 3 forward, reached 0.12 off"
    // (his own body - "assistant: <owner>'s right hand to her own breast (cup) - the arm alone, reached 0.12 off")
    inline std::string EventLine(const Event& e, std::string_view a_owner, std::string_view a_partner)
    {
        std::string body;
        char        buf[96];
        auto        add = [&](const char* s) { body += body.empty() ? s : (std::string(", ") + s); };
        if (std::fabs(e.leanDeg) >= 1.0f) std::snprintf(buf, sizeof buf, "leaned %.0f deg %s", double(std::fabs(e.leanDeg)), e.leanDeg > 0.0f ? "forward" : "back"), add(buf);
        if (std::fabs(e.turnDeg) >= 1.0f) std::snprintf(buf, sizeof buf, "turned %.0f", double(e.turnDeg)), add(buf);
        if (std::fabs(e.bendDeg) >= 1.0f) std::snprintf(buf, sizeof buf, "bent %.0f sideways", double(e.bendDeg)), add(buf);
        if (std::fabs(e.hipsForward) >= 0.5f) std::snprintf(buf, sizeof buf, "hips %.0f %s", double(std::fabs(e.hipsForward)), e.hipsForward > 0.0f ? "forward" : "back"), add(buf);
        if (std::fabs(e.hipsUp) >= 0.5f) std::snprintf(buf, sizeof buf, "hips %.0f %s", double(std::fabs(e.hipsUp)), e.hipsUp > 0.0f ? "up" : "down"), add(buf);
        if (body.empty()) body = "the arm alone";
        std::snprintf(buf, sizeof buf, ", reached %.2f off", double(e.miss));
        body += buf;
        char head[256];
        if (e.partner == e.owner)
            std::snprintf(head, sizeof head, "assistant: %.*s's %s hand to %s own %s (%s) - ", int(a_owner.size()), a_owner.data(), e.side == 0 ? "left" : "right",
                e.female ? "her" : "his", RegionText(e.region), GripText(e.grip));
        else
            std::snprintf(head, sizeof head, "assistant: %.*s's %s hand to %.*s's %s (%s) - ", int(a_owner.size()), a_owner.data(), e.side == 0 ? "left" : "right",
                int(a_partner.size()), a_partner.data(), RegionText(e.region), GripText(e.grip));
        return head + body;
    }
    // the HUD's: "right hand to her throat" ("right hand to her own breast")
    inline std::string HudLine(const Event& e, bool a_her)
    {
        if (e.partner == e.owner) return std::string(e.side == 0 ? "left" : "right") + " hand to " + (e.female ? "her own " : "his own ") + RegionText(e.region);
        return std::string(e.side == 0 ? "left" : "right") + " hand to " + (a_her ? "her " : "his ") + RegionText(e.region);
    }

    // the solve's movements: the arm's 7, the spine's 3, the hips' 2 (a kneel open)
    inline constexpr int kMaxVars = 12;
    inline constexpr int kSeedIterations = 10;   // the template's own start, a new spot's (Frame) ...
    inline constexpr int kSettleIterations = 4;  // ... and each start's steps on the whole cost before they are compared
    inline constexpr float kShapeRate = 3.0f;     // the reaching hand relaxes into its shape this fast (a second: 0 -> 1 in 0.33 s)
    inline constexpr int kPendFrames = 4;         // frames another part of the body stays under the cursor before it takes over
    inline constexpr int kStarve = 6;             // frames a new spot's starts may wait for the time a frame leaves them
    inline constexpr int kMaxKeeps = 4;           // locked hands a reach keeps on their spots (KeepHand)
    inline constexpr float kRoomIn = 0.5f;        // her own breast cupped there only if the hand laid there is no deeper in her partner's skin than this
    // LOCK RULE as the contact sees it - a locked hand kKeepSink deeper in her skin than it rested as the drag began (or than
    // kKeepDeep, a hand resting on her), lifted kKeepLift off it, or its palm kKeepSlip further off its spot, is in trouble (the drag is
    // held back to the values it last rested well with: within kKeepWell of how it rested); trouble that stays with the drag held back is
    // not the drag's: after kKeepGiveUp (s) it is how the hand rests from then on
    inline constexpr float kKeepDeep = 0.2f, kKeepGiveUp = 0.5f;
    inline constexpr float kKeepSink = 0.1f, kKeepLift = 0.4f, kKeepSlip = 0.2f, kKeepWell = 0.05f;
    inline constexpr float kKeepSlide = 0.75f;   // ... or its spot slipped this much further over her skin (units)
    // LOCK RULE on the very contact (Block's a_hold, HC::KeepMiss) - a drag may leave a locked hand's palm off its spot
    // (as the contact's next solve lays it) as far as the values let through so far did and kHoldSlack more, kHoldMiss at least
    inline constexpr float kHoldMiss = 0.15f, kHoldSlack = 0.02f;
    struct Vars
    {
        int                                   n = 0;
        std::array<std::uint8_t, kMaxVars>    dof{};
        std::array<float, kMaxVars>           cost{}, rate{}, step{};
        int                                   nArm = 0;   // the first nArm are the arm's
        int                                   nArm0 = 0;  // ... of which the arm's own 7 (the spine's: nArm0 .. nArm)
        // each one's range for the solve: this frame's, the arm's anatomical one inside it (AssistSettings::anatomical)
        std::array<float, kMaxVars>           lo{}, hi{};
    };

    // LOCK RULE - a hand LOCKED on someone (its palm kept on its spot by the contact: HandContact.h, it rides her) stays
    // there through any other drag: what moves its shoulder away from its spot (his own spine, his hips, the assistant's lean for his
    // other hand) or its spot away from its shoulder (her body dragged, his own body under his own hand) is held back once the shoulder
    // would be out of its arm's reach of the spot (most) or too near to lay it there (least) - as far as it was at least. Where the
    // dragged one carries the spot, his body folding over the hand (her bending over his hand on her waist: the contact would have to
    // ease it off its spot) and the skin under it turning past kTurnMost (her twisted under his hand: its fingers would dig into her)
    // are held back too - the hand (its palm, its fingertips) riding the spot's bone, the dragged one's skin capsules near it riding
    // theirs: no deeper in them than it lay as the drag began (and kFoldAllow)
    inline constexpr int kKeepPts = 14;   // a locked hand's points the fold reads (KeepBodyOf: its palm, fingertips, back, wrist, forearm)
    struct KeepCap
    {
        V3                   a, b;   // in its bone's space
        float                r = 0.0f;
        int                  bone = 0;
        std::array<float, kKeepPts> d0{};   // each hand point's depth in it as the drag began (what counts is what the drag adds)
    };
    inline constexpr float kFoldAllow = 0.3f;
    inline constexpr float kLimbBulge = 1.0f;   // (KeepBodyOf: a limb's capsule this much wider - its skin's bulge)
    inline constexpr float kTurnMost = Deg(30.0f);
    struct KeepHand
    {
        bool          ownerMoves = false;   // the hand is the dragged one's (its shoulder moves with him)
        std::uint32_t owner = 0;            // whose hand
        int           side = 0;             // its side
        int           anchor = -1;          // the spot's bone when the dragged one carries the spot (else -1: it stays where it is in the world)
        V3            local;                // ... the spot in that bone's space (on the pose the caller says)
        V3            world;                // the spot now (world)
        V3            shoulder;             // its shoulder now (another's: it stays there)
        float         most = 0.0f, least = 0.0f;
        float         start = 0.0f;         // the shoulder's distance from the spot as the frame starts
        std::array<V3, kKeepPts> hand{};    // the hand in the spot's bone's space (its back, its wrist and forearm too)
        int                  nHand = 0;
        std::vector<KeepCap> caps;          // the dragged one's capsules near it
        float                fold0 = 0.0f;  // the hand's added depth in them now
        V3                   nLocal, n0{ 0, 0, 1 };   // the skin's outward way at the spot in its bone's space, and as the drag began (world)
        // ... and in the spaces of the bones of his torso near the spot (its skin there moves with all of them: a waist with his pelvis and
        // his spine), the farthest any of them turns it counting
        std::array<int, 4> turnBone{ -1, -1, -1, -1 };
        std::array<V3, 4>  turnLocal{};
        // how deep in her skin it rested and how far its palm was off its spot as the contact last saw it (the drag's first
        // frame's: what the drag adds counts - Frame's LOCK RULE)
        float              deep0 = 0.0f, miss0 = 0.0f;
        float              slip0 = 0.0f;   // ... and how far its spot had slipped over her skin from where it was put (HandContact::slip)
        // its spot (point, outward way, fingers' way - HandContact::u, n, f in the spot's bone's space) as the drag began:
        // the contact's next palm is measured from there (a spot slipping under a palm its arm can't keep on it hides nothing); and how
        // far off it the palm may be laid (Frame's hold: as off as it was there, kHoldSlack more, kHoldMiss at least - -1: not read yet)
        V3                 u0, nu0{ 0, 0, 1 }, f0{ 0, 1, 0 };
        int                spotBone = -1;   // (... that bone: HandContact::anchor)
        float              holdAllow = -1.0f;
    };

    // the keep-out's plane of skin at one sample of the reaching arm or hand (Reach::Planes): where it was read, the skin's
    // distance and outward way there; how far off it the sample must stay, how far in the pose had it as the assistant took over
    struct OutPlane
    {
        V3    at, n{ 0, 0, 1 };
        float d = 9.0f, need = 0.0f, allow = 0.0f;
        bool  on = false;
    };
    inline constexpr int kOutArm = 5, kOutHand = 6;   // (the samples: the arm's, the hand's)
    inline constexpr int kOutOther = 6;               // (... a hand on his own body's, against a partner's skin: Reach::planeO)

    struct BlockState
    {
        bool          have = false;
        std::uint32_t actor = 0;
        Values        good{};   // the dragged one's values last let through
        float         keep = 0.0f, keepWant = 0.0f;   // this frame's: the locked hands past their reach as let through, as asked (the log's)
        float         fold = 0.0f;                    // ... the first one's fold over it as asked, its capsules
        int           foldCaps = 0;
    };

    // what the pass keeps from frame to frame (the caller's: one drag at a time)
    struct State
    {
        bool                   active = false;   // a spot held this drag
        std::uint32_t          owner = 0, partner = 0;
        int                    side = -1;
        Region                 region = Region::kNone;
        Grip                   grip = Grip::kFlat;
        V3                     spot, normal{ 0, 0, 1 }, fingers{ 0, 0, 1 };
        bool                   haveRef = false;
        std::uint32_t          refActor = 0;
        Values                 ref{};            // his values when it took over this drag (the solve is drawn toward them)
        std::array<float, kMaxVars> x{};         // the solve's values (warm start)
        bool                   haveX = false;
        std::array<std::uint8_t, kMaxVars> xDof{};   // ... the movement each is
        int                    xN = 0;
        int                    frames = 0;       // since this spot was taken
        bool                   told = false;
        // how long the spot has been held (s), and the (partner, part of her) told this drag - once each
        float                  heldFor = 0.0f;
        std::array<std::uint64_t, 16> toldKeys{};
        int                    nTold = 0;
        float                  miss = 0.0f, cost = 0.0f;
        std::uint32_t          dragActor = 0;
        std::uint8_t           dragHandle = 0xFF;
        V3                     armedAt;          // where the contact was last asked to take hold (a new ask re-arms it)
        float                  armMiss = 1e9f;   // ... the reach's miss then (much nearer since: asked again)
        HC::MeshSpot           mesh;             // the spot on her mesh (it rides her while the cursor stays still) ...
        V2                     aimAt;            // ... the cursor where it was taken ...
        V3                     meshPoint;        // ... and where it was last (her skin read round it)
        BlockState             block;
        // this frame (the log's)
        double                 ms = 0.0;
        double                 prepMs = 0.0, seedFrameMs = 0.0;   // ... of it the skin's preparation, the starts'
        int                    iterations = 0, cuts = 0, evals = 0;
        bool                   seeded = false;   // the template's own start taken (a new spot's)
        std::array<float, 3>   seedCost{};       // ... the three starts' costs (as it is, the template's, the plain reach's)
        // the cursor's hold (AssistSettings::hold) - another part of the body under it, frames so far; another body under
        // it, how long so far
        Region                 pendRegion = Region::kNone;
        int                    pendFrames = 0;
        std::uint32_t          pendBody = 0;
        float                  pendTime = 0.0f;
        std::uint32_t          stopBody = 0;   // ... the body under the cursor as it last moved (a still cursor may still switch to it)
        // a new spot's starts (AssistSettings::amortize): the next one to try (0 the template's, 1 the plain reach's, 2
        // done), frames the time allowed none, what one takes (ms, smoothed), where the spot was when they began
        int                    seedNext = 2;
        int                    seedStarve = 0;
        float                  seedMs = 0.0f;
        V3                     seedAt{ 1e9f, 1e9f, 1e9f };
        Region                 seedRegion = Region::kNone;
        // her own breast's cup from below - the spot under it while the cursor stays still (on her mesh)
        bool                   haveUnder = false;
        HC::MeshSpot           underOf;
        V3                     underAt;
        bool                   underSide = false;   // ... no room under it (her partner's skin there): its outer side, cupped from there
        // her throat held from behind her (TemplateFor's a_behind 2) given up on this spot - its palm never came to face her throat
        // (the plain way from behind instead, 1); the way the starts were taken for
        bool                   behindOff = false;
        int                    seedBehind = 0;
        // the arm's and hand's samples' depth in skin as it took over this spot (only what the reach adds counts)
        bool                   haveKeepRef = false;
        std::array<float, kOutArm + kOutHand + kOutOther> keepRef{};
        // this frame's: the keep-out's planes read, the locked hands kept; the room under her own breast to her partner
        int                    planes = 0, keeps = 0;
        float                  room = 99.0f;
        // LOCK RULE as the contact saw it - the dragged one's values every locked hand last rested well with, those this
        // frame leaves him with (the next pass sees them), whose; a locked hand in trouble now, how long
        Values                 keepGood{}, keepLast{};
        bool                   keepHave = false, keepHaveLast = false, keepTrouble = false;
        bool                   keepAtGood = false;   // ... the drag's values the last frame left him with were the good ones
        bool                   keepFreeze = false;   // ... the assistant's whole-body help held at the good ones for the rest of the drag
        V3                     animSig;              // ... the scene's animation pose as the last frame had it (playing on: Frame's)
        bool                   haveAnimSig = false;
        std::uint32_t          keepActor = 0;
        float                  keepStuck = 0.0f;
        // ... the locked hands as the drag began (the skin's turn under them and its fold over them count from there)
        std::vector<KeepHand>  keepBase;
        bool                   keepBaseHave = false;
    };

    struct Result
    {
        bool                   engaged = false;   // the assistant holds the dragged hand this frame
        int                    side = -1;
        std::bitset<kDofCount> held;              // the movements it holds
        // where the spot it holds is on screen (the aim's marker: the cursor drawn there, on the skin)
        bool                   marker = false;
        V2                     markerPx;
    };

    namespace detail
    {
        inline bool ArmHandle(int h, int& a_side)
        {
            for (int s = 0; s < 2; ++s)
                if (h == SH(s, hHand) || h == SH(s, hForearm) || h == SH(s, hUpperArm)) return a_side = s, true;
            return false;
        }

        // a small dense solve (Gaussian elimination, partial pivoting): A x = b, n <= kMaxVars
        inline bool SolveDense(std::array<std::array<float, kMaxVars + 1>, kMaxVars>& M, int n, float* x)
        {
            for (int c = 0; c < n; ++c) {
                int   p = c;
                float best = std::fabs(M[std::size_t(c)][std::size_t(c)]);
                for (int r = c + 1; r < n; ++r)
                    if (std::fabs(M[std::size_t(r)][std::size_t(c)]) > best) best = std::fabs(M[std::size_t(r)][std::size_t(c)]), p = r;
                if (!(best > 1e-12f)) return false;
                if (p != c) std::swap(M[std::size_t(p)], M[std::size_t(c)]);
                for (int r = c + 1; r < n; ++r) {
                    const float f = M[std::size_t(r)][std::size_t(c)] / M[std::size_t(c)][std::size_t(c)];
                    for (int k = c; k <= n; ++k) M[std::size_t(r)][std::size_t(k)] -= f * M[std::size_t(c)][std::size_t(k)];
                }
            }
            for (int r = n - 1; r >= 0; --r) {
                float s = M[std::size_t(r)][std::size_t(n)];
                for (int k = r + 1; k < n; ++k) s -= M[std::size_t(r)][std::size_t(k)] * x[k];
                x[r] = s / M[std::size_t(r)][std::size_t(r)];
                if (!std::isfinite(x[r])) return false;
            }
            return true;
        }

        // his segment g on a pose (its two ends; false: its bones aren't there)
        template <class N>
        bool SegEnds(const Rig<N>& a_rig, const Snap& a_s, int g, const std::array<float, kSegs>& a_radii, V3& a, V3& b, float& r)
        {
            const SegDef d = SegOf(g);
            if (!a_rig.Has(d.a) || !a_rig.alive[d.a] || !a_rig.Has(d.b) || !a_rig.alive[d.b]) return false;
            const float sc = (std::max)(std::fabs(a_s.s[d.a]), 0.2f);
            r = (a_radii[std::size_t(g)] > 0.0f ? a_radii[std::size_t(g)] : d.r) * sc;
            a = a_s.t[d.a];
            if (g == gHead) {   // a ball a little above the head bone, along the neck's way
                const V3 up = a_rig.Has(kNeck) ? Norm(a_s.t[kHead] - a_s.t[kNeck], { 0, 0, 1 }) : V3{ 0, 0, 1 };
                a = a + up * (3.0f * sc);
                b = a;
                return true;
            }
            b = a + (a_s.t[d.b] - a) * d.end;
            return true;
        }
        // how far a capsule of his goes into her capsules (0: not at all)
        inline float CapDepth(const V3& a, const V3& b, float r, std::span<const Cap> a_her)
        {
            float d = 0.0f;
            for (const auto& c : a_her) {
                const float pen = r + c.r - SegSeg(a, b, c.a, c.b);
                if (pen > d) d = pen;
            }
            return d;
        }
    }

    // ------------------------------------------------------------------------------------------------ locked hands
    // (KeepCap, KeepHand: with the solve's state above)
    // the locked hands a drag of a_me's (its a_dragSide's hand, -1: no hand) must keep on their spots: his own resting on anyone (but the
    // dragged one: the user poses it again) and anyone's resting on him. The caller's a_dragSide is a hand point's alone - a drag of
    // a locked hand's forearm or upper arm keeps its palm on its spot too (its arm swings round it)
    template <class N>
    void KeepsOf(std::span<Body<N>> a_scene, const Body<N>& a_me, int a_dragSide, std::vector<KeepHand>& a_out)
    {
        a_out.clear();
        for (auto& b : a_scene) {
            if (!b.rig || !b.contacts || b.rig->undrawn) continue;
            for (int s = 0; s < 2; ++s) {
                const auto& c = (*b.contacts)[std::size_t(s)];
                if (c.phase != HC::Phase::kPlaced || !c.locked || c.eased || c.anchor >= kBoneCount) continue;
                const bool mine = b.id == a_me.id;
                if (mine && s == a_dragSide) continue;
                if (!mine && c.partner != a_me.id) continue;
                const Body<N>* q = nullptr;
                for (auto& x : a_scene)
                    if (x.id == c.partner && x.rig) q = &x;
                if (!q || !q->rig->Has(c.anchor) || !q->rig->alive[c.anchor]) continue;
                const Rig<N>& o = *b.rig;
                if (!o.Has(SB(s, sUpperArm)) || !o.Has(SB(s, sForearm)) || !o.Has(SB(s, sHand))) continue;
                KeepHand k;
                k.ownerMoves = mine, k.owner = b.id, k.side = s;
                k.deep0 = std::isfinite(c.deepest) ? c.deepest : 0.0f, k.miss0 = std::isfinite(c.palmMiss) ? c.palmMiss : 0.0f;
                k.slip0 = std::isfinite(Len(c.slip)) ? Len(c.slip) : 0.0f;
                k.u0 = c.u, k.nu0 = c.n, k.f0 = c.f, k.spotBone = int(c.anchor);
                k.world = HC::FrameOf(q->rig->post, c.anchor).At(c.u);
                k.n0 = Norm(HC::FrameOf(q->rig->post, c.anchor).Dir(c.n), { 0, 0, 1 });
                k.anchor = c.partner == a_me.id ? c.anchor : -1;
                if (k.anchor >= 0) {
                    const Rig<N>& me = *a_me.rig;
                    k.local = HC::FrameOf(me.post, k.anchor).Local(k.world), k.nLocal = HC::FrameOf(me.post, k.anchor).LocalDir(k.n0);
                    const float sc = (std::max)(me.Has(kRoot) ? std::fabs(me.post.s[kRoot]) : 1.0f, 0.2f);
                    int         n = 0;
                    // (her neck and her head only for a spot on them - her head turning carries no skin of her breast or her waist)
                    const bool upper = k.anchor == kNeck || k.anchor == kHead;
                    for (int b : { int(kPelvis), int(kSpine0), int(kSpine1), int(kSpine2), int(kNeck), int(kHead) })
                        if (n < 4 && b != k.anchor && (upper || (b != kNeck && b != kHead)) && me.Has(b) && me.alive[std::size_t(b)] && Len(me.post.t[b] - k.world) < 22.0f * sc)
                            k.turnBone[std::size_t(n)] = b, k.turnLocal[std::size_t(n)] = HC::FrameOf(me.post, b).LocalDir(k.n0), ++n;
                }
                k.shoulder = o.post.t[SB(s, sUpperArm)];
                const float L1 = Len(o.post.t[SB(s, sForearm)] - o.post.t[SB(s, sUpperArm)]), L2 = Len(o.post.t[SB(s, sHand)] - o.post.t[SB(s, sForearm)]);
                const HC::HandShape* hs = b.shape[std::size_t(s)] && b.shape[std::size_t(s)]->ok ? b.shape[std::size_t(s)] : c.haveAuthored && c.authored.ok ? &c.authored : nullptr;
                const float L3 = hs ? Len(HC::FrameOf(o.post, SB(s, sHand)).At(hs->palmPoint) - o.post.t[SB(s, sHand)]) : 0.4f * L2;
                k.most = 0.97f * (L1 + L2 + L3), k.least = 0.4f * (L1 + L2);
                k.start = Len(k.world - k.shoulder);
                if (Finite(k.world) && Finite(k.shoulder) && std::isfinite(k.most)) a_out.push_back(k);
            }
        }
    }
    // how far past its reach a locked hand's shoulder is from its spot on a pose of the dragged one (a_shift: his hips' shift, where the
    // pose leaves it out - Reach) - 0: within it, or no further past it than it was (a_from: the distance it may keep)
    // the hand's depth in the dragged one's capsules near it, on a pose of his (KeepHand::caps)
    inline float KeepFold(const KeepHand& k, const Snap& a_s, const V3& a_shift)
    {
        if (k.anchor < 0 || k.caps.empty() || k.nHand <= 0) return 0.0f;
        const HC::Frame A = HC::FrameOf(a_s, k.anchor);
        V3              p[kKeepPts];
        for (int i = 0; i < k.nHand; ++i) p[i] = A.At(k.hand[std::size_t(i)]) + a_shift;
        float d = 0.0f;
        for (const auto& c : k.caps) {
            const HC::Frame B = HC::FrameOf(a_s, c.bone);
            const V3        ca = B.At(c.a) + a_shift, cb = B.At(c.b) + a_shift;
            for (int i = 0; i < k.nHand; ++i) d = (std::max)(d, (c.r - SegSeg(p[i], p[i], ca, cb)) - (std::max)(c.d0[std::size_t(i)], 0.0f));
        }
        return std::isfinite(d) ? d : 0.0f;
    }
    inline float KeepOver(const KeepHand& k, const Snap& a_s, const V3& a_shift, float a_from)
    {
        const V3    S = k.ownerMoves ? a_s.t[SB(k.side, sUpperArm)] + a_shift : k.shoulder;
        const V3    P = k.anchor >= 0 ? HC::FrameOf(a_s, k.anchor).At(k.local) + a_shift : k.world;
        const float d = Len(P - S);
        if (!std::isfinite(d)) return 0.0f;
        const float fold = (std::max)(0.0f, KeepFold(k, a_s, a_shift) - (k.fold0 + kFoldAllow));
        float       turn = 0.0f;
        if (k.anchor >= 0) {
            float most = std::acos(std::clamp(Dot(Norm(HC::FrameOf(a_s, k.anchor).Dir(k.nLocal), k.n0), k.n0), -1.0f, 1.0f));
            for (int i = 0; i < 4; ++i)
                if (k.turnBone[std::size_t(i)] >= 0)
                    most = (std::max)(most, std::acos(std::clamp(Dot(Norm(HC::FrameOf(a_s, k.turnBone[std::size_t(i)]).Dir(k.turnLocal[std::size_t(i)]), k.n0), k.n0), -1.0f, 1.0f)));
            turn = (std::max)(0.0f, most - kTurnMost) * 4.0f;   // (a radian past it: as 4 units past the reach)
        }
        return (std::max)(0.0f, d - (std::max)(k.most, a_from)) + (std::max)(0.0f, (std::min)(k.least, a_from) - d) + fold + turn;
    }
    // ... the hand and the capsules (after the dragged one's skin was prepared this frame: its capsules posed), on his pose now (post)
    template <class N>
    void KeepBodyOf(std::span<Body<N>> a_scene, const Body<N>& a_me, std::vector<KeepHand>& a_keeps)
    {
        bool any = false;
        for (const auto& k : a_keeps) any = any || k.anchor >= 0;
        if (!any) return;
        std::vector<Cap>          all;
        std::vector<std::uint8_t> bones;
        SkinCapsules(a_me.layers, all, 0, &bones);   // (her arms too - her arm coming down over his hand - but a hand's own arm: below)
        const Rig<N>& me = *a_me.rig;
        for (auto& k : a_keeps) {
            if (k.anchor < 0) continue;
            const Body<N>* o = nullptr;
            for (auto& b : a_scene)
                if (b.id == k.owner && b.rig) o = &b;
            if (!o) continue;
            const int            s = k.side;
            const HC::HandShape* hs = o->shape[std::size_t(s)] && o->shape[std::size_t(s)]->ok ? o->shape[std::size_t(s)] : nullptr;
            if (!hs && o->contacts && (*o->contacts)[std::size_t(s)].haveAuthored && (*o->contacts)[std::size_t(s)].authored.ok) hs = &(*o->contacts)[std::size_t(s)].authored;
            if (!hs) continue;
            const Snap&     P = o->rig->post;
            const HC::Frame F = HC::FrameOf(P, SB(s, sHand)), A = HC::FrameOf(me.post, k.anchor);
            V3              w[kKeepPts];
            int             n = 0;
            if (hs->nPalm > 0)
                for (int i : { 0, hs->nPalm / 2, hs->nPalm - 1 }) w[n++] = F.At(hs->palm[std::size_t(i)]);
            for (int f = 0; f < 5 && n < 8; ++f) {
                V3        pads[4];
                const int np = HC::FingerPadsWorld(P, s, f, *hs, pads);
                if (np > 0) w[n++] = pads[np - 1];
            }
            // (its back too - a limb swept against the hand meets its back or its side first)
            if (hs->nBack > 0)
                for (int i : { 0, hs->nBack / 2, hs->nBack - 1 }) w[n++] = F.At(hs->back[std::size_t(i)]);
            // (its wrist and its forearm a third of the way up - a thigh raised under her own cupping hand meets them first)
            if (o->rig->Has(SB(s, sForearm))) w[n++] = P.t[SB(s, sHand)], w[n++] = P.t[SB(s, sHand)] + (P.t[SB(s, sForearm)] - P.t[SB(s, sHand)]) * 0.33f;
            k.nHand = n;
            for (int i = 0; i < n; ++i) k.hand[std::size_t(i)] = A.Local(w[i]);
            for (std::size_t i = 0; i < all.size(); ++i) {
                const int b = bones[i];
                if (b >= kBoneCount || !me.Has(b) || !me.alive[std::size_t(b)]) continue;
                if (k.owner == a_me.id && me.Has(SB(s, sUpperArm)) && me.sub[SB(s, sUpperArm)][std::size_t(b)]) continue;   // (his own hand's arm)
                float gap = 1e9f;
                for (int j = 0; j < n; ++j) gap = (std::min)(gap, SegSeg(w[j], w[j], all[i].a, all[i].b) - all[i].r);
                // (an arm of his however far - it sweeps: his other arm across his own chest under his locked hand there, hers down
                // over his hand on her. And a leg of his - a thigh raised into her own hand on her breast)
                bool limb = false;
                for (int q = 0; q < 2; ++q)
                    limb = limb || (me.Has(SB(q, sUpperArm)) && me.sub[SB(q, sUpperArm)][std::size_t(b)]) || (me.Has(SB(q, sThigh)) && me.sub[SB(q, sThigh)][std::size_t(b)]);
                if (!(gap < 6.0f) && !limb) continue;
                const HC::Frame B = HC::FrameOf(me.post, b);
                // (a limb's skin bulges past its capsule's middle radius - a thigh, a calf, an arm: met kLimbBulge sooner)
                const float     r = all[i].r + (limb ? kLimbBulge * (std::max)(std::fabs(me.post.s[kRoot]), 0.2f) : 0.0f);
                KeepCap         kc{ B.Local(all[i].a), B.Local(all[i].b), r, b };
                for (int j = 0; j < n; ++j) kc.d0[std::size_t(j)] = r - SegSeg(w[j], w[j], all[i].a, all[i].b);
                k.caps.push_back(kc);
            }
            k.fold0 = KeepFold(k, me.post, {});
        }
    }

    // ------------------------------------------------------------------------------------------------ the whole body's reach
    template <class N>
    struct Reach
    {
        const Rig<N>&          rig;
        const Anatomy&         an;
        int                    side = 0;
        const HC::HandShape&   hs;
        V3                     goal, normal, fingers;   // the palm's point, her skin's outward normal there, the fingers' way
        Values                 base{};                  // his values (the ones not solved: as they are)
        Vars                   vars;
        std::array<float, kMaxVars> ref{};
        std::span<const Cap>   her;
        std::array<float, kSegs> radii{};
        std::array<float, kSegs> depth0{};              // each of his capsules' depth in her as it took over (what isn't ours)
        V3                     hipsFwd{ 0, 1, 0 };
        std::array<float, 2>   hips0{};                 // the hips' values his pose this frame was laid with (kHipHeight, kHipForward)
        // the base pose (ArmBase) for the spine's values last asked for
        Snap                   baseSnap{};
        std::array<float, 3>   baseSpine{ 1e9f, 1e9f, 1e9f };
        int                    evals = 0;
        // the hand's own probes kept out of her skin (its fingertips, its palm's ends - in the hand's space: the fingers ride it in the
        // solve): the skin under the spot's plane, each offset by her real skin's distance from that plane where it lies now
        static constexpr int        kHandProbes = 12;
        std::array<V3, kHandProbes> probeLocal{};
        std::array<float, kHandProbes> probeBias{};
        int                         nProbe = 0;
        V3                          spot;
        // the arm's template (null: none - the plain reach) and whether the spot is on the owner's own body (then his
        // arm alone moves, kept out of his own body: his torso, head and other arm stand still and are the body it is kept from)
        const ArmTemplate*          tm = nullptr;
        bool                        self = false;
        bool                        seeding = false;    // (the template's own start: nothing kept out of anything)
        std::span<const Cap>        other;              // (his own body: a partner's capsules his reaching arm is kept out of too, as ever)
        std::array<float, kSegs>    depth0Other{};
        float                       refScale = 1.0f;    // (the pull toward his pose as the assistant took over: x this)
        // the keep-out (AssistSettings::keepOut) - samples on the reaching arm's bones (the upper arm at 50 / 75 %, the
        // forearm at 40 / 60 / 80 %) against his own skin, and on the hand (its palm's middle and ends, its index and little fingertips)
        // against the skin it reaches for: each a plane of that skin read where the sample lies at the solve's start (Planes), the
        // arm's radius (the hand's: a hair) kept off it - but for what the pose had in it as the assistant took over (allow)
        using SkinPlane = OutPlane;
        static constexpr int        kArmSamples = kOutArm, kHandSamples = kOutHand;
        std::array<SkinPlane, kArmSamples + kHandSamples> plane{};
        std::array<V3, kHandSamples> handLocal{};
        int                          nHand = 0;
        std::span<const SF::Layer>   ownLayers, herLayers;   // (empty: no keep-out of that skin)
        std::uint8_t                 ownSkip = 0, herSkip = 0;
        int                          planeReads = 0;
        // a hand on his own body kept out of a partner's real skin as well - its back, its fingertips (the palm faces his own
        // skin): her own breast cupped while she is pressed to him
        static constexpr int                kOtherSamples = kOutOther;
        std::array<SkinPlane, kOtherSamples> planeO{};
        std::array<V3, kOtherSamples>        otherLocal{};
        int                                  nOther = 0;
        std::span<const SF::Layer>           otherLayers;
        std::uint8_t                         otherSkip = 0;
        // LOCK RULE - the locked hands this reach keeps on their spots (his own other hand, hers on him)
        std::array<KeepHand, kMaxKeeps> keep{};
        int                             nKeep = 0;
        float                           elbowTop = 1e9f;   // the elbow's highest (world up; ArmTemplate::elbowTopW)
        V3                              elbowAt;           // ... where it is drawn (ArmTemplate::elbowAtW)
        bool                            haveElbowAt = false;
        static constexpr int   kTmplRes = 20;
        static constexpr int   kRes = 9 + kMaxVars + 9 + kHandProbes + kTmplRes + kArmSamples + kHandSamples + kOutOther + kMaxKeeps;
        static constexpr float kWPos = 3.0f, kWNormal = 6.0f, kWFingers = 3.0f, kWCollide = 12.0f, kWCollideArm = 12.0f;
        static constexpr float kWKeepOut = 14.0f, kWKeep = 30.0f;   // the keep-out's (per unit in), a locked hand's (per unit past)
        static constexpr float kSpotFree = 6.0f;   // ... skin this near the spot (x his scale) left to the contact
        static constexpr float kPartnerSlack = 0.5f;   // ... a reach to her: this much in before it pushes
        // how far past its start (and the 0.1 every capsule may) a step may take his torso, head and other arm into
        // her (kBodyIn) and his reaching arm (kArmIn) - bounds, not "never deeper": her coarse capsules touch him in most scenes
        static constexpr float kBodyIn = 0.2f, kArmIn = 0.6f;

        // whether the k-th of the solve's movements is one of the reaching arm's 7
        bool IsArm(int k) const
        {
            const int d = vars.dof[std::size_t(k)];
            for (int j = 0; j < 7; ++j)
                if (d == ArmDof(side, j)) return true;
            return false;
        }
        V3 Shift(const float* x) const
        {
            V3 sh{};
            for (int k = vars.nArm; k < vars.n; ++k) {
                if (vars.dof[std::size_t(k)] == kHipHeight) sh += V3{ 0, 0, 1 } * (x[k] - hips0[0]);
                else if (vars.dof[std::size_t(k)] == kHipForward) sh += hipsFwd * (x[k] - hips0[1]);
            }
            return sh;
        }
        // the hand on a pose: the palm point, its normal, its fingers' way; his arm's and torso's ends
        void Pose(const float* x, Snap& a_out, V3& a_shift)
        {
            Values v = base;
            for (int k = 0; k < vars.n; ++k) v.v[vars.dof[std::size_t(k)]] = x[k];
            const std::array<float, 3> sp{ v.v[kSpineBend], v.v[kSpineTwist], v.v[kSpineSide] };
            if (sp != baseSpine) {
                ArmBase(rig, an, v, side, false, baseSnap, true);
                baseSpine = sp;
            }
            a_out = baseSnap;
            ArmFK(rig, an, v, side, kArmJointBits, baseSnap, a_out, kArmJointBits);
            a_shift = Shift(x);
            ++evals;
        }
        // the keep-out's samples on a pose (world)
        void Samples(const Snap& s, const V3& sh, std::array<V3, kArmSamples + kHandSamples>& a_q) const
        {
            const V3 ua = s.t[SB(side, sUpperArm)] + sh, fa = s.t[SB(side, sForearm)] + sh, hd = s.t[SB(side, sHand)] + sh;
            a_q[0] = ua + (fa - ua) * 0.5f, a_q[1] = ua + (fa - ua) * 0.75f;
            a_q[2] = fa + (hd - fa) * 0.4f, a_q[3] = fa + (hd - fa) * 0.6f, a_q[4] = fa + (hd - fa) * 0.8f;
            const HC::Frame F = HC::FrameOf(s, SB(side, sHand));
            for (int i = 0; i < kHandSamples; ++i) a_q[std::size_t(kArmSamples + i)] = i < nHand ? F.At(handLocal[std::size_t(i)]) + sh : V3{};
        }
        // the keep-out's planes read where the samples lie on the pose x (a_ref: the depths as the assistant took over -
        // what the pose had in it then is allowed)
        void Planes(const float* x, const float* a_ref)
        {
            Snap s;
            V3   sh;
            Pose(x, s, sh);
            std::array<V3, kArmSamples + kHandSamples> q{};
            Samples(s, sh, q);
            const float sc = (std::max)(std::fabs(s.s[SB(side, sUpperArm)]), 0.2f);
            const float rU = (radii[std::size_t(gSideBase + side * gPerSide + gUpperArm)] > 0.0f ? radii[std::size_t(gSideBase + side * gPerSide + gUpperArm)] : 3.0f) * sc;
            const float rF = (radii[std::size_t(gSideBase + side * gPerSide + gForearm)] > 0.0f ? radii[std::size_t(gSideBase + side * gPerSide + gForearm)] : 2.4f) * sc;
            // (the bone line kept off his skin by most of the arm's own thickness: its flesh gives a little, and the radii are the scan's
            // coarse ones)
            const float need[kArmSamples] = { rU * 0.7f, rU * 0.65f, rF * 0.7f, rF * 0.65f, rF * 0.6f };
            for (int i = 0; i < kArmSamples + kHandSamples; ++i) {
                auto&      p = plane[std::size_t(i)];
                const bool arm = i < kArmSamples;
                p.on = false;
                if (arm ? ownLayers.empty() : (i - kArmSamples >= nHand || herLayers.empty())) continue;
                V3          n{};
                const float d = detail::SkinNear(arm ? ownLayers : herLayers, arm ? ownSkip : herSkip, q[std::size_t(i)], 4.0f, n);
                ++planeReads;
                if (!(d < 4.0f) || Len(n) < 0.5f) continue;
                // (skin within kSpotFree of the spot is the hand's own business there - the contact lays the palm, the fingers, the wrist
                // on it: kept out of what lies in its way - her arm before her breast, his own thigh under his reach - not out of that)
                if (Len((q[std::size_t(i)] - n * d) - spot) < kSpotFree * sc) continue;
                p.at = q[std::size_t(i)], p.d = d, p.n = n, p.on = true;
                // (a reach to her: his arm along his own body as the animation lays it, his hand brushing her on its way - a slack before it
                // pushes, the plunge through his own raised thigh or her arm is what it is kept from; his own body: none)
                p.need = arm ? need[i] - (self ? 0.0f : kPartnerSlack) : (self ? 0.05f : -kPartnerSlack);
                p.allow = a_ref ? (std::max)(0.0f, p.need - a_ref[i]) : 0.0f;
            }
            // a hand on his own body - its back and its fingertips off a partner's real skin too (planeO)
            const HC::Frame F = HC::FrameOf(s, SB(side, sHand));
            for (int i = 0; i < kOtherSamples; ++i) {
                auto& p = planeO[std::size_t(i)];
                p.on = false;
                if (i >= nOther || otherLayers.empty()) continue;
                const V3    at = F.At(otherLocal[std::size_t(i)]) + sh;
                V3          n{};
                const float d = detail::SkinNear(otherLayers, otherSkip, at, 4.0f, n);
                ++planeReads;
                if (!(d < 4.0f) || Len(n) < 0.5f) continue;
                p.at = at, p.d = d, p.n = n, p.on = true, p.need = -0.2f;   // (pressed to him a little: his skin gives)
                p.allow = a_ref ? (std::max)(0.0f, p.need - a_ref[kArmSamples + kHandSamples + i]) : 0.0f;
            }
        }
        int Residuals(const float* x, float* r, float* a_miss = nullptr)
        {
            Snap s;
            V3   sh;
            Pose(x, s, sh);
            const HC::Frame F = HC::FrameOf(s, SB(side, sHand));
            const V3        palm = F.At(hs.palmPoint) + sh;
            const V3        pn = Norm(F.Dir(hs.palmNormal), { 0, 0, 1 });
            V3              fd = F.Dir(hs.fingerDir);
            fd = Norm(fd - normal * Dot(fd, normal), fingers);
            int      m = 0;
            float    worst = 0.0f, worstArm = 0.0f;
            const V3 e = palm - goal;
            if (a_miss) *a_miss = Len(e);
            r[m++] = e.x * kWPos, r[m++] = e.y * kWPos, r[m++] = e.z * kWPos;
            const V3 en = pn + normal;   // (the palm faces into her skin: -normal)
            r[m++] = en.x * kWNormal, r[m++] = en.y * kWNormal, r[m++] = en.z * kWNormal;
            if (!tm) {
                const V3 ef = fd - fingers;
                r[m++] = ef.x * kWFingers, r[m++] = ef.y * kWFingers, r[m++] = ef.z * kWFingers;
            } else {
                // the template's way, past its cone only (kArm: none - the wrist's pull below keeps them on the forearm)
                const float ang = std::acos(std::clamp(Dot(fd, fingers), -1.0f, 1.0f));
                const float k = tm->wayW > 0.0f && ang > Deg(tm->cone) ? tm->wayW * (ang - Deg(tm->cone)) / (std::max)(Len(fd - fingers), 1e-4f) : 0.0f;
                const V3    ef = (fd - fingers) * k;
                r[m++] = ef.x, r[m++] = ef.y, r[m++] = ef.z;
            }
            for (int k = 0; k < vars.n; ++k) r[m++] = std::sqrt(vars.cost[std::size_t(k)]) * (k < vars.nArm0 ? refScale : 1.0f) * (x[k] - ref[std::size_t(k)]);
            // the template - each measure drawn toward its wanted value and walled inside its comfortable range (the
            // forearm's twist and the wrist walled more steeply: ArmTemplate::pronWall / flexWall / devWall)
            if (tm) {
                const ArmTemplate&     t = *tm;
                const detail::ArmShape a = detail::ShapeOf(rig, an, side, s);
                r[m++] = t.pronW * (a.pron - Deg(t.pron));
                r[m++] = t.pronWall * detail::Wall(a.pron, Deg(t.pronLo), Deg(t.pronHi));
                r[m++] = t.wristW * (a.flex - Deg(t.flex));
                r[m++] = t.wristW * (a.dev - Deg(t.dev));
                r[m++] = t.flexWall * detail::Wall(a.flex, Deg(t.flexLo), Deg(t.flexHi));
                r[m++] = t.devWall * detail::Wall(a.dev, Deg(t.devLo), Deg(t.devHi));
                r[m++] = a.swivelK * t.swivelW * detail::Wrap(a.swivel - Deg(t.swivel));
                {
                    const float c = 0.5f * (Deg(t.swLo) + Deg(t.swHi)), hw = 0.5f * (Deg(t.swHi) - Deg(t.swLo));
                    r[m++] = a.swivelK * kWWallRest * detail::Wall(detail::Wrap(a.swivel - c), -hw, hw);
                }
                r[m++] = a.rotK * kWWallRest * detail::Wall(a.rot, Deg(t.rotLo), Deg(t.rotHi));
                r[m++] = t.elbow >= 0.0f ? t.elbowW * (a.elbow - Deg(t.elbow)) : 0.0f;
                r[m++] = t.elbowWall * detail::Wall(a.elbow, Deg(-10.0f), Deg(t.elbowHi));
                r[m++] = t.raiseWall * detail::Wall(a.raise, Deg(-90.0f), Deg(t.raiseHi));
                // the whole body's help: past 20 deg of spine in all (bend, twist, lean) a wall
                float spine = 0.0f;
                for (int k = vars.nArm0; k < vars.nArm; ++k) spine += std::fabs(x[k] - ref[std::size_t(k)]);
                r[m++] = kWWallRest * (std::max)(0.0f, spine - Deg(20.0f));
                r[m++] = t.swing > -900.0f ? t.swingW * detail::Wrap(a.swing - Deg(t.swing)) : 0.0f;
                // the arm out to the side wanted (her own breast: close to her side), the elbow in front of the shoulder
                r[m++] = t.raise > -900.0f ? t.raiseW * (a.raise - Deg(t.raise)) : 0.0f;
                r[m++] = t.fwdW > 0.0f ? t.fwdW * detail::Wall(a.elbowFwd, t.fwdLo, t.fwdHi) : 0.0f;
                // the elbow no higher than elbowTop (a throat held from behind her: by her shoulder, never up by her head)
                r[m++] = t.elbowTopW > 0.0f && elbowTop < 1e8f ? t.elbowTopW * (std::max)(0.0f, (s.t[SB(side, sForearm)] + sh).z - elbowTop) : 0.0f;
                {
                    const V3 ee = t.elbowAtW > 0.0f && haveElbowAt ? (s.t[SB(side, sForearm)] + sh - elbowAt) * t.elbowAtW : V3{};
                    r[m++] = ee.x, r[m++] = ee.y, r[m++] = ee.z;
                }
            }
            // his upper arm, his forearm (short of the wrist: the hand is the contact's), his torso and head: kept out of her
            // (and his hand, the stand-in of her skin's capsules a unit deep allowed: at the spot it lies on her - the contact keeps it
            // out of her real skin - but on its way it never goes through her)
            // (his other arm too: the spine carries it)
            const int o = 1 - side;
            for (int g : { int(gSideBase + side * gPerSide + gUpperArm), int(gSideBase + side * gPerSide + gForearm), int(gHighTorso), int(gChest), int(gHead),
                     int(gSideBase + side * gPerSide + gHand), int(gSideBase + o * gPerSide + gUpperArm), int(gSideBase + o * gPerSide + gForearm),
                     int(gSideBase + o * gPerSide + gHand) }) {
                V3    a, b;
                float rad = 0.0f;
                float d = 0.0f;
                // on his own body only his reaching arm moves (the rest of him is the body it is kept out of)
                if (seeding || (self && SegSide(g) != side)) {
                    r[m++] = 0.0f;
                    continue;
                }
                if (self) {
                    // (his own body - the bone lines, a cost alone - and a partner's, as a reach to her keeps out of her: the larger)
                    float dOther = 0.0f;
                    if (!other.empty() && detail::SegEnds(rig, s, g, radii, a, b, rad)) {
                        if (SegKind(g) == gForearm) b = a + (b - a) * 0.7f;
                        dOther = detail::CapDepth(a + sh, b + sh, rad, other) - depth0Other[std::size_t(g)] - (SegKind(g) == gHand ? 1.5f : 0.1f);
                    }
                    if (SegKind(g) != gHand && !her.empty() && SegOn(s, g, a, b, rad)) d = detail::CapDepth(a + sh, b + sh, rad, her) - depth0[std::size_t(g)] - 0.3f;
                    if (SegKind(g) != gHand && dOther > worstArm) worstArm = dOther;
                    d = (std::max)(d, dOther);
                    r[m++] = d > 0.0f ? d * kWCollideArm : 0.0f;
                    continue;
                }
                if (!her.empty() && SegOn(s, g, a, b, rad)) d = detail::CapDepth(a + sh, b + sh, rad, her) - depth0[std::size_t(g)] - (SegKind(g) == gHand ? 1.5f : self ? 0.3f : 0.1f);
                // his reaching arm's own capsules apart (they lie along her by the reach itself: a cost, and a
                // looser bound - the coarse capsules touch in most scenes and would hold every step back)
                const bool reaching = SegSide(g) == side && SegKind(g) != gHand;
                r[m++] = d > 0.0f ? d * (reaching ? kWCollideArm : kWCollide) : 0.0f;
                if (reaching) {
                    // (on his own body a cost alone - a bound would keep a forearm on his ribs from ever crossing under his
                    // breast to the other one)
                    if (d > worstArm && !self) worstArm = d;
                } else if (SegKind(g) != gHand && d > worst) worst = d;   // (the hand: a cost alone - her capsules only stand in for her skin there)
            }
            float worstProbe = 0.0f;
            for (int i = 0; i < nProbe; ++i) {   // (as his capsules: a step never takes one deeper than allowed - 0.2 in her skin)
                const V3    q = F.At(probeLocal[std::size_t(i)]) + sh;
                const float d = seeding ? 0.0f : 0.05f - (Dot(q - spot, normal) + probeBias[std::size_t(i)]);
                r[m++] = d > 0.0f ? d * 20.0f : 0.0f;
                if (d - 0.15f > worstProbe) worstProbe = d - 0.15f;
            }
            // the keep-out - each sample off its skin's plane by its radius (but for what the pose had in it)
            float worstOut = 0.0f;
            {
                std::array<V3, kArmSamples + kHandSamples> q{};
                bool any = false;
                for (const auto& p : plane) any = any || p.on;
                if (any && !seeding) Samples(s, sh, q);
                for (int i = 0; i < kArmSamples + kHandSamples; ++i) {
                    const auto& p = plane[std::size_t(i)];
                    float       pen = 0.0f;
                    if (p.on && !seeding) pen = p.need - (p.d + Dot(p.n, q[std::size_t(i)] - p.at)) - p.allow;
                    r[m++] = pen > 0.0f ? pen * kWKeepOut : 0.0f;
                    if (pen - 0.1f > worstOut) worstOut = pen - 0.1f;
                }
                // ... and a hand on his own body off a partner's skin (planeO)
                bool anyO = false;
                for (const auto& p : planeO) anyO = anyO || p.on;
                const HC::Frame Fo = HC::FrameOf(s, SB(side, sHand));
                for (int i = 0; i < kOtherSamples; ++i) {
                    const auto& p = planeO[std::size_t(i)];
                    float       pen = 0.0f;
                    if (anyO && p.on && !seeding) pen = p.need - (p.d + Dot(p.n, (Fo.At(otherLocal[std::size_t(i)]) + sh) - p.at)) - p.allow;
                    r[m++] = pen > 0.0f ? pen * kWKeepOut : 0.0f;
                    if (pen - 0.1f > worstOut) worstOut = pen - 0.1f;
                }
            }
            // LOCK RULE - each locked hand's shoulder within its arm's reach of its spot
            float over = 0.0f;
            for (int i = 0; i < kMaxKeeps; ++i) {
                const float k = i < nKeep ? KeepOver(keep[std::size_t(i)], s, sh, keep[std::size_t(i)].start) : 0.0f;
                r[m++] = k * kWKeep;
                over = (std::max)(over, k);
            }
            excess = worst, excessArm = worstArm, excessProbe = worstProbe, excessOut = worstOut, excessKeep = over;
            return m;
        }
        float excessProbe = 0.0f;   // (Residuals: ... its hand's probes, apart)
        float excess = 0.0f;   // (Residuals: how far past what is allowed his capsules went into her - 0: not at all)
        float excessArm = 0.0f;   // (... the reaching arm's, apart)
        float excessOut = 0.0f;    // (... the keep-out's samples)
        float excessKeep = 0.0f;   // (... a locked hand's shoulder past its reach)
        float Cost(const float* x, float* r, int& m, float* a_miss = nullptr)
        {
            m = Residuals(x, r, a_miss);
            float c = 0.0f;
            for (int i = 0; i < m; ++i) c += r[i] * r[i];
            return c;
        }
        // each capsule's depth on a pose (depth0)
        void Depths(const float* x, std::array<float, kSegs>& a_out)
        {
            a_out.fill(0.0f);
            Snap s;
            V3   sh;
            Pose(x, s, sh);
            depth0Other.fill(0.0f);
            for (int g = 0; g < kSegs; ++g) {
                V3    a, b;
                float rad = 0.0f;
                if (self && !other.empty() && SegSide(g) == side && detail::SegEnds(rig, s, g, radii, a, b, rad)) {
                    if (SegKind(g) == gForearm) b = a + (b - a) * 0.7f;
                    depth0Other[std::size_t(g)] = detail::CapDepth(a + sh, b + sh, rad, other);
                }
                if (her.empty() || !SegOn(s, g, a, b, rad)) continue;
                a_out[std::size_t(g)] = detail::CapDepth(a + sh, b + sh, rad, her);
            }
        }
        // his segment g as the reach keeps it out of her (its ends, its radius): the reaching forearm short of its wrist (it lies on her
        // by design). On his own body his reaching arm's bone lines alone (an arm resting on his own body lies inside
        // his body's coarse capsules by its own thickness - its bone must not go in), the upper arm's from 40% of the way out (its root
        // is his shoulder), the forearm's to 85%
        bool SegOn(const Snap& s, int g, V3& a, V3& b, float& rad) const
        {
            if (!detail::SegEnds(rig, s, g, radii, a, b, rad)) return false;
            if (SegSide(g) != side) return true;
            if (self) {
                if (SegKind(g) == gUpperArm) a = a + (b - a) * 0.4f;
                else if (SegKind(g) == gForearm) b = a + (b - a) * 0.85f;
                rad = 0.0f;
            } else if (SegKind(g) == gForearm) b = a + (b - a) * 0.7f;
            return true;
        }
        // the template's own arm laid by its geometry, from x (in place) - a start the solve refines: a far spot's arm
        // swung round to it, not crept toward it. The wrist where the palm reaches the goal facing it, its fingers along a_fingers; the
        // elbow on the circle of its places at the template's swivel; the shoulder's two angles onto it, the elbow's bend, the upper
        // arm's twist laying the forearm onto the wrist; the forearm's twist and the wrist as the template wants them
        void Seed(float* x, const V3& a_fingers)
        {
            if (!tm) return;
            auto idx = [&](int j) {
                const std::uint8_t d = ArmDof(side, j);
                for (int k = 0; k < vars.nArm0; ++k)
                    if (vars.dof[std::size_t(k)] == d) return k;
                return -1;
            };
            const int iSw = idx(0), iRs = idx(1), iRot = idx(2), iEl = idx(3), iPr = idx(4), iFl = idx(5), iDv = idx(6);
            if (iSw < 0 || iRs < 0 || iRot < 0 || iEl < 0) return;
            auto put = [&](int k, float v) {
                if (k < 0 || !std::isfinite(v)) return;
                x[k] = std::clamp(v, vars.lo[std::size_t(k)], vars.hi[std::size_t(k)]);
            };
            const int ua = SB(side, sUpperArm), fa = SB(side, sForearm), hd = SB(side, sHand);
            Snap      s;
            V3        sh;
            Pose(x, s, sh);
            const float L1 = Len(s.t[fa] - s.t[ua]), L2 = Len(s.t[hd] - s.t[fa]);
            if (!(L1 > 1e-3f && L2 > 1e-3f)) return;
            // the wrist: the hand's frame with its palm against the goal's normal and its fingers along a_fingers
            const V3 pn = Norm(hs.palmNormal, { 0, -1, 0 }), pf = Norm(hs.fingerDir - pn * Dot(hs.fingerDir, pn), { 0, 0, 1 });
            const V3 wn = normal * -1.0f, wf = Norm(a_fingers - wn * Dot(a_fingers, wn), Norm(Cross(wn, { 0, 0, 1 }), { 1, 0, 0 }));
            const M3 Rw = M3::FromCols(wn, wf, Cross(wn, wf)) * M3::FromCols(pn, pf, Cross(pn, pf)).T();
            const V3 S = s.t[ua] + sh;
            V3       W = goal - Rw * (hs.palmPoint * s.s[hd]);
            // the elbow: on its circle at the template's swivel (ShapeOf's: 0 down, + out)
            V3          u = W - S;
            float       d = Len(u);
            const float dLo = std::fabs(L1 - L2) + 0.05f * L1, dHi = (L1 + L2) * 0.995f;
            if (!(d > 1e-3f)) return;
            u = u * (1.0f / d);
            d = std::clamp(d, dLo, dHi);
            const float ca = std::clamp((L1 * L1 + d * d - L2 * L2) / (2.0f * L1 * d), -1.0f, 1.0f);
            const V3    C = S + u * (L1 * ca);
            const float rho = L1 * std::sqrt((std::max)(0.0f, 1.0f - ca * ca));
            BodyAxes    ax;
            {
                const V3 right = s.t[SB(1, sUpperArm)] - s.t[SB(0, sUpperArm)], up = s.t[kNeck] - s.t[kPelvis];
                if (Len(right) > 1e-3f && Len(up) > 1e-3f) {
                    ax.up = Norm(up);
                    ax.right = Norm(right - ax.up * Dot(right, ax.up), ax.right);
                    ax.fwd = Norm(Cross(ax.up, ax.right), ax.fwd);
                }
            }
            const V3 out = side == 0 ? ax.right * -1.0f : ax.right;
            V3       dn = ax.up * -1.0f - u * Dot(ax.up * -1.0f, u);
            if (Len(dn) < 0.2f) dn = ax.fwd * -1.0f - u * Dot(ax.fwd * -1.0f, u);
            dn = Norm(dn);
            V3 o = out - u * Dot(out, u);
            o = Norm(o - dn * Dot(o, dn), Cross(u, dn));
            const float phi = Deg(tm->swivel);
            V3          E = C + (dn * std::cos(phi) + o * std::sin(phi)) * rho;
            // (an elbow drawn to a place - Reach::elbowAt - starts on its circle nearest that place)
            if (haveElbowAt && tm->elbowAtW > 0.0f) {
                const V3 q = (elbowAt - C) - u * Dot(elbowAt - C, u);
                if (Len(q) > 1e-3f) E = C + Norm(q) * rho;
            }
            W = S + u * d;
            // the shoulder's two angles: the upper arm onto the elbow (in the chest's frame, as BallAngles reads them: they add)
            {
                const auto& b = an.balls[std::size_t(side * 2)];
                const V3    dl = Norm(s.R[b.frame].TMul(Norm(E - S)), b.zero);
                const float abd = std::asin(std::clamp(Dot(dl, b.e1), -1.0f, 1.0f)), flex = std::atan2(Dot(dl, b.e2), Dot(dl, b.zero));
                float       f0 = 0.0f, a0 = 0.0f, c0 = 1.0f;
                BallAngles(b, s, f0, a0, c0);
                put(iSw, x[iSw] + detail::Wrap(flex - f0));
                put(iRs, x[iRs] + (abd - a0));
            }
            // the elbow's bend
            {
                const float bend = kPi - std::acos(std::clamp((L1 * L1 + L2 * L2 - d * d) / (2.0f * L1 * L2), -1.0f, 1.0f));
                const float now = detail::ShapeOf(rig, an, side, s).elbow;
                put(iEl, x[iEl] + (bend - now));
            }
            // the upper arm's twist: the forearm onto the wrist (two secant steps on the angle about the upper arm)
            auto twistErr = [&](float a_rot) {
                float y[kMaxVars];
                for (int k = 0; k < vars.n; ++k) y[k] = x[k];
                y[iRot] = a_rot;
                Snap q;
                V3   qs;
                Pose(y, q, qs);
                const V3 ab = Norm(q.t[fa] - q.t[ua]);
                const V3 fc = q.t[hd] - q.t[fa], fw = W - (q.t[fa] + qs);
                return SignedAngle(fc - ab * Dot(fc, ab), fw - ab * Dot(fw, ab), ab);
            };
            for (int it = 0; it < 2; ++it) {
                const float r0 = x[iRot], e0 = twistErr(r0), e1 = twistErr(r0 + 0.05f);
                const float slope = (e1 - e0) / 0.05f;
                if (!(std::fabs(slope) > 0.2f)) break;
                put(iRot, r0 - e0 / slope);
            }
            // the forearm's twist and the wrist: the template's
            {
                Pose(x, s, sh);
                const detail::ArmShape a = detail::ShapeOf(rig, an, side, s);
                put(iPr, iPr >= 0 ? x[iPr] + (Deg(tm->pron) - a.pron) : 0.0f);
                put(iFl, iFl >= 0 ? x[iFl] + (Deg(tm->flex) - a.flex) : 0.0f);
                put(iDv, iDv >= 0 ? x[iDv] + (Deg(tm->dev) - a.dev) : 0.0f);
            }
        }
        // a few projected Levenberg-Marquardt iterations from x (in place), inside [lo, hi]; the cost after them
        float Solve(float* x, int a_iterations, double a_budgetMs, int& a_done, float* a_miss)
        {
            using Clock = std::chrono::steady_clock;
            const auto t0 = Clock::now();
            const int  n = vars.n;
            float      r0[kRes], r1[kRes], rk[kRes];
            int        m = 0;
            float      c0 = Cost(x, r0, m, a_miss);
            float      ex0 = (std::max)(excess, 0.0f);   // (a step is taken only if it takes him no further into her than he is)
            float      ea0 = (std::max)(excessArm, 0.0f);   // (... his reaching arm: within its own bound)
            float      ep0 = (std::max)(excessProbe, 0.0f);   // (... nor his hand)
            float      eo0 = (std::max)(excessOut, 0.0f), ek0 = (std::max)(excessKeep, 0.0f);   // (... nor the keep-out's, nor a locked hand's)
            auto       fits = [&](float ex1, float ea1, float ep1, float eo1, float ek1) {
                return ex1 <= (std::max)(ex0, kBodyIn) + 1e-4f && ea1 <= (std::max)(ea0, kArmIn) + 1e-4f && ep1 <= (std::max)(ep0, 0.1f) + 1e-4f &&
                       eo1 <= (std::max)(eo0, 0.1f) + 1e-4f && ek1 <= ek0 + 1e-4f;
            };
            float      mu = 1e-2f;
            a_done = 0;
            for (int it = 0; it < a_iterations; ++it) {
                if (it > 0 && std::chrono::duration<double, std::milli>(Clock::now() - t0).count() > a_budgetMs) break;
                float J[kRes][kMaxVars];
                for (int k = 0; k < n; ++k) {
                    float       xk[kMaxVars];
                    const float h = vars.step[std::size_t(k)];
                    for (int j = 0; j < n; ++j) xk[j] = x[j];
                    xk[k] += h;
                    int mk = 0;
                    Cost(xk, rk, mk);
                    for (int i = 0; i < m; ++i) J[i][k] = (rk[i] - r0[i]) / h;
                }
                float A[kMaxVars][kMaxVars]{}, g[kMaxVars]{};
                for (int a = 0; a < n; ++a) {
                    for (int b = a; b < n; ++b) {
                        float s = 0.0f;
                        for (int i = 0; i < m; ++i) s += J[i][a] * J[i][b];
                        A[a][b] = A[b][a] = s;
                    }
                    float s = 0.0f;
                    for (int i = 0; i < m; ++i) s += J[i][a] * r0[i];
                    g[a] = s;
                }
                bool took = false;
                // a whole-body step that takes his torso (or anything) too far in, or costs more: the arm's own
                // step (the spine and the hips held where they are) at the same damping - not nothing
                const bool body = !IsArm(n - 1);
                for (int tries = 0; tries < 8 && !took; ++tries) {
                    const bool armOnly = body && (tries & 1);
                    if (!body && (tries & 1)) continue;
                    std::array<std::array<float, kMaxVars + 1>, kMaxVars> M{};
                    for (int a = 0; a < n; ++a) {
                        const bool movable = !armOnly || IsArm(a);
                        for (int b = 0; b < n; ++b) M[std::size_t(a)][std::size_t(b)] = movable && (!armOnly || IsArm(b)) ? A[a][b] : 0.0f;
                        M[std::size_t(a)][std::size_t(a)] += movable ? mu * (A[a][a] + 1e-3f) : 1.0f;
                        M[std::size_t(a)][std::size_t(n)] = movable ? -g[a] : 0.0f;
                    }
                    float dx[kMaxVars]{};
                    if (!detail::SolveDense(M, n, dx)) {
                        if (!body || armOnly) mu *= 10.0f;
                        continue;
                    }
                    float x1[kMaxVars];
                    for (int k = 0; k < n; ++k) x1[k] = std::clamp(x[k] + dx[k], vars.lo[std::size_t(k)], vars.hi[std::size_t(k)]);   // (the solve's own range)
                    int         m1 = 0;
                    float       miss1 = 0.0f;
                    const float c1 = Cost(x1, r1, m1, &miss1);
                    const float ex1 = (std::max)(excess, 0.0f), ea1 = (std::max)(excessArm, 0.0f), ep1 = (std::max)(excessProbe, 0.0f);
                    const float eo1 = (std::max)(excessOut, 0.0f), ek1 = (std::max)(excessKeep, 0.0f);
                    if (!(c1 < c0 && fits(ex1, ea1, ep1, eo1, ek1)) && body && !armOnly) continue;   // (its arm's own step next, same damping)
                    if (c1 < c0 && fits(ex1, ea1, ep1, eo1, ek1)) {
                        ex0 = ex1, ea0 = ea1, ep0 = ep1, eo0 = eo1, ek0 = ek1;
                        for (int k = 0; k < n; ++k) x[k] = x1[k];
                        for (int i = 0; i < m1; ++i) r0[i] = r1[i];
                        const float gain = c0 - c1;
                        c0 = c1, m = m1;
                        if (a_miss) *a_miss = miss1;
                        mu = (std::max)(mu * 0.3f, 1e-5f);
                        took = true;
                        ++a_done;
                        if (gain < 1e-5f) it = a_iterations;   // (settled)
                    } else {
                        mu *= 6.0f;
                    }
                }
                if (!took) break;
            }
            return c0;
        }
    };

    // the movements the solve works on for one hand (live, with a range this frame)
    // a_body - 0 the whole body, 1 the arm's 7 alone (a hand on its own body: the spine would carry the spot with it),
    // 2 the arm and the spine's bend and side alone (a hand on his own thigh: a little lean); a_spine - the spine's cost x this (the
    // template's); a_an - the arm's anatomical ranges (AssistSettings::anatomical). LOCK RULE: a movement the user locked is never
    // the assistant's (his spine, his hips: the solve works round them; an arm with a locked movement is the user's own drag - Frame)
    template <class N>
    Vars VarsOf(const Rig<N>& a_rig, int a_side, const AssistSettings& a_as, int a_body = 0, float a_spine = 1.0f, const Anatomy* a_an = nullptr)
    {
        Vars v;
        auto add = [&](std::uint8_t d, float cost, float rate, float step, bool a_arm) {
            if (v.n >= kMaxVars || !a_rig.dofLive[d] || !(a_rig.hi[d] - a_rig.lo[d] > 1e-4f)) return;
            if (a_rig.dof[d].locked) return;   // (the arm's too - a locked arm is never the assistant's: Frame's armDrag)
            v.dof[std::size_t(v.n)] = d, v.cost[std::size_t(v.n)] = cost, v.rate[std::size_t(v.n)] = rate, v.step[std::size_t(v.n)] = step;
            float lo = a_rig.lo[d], hi = a_rig.hi[d];
            // (the elbow, the forearm's twist and the wrist within their anatomical ranges - the measured ones, not the freedom's wider
            // ones - as far as this frame's range reaches there: a pose the animation lays past it is never "corrected". The shoulder keeps
            // the freedom's: its ball's coarse range would hold a hand off her own neck or her other shoulder)
            const bool distal = d == SD(a_side, dElbowFlex) || d == SD(a_side, dForearmPron) || d == SD(a_side, dWristFlex) || d == SD(a_side, dWristDev);
            if (a_arm && distal && a_as.anatomical && a_an) {
                const auto& def = a_an->dofs[d];
                float       alo = lo, ahi = hi;
                if (def.ball >= 0 && a_rig.balls[std::size_t(def.ball)].valid) {
                    const auto& b = a_rig.balls[std::size_t(def.ball)];
                    OffsetRange(def.ballAbd ? b.abd : b.flex, 1.0f, def.coordLo, def.coordHi, def.capLo, def.capHi, alo, ahi);
                } else if (def.limited) {
                    OffsetRange(a_rig.measured[d], a_rig.reliable[d], def.limit.lo, def.limit.hi, def.capLo, def.capHi, alo, ahi);
                } else {
                    alo = def.capLo, ahi = def.capHi;
                }
                lo = (std::max)(lo, alo), hi = (std::min)(hi, ahi);
                if (!(lo <= hi)) lo = hi = std::clamp(0.0f, a_rig.lo[d], a_rig.hi[d]);
            }
            v.lo[std::size_t(v.n)] = lo, v.hi[std::size_t(v.n)] = hi;
            ++v.n;
        };
        for (int k = 0; k < 7; ++k) add(ArmDof(a_side, k), a_as.costArm, a_as.rateArm, 2e-3f, true);
        v.nArm = v.nArm0 = v.n;
        if (a_body == 1) return v;
        // (a body helps a reach by leaning toward it first - a turn, a lean sideways cost it more: AssistSettings::caps)
        add(kSpineBend, a_as.costSpine * a_spine, a_as.rateSpine, 2e-3f, false);
        if (a_body != 2) add(kSpineTwist, a_as.costSpine * (a_as.caps ? 1.6f : 1.0f), a_as.rateSpine, 2e-3f, false);
        add(kSpineSide, a_as.costSpine * (a_as.caps ? 2.0f : 1.5f), a_as.rateSpine, 2e-3f, false);
        // the spine's are no arm's: move nArm past them (Reach::Shift reads the hips alone past nArm)
        const int spineEnd = v.n;
        if (a_body == 0) {
            if (a_rig.hi[kHipForward] - a_rig.lo[kHipForward] > 0.5f) add(kHipForward, a_as.costHips, a_as.rateHips, 0.05f, false);
            if (a_rig.hi[kHipHeight] - a_rig.lo[kHipHeight] > 0.5f) add(kHipHeight, a_as.costHips * 1.5f, a_as.rateHips, 0.05f, false);
        }
        v.nArm = spineEnd;   // (Shift: the hips past the arm's and the spine's)
        return v;
    }

    // his head turned a little toward a point (its targets; held) - a_vals his values now. Never a head the user locked
    template <class N>
    void Look(Rig<N>& a_rig, const Anatomy& a_an, const V3& a_at, const AssistSettings& a_as, float a_dt, std::bitset<kDofCount>& a_held, const Values* a_ref = nullptr)
    {
        const V3 face = a_an.handles[hForehead].facing;
        if (!a_rig.Has(kHead) || Len(face) < 0.5f || !a_rig.dofLive[kHeadYaw] || !a_rig.dofLive[kHeadPitch]) return;
        if (a_rig.dof[kHeadYaw].locked || a_rig.dof[kHeadPitch].locked) return;
        Values      v = CurrentValues(a_rig);
        // measured from his head as it was when the assistant took over (a_ref) - a share of THAT turn, at most
        // lookMost in all (measured from where it is now each frame it went on turning till it faced the spot)
        if (a_ref) v.v[kHeadYaw] = a_ref->v[kHeadYaw], v.v[kHeadPitch] = a_ref->v[kHeadPitch];
        auto        fwdOf = [&](const Values& a_v) {
            Snap s = a_rig.pre;
            ComputeOps(a_rig, a_an, a_v, s, nullptr);
            return std::pair<V3, V3>{ Norm(s.R[kHead] * face, { 0, 1, 0 }), s.t[kHead] };
        };
        const auto [F, H] = fwdOf(v);
        const V3    D = Norm(a_at - H, F);
        const float ang = std::acos(std::clamp(Dot(F, D), -1.0f, 1.0f));
        if (!(ang > Deg(2.0f))) return;
        const float turn = (std::min)(ang * a_as.lookShare, a_as.lookMost);
        const V3    axis = Norm(Cross(F, D), { 0, 0, 1 });
        const V3    want = AxisAngle(axis, turn) * F;
        const std::uint8_t ds[2] = { kHeadYaw, kHeadPitch };
        V3          J[2];
        const float h = 2e-3f;
        for (int k = 0; k < 2; ++k) {
            Values w = v;
            w.v[ds[k]] += h;
            J[k] = (fwdOf(w).first - F) * (1.0f / h);
        }
        // least squares on the two: J d = want - F
        const V3    e = want - F;
        const float a = Dot(J[0], J[0]), b = Dot(J[0], J[1]), c = Dot(J[1], J[1]), p = Dot(J[0], e), q = Dot(J[1], e);
        const float det = a * c - b * b;
        if (!(std::fabs(det) > 1e-9f)) return;
        const float d0 = (p * c - q * b) / det, d1 = (a * q - b * p) / det;
        const float most = a_as.rateSpine * (std::max)(a_dt, 1e-3f) * 2.0f;
        for (int k = 0; k < 2; ++k) {
            auto&       st = a_rig.dof[ds[k]];
            const float from = st.held ? st.target : st.smooth;   // toward the capped turn, at the rate
            const float want1 = std::clamp(from + std::clamp(v.v[ds[k]] + (k == 0 ? d0 : d1) - from, -most, most), a_rig.lo[ds[k]], a_rig.hi[ds[k]]);
            if (!std::isfinite(want1)) continue;
            if (!st.held) st.target = st.smooth;
            st.held = st.touched = true;
            st.target = want1;
            a_held.set(ds[k]);
        }
    }

    // her head leaning into her own hand (a hand on her cheek, her face, her neck: tilted toward the hand's side; on top
    // of it: a little forward) - a_most of a turn from her head as it was when the assistant took over (a_ref), at the rate. Never a
    // movement the user locked
    template <class N>
    void SelfLean(Rig<N>& a_rig, Region a_region, int a_side, float a_most, const AssistSettings& a_as, float a_dt, std::bitset<kDofCount>& a_held, const Values& a_ref)
    {
        float want[2] = { 0.0f, 0.0f };   // (tilt + toward her right shoulder; nod + up)
        if (a_region == Region::kHead) want[1] = -a_most;
        else want[0] = a_side == 1 ? a_most : -a_most, want[1] = -0.3f * a_most;
        const std::uint8_t ds[2] = { kHeadRoll, kHeadPitch };
        const float        most = a_as.rateSpine * (std::max)(a_dt, 1e-3f);
        for (int k = 0; k < 2; ++k) {
            const std::uint8_t d = ds[k];
            if (!a_rig.dofLive[d] || a_rig.dof[d].locked) continue;
            auto&       s = a_rig.dof[d];
            const float from = s.held ? s.target : s.smooth;
            const float to = std::clamp(from + std::clamp(a_ref.v[d] + want[k] - from, -most, most), a_rig.lo[d], a_rig.hi[d]);
            if (!std::isfinite(to)) continue;
            if (!s.held) s.target = s.smooth;
            s.held = s.touched = true;
            s.target = to;
            a_held.set(d);
        }
    }

    // ------------------------------------------------------------------------------------------------ bodies block each other
    namespace detail
    {
        // the dragged one's pose with these values (the kneel's two from his animation's pose, as the engine lays them)
        template <class N>
        void PoseWith(const Rig<N>& a_rig, const Anatomy& a_an, const Values& a_v, bool a_hips, Snap& a_out)
        {
            if (a_hips) {
                a_out = a_rig.raw;
                ApplyKneel(a_rig, a_an, kWorldUp * a_v.v[kHipHeight] + a_rig.kneelForward * a_v.v[kHipForward], a_out, nullptr, nullptr);
            } else {
                a_out = a_rig.pre;
            }
            ComputeOps(a_rig, a_an, a_v, a_out, nullptr);
        }
        // each of his capsules' depth in her (and, a_probes, his hands' probes' depth in her real skin: two more, the deepest of
        // each hand's palm, back and fingertips)
        struct Depth
        {
            std::array<float, kSegs + 2> d{};
            float                        own = 0.0f;    // his moving limbs' depth in his own body (AssistSettings::selfBlock)
            float                        keep = 0.0f;   // the locked hands' shoulders past their reach (KeepOver)
        };
        template <class N>
        Depth DepthsOf(const Rig<N>& a_rig, const Snap& s, const std::array<float, kSegs>& a_radii, std::span<const Cap> a_her,
            std::span<const HC::Field> a_fields, const std::array<const HC::HandShape*, 2>& a_shape, const std::array<bool, 2>& a_skipHand)
        {
            Depth out;
            for (int g = 0; g < kSegs; ++g) {
                const int sd = SegSide(g);
                if (SegKind(g) == gHand && sd >= 0 && (a_skipHand[std::size_t(sd)] || (a_shape[std::size_t(sd)] && !a_fields.empty()))) continue;   // (probes instead)
                V3    a, b;
                float r = 0.0f;
                if (!SegEnds(a_rig, s, g, a_radii, a, b, r)) continue;
                out.d[std::size_t(g)] = CapDepth(a, b, r, a_her);
            }
            for (int sd = 0; sd < 2; ++sd) {
                const HC::HandShape* hs = a_shape[std::size_t(sd)];
                if (!hs || !hs->ok || a_fields.empty() || a_skipHand[std::size_t(sd)] || !a_rig.Has(SB(sd, sHand))) continue;
                const HC::Frame F = HC::FrameOf(s, SB(sd, sHand));
                float           deep = 0.0f;
                auto            take = [&](const V3& q) {
                    for (const auto& f : a_fields) {
                        const float x = f(q, 3.0f);
                        if (-x > deep) deep = -x;
                    }
                };
                for (int i = 0; i < hs->nPalm; ++i) take(F.At(hs->palm[std::size_t(i)]));
                for (int i = 0; i < hs->nBack; ++i) take(F.At(hs->back[std::size_t(i)]));
                for (int f = 0; f < 5; ++f) {
                    V3        q[4];
                    const int n = HC::FingerPadsWorld(s, sd, f, *hs, q);
                    if (n > 0) take(q[n - 1]);
                }
                out.d[std::size_t(kSegs + sd)] = deep;
            }
            return out;
        }
        inline float Added(const Depth& a_v, const Depth& a_anim)
        {
            float worst = 0.0f;
            for (std::size_t i = 0; i < a_v.d.size(); ++i) worst = (std::max)(worst, a_v.d[i] - a_anim.d[i]);
            return (std::max)(worst, a_v.own - a_anim.own);
        }
        // whether any of these movements moves a hand (its arm's, its fingers', the spine's, the kneel's)
        inline bool MovesHand(const std::bitset<kDofCount>& a_dofs, int a_side)
        {
            for (std::uint8_t d : { std::uint8_t(kSpineBend), std::uint8_t(kSpineTwist), std::uint8_t(kSpineSide), kHipHeight, kHipForward, TD(a_side) })
                if (a_dofs.test(d)) return true;
            for (int k = dShoulderRaise; k <= dFingerSpread; ++k)
                if (a_dofs.test(SD(a_side, k))) return true;
            for (int f = 0; f < 5; ++f)
                if (a_dofs.test(GD(a_side, f))) return true;
            if (a_dofs.test(HS(a_side))) return true;   // the hand's shape
            return false;
        }
        // the bones a set of movements can move on a rig - below each joint they turn (the kneel's: his hips and all they carry,
        // his legs)
        template <class N>
        std::bitset<kBoneCount> TurnedBy(const Rig<N>& a_rig, const Anatomy& a_an, const std::bitset<kDofCount>& a_dofs)
        {
            std::bitset<kBoneCount> out;
            auto                    turn = [&](int j) {
                if (j < 0 || j >= kBoneCount) return;
                for (int b = 0; b < kBoneCount; ++b)
                    if (a_rig.sub[j][b]) out.set(std::size_t(b));
            };
            for (int d = 0; d < kDofCount; ++d) {
                if (!a_dofs.test(std::size_t(d))) continue;
                const auto& def = a_an.dofs[d];
                if (def.height) {
                    for (int b = 0; b < kBoneCount; ++b)
                        if (a_rig.Has(b) && (a_rig.sub[kPelvis][b] || (b >= kSideBase && (b - kSideBase) % kPerSide >= sThigh && (b - kSideBase) % kPerSide <= sToe)))
                            out.set(std::size_t(b));
                    continue;
                }
                for (int i = 0; i < def.nparts; ++i) turn(def.parts[i].joint);
                if (def.ball >= 0) turn(a_an.balls[std::size_t(def.ball)].joint);
            }
            return out;
        }
        // his own body for the block (AssistSettings::selfBlock) - his skin's capsules but those the drag's movements carry
        // (they move with what is dragged) and his arms' and hands' (his limbs are the segments measured); each of his limbs' segments
        // the drag moves, against them: how far the deepest goes in
        struct OwnBody
        {
            std::vector<Cap> caps;
            std::array<bool, kSegs> moves{};
        };
        template <class N>
        float OwnDepth(const Rig<N>& a_rig, const Snap& s, const std::array<float, kSegs>& a_radii, const OwnBody& a_own)
        {
            float d = 0.0f;
            if (a_own.caps.empty()) return d;
            for (int g = gSideBase; g < kSegs; ++g) {
                if (!a_own.moves[std::size_t(g)]) continue;
                V3    a, b;
                float r = 0.0f;
                if (!SegEnds(a_rig, s, g, a_radii, a, b, r)) continue;
                // (a limb's root lies in his body by its own make: the upper arm from 40 % of the way out, the thigh from half way)
                if (SegKind(g) == gUpperArm) a = a + (b - a) * 0.4f;
                else if (SegKind(g) == gThigh) a = a + (b - a) * 0.5f;
                d = (std::max)(d, CapDepth(a, b, r * 0.8f, a_own.caps));
            }
            return d;
        }
    }

    // a frame of the dragged one's movements a_dofs (the drag's, the assistant's): what they add of him into her cut back to
    // allowIn at most (each movement alone first, then the step halved) - his drawn values, and the targets the drag pushes on
    // (no pushing on through her). True: cut (his post laid again with the values let through)
    // a_own - his own body (nothing: none of it); a_keeps - the locked hands his motion must keep on their spots (LOCK RULE:
    // a value that takes one's shoulder out of its arm's reach of its spot is no more let through than one that takes him into her)
    // a_hold - LOCK RULE's look ahead on the very contact (HoldFn: HC::KeepMiss): how far past what it may the palm of a locked hand
    // would go off its spot on a pose of the dragged one (a_base: the values let through so far - what each may: as off as it is there)
    // its modes - kHoldAllow: what each may, read once a drag (as off as it is there, kHoldSlack more, kHoldMiss at least);
    // kHoldBase: this frame's own, on the values let through so far; kHoldStep: how far past what it may a step would take the worst
    // of them - what the step ADDS to its palm's miss over the values let through so far, against the room its palm has (its miss as the
    // contact's last pass saw it: never more than it may) - 0 or less: the step holds them
    inline constexpr int kHoldAllow = 0, kHoldBase = 1, kHoldStep = 2;
    using HoldFn = std::function<float(const Values& a_v, const Snap& a_s, int a_mode)>;
    template <class N>
    bool Block(Rig<N>& a_rig, const Anatomy& a_an, const std::bitset<kDofCount>& a_dofs, const std::array<float, kSegs>& a_radii, std::span<const Cap> a_her,
        std::span<const HC::Field> a_fields, const std::array<const HC::HandShape*, 2>& a_shape, const std::array<bool, 2>& a_skipHand, const AssistSettings& a_as,
        std::uint32_t a_id, BlockState& a_bs, int* a_evals = nullptr, const detail::OwnBody* a_own = nullptr, std::span<const KeepHand> a_keeps = {}, const HoldFn* a_hold = nullptr,
        bool a_holdBase = true)
    {
        const bool ownOn = a_own && !a_own->caps.empty();
        if (a_dofs.none() || (a_her.empty() && a_fields.empty() && !ownOn && a_keeps.empty())) return false;
        const Values cur = CurrentValues(a_rig);
        if (!a_bs.have || a_bs.actor != a_id) a_bs.have = true, a_bs.actor = a_id, a_bs.good = cur;
        const bool hips = a_dofs.test(kHipHeight) || a_dofs.test(kHipForward);
        // the drawn kneel this frame is the one PreFrame laid (cur's hip values are eased there): the kneel's own movements are cut on
        // their targets (the next frame's kneel), the rest on their drawn values
        int  evals = 0;
        auto depth = [&](const Values& v) {
            Snap s;
            detail::PoseWith(a_rig, a_an, v, hips, s);
            ++evals;
            detail::Depth d = (a_her.empty() && a_fields.empty()) ? detail::Depth{} : detail::DepthsOf(a_rig, s, a_radii, a_her, a_fields, a_shape, a_skipHand);
            if (ownOn) d.own = detail::OwnDepth(a_rig, s, a_radii, *a_own);
            for (const auto& k : a_keeps) d.keep = (std::max)(d.keep, KeepOver(k, s, {}, k.start));
            return d;
        };
        // a time budget - out of it, no more tries: what was let through so far stands (never past her)
        const auto t0 = std::chrono::steady_clock::now();
        auto       spent = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > a_as.blockBudgetMs; };
        Values anim = cur, want = cur;
        for (int d = 0; d < kDofCount; ++d)
            if (a_dofs.test(std::size_t(d))) {
                anim.v[d] = 0.0f;
                if (a_an.dofs[d].height) want.v[d] = std::clamp(a_rig.dof[d].target, a_rig.lo[d], a_rig.hi[d]);
            }
        const detail::Depth dAnim = depth(anim);
        const detail::Depth dWant = depth(want);
        const float         added = detail::Added(dWant, dAnim);
        a_bs.keepWant = dWant.keep, a_bs.keep = 0.0f;
        if (!a_keeps.empty()) {   // (the log's: the first locked hand's fold over it as asked, its caps)
            Snap s;
            detail::PoseWith(a_rig, a_an, want, hips, s);
            a_bs.fold = KeepFold(a_keeps[0], s, {}) - a_keeps[0].fold0, a_bs.foldCaps = int(a_keeps[0].caps.size());
        }
        Values good = a_bs.good;
        for (int d = 0; d < kDofCount; ++d)
            if (!a_dofs.test(std::size_t(d))) good.v[d] = want.v[d];
        // LOCK RULE on the very contact (a_hold) - the asked values only where no locked hand's palm goes further off its
        // spot than it may (what it may: as off as the values let through so far leave it, a little more, kHoldMiss at least).
        // relative to this frame - a step is refused only for what it ADDS past that over the values already let through (her
        // animation playing on carries the spot; what it did since is no step of the drag's, and never freezes it); what each may is
        // read once a drag (a_holdBase: still to read); a step that asks nothing new adds nothing
        auto holdOf = [&](const Values& v, int a_mode) {
            if (!a_hold || !*a_hold) return 0.0f;
            Snap s;
            detail::PoseWith(a_rig, a_an, v, hips, s);
            ++evals;
            return (*a_hold)(v, s, a_mode);
        };
        bool asksNew = false;
        for (int d = 0; d < kDofCount && !asksNew; ++d) asksNew = a_dofs.test(std::size_t(d)) && want.v[d] != good.v[d];
        if (a_hold && *a_hold && a_holdBase) holdOf(good, kHoldAllow);
        if (a_hold && *a_hold && asksNew) holdOf(good, kHoldBase);
        const bool holdWant = !asksNew || holdOf(want, kHoldStep) <= 0.0f;
        if (added <= a_as.allowIn && !(dWant.keep > 1e-4f) && holdWant) {
            if (a_evals) *a_evals += evals;
            a_bs.good = want;
            return false;
        }
        // (what was let through may be deeper than allowed only where her own motion took her into him since: never deeper than that)
        const detail::Depth dGood = depth(good);
        const float limit = (std::max)(a_as.allowIn, detail::Added(dGood, dAnim));
        const float keepLimit = dGood.keep + 1e-4f;   // (a locked hand: no further past its reach than what was let through)
        auto        fits = [&](const detail::Depth& a_d) { return detail::Added(a_d, dAnim) <= limit && a_d.keep <= keepLimit; };
        Values      best = good;
        // each movement alone, from where it was let through toward where it is asked (what runs along her: kept)
        for (int d = 0; d < kDofCount; ++d) {
            if (!a_dofs.test(std::size_t(d)) || want.v[d] == best.v[d]) continue;
            if (spent()) break;
            Values v = best;
            v.v[d] = want.v[d];
            if (fits(depth(v))) best = v;
        }
        // the rest of the step along her: its part into her (the added depth's slope over the movements, where he touches her) taken
        // out - the point slides on her instead of stopping dead
        if (!spent()) {
            const detail::Depth db = depth(best);
            const float         a0 = detail::Added(db, dAnim) + db.keep;
            float               g[kDofCount]{}, gg = 0.0f, rg = 0.0f;
            for (int d = 0; d < kDofCount; ++d) {
                if (!a_dofs.test(std::size_t(d)) || want.v[d] == best.v[d]) continue;
                if (spent()) {   // (its slope only part read: no slide this frame)
                    gg = 0.0f;
                    break;
                }
                const float h = a_an.dofs[d].height ? 0.05f : 2e-3f;
                Values      v = best;
                v.v[d] += want.v[d] > best.v[d] ? h : -h;
                const detail::Depth dv = depth(v);
                g[d] = (detail::Added(dv, dAnim) + dv.keep - a0) / (v.v[d] - best.v[d]);
                gg += g[d] * g[d], rg += (want.v[d] - best.v[d]) * g[d];
            }
            if (gg > 1e-12f && rg > 0.0f)
                for (float f = 1.0f; f > 0.2f && !spent(); f *= 0.5f) {   // (her curve: a shorter slide where the whole one dips in)
                    Values v = best;
                    for (int d = 0; d < kDofCount; ++d)
                        if (a_dofs.test(std::size_t(d)) && want.v[d] != best.v[d])
                            v.v[d] = std::clamp(best.v[d] + ((want.v[d] - best.v[d]) - g[d] * (rg / gg)) * f, a_rig.lo[d], a_rig.hi[d]);
                    if (fits(depth(v))) {
                        best = v;
                        break;
                    }
                }
        }
        // the rest of the step: halved while it adds too much
        for (float f = 0.5f; f > 0.06f && !spent(); f *= 0.5f) {
            Values v = best;
            bool   any = false;
            for (int d = 0; d < kDofCount; ++d)
                if (a_dofs.test(std::size_t(d)) && want.v[d] != best.v[d]) v.v[d] = best.v[d] + (want.v[d] - best.v[d]) * f, any = true;
            if (!any) break;
            if (fits(depth(v))) best = v;
        }
        // ... and the locked hands' palms on their spots (a_hold): what of the step from the values let through to that
        // holds them - halved while it doesn't (out of time: none of it - never an unread step past them)
        if (a_hold && *a_hold && !holdWant) {
            bool same = true;
            for (int d = 0; d < kDofCount && same; ++d) same = !a_dofs.test(std::size_t(d)) || best.v[d] == good.v[d];
            if (!same && (spent() || holdOf(best, kHoldStep) > 0.0f)) {
                const Values to = best;
                best = good;
                // (inside this frame's ranges - her animation playing on moves them: what was let through last frame may lie outside)
                for (int d = 0; d < kDofCount; ++d)
                    if (a_dofs.test(std::size_t(d)) && !a_an.dofs[d].height) best.v[d] = std::clamp(best.v[d], a_rig.lo[d], a_rig.hi[d]);
                for (float f = 0.5f; f > 0.06f && !spent(); f *= 0.5f) {
                    Values v = best;
                    for (int d = 0; d < kDofCount; ++d)
                        if (a_dofs.test(std::size_t(d))) v.v[d] = best.v[d] + (to.v[d] - best.v[d]) * f;
                    if (holdOf(v, kHoldStep) <= 0.0f) {
                        best = v;
                        break;
                    }
                }
            }
        }
        if (a_evals) *a_evals += evals;
        a_bs.keep = depth(best).keep;
        bool changed = false;
        for (int d = 0; d < kDofCount; ++d) {
            if (!a_dofs.test(std::size_t(d)) || best.v[d] == want.v[d]) continue;
            auto& st = a_rig.dof[d];
            st.target = best.v[d];
            if (!a_an.dofs[d].height) st.smooth = best.v[d], st.vel = 0.0f;
            changed = true;
        }
        a_bs.good = best;
        if (!changed) return false;
        // his post laid again with the values let through (PostFrameA's, without its easing: already done this frame)
        a_rig.valsA = CurrentValues(a_rig);
        a_rig.post = a_rig.pre;
        a_rig.nOpsA = ComputeOps(a_rig, a_an, a_rig.valsA, a_rig.post, &a_rig.opsA);
        a_rig.haveA = true;
        return true;
    }

    // the part of his own body a skin hit is (RegionAt on his own rig), and whether his own hand rests on such a part:
    // not his back (the camera behind him sees her through him), not an arm, a calf or a foot - and, the camera behind him
    // (a_behind), nothing above his waist (over his shoulder, past his head, the cursor is on her)
    template <class N>
    Region OwnRegion(const Rig<N>& a_rig, std::span<const SF::Layer> a_layers, const SF::SkinHit& h)
    {
        int carry = -1;
        if (h.layer >= 0 && std::size_t(h.layer) < a_layers.size() && a_layers[std::size_t(h.layer)].mesh && h.skinBone < a_layers[std::size_t(h.layer)].mesh->bones.size())
            carry = a_layers[std::size_t(h.layer)].mesh->bones[h.skinBone].carry;
        return RegionAt(a_rig, h.anchor, carry, h.point, h.normal);
    }
    template <class N>
    bool SelfPart(const Rig<N>& a_rig, std::span<const SF::Layer> a_layers, const SF::SkinHit& h, bool a_behind)
    {
        switch (OwnRegion(a_rig, a_layers, h)) {
        case Region::kNone:
        case Region::kBack:
        case Region::kUpperArm:
        case Region::kForearm:
        case Region::kCalf:
        case Region::kFoot: return false;
        case Region::kHip:
        case Region::kButt:
        case Region::kThigh:
        case Region::kBelly:
        case Region::kWaist: return true;
        default: return !a_behind;
        }
    }

    // ------------------------------------------------------------------------------------------------ the frame
    // after every actor's PostFrameA, before the hand contact's pass (HandContact.h ContactPass) and every PostFrameB; a_scene: the
    // actors of the dragged one's scene. Writes the dragged one's held targets (the assistant's; the block cuts his drawn values and
    // his post), the asked hand's HandContact::assistPartner; nothing else. LOCK RULE - never a movement the user
    // locked (but the dragged arm's own: the user poses it), and the locked hands kept on their spots (KeepHand)
    template <class N>
    Result Frame(std::span<Body<N>> a_scene, const Anatomy& a_an, const AssistSettings& a_as, const Projector& a_proj, const DragInfo& a_drag, State& st, float a_dt,
        std::vector<Event>* a_events = nullptr)
    {
        using Clock = std::chrono::steady_clock;
        const auto t0 = Clock::now();
        Result     res;
        st.iterations = st.cuts = st.evals = 0;
        st.planes = st.keeps = 0;
        st.ms = 0.0, st.prepMs = 0.0, st.seedFrameMs = 0.0;
        for (auto& b : a_scene)
            if (b.contacts)
                for (auto& c : *b.contacts) c.assistPartner = 0, c.keepOn = false, c.keepLead = false;   // (keepOn, keepLead - LOCK RULE, below)
        if (!a_drag.on) {
            st.active = false, st.haveRef = false, st.block.have = false, st.dragHandle = 0xFF;
            return res;
        }
        const float dt = std::isfinite(a_dt) ? std::clamp(a_dt, 0.0f, 0.25f) : 0.0f;
        // a new drag: nothing of the last one's
        if (st.dragActor != a_drag.actor || st.dragHandle != a_drag.handle) {
            st.active = false, st.haveRef = false, st.block.have = false, st.haveX = false;
            st.dragActor = a_drag.actor, st.dragHandle = a_drag.handle;
            st.nTold = 0;
            st.pendRegion = Region::kNone, st.pendFrames = 0, st.pendBody = 0, st.pendTime = 0.0f, st.stopBody = 0;
            st.seedNext = 2, st.seedStarve = 0, st.haveUnder = false, st.haveKeepRef = false;
            st.keepHave = st.keepHaveLast = false, st.keepStuck = 0.0f, st.keepBaseHave = false, st.keepBase.clear(), st.keepAtGood = false, st.keepFreeze = false;
        }
        Body<N>* me = nullptr;
        for (auto& b : a_scene)
            if (b.id == a_drag.actor && b.rig) me = &b;
        if (!me || me->rig->undrawn) return res;
        Rig<N>&     rig = *me->rig;
        const float scMe = (std::max)(rig.Has(kRoot) ? std::fabs(rig.post.s[kRoot]) : 1.0f, 0.2f);
        int         side = -1;
        const bool  armHandle = detail::ArmHandle(a_drag.handle, side);
        if (!armHandle) side = -1;
        // LOCK RULE - the locked hands this drag must keep on their spots
        std::vector<KeepHand> keeps;
        KeepsOf(a_scene, *me, armHandle && a_drag.handle == SH(side, hHand) ? side : -1, keeps);
        st.keeps = int(keeps.size());
        // (... and while the drag goes on none of them eases back, lets go of her or lets its grips go - HandContact::keepOn: the
        // drag is held back instead, the hand drawn at the best its arm can do)
        for (const auto& k : keeps)
            for (auto& b : a_scene)
                if (b.id == k.owner && b.contacts) (*b.contacts)[std::size_t(k.side)].keepOn = true;
        if (!a_as.assistant && !a_as.block && keeps.empty()) {
            st.active = false, st.haveRef = false, st.block.have = false;
            return res;
        }
        // the partners near enough to read
        std::vector<Body<N>*> close;
        if (a_as.assistant || a_as.block)
            for (auto& b : a_scene) {
                if (&b == me || !b.rig || b.rig->undrawn || !b.prepare || b.layers.empty()) continue;
                const float sc = (std::max)(b.rig->Has(kRoot) ? std::fabs(b.rig->post.s[kRoot]) : 1.0f, 0.2f);
                float       best = 1e9f;
                for (int i = 0; i < kBoneCount; ++i) {
                    if (!rig.Has(i) || !rig.alive[i]) continue;
                    for (int j = 0; j < kBoneCount; ++j)
                        if (b.rig->Has(j) && b.rig->alive[j]) best = (std::min)(best, Len(rig.post.t[i] - b.rig->post.t[j]));
                }
                if (best < a_as.nearBy * sc) close.push_back(&b);
            }
        // (LOCK RULE - an arm the user locked, a hand locked where it rests among them, is no arm the assistant poses: its drag
        // is the user's own - Interaction.h ArmLocked)
        const bool armDrag = armHandle && a_as.assistant && me->contacts && HC::detail::HandUsable(rig, side) && !ArmLocked(rig, side);
        const bool handDrag = armDrag && a_drag.handle == SH(side, hHand);   // the hand point itself (its aim: the user's cursor)
        const HC::HandShape* hs = armDrag ? me->shape[std::size_t(side)] : nullptr;
        if (armDrag && (!hs || !hs->ok)) {
            // (no hand of its own read: our authored hand, as the contact's)
            auto& c = (*me->contacts)[std::size_t(side)];
            if (!c.haveAuthored) c.authored = HC::AuthoredHand(rig, a_an, side), c.haveAuthored = c.authored.ok;
            hs = c.authored.ok ? &c.authored : nullptr;
        }
        // the bodies the cursor may name - the partners near, then his own (self placement: never his arms nor his
        // hands - the reaching one moves, the other is no part to rest a hand on)
        // (a hand point's drag - a forearm's or an upper arm's only with selfArms: an arm posed over the body is no hand put on it)
        const bool selfOk = armDrag && hs && a_as.self && (handDrag || a_as.selfArms) && me->prepare && !me->layers.empty() && rig.Has(kSpine2);
        if (close.empty() && !selfOk && keeps.empty()) {
            st.active = false;
            return res;
        }
        const float px = a_proj.height / 1080.0f;
        // the cursor's ray, and where it passes her (each partner's skin read within it)
        V3   dir;
        bool haveRay = false;
        if (armDrag && hs && a_drag.travel >= (handDrag ? a_as.startPx : a_as.startPxArm)) haveRay = RayThrough(a_proj, a_drag.aim, rig.hpos[a_drag.handle], dir);
        // a still cursor on the spot it holds reads no skin along its ray (the spot rides her mesh: its own sphere is
        // skinned) - unless the body it stopped on may still take over (below: the still cursor's switch)
        const bool stillOn = haveRay && st.active && st.mesh.Ok() && Len(a_drag.aim - st.aimAt) < 2.0f * px && (st.stopBody == 0 || st.stopBody == st.partner);
        const bool rayRead = haveRay && !stillOn;
        std::vector<Body<N>*> cand = close;
        // (a camera behind him - over his shoulder, past his head - looks through his upper body to her, as ever: SelfPart)
        const bool camBehind = selfOk && Dot(Norm(a_proj.camPos - rig.post.t[kSpine2], { 0, 0, 1 }), AxesOf(rig, false).fwd) < -0.25f;
        if (selfOk) cand.push_back(me);
        const std::size_t  nc = cand.size();
        const std::uint8_t selfSkip = std::uint8_t(SF::kSkipAlways | SF::kCatArms);
        std::vector<std::vector<SF::Sphere>> spheres(nc);
        std::vector<float>                   tLo(nc, 1e9f), tHi(nc, -1e9f);
        float                                tube = 4.0f;
        if (rayRead) {   // (not for a still cursor on its spot - stillOn)
            for (std::size_t p = 0; p < nc; ++p) {
                const Rig<N>& her = *cand[p]->rig;
                const float   sc = (std::max)(her.Has(kRoot) ? std::fabs(her.post.s[kRoot]) : 1.0f, 0.2f);
                const bool    own = cand[p] == me;   // his own body - read only where the ray crosses it (not his arms)
                for (int b = 0; b < kBoneCount; ++b) {
                    if (!her.Has(b) || !her.alive[b]) continue;
                    if (own && b >= kSideBase && ((b - kSideBase) % kPerSide < sThigh || (b - kSideBase) % kPerSide >= sFinger)) continue;
                    const V3    q = her.post.t[b] - a_proj.camPos;
                    const float tb = Dot(q, dir);
                    if (tb < 1.0f) continue;
                    const float ppu = a_proj.PixelsPerUnit(her.post.t[b]);
                    const float mag = ppu > 1e-3f ? a_as.magnetPx * (a_as.hold ? a_as.magnetKeep : 1.0f) * px / ppu : 4.0f;
                    if (Len(q - dir * tb) < (own ? 16.0f * sc : 22.0f * sc + mag))
                        tLo[p] = (std::min)(tLo[p], tb - 22.0f * sc), tHi[p] = (std::max)(tHi[p], tb + 22.0f * sc), tube = own ? tube : (std::max)(tube, mag);
                }
                tube = (std::min)(tube, 12.0f);
                if (tHi[p] > tLo[p]) {
                    tLo[p] = (std::max)(tLo[p], 1.0f);
                    const float step = (std::max)(tube, 5.0f);
                    for (float t = tLo[p]; t <= tHi[p] + step * 0.5f && spheres[p].size() < 48; t += step) spheres[p].push_back({ a_proj.camPos + dir * t, tube + 3.0f });
                }
            }
        }
        // his hands' surroundings (their probes on her real skin) - and one far point at least: her skin's bones posed (her capsules)
        for (std::size_t p = 0; p < close.size(); ++p) {
            // (an arm's drag - the reach's probes, the block's - reads round its own hand alone: the other one's probes are
            // never read, nothing of the drag moves it)
            if (a_as.block || haveRay)
                for (int s = 0; s < 2; ++s) {
                    bool moves = !armHandle || s == side;   // (... but one the block still moves: an arm of his held, easing back)
                    for (int k = 0; k < 7 && !moves; ++k) moves = rig.dof[ArmDof(s, k)].held && !rig.dof[ArmDof(s, k)].locked;
                    // (a hand point's drag the assistant aims - its hand's own reach, 12: its fingertips lie within 10 of
                    // its bone, its probes read her within 2 of them)
                    if (rig.Has(SB(s, sHand)) && moves) spheres[p].push_back({ rig.post.t[SB(s, sHand)], handDrag && s == side ? 12.0f * scMe : 16.0f });
                }
            // (the spot held - her neck round it, a throat held from behind: its front)
            if (haveRay && st.active && st.mesh.Ok() && close[p]->id == st.partner)
                spheres[p].push_back({ st.meshPoint, st.region == Region::kThroat || st.region == Region::kNeck ? 12.0f : 8.0f });
            // round her own breasts (a cup of her own: the room for the hand there - Frame's roomAt)
            // (while the cursor moves, or her own breast is the spot held - a still cursor elsewhere needs no room read)
            if (haveRay && selfOk && rig.female && (rayRead || (st.active && st.partner == me->id && st.region == Region::kBreast)))
                for (int b : { int(kPreBreastL), int(kPreBreastR) })
                    if (rig.Has(b) && rig.alive[std::size_t(b)]) spheres[p].push_back({ rig.post.t[b], 12.0f * scMe });
            if (spheres[p].empty()) spheres[p].push_back({ close[p]->rig->post.t[kRoot] + V3{ 0, 0, 1e5f }, 0.0f });
        }
        // his own skin - the spot held on it; round his reaching arm and the way to the spot (the keep-out: his arm kept
        // out of his own body, a reach to her or to himself); and one far point at least (his own capsules)
        std::vector<SF::Sphere> ownSph;
        auto&                   mySph = selfOk ? spheres[nc - 1] : ownSph;
        const bool              ownKeepOut = armDrag && hs && a_as.keepOut && me->prepare && !me->layers.empty();
        const bool              ownBlock = a_as.block && a_as.selfBlock && me->prepare && !me->layers.empty();
        if (selfOk && haveRay && st.active && st.mesh.Ok() && me->id == st.partner) mySph.push_back({ st.meshPoint, 8.0f });
        // ... only where his reaching arm lies near the rest of him (his body's capsules on his bones: a skin no plane of the
        // keep-out could read - nothing within 4 of the arm - is never skinned for it; a hand on his own body: the spot's way too)
        bool armNear = !ownKeepOut;
        if (ownKeepOut) {
            std::array<float, kSegs> r0{};
            SkinRadii(me->layers, r0);
            const V3    s0 = rig.post.t[SB(side, sUpperArm)], e0 = rig.post.t[SB(side, sForearm)], w0 = rig.post.t[SB(side, sHand)];
            const float rArm = (r0[std::size_t(gSideBase + side * gPerSide + gUpperArm)] > 0.0f ? r0[std::size_t(gSideBase + side * gPerSide + gUpperArm)] : 3.0f) * scMe;
            for (int g = 0; g < kSegs && !armNear; ++g) {
                if (SegSide(g) == side && (SegKind(g) == gUpperArm || SegKind(g) == gForearm || SegKind(g) == gHand)) continue;
                V3    a, b;
                float r = 0.0f;
                if (!detail::SegEnds(rig, rig.post, g, r0, a, b, r)) continue;
                // (the upper arm from half way out - its root is his shoulder; 8 past the capsules: skin bulges past their median radius)
                const float reach = r + rArm + 8.0f * scMe;
                const V3    m0 = s0 + (e0 - s0) * 0.5f;
                armNear = SegSeg(a, b, m0, e0) < reach || SegSeg(a, b, e0, w0) < reach || (st.active && st.owner == me->id && st.side == side && SegSeg(a, b, m0, st.spot) < reach);
            }
        }
        if (ownKeepOut && armNear) {
            const V3 sh = rig.post.t[SB(side, sUpperArm)], el = rig.post.t[SB(side, sForearm)], wr = rig.post.t[SB(side, sHand)];
            for (const V3& q : { sh, el, wr, (sh + el) * 0.5f, (el + wr) * 0.5f }) mySph.push_back({ q, 7.0f * scMe });
            if (st.active && st.owner == me->id && st.side == side) mySph.push_back({ st.spot, 8.0f * scMe }), mySph.push_back({ (sh + st.spot) * 0.5f, 8.0f * scMe });
        }
        // (a locked hand on him: his skin's capsules near it - KeepBodyOf)
        bool keepOnMe = false;
        for (const auto& k : keeps) keepOnMe = keepOnMe || k.anchor >= 0;
        keepOnMe = keepOnMe && me->prepare && !me->layers.empty();
        if ((selfOk || ownBlock || keepOnMe) && mySph.empty()) mySph.push_back({ rig.post.t[kRoot] + V3{ 0, 0, 1e5f }, 0.0f });
        std::vector<bool> ready(nc, false);
        const auto tPrep = Clock::now();   // (the skin's preparation's time: State::prepMs)
        for (std::size_t p = 0; p < nc; ++p) ready[p] = cand[p]->prepare(cand[p]->ctx, spheres[p]);
        bool meReady = selfOk && ready[nc - 1];
        if (!selfOk && !ownSph.empty()) meReady = me->prepare(me->ctx, ownSph);
        st.prepMs = std::chrono::duration<double, std::milli>(Clock::now() - tPrep).count();
        if (keepOnMe && meReady) KeepBodyOf(a_scene, *me, keeps);
        // (the skin's turn under each locked hand and its fold over it counted from the drag's first frame - frame by frame
        // a slow drag would turn her any way at all)
        if (!st.keepBaseHave) st.keepBase = keeps, st.keepBaseHave = true;
        else
            for (auto& k : keeps)
                for (const auto& b : st.keepBase)
                    if (b.owner == k.owner && b.side == k.side && b.anchor == k.anchor && k.anchor >= 0) {
                        k.n0 = b.n0, k.nLocal = b.nLocal, k.turnBone = b.turnBone, k.turnLocal = b.turnLocal;
                        k.caps = b.caps, k.hand = b.hand, k.nHand = b.nHand, k.fold0 = 0.0f;
                    }
        // LOCK RULE - the locked hands this drag's movements can move (the drag's own, an arm of his easing back, the
        // assistant's for an arm it may pose - its arm, his spine, his hips): its spot's bone on the dragged one, or its own arm, his - or
        // a limb of his those movements carry comes near it (his thigh raised under her own hand on her breast: its skin would push the
        // hand along her - KeepBodyOf's capsules, within 10 of the hand). Only those are kept from going off their spots (their trouble,
        // Block's hold) and slip no sooner than HandContact::kKeepLead (keepLead); a hand nothing of this drag can move is left as it
        // rests - its drag let through as with nothing locked, her animation playing on under it no trouble of the drag's
        std::bitset<kBoneCount> turned;
        if (!keeps.empty() || !st.keepBase.empty()) {
            std::bitset<kDofCount> moving = a_drag.dofs;
            for (int d = 0; d < kDofCount; ++d)
                if (rig.dof[d].held && !rig.dof[d].locked) moving.set(std::size_t(d));
            if (armDrag) {
                for (int k = 0; k < 7; ++k) moving.set(std::size_t(ArmDof(side, k)));
                for (std::uint8_t d : { std::uint8_t(kSpineBend), std::uint8_t(kSpineTwist), std::uint8_t(kSpineSide), kHipHeight, kHipForward }) moving.set(d);
            }
            turned = detail::TurnedBy(rig, a_an, moving);
        }
        auto movedBy = [&](const KeepHand& k, const HC::HandContact& c) {
            if (c.anchor >= kBoneCount) return false;
            if ((k.owner == me->id && turned.test(std::size_t(SB(k.side, sHand)))) || (c.partner == me->id && turned.test(std::size_t(c.anchor)))) return true;
            if (k.anchor < 0 || k.nHand <= 0) return false;
            const HC::Frame A = HC::FrameOf(rig.post, k.anchor);
            for (const auto& cp : k.caps) {
                if (cp.bone >= kBoneCount || !turned.test(std::size_t(cp.bone))) continue;
                const HC::Frame B = HC::FrameOf(rig.post, cp.bone);
                const V3        ca = B.At(cp.a), cb = B.At(cp.b);
                for (int i = 0; i < k.nHand; ++i) {
                    const V3 q = A.At(k.hand[std::size_t(i)]);
                    if (SegSeg(q, q, ca, cb) - cp.r < 10.0f * scMe) return true;
                }
            }
            return false;
        };
        // LOCK RULE as the hand contact saw it at its last pass - each locked hand the drag keeps against how it rested as the
        // drag began (its first frame): sunk kKeepSink deeper than that, lifted kKeepLift off it, its palm kKeepSlip further off its spot,
        // or eased off it - trouble. The values the drag left at the last frame count as good only while every one rests as it did,
        // within kKeepWell: what a drag adds is held back before it sinks the hand, not after (below: the block's, the assistant's).
        // only a hand this drag can move (movedBy)
        bool keepTrouble = false;
        // the scene's animation playing on (any body's animation pose moved since the last frame): its own drift of a locked hand -
        // the arm a frame behind her motion, its spot slipping - is no trouble of the drag's; the slip and the palm's miss tell nothing
        // then (Block's hold sees what the drag itself would add)
        bool playing = false;
        {
            V3 sig{};
            for (const auto& b : a_scene)
                if (b.rig && !b.rig->undrawn)
                    for (int bb : { int(kPelvis), int(kSpine2), int(kHead), int(SB(0, sHand)), int(SB(1, sHand)) })
                        if (b.rig->Has(bb)) sig = sig + b.rig->raw.t[bb] * float(1 + bb % 7);
            playing = st.haveAnimSig && Len(sig - st.animSig) > 1e-3f;
            st.animSig = sig, st.haveAnimSig = true;
        }
        {
            bool well = true;
            std::vector<std::pair<KeepHand*, const HC::HandContact*>> kept;
            for (auto& k : st.keepBase) {
                const HC::HandContact* c = nullptr;
                for (auto& b : a_scene)
                    if (b.id == k.owner && b.contacts) c = &(*b.contacts)[std::size_t(k.side)];
                if (!c || !c->locked || c->phase != HC::Phase::kPlaced) continue;   // (let go of her: kept no more)
                if (!movedBy(k, *c)) continue;
                kept.push_back({ &k, c });
                const float in = (std::min)(k.deep0, -kKeepDeep), out = (std::max)(k.deep0, 0.0f), miss = (std::max)(k.miss0, 0.05f);
                const float slid = Len(c->slip) - k.slip0;   // (its spot slipped on over her skin since: the hand slid off where it was locked)
                // (the animation playing on: its palm's miss and its slip are hers, not the drag's - see playing)
                const bool drifts = !playing && (c->palmMiss > miss + kKeepSlip || slid > kKeepSlide);
                keepTrouble = keepTrouble || c->eased || c->deepest < in - kKeepSink || c->deepest > out + kKeepLift || drifts;
                well = well && !c->eased && c->deepest >= in - kKeepWell && c->deepest <= out + 3.0f * kKeepWell &&
                       (playing || (c->palmMiss <= miss + kKeepWell && slid <= 0.4f * kKeepSlide));
            }
            if (st.keepActor != me->id) st.keepActor = me->id, st.keepHave = st.keepHaveLast = false;
            if (well && !keepTrouble && st.keepHaveLast) st.keepGood = st.keepLast, st.keepHave = true;
            // (trouble the drag isn't the cause of - it stays with the drag's values held where all was well: her own animation - is
            // how the hand rests from then on, after kKeepGiveUp: its depth, its palm's miss taken as its new start)
            st.keepStuck = keepTrouble && st.keepAtGood ? st.keepStuck + dt : 0.0f;
            if (st.keepStuck >= kKeepGiveUp) {
                for (auto& [k, c] : kept)
                    if (!c->eased) k->deep0 = c->deepest, k->miss0 = c->palmMiss, k->slip0 = Len(c->slip);
                st.keepStuck = 0.0f, keepTrouble = false;
            }
            st.keepTrouble = keepTrouble;
            // (the assistant holding the dragged hand: its whole body's help - the spine, the hips that carry a locked hand's shoulder
            // or the skin under it - back to the good values and held there for the rest of the drag: the arm still reaches - Reach's
            // ranges, below)
            if (keepTrouble && st.keepHave && st.active && armDrag) {
                st.keepFreeze = true;
                bool changed = false;
                for (std::uint8_t d : { std::uint8_t(kSpineBend), std::uint8_t(kSpineTwist), std::uint8_t(kSpineSide), kHipHeight, kHipForward }) {
                    auto& ds = rig.dof[d];
                    if (!ds.held || ds.locked || !rig.dofLive[d]) continue;
                    const float v = std::clamp(st.keepGood.v[d], rig.lo[d], rig.hi[d]);
                    if (ds.target == v && (a_an.dofs[d].height || ds.smooth == v)) continue;
                    ds.target = v;
                    if (!a_an.dofs[d].height) ds.smooth = v, ds.vel = 0.0f;
                    changed = true;
                }
                if (changed) {
                    rig.valsA = CurrentValues(rig);
                    rig.post = rig.pre;
                    rig.nOpsA = ComputeOps(rig, a_an, rig.valsA, rig.post, &rig.opsA);
                    rig.haveA = true;
                    ++st.cuts;
                }
            }
        }
        std::vector<Cap> caps;
        for (std::size_t p = 0; p < close.size(); ++p)
            if (ready[p]) SkinCapsules(close[p]->layers, caps);
        std::array<float, kSegs> radii{};
        SkinRadii(me->layers, radii);
        auto skipOf = [](const Body<N>& q) {
            bool l = false, r = false;
            if (q.contacts) l = (*q.contacts)[0].Placed(), r = (*q.contacts)[1].Placed();
            return SF::SkipFor(l, r);
        };
        auto skipAt = [&](std::size_t p) { return cand[p] == me ? selfSkip : skipOf(*cand[p]); };

        // ---- the assistant: the spot under the cursor - ON her mesh while the cursor stays still (it rides her motion: her skin moving
        // under a still cursor carries the spot, it doesn't slide over her); the mouse moving: the spot under the cursor anew
        SF::SkinHit hit;
        std::size_t hitP = 0;
        bool        kept = false;
        if (haveRay && st.active && st.mesh.Ok() && Len(a_drag.aim - st.aimAt) < 2.0f * px)
            for (std::size_t p = 0; p < nc; ++p)
                if (ready[p] && cand[p]->id == st.partner) {
                    const SF::SkinHit h = HC::SpotHit(cand[p]->layers, st.mesh, skipAt(p));
                    if (h.ok) hit = h, hitP = p, kept = true;
                }
        // the held body (the hold: its magnet wider, and another body takes over only once it stays under the cursor)
        const bool          holding = a_as.hold && st.active && st.owner == me->id && st.side == side;
        const std::uint32_t heldBody = holding ? st.partner : 0;
        // her skin under the cursor on one body, or within its magnet (a_magnet: pixels) - a_ownPart: his own (only a part his hand rests on)
        auto lookOn = [&](std::size_t p, float a_magnet, SF::SkinHit& a_out) {
            a_out = {};
            if (!ready[p] || !(tHi[p] > tLo[p])) return false;
            const SF::SkinHit h = SF::OutermostAlong(cand[p]->layers, a_proj.camPos, dir * -1.0f, -tHi[p] - 2.0f, -tLo[p], skipAt(p));
            if (h.ok && !(cand[p] == me && !SelfPart(*me->rig, me->layers, h, camBehind)) && Dot(h.normal, dir) < 0.2f) {
                a_out = h;
                return true;
            }
            if (cand[p] == me || !(a_magnet > 0.0f)) return false;   // (his own body: only where the cursor is on it)
            // no hit: her skin nearest the ray, within the magnet on screen. At most magnetSamples points read along
            // her span (a cursor by her edge: every frame)
            float       bestPx = a_magnet;
            const float step = (std::max)({ tube * 0.75f, 2.0f, (tHi[p] - tLo[p]) / float((std::max)(a_as.magnetSamples - 1, 1)) });
            for (float t = tLo[p]; t <= tHi[p] + 1e-3f; t += step) {
                const SF::SkinHit q = SF::NearestOf(cand[p]->layers, a_proj.camPos + dir * t, tube + 1.0f, skipAt(p));
                if (!q.ok) continue;
                V2    sp;
                float z = 0.0f;
                if (!a_proj.project(q.point, sp, z)) continue;
                const float dpx = Len(sp - a_drag.aim);
                if (dpx < bestPx && Dot(q.normal, q.point - a_proj.camPos) < 0.0f) bestPx = dpx, a_out = q;
            }
            return a_out.ok;
        };
        // the skin under the cursor: the nearest the ray meets (his own only on a part his hand rests on), else a partner's within the
        // magnet (the held one's wider: AssistSettings::magnetKeep)
        auto underCursor = [&](SF::SkinHit& a_hit, std::size_t& a_p) {
            float bestT = 1e9f;
            for (std::size_t p = 0; p < nc; ++p) {
                SF::SkinHit h;
                if (!lookOn(p, 0.0f, h)) continue;
                if (-h.along < bestT) bestT = -h.along, a_hit = h, a_p = p;
            }
            if (!a_hit.ok) {
                float bestPx = 1e9f;
                for (std::size_t p = 0; p < close.size(); ++p) {
                    const float mag = a_as.magnetPx * px * (cand[p]->id == heldBody ? a_as.magnetKeep : 1.0f);
                    SF::SkinHit h;
                    if (!lookOn(p, mag, h)) continue;
                    V2    sp;
                    float z = 0.0f;
                    const float dpx = a_proj.project(h.point, sp, z) ? Len(sp - a_drag.aim) : 1e9f;
                    if (dpx < bestPx) bestPx = dpx, a_hit = h, a_p = p;
                }
            }
        };
        // a still cursor keeps the spot on her mesh - but the body it stopped on (another than the one held: a quick flick off his
        // body onto her own that stopped before the hold was over) goes on counting toward the switch while it stays under it: it takes
        // over switchHold after the cursor came there, still or moving. (Only that one: a body moving under a still cursor - his head
        // turning toward the spot - takes nothing over)
        if (haveRay && kept && a_as.hold && holding && st.stopBody != 0 && st.stopBody != st.partner) {
            SF::SkinHit h;
            std::size_t hp = 0;
            underCursor(h, hp);
            if (h.ok && cand[hp]->id == st.stopBody) {
                st.pendTime = st.pendBody == cand[hp]->id ? st.pendTime + dt : 0.0f;
                st.pendBody = cand[hp]->id;
                if (st.pendTime >= a_as.switchHold) hit = h, hitP = hp, kept = false;
            } else st.pendBody = 0, st.pendTime = 0.0f, st.stopBody = 0;
        } else if (haveRay && !kept) {
            underCursor(hit, hitP);
            st.stopBody = hit.ok ? cand[hitP]->id : 0;   // (the body under the moving cursor: the one a still cursor may still take)
            // the hold - another body (or his own, even from no spot at all) takes over only once it has been first under
            // the cursor switchHold; meanwhile the held body's skin under the cursor or within its magnet, else the spot as it was
            if (a_as.hold && hit.ok) {
                const std::uint32_t body = cand[hitP]->id;
                const bool          wait = body != heldBody && (heldBody != 0 || body == me->id);
                if (wait) {
                    st.pendTime = st.pendBody == body ? st.pendTime + dt : 0.0f;
                    st.pendBody = body;
                    if (st.pendTime < a_as.switchHold) {
                        hit = {};
                        for (std::size_t p = 0; p < nc && heldBody != 0; ++p) {
                            if (cand[p]->id != heldBody) continue;
                            SF::SkinHit h;
                            if (lookOn(p, a_as.magnetPx * px * a_as.magnetKeep, h)) hit = h, hitP = p;
                            else if (ready[p] && st.mesh.Ok()) {
                                const SF::SkinHit k = HC::SpotHit(cand[p]->layers, st.mesh, skipAt(p));
                                if (k.ok) hit = k, hitP = p, kept = true;
                            }
                        }
                    }
                } else st.pendBody = 0, st.pendTime = 0.0f;
            } else if (!hit.ok) st.pendBody = 0, st.pendTime = 0.0f;
        }
        Region region = Region::kNone;
        int    carry = -1;
        if (hit.ok) {
            const auto& L = cand[hitP]->layers;
            if (hit.layer >= 0 && std::size_t(hit.layer) < L.size() && L[std::size_t(hit.layer)].mesh && hit.skinBone < L[std::size_t(hit.layer)].mesh->bones.size())
                carry = L[std::size_t(hit.layer)].mesh->bones[hit.skinBone].carry;
            region = RegionAt(*cand[hitP]->rig, hit.anchor, carry, hit.point, hit.normal);
            // his own body: only a part his hand rests on (SelfPart - the spot held on it as it rides him too). A spot held
            // under a still cursor stays his (his own lean turning the camera's side of him: no part given up under a cursor that never moved)
            if (cand[hitP] == me && !(kept && holding && st.partner == me->id) && !SelfPart(*me->rig, me->layers, hit, camBehind)) region = Region::kNone;
            // the spot held on her mesh while the cursor stays still (it rides her) keeps its part of her - her motion carrying it
            // over the line between her face and her throat is no new part the user asked for
            if (kept && holding && cand[hitP]->id == st.partner && st.region != Region::kNone && region != Region::kNone) region = st.region;
            // the hold - another part of the same body takes over after kPendFrames (a cursor on the line between her
            // breast and her chest never flickers the grip from one to the other); the spot follows the cursor at once
            if (a_as.hold && holding && region != Region::kNone && cand[hitP]->id == st.partner && region != st.region) {
                if (region == st.pendRegion) ++st.pendFrames;
                else st.pendRegion = region, st.pendFrames = 1;
                if (st.pendFrames < kPendFrames) region = st.region;
            } else st.pendRegion = Region::kNone, st.pendFrames = 0;
        }
        if (armDrag && hs && hit.ok && region != Region::kNone) {
            Body<N>&       her = *cand[hitP];
            const bool     self = &her == me;   // his own body
            const std::uint8_t herSkip = skipAt(hitP);
            const bool     same = st.active && st.owner == me->id && st.side == side && st.partner == her.id && st.region == region;
            const BodyAxes ax = AxesOf(*her.rig, region == Region::kHip || region == Region::kButt || region == Region::kThigh || region == Region::kCalf);
            const HC::Frame Fh = HC::FrameOf(rig.post, SB(side, sHand));
            const V3        nowF = Norm(Fh.Dir(hs->fingerDir), { 0, 0, 1 });
            const Grip      grip = GripFor(region);
            // the template - and the way the arm comes (the shoulder to the spot, on the skin there): what decides
            // which of a limb's two ways round the fingers take before the hand's own way does (the animation's hand is no guide)
            bool  cross = false;
            int   behind = 0;          // (TemplateFor's a_behind: 0, 1, 2)
            float elbowTop = 1e9f;     // (... 2: the elbow no higher than her near shoulder's top, drawn by it)
            V3    elbowAt;
            bool  haveElbowAt = false;
            int   behindNear = -1;     // (... her shoulder nearer his)
            if (self && rig.Has(kSpine2)) {
                const float lat = Dot(hit.point - rig.post.t[kSpine2], AxesOf(rig, false).right);
                cross = side == 0 ? lat > 1.0f : lat < -1.0f;
            }
            if (!self && (region == Region::kThroat || region == Region::kNeck) && her.rig->Has(kNeck) && rig.Has(SB(side, sUpperArm)) &&
                Dot(rig.post.t[SB(side, sUpperArm)] - her.rig->post.t[kNeck], AxesOf(*her.rig, false).fwd) < -2.0f * scMe) {
                behind = 1;
                // her throat held from behind her only where it can be - her neck upright (her neck to her head rising) and his
                // shoulder by hers or above it (kneeling, standing behind her); never given up on this spot (behindOff: its palm never
                // came to face her throat). Else the plain way from behind (her neck along the floor, his shoulder low: doggy, spooning)
                const Rig<N>& hr = *her.rig;
                const float   hsc = (std::max)(hr.Has(kRoot) ? std::fabs(hr.post.s[kRoot]) : 1.0f, 0.2f);
                int           herSide = -1;   // (her shoulder nearer his)
                float         best = 1e9f;
                for (int q = 0; q < 2; ++q)
                    if (hr.Has(SB(q, sUpperArm)) && hr.alive[std::size_t(SB(q, sUpperArm))])
                        if (const float d = Len(hr.post.t[SB(q, sUpperArm)] - rig.post.t[SB(side, sUpperArm)]); d < best) best = d, herSide = q;
                if (kBehindHold && hr.Has(kHead) && herSide >= 0 && !(same && st.behindOff) && Dot(Norm(hr.post.t[kHead] - hr.post.t[kNeck], { 0, 0, 1 }), V3{ 0, 0, 1 }) > 0.5f &&
                    rig.post.t[SB(side, sUpperArm)].z >= hr.post.t[SB(herSide, sUpperArm)].z - 4.0f * hsc) {
                    behind = 2, behindNear = herSide;
                }
            }
            ArmTemplate       tmpl = TemplateFor(region, self, cross, rig.female, behind);   // (a side cup turns it - below)
            const bool        useTm = a_as.templates || self;
            V3 arrive = HC::Tangent(hit.point - rig.post.t[SB(side, sUpperArm)], hit.normal);
            arrive = Len(arrive) > 0.3f * Len(hit.point - rig.post.t[SB(side, sUpperArm)]) ? Norm(arrive) : nowF;
            V3 T = FingersFor(grip, region, hit, ax, same ? st.fingers : useTm ? arrive : nowF);
            if (useTm && tmpl.way == Way::kAround) T = FingersFor(Grip::kWrap, region, hit, ax, same ? st.fingers : arrive);
            if (useTm && tmpl.way == Way::kUp) {
                const V3 hu = her.rig->Has(kHead) && (region == Region::kFace || region == Region::kCheek || region == Region::kHead) ? Norm(her.rig->post.R[kHead] * V3{ 0, 0, 1 }, ax.up) : ax.up;
                const V3 u = HC::Tangent(hu, hit.normal);
                if (Len(u) > 0.3f) T = Norm(u);
            }
            // (his own body: the arm alone - or, a hand on his own thigh, the spine's bend and side besides: a little lean)
            const bool lean = self && useTm && (tmpl.bendHi > 0.0f || tmpl.sideHi > 0.0f);
            Vars       vars = VarsOf(rig, side, a_as, self ? (lean ? 2 : 1) : 0, useTm ? tmpl.spine : 1.0f, &a_an);
            if (!st.haveRef || st.refActor != me->id) {
                st.ref = CurrentValues(rig), st.haveRef = true, st.refActor = me->id, st.haveX = false;
                // (the kneel's: as asked - the drawn ones lag a frame)
                for (std::uint8_t d : { kHipHeight, kHipForward }) st.ref.v[d] = rig.dof[d].target;
            }
            if (!same) {
                st.active = true, st.owner = me->id, st.side = side, st.partner = her.id, st.region = region, st.grip = grip;
                st.frames = 0, st.told = false, st.heldFor = 0.0f;
                st.armedAt = { 1e9f, 1e9f, 1e9f };
                st.haveKeepRef = false, st.behindOff = false;
                // the contact resting elsewhere lets go (it takes hold here once the palm is here)
                auto& c = (*me->contacts)[std::size_t(side)];
                if (c.Placed() && !c.locked) DropContact(c, rig, side, false);
            }
            st.spot = hit.point, st.normal = hit.normal, st.fingers = T;
            if (!kept) st.mesh = HC::SpotOf(her.layers, hit), st.aimAt = a_drag.aim;
            st.meshPoint = hit.point;
            // where the palm goes - the spot, or (a cup from below: her own breast) her skin under it, where her
            // breast curves under: the palm faces up into it there and the fingers go round its front, where the cursor is. While the
            // cursor stays still the spot found is kept on her mesh (it rides her)
            SF::SkinHit aim = hit;
            bool        sideCup = false;   // no room under her breast for the hand: cupped from its outer side
            if (useTm && tmpl.drop > 0.0f) {
                bool underKept = false;
                if (kept && same && st.haveUnder) {
                    const SF::SkinHit h = HC::SpotHit(her.layers, st.underOf, herSkip);
                    if (h.ok) aim = h, st.underAt = h.point, underKept = true, sideCup = st.underSide;
                }
                if (!underKept) {
                    st.haveUnder = false, st.underSide = false;
                    // (upright: from beneath its root - UnderBreast; lying, or none found there: walked down over her skin 0.75 at a time -
                    // at most 3 x drop - to where it faces down a third of the way: her breast's lower curve; never past its crease onto her
                    // ribs - else the most downward-facing skin met, if it faces down at all)
                    const float sc = (std::max)(std::fabs(her.rig->post.s[kRoot]), 0.2f);
                    SF::SkinHit w = hit, low = hit;
                    float       walked = 0.0f;
                    bool        found = false;
                    if (self && rig.female && Dot(ax.fwd, V3{ 0, 0, 1 }) < 0.7f)   // (not lying on her back)
                        if (const SF::SkinHit u = UnderBreast(*her.rig, her.layers, hit, herSkip); u.ok) w = u, found = true, walked = 1e9f;
                    for (int step = 0; step < 24 && walked < 3.0f * tmpl.drop * sc; ++step) {
                        const V3 down = HC::Tangent(ax.up * -1.0f, w.normal);
                        if (Len(down) < 0.2f) break;
                        const SF::SkinHit u = SF::NearestOf(her.layers, w.point + Norm(down) * (0.75f * sc), 2.0f * sc, herSkip);
                        if (!u.ok || Len(u.point - w.point) < 0.05f * sc) break;
                        walked += Len(u.point - w.point), w = u;
                        if (Dot(w.normal, ax.up) < Dot(low.normal, ax.up)) low = w;
                        else if (Dot(low.normal, ax.up) < -0.1f && Dot(w.normal, ax.up) > Dot(low.normal, ax.up) + 0.15f) break;   // (past the crease)
                        if (walked >= 0.5f * tmpl.drop * sc && Dot(w.normal, ax.up) <= -0.6f) {
                            found = true;
                            break;
                        }
                    }
                    if (found) aim = w;
                    else if (Dot(low.normal, ax.up) < 0.0f) aim = low;
                    // a breast pressed to her partner - the room for the hand there: the cupped hand laid on the spot (its palm
                    // facing it, its fingers round the breast's front) - its back, its knuckles, its fingertips - in his real skin no deeper
                    // than kRoomIn. None under it: walked out along her skin toward her side to the first spot of its outer side with room
                    // - cupped from there; none there either: where the cursor is
                    std::vector<HC::LayerField> plf;
                    for (std::size_t p = 0; p < close.size(); ++p)
                        if (ready[p]) plf.push_back({ close[p]->layers, skipOf(*close[p]) });
                    std::array<V3, 12> hv{};
                    int                nh = 0;
                    if (hs->nBack > 0)
                        for (int i : { 0, hs->nBack / 2, hs->nBack - 1 }) hv[std::size_t(nh++)] = hs->back[std::size_t(i)];
                    for (int f = 1; f < 5; ++f) {
                        V3        pads[4];
                        const int n = HC::FingerPadsWorld(rig.post, side, f, *hs, pads);
                        if (n > 0) hv[std::size_t(nh++)] = Fh.Local(pads[0]);
                        if (n > 1) hv[std::size_t(nh++)] = Fh.Local(pads[n - 1]);
                    }
                    // (its fingers round the breast's front or up it - the way the arm from below brings them: the less room of the two)
                    auto roomAt = [&](const SF::SkinHit& a_at) {
                        if (plf.empty()) return 9.0f;
                        const V3    pn = Norm(hs->palmNormal, { 0, -1, 0 }), pf = Norm(hs->fingerDir - pn * Dot(hs->fingerDir, pn), { 0, 0, 1 });
                        const V3    wn = a_at.normal * -1.0f;
                        const float hsc = (std::max)(std::fabs(rig.post.s[SB(side, sHand)]), 0.2f);
                        float       deep = 9.0f;
                        for (const V3& f0 : { HC::Tangent(ax.fwd, a_at.normal), HC::Tangent(ax.up, a_at.normal) }) {
                            if (Len(f0) < 0.2f) continue;
                            const V3 wf = Norm(f0 - wn * Dot(f0, wn), Norm(Cross(wn, { 0, 0, 1 }), { 1, 0, 0 }));
                            const M3 Rw = M3::FromCols(wn, wf, Cross(wn, wf)) * M3::FromCols(pn, pf, Cross(pn, pf)).T();
                            const V3 W = a_at.point - Rw * (hs->palmPoint * hsc);   // (the palm on her skin, as the contact lays it)
                            for (const auto& lf : plf) {
                                const HC::Field fd = HC::FieldOf(lf);
                                for (int i = 0; i < nh; ++i) deep = (std::min)(deep, fd(W + Rw * (hv[std::size_t(i)] * hsc), 3.0f));
                            }
                        }
                        return deep;
                    };
                    st.room = roomAt(aim);
                    if (st.room < -kRoomIn) {
                        const V3    out = side == 0 ? ax.right * -1.0f : ax.right;
                        SF::SkinHit w2 = aim;
                        float       went = 0.0f;
                        for (int step = 0; step < 24 && went < 12.0f * sc; ++step) {
                            // (its lower outer curve: facing out, not up - a hand there keeps the elbow low, the arm by her side)
                            if (step > 0 && Dot(w2.normal, out) > 0.6f && Dot(w2.normal, ax.up) < 0.15f && roomAt(w2) >= -kRoomIn) {
                                aim = w2, sideCup = true;
                                break;
                            }
                            const V3 t = HC::Tangent(out, w2.normal);
                            if (Len(t) < 0.15f) break;
                            const SF::SkinHit u = SF::NearestOf(her.layers, w2.point + Norm(t) * (0.75f * sc), 2.0f * sc, herSkip);
                            if (!u.ok || Len(u.point - w2.point) < 0.05f * sc) break;
                            went += Len(u.point - w2.point), w2 = u;
                        }
                        if (!sideCup) aim = hit;
                    }
                    if (aim.point.x != hit.point.x || aim.point.y != hit.point.y || aim.point.z != hit.point.z) {
                        st.underOf = HC::SpotOf(her.layers, aim), st.underAt = aim.point;
                        st.haveUnder = st.underOf.Ok(), st.underSide = sideCup;
                    }
                }
            } else st.haveUnder = false;
            // her throat held from behind her - the palm on the FRONT of her throat at the cursor's height on her neck,
            // facing it, the fingers on across it to her far side and the thumb on the near one (the way his arm comes: over her near
            // shoulder, the forearm along her collarbone) - wherever on her neck the cursor is
            if (useTm && behind == 2 && (region == Region::kThroat || region == Region::kNeck) && her.rig->Has(kNeck) && her.rig->Has(kHead) && rig.Has(SB(side, sUpperArm))) {
                const BodyAxes hx = AxesOf(*her.rig, false);
                const V3       a = her.rig->post.t[kNeck], b = her.rig->post.t[kHead];
                const V3       ln = Norm(b - a, hx.up);
                const V3       c = a + ln * std::clamp(Dot(hit.point - a, ln), Len(b - a) * 0.2f, Len(b - a) * 0.55f);   // (its middle, not under her jaw)
                const V3       fw = Norm(hx.fwd - ln * Dot(hx.fwd, ln), hx.fwd);
                const float    hsc = (std::max)(std::fabs(her.rig->post.s[kRoot]), 0.2f);
                const SF::SkinHit f = SF::OutermostAlong(her.layers, c, fw, 0.0f, 12.0f * hsc, herSkip);
                // (across her throat, away from his arm's side of her)
                const float lat = Dot(rig.post.t[SB(side, sUpperArm)] - a, hx.right);
                const V3    across = f.ok ? HC::Tangent(lat >= 0.0f ? hx.right * -1.0f : hx.right, f.normal) : V3{};
                // ... only where his arm can hold it so - its hand on the front of her throat (the palm facing it, the fingers across
                // it), its wrist there; his forearm from it along her collarbone, out over the top of her near shoulder; his elbow where his
                // upper arm from his shoulder meets that (no farther than his arm reaches); his wrist bent no more than 40 deg off his forearm's
                // line, the palm no more than 35 off square to it. Else the plain way from behind from the first frame (behindOff)
                bool ok = f.ok && Dot(f.normal, fw) > 0.3f && Len(across) > 0.3f && behindNear >= 0 && rig.Has(SB(side, sForearm)) && rig.Has(SB(side, sHand));
                if (ok) {
                    const V3    Tn = Norm(across);
                    const V3    S = rig.post.t[SB(side, sUpperArm)];
                    const float L1 = Len(rig.post.t[SB(side, sForearm)] - S), L2 = Len(rig.post.t[SB(side, sHand)] - rig.post.t[SB(side, sForearm)]);
                    const V3    pn = Norm(hs->palmNormal, { 0, -1, 0 }), pf = Norm(hs->fingerDir - pn * Dot(hs->fingerDir, pn), { 0, 0, 1 });
                    const V3    wn = f.normal * -1.0f, wf = Norm(Tn - wn * Dot(Tn, wn), Tn);
                    const M3    Rw = M3::FromCols(wn, wf, Cross(wn, wf)) * M3::FromCols(pn, pf, Cross(pn, pf)).T();
                    const V3    W = f.point + f.normal * a_as.clearance - Rw * (hs->palmPoint * (std::max)(std::fabs(rig.post.s[SB(side, sHand)]), 0.2f));
                    const V3    top = her.rig->post.t[SB(behindNear, sUpperArm)] + (behindNear == 0 ? hx.right * -1.0f : hx.right) * (2.0f * hsc) + hx.up * (2.0f * hsc);
                    elbowAt = W + Norm(top - W, hx.right) * L2;
                    const float d = Len(W - S);
                    ok = L1 > 1e-3f && L2 > 1e-3f && d < 0.97f * (L1 + L2) && d > std::fabs(L1 - L2) + 0.1f * L1;
                    if (ok) {
                        // (the elbow on the circle his upper arm and his forearm meet on, nearest that place)
                        const V3    u = Norm(W - S, hx.fwd);
                        const float ca = (L1 * L1 - L2 * L2 + d * d) / (2.0f * d);
                        const V3    C = S + u * ca;
                        const float rho = std::sqrt((std::max)(0.0f, L1 * L1 - ca * ca));
                        const V3    q = (elbowAt - C) - u * Dot(elbowAt - C, u);
                        const V3    E = C + Norm(q, hx.right) * rho;
                        const V3    fa = Norm(W - E, hx.right);
                        ok = Dot(fa, wf) > 0.766f && std::fabs(Dot(fa, wn)) < 0.574f && E.z <= top.z + 2.0f * hsc;
                        if (ok) elbowAt = E;
                    }
                }
                if (ok) {
                    aim = f, T = Norm(across), haveElbowAt = true;
                    elbowTop = (std::max)(her.rig->post.t[SB(behindNear, sUpperArm)].z + 3.0f * hsc, elbowAt.z + 1.0f * hsc);
                } else {
                    behind = 1, st.behindOff = true;
                    tmpl = TemplateFor(region, self, cross, rig.female, behind);
                }
            }
            // cupped from its outer side - the palm facing the breast, the fingers round its front: the forearm half turned
            // palm up (not wholly), the arm a little more out from her side; the elbow bent a little more than for the cup from below (the
            // breast's side lies nearer her shoulder than its underside)
            if (sideCup) {
                tmpl.elbow = 118.0f, tmpl.elbowHi = 135.0f;
                tmpl.pron = -25.0f, tmpl.pronLo = -65.0f, tmpl.pronHi = 15.0f;
                tmpl.raise = 16.0f, tmpl.raiseHi = 34.0f;
                tmpl.fwdLo = 0.0f, tmpl.fwdHi = 8.0f;
                tmpl.swivel = 45.0f, tmpl.swLo = 10.0f, tmpl.swHi = 100.0f;
            }
            Reach<N> R{ rig, a_an, side, *hs };
            R.goal = aim.point + aim.normal * a_as.clearance, R.normal = aim.normal, R.fingers = useTm ? Norm(HC::Tangent(T, aim.normal), T) : T;
            R.elbowTop = elbowTop, R.elbowAt = elbowAt, R.haveElbowAt = haveElbowAt;
            R.tm = useTm ? &tmpl : nullptr, R.self = self;
            R.base = CurrentValues(rig);
            for (std::uint8_t d : { kHipHeight, kHipForward }) R.base.v[d] = rig.dof[d].smooth;
            R.hips0 = { rig.dof[kHipHeight].smooth, rig.dof[kHipForward].smooth };
            R.hipsFwd = rig.kneelForward;
            // the solve's ranges - the arm's anatomical (VarsOf), the body's help capped about where it was when the
            // assistant took over (AssistSettings::caps; a hand on his own thigh: a little lean only)
            for (int k = 0; k < vars.n; ++k) {
                const std::size_t i = std::size_t(k);
                const int         d = vars.dof[i];
                if (k < vars.nArm0) continue;
                float cap = 1e9f;
                if (lean) cap = Deg(d == kSpineBend ? tmpl.bendHi : tmpl.sideHi);
                else if (a_as.caps) cap = a_an.dofs[d].height ? a_as.capHips * scMe : d == kSpineBend ? a_as.capBend : d == kSpineTwist ? a_as.capTwist : a_as.capSide;
                if (cap < 1e8f) {
                    const float r0 = std::clamp(st.ref.v[d], rig.lo[d], rig.hi[d]);
                    vars.lo[i] = (std::max)(vars.lo[i], r0 - cap), vars.hi[i] = (std::min)(vars.hi[i], r0 + cap);
                    if (!(vars.lo[i] <= vars.hi[i])) vars.lo[i] = vars.hi[i] = r0;
                }
                // LOCK RULE - a locked hand got into trouble under this drag: the body's help held where it rested well
                if (st.keepFreeze && st.keepHave) vars.lo[i] = vars.hi[i] = std::clamp(st.keepGood.v[d], rig.lo[d], rig.hi[d]);
            }
            R.vars = vars;
            // her capsules within his reach: round the way from his shoulder to the spot, and round his torso (the solve's every look)
            std::vector<Cap> mine, others;
            if (self) {   // his own body's (not his arms', not his hands'): what his reaching arm is kept out of
                if (a_as.selfCollide) SkinCapsules(me->layers, mine, SF::kCatArms);
                // ... and the partners' near the way from his shoulder to the spot (his arm never goes through her to reach himself)
                const V3 sh = rig.post.t[SB(side, sUpperArm)];
                for (const auto& k : caps)
                    if (SegSeg(k.a, k.b, sh, R.goal) < k.r + 28.0f * scMe || SegSeg(k.a, k.b, sh, rig.post.t[SB(side, sHand)]) < k.r + 28.0f * scMe) others.push_back(k);
                R.other = others;
            } else {
                const V3   sh = rig.post.t[SB(side, sUpperArm)];
                const bool torso = rig.Has(kPelvis) && rig.Has(kHead);
                const bool other = rig.Has(SB(1 - side, sUpperArm)) && rig.Has(SB(1 - side, sHand));   // (his other arm: the spine carries it)
                for (const auto& k : caps)
                    if (SegSeg(k.a, k.b, sh, R.goal) < k.r + 28.0f * scMe || (torso && SegSeg(k.a, k.b, rig.post.t[kPelvis], rig.post.t[kHead]) < k.r + 22.0f * scMe) ||
                        (other && SegSeg(k.a, k.b, rig.post.t[SB(1 - side, sUpperArm)], rig.post.t[SB(1 - side, sHand)]) < k.r + 15.0f * scMe))
                        mine.push_back(k);
            }
            R.her = mine;
            // the hand's probes (its fingertips, its palm's first, middle and last), in its space, and her real skin's offset from the
            // spot's plane where each lies now (within reach of her skin; else the plane alone)
            {
                const HC::Frame Fp = HC::FrameOf(rig.post, SB(side, sHand));
                HC::LayerField  lf{ her.layers, herSkip };
                const HC::Field fd = HC::FieldOf(lf);
                hit = aim;   // (the probes' plane: where the palm goes)
                R.spot = hit.point;
                // only a palm near its goal already (the bias is read where the hand is: far off the spot - on
                // her hip, the spot her throat - its offsets belong to another part of her and would hold the hand where it is)
                const bool palmNear = Len(Fp.At(hs->palmPoint) - R.goal) < 4.0f;
                auto add = [&](const V3& q) {   // (a probe not near her skin now: nothing kept it from - its way there is free)
                    if (!palmNear || R.nProbe >= Reach<N>::kHandProbes) return;
                    const float real = fd(q, 3.0f), plane = Dot(q - hit.point, hit.normal);
                    if (!(real < 2.5f)) return;
                    R.probeLocal[std::size_t(R.nProbe)] = Fp.Local(q);
                    R.probeBias[std::size_t(R.nProbe)] = real - plane;
                    ++R.nProbe;
                };
                for (int f = 1; f < 5; ++f) {   // (each finger's tip and its middle pad)
                    V3        pads[4];
                    const int n = HC::FingerPadsWorld(rig.post, side, f, *hs, pads);
                    if (n > 0) add(pads[n - 1]);
                    if (n > 2) add(pads[1]);
                }
                if (hs->nPalm > 0)
                    for (int i : { 0, hs->nPalm / 2, hs->nPalm - 1 }) add(Fp.At(hs->palm[std::size_t(i)]));
                // the keep-out's hand samples (its palm's middle and ends, its index and little fingertips, the middle
                // finger's middle pad) - in its space
                if (a_as.keepOut) {
                    auto put = [&](const V3& q) {
                        if (R.nHand < Reach<N>::kHandSamples) R.handLocal[std::size_t(R.nHand++)] = Fp.Local(q);
                    };
                    if (hs->nPalm > 0)
                        for (int i : { hs->nPalm / 2, 0, hs->nPalm - 1 }) put(Fp.At(hs->palm[std::size_t(i)]));
                    for (int f : { 1, 4 }) {
                        V3        pads[4];
                        const int n = HC::FingerPadsWorld(rig.post, side, f, *hs, pads);
                        if (n > 0) put(pads[n - 1]);
                    }
                    {
                        V3        pads[4];
                        const int n = HC::FingerPadsWorld(rig.post, side, 2, *hs, pads);
                        if (n > 1) put(pads[1]);
                    }
                    // a hand on his own body: its back's (first, middle, last) and its index, middle and little fingertips, against
                    // a partner's skin (Reach::planeO)
                    if (self) {
                        if (hs->nBack > 0)
                            for (int i : { 0, hs->nBack / 2, hs->nBack - 1 }) R.otherLocal[std::size_t(R.nOther++)] = hs->back[std::size_t(i)];
                        for (int f : { 1, 2, 4 }) {
                            V3        pads[4];
                            const int n = HC::FingerPadsWorld(rig.post, side, f, *hs, pads);
                            if (n > 0 && R.nOther < Reach<N>::kOtherSamples) R.otherLocal[std::size_t(R.nOther++)] = Fp.Local(pads[n - 1]);
                        }
                    }
                }
            }
            R.radii = radii;
            // the keep-out's skins - his own (the reaching arm: never his reaching arm's own skin; his hands; an arm of his
            // whose hand rests on someone), and what the hand reaches for (hers; his own for a hand on his own body)
            if (a_as.keepOut) {
                if (meReady && (a_as.keepOutParts & 1)) R.ownLayers = me->layers, R.ownSkip = HC::OwnSkip(skipOf(*me), side);
                if ((self ? meReady : ready[hitP]) && (a_as.keepOutParts & 2)) R.herLayers = her.layers, R.herSkip = self ? HC::OwnSkip(skipOf(*me), side) : herSkip;
                // a hand on his own body - the partner nearest the spot (her skin read round his hands)
                if (self && (a_as.keepOutParts & 2)) {
                    float best = 1e9f;
                    for (std::size_t p = 0; p < close.size(); ++p) {
                        if (!ready[p]) continue;
                        for (int b = 0; b < kBoneCount; ++b)
                            if (close[p]->rig->Has(b) && close[p]->rig->alive[b] && Len(close[p]->rig->post.t[b] - aim.point) < best)
                                best = Len(close[p]->rig->post.t[b] - aim.point), R.otherLayers = close[p]->layers, R.otherSkip = skipOf(*close[p]);
                    }
                }
            }
            float x[kMaxVars]{};
            for (int k = 0; k < vars.n; ++k) {
                const int d = vars.dof[std::size_t(k)];
                R.ref[std::size_t(k)] = std::clamp(st.ref.v[d], rig.lo[d], rig.hi[d]);
                // warm: the targets it wrote (where it was going), else his values now. By movement - the solve's movements
                // differ between a partner's spot and his own body's
                const auto& ds = rig.dof[d];
                int         j = -1;
                for (int i = 0; i < st.xN && st.haveX; ++i)
                    if (st.xDof[std::size_t(i)] == d) j = i;
                x[k] = std::clamp(j >= 0 ? st.x[std::size_t(j)] : (ds.held ? ds.target : ds.smooth), vars.lo[std::size_t(k)], vars.hi[std::size_t(k)]);
            }
            float ref[kMaxVars];
            for (int k = 0; k < vars.n; ++k) ref[k] = std::clamp(R.ref[std::size_t(k)], vars.lo[std::size_t(k)], vars.hi[std::size_t(k)]);
            R.Depths(ref, R.depth0);   // (what of him is in her at the pose it is drawn toward: the animation's, not the solve's to undo)
            // LOCK RULE - the locked hands kept on their spots: a spot on him carried in its bone as the solve's pose
            // lays it (from his values now), each one's distance as the frame starts
            if (!keeps.empty()) {
                float now[kMaxVars];
                for (int k = 0; k < vars.n; ++k) now[k] = std::clamp(rig.dof[vars.dof[std::size_t(k)]].smooth, vars.lo[std::size_t(k)], vars.hi[std::size_t(k)]);
                Snap s0;
                V3   sh0;
                R.Pose(now, s0, sh0);
                for (const auto& k : keeps) {
                    if (R.nKeep >= kMaxKeeps) break;
                    KeepHand kh = k;
                    if (kh.anchor >= 0) {
                        // (the spot, the hand and the capsules near it on the solve's own pose: its bones as it lays them)
                        kh.local = HC::FrameOf(s0, kh.anchor).Local(kh.world);
                        const HC::Frame Ap = HC::FrameOf(rig.post, kh.anchor), A0 = HC::FrameOf(s0, kh.anchor);
                        kh.nLocal = A0.LocalDir(Ap.Dir(kh.nLocal));
                        for (int i = 0; i < 4; ++i)
                            if (const int b = kh.turnBone[std::size_t(i)]; b >= 0) kh.turnLocal[std::size_t(i)] = HC::FrameOf(s0, b).LocalDir(HC::FrameOf(rig.post, b).Dir(kh.turnLocal[std::size_t(i)]));
                        for (int i = 0; i < kh.nHand; ++i) kh.hand[std::size_t(i)] = A0.Local(Ap.At(kh.hand[std::size_t(i)]));
                        for (auto& c : kh.caps) {
                            const HC::Frame Bp = HC::FrameOf(rig.post, c.bone), B0 = HC::FrameOf(s0, c.bone);
                            c.a = B0.Local(Bp.At(c.a)), c.b = B0.Local(Bp.At(c.b));
                        }
                        // (its fold as the drag began, not as this frame begins - a frame's allowance each frame would let an arm creep in)
                        kh.fold0 = (std::min)(KeepFold(kh, s0, sh0), k.fold0);
                    }
                    const V3 S = kh.ownerMoves ? s0.t[SB(kh.side, sUpperArm)] + sh0 : kh.shoulder;
                    kh.start = Len(kh.world - S);
                    R.keep[std::size_t(R.nKeep++)] = kh;
                }
            }
            // the keep-out's depths as the assistant took over (only what the reach adds counts) - read once a spot
            if (a_as.keepOut && (!R.ownLayers.empty() || !R.herLayers.empty() || !R.otherLayers.empty())) {
                if (!st.haveKeepRef) {
                    R.Planes(ref, nullptr);
                    for (int i = 0; i < Reach<N>::kArmSamples + Reach<N>::kHandSamples; ++i) {
                        const auto& p = R.plane[std::size_t(i)];
                        st.keepRef[std::size_t(i)] = p.on ? p.d : 9.0f;
                    }
                    for (int i = 0; i < Reach<N>::kOtherSamples; ++i) {
                        const auto& p = R.planeO[std::size_t(i)];
                        st.keepRef[std::size_t(Reach<N>::kArmSamples + Reach<N>::kHandSamples + i)] = p.on ? p.d : 9.0f;
                    }
                    st.haveKeepRef = true;
                }
                R.Planes(x, st.keepRef.data());
            }
            // a hand on his own body is drawn by its template more than by the arm the animation had (it comes from
            // anywhere: a hip, his back); and a new spot starts from the template's own arm too - solved with nothing kept out of
            // anything - where the whole cost likes it better than the arm as it is (a hand on his hip brought to his breast goes
            // round in front of him, it doesn't fold back through him)
            R.refScale = self ? 0.4f : 1.0f;
            if (useTm) {
                // (two more starts: the template's own; the plain reach's - the template's pulls left out - from the arm as it is: a spot
                // only a way round a wall of the template reaches - his hand round her neck from behind - is reached that way, the
                // template's pulls then work from there. Each a few steps of the whole cost too - what keeps him out of her, out of his
                // own body - then the one the whole cost likes best of them and the arm as it is. A new part of her, or the
                // spot moved 2.5 units, starts them again; spread over frames within the solve's time - AssistSettings::amortize)
                if (!same || !st.haveX || Len(aim.point - st.seedAt) > 2.5f * scMe || st.seedRegion != region || st.seedBehind != behind)
                    st.seedNext = 0, st.seedStarve = 0, st.seedAt = aim.point, st.seedRegion = region, st.seeded = false, st.seedCost = { 0.0f, 0.0f, 0.0f },
                    st.seedBehind = behind;
                if (st.seedNext < 2) {
                    const bool  planes = a_as.keepOut && (!R.ownLayers.empty() || !R.herLayers.empty() || !R.otherLayers.empty());
                    float       rr[Reach<N>::kRes];
                    int         m1 = 0;
                    float       cw = R.Cost(x, rr, m1);
                    const float exw = (std::max)(R.excess, Reach<N>::kBodyIn), eaw = (std::max)(R.excessArm, Reach<N>::kArmIn), ekw = R.excessKeep;
                    st.seedCost[0] = cw;
                    int ran = 0;
                    while (st.seedNext < 2) {
                        // (amortized: one start a frame, and only while the frame's time leaves it room - or once kStarve frames went
                        // without one; else both now, each within its share of the solve's time)
                        if (a_as.amortize) {
                            const double el = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
                            if (ran > 0) break;
                            // (never forced into a frame already past twice the solve's time)
                            if (st.seedMs > 0.0f && el + double(st.seedMs) > 0.6 * double(a_as.budgetMs) && (st.seedStarve < kStarve || el > 2.0 * double(a_as.budgetMs))) {
                                ++st.seedStarve;
                                break;
                            }
                        }
                        st.seedStarve = 0;
                        const auto ts = Clock::now();
                        float      xs[kMaxVars];
                        // (the template's own from the arm the solve has; the plain reach's from the arm as it is drawn)
                        for (int k = 0; k < vars.n; ++k)
                            xs[k] = st.seedNext == 0 ? x[k] : std::clamp(rig.dof[vars.dof[std::size_t(k)]].smooth, vars.lo[std::size_t(k)], vars.hi[std::size_t(k)]);
                        int          dn = 0;
                        float        ms = 0.0f;
                        // (a start's own time: amortized, as much of the solve's time a frame as it gives the reach itself - its steps
                        // stop there, the next frames' warm solve goes on from what it found)
                        const double share = (std::max)(double(a_as.budgetMs), 0.3) * (a_as.amortize ? 1.0 : 0.5);
                        if (st.seedNext == 0) {
                            R.Seed(xs, tmpl.way == Way::kArm && behind != 2 ? arrive : R.fingers);   // (a throat held from behind: across it)
                            R.seeding = true;
                            R.Solve(xs, kSeedIterations, share * 0.6, dn, &ms);
                            R.seeding = false;
                        } else {
                            R.tm = nullptr;
                            R.Solve(xs, kSeedIterations, share * 0.6, dn, &ms);
                            R.tm = &tmpl;
                        }
                        // (each start a few steps of the whole cost - the keep-out's planes read again where it lies - before it is compared)
                        if (planes) R.Planes(xs, st.keepRef.data());
                        R.Solve(xs, kSettleIterations, share * 0.4, dn, &ms);
                        // (a start that takes him further into her than the arm as it is - past the solve's own bounds - is none: the arm
                        // would swing through her on its way there; nor one that takes a locked hand's shoulder further past its reach)
                        const float c = R.Cost(xs, rr, m1);
                        const bool  fits = R.excess <= exw + 1e-4f && R.excessArm <= eaw + 1e-4f && R.excessKeep <= ekw + 1e-4f;
                        st.seedCost[std::size_t(1 + st.seedNext)] = c;
                        if (fits && c < cw) {
                            for (int k = 0; k < vars.n; ++k) x[k] = xs[k];
                            cw = c;
                            if (st.seedNext == 0) st.seeded = true;
                        }
                        const float took = float(std::chrono::duration<double, std::milli>(Clock::now() - ts).count());
                        st.seedMs = st.seedMs > 0.0f ? st.seedMs + (took - st.seedMs) * 0.3f : took;
                        st.seedFrameMs += took;   // (the frame's starts' time: State::seedFrameMs)
                        ++st.seedNext, ++ran;
                        if (planes) R.Planes(x, st.keepRef.data());
                    }
                }
            }
            const double left = a_as.budgetMs - std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
            int          done = 0;
            float        miss = 0.0f;
            st.cost = R.Solve(x, a_as.iterations, (std::max)(left, 0.05), done, &miss);
            st.iterations = done, st.evals += R.evals, st.miss = miss, st.planes = R.planeReads;
            for (int k = 0; k < vars.n; ++k) st.x[std::size_t(k)] = x[k], st.xDof[std::size_t(k)] = vars.dof[std::size_t(k)];
            st.xN = vars.n;
            st.haveX = true;
            // the targets, toward what it found at its rates (the user sees it move him there) - never a movement the user locked (VarsOf
            // left them out; the dragged arm's own are the user's)
            for (int k = 0; k < vars.n; ++k) {
                const int   d = vars.dof[std::size_t(k)];
                auto&       ds = rig.dof[d];
                const float from = ds.held ? ds.target : ds.smooth;
                const float most = vars.rate[std::size_t(k)] * (std::max)(dt, 1e-3f);
                const float to = std::clamp(from + std::clamp(x[k] - from, -most, most), rig.lo[d], rig.hi[d]);
                if (!std::isfinite(to)) continue;
                if (!ds.held) ds.target = ds.smooth;
                ds.held = ds.touched = true;
                ds.target = to;
                res.held.set(std::size_t(d));
            }
            // the hand on its way relaxes into its natural shape (HS: the animation's fist, a finger bent back - gone);
            // resting on her, the contact keeps it so and its grips close it from there
            if (useTm && rig.dofLive[HS(side)] && !rig.dof[HS(side)].locked) {
                auto&       ds = rig.dof[HS(side)];
                const float from = ds.held ? ds.target : ds.smooth;
                if (!ds.held) ds.target = ds.smooth;
                ds.held = ds.touched = true;
                ds.target = std::clamp(from + kShapeRate * (std::max)(dt, 1e-3f), rig.lo[HS(side)], (std::min)(rig.hi[HS(side)], 1.0f));
                res.held.set(HS(side));
            }
            // his head turns toward the spot - not where it is near her already (a turn could take it into her)
            if (self) {
                // his own head, his own hand on it: it leans a little into the hand (toward the hand's side; a hand on top
                // of it: a little forward) - the template's lean, no more
                if (useTm && tmpl.lean > 0.0f) SelfLean(rig, region, side, Deg(tmpl.lean), a_as, dt, res.held, st.ref);
            } else {
                V3    a, b;
                float rad = 0.0f;
                if (!detail::SegEnds(rig, rig.post, gHead, radii, a, b, rad) || detail::CapDepth(a, b, rad + 3.0f, caps) <= 0.0f) Look(rig, a_an, hit.point, a_as, dt, res.held, &st.ref);
            }
            res.engaged = true, res.side = side;
            // the hand contact: asked to take hold of her once the palm the user's layer draws is there, facing her (not on its way: a
            // palm passing through her on its way would take hold where it passes); re-armed where it is asked anew. Within
            // takeMiss x his scale of its goal, facing her takeFacing
            auto&           c = (*me->contacts)[std::size_t(side)];
            const HC::Frame Fu = HC::FrameOf(rig.post, SB(side, sHand));
            const float     facing = -Dot(Norm(Fu.Dir(hs->palmNormal), { 0, 0, 1 }), hit.normal);
            // (her throat held from behind - a hold only with its palm on the front of her throat, facing it within 35 deg)
            const bool      there = Len(Fu.At(hs->palmPoint) - R.goal) < a_as.takeMiss * scMe && facing > (behind == 2 ? (std::max)(a_as.takeFacing, 0.82f) : a_as.takeFacing);
            // ... given up on this spot when its palm hasn't come to face her throat (within 40 deg) once the reach had 0.4 s: the
            // plain way from behind from the next frame (behindOff) - never the back of a hand on her throat
            if (behind == 2 && st.frames >= 24 && !c.Placed() && facing < 0.766f) st.behindOff = true;
            if (there || c.Placed()) {
                c.assistPartner = her.id;
                if (Len(hit.point - st.armedAt) > 3.0f) c.armed = true, st.armedAt = hit.point, st.armMiss = miss;
                // ... and asked again where its last try couldn't reach her, once the reach has come much nearer since (half as far
                // off, within half a unit: a reach still settling when the contact first tried - the game's time a frame)
                else if (!c.Placed() && !c.armed && miss < 0.5f * st.armMiss && miss < 0.5f * scMe) c.armed = true, st.armMiss = miss;
            }
            ++st.frames;
            st.heldFor += dt;
            // told once a spot: when it has settled (or tried a while). Once it got there or the cursor stayed on
            // that part of her 0.3 s (a sweep over her tells nothing), and once a drag for each part of her
            const std::uint64_t key = (std::uint64_t(her.id) << 8) | std::uint64_t(region);
            if (!st.told)
                for (int i = 0; i < st.nTold; ++i)
                    if (st.toldKeys[std::size_t(i)] == key) st.told = true;
            if (!st.told && (st.heldFor >= 0.3f || miss < 0.15f) && a_events) {
                if (st.nTold < int(st.toldKeys.size())) st.toldKeys[std::size_t(st.nTold++)] = key;
                Event e;
                e.owner = me->id, e.partner = her.id, e.side = std::uint8_t(side), e.region = region, e.grip = grip, e.miss = miss, e.frames = st.frames;
                e.female = rig.female;
                for (int k = 0; k < vars.n; ++k) {
                    const int   d = vars.dof[std::size_t(k)];
                    const float dv = x[k] - R.ref[std::size_t(k)];
                    if (d == kSpineBend) e.leanDeg = ToDeg(dv);
                    else if (d == kSpineTwist) e.turnDeg = ToDeg(dv);
                    else if (d == kSpineSide) e.bendDeg = ToDeg(dv);
                    else if (d == kHipForward) e.hipsForward = dv;
                    else if (d == kHipHeight) e.hipsUp = dv;
                }
                a_events->push_back(e);
                st.told = true;
            }
        } else {
            st.active = false, st.mesh = HC::MeshSpot{};
        }
        // the aim's marker - the spot held, on screen
        if (st.active && res.engaged) {
            V2    sp;
            float z = 0.0f;
            if (a_proj.project && a_proj.project(st.spot, sp, z) && z > 0.0f) res.marker = true, res.markerPx = sp;
        }

        // ---- bodies block each other: the drag's movements (the assistant's own are kept out of her by its solve - his arm, his
        // torso, his head, its hand's probes near her skin - and its hand by the contact: a frame it holds the hand cuts nothing here,
        // and the next plain frame starts from where it left him). His own body too (selfBlock), and the locked hands
        // kept on their spots (LOCK RULE) - with the block off as well
        if (res.engaged) st.block.have = false;
        // LOCK RULE - the locked hands this drag can move (movedBy, above): their spots slip only past HandContact::kKeepLead
        // while it goes on (keepLead)
        for (const auto& k : keeps)
            for (auto& b : a_scene)
                if (b.id == k.owner && b.contacts)
                    if (auto& c = (*b.contacts)[std::size_t(k.side)]; movedBy(k, c)) c.keepLead = true;
        if ((a_as.block || !keeps.empty()) && !res.engaged) {
            std::vector<HC::LayerField> lfs;
            std::vector<HC::Field>      fields;
            std::vector<Cap>            nearCaps;
            if (a_as.block) {
                lfs.reserve(close.size());
                for (std::size_t p = 0; p < close.size(); ++p)
                    if (ready[p]) lfs.push_back({ close[p]->layers, skipOf(*close[p]) });
                for (const auto& lf : lfs) fields.push_back(HC::FieldOf(lf));
            }
            std::array<const HC::HandShape*, 2> shapes{};
            for (int s = 0; s < 2; ++s) {
                const HC::HandShape* h = me->shape[std::size_t(s)];
                if ((!h || !h->ok) && me->contacts && (*me->contacts)[std::size_t(s)].haveAuthored) h = &(*me->contacts)[std::size_t(s)].authored;
                shapes[std::size_t(s)] = h && h->ok ? h : nullptr;
            }
            // (LOCK RULE - what the block cuts is the user's own: the drag's movements, the wheel's; never another one
            // the user locked)
            std::bitset<kDofCount> dofs = a_drag.dofs;
            for (int d = 0; d < kDofCount; ++d)
                if (rig.dof[d].held && (!rig.dof[d].locked || a_drag.dofs.test(std::size_t(d)))) dofs.set(std::size_t(d));
            // a hand the drag's movements don't move adds nothing (its probes not read), and her capsules near his
            // body alone (as drawn, and as the animation lays him: what the drag can reach this frame)
            const std::array<bool, 2> skipHand{ !detail::MovesHand(dofs, 0), !detail::MovesHand(dofs, 1) };
            if (a_as.block) {
                std::vector<std::array<V3, 2>> segs;
                std::vector<float>             segR;
                for (const Snap* s : { &rig.post, &rig.pre, &rig.raw })
                    for (int g = 0; g < kSegs; ++g) {
                        V3    a, b;
                        float r = 0.0f;
                        if (detail::SegEnds(rig, *s, g, radii, a, b, r)) segs.push_back({ a, b }), segR.push_back(r);
                    }
                for (const auto& k : caps)
                    for (std::size_t i = 0; i < segs.size(); ++i)
                        if (SegSeg(k.a, k.b, segs[i][0], segs[i][1]) < k.r + segR[i] + 12.0f * scMe) {
                            nearCaps.push_back(k);
                            break;
                        }
            }
            // his own body (AssistSettings::selfBlock) - his skin's capsules but those the drag moves and his arms', against
            // his limbs the drag moves
            detail::OwnBody own;
            if (ownBlock && meReady) {
                std::vector<std::uint8_t> bones;
                std::vector<Cap>          all;
                SkinCapsules(me->layers, all, SF::kCatArms, &bones);
                std::bitset<kBoneCount> moved;   // (the bones the drag's movements turn: below each joint they act on)
                std::bitset<kBoneCount> limb;    // ... of them those a limb's own movement turns (an arm, a leg dragged)
                for (int d = 0; d < kDofCount; ++d) {
                    if (!dofs.test(std::size_t(d))) continue;
                    const auto& def = a_an.dofs[d];
                    if (def.height) {
                        for (int b = 0; b < kBoneCount; ++b)
                            if (rig.Has(b) && (rig.sub[kPelvis][b] || (b >= kSideBase && (b - kSideBase) % kPerSide >= sThigh && (b - kSideBase) % kPerSide <= sToe))) moved.set(std::size_t(b));
                        continue;
                    }
                    auto turn = [&](int j) {
                        if (j < 0 || j >= kBoneCount) return;
                        for (int b = 0; b < kBoneCount; ++b)
                            if (rig.sub[j][b]) moved.set(std::size_t(b)), limb.set(std::size_t(b), limb.test(std::size_t(b)) || j >= kSideBase);
                    };
                    for (int i = 0; i < def.nparts; ++i) turn(def.parts[i].joint);
                    if (def.ball >= 0) turn(a_an.balls[std::size_t(def.ball)].joint);
                }
                for (std::size_t i = 0; i < all.size(); ++i)
                    if (bones[i] >= kBoneCount || !moved.test(bones[i])) own.caps.push_back(all[i]);
                // (a limb a spine's or the hips' drag only carries along is no limb dragged into his body - the arms following a
                // lean, the legs a kneel: the block keeps an arm or a leg the user drags out of his own body, not the body's own bend)
                for (int g = gSideBase; g < kSegs; ++g) {
                    const SegDef sd = SegOf(g);
                    own.moves[std::size_t(g)] = sd.a < kBoneCount && limb.test(sd.a) && SegKind(g) != gHand;
                }
            }
            // LOCK RULE on the very contact - each locked hand the drag keeps: its palm as the contact's next solve would
            // lay it on the pose the drag leaves (HC::KeepMiss: its own arm's solve onto its spot as that pose carries it) - no further off
            // its spot than the values let through so far leave it (kHoldSlack more, kHoldMiss at least): the drag is held back there
            // (the spot as the drag began - a spot slipping under a palm its arm can't keep on it hides nothing - and what it may: read at
            // the drag's first frame, kept for the rest of it: KeepHand::holdAllow)
            struct Held
            {
                const HC::HandContact* c = nullptr;
                const HC::HandShape*   hs = nullptr;
                const Rig<N>*          owner = nullptr;   // (the dragged one: its values are the pose's)
                const Rig<N>*          on = nullptr;      // whose skin it rests on (the dragged one: the pose's)
                int                    side = 0;
                Values                 vals{};            // its owner's values (another than the dragged one: as he is)
                V3                     u, n{ 0, 0, 1 }, f{ 0, 1, 0 };   // its spot as the drag began (its bone's space)
                float                  allow = -1.0f;
                KeepHand*              base = nullptr;   // (where what it may is kept)
                float                  now = 0.0f;       // (its miss on the values let through so far, this frame: kHoldBase)
            };
            std::vector<Held> held;
            for (const auto& k : keeps) {
                const Body<N>* o = nullptr;
                for (const auto& b : a_scene)
                    if (b.id == k.owner && b.rig && b.contacts) o = &b;
                if (!o) continue;
                const HC::HandContact& c = (*o->contacts)[std::size_t(k.side)];
                if (!c.locked || c.phase != HC::Phase::kPlaced || c.anchor >= kBoneCount) continue;
                // (only a hand these movements can move - its spot's bone on the dragged one, or its own arm, his: a drag that can't
                // touch it is let through as with nothing locked, and pays nothing)
                if (!(k.owner == me->id ? turned.test(std::size_t(SB(k.side, sHand))) : false) && !(c.partner == me->id && turned.test(std::size_t(c.anchor)))) continue;
                const HC::HandShape* h = o->shape[std::size_t(k.side)] && o->shape[std::size_t(k.side)]->ok ? o->shape[std::size_t(k.side)] : c.haveAuthored && c.authored.ok ? &c.authored : nullptr;
                const Body<N>*       q = nullptr;
                for (const auto& b : a_scene)
                    if (b.id == c.partner && b.rig) q = &b;
                if (!h || !q || !q->rig->Has(c.anchor) || !o->rig->Has(SB(k.side, sHand))) continue;
                Held e;
                e.c = &c, e.hs = h, e.owner = o->rig, e.on = q->rig, e.side = k.side, e.vals = CurrentValues(*o->rig);
                e.u = c.u, e.n = c.n, e.f = c.f;
                for (auto& b : st.keepBase)
                    if (b.owner == k.owner && b.side == k.side && b.spotBone == int(c.anchor)) e.u = b.u0, e.n = b.nu0, e.f = b.f0, e.allow = b.holdAllow, e.base = &b;
                held.push_back(e);
            }
            HoldFn hold;
            if (!held.empty())
                hold = [&](const Values& v, const Snap& s, int a_mode) {
                    float worst = -1e9f;
                    for (auto& e : held) {
                        if (a_mode == kHoldAllow && e.allow >= 0.0f) continue;   // (read once a drag)
                        const HC::Frame F = HC::FrameOf(e.on == &rig ? s : e.on->post, e.c->anchor);
                        const float     miss = HC::KeepMiss(*e.owner, a_an, e.side, *e.c, *e.hs, e.owner == &rig ? v : e.vals, F.At(e.u), F.Dir(e.n), F.Dir(e.f),
                                F.Dir(e.c->t1), HC::ContactSettings{}, dt);
                        if (a_mode == kHoldAllow) {
                            e.allow = (std::max)(miss + kHoldSlack, kHoldMiss);
                            if (e.base) e.base->holdAllow = e.allow;
                        } else if (a_mode == kHoldBase) e.now = miss;
                        else {
                            // (what the step adds to it, against the room its palm has as the contact last laid it - a palm already past what it
                            // may gets no step that takes it further: her animation's own drift is no step of the drag's)
                            const float seen = std::isfinite(e.c->palmMiss) ? e.c->palmMiss : e.allow;
                            worst = (std::max)(worst, (miss - e.now) - (std::max)(e.allow - seen, 0.0f) - 1e-4f);
                        }
                    }
                    return a_mode == kHoldStep ? worst : 0.0f;
                };
            // LOCK RULE as the hand contact saw it at its last pass (keepTrouble, above): the drag held back to the values
            // every locked hand last rested well with (the block's own look ahead holds back what its reach, its skin's turn and a fold
            // over it say; this, what no look ahead sees)
            if (keepTrouble && st.keepHave && dofs.any()) {
                bool changed = false;
                for (int d = 0; d < kDofCount; ++d) {
                    if (!dofs.test(std::size_t(d))) continue;
                    auto&       ds = rig.dof[d];
                    const float v = std::clamp(st.keepGood.v[d], rig.lo[d], rig.hi[d]);
                    if (ds.target == v && (a_an.dofs[d].height || ds.smooth == v)) continue;
                    ds.target = v;
                    if (!a_an.dofs[d].height) ds.smooth = v, ds.vel = 0.0f;
                    changed = true;
                }
                if (changed) {
                    rig.valsA = CurrentValues(rig);
                    rig.post = rig.pre;
                    rig.nOpsA = ComputeOps(rig, a_an, rig.valsA, rig.post, &rig.opsA);
                    rig.haveA = true;
                    st.block.good = rig.valsA;
                    ++st.cuts;
                }
            } else if (dofs.any() && Block(rig, a_an, dofs, radii, nearCaps, fields, shapes, skipHand, a_as, me->id, st.block, &st.evals, own.caps.empty() ? nullptr : &own, keeps,
                                       held.empty() ? nullptr : &hold, std::any_of(held.begin(), held.end(), [](const Held& e) { return e.allow < 0.0f; })))
                ++st.cuts;
            // (whether the drag's values this frame are the good ones - trouble the next frame sees then is not the drag's)
            st.keepAtGood = false;
            if (st.keepHave && dofs.any()) {
                const Values now = CurrentValues(rig);
                st.keepAtGood = true;
                for (int d = 0; d < kDofCount && st.keepAtGood; ++d)
                    if (dofs.test(std::size_t(d))) st.keepAtGood = std::fabs((a_an.dofs[d].height ? rig.dof[d].target : now.v[d]) - st.keepGood.v[d]) < 1e-4f;
            }
        } else st.keepAtGood = false;
        // (the values this frame leaves him with: the ones the contact's next pass sees - LOCK RULE's last good ones if it
        // finds every locked hand resting well)
        st.keepLast = CurrentValues(rig), st.keepHaveLast = true;
        for (std::uint8_t d : { kHipHeight, kHipForward }) st.keepLast.v[d] = rig.dof[d].target;
        st.ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        return res;
    }
}
