// Fabulous Poser: a posed hand resting on someone's skin - the hand contact.
//
// A hand the user poses (its hand, forearm or upper-arm point dragged or wheeled, or its hand point locked) that is asked to take
// hold of someone (ContactSettings::trigger, below) is laid onto what is there, as a hand would be:
//   flat      on a belly, a back, a chest (under the hand the skin bends less than a radius of 12)
//   wrap      around a neck, a thigh, an arm, a waist (it bends one way: the fingers go around, the thumb to the far side)
//   cup       on the side of a butt, a breast, a hip (it bends both ways: the fingers close on it, spread a little)
//   concave   in a hollow (laid flat-ish, the fingers barely close)
// Each finger closes until it touches; nothing of the hand goes into the skin past its tolerance. The spot it rests on is
// kept in the bone of hers it moves with, so the hand rides her motion with no lag: it is solved again every frame. (The
// spot is on her mesh itself - a triangle and the weights in it, skinned every frame as her skin is: her morphs, her bones, the
// skin's own slide over them. It never moves but under the user's drag, by a slip under a palm the arm can't keep on it - over
// her skin, to within a hair of the palm, at most kSlipMost - and back to where it was put once the arm can follow)
// A palm that lies on her (flat, in a hollow, cupped) rests all its palm probes on her skin, not only its middle
// (ArmTarget::rest); the thumb has a spread of its own (Anatomy.h TD) - laid back beside the index on flat skin, out round a
// limb's far side; on a curve the fingers grab (they press a little, and close on while more of them comes to rest along it);
// the thumb's and the fingers' sides are probed too; and the weight's rise draws the hand on a path, not a mix of two arms.
//
// How a frame goes (main.cpp, between the engine's two halves - PoseEngine.h):
//   PostFrameA, everyone: post = the user's pose (where each hand would be without a contact)
//   ContactPass: for each posed hand near someone - her skin within its reach (Surface.h, on her post), the spot (her
//     bone, in its space), the arm's 7 movements solved onto it (projected Levenberg-Marquardt inside this frame's ranges,
//     drawn toward the user's own pose), each finger's grip, and how much of all that is drawn: Rig::hand
//   PostFrameB, everyone: drawn with it (DrawnValues)
// The user's own values are never touched, but for a lock: locking a placed hand bakes its arm, grips and spread into the
// user's locked pose (Bake), so a profile keeps it and it stays if the contact is ever lost. A hand that isn't locked lets
// go when the user does: its weight eases back as every point does. Only a lock the user asks for while the hand rests bakes
// it (an arm locked before it took hold is no lock of this hand), and unlocking it puts back exactly the locks the user had
// before. A baked hand rides her as well as its arm can and lets go only once she is out of its reach: its grips let go then,
// its arm stays as locked until the user unlocks it, and it takes hold of her again when she is back.
//
// The arm is solved against a smooth stand-in for the skin under the hand (a plane, a limb's cylinder, a cup's sphere: the
// curvature at the spot) and checked against the real skin every frame: each probe of the hand (the palm, its back, the
// fingers' pads at their straightest) carries the real skin's offset from the stand-in into the next solve, and a probe
// still in too deep lifts the hand. The fingers close on the real skin.
//
// The hand's probes come from the owner's own hand mesh (HandShapeOf: its palm, its back and each finger joint's pad, in
// those bones' spaces) or, without one, from round numbers of our own laid on the hand's own bones (AuthoredHand).
// What makes a posed hand take hold is ContactSettings::trigger - in the game the posing assistant's ask alone
// (Assist.h: the cursor on her says where; the hand takes hold once the whole body has brought its palm there), or nothing with
// the assistant off; trigger 0 is the contact's own way: a palm passing by her skin (within engage, toward it) or through it.
// No game types in here: it works on plain skeleton and mesh data only.
#pragma once

#include "PoseEngine.h"
#include "Surface.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace SP::Hands
{
    namespace SF = SP::Surface;

    // ------------------------------------------------------------------------------------------------ settings
    struct ContactSettings
    {
        bool  enabled = true;          // the MCM's "Hands rest on skin"
        float press = 0.2f;            // the palm rests this far into the skin (a touch, not a gap)
        float tolerance = 0.25f;       // a probe may sink this far before the solve pushes it out
        // ... and a finger this far (Grasp: kept, opened to it; the lesser of the two). A smaller one keeps fingers shallower in a
        // moving scene, but fewer fingertips stay on a neck the hand holds round, and more such hands take hold and let go - so
        // the tolerance's own value
        float fingerTolerance = 0.25f;
        float engage = 0.8f;           // the MCM's "Snap distance": a palm this near the skin takes hold (the assistant's ask on a partner: kAssistEngage at least)
        float release = 3.0f;          // a dragged hand pulled this far off the skin ...
        float releaseHold = 0.2f;      // ... for this long lets go
        float failMiss = 0.6f;         // the palm this far off its spot ... (the spot slips under a palm the arm
                                       // can't keep on it, so a palm still this far off is one the arm can't bring to her there)
        float failDeep = 0.3f;         // ... or a probe this deep in the real skin (the depth limit: never in past 0.3) ...
        float failHold = 0.3f;         // ... for this long: it can't reach there
        int   seeds = 6;               // starts tried when a hand engages (two a frame)
        int   seedIterations = 10;
        int   steadyIterations = 6;    // each frame after that (warm started; enough that a partner in motion doesn't outrun it)
        float rate = 30.0f;            // rad/s: the most an arm movement turns a frame (no flips; high enough for a fast thrust -
                                       // a partner's fast stroke must never leave the palm in her for a frame, popping out the next)
        float engageTau = 0.12f;       // s: the weight rising
        float classTau = 0.15f;        // s: the curvature's low-pass
        float classMargin = 0.25f;     // a class switch needs the curvature this far past the line ...
        float classHold = 0.3f;        // ... for this long
        float normalInTau = 0.08f;     // s: the skin falling back under a hand (rising: at once) - unused: the spot is on her mesh
        float driftTau = 1.0f;         // s: the spot following the skin's slide over the bone - unused: the spot is on her mesh (MeshSpot)
        float capFlat = 0.6f, capWrap = 1.6f, capCup = 1.2f, capConcave = 0.4f;   // grip caps per class (curl units)
        float relaxed = 0.35f;         // a finger that finds nothing to touch
        float cupSpread = Deg(8.0f);   // a cupped hand's fingers spread this much more
        float verifyDeep = 0.25f;      // the real skin: a probe deeper than this lifts the hand (the tolerance: a margin under 0.3)
        float nearBones = 30.0f;       // a hand this near any bone of someone (x her scale) checks her skin
        // a hand resting on her looks at her real skin every frame - skins it, puts its spot back on it, checks its probes
        // on it, closes its fingers on it - but once a look changed nothing of it and nothing it reads has moved since (her pose,
        // her skins, his pose, the user's values, bit for bit), only this often a second: in between nothing of it changes (the
        // look catches what the pose doesn't carry - her skin's physics settling on its own)
        float stillHz = 2.0f;
        // hands that take hold of someone (touching her, trying their starts) a frame: the one that has waited longest
        // first, the others a frame later (4 hands at once cost one's frame, each a few frames later)
        int engageSlots = 1;
        // a hand resting on her that the user isn't holding, its look at her skin finished (nothing lifted, no slip, no class
        // to switch, not failing, fully drawn), rides her between looks: its spot's triangle carries it as her skin moves, its arm
        // solved onto that (FollowArm) - her skin under the spot alone skinned, nothing checked, its fingers as they are. It looks
        // again this often a second, and at once when the ride can't follow (a ride reads her skin under
        // the hand's edges and fingers nearest her, and lifts it off her as a look does; a look costs five rides)
        float lookHz = 12.0f;
        // looks due by the clock alone (a ride that saw nothing wrong) a frame, over every hand of the scene: the one that has
        // waited longest first, the others ride a frame more (a look a ride asks for - it saw a palm off its spot, a probe or a finger
        // going in - is never held back); 0: no limit
        int lookSlots = 1;
        // what makes a hand the user poses take hold of someone: 0 its palm passing by her skin, 1 the posing
        // assistant's ask alone (Assist.h: HandContact::assistPartner - the cursor on her says where), 2 nothing (the hands are plain
        // points). A baked hand taking hold again and a profile's hand put back: as ever, whatever this is
        int trigger = 0;
        // a hand resting on someone is laid in its relaxed shape (Anatomy.h HS, kRelaxed) and its grips close it from there
        // - never the animation's own fingers (a fist, a finger bent back) with a grip on top
        bool shape = true;
        // a hand the assistant brought keeps the arm and the fingers' way its template gave it (HandContact::assisted)
        bool assistKeep = true;
        // ... and its arm inside the comfortable box round the assistant's (the elbow, the forearm's twist, the wrist, the
        // upper arm's twist: ContactPass)
        bool assistBox = true;
        // the fingers close together - none left far more open than its neighbours (Grasp: kCoupleIndex, kCoupleRest)
        bool coupling = true;
    };

    // ------------------------------------------------------------------------------------------------ frames
    struct Frame
    {
        M3    R;
        V3    t;
        float s = 1.0f;

        V3 At(const V3& a_local) const { return t + R * (a_local * s); }
        V3 Dir(const V3& a_local) const { return R * a_local; }
        V3 Local(const V3& a_world) const { return R.TMul(a_world - t) * (std::fabs(s) > 1e-6f ? 1.0f / s : 0.0f); }
        V3 LocalDir(const V3& a_world) const { return R.TMul(a_world); }
    };
    inline Frame FrameOf(const Snap& a_s, int a_bone) { return { a_s.R[std::size_t(a_bone)], a_s.t[std::size_t(a_bone)], a_s.s[std::size_t(a_bone)] }; }
    inline V3    Tangent(const V3& a_v, const V3& a_n) { return a_v - a_n * Dot(a_v, a_n); }
    inline float AngleDeg(const V3& a, const V3& b) { return ToDeg(std::acos(std::clamp(Dot(Norm(a), Norm(b)), -1.0f, 1.0f))); }

    // ------------------------------------------------------------------------------------------------ the hand
    // Hand bone space (XPMSE): the palm faces -y (Anatomy.h's palm normal), the fingers run toward +z; each finger joint's
    // pad is on the side its curl moves its far end to (PadDirection) - the palm's side.
    struct FingerPads
    {
        std::array<V3, 3> pad{};   // each joint's pad, in that joint's own space (its units)
        V3                tip;     // the fingertip's pad, in the last joint's space
        // a finger's (not the thumb's: its own skin probes) pad-side edges - per joint the skin farthest out halfway
        // between its pad and either side, in that joint's space: a finger on a curve, tilted, meets it with its edge (a body
        // mesh sinks 0.6 to 1.0 there, beside the pads)
        std::array<V3, 6>           side{};
        std::array<std::uint8_t, 6> sideJoint{};
        int                         nSide = 0;
    };

    // the probes a hand is kept out of the skin by, and where it rests: the palm's (the plane it rests on), its back's, the
    // rest of the hand's own skin spread evenly (the heel, the edges, the knuckles - what the palm's and back's miss), every
    // finger's pads (3 joints + the tip), the thumb's skin besides its pads (its ball and underside: on flat skin they meet
    // it first)
    // (the thumb's skin probes: 16, 4 a band - its first joint 2 bands, its other two 1 each; the rest of the
    // hand's skin: 24 - with fewer, the hand's edges sink 0.5 to 0.9 between them)
    inline constexpr int kPalmProbes = 9, kBackProbes = 6, kHullProbes = 24, kPadProbes = 20, kThumbProbes = 16;
    inline constexpr int kPalm0 = 0, kBack0 = kPalm0 + kPalmProbes, kHull0 = kBack0 + kBackProbes, kPad0 = kHull0 + kHullProbes, kThumb0 = kPad0 + kPadProbes,
                         kWrist = kThumb0 + kThumbProbes, kForearm = kWrist + 1;
    inline constexpr int kProbes = kForearm + 1;
    inline constexpr int kThumbJointProbes[3] = { 8, 4, 4 };   // the thumb's, per joint

    struct HandShape
    {
        bool                                ok = false;
        bool                                fromMesh = false;   // the owner's own hand mesh (else our authored hand)
        std::array<V3, kPalmProbes>         palm{};             // hand bone space (its units): the palm skin farthest out, per cell
        int                                 nPalm = 0;
        std::array<V3, kBackProbes>         back{};             // ... the back of the hand's
        int                                 nBack = 0;
        std::array<V3, kHullProbes>         hull{};             // ... the rest of its skin, spread evenly
        int                                 nHull = 0;
        V3                                  palmPoint;                 // where the palm rests: under its probes' middle, on the plane they rest on
        V3                                  palmNormal{ 0, -1, 0 };    // out of the palm (that plane's)
        V3                                  fingerDir{ 0, 0, 1 };      // toward the middle finger, in the palm's plane
        std::array<FingerPads, 5>           fingers{};
        std::array<V3, kThumbProbes>        thumb{};            // the thumb's skin besides its pads, each in its joint's space ...
        std::array<std::uint8_t, kThumbProbes> thumbJoint{};    // ... that joint (0..2)
        int                                 nThumb = 0;
        float                               radius = 10.0f;     // the farthest pad from the palm point (hand bone units)
        int                                 vertices = 0;       // the mesh vertices it was read from
    };

    // the way a finger joint's pad faces, in its own space: where the fingers' curl moves its far end (a_along) - the palm's side
    inline V3 PadDirection(const Anatomy& a_an, int a_side, int a_joint, const V3& a_along)
    {
        const auto& d = a_an.dofs[SD(a_side, dFingerCurl)];
        for (int i = 0; i < d.nparts; ++i)
            if (d.parts[std::size_t(i)].joint == a_joint && d.parts[std::size_t(i)].in == AxisIn::kSelf) return Norm(Cross(d.parts[std::size_t(i)].axis, a_along), { 0, -1, 0 });
        return { 0.0f, -1.0f, 0.0f };
    }

    namespace detail
    {
        // a plane through points: its normal (the least spread, oriented toward a_out) and their middle
        inline V3 PlaneOf(const V3* a_p, int a_n, const V3& a_out, V3& a_mid)
        {
            V3 c{};
            for (int i = 0; i < a_n; ++i) c += a_p[i];
            c = c * (1.0f / float((std::max)(a_n, 1)));
            a_mid = c;
            if (a_n < 3) return Norm(a_out, { 0, -1, 0 });
            double A[3][3]{}, V[3][3]{}, d[3]{};
            for (int i = 0; i < a_n; ++i) {
                const V3     q = a_p[i] - c;
                const double v[3] = { q.x, q.y, q.z };
                for (int r = 0; r < 3; ++r)
                    for (int k = 0; k < 3; ++k) A[r][k] += v[r] * v[k];
            }
            SF::detail::SymEigen3(A, V, d);
            int m = 0;
            for (int k = 1; k < 3; ++k)
                if (d[k] < d[m]) m = k;
            V3 n{ float(V[0][m]), float(V[1][m]), float(V[2][m]) };
            n = Norm(n, a_out);
            if (Dot(n, a_out) < 0.0f) n = -n;
            // a hand's palm is near its bone's -y: a plane tipped far off it is a bad fit, not a palm
            return Dot(n, Norm(a_out)) > 0.8f ? n : Norm(a_out, { 0, -1, 0 });
        }

        // the palm's frame from its probes: the plane, the point under their middle on the plane they rest on (moved out to
        // the one farthest out), the fingers' way in it, the reach
        inline void FinishPalm(HandShape& h, const V3& a_knuckle)
        {
            V3 mid;
            h.palmNormal = PlaneOf(h.palm.data(), h.nPalm, { 0, -1, 0 }, mid);
            float out = -1e9f;
            for (int i = 0; i < h.nPalm; ++i) out = (std::max)(out, Dot(h.palm[std::size_t(i)] - mid, h.palmNormal));
            h.palmPoint = mid + h.palmNormal * (h.nPalm ? out : 0.0f);
            h.fingerDir = Norm(Tangent(a_knuckle, h.palmNormal), { 0, 0, 1 });
        }

        // a_n of a_pts spread evenly over them (farthest-point sampling: each the one farthest from those taken and a_seed)
        inline int Spread(const std::vector<V3>& a_pts, std::span<const V3> a_seed, int a_n, V3* a_out)
        {
            if (a_pts.empty() || a_n <= 0) return 0;
            std::vector<float> d2(a_pts.size(), 3e38f);
            for (const V3& s : a_seed)
                for (std::size_t k = 0; k < a_pts.size(); ++k) d2[k] = (std::min)(d2[k], Dot(a_pts[k] - s, a_pts[k] - s));
            int n = 0;
            for (; n < a_n; ++n) {
                std::size_t pick = 0;
                for (std::size_t k = 1; k < a_pts.size(); ++k)
                    if (d2[k] > d2[pick]) pick = k;
                if (!(d2[pick] > 1e-6f)) break;
                a_out[n] = a_pts[pick];
                for (std::size_t k = 0; k < a_pts.size(); ++k) d2[k] = (std::min)(d2[k], Dot(a_pts[k] - a_out[n], a_pts[k] - a_out[n]));
            }
            return n;
        }
    }

    // a hand's probes from the owner's own hand mesh (scanned by Surface.h's ShapeScan): the palm and back from the
    // vertices the hand bone carries (0.6 of their weight or more), 3 x 3 / 3 x 2 cells over the palm, the skin farthest out
    // of it in each; each finger joint's pad from the vertices it carries (0.5 or more), at the middle of its segment, as
    // far toward the palm as its skin goes, the last joint's also at its end (the fingertip). The bones' relations are the
    // mesh's own bind. Not ok: a bone of that side's hand missing from the mesh (use AuthoredHand)
    inline HandShape HandShapeOf(const SF::SurfaceMesh& a_m, int a_side, const Anatomy& a_an)
    {
        HandShape h;
        auto      boneOf = [&](int a_bone) {
            for (std::size_t i = 0; i < a_m.bones.size(); ++i)
                if (a_m.bones[i].carrySelf && a_m.bones[i].carry == a_bone) return int(i);
            return -1;
        };
        const std::size_t nv = a_m.rest.size();
        if (a_m.weight.size() != nv || a_m.bone.size() != nv || a_m.dominant.size() != nv || a_m.category.size() != nv) return h;
        const int hb = boneOf(SB(a_side, sHand));
        if (hb < 0) return h;
        int fb[5][3];
        for (int f = 0; f < 5; ++f)
            for (int j = 0; j < 3; ++j)
                if ((fb[f][j] = boneOf(Finger(a_side, f, j))) < 0) return h;
        const SF::Xf& toHand = a_m.bones[std::size_t(hb)].skinToBone;
        auto          weightOn = [&](std::size_t v, int b) {
            float w = 0.0f;
            for (int k = 0; k < 4; ++k)
                if (a_m.bone[v][std::size_t(k)] == b) w += a_m.weight[v][std::size_t(k)];
            return w;
        };
        auto carried = [&](std::size_t v, int b, float a_least) {
            return !(a_m.category[v] & SF::kCatUnusable) && a_m.dominant[v] == b && weightOn(v, b) >= a_least;
        };
        // a bone's origin in another bone's space (the mesh's bind)
        auto originIn = [&](const SF::Xf& a_to, int b) { return SF::Apply(a_to, SF::Inverse(a_m.bones[std::size_t(b)].skinToBone).t); };

        const V3 knuckle = originIn(toHand, fb[2][0]);
        const V3 along = Norm(knuckle, { 0, 0, 1 }), out = Norm(Tangent({ 0, -1, 0 }, along), { 0, -1, 0 }), across = Cross(out, along);
        std::vector<V3> pts;
        V3              lo{ 1e9f, 1e9f, 1e9f }, hi{ -1e9f, -1e9f, -1e9f };   // (across, along, out)
        for (std::size_t v = 0; v < nv; ++v) {
            if (!carried(v, hb, 0.6f)) continue;
            const V3 p = SF::Apply(toHand, a_m.rest[v]);
            const V3 q{ Dot(p, across), Dot(p, along), Dot(p, out) };
            if (!Finite(p)) continue;
            pts.push_back(p);
            lo = { (std::min)(lo.x, q.x), (std::min)(lo.y, q.y), (std::min)(lo.z, q.z) };
            hi = { (std::max)(hi.x, q.x), (std::max)(hi.y, q.y), (std::max)(hi.z, q.z) };
        }
        if (pts.size() < 30) return h;
        const float a0 = (std::max)(lo.y, 0.0f), a1 = hi.y;   // from the wrist (the bone's origin) to the finger webs
        float       bestP[kPalmProbes], bestB[kBackProbes];
        for (auto& b : bestP) b = -1e9f;
        for (auto& b : bestB) b = 1e9f;
        std::array<V3, kPalmProbes> palm{};
        std::array<V3, kBackProbes> back{};
        for (const V3& p : pts) {
            const float x = Dot(p, across), a = Dot(p, along), o = Dot(p, out);
            if (a < a0 || a > a1) continue;
            const int ix = std::clamp(int((x - lo.x) / (hi.x - lo.x + 1e-3f) * 3.0f), 0, 2);
            const int ia = std::clamp(int((a - a0) / (a1 - a0 + 1e-3f) * 3.0f), 0, 2);
            const int ib = std::clamp(int((a - a0) / (a1 - a0 + 1e-3f) * 2.0f), 0, 1);
            if (o > bestP[ia * 3 + ix]) bestP[ia * 3 + ix] = o, palm[std::size_t(ia * 3 + ix)] = p;
            if (o < bestB[ib * 3 + ix]) bestB[ib * 3 + ix] = o, back[std::size_t(ib * 3 + ix)] = p;
        }
        for (int i = 0; i < kPalmProbes; ++i)
            if (bestP[i] > -1e8f) h.palm[std::size_t(h.nPalm++)] = palm[std::size_t(i)];
        for (int i = 0; i < kBackProbes; ++i)
            if (bestB[i] < 1e8f) h.back[std::size_t(h.nBack++)] = back[std::size_t(i)];
        if (h.nPalm < 6) return h;
        detail::FinishPalm(h, knuckle);
        h.vertices = int(pts.size());
        // the rest of the hand's skin, spread evenly away from the palm's and back's probes: its heel, its edges, its knuckles
        {
            std::vector<V3> seed(h.palm.begin(), h.palm.begin() + h.nPalm);
            seed.insert(seed.end(), h.back.begin(), h.back.begin() + h.nBack);
            h.nHull = detail::Spread(pts, seed, kHullProbes, h.hull.data());
        }

        // the pads: per joint, the band of its segment's skin (along its own axis), moved to the farthest toward the palm; the
        // thumb's skin besides them spread evenly (its ball, its underside)
        float reach = 0.0f;
        for (int f = 0; f < 5; ++f)
            for (int j = 0; j < 3; ++j) {
                const int     b = fb[f][j];
                const SF::Xf& toJ = a_m.bones[std::size_t(b)].skinToBone;
                V3            ax{ 0, 0, 1 };
                float         len = 0.0f;
                if (j < 2) {
                    const V3 child = originIn(toJ, fb[f][j + 1]);
                    len = Len(child), ax = Norm(child, { 0, 0, 1 });
                }
                const V3           pd = PadDirection(a_an, a_side, Finger(a_side, f, j), ax);
                std::vector<float> as;
                std::vector<V3>    qs;
                for (std::size_t v = 0; v < nv; ++v) {
                    if (!carried(v, b, 0.5f)) continue;
                    const V3 q = SF::Apply(toJ, a_m.rest[v]);
                    if (!Finite(q)) continue;
                    qs.push_back(q), as.push_back(Dot(q, ax));
                }
                if (j == 2)
                    for (float a : as) len = (std::max)(len, a);
                if (!(len > 0.05f)) len = 1.0f;
                auto band = [&](float a_from, float a_to, V3& a_pad) {
                    V3    c{};
                    int   n = 0;
                    float outmost = -1e9f;
                    for (std::size_t k = 0; k < qs.size(); ++k)
                        if (as[k] >= a_from * len && as[k] <= a_to * len) c += qs[k], ++n, outmost = (std::max)(outmost, Dot(qs[k], pd));
                    if (!n) {   // (no skin there: half a unit out of the bone)
                        a_pad = ax * (0.5f * (a_from + a_to) * len) + pd * 0.5f;
                        return;
                    }
                    c = c * (1.0f / float(n));
                    a_pad = c + pd * (outmost - Dot(c, pd));
                };
                auto& fp = h.fingers[std::size_t(f)];
                if (j < 2) band(0.2f, 0.8f, fp.pad[std::size_t(j)]);
                else {
                    band(0.15f, 0.6f, fp.pad[2]);
                    band(0.7f, 1.0f, fp.tip);
                }
                if (f > 0 && !qs.empty()) {   // its pad-side edges
                    const V3    side = Norm(Cross(ax, pd), { 1, 0, 0 });
                    const float from = (j < 2 ? 0.2f : 0.15f) * len, to = (j < 2 ? 0.8f : 0.9f) * len;
                    for (const V3& dd : { Norm(pd + side, side), Norm(pd - side, side) }) {
                        float best = -1e9f;
                        V3    at{};
                        for (std::size_t k = 0; k < qs.size(); ++k)
                            if (as[k] >= from && as[k] <= to && Dot(qs[k], dd) > best) best = Dot(qs[k], dd), at = qs[k];
                        if (best > -1e8f && fp.nSide < 6) fp.side[std::size_t(fp.nSide)] = at, fp.sideJoint[std::size_t(fp.nSide++)] = std::uint8_t(j);
                    }
                }
                if (f == 0 && !qs.empty()) {
                    // the thumb's skin round its pads - per band of its segment (its first joint's two, its last's one), the
                    // vertex farthest out to either side of the pad and halfway between (4 ways round it; not its back): spread or
                    // laid back, the thumb meets the skin with its side, its ball's edge (a body mesh sinks about 0.7 between
                    // probes spread evenly over it)
                    const V3    side = Norm(Cross(ax, pd), { 1, 0, 0 });
                    const V3    dirs[4] = { side, -side, Norm(pd + side, side), Norm(pd - side, side) };
                    const int   bands = kThumbJointProbes[j] / 4;
                    const float b0 = j == 0 ? 0.15f : 0.3f, b1 = j == 2 ? 0.95f : 0.9f;
                    for (int b = 0; b < bands; ++b) {
                        const float from = b0 + (b1 - b0) * float(b) / float(bands), to = b0 + (b1 - b0) * float(b + 1) / float(bands);
                        for (const V3& dd : dirs) {
                            float best = -1e9f;
                            V3    at{};
                            for (std::size_t k = 0; k < qs.size(); ++k)
                                if (as[k] >= from * len && as[k] <= to * len && Dot(qs[k], dd) > best) best = Dot(qs[k], dd), at = qs[k];
                            if (best > -1e8f && h.nThumb < kThumbProbes) h.thumb[std::size_t(h.nThumb)] = at, h.thumbJoint[std::size_t(h.nThumb++)] = std::uint8_t(j);
                        }
                    }
                }
                // how far the hand reaches from its palm point (the bind's)
                const SF::Xf jointToHand = SF::Mul(toHand, SF::Inverse(toJ));
                reach = (std::max)(reach, Len(SF::Apply(jointToHand, j < 2 ? fp.pad[std::size_t(j)] : fp.tip) - h.palmPoint));
            }
        for (int i = 0; i < h.nBack; ++i) reach = (std::max)(reach, Len(h.back[std::size_t(i)] - h.palmPoint));
        for (int i = 0; i < h.nHull; ++i) reach = (std::max)(reach, Len(h.hull[std::size_t(i)] - h.palmPoint));
        h.radius = reach;
        h.fromMesh = true;
        h.ok = true;
        return h;
    }

    // the same from a list of the owner's meshes: the one that carries the most of that hand
    inline HandShape HandShapeOf(std::span<const SF::SurfaceMesh* const> a_meshes, int a_side, const Anatomy& a_an)
    {
        HandShape best;
        for (const auto* m : a_meshes) {
            if (!m) continue;
            HandShape h = HandShapeOf(*m, a_side, a_an);
            if (h.ok && (!best.ok || h.vertices > best.vertices)) best = h;
        }
        return best;
    }

    // our own hand, without a mesh: round numbers laid on the hand's own bones (the knuckles, the segments) as they are in
    // a_rig's snapshot - the palm 0.35 of the knuckles' distance deep, its back 0.2, the pads 0.5 / 0.4 / 0.35 out of the bones
    template <class N>
    HandShape AuthoredHand(const Rig<N>& a_rig, const Anatomy& a_an, int a_side)
    {
        HandShape h;
        const int hand = SB(a_side, sHand);
        if (!a_rig.Has(hand)) return h;
        for (int f = 0; f < 5; ++f)
            for (int j = 0; j < 3; ++j)
                if (!a_rig.Has(Finger(a_side, f, j))) return h;
        const Snap& s = a_rig.pre;
        const Frame H = FrameOf(s, hand);
        V3          k[5];
        for (int f = 0; f < 5; ++f) k[f] = H.Local(s.t[Finger(a_side, f, 0)]);
        const V3    along = Norm(k[2], { 0, 0, 1 }), out = Norm(Tangent({ 0, -1, 0 }, along), { 0, -1, 0 }), across = Cross(out, along);
        const float L = Len(k[2]);
        if (!(L > 0.5f) || !Finite(k[2])) return h;
        const float cols[3] = { Dot(k[1], across) * 0.9f, Dot(k[2], across), Dot(k[4], across) * 0.9f };
        const float rows[3] = { 0.3f, 0.6f, 0.9f }, backRows[2] = { 0.35f, 0.8f };
        for (float r : rows)
            for (float c : cols) h.palm[std::size_t(h.nPalm++)] = along * (r * L) + across * c + out * (0.35f * L);
        for (float r : backRows)
            for (float c : cols) h.back[std::size_t(h.nBack++)] = along * (r * L) + across * c - out * (0.2f * L);
        detail::FinishPalm(h, k[2]);
        // its heel, its two edges, its knuckles, the back's corners
        {
            const float e0 = cols[0] < cols[1] ? -1.0f : 1.0f, e2 = -e0;
            auto        put = [&](float a_along, float a_across, float a_out) { h.hull[std::size_t(h.nHull++)] = along * (a_along * L) + across * a_across + out * (a_out * L); };
            for (float c : cols) put(0.0f, c, 0.3f);
            for (float r : { 0.25f, 0.55f, 0.85f }) put(r, cols[0] + e0 * 0.12f * L, 0.1f), put(r, cols[2] + e2 * 0.12f * L, 0.1f);
            for (float c : cols) put(1.0f, c, 0.0f);
            for (float r : { 0.1f, 0.95f }) put(r, cols[0], -0.15f), put(r, cols[2], -0.15f);
        }
        float reach = 0.0f;
        for (int f = 0; f < 5; ++f) {
            float lens[3]{};
            for (int j = 0; j < 3; ++j) {
                const int   jb = Finger(a_side, f, j);
                const Frame J = FrameOf(s, jb);
                V3          ax{ 0, 0, 1 };
                if (j < 2) {
                    const V3 child = J.Local(s.t[Finger(a_side, f, j + 1)]);
                    lens[j] = Len(child), ax = Norm(child, { 0, 0, 1 });
                } else lens[2] = 0.8f * lens[1];
                const V3    pd = PadDirection(a_an, a_side, jb, ax);
                const float depth = j == 0 ? 0.5f : j == 1 ? 0.4f : 0.35f;
                auto&       fp = h.fingers[std::size_t(f)];
                fp.pad[std::size_t(j)] = ax * (0.5f * lens[j]) + pd * depth;
                if (j == 2) fp.tip = ax * lens[2] + pd * 0.3f;
                reach = (std::max)(reach, Len(H.Local(J.At(j == 2 ? fp.tip : fp.pad[std::size_t(j)])) - h.palmPoint));
                if (f == 0) {   // the thumb: its underside (the palm's way out) and its side, 0.6 / 0.45 out of the bone
                    const V3    under = Norm(Tangent(J.LocalDir(H.Dir(out)), ax), pd), side = Norm(Cross(ax, under), pd);
                    const float r = j == 0 ? 0.6f : 0.45f;
                    if (j == 0)
                        for (V3 q : { ax * (0.3f * lens[0]) + under * r, ax * (0.7f * lens[0]) + under * r, ax * (0.5f * lens[0]) + side * r, ax * (0.5f * lens[0]) - side * r })
                            h.thumb[std::size_t(h.nThumb)] = q, h.thumbJoint[std::size_t(h.nThumb++)] = 0;
                    else
                        for (V3 q : { ax * (0.5f * lens[j]) + under * r, ax * (0.5f * lens[j]) + side * r })
                            h.thumb[std::size_t(h.nThumb)] = q, h.thumbJoint[std::size_t(h.nThumb++)] = std::uint8_t(j);
                }
            }
        }
        h.radius = reach;
        h.ok = true;
        return h;
    }

    // ------------------------------------------------------------------------------------------------ what it rests on
    enum class Kind : std::uint8_t
    {
        kFlat,
        kWrap,
        kCup,
        kConcave
    };
    inline const char* KindText(Kind k)
    {
        switch (k) {
        case Kind::kWrap: return "wrap";
        case Kind::kCup: return "cup";
        case Kind::kConcave: return "concave";
        default: return "flat";
        }
    }

    // the class of the skin's bend (k1 >= k2, convex > 0, 1 / units); a_f scales every line (the switch's margin):
    //   convex past 1 / 12 (a radius under 12): a limb (wrap), or both ways at 0.3 of it or more (cup)
    //   else concave past 1 / 8 one way: concave; else flat
    inline Kind RawKind(float k1, float k2, float a_f = 1.0f)
    {
        if (k1 >= a_f / 12.0f) return k2 >= 0.3f * a_f * k1 ? Kind::kCup : Kind::kWrap;
        if (k2 <= -a_f / 8.0f) return Kind::kConcave;
        return Kind::kFlat;
    }

    // the smooth stand-in for the skin under the hand: a plane (flat, concave), a cylinder of radius 1 / k1 along t2 (wrap),
    // a sphere of radius 1 / the mean bend (cup), touching the skin at S with its normal N
    struct Patch
    {
        Kind  kind = Kind::kFlat;
        V3    S, N{ 0, 0, 1 }, axis{ 1, 0, 0 }, center;
        float r = 0.0f;

        // signed: + outside
        float Dist(const V3& x) const
        {
            if (kind == Kind::kWrap) {
                const V3 v = x - center;
                return Len(v - axis * Dot(v, axis)) - r;
            }
            if (kind == Kind::kCup) return Len(x - center) - r;
            return Dot(x - S, N);
        }
        // the outward normal at the nearest point
        V3 Normal(const V3& x) const
        {
            if (kind == Kind::kWrap) {
                const V3 v = x - center;
                return Norm(v - axis * Dot(v, axis), N);
            }
            if (kind == Kind::kCup) return Norm(x - center, N);
            return N;
        }
    };
    inline Patch PatchOf(Kind a_kind, const V3& S, const V3& N, const V3& a_along, float k1, float k2)
    {
        Patch p;
        p.kind = a_kind, p.S = S, p.N = Norm(N, { 0, 0, 1 });
        if (a_kind == Kind::kWrap) {
            p.r = std::clamp(1.0f / (std::max)(k1, 1e-3f), 1.0f, 60.0f);
            p.axis = Norm(Tangent(a_along, p.N), Norm(Cross(p.N, { 0, 0, 1 }), { 1, 0, 0 }));
            p.center = S - p.N * p.r;
        } else if (a_kind == Kind::kCup) {
            p.r = std::clamp(2.0f / (std::max)(k1 + k2, 1e-3f), 1.0f, 60.0f);
            p.center = S - p.N * p.r;
        }
        return p;
    }

    // ------------------------------------------------------------------------------------------------ the skin's distance
    // What the hand's probes and pads are measured against: a signed distance (+ outside), capped at a_max (nothing that
    // near: a_max). The real skin (LayerField) or the stand-in (PatchField). A short look can't tell a point deep inside
    // from one far outside: inside(a, b) answers that - b is inside when the line from a (outside) crosses the skin an odd
    // number of times on its way
    struct Field
    {
        const void* ctx = nullptr;
        float (*dist)(const void* a_ctx, const V3& a_x, float a_max) = nullptr;
        bool (*inside)(const void* a_ctx, const V3& a_from, const V3& a_to) = nullptr;
        float operator()(const V3& a_x, float a_max) const { return dist ? dist(ctx, a_x, a_max) : a_max; }
        bool  Inside(const V3& a_from, const V3& a_to) const { return inside && inside(ctx, a_from, a_to); }
    };

    // one mesh's: the nearest point on its usable skinned triangles within a_max (every triangle that can hold it: those of
    // the vertices within the nearest one's distance + the longest edge, as Surface.h's Nearest gathers them), outside or in
    // by the face there - on an edge or a corner by the pseudo-normal (the faces' normals there, a corner's by their angles
    // at it: the sign is then right on a closed surface). A point whose nearest is on the mesh's own rim (an edge only one
    // triangle has: a FaceGen head ends at the neck, an outfit at its hems) is outside it - an open shell holds nothing in
    // (the body under the rim answers for that place). A light query (no curvature, no smoothed normal): the probes take
    // a few each frame
    inline constexpr float kNearFirst = 2.0f;   // the nearest vertex looked for this near first (a grid cell)
    // (a_tri / a_bary - where on it the nearest point is, when one is within a_max)
    inline float MeshDistance(const SF::SurfaceMesh& a_m, const SF::Posed& a_ps, const V3& a_x, float a_max, std::uint8_t a_skip, std::uint32_t* a_tri = nullptr,
        float* a_bary = nullptr)
    {
        if (a_ps.frame == 0 || a_ps.verts.empty() || a_ps.p.size() != a_m.Vertices() || a_m.category.size() != a_m.Vertices() || !Finite(a_x)) return a_max;
        const std::uint8_t skip = static_cast<std::uint8_t>(a_skip | SF::kCatUnusable);
        const float        reach = a_max + 0.6f * a_ps.edge;
        float              dv2 = reach * reach;
        std::uint32_t      vb = 0xFFFFFFFFu;
        // the nearest vertex looked for near first (a probe on her skin has one within a cell): what is found within that
        // nearer sphere is the nearest of the whole reach, nothing then - the whole reach. The near look keeps what it saw (in
        // its order): the triangles are then gathered from that, not looked for again
        constexpr int kSeen = 320;
        std::uint32_t seen[kSeen];
        float         seenD2[kSeen];
        int           nSeen = 0;
        bool          seenAll = true;
        const float   nearR = (std::min)(reach, kNearFirst);
        a_ps.grid.Visit(a_x, nearR, [&](std::uint32_t v) {
            if (a_m.category[v] & skip) return;
            const V3    d = a_ps.p[v] - a_x;
            const float d2 = Dot(d, d);
            if (d2 < dv2) dv2 = d2, vb = v;
            if (nSeen < kSeen) seen[nSeen] = v, seenD2[nSeen++] = d2;
            else seenAll = false;
        });
        if (vb == 0xFFFFFFFFu || dv2 > nearR * nearR) {
            seenAll = false;
            if (nearR < reach) {
                vb = 0xFFFFFFFFu, dv2 = reach * reach;
                a_ps.grid.Visit(a_x, reach, [&](std::uint32_t v) {
                    if (a_m.category[v] & skip) return;
                    const V3    d = a_ps.p[v] - a_x;
                    const float d2 = Dot(d, d);
                    if (d2 < dv2) dv2 = d2, vb = v;
                });
            }
        }
        if (vb == 0xFFFFFFFFu) return a_max;
        // every triangle that can hold the nearest point: a corner within the nearest vertex's distance + the longest edge
        // there (1.5 x the longest of that vertex's own triangles - the mesh's longest anywhere would gather far too much).
        // + 0.6 of that (SF::kNearestCorner: every point of a triangle has a corner that near) - the same triangles
        float local = 0.0f;
        for (std::uint32_t k = a_m.ringStart[vb]; k < a_m.ringStart[vb + 1]; ++k) {
            const auto& c = a_m.tris[a_m.ring[k]];
            if (!a_ps.Has(c[0]) || !a_ps.Has(c[1]) || !a_ps.Has(c[2])) continue;
            const V3 a = a_ps.p[c[0]], b1 = a_ps.p[c[1]], b2 = a_ps.p[c[2]];
            local = (std::max)({ local, Dot(b1 - a, b1 - a), Dot(b2 - b1, b2 - b1), Dot(a - b2, a - b2) });
        }
        const float   gather = (std::min)(std::sqrt(dv2), a_max) + SF::kNearestCorner * (std::min)(1.5f * std::sqrt(local), a_ps.edge);
        float         best = std::numeric_limits<float>::infinity(), bb[3]{};
        std::uint32_t bt = 0;
        V3            q;
        const auto    st = SF::detail::NextStamp(a_ps.triMark, a_ps.triStamp, a_m.tris.size());
        auto          corner = [&](std::uint32_t v) {
            for (std::uint32_t k = a_m.ringStart[v]; k < a_m.ringStart[v + 1]; ++k) {
                const std::uint32_t t = a_m.ring[k];
                if (a_ps.triMark[t] == st) continue;
                a_ps.triMark[t] = st;
                if (!SF::detail::TriUsable(a_m, a_ps, t, skip)) continue;
                const auto& c = a_m.tris[t];
                float       b[3];
                const V3    cp = SF::detail::ClosestOnTriangle(a_x, a_ps.p[c[0]], a_ps.p[c[1]], a_ps.p[c[2]], b);
                const float d2 = Dot(cp - a_x, cp - a_x);
                if (d2 < best) best = d2, q = cp, bt = t, bb[0] = b[0], bb[1] = b[1], bb[2] = b[2];
            }
        };
        if (seenAll && gather <= nearR) {
            for (int i = 0; i < nSeen; ++i)
                if (!(seenD2[i] > gather * gather)) corner(seen[i]);
        } else
            a_ps.grid.Visit(a_x, gather, [&](std::uint32_t v) {
                if (a_m.category[v] & skip) return;
                const V3 dv = a_ps.p[v] - a_x;
                if (Dot(dv, dv) > gather * gather) return;
                corner(v);
            });
        if (!(best <= a_max * a_max)) return a_max;
        if (a_tri) *a_tri = bt;
        if (a_bary) a_bary[0] = bb[0], a_bary[1] = bb[1], a_bary[2] = bb[2];
        const float d = std::sqrt(best);
        const auto& c = a_m.tris[bt];
        auto        faceN = [&](std::uint32_t t) {
            const auto& tc = a_m.tris[t];
            return Norm(Cross(a_ps.p[tc[1]] - a_ps.p[tc[0]], a_ps.p[tc[2]] - a_ps.p[tc[0]]));
        };
        int on[3], non = 0;
        for (int i = 0; i < 3; ++i)
            if (bb[i] > 1e-4f) on[non++] = i;
        V3 n = faceN(bt);
        if (non == 2) {   // on an edge: the faces that share it (one only: the rim)
            const std::uint32_t u = c[std::size_t(on[0])], w = c[std::size_t(on[1])];
            int                 faces = 0;
            V3                  sum{};
            for (std::uint32_t k = a_m.ringStart[u]; k < a_m.ringStart[u + 1]; ++k) {
                const std::uint32_t t = a_m.ring[k];
                const auto&         tc = a_m.tris[t];
                if (tc[0] != w && tc[1] != w && tc[2] != w) continue;
                ++faces;
                if (SF::detail::TriUsable(a_m, a_ps, t, static_cast<std::uint8_t>(SF::kCatUnusable))) sum += faceN(t);
            }
            if (faces == 1) return (std::min)(d, a_max);
            n = Norm(sum, n);
        } else if (non == 1) {   // on a corner: its faces by their angles at it (on the rim if one of its edges is)
            const std::uint32_t u = c[std::size_t(on[0])];
            V3                  sum{};
            for (std::uint32_t k = a_m.ringStart[u]; k < a_m.ringStart[u + 1]; ++k) {
                const std::uint32_t t = a_m.ring[k];
                const auto&         tc = a_m.tris[t];
                for (std::uint32_t w : tc) {   // (its edges u-w: one face only - the rim)
                    if (w == u) continue;
                    int faces = 0;
                    for (std::uint32_t j = a_m.ringStart[u]; j < a_m.ringStart[u + 1]; ++j) {
                        const auto& tj = a_m.tris[a_m.ring[j]];
                        faces += tj[0] == w || tj[1] == w || tj[2] == w;
                    }
                    if (faces == 1) return (std::min)(d, a_max);
                }
                if (!SF::detail::TriUsable(a_m, a_ps, t, static_cast<std::uint8_t>(SF::kCatUnusable))) continue;
                const int  i = tc[0] == u ? 0 : tc[1] == u ? 1 : 2;
                const V3   e1 = Norm(a_ps.p[tc[std::size_t((i + 1) % 3)]] - a_ps.p[u]), e2 = Norm(a_ps.p[tc[std::size_t((i + 2) % 3)]] - a_ps.p[u]);
                const float ang = std::acos(std::clamp(Dot(e1, e2), -1.0f, 1.0f));
                sum += faceN(t) * ang;
            }
            n = Norm(sum, n);
        }
        const float sd = Dot(a_x - q, n) >= 0.0f ? d : -d;
        return (std::min)(sd, a_max);
    }

    // an actor's layers (Surface.h: her skin, head, clothes - never a proxy or a collision shell): the least over them
    struct LayerField
    {
        std::span<const SF::Layer> layers;
        std::uint8_t               skip = SF::kSkipArmsAndGenitals;
    };
    inline float LayerDistance(const void* a_ctx, const V3& a_x, float a_max)
    {
        const auto& lf = *static_cast<const LayerField*>(a_ctx);
        float       d = a_max;
        for (const auto& l : lf.layers)
            if (l.mesh && l.posed && SF::IsLayer(l.mesh->role)) d = (std::min)(d, MeshDistance(*l.mesh, *l.posed, a_x, a_max, lf.skip));
        return d;
    }
    // how many of one mesh's usable skinned triangles the segment a..b crosses
    inline int MeshCrossings(const SF::SurfaceMesh& a_m, const SF::Posed& a_ps, const V3& a, const V3& b, std::uint8_t a_skip)
    {
        if (a_ps.frame == 0 || a_ps.verts.empty() || a_ps.p.size() != a_m.Vertices() || !Finite(a) || !Finite(b)) return 0;
        const std::uint8_t skip = static_cast<std::uint8_t>(a_skip | SF::kCatUnusable);
        const V3           d = b - a, mid = (a + b) * 0.5f;
        const float        len = Len(d), pad = SF::kNearestCorner * a_ps.edge;
        if (!(len > 1e-5f) || a_ps.grid.Beyond(mid, 0.5f * len + pad)) return 0;
        const V3   n = d * (1.0f / len);
        const auto st = SF::detail::NextStamp(a_ps.triMark, a_ps.triStamp, a_m.tris.size());
        int        hits = 0;
        a_ps.grid.Visit(mid, 0.5f * len + pad, [&](std::uint32_t v) {
            if (a_m.category[v] & skip) return;
            const V3    q = a_ps.p[v];
            const float s = std::clamp(Dot(q - a, n), 0.0f, len);
            const V3    off = q - (a + n * s);
            if (Dot(off, off) > pad * pad) return;   // (a triangle the segment crosses has a corner this near it - the nearest one)
            for (std::uint32_t k = a_m.ringStart[v]; k < a_m.ringStart[v + 1]; ++k) {
                const std::uint32_t t = a_m.ring[k];
                if (a_ps.triMark[t] == st) continue;
                a_ps.triMark[t] = st;
                if (!SF::detail::TriUsable(a_m, a_ps, t, skip)) continue;
                const auto& c = a_m.tris[t];
                float       tt, bar[3];
                if (SF::detail::RayTriangle(a, n, a_ps.p[c[0]], a_ps.p[c[1]], a_ps.p[c[2]], tt, bar) && tt >= 0.0f && tt <= len) ++hits;
            }
        });
        return hits;
    }
    // b inside any layer: the segment from a crosses one of them an odd number of times (each layer on its own - a hand under
    // a shirt and into the skin crosses two layers once each)
    inline bool LayerInside(const void* a_ctx, const V3& a_from, const V3& a_to)
    {
        const auto& lf = *static_cast<const LayerField*>(a_ctx);
        for (const auto& l : lf.layers)
            if (l.mesh && l.posed && SF::IsLayer(l.mesh->role) && (MeshCrossings(*l.mesh, *l.posed, a_from, a_to, lf.skip) & 1)) return true;
        return false;
    }
    inline Field FieldOf(const LayerField& a_f) { return { &a_f, &LayerDistance, &LayerInside }; }
    inline float PatchDistance(const void* a_ctx, const V3& a_x, float a_max) { return (std::min)(static_cast<const Patch*>(a_ctx)->Dist(a_x), a_max); }
    inline bool  PatchInside(const void* a_ctx, const V3&, const V3& a_to) { return static_cast<const Patch*>(a_ctx)->Dist(a_to) < 0.0f; }
    inline Field FieldOf(const Patch& a_p) { return { &a_p, &PatchDistance, &PatchInside }; }

    // ------------------------------------------------------------------------------------------------ the arm
    // the probes this frame, in the hand bone's space (its units): the palm's, its back's, and the fingers' pads as far
    // open as this frame lets them (the user's curl, every grip at its least): where even those would go in, the palm
    // lifts or tilts - a hand bridges what its fingers can't straighten over
    struct HandProbes
    {
        std::array<V3, kProbes>   p{};
        std::array<bool, kProbes> on{};
    };

    // the arm's values (kArmSideDofs' order)
    using Arm = std::array<float, 7>;

    template <class N>
    Arm ArmValues(const Rig<N>& a_rig, const Values& a_v, int a_side)
    {
        Arm a{};
        for (int k = 0; k < 7; ++k) a[std::size_t(k)] = a_v.v[ArmDof(a_side, k)];
        (void)a_rig;
        return a;
    }

    // a_base: ArmBase(a_rig, a_an, a_user, a_side, true) - the arm and its fingers at 0. a_thumb: the thumb's grip as drawn
    // (null: as far open as it goes too) - the fingers open off what they rest on, but the thumb's opening (away from the
    // palm's middle) can turn its side toward it: the thumb is kept out as it is
    // a_thumbSpread: the thumb's spread to take them with (null: as far back as it goes - as every grip at its least:
    // the hand as flat as it can be); a_grips: every finger's grip to take them with instead of its least (the fingers as drawn: the
    // rise's path)
    template <class N>
    HandProbes ProbesOf(const Rig<N>& a_rig, const Anatomy& a_an, int a_side, const Snap& a_base, const Values& a_user, const HandShape& a_hs, const float* a_thumb = nullptr,
        const float* a_thumbSpread = nullptr, const std::array<float, 5>* a_grips = nullptr, float a_shape = 0.0f)
    {
        HandProbes hp;
        for (int i = 0; i < a_hs.nPalm; ++i) hp.p[std::size_t(kPalm0 + i)] = a_hs.palm[std::size_t(i)], hp.on[std::size_t(kPalm0 + i)] = true;
        for (int i = 0; i < a_hs.nBack; ++i) hp.p[std::size_t(kBack0 + i)] = a_hs.back[std::size_t(i)], hp.on[std::size_t(kBack0 + i)] = true;
        for (int i = 0; i < a_hs.nHull; ++i) hp.p[std::size_t(kHull0 + i)] = a_hs.hull[std::size_t(i)], hp.on[std::size_t(kHull0 + i)] = true;
        Values v = a_user;
        for (int f = 0; f < 5; ++f) {
            const int d = GD(a_side, f);
            v.v[d] = !a_rig.dofLive[d] ? 0.0f : a_grips ? std::clamp((*a_grips)[std::size_t(f)], a_rig.lo[d], a_rig.hi[d]) : a_rig.lo[d];
        }
        if (a_thumb && a_rig.dofLive[GD(a_side, 0)]) v.v[GD(a_side, 0)] = std::clamp(*a_thumb, a_rig.lo[GD(a_side, 0)], a_rig.hi[GD(a_side, 0)]);
        if (a_rig.dofLive[TD(a_side)]) v.v[TD(a_side)] = a_thumbSpread ? std::clamp(*a_thumbSpread, a_rig.lo[TD(a_side)], a_rig.hi[TD(a_side)]) : a_rig.lo[TD(a_side)];
        if (a_shape > 0.0f && a_rig.dofLive[HS(a_side)]) v.v[HS(a_side)] = a_shape;   // the hand's shape as drawn
        Snap out = a_base;
        ArmFK(a_rig, a_an, v, a_side, kFingerJointBits, a_base, out, kFingerJointBits);
        const Frame H = FrameOf(a_base, SB(a_side, sHand));
        for (int f = 0; f < 5; ++f)
            for (int j = 0; j < 4; ++j) {
                const int   jb = Finger(a_side, f, (std::min)(j, 2));
                const Frame J = FrameOf(out, jb);
                const auto& fp = a_hs.fingers[std::size_t(f)];
                const int   i = kPad0 + f * 4 + j;
                hp.p[std::size_t(i)] = H.Local(J.At(j < 3 ? fp.pad[std::size_t(j)] : fp.tip));
                hp.on[std::size_t(i)] = a_rig.alive[std::size_t(jb)] && Finite(hp.p[std::size_t(i)]);
            }
        for (int k = 0; k < a_hs.nThumb; ++k) {
            const int jb = Finger(a_side, 0, a_hs.thumbJoint[std::size_t(k)]);
            const int i = kThumb0 + k;
            hp.p[std::size_t(i)] = H.Local(FrameOf(out, jb).At(a_hs.thumb[std::size_t(k)]));
            hp.on[std::size_t(i)] = a_rig.alive[std::size_t(jb)] && Finite(hp.p[std::size_t(i)]);
        }
        hp.on[kWrist] = hp.on[kForearm] = true;   // (from the bones: ProbeWorld)
        return hp;
    }

    // probe i's world point with the arm as a_s holds it; the wrist's and the forearm's are inside the arm (their depth: how
    // far under its skin, which they keep from the partner's)
    inline constexpr float kWristDepth = 1.6f, kForearmDepth = 2.2f;   // the hand bone's units
    inline V3 ProbeWorld(const Snap& a_s, int a_side, const HandProbes& a_hp, int i, float* a_depth = nullptr)
    {
        const Frame H = FrameOf(a_s, SB(a_side, sHand));
        if (a_depth) *a_depth = 0.0f;
        if (i == kWrist) {
            if (a_depth) *a_depth = kWristDepth * H.s;
            return H.t;
        }
        if (i == kForearm) {
            if (a_depth) *a_depth = kForearmDepth * H.s;
            return (H.t + a_s.t[SB(a_side, sForearm)]) * 0.5f;
        }
        return H.At(a_hp.p[std::size_t(i)]);
    }

    // where the arm is asked to put the hand: the palm point at S - N * press, the palm against N, the fingers along T;
    // no probe deeper than the tolerance into the stand-in (plus each probe's real-skin offset, a_bias)
    struct ArmTarget
    {
        V3           S, N{ 0, 0, 1 }, T{ 0, 1, 0 };
        float        press = 0.2f;
        float        tolerance = 0.25f;
        const Patch* patch = nullptr;   // null: no probe kept out
        const float* bias = nullptr;    // kProbes of them (null: none)
        // the palm rests (a flat or cupped hand, with a patch): not its point at S - N * press but every palm probe
        // there - each as far into the skin (the stand-in with its offset) as press less its own depth under the palm's
        // plane, in the least squares: on flat skin the very pose the palm point's press gives; on skin bending away under
        // it (a belly at a radius of 12, a cheek) the palm sinks as far as its middle may and tilts to lie along it, instead
        // of resting on its middle with its edges off. The palm point keeps its spot across the skin
        bool         rest = false;
        // each probe's own tolerance (kProbes of them; null: the tolerance) - the rise's path lets a probe as deep as
        // the user's own pose has it
        const float* tolerances = nullptr;
        // the pull toward the user's own arm (per rad squared) - a hand the assistant brought here keeps the arm its
        // template chose (kAssistPrior: the solve only lays the hand on, it finds no other arm)
        float        prior = 0.01f;
    };
    struct ArmResult
    {
        float cost = 0.0f;
        float palmMiss = 0.0f;    // the palm point from S - N * press
        float normalDeg = 0.0f;   // the palm's normal from -N
        float rollDeg = 0.0f;     // the fingers' way from T
        float deepest = 0.0f;     // the deepest probe (the stand-in, with its offset)
        int   iterations = 0;
        int   deepestProbe = -1;  // ... which
        std::uint8_t held = 0;    // the movements its last step held at a limit the cost pushed on (bit k: movement k)
    };

    inline constexpr float kWeightNormal = 4.0f, kWeightRoll = 2.0f, kWeightProbe = 3.0f, kPrior = 0.01f;
    inline constexpr float kAssistPrior = 0.5f;   // ArmTarget::prior for a hand the assistant brought
    // riding her motion: the spot slips over her skin under a palm the arm can't keep on it - to within kSlipLead of the
    // palm (across her skin), at most kSlipMost from where it was put (her bone's units) - and walks back there at kHomeSpeed
    // (units a second) once the arm can follow; a grip changes at most kGripRate a second (and 0.05 a frame). (kSlipLeast and
    // kHomeTau: unused)
    inline constexpr float kSlipLeast = 0.08f, kSlipMost = 6.0f, kHomeTau = 0.5f, kGripRate = 3.0f;
    // a resting palm (ArmTarget::rest): its probes' weight all together (as the palm point's press: an arm that can't
    // reach her pulls no probe into her), the normal's (lighter: the probes lay the palm), and how far off the skin a palm probe
    // is pulled down from
    inline constexpr float kWeightRest = 1.0f, kWeightNormalRest = 2.0f, kRestTop = 0.35f;
    inline constexpr float kSolveGain = 1e-6f;   // the least a solve's step must lower its cost by (SolveArm) ...
    inline constexpr float kSolveStop = 1e-5f;   // ... and once one gains less than this, it is done
    // the thumb's spread is searched in steps of this (rad), and moves at most kGripRate a second as a grip does
    inline constexpr float kThumbSpreadStep = 0.2f;
    // while it rises a probe may go this much deeper than the user's own pose has it (the depth limit: 0.3 - the stand-in's own
    // miss of her skin on the way is the rest), and one off her skin in it this far in at most
    inline constexpr float kRiseAllow = 0.1f, kRiseFloor = 0.1f;
    // a finger closing on a curve (a cheek, a limb) presses this far in - a grab (Grasp; the tolerance: 0.25); a pad
    // within this far in .. out of the skin rests on it
    inline constexpr float kGrabPress = 0.15f, kAlongIn = 0.3f, kAlongOut = 0.6f;
    inline constexpr int   kFarRetry = 15;   // a thumb not on a limb's far side looks for it again this many frames on
    inline constexpr int   kWarmHalvings = 3;   // a warm finger's step onto the skin or out of it, halved this many times (0.006 of a grip)
    inline constexpr float kLiftMost = 0.06f;   // ... and a drawn hand rises off a probe in too deep at most this much a frame (past the
    inline constexpr float kLiftMargin = 0.02f; // tolerance by this), and a palm held this far above its press asks less press
    inline constexpr float kPressSlack = 0.1f;
    inline constexpr float kSlipLead = 0.05f, kHomeSpeed = 3.0f;
    inline constexpr float kAssistEngage = 2.5f;   // a hand the assistant asks takes hold of her this near her skin (x its scale)
    inline constexpr float kKeepLead = 0.25f;   // ... a locked hand another drag must keep and can move (keepLead): its spot slips only past this
    // a baked hand whose palm its arm can't bring within this of its spot (her bone's units; the spot slipped as far as
    // it may) is no hand resting on her: it eases back at once (kRetakeHold of resting takes hold again) - never drawn fully off her
    inline constexpr float kEaseMiss = 0.25f;
    inline constexpr float kSelfOther = 0.5f;   // a hand on its owner's own body: its back this deep in another's body at most as it takes hold
    inline constexpr float kKeepAfter = 1.0f;   // s a locked hand still keeps where it rests after another drag (HandContact::keepFor)
    inline constexpr float kShapeRise = 3.0f;   // a resting hand relaxes into its shape this fast (a second: the assistant's own rate)
    inline constexpr float kEaseUp = 0.5f;   // ... and one riding her whose palm its arm can't hold down, this far over where it presses in
    inline constexpr float kEaseDeep = 1.0f;   // (... and one her motion pushes in past this, its arm unable to keep it out; past 0.3 for
                                               // the fail rule's 0.3 s too)
    // a hand rising onto her (or taking hold again) is drawn along the way between the user's hand and its resting one -
    // its palm point, its palm's way and its fingers' way blended (not the arm's movements one by one: two arms far apart,
    // mixed joint by joint, pass through what lies between); a class switch turns the fingers' way at most kTurnRate (rad/s)
    inline constexpr int   kRiseIterations = 6;
    inline constexpr int   kHardIterations = 8;   // (a placed hand's solve, on past the steady ones where her motion outran it)
    inline constexpr float kTurnRate = 3.0f;
    inline constexpr float kRollLead = 15.0f;   // deg: a placed hand's fingers' way follows the way it lies from this far off it
    // a baked hand on a moving partner (ContactPass): it lets go of her once its palm is this far off its spot (her bone's
    // units) this long (s); let go, it takes hold of her again once its palm has been off her skin this long (s); a stretch its arm
    // can't keep it on her (it eases back to where it was locked) ends once the arm has kept it there this long (s)
    inline constexpr float kBakedMiss = 2.0f, kBakedHold = 2.0f, kRearmHold = 1.0f, kRetakeHold = 1.0f;
    // a baked hand nobody holds that its arm can't keep on its spot stays drawn at the best its arm can do (its probes
    // kept out of her, its spot slipping over her skin within kSlipMost) - it eases back only once it has been beyond its arm's reach
    // kEaseAfter on end (s), and takes hold again only once its spot has been back in reach kRetakeHold on end; once it took hold
    // again, it takes hold another time no sooner than kRetakeEvery after that (an animation taking her out of its reach every loop:
    // never an ease and a take-hold over and over - a pumping hand)
    inline constexpr float kEaseAfter = 2.0f, kRetakeEvery = 10.0f;
    inline constexpr float kLiftRate = 3.0f;      // units a second a drawn hand may rise off a probe in too deep (kLiftMost a frame at least)
    inline constexpr float kRetakeRise = 0.15f;   // s, the rise taking hold again after an ease back (the first: 3 engage taus)
    // a hand taking hold fits there as the fail rule keeps one (ContactSettings::failDeep, failMiss: one taken deeper would rise
    // onto her and let go a moment later); its starts tried, it settles - its lift going on, nothing drawn - at most failHold, and at
    // least until each finger was grasped once on the arm it has (one finger a frame while it takes hold: kEngageFingers)
    inline constexpr int kEngageFingers = 5;
    // a placed hand's look grasps its fingers with at most this many looks at her real skin (Grasp's a_budget)
    inline constexpr int kGraspBudget = 10;
    // a look at her skin that changed nothing of the hand, bit for bit (its arm's movements, its grips, its spread, its press,
    // its spot in her bone, her bend there, its probes' reads) leaves it settled: with nothing it reads moving, the next look would
    // find the very same (a still frame - ContactSettings::stillHz). Settling to within a hair instead (1e-4) would leave the hand where
    // the looks every frame would go on easing it a little more - and a pose put back on her would come out elsewhere
    inline constexpr float kSettled = 0.0f;

    namespace detail
    {
        // the arm joints the solve needs turned - those that carry the hand or the forearm (the residuals read only
        // those two bones). The forearm's twist bones carry neither: turning them each try would be a third of the solve, and
        // nothing the solve reads comes out of them (the hand's and forearm's own turns are the very same, bit for bit:
        // no part of theirs is measured on a twist bone)
        template <class N>
        std::uint32_t PoseBits(const Rig<N>& a_rig, int a_side)
        {
            const int     hand = SB(a_side, sHand), fa = SB(a_side, sForearm), b0 = SB(a_side, 0);
            std::uint32_t bits = 0;
            for (int k = 0; k < kPerSide; ++k) {
                if (!((kArmJointBits >> k) & 1u)) continue;
                const int j = b0 + k;
                if (a_rig.sub[j][hand] || a_rig.sub[j][fa]) bits |= 1u << k;
            }
            return bits;
        }

        // how the arm's 7 movements move its hand at a pose - the solve's Jacobian worked out, not measured (central
        // differences took 14 poses of the arm an iteration; this is one). A joint turns its subtree about its own position, and
        // a part of a movement turns it about that part's axis as the joint's later parts and its ball leave it (the part's turn
        // sits inside the joint's rotation: q = B S3 S2 S1 S0, each stage its parts last-first - d q / d angle = [L a] x q, L
        // everything to the left of the part). The later joints' axes are measured on bones of the turned subtree, so they turn
        // with it: one movement moves the whole subtree rigidly about that line. Per movement: each such part's world axis
        // and pivot, by how much of the movement it turns (its share; 0 where its range clamps it)
        struct ArmMotion
        {
            struct Part
            {
                V3    w, piv;
                float s = 0.0f;
                bool  fa = false;   // the joint carries the forearm bone too (else only the hand)
            };
            std::array<std::array<Part, 4>, 7> part{};
            std::array<int, 7>                 n{};
            // a point the hand carries, a point the forearm carries: its velocity per unit of movement k; the hand's turn
            V3 Hand(int k, const V3& a_p) const
            {
                V3 v{};
                for (int i = 0; i < n[std::size_t(k)]; ++i) {
                    const auto& p = part[std::size_t(k)][std::size_t(i)];
                    v += Cross(p.w, a_p - p.piv) * p.s;
                }
                return v;
            }
            V3 Forearm(int k, const V3& a_p) const
            {
                V3 v{};
                for (int i = 0; i < n[std::size_t(k)]; ++i) {
                    const auto& p = part[std::size_t(k)][std::size_t(i)];
                    if (p.fa) v += Cross(p.w, a_p - p.piv) * p.s;
                }
                return v;
            }
            V3 Turn(int k) const
            {
                V3 v{};
                for (int i = 0; i < n[std::size_t(k)]; ++i) v += part[std::size_t(k)][std::size_t(i)].w * part[std::size_t(k)][std::size_t(i)].s;
                return v;
            }
        };
        // ArmFK(a_rig, a_an, a_val, a_side, a_bits, a_base, a_out, a_bits) to the bit (the same JointRotationOf, the same turns in the
        // same order), and each arm movement's parts on those joints recorded into a_m
        template <class N>
        void ArmFKMotion(const Rig<N>& a_rig, const Anatomy& a_an, const Values& a_val, int a_side, std::uint32_t a_bits, const Snap& a_base, Snap& a_out, ArmMotion& a_m)
        {
            a_m.n = {};
            const int b0 = SB(a_side, 0), hand = SB(a_side, sHand), fa = SB(a_side, sForearm);
            for (int k = 0; k < kPerSide; ++k)
                if ((a_bits >> k) & 1u) {
                    const int b = b0 + k;
                    a_out.R[b] = a_base.R[b], a_out.t[b] = a_base.t[b], a_out.s[b] = a_base.s[b];
                }
            auto mine = [&](int b) {
                const int k = b - b0;
                return k >= 0 && k < kPerSide && ((a_bits >> k) & 1u);
            };
            auto rot = [&](int b) -> const M3& { return mine(b) ? a_out.R[b] : a_base.R[b]; };
            auto slot = [&](int d) {
                for (int k = 0; k < 7; ++k)
                    if (ArmDof(a_side, k) == d) return k;
                return -1;
            };
            for (int k = 0; k < kPerSide; ++k) {
                if (!((a_bits >> k) & 1u)) continue;
                const int j = b0 + k;
                if (!a_rig.Has(j) || !a_rig.alive[j]) continue;
                // the joint's rotation, as JointRotationOf builds it, keeping each part's axis and turn
                struct Rec
                {
                    int   stage, slot;
                    V3    axis;
                    M3    A;
                    float s;
                };
                Rec         rec[16];
                int         nrec = 0;
                bool        any = false;
                M3          stages[4];
                const auto& jp = a_an.jointParts[j];
                for (int n = 0; n < jp.n; ++n) {
                    const int d = jp.dof[n], i = jp.part[n];
                    if (!a_rig.dofLive[d] || a_an.dofs[d].ball >= 0) continue;
                    const auto& p = a_an.dofs[d].parts[i];
                    const V3    axis = p.in == AxisIn::kBone ? rot(p.frame) * p.axis : rot(j) * p.axis;
                    const float ang = a_val.v[d] == 0.0f ? 0.0f : PartAngle(a_rig, a_an, a_val, d, i);
                    const float raw = p.share * a_val.v[d];
                    M3          A;
                    if (a_val.v[d] != 0.0f && ang != 0.0f) {
                        A = AxisAngle(axis, ang);
                        stages[p.stage] = A * stages[p.stage];
                        any = true;
                    }
                    const int sl = slot(d);
                    if (sl >= 0 && nrec < 16) rec[nrec++] = { p.stage, sl, Norm(axis, { 0.0f, 0.0f, 1.0f }), A, ang == raw ? p.share : 0.0f };
                }
                M3        q = stages[3] * stages[2] * stages[1] * stages[0];
                M3        B;   // the ball's turn (left of every stage)
                const int bk = a_an.ballOf[j];
                V3        wFlex{}, wAbd{};
                int       flexSlot = -1, abdSlot = -1;
                if (bk >= 0 && a_rig.balls[bk].valid) {
                    const auto& bd = a_an.balls[bk];
                    const float df = a_rig.dofLive[bd.flexDof] ? a_val.v[bd.flexDof] : 0.0f;
                    const float da = a_rig.dofLive[bd.abdDof] ? a_val.v[bd.abdDof] : 0.0f;
                    const M3    F = rot(bd.frame);
                    const float f0 = a_rig.balls[bk].flex;
                    if (df != 0.0f || da != 0.0f) {
                        const M3 local = AxisAngle(bd.aFlex, f0 + df) * AxisAngle(bd.aAbd, da) * AxisAngle(bd.aFlex, -f0);
                        B = F * local * F.T();
                        q = B * q;
                        any = true;
                    }
                    if (a_rig.dofLive[bd.flexDof]) flexSlot = slot(bd.flexDof), wFlex = Norm(F * bd.aFlex, { 0.0f, 0.0f, 1.0f });
                    if (a_rig.dofLive[bd.abdDof]) abdSlot = slot(bd.abdDof), wAbd = Norm(F * (AxisAngle(bd.aFlex, f0 + df) * bd.aAbd), { 0.0f, 0.0f, 1.0f });
                }
                const V3   piv = a_out.t[j];
                const bool carriesFa = a_rig.sub[j][fa], carriesHand = a_rig.sub[j][hand];
                auto       put = [&](int a_slot, const V3& a_w, float a_s) {
                    if (a_slot < 0 || !carriesHand || a_s == 0.0f) return;
                    auto& n = a_m.n[std::size_t(a_slot)];
                    if (n < 4) a_m.part[std::size_t(a_slot)][std::size_t(n++)] = { a_w, piv, a_s, carriesFa };
                };
                put(flexSlot, wFlex, 1.0f), put(abdSlot, wAbd, 1.0f);
                // the stages' parts: left to right (stage 3 first, each stage's last part first), L growing to the right
                M3 L = B;
                for (int st = 3; st >= 0; --st)
                    for (int r = nrec - 1; r >= 0; --r) {
                        if (rec[r].stage != st) continue;
                        put(rec[r].slot, Norm(L * rec[r].axis, rec[r].axis), rec[r].s);
                        L = L * rec[r].A;
                    }
                const M3 qo = Orthonormalize(q);
                if (!any || qo.IsIdentity(1e-7f) || !qo.Finite()) continue;
                for (int m = 0; m < kPerSide; ++m) {
                    if (!((a_bits >> m) & 1u)) continue;
                    const int b = b0 + m;
                    if (a_rig.sub[j][b] && a_rig.Has(b)) {
                        a_out.R[b] = qo * a_out.R[b];
                        a_out.t[b] = piv + qo * (a_out.t[b] - piv);
                    }
                }
            }
        }


        template <class N>
        struct ArmEval
        {
            const Rig<N>&     rig;
            const Anatomy&    an;
            int               side;
            const Snap&       base;
            const HandShape&  hs;
            const HandProbes& hp;
            const ArmTarget&  tg;
            Arm               user{}, lo{}, hi{};
            Values            v;
            Snap              out;
            std::uint32_t     bits = kArmJointBits;   // the arm joints turned (PoseBits)

            static constexpr int kMax = 9 + kProbes + 7 + 2 * kPalmProbes;

            void Pose(const Arm& x)
            {
                for (int k = 0; k < 7; ++k) v.v[ArmDof(side, k)] = x[std::size_t(k)];
                ArmFK(rig, an, v, side, bits, base, out, bits);
            }
            // the residuals at x (the pose is left in out)
            int Residuals(const Arm& x, float* r, ArmResult* a_res = nullptr)
            {
                Pose(x);
                const Frame H = FrameOf(out, SB(side, sHand));
                const V3    P = H.At(hs.palmPoint), n = Norm(H.Dir(hs.palmNormal), { 0, 0, 1 });
                const V3    f = Norm(Tangent(H.Dir(hs.fingerDir), n), { 0, 0, 1 });
                int         m = 0;
                // a resting palm (tg.rest): its point held to its spot across the skin only, its height and tilt the palm
                // probes' (below), its normal drawn more lightly toward the spot's (the probes lay it along the skin)
                const bool  rest = tg.rest && tg.patch;
                V3          dp = P - (tg.S - tg.N * tg.press);
                if (rest) dp = Tangent(dp, tg.N);
                const V3 dn = (n + tg.N) * (rest ? kWeightNormalRest : kWeightNormal), df = (f - tg.T) * kWeightRoll;
                for (const V3& d : { dp, dn, df }) r[m++] = d.x, r[m++] = d.y, r[m++] = d.z;
                float restErr = 0.0f;
                if (rest) {
                    // (each probe at its press, as much as the palm point's press weighs all together; and the palm's plane over a
                    // probe standing off past kRestTop pulled down as well - its edges onto skin bending away under them)
                    const float w = kWeightRest / std::sqrt(float((std::max)(hs.nPalm, 1)));
                    for (int i = 0; i < hs.nPalm; ++i) {
                        const int   k = kPalm0 + i;
                        const float d = tg.patch->Dist(H.At(hs.palm[std::size_t(i)])) + (tg.bias ? tg.bias[k] : 0.0f);
                        const float plane = d - Dot(hs.palmPoint - hs.palm[std::size_t(i)], hs.palmNormal) * H.s;   // (the palm's plane there)
                        r[m++] = w * (plane + tg.press), restErr += plane + tg.press;
                        r[m++] = w * (std::max)(0.0f, plane - kRestTop);
                    }
                    restErr /= float((std::max)(hs.nPalm, 1));
                }
                float deepest = 1e9f;
                int   deepestProbe = -1;
                if (tg.patch)
                    for (int i = 0; i < kProbes; ++i) {
                        if (!hp.on[std::size_t(i)]) continue;
                        float      depth = 0.0f;
                        const V3   w = ProbeWorld(out, side, hp, i, &depth);
                        const float d = tg.patch->Dist(w) - depth + (tg.bias ? tg.bias[i] : 0.0f);
                        if (d < deepest) deepest = d, deepestProbe = i;
                        r[m++] = kWeightProbe * (std::max)(0.0f, -(d + (tg.tolerances ? tg.tolerances[i] : tg.tolerance)));
                    }
                const float pw = std::sqrt(tg.prior);   // (the target's - kPrior but for a hand the assistant brought)
                for (int k = 0; k < 7; ++k) r[m++] = pw * (x[std::size_t(k)] - user[std::size_t(k)]);
                if (a_res) {
                    // (resting: off its spot across the skin, and its probes on average above where they rest)
                    a_res->palmMiss = rest ? std::sqrt(Dot(dp, dp) + (std::max)(restErr, 0.0f) * (std::max)(restErr, 0.0f)) : Len(dp);
                    a_res->normalDeg = AngleDeg(n, -tg.N);
                    a_res->rollDeg = AngleDeg(f, tg.T);
                    a_res->deepest = tg.patch ? deepest : 0.0f;
                    a_res->deepestProbe = deepestProbe;
                }
                return m;
            }
            // the residuals' Jacobian at x, row for row as Residuals lays them, worked out (ArmMotion: one pose of the arm,
            // where central differences took 14): a probe past its tolerance has the stand-in's normal there as its gradient, one
            // that isn't none (the side of its kink it is on)
            int Jacobian(const Arm& x, float (*a_J)[7])
            {
                for (int k = 0; k < 7; ++k) v.v[ArmDof(side, k)] = x[std::size_t(k)];
                ArmMotion mo;
                ArmFKMotion(rig, an, v, side, bits, base, out, mo);
                const Frame H = FrameOf(out, SB(side, sHand));
                const V3    P = H.At(hs.palmPoint), n = Norm(H.Dir(hs.palmNormal), { 0, 0, 1 });
                const V3    f = Norm(Tangent(H.Dir(hs.fingerDir), n), { 0, 0, 1 });
                const bool  rest = tg.rest && tg.patch;
                V3          turn[7];
                for (int k = 0; k < 7; ++k) turn[k] = mo.Turn(k);
                int m = 0;
                auto row = [&](const V3* a_col) {   // (3 rows: x, y, z of 7 columns)
                    for (int c = 0; c < 3; ++c, ++m)
                        for (int k = 0; k < 7; ++k) a_J[m][k] = c == 0 ? a_col[k].x : c == 1 ? a_col[k].y : a_col[k].z;
                };
                V3 col[7];
                for (int k = 0; k < 7; ++k) col[k] = rest ? Tangent(mo.Hand(k, P), tg.N) : mo.Hand(k, P);
                row(col);
                for (int k = 0; k < 7; ++k) col[k] = Cross(turn[k], n) * (rest ? kWeightNormalRest : kWeightNormal);
                row(col);
                for (int k = 0; k < 7; ++k) col[k] = Cross(turn[k], f) * kWeightRoll;
                row(col);
                if (rest) {
                    const float w = kWeightRest / std::sqrt(float((std::max)(hs.nPalm, 1)));
                    for (int i = 0; i < hs.nPalm; ++i) {
                        const int   k = kPalm0 + i;
                        const V3    q = H.At(hs.palm[std::size_t(i)]);
                        const float d = tg.patch->Dist(q) + (tg.bias ? tg.bias[k] : 0.0f);
                        const float plane = d - Dot(hs.palmPoint - hs.palm[std::size_t(i)], hs.palmNormal) * H.s;
                        const V3    g = tg.patch->Normal(q);
                        for (int j = 0; j < 7; ++j) a_J[m][j] = w * Dot(g, mo.Hand(j, q));
                        ++m;
                        for (int j = 0; j < 7; ++j) a_J[m][j] = plane - kRestTop > 0.0f ? a_J[m - 1][j] : 0.0f;
                        ++m;
                    }
                }
                if (tg.patch) {
                    const V3 fa = out.t[SB(side, sForearm)];
                    for (int i = 0; i < kProbes; ++i) {
                        if (!hp.on[std::size_t(i)]) continue;
                        float       depth = 0.0f;
                        const V3    w = ProbeWorld(out, side, hp, i, &depth);
                        const float d = tg.patch->Dist(w) - depth + (tg.bias ? tg.bias[i] : 0.0f);
                        const bool  in = -(d + (tg.tolerances ? tg.tolerances[i] : tg.tolerance)) > 0.0f;
                        if (!in) {
                            for (int j = 0; j < 7; ++j) a_J[m][j] = 0.0f;
                        } else {
                            const V3 g = tg.patch->Normal(w);
                            for (int j = 0; j < 7; ++j)
                                a_J[m][j] = -kWeightProbe * Dot(g, i == kForearm ? (mo.Hand(j, H.t) + mo.Forearm(j, fa)) * 0.5f : mo.Hand(j, w));
                        }
                        ++m;
                    }
                }
                const float pw = std::sqrt(tg.prior);
                for (int kk = 0; kk < 7; ++kk, ++m)
                    for (int k = 0; k < 7; ++k) a_J[m][k] = k == kk ? pw : 0.0f;
                return m;
            }
            float Cost(const Arm& x, float* r, int* a_m = nullptr)
            {
                const int m = Residuals(x, r);
                if (a_m) *a_m = m;
                double c = 0.0;
                for (int i = 0; i < m; ++i) c += double(r[i]) * r[i];
                return float(c);
            }
        };
    }

    // the arm's 7 movements onto a target: projected Levenberg-Marquardt inside [a_lo, a_hi], drawn toward a_user (the user's
    // own values: the elbow's swivel nearest what was asked), a_x the start and the answer; its Jacobian worked out
    // (ArmMotion - not central differences) on the arm's own forward kinematics (ArmFK - the hand bone exactly as
    // ComputeOps lays it). a_base: ArmBase(a_rig,
    // a_an, a_v, a_side, ...) with a_v the values the rest of the body is drawn with
    template <class N>
    ArmResult SolveArm(const Rig<N>& a_rig, const Anatomy& a_an, int a_side, const Snap& a_base, const Values& a_v, const HandShape& a_hs, const HandProbes& a_hp,
        const ArmTarget& a_tg, const Arm& a_user, const Arm& a_lo, const Arm& a_hi, Arm& a_x, int a_iterations)
    {
        detail::ArmEval<N> e{ a_rig, a_an, a_side, a_base, a_hs, a_hp, a_tg };
        e.user = a_user, e.lo = a_lo, e.hi = a_hi, e.v = a_v, e.out = a_base, e.bits = detail::PoseBits(a_rig, a_side);
        for (int k = 0; k < 7; ++k) a_x[std::size_t(k)] = std::clamp(std::isfinite(a_x[std::size_t(k)]) ? a_x[std::size_t(k)] : 0.0f, a_lo[std::size_t(k)], a_hi[std::size_t(k)]);
        constexpr int K = detail::ArmEval<N>::kMax;
        float         r0[K], r1[K];
        int           m = 0;
        float         c0 = e.Cost(a_x, r0, &m);
        float         mu = 1e-3f;
        int           it = 0;
        std::uint8_t  heldBits = 0;
        auto          prior = [&](const Arm& x) {
            float p = 0.0f;
            for (int k = 0; k < 7; ++k) p += a_tg.prior * (x[std::size_t(k)] - a_user[std::size_t(k)]) * (x[std::size_t(k)] - a_user[std::size_t(k)]);
            return p;
        };
        // (done once on the spot: the prior alone is left - within 2e-4, a hundredth of a unit: stopping anywhere within
        // 2e-3 (0.045) frame after frame makes a still hand shiver)
        for (; it < a_iterations && c0 - prior(a_x) > 2e-4f; ++it) {
            // (worked out at a_x - ArmMotion, one pose of the arm - where central differences of 0.5 deg took 14: those read a
            // float's step of the world's coordinates (0.004 out where she stands) as 0.2 a radian of the palm's motion)
            float J[K][7];
            e.Jacobian(a_x, J);
            double A[7][7]{}, g[7]{};
            for (int a = 0; a < 7; ++a) {
                for (int b = a; b < 7; ++b) {
                    double s = 0.0;
                    for (int i = 0; i < m; ++i) s += double(J[i][a]) * J[i][b];
                    A[a][b] = A[b][a] = s;
                }
                double s = 0.0;
                for (int i = 0; i < m; ++i) s += double(J[i][a]) * r0[i];
                g[a] = s;
            }
            // a movement at its limit that the cost pushes further out is held there for this step (an active set): the
            // step is solved for the others alone. Clamping a full step instead leaves the others where they went expecting
            // it to move - the solve stalls against the limit (a wrist at its deviation's end, a palm a unit off its spot),
            // though a pose the others can reach is right there
            bool held[7];
            heldBits = 0;
            for (int k = 0; k < 7; ++k) {
                held[k] = (a_x[std::size_t(k)] <= a_lo[std::size_t(k)] && g[k] > 0.0) || (a_x[std::size_t(k)] >= a_hi[std::size_t(k)] && g[k] < 0.0);
                heldBits |= std::uint8_t(held[k] ? 1u << k : 0u);
            }
            bool        improved = false;
            const float cBefore = c0;
            for (int tries = 0; tries < 6 && !improved; ++tries) {
                double M[7][7], b[7], dx[7];
                for (int a = 0; a < 7; ++a) {
                    for (int c = 0; c < 7; ++c) M[a][c] = held[a] || held[c] ? 0.0 : A[a][c];
                    M[a][a] = held[a] ? 1.0 : M[a][a] + mu * (1.0 + A[a][a]);
                    b[a] = held[a] ? 0.0 : -g[a];
                }
                if (!SF::detail::SolveN<7>(M, b, dx)) {
                    mu *= 8.0f;
                    continue;
                }
                Arm xn = a_x;
                for (int k = 0; k < 7; ++k) xn[std::size_t(k)] = std::clamp(float(a_x[std::size_t(k)] + dx[k]), a_lo[std::size_t(k)], a_hi[std::size_t(k)]);
                const float c1 = e.Cost(xn, r1);
                // (a step has to gain kSolveGain - a resting palm's cost keeps a floor (its probes can't all rest at
                // once on a curve), and steps gaining less than rounding would creep the arm on a frame no time passes in)
                if (c1 < c0 - kSolveGain && std::isfinite(c1)) {
                    a_x = xn, c0 = c1, mu = (std::max)(1e-6f, mu * 0.3f), improved = true;
                    std::copy(r1, r1 + m, r0);
                } else mu *= 8.0f;
            }
            if (!improved || cBefore - c0 < kSolveStop) break;   // (a step gaining less than kSolveStop: done)
        }
        ArmResult res;
        float     r[K];
        e.Residuals(a_x, r, &res);
        res.cost = c0, res.held = heldBits;
        res.iterations = it;
        return res;
    }

    // a ride (ContactPass, ContactSettings::lookHz) that leaves its palm this far off its spot (her bone's units) or a probe in
    // past the tolerance looks at her skin the next frame
    inline constexpr float kRideMiss = 0.15f;
    inline constexpr float kRideReach = 1.5f;   // ... her skin a ride reads: this far round its spot (her units)
    // ------------------------------------------------------------------------------------------------ the fingers
    // the fingers flex together (Grasp, ContactSettings::coupling): the most of grip a finger is left more open or more
    // closed than its neighbours (the index against the middle finger; the others against their neighbours' mean - a grip of 0.1 is
    // ~15 deg over a finger's three joints), and the deepest into her skin a finger is closed toward them
    inline constexpr float kCoupleIndex = 0.14f, kCoupleRest = 0.1f, kCoupleDeep = 0.3f;
    inline float CapFor(Kind k, const ContactSettings& cs)
    {
        switch (k) {
        case Kind::kWrap: return cs.capWrap;
        case Kind::kCup: return cs.capCup;
        case Kind::kConcave: return cs.capConcave;
        default: return cs.capFlat;
        }
    }

    // finger f's pads (each joint's and the tip) in the world, with a_s its pose
    inline int FingerPadsWorld(const Snap& a_s, int a_side, int a_f, const HandShape& a_hs, V3 (&a_out)[4])
    {
        const auto& fp = a_hs.fingers[std::size_t(a_f)];
        for (int j = 0; j < 3; ++j) a_out[j] = FrameOf(a_s, Finger(a_side, a_f, j)).At(fp.pad[std::size_t(j)]);
        a_out[3] = FrameOf(a_s, Finger(a_side, a_f, 2)).At(fp.tip);
        return 4;
    }
    // ... and every probe of it: its pads and tip ([3]), and for the thumb its other skin (for a finger its pad-side
    // edges - a_sides)
    inline int FingerProbesWorld(const Snap& a_s, int a_side, int a_f, const HandShape& a_hs, V3 (&a_out)[4 + kThumbProbes], bool a_sides = true)
    {
        V3 p[4];
        FingerPadsWorld(a_s, a_side, a_f, a_hs, p);
        int n = 0;
        for (const V3& q : p) a_out[n++] = q;
        if (a_f == 0)
            for (int k = 0; k < a_hs.nThumb; ++k) a_out[n++] = FrameOf(a_s, Finger(a_side, 0, a_hs.thumbJoint[std::size_t(k)])).At(a_hs.thumb[std::size_t(k)]);
        else if (a_sides) {   // a finger's pad-side edges (6 at most: within the thumb's room)
            const auto& fp = a_hs.fingers[std::size_t(a_f)];
            for (int k = 0; k < fp.nSide && n < 4 + kThumbProbes; ++k) a_out[n++] = FrameOf(a_s, Finger(a_side, a_f, fp.sideJoint[std::size_t(k)])).At(fp.side[std::size_t(k)]);
        }
        return n;
    }

    namespace detail
    {
        // finger f at grip a_grip (a_v the rest of the hand's values; a_hand the arm posed): its probes' least distance from the
        // stand-in (a ride's guess of how far off her skin it lies, with its offset from her skin at the last look)
        template <class N>
        float FingerOnPatch(const Rig<N>& a_rig, const Anatomy& a_an, Values& a_v, int a_side, int a_f, float a_grip, const Snap& a_hand, const HandShape& a_hs, const Patch& a_patch)
        {
            a_v.v[GD(a_side, a_f)] = a_grip;
            Snap fs = a_hand;
            ArmFK(a_rig, a_an, a_v, a_side, FingerJointBits(a_f), a_hand, fs, FingerJointBits(a_f));
            V3        p[4 + kThumbProbes];
            const int n = FingerProbesWorld(fs, a_side, a_f, a_hs, p);
            float     d = 9.0f;
            for (int k = 0; k < n; ++k) d = (std::min)(d, a_patch.Dist(p[k]));
            return d;
        }
        // ... and off a plane of her skin (a_p, a_n: the spot its deepest probe lay on at the last look, as her skin has
        // it now - SpotPlane)
        template <class N>
        float FingerOnPlane(const Rig<N>& a_rig, const Anatomy& a_an, Values& a_v, int a_side, int a_f, float a_grip, const Snap& a_hand, const HandShape& a_hs, const V3& a_p,
            const V3& a_n)
        {
            a_v.v[GD(a_side, a_f)] = a_grip;
            Snap fs = a_hand;
            ArmFK(a_rig, a_an, a_v, a_side, FingerJointBits(a_f), a_hand, fs, FingerJointBits(a_f));
            V3        p[4 + kThumbProbes];
            const int n = FingerProbesWorld(fs, a_side, a_f, a_hs, p);
            float     d = 9.0f;
            for (int k = 0; k < n; ++k) d = (std::min)(d, Dot(p[k] - a_p, a_n));
            return d;
        }
    }

    struct GraspResult
    {
        std::array<float, 5> deepest{};   // per finger: its deepest pad (+ outside)
        std::array<float, 5> tip{};       // ... its tip's distance
        int                  evaluations = 0;
        std::array<V3, 5>    at{};        // ... where that deepest probe is (world; grasped this call: mask)
        unsigned             mask = 0;    // the fingers grasped this call (bit f)
    };
    // what each finger held a frame ago (the warm start)
    struct GraspState
    {
        std::array<float, 5> grip{};
        std::array<bool, 5>  touch{};     // it found the skin (else it is relaxed)
        bool                 thumbFar = false;   // the thumb rests on a limb's far side
        bool                 have = false;
        float                thumbSpread = 0.0f; // the thumb's spread (TD): laid back out of flat skin, out round a limb's far side
        std::uint8_t         farWait = 0;        // looks since the thumb last looked for a limb's far side
        std::array<float, 5> deepest{}, tip{};   // each finger's measures at its last grasp (a warm look grasps half the fingers: GraspHalf)
        std::uint8_t         half = 0;           // ... the half this look grasps
        std::uint8_t         fresh = 0;          // fingers a fresh grasp asked for that haven't had their turn yet (bit f): searched anew then
    };

    // Each finger closes on the skin by its grip (on top of the user's curl, which a_v holds): from a relaxed 0.1, in 0.1
    // steps up to the class' cap, to its FIRST touch (a curled finger can pass a limb and come out beside the palm: the
    // distance isn't monotonic in the curl), then 8 halvings; in past the tolerance already at 0.1: opened till it isn't.
    // Nothing to touch: a relaxed 0.35. Warm (a_warm, a_g from last frame): kept while it still touches (-tolerance .. +0.05), else
    // stepped 0.05 at a time the way the skin went and halved - the full search when that finds nothing; a relaxed one is
    // kept while nothing is within 0.3. The thumb last, by its own curl: on a limb the fingers go around (a_limb: its axis,
    // centre and the palm's spot S) the touch nearest 0.1 on the limb's far side from the fingertips, where its curl can put
    // it there - else its first touch as any finger; on flat skin opened out of it.
    // a_hand: the arm as solved, its fingers at 0 (ArmFK of the arm onto ArmBase with fingers); a_v: the values drawn (the
    // user's, the arm's, the spread) - it leaves the grips in it; the joints' limits are the engine's (PartAngle).
    // a_coarse (the stand-in): the full search steps on it (free), then checks and halves on a_field (a few real looks, not
    // a step's each) - on a_field from the start where they disagree.
    // a_mask - the fingers grasped this call (bit f; the others as they were: their measures the last ones). A fresh grasp
    // (not a_warm) asks each finger for a fresh search: one left out of this call gets it on its own next turn
    // a_couple - the fingers closed together on the animation's own fingers too (a hand the assistant placed)
    template <class N>
    GraspResult Grasp(const Rig<N>& a_rig, const Anatomy& a_an, int a_side, const Snap& a_hand, Values& a_v, const HandShape& a_hs, Kind a_kind, const Field& a_field,
        const ContactSettings& a_cs, GraspState& a_g, bool a_warm, const Patch* a_limb = nullptr, const Field* a_coarse = nullptr, unsigned a_mask = 0x1Fu,
        int a_budget = 0, bool a_couple = false)
    {
        GraspResult g;
        // a_budget - looks at her real skin this call may take (0: no limit); once spent, the fingers not started yet are
        // left out (not in GraspResult::mask: the caller adds them to its next look's fingers - still taken in this order, index first and
        // the thumb last, so the last ones may wait some looks) and the thumb's spread steps stop (a hand resting on her: one look at it
        // with no limit can take 4 ms, its thumb stepping round a limb on her real skin)
        const auto spent = [&]() { return a_budget > 0 && g.evaluations >= a_budget; };
        Snap        fs = a_hand;
        const float tol = (std::min)(a_cs.tolerance, a_cs.fingerTolerance), maxD = 1.5f;   // (the fingers' own tolerance)
        if (!(a_warm && a_g.have)) a_g.fresh = 0x1Fu;
        // a point's angle about the limb's axis from the palm's spot (the far side: the other sign from the fingertips')
        auto around = [&](const V3& x) {
            const V3 ax = a_limb->axis, r0 = Norm(Tangent(a_limb->S - a_limb->center, ax)), r1 = Norm(Tangent(x - a_limb->center, ax));
            return std::atan2(Dot(Cross(r0, r1), ax), Dot(r0, r1));
        };
        float tipsSide = 0.0f;
        // the fingers this call grasps (a_mask; the caller's turns: half of them a look, one a frame taking hold); the others as
        // they were
        const unsigned mask = a_mask & 0x1Fu;
        g.mask = mask;
        for (int fi = 0; fi < 5; ++fi) {
            const int f = fi < 4 ? fi + 1 : 0;   // (the fingers, then the thumb)
            if (!((mask >> f) & 1u) || spent()) {
                g.mask &= ~(1u << f);   // (the budget spent - left out)
                g.deepest[std::size_t(f)] = a_g.deepest[std::size_t(f)], g.tip[std::size_t(f)] = a_g.tip[std::size_t(f)];
                continue;
            }
            // (warm only once a fresh grasp's search has been its own)
            const bool warm = a_g.have && !((a_g.fresh >> f) & 1u);
            a_g.fresh = std::uint8_t(a_g.fresh & ~(1u << f));
            const int d = GD(a_side, f);
            if (f == 0 && a_limb) {   // the fingertips' side of the limb
                // (a finger this call left out is where its grip has it - not the hand's own curl)
                for (int k = 1; k <= 4; ++k)
                    if (!((mask >> k) & 1u) && a_g.have && a_rig.dofLive[GD(a_side, k)]) {
                        a_v.v[GD(a_side, k)] = a_g.grip[std::size_t(k)];
                        ArmFK(a_rig, a_an, a_v, a_side, FingerJointBits(k), a_hand, fs, FingerJointBits(k));
                    }
                V3 tips{};
                for (int k = 1; k <= 4; ++k) {
                    V3 p[4];
                    FingerPadsWorld(fs, a_side, k, a_hs, p);
                    tips += p[3] * 0.25f;
                }
                tipsSide = around(tips);
            }
            float&    grip = a_g.grip[std::size_t(f)];
            bool&     touch = a_g.touch[std::size_t(f)];
            if (!a_rig.dofLive[d]) {
                grip = 0.0f, touch = false;
                continue;
            }
            const float lo = (std::max)(a_rig.lo[d], -1.6f), hi = (std::max)(lo, (std::min)(a_rig.hi[d], CapFor(a_kind, a_cs)));
            float       tipD = maxD;
            // a finger's pad-side edges too (a fresh search's steps: its pads alone - then checked)
            bool sides = true;
            // the grip looked at last, on which field, with which sides and thumb's spread, and what it found: asked again (the
            // touch kept, then checked for a tip deep in her, then measured - three looks at one grip), that answer - its finger laid
            // there anew, no look
            const Field* lastFd = nullptr;
            float        lastX = 0.0f, lastM = 0.0f, lastTip = maxD, lastSpread = 0.0f;
            bool         lastSides = false;
            V3           lastAt{}, atNow{};   // (where its deepest probe is)
            const auto   spreadNow = [&]() { return f == 0 ? a_v.v[TD(a_side)] : 0.0f; };
            auto        depthOn = [&](const Field& a_fd, float a_x) {
                if (lastFd == &a_fd && lastX == a_x && lastSides == sides && lastSpread == spreadNow()) {
                    a_v.v[d] = a_x;
                    ArmFK(a_rig, a_an, a_v, a_side, FingerJointBits(f), a_hand, fs, FingerJointBits(f));
                    tipD = lastTip, atNow = lastAt;
                    return lastM;
                }
                if (&a_fd == &a_field) ++g.evaluations;
                a_v.v[d] = a_x;
                ArmFK(a_rig, a_an, a_v, a_side, FingerJointBits(f), a_hand, fs, FingerJointBits(f));
                V3        p[4 + kThumbProbes];
                const int np = FingerProbesWorld(fs, a_side, f, a_hs, p, sides);
                float     m = maxD;
                atNow = p[3];
                for (int k = 0; k < np; ++k) {
                    const float x = a_fd(p[k], maxD);
                    if (x < m) m = x, atNow = p[k];
                    if (k == 3) tipD = x;
                }
                lastFd = &a_fd, lastX = a_x, lastM = m, lastTip = tipD, lastSides = sides, lastSpread = spreadNow(), lastAt = atNow;
                return m;
            };
            auto deepest = [&](float a_x) { return depthOn(a_field, a_x); };
            // halvings between a grip on one side of a depth and one past it (a_atOut: deepest > a_depth there): the side past
            // it, by a hair - the touch (a_depth 0), or the most a finger in at rest may stay closed (a_depth -tolerance)
            auto edge = [&](float a_atOut, float a_past, int a_n, float a_depth) {
                for (int q = 0; q < a_n; ++q) {
                    const float mid = 0.5f * (a_atOut + a_past);
                    (deepest(mid) > a_depth ? a_atOut : a_past) = mid;
                }
                return a_depth < 0.0f ? a_atOut : a_past;
            };
            // on a curve (a cheek, a limb) a finger closes on past its touch till it presses kGrabPress in - a grab:
            // its middle pads come down along the curve, not only its tip resting on it (on a cheek a touch alone leaves the near
            // pads 1 to 2 off, as a relaxed claw). On flat skin, and the thumb: its touch
            const float at = f != 0 && (a_kind == Kind::kCup || a_kind == Kind::kWrap) ? -kGrabPress : 0.0f;
            auto        search = [&]() -> float {
                struct Restore
                {
                    bool& b;
                    bool  was;
                    ~Restore() { b = was; }
                } restore{ sides, sides };
                sides = false;
                const float rest = std::clamp(0.1f, lo, hi);
                touch = true;
                const float d0 = deepest(rest);
                if (d0 < -tol) return deepest(lo) < -tol ? lo : edge(lo, rest, 10, -tol);   // in past the tolerance: opened till it isn't
                if (d0 <= at) return rest;                                                   // touching already (within it)
                if (a_coarse) {   // the steps on the stand-in; its first touch checked on the skin
                    for (float x = rest;;) {
                        const float b = (std::min)(x + 0.1f, hi);
                        if (b <= x) break;
                        if (depthOn(*a_coarse, b) <= at) {
                            if (deepest(b) <= at && (x <= rest || deepest(x) > at)) return edge(x, b, 8, at);
                            break;
                        }
                        x = b;
                    }
                }
                for (float x = rest;;) {
                    const float b = (std::min)(x + 0.1f, hi);
                    if (b <= x) break;
                    if (spent()) return std::clamp(grip, lo, hi);   // (a_budget spent - as it was; its next look goes on, warm)
                    if (deepest(b) <= at) return edge(x, b, 8, at);
                    x = b;
                }
                touch = false;
                return std::clamp(a_cs.relaxed, lo, hi);
            };
            // the thumb on a limb: is its tip on the far side at a_x (a_d: its deepest pad there)
            const bool thumbLimb = f == 0 && a_limb && a_kind == Kind::kWrap;
            // (on a_fd - her skin, or the stand-in: the thumb's spread steps search on it, then check on her skin)
            auto onFarSideOn = [&](const Field* a_fd, float a_x, float& a_d) {
                a_d = a_fd ? depthOn(*a_fd, a_x) : deepest(a_x);
                V3 p[4];
                FingerPadsWorld(fs, a_side, f, a_hs, p);
                return around(p[3]) * tipsSide < 0.0f;
            };
            auto onFarSide = [&](float a_x, float& a_d) { return onFarSideOn(nullptr, a_x, a_d); };
            // its first touch closing from 0.1, and opening from it - the nearer of those on the far side (NaN: neither is;
            // never past a touch, so never through the limb)
            auto farSearchOn = [&](const Field* a_fd) {
                const float nan = std::numeric_limits<float>::quiet_NaN(), rest = std::clamp(0.1f, lo, hi);
                auto        edgeOn = [&](float a_atOut, float a_past) {   // (edge, on a_fd)
                    for (int q = 0; q < 8; ++q) {
                        const float mid = 0.5f * (a_atOut + a_past);
                        ((a_fd ? depthOn(*a_fd, mid) : deepest(mid)) > 0.0f ? a_atOut : a_past) = mid;
                    }
                    return a_past;
                };
                float      d0 = 0.0f;
                const bool f0 = onFarSideOn(a_fd, rest, d0);
                if (d0 < -tol) return nan;
                if (d0 <= 0.0f) return f0 ? rest : nan;
                float best = nan;
                for (float dir : { 1.0f, -1.0f })
                    for (float x = rest;;) {
                        const float b = std::clamp(x + 0.1f * dir, lo, hi);
                        if (b == x || spent()) break;   // (a_budget spent - not found this call)
                        float bd = 0.0f;
                        onFarSideOn(a_fd, b, bd);
                        if (bd > 0.0f) {
                            x = b;
                            continue;
                        }
                        const float t = edgeOn(x, b);
                        float       td = 0.0f;
                        if (onFarSideOn(a_fd, t, td) && td >= -tol && (!(best == best) || std::fabs(t - rest) < std::fabs(best - rest))) best = t;
                        break;
                    }
                return best;
            };
            auto farSearch = [&]() { return farSearchOn(nullptr); };
            // ... at another spread: on the stand-in, its answer checked on her skin (and searched there only if the stand-in found one)
            auto farSearchSpread = [&]() {
                if (!a_coarse) return farSearch();
                const float t = farSearchOn(a_coarse);
                if (!(t == t)) return t;
                float td = 0.0f;
                if (onFarSide(t, td) && td >= -tol && td <= 0.05f) return t;
                return farSearch();
            };
            float c = std::numeric_limits<float>::quiet_NaN();
            bool  done = false;
            // the thumb's spread (TD) - the curl alone can't take the thumb out of the palm's plane (its first joint opens a
            // few degrees at most). Warm: as it was; else the user's
            const int   td = TD(a_side);
            const bool  spreadLive = f == 0 && a_rig.dofLive[td];
            float       sLo = spreadLive ? a_rig.lo[td] : 0.0f, sHi = spreadLive ? a_rig.hi[td] : 0.0f;
            // a hand in its relaxed shape spreads its thumb within the spread's own caps whatever the joints' freedom (the Free
            // mode's range, twice as wide, would turn it out past its first joint's own bend)
            if (spreadLive && a_rig.dofLive[HS(a_side)] && a_v.v[HS(a_side)] > 0.0f) {
                sLo = (std::max)(sLo, a_an.dofs[td].capLo), sHi = (std::min)(sHi, a_an.dofs[td].capHi);
                if (!(sLo <= sHi)) sLo = sHi = std::clamp(0.0f, a_rig.lo[td], a_rig.hi[td]);
            }
            const float sUser = spreadLive ? std::clamp(a_v.v[td], sLo, sHi) : 0.0f;
            float&      sp = a_g.thumbSpread;
            if (f == 0) {
                sp = spreadLive ? std::clamp(warm ? sp : sUser, sLo, sHi) : 0.0f;
                if (spreadLive) a_v.v[td] = sp;
            }
            // (... and every kFarRetry frames it looks for the far side again - the arm settles after it took hold)
            bool retry = false;
            if (thumbLimb && warm && !a_g.thumbFar && ++a_g.farWait >= kFarRetry) retry = true, a_g.farWait = 0;
            if (thumbLimb && (!warm || a_g.thumbFar || retry)) {   // (warm and not on the far side last frame: the touch it had, warm)
                if (warm) {
                    float      d0 = 0.0f;
                    const bool ff = onFarSide(std::clamp(grip, lo, hi), d0);
                    if (ff && d0 >= -tol && d0 <= 0.05f) c = std::clamp(grip, lo, hi);   // still on the far side, touching
                }
                if (!(c == c)) c = farSearch();
                // none there as the thumb is spread: spread out further toward the limb, a step at a time (a hand round a
                // neck: the thumb's way over her throat to its far side), the first that reaches; none: as it was
                if (!(c == c) && spreadLive) {
                    const float s0 = sp;
                    for (float s2 = s0 + kThumbSpreadStep; !(c == c) && !spent() && s2 < sHi + kThumbSpreadStep; s2 += kThumbSpreadStep) {
                        a_v.v[td] = sp = (std::min)(s2, sHi);
                        c = farSearchSpread();
                        if (sp >= sHi) break;
                    }
                    // (... and back: a thumb already spread round a thick limb reaches its far side lying further back)
                    for (float s2 = s0 - kThumbSpreadStep; !(c == c) && !spent() && s2 > sLo - kThumbSpreadStep; s2 -= kThumbSpreadStep) {
                        a_v.v[td] = sp = (std::max)(s2, sLo);
                        c = farSearchSpread();
                        if (sp <= sLo) break;
                    }
                    if (!(c == c)) a_v.v[td] = sp = s0;
                }
                a_g.thumbFar = c == c;
                if (a_g.thumbFar) touch = true, done = true;
            } else if (f == 0 && !thumbLimb) a_g.thumbFar = false;
            // not round a limb's far side: a thumb in past the tolerance as it is spread (at the grip it has) lies back toward
            // the index till it isn't - a hand flat on a belly, its thumb beside the palm, not under it holding it up
            if (spreadLive && !done) {
                const float g0 = warm ? std::clamp(grip, lo, hi) : std::clamp(0.1f, lo, hi);
                auto        at = [&](float a_s) {
                    a_v.v[td] = a_s;
                    return deepest(g0);
                };
                if (at(sp) < -tol) {
                    float in = sp, out = std::numeric_limits<float>::quiet_NaN();
                    for (;;) {
                        const float b = (std::max)(in - kThumbSpreadStep, sLo);
                        if (b >= in) break;
                        if (at(b) >= -tol) {
                            out = b;
                            break;
                        }
                        in = b;
                    }
                    if (out == out) {
                        for (int q = 0; q < 6; ++q) {
                            const float mid = 0.5f * (in + out);
                            (at(mid) >= -tol ? out : in) = mid;
                        }
                        sp = out;
                    } else sp = sLo;   // (as far back as it goes: its curl opens it the rest of the way, or says it can't)
                }
                a_v.v[td] = sp;
            }
            if (warm && !done) {
                const float g0 = std::clamp(grip, lo, hi);
                const float d0 = deepest(g0);
                if (!touch) {
                    if (d0 > 0.3f) c = g0;   // relaxed, nothing near
                } else if (d0 >= -tol && d0 <= 0.05f) {
                    c = g0;   // still touching
                } else if (d0 > 0.05f) {   // the skin went away: close on to it (a grab's press - at)
                    for (float a = g0, k = 0; k < 6; ++k) {
                        const float b = (std::min)(a + 0.05f, hi);
                        if (b <= a) break;
                        if (deepest(b) <= at) {
                            c = edge(a, b, kWarmHalvings, at);
                            break;
                        }
                        a = b;
                    }
                } else {   // in past the tolerance: opened till it isn't
                    for (float a = g0, k = 0; k < 6; ++k) {
                        const float b = (std::max)(a - 0.05f, lo);
                        if (b >= a) break;
                        if (deepest(b) >= -tol) {
                            c = edge(b, a, kWarmHalvings, -tol);
                            break;
                        }
                        a = b;
                    }
                }
            }
            const bool searched = !(c == c);
            if (searched) c = search();
            // the grip found with the finger's pad-side edges too - one in past the tolerance opens it till it isn't
            if (f != 0 && sides && deepest(c) < -tol)
                for (int k = 0; k < 8; ++k) {
                    const float b = (std::max)(c - 0.05f, lo);
                    if (b >= c) break;
                    if (deepest(b) >= -tol) {
                        c = edge(b, c, kWarmHalvings, -tol);   // (by a hair out: as warm keeps it)
                        break;
                    }
                    c = b;
                }
            // on a curve, a finger touching it closes on while more of it comes to rest along it - its pads and its tip
            // within -0.3 .. 0.6 of the skin, the more of them the better - and nothing of it past the tolerance: a grab lays the
            // finger along the cheek or round the neck, not only its tip (on a fresh search: warm, it keeps what it found)
            if (searched && f != 0 && touch && (a_kind == Kind::kCup || a_kind == Kind::kWrap)) {
                auto along = [&](float a_x, float& a_least) {
                    a_least = deepest(a_x);
                    V3 p[4];
                    FingerPadsWorld(fs, a_side, f, a_hs, p);
                    int n = 0;
                    for (const V3& q : p) {
                        const float x = a_field(q, maxD);
                        n += x >= -kAlongIn && x <= kAlongOut;
                    }
                    return n;
                };
                float     least = 0.0f;
                int       best = along(c, least);
                for (int k = 0; k < 6 && best < 4; ++k) {
                    const float b = (std::min)(c + 0.05f, hi);
                    if (b <= c) break;
                    float     lb = 0.0f;
                    const int nb = along(b, lb);
                    if (lb < -tol || nb <= best) break;
                    c = b, best = nb;
                }
            }
            // a finger deep in her (past what a short look sees - nothing near its tip, yet the tip across the skin from over
            // the palm) opens until it is out; one that can't says so (-9: the contact can't keep the hand there)
            bool stuck = false;
            if (a_field.inside && !spent()) {   // (a_budget spent - its next look asks)
                const V3 above = FrameOf(a_hand, SB(a_side, sHand)).At(a_hs.palmPoint - a_hs.palmNormal);   // (in the hand, over its palm: out of her)
                auto     tipIn = [&](float a_x) {
                    deepest(a_x);
                    if (tipD < maxD - 1e-4f) return false;   // (the short look sees its skin: that answer stands)
                    V3 p[4];
                    FingerPadsWorld(fs, a_side, f, a_hs, p);
                    return a_field.Inside(above, p[3]);
                };
                if (tipIn(c)) {
                    float x = c;
                    for (;;) {
                        const float b = (std::max)(x - 0.2f, lo);
                        if (b >= x) {
                            stuck = true;
                            break;
                        }
                        x = b;
                        if (!tipIn(x)) break;
                    }
                    c = x, touch = true;
                    if (f == 0) a_g.thumbFar = false;
                }
            }
            grip = c;
            g.deepest[std::size_t(f)] = stuck ? -9.0f : deepest(c);
            g.tip[std::size_t(f)] = tipD, g.at[std::size_t(f)] = atNow;
            a_g.deepest[std::size_t(f)] = g.deepest[std::size_t(f)], a_g.tip[std::size_t(f)] = tipD;
        }
        // the fingers close together (ContactSettings::coupling) - a hand's four fingers flex in one synergy, none left far
        // more open or more closed than its neighbour (a finger that found nothing to touch beside two that closed on her, a lone finger
        // curled in): two neighbours more than kCoupleIndex (the index and the middle finger) or kCoupleRest (the others) of grip apart
        // are brought together - the open one closed only as far as nothing of it goes kCoupleDeep into her skin (else the other opened
        // toward it, only as far as nothing of it goes in past the tolerance). The thumb is its own (its opposition, its spread); a finger
        // stuck in her (-9) is left as it is
        // (a hand in its relaxed shape - HS - or one the assistant placed, a_couple: on the animation's own fingers a grip is an offset
        // of its own)
        if (a_cs.coupling && a_rig.dofLive[HS(a_side)] && (a_v.v[HS(a_side)] > 0.0f || a_couple)) {
            auto live = [&](int f) { return a_rig.dofLive[GD(a_side, f)] && ((g.mask >> f) & 1u) && g.deepest[std::size_t(f)] > -8.0f; };
            auto range = [&](int f, float& a_lo, float& a_hi) {
                const int d = GD(a_side, f);
                a_lo = (std::max)(a_rig.lo[d], -1.6f), a_hi = (std::max)(a_lo, (std::min)(a_rig.hi[d], CapFor(a_kind, a_cs)));
            };
            // (finger f at grip a_x: its deepest probe, its tip, where - its bones in fs, a_v holding the grip)
            auto measure = [&](int f, float a_x, float& a_tip, V3& a_at) {
                a_v.v[GD(a_side, f)] = a_x;
                ArmFK(a_rig, a_an, a_v, a_side, FingerJointBits(f), a_hand, fs, FingerJointBits(f));
                V3        p[4 + kThumbProbes];
                const int np = FingerProbesWorld(fs, a_side, f, a_hs, p, true);
                float     m = maxD;
                a_tip = maxD, a_at = p[3];
                for (int k = 0; k < np; ++k) {
                    const float x = a_field(p[k], maxD);
                    if (x < m) m = x, a_at = p[k];
                    if (k == 3) a_tip = x;
                }
                ++g.evaluations;
                return m;
            };
            auto take = [&](int f, float a_x) {   // (a_x tried: kept where a_ok says so, else the finger back where it was)
                float tip = maxD;
                V3    at{};
                const float m = measure(f, a_x, tip, at);
                return std::tuple<float, float, V3>{ m, tip, at };
            };
            auto keep = [&](int f, float a_x, float a_m, float a_tip, const V3& a_at) {
                a_g.grip[std::size_t(f)] = a_x;
                g.deepest[std::size_t(f)] = a_g.deepest[std::size_t(f)] = a_m;
                g.tip[std::size_t(f)] = a_g.tip[std::size_t(f)] = a_tip, g.at[std::size_t(f)] = a_at;
                if (a_m <= 0.3f) a_g.touch[std::size_t(f)] = true;
            };
            auto back = [&](int f) {
                a_v.v[GD(a_side, f)] = a_g.grip[std::size_t(f)];
                ArmFK(a_rig, a_an, a_v, a_side, FingerJointBits(f), a_hand, fs, FingerJointBits(f));
            };
            // (each pair of neighbours - the index and the middle finger, the middle and the ring, the ring and the little finger - in turn:
            // the more open one closed toward the other as far as its tip allows, else the other opened toward it)
            auto gapOf = [](int a_f, int a_n) { return (std::min)(a_f, a_n) == 1 ? kCoupleIndex : kCoupleRest; };
            // (finger f's neighbour on the far side from n: -1 none)
            auto otherOf = [&](int f, int n) {
                const int o = f + (f - n);
                return o >= 1 && o <= 4 && a_rig.dofLive[GD(a_side, o)] ? o : -1;
            };
            // (finger f from a_from toward a_to: the whole way if nothing of it goes deeper in her than a_floor, else as far as it can -
            // halved three times; false: no way at all)
            auto step = [&](int f, float a_from, float a_to, float a_floor) {
                float good = a_from, bad = a_to, x = a_to, km = 0.0f, kt = 0.0f;
                V3    ka{};
                bool  any = false;
                for (int k = 0; k < 4; ++k) {
                    const auto [m, tip, at] = take(f, x);
                    if (m >= a_floor - 1e-4f) {
                        good = x, km = m, kt = tip, ka = at, any = true;
                        if (k == 0) break;
                    } else bad = x;
                    x = 0.5f * (good + bad);
                }
                const bool ok = any && std::fabs(good - a_from) > 0.02f;
                if (ok) keep(f, good, km, kt, ka);
                back(f);
                return ok;
            };
            for (int pass = 0; pass < 4; ++pass) {
                bool moved = false;
                for (int a = 1; a <= 3; ++a) {
                    const int b = a + 1;
                    if (!a_rig.dofLive[GD(a_side, a)] || !a_rig.dofLive[GD(a_side, b)]) continue;
                    const float t = gapOf(a, b);
                    const float ga = a_g.grip[std::size_t(a)], gb = a_g.grip[std::size_t(b)];
                    if (std::fabs(ga - gb) <= t + 1e-4f) continue;
                    const int open = ga < gb ? a : b, shut = open == a ? b : a;
                    const float go = a_g.grip[std::size_t(open)], gs = a_g.grip[std::size_t(shut)];
                    bool        done = false;
                    if (live(open)) {   // the open one closes toward the other - never past its other neighbour's gap (no back and forth)
                        float lo = 0.0f, hi = 0.0f;
                        range(open, lo, hi);
                        float     want = (std::min)(gs - t, hi);
                        const int on = otherOf(open, shut);
                        if (on >= 0) want = (std::min)(want, a_g.grip[std::size_t(on)] + gapOf(open, on));
                        if (want > go + 0.02f) done = step(open, go, want, -kCoupleDeep);
                        moved = moved || done;
                    }
                    if (!done && live(shut)) {   // (its tip would go into her: the other opens toward it - one this call grasps)
                        float lo = 0.0f, hi = 0.0f;
                        range(shut, lo, hi);
                        const float want = (std::max)(a_g.grip[std::size_t(open)] + t, lo);
                        // (no deeper in her than the tolerance - or than it lies now: a finger opened off a curve lifts)
                        const float floorIn = (std::min)(-tol, g.deepest[std::size_t(shut)]);
                        if (want < gs - 0.02f) moved = step(shut, gs, want, floorIn) || moved;
                    }
                }
                if (!moved) break;
            }
            // a cup closes as one - its ring and little fingers curled as far as the index and the middle finger (a natural cup's
            // little finger is never the open end of a staircase), at least as the relaxed hand has them, as far as nothing of them goes
            // kCoupleDeep into her skin
            if (a_kind == Kind::kCup && a_rig.dofLive[GD(a_side, 1)] && a_rig.dofLive[GD(a_side, 2)]) {
                const float m = 0.5f * (a_g.grip[1] + a_g.grip[2]);
                for (int f : { 3, 4 }) {
                    if (!live(f)) continue;
                    float lo = 0.0f, hi = 0.0f;
                    range(f, lo, hi);
                    const float go = a_g.grip[std::size_t(f)], want = std::clamp((std::max)(m, 0.0f), lo, hi);
                    if (want > go + 0.02f) step(f, go, want, -kCoupleDeep);
                }
            }
        }
        a_g.have = true;
        return g;
    }

    // ------------------------------------------------------------------------------------------------ the contact
    enum class Phase : std::uint8_t
    {
        kOff,
        kEngaging,    // seeds being tried; the weight rises once one is good
        kPlaced,
        kReleasing    // the weight easing back to 0 (the values held)
    };
    enum class Why : std::uint8_t
    {
        kNone,
        kLetGo,       // the user let go of it (or unlocked it), pulled it off, or she left
        kCantReach,   // the arm can't keep it on her skin there
        kDropped      // it can't be drawn (its arm cut, the option off)
    };

    // a spot ON one of her layers' meshes (Surface.h HitOn / WalkOn): which layer, its triangle and the barycentric weights
    // in it, and that mesh's size when the spot was taken (a layer list rebuilt finds the same mesh again by it; another mesh
    // there: the spot is gone)
    struct MeshSpot
    {
        std::int32_t  layer = -1;   // into her layers (-1: none)
        std::uint32_t tri = 0;
        float         bary[3]{};
        std::uint32_t verts = 0, tris = 0;
        const void*   mesh = nullptr;   // the mesh it is on (compared, never read through: a layer list rebuilt finds that very mesh)

        bool Ok() const { return layer >= 0; }
        bool Same(const MeshSpot& o) const { return layer == o.layer && tri == o.tri && bary[0] == o.bary[0] && bary[1] == o.bary[1] && bary[2] == o.bary[2]; }
    };
    inline MeshSpot SpotOf(std::span<const SF::Layer> a_layers, const SF::SkinHit& a_h)
    {
        MeshSpot s;
        if (!a_h.ok || a_h.capsule || a_h.layer < 0 || std::size_t(a_h.layer) >= a_layers.size() || !a_layers[std::size_t(a_h.layer)].mesh) return s;
        const SF::SurfaceMesh& m = *a_layers[std::size_t(a_h.layer)].mesh;
        if (a_h.tri >= m.tris.size()) return s;
        s.layer = a_h.layer, s.tri = a_h.tri, s.verts = m.Vertices(), s.tris = std::uint32_t(m.tris.size()), s.mesh = &m;
        for (int i = 0; i < 3; ++i) s.bary[i] = a_h.bary[i];
        return s;
    }
    // its layer this frame (null: gone - the spot is dropped). The very mesh it was taken on (its layer index first, then any
    // index - a rebuilt list shifts them); only once that mesh is in no layer, another of the same size (a mesh read again: a new one)
    inline const SF::Layer* SpotLayer(std::span<const SF::Layer> a_layers, MeshSpot& a_s)
    {
        if (!a_s.Ok()) return nullptr;
        auto same = [&](std::size_t i, bool a_own) {
            const auto& l = a_layers[i];
            return l.mesh && l.posed && SF::IsLayer(l.mesh->role) && l.mesh->Vertices() == a_s.verts && l.mesh->tris.size() == a_s.tris && a_s.tri < a_s.tris &&
                   (!a_own || static_cast<const void*>(l.mesh) == a_s.mesh);
        };
        for (const bool own : { true, false }) {
            if (std::size_t(a_s.layer) < a_layers.size() && same(std::size_t(a_s.layer), own)) {
                a_s.mesh = a_layers[std::size_t(a_s.layer)].mesh;
                return &a_layers[std::size_t(a_s.layer)];
            }
            for (std::size_t i = 0; i < a_layers.size(); ++i)
                if (same(i, own)) {
                    a_s.layer = std::int32_t(i), a_s.mesh = a_layers[i].mesh;
                    return &a_layers[i];
                }
            // (that mesh in no layer: another of its size only then)
            bool present = false;
            for (const auto& l : a_layers) present = present || static_cast<const void*>(l.mesh) == a_s.mesh;
            if (present) break;
        }
        a_s = MeshSpot{};
        return nullptr;
    }
    // the spot this frame on her skin (a_full: with its bones and curvature, as a query's hit); not ok: its triangle isn't skinned
    // this frame, or the spot is gone
    inline SF::SkinHit SpotHit(std::span<const SF::Layer> a_layers, MeshSpot& a_s, std::uint8_t a_skip, bool a_full = true)
    {
        const SF::Layer* l = SpotLayer(a_layers, a_s);
        if (!l) return {};
        SF::SkinHit h = SF::HitOn(*l->mesh, *l->posed, a_s.tri, a_s.bary, a_skip, a_full);
        if (h.ok) h.layer = a_s.layer;
        return h;
    }
    // walked over her skin by a_move (world units): how far it went
    inline float SpotWalk(std::span<const SF::Layer> a_layers, MeshSpot& a_s, const V3& a_move, std::uint8_t a_skip)
    {
        const SF::Layer* l = SpotLayer(a_layers, a_s);
        return l ? SF::WalkOn(*l->mesh, *l->posed, a_s.tri, a_s.bary, a_move, a_skip) : 0.0f;
    }
    // the spot's triangle as a frame this frame - the spot's point, its first edge's way, its face's normal: her skin
    // there as it moves, turns and slides (a riding hand is carried in it); false: its triangle isn't skinned this frame
    inline bool SpotFrame(std::span<const SF::Layer> a_layers, MeshSpot& a_s, Frame& a_out)
    {
        const SF::Layer* l = SpotLayer(a_layers, a_s);
        if (!l || a_s.tri >= l->mesh->tris.size()) return false;
        const auto&      c = l->mesh->tris[a_s.tri];
        const SF::Posed& ps = *l->posed;
        if (!ps.Has(c[0]) || !ps.Has(c[1]) || !ps.Has(c[2])) return false;
        const V3 a = ps.p[c[0]], b = ps.p[c[1]], d = ps.p[c[2]];
        const V3 x = b - a, z = Cross(b - a, d - a);
        if (!(Len(x) > 1e-6f) || !(Len(z) > 1e-9f) || !Finite(a) || !Finite(b) || !Finite(d)) return false;
        const V3 X = Norm(x), Z = Norm(z), Y = Cross(Z, X);
        a_out.R = M3::FromCols(X, Y, Z);
        a_out.t = a * a_s.bary[0] + b * a_s.bary[1] + d * a_s.bary[2];
        a_out.s = 1.0f;
        return true;
    }
    // the spot on her skin nearest a_x within a_max over her layers (the least signed distance, as LayerDistance): where a
    // finger's deepest probe lies on her (a ride follows her skin there) - false: none that near
    inline bool NearestSpot(std::span<const SF::Layer> a_layers, const V3& a_x, float a_max, std::uint8_t a_skip, MeshSpot& a_out)
    {
        a_out = MeshSpot{};
        float best = a_max;
        for (std::size_t i = 0; i < a_layers.size(); ++i) {
            const auto& l = a_layers[i];
            if (!l.mesh || !l.posed || !SF::IsLayer(l.mesh->role)) continue;
            std::uint32_t t = 0xFFFFFFFFu;
            float         b[3]{};
            const float   d = MeshDistance(*l.mesh, *l.posed, a_x, a_max, a_skip, &t, b);
            if (t >= l.mesh->tris.size() || !(d < best || !a_out.Ok())) continue;
            best = d;
            a_out.layer = std::int32_t(i), a_out.tri = t, a_out.verts = l.mesh->Vertices(), a_out.tris = std::uint32_t(l.mesh->tris.size()), a_out.mesh = l.mesh;
            for (int k = 0; k < 3; ++k) a_out.bary[k] = b[k];
        }
        return a_out.Ok();
    }
    // ... and that spot this frame as a plane - its point and its triangle's face (+ out of her): its corners as her skinning puts
    // them this frame, skinned alone where no chunk of theirs is in reach (Surface.h SkinnedAt). false: its mesh's bones weren't posed
    // this frame, or the spot is gone
    inline bool SpotPlane(std::span<const SF::Layer> a_layers, MeshSpot& a_s, V3& a_p, V3& a_n)
    {
        const SF::Layer* l = SpotLayer(a_layers, a_s);
        if (!l || a_s.tri >= l->mesh->tris.size()) return false;
        const auto& c = l->mesh->tris[a_s.tri];
        V3          q[3];
        for (int i = 0; i < 3; ++i)
            if (!SF::SkinnedAt(*l->mesh, *l->posed, c[std::size_t(i)], q[i])) return false;
        const V3 z = Cross(q[1] - q[0], q[2] - q[0]);
        if (!(Len(z) > 1e-9f)) return false;
        a_n = Norm(z);
        a_p = q[0] * a_s.bary[0] + q[1] * a_s.bary[1] + q[2] * a_s.bary[2];
        return Finite(a_p) && Finite(a_n);
    }

    struct HandContact
    {
        Phase                phase = Phase::kOff;
        std::uint32_t        partner = 0;                   // ContactActor::id
        // the spot: the partner's engine bone and, in its space (its units), the point, the outward normal, the fingers' way
        std::uint8_t         anchor = kNoBone;
        V3                   u, n{ 0, 0, 1 }, f{ 0, 1, 0 };
        // where it was put (placed, walked to by the user, put back from a profile), in the same space: the spot slides off
        // it only where the arm can't keep the palm on it (the spot slips under the palm, as a hand slips on skin), and eases
        // back to it once the arm can; this frame's slip (the solved palm's offset across her skin from the spot)
        V3                   home;
        V3                   slip;
        // the spot and where it was put, ON her mesh (u and home above: the same, in her bone's space this frame -
        // a profile's, the log's); the fingers' way a class switch turns to (fGoal, turning)
        MeshSpot             spot, homeSpot;
        V3                   fGoal{ 0, 1, 0 };
        bool                 turning = false;
        // ... and the arm a rise is drawn with this frame (the blend of the hand's frames: rising); the arm an eased hand falls from
        // (its solve goes on - tried from the seeds' starts too - while it is eased); the next start tried
        Arm                  riseArm{};
        bool                 rising = false;
        Arm                  fallArm{};
        std::uint8_t         reseed = 0;
        std::uint8_t         easeWhy = 0;   // the last ease back: 1 its palm off its spot across her skin, 2 off her skin, 3 in her, 4 failing (the log's)
        bool                 retake = false;   // ... and rising again after it (kRetakeRise)
        // what it rests on (curvature low-passed; its bend's way around, in the bone's space)
        Kind                 kind = Kind::kFlat;
        float                k1 = 0.0f, k2 = 0.0f;
        V3                   t1{ 1, 0, 0 };
        float                kindHold = 0.0f;
        bool                 around = false;
        // how much of it is drawn
        float                weight = 0.0f, wvel = 0.0f;
        float                ramp = 0.0f;                   // the rise so far (0..1: the weight is its smoothstep)
        // the hand as solved: its arm, its fingers' grips (and which touched), its spread
        Arm                  arm{};
        GraspState           grasp;
        float                spread = 0.0f;
        // the engage
        int                  seed = 0;
        float                best = 0.0f;
        bool                 good = false;
        bool                 backFirst = false;   // its back met the skin first: placed only if a seed turns the palm round
        std::uint8_t         attempt = 0;         // a limb's fingers' way tried: 0 as chosen, 1 the other way round, 2 the user's
                                                  // own way with a flat hand's grip (however it can: a neck between a jaw and a shoulder)
        bool                 restored = false;    // put back from a profile (its saved fingers' way kept: no other way tried)
        // timers (s)
        float                failTime = 0.0f, farTime = 0.0f, lostTime = 0.0f;
        Arm                  userPrev{};                    // the user's own arm a frame ago ...
        float                moving = 0.0f;                 // ... s left of "the user is moving it" (0.3 after any change)
        float                pressAdj = 0.0f;               // the press given back where the real skin pushes a probe out
        std::array<float, kProbes> bias{};                  // per probe: the real skin's distance - the stand-in's ...
        std::array<float, kProbes> seen{};                  // ... and that distance as last read (0: not read yet - read it)
        std::uint32_t        tick = 0;                      // frames placed (the probes far off the skin are read a quarter a frame, in turn)
        bool                 locked = false;                // baked into the user's locked pose (the bake's record - it outlives the
                                                            // contact: a baked hand that stops resting on her keeps its arm locked until the
                                                            // user unlocks it, and Unbake then frees exactly what the bake locked)
        std::array<bool, 7>  lockedArm{};                   // ... which arm movements that locked (an unlock of any lets go)
        bool                 gripsBaked = false;            // ... its grips and spread locked with it (let go once it rests on no one)
        std::uint8_t         priorLocks = 0;                // ... which of the arm's 7 movements (bits 0..6) and the spread (bit 7) were
        std::array<float, 8> priorTarget{};                 // the user's own locks before it, at what (Unbake puts them back)
        std::uint8_t         armLocks = 0;                  // the arm's locks a frame ago (bit k: kArmSideDofs[k]) ...
        std::uint8_t         lockAsk = 0;                   // ... and those the user locked while it rests, not baked yet (only those bake it)
        float                outTime = 0.0f;                // s a baked hand's palm has been out of its arm's reach of her (kBakedHold)
        bool                 eased = false;                 // a baked hand its arm can't keep on her: eased back to where it was locked ...
        float                holdTime = 0.0f;               // ... until its arm has kept it there this long (s; kRetakeHold)
        float                offSkin = 0.0f;                // s a baked hand let go of her has had its palm off her skin (it may take hold again)
        bool                 armed = true;                  // may engage (not after a failed try, until let go or pulled off)
        bool                 restoring = false;             // from a profile: put back onto her skin (within 4 units) first
        Why                  why = Why::kNone;              // the last release's reason
        V3                   lastPalm;                      // the user's palm a frame ago (where its path crossed the skin)
        float                lastDist = 1e9f;
        V3                   userLocal;                     // ... and while it rests, in her bone's space (the user's drag walks the spot by its motion)
        // this frame (the log and the checks)
        float                palmMiss = 0.0f, deepest = 0.0f, cost = 0.0f;
        int                  iterations = 0;
        int                  deepProbe = -1;                // which probe was the deepest on her real skin (kPalm0 ..: the log) ...
        int                  solveProbe = -1;               // ... and on the stand-in, as the arm was solved
        HandShape            authored;
        bool                 haveAuthored = false;
        // its looks at her real skin (ContactSettings::stillHz): s since the last; what it read then (a signature of her pose,
        // his, the user's values); whether that look left nothing to finish (no lift, no slip, no class to switch, held there)
        float                realAge = 0.0f;
        std::uint64_t        realSig = 0;
        bool                 realOk = false;
        float                missAcross = 0.0f, nearDrawn = 0.0f, restErr = 0.0f, upLook = 0.0f, handDeep = 0.0f;   // ... and what it measured then (a still frame's; a ride's)
        // riding her between looks (ContactSettings::lookHz): the spot's normal in its triangle's frame as the last look left it,
        // the hand's probes it solved with; whether that look leaves it free to ride
        V3                   rideN{ 0, 0, 1 };
        HandProbes           rideHp;
        bool                 rideOk = false;
        std::array<float, 5> gripGoal{};       // what its last look's grasp found (its grips drawn go on toward it)
        std::array<float, 5> fingerBias{};     // per finger, her real skin's offset from the stand-in under its drawn pads (a ride's guess)
        // (a ride that saw a finger going in marks that finger due - fingersDue, below - not every finger)
        float                thumbGoal = 0.0f;
        float                waitTime = 0.0f;   // s it has waited for the frame's turn to take hold (ContactSettings::engageSlots)
        // taking hold - s it has settled since its starts were tried, the fingers grasped since (kEngageFingers), the
        // finger the next frame grasps; whether its "can't reach" is a hand that reached her but can't rest there without going in
        float                settle = 0.0f;
        std::uint8_t         settleN = 0, graspTurn = 0;
        bool                 deepFail = false;
        float                offTime = 0.0f;   // ... s a look has seen a baked hand off her skin or its spot (it rides no more meanwhile)
        // ... per finger: where its deepest probe lay on her skin at the last look (a ride reads her skin there, skinned as it moves:
        // SpotPlane) and its offset then from that spot's plane
        std::array<MeshSpot, 5> tipSpot{};
        std::array<float, 5>    tipBias{};
        // s a baked hand has been beyond its arm's reach on end (kEaseAfter: it eases back then); s since it last took
        // hold again after an ease back (kRetakeEvery)
        float                   beyondTime = 0.0f, sinceRetake = 1e9f;
        // ... the fingers its next look grasps first (bit f: a ride saw it going in, a look measured it in her as drawn, or a look's
        // budget left it out)
        std::uint8_t            fingersDue = 0;
        // ... the hand's own skin probes (the palm's, its back's, the rest of it) nearest her at its last look: which, the spot each lay
        // over on her skin then, and its offset from that spot's plane - a ride reads her skin there as it moves (kRideGuards)
        std::array<std::int8_t, 4> guardK{ -1, -1, -1, -1 };
        std::array<MeshSpot, 4>    guardSpot{};
        std::array<float, 4>       guardBias{};
        // the posing assistant asks this hand to take hold of her (her ContactActor::id; 0: no one) - set every frame
        // before the pass (Assist.h Frame); what takes hold with ContactSettings::trigger 1
        std::uint32_t              assistPartner = 0;
        // LOCK RULE - a drag of another point goes on that must keep this locked hand where it rests (Assist.h Frame, set
        // every frame before the pass; the pass clears it): it neither eases back nor lets go of her nor lets its grips go meanwhile -
        // the drag is held back instead, the hand drawn at the best its arm can do
        bool                       keepOn = false;
        float                      keepFor = 0.0f;   // ... s it still keeps so after the drag (kKeepAfter)
        // ... and that drag's movements can move it (its spot's bone, or its own arm - set and cleared as keepOn): only then
        // its spot slips no sooner than kKeepLead (else kSlipLead, as with no drag)
        bool                       keepLead = false;
        float                      keepLeadFor = 0.0f;   // ... s it still slips so after that drag (kKeepAfter: what it moved eases back meanwhile)
        float                      shapeNow = 0.0f;  // its relaxed shape (HS) as its probes and its drawn hand have it (kShapeRise)
        // it took hold where the assistant asked: its arm stays the one the assistant's template chose (ArmTarget::prior
        // kAssistPrior) and a cup's fingers lie the way the hand came (not turned to the skin's own bend)
        bool                       assisted = false;
        bool                       unboxed = false;   // ... taking hold without its comfortable box (it couldn't inside it)

        bool Active() const { return phase != Phase::kOff; }
        bool Placed() const { return phase == Phase::kEngaging || phase == Phase::kPlaced; }
    };

    // ------------------------------------------------------------------------------------------------ the lock
    // the user locked a placed hand: its arm, grips and spread become locked movements of the user's pose, at the values drawn.
    // the bake keeps a record of the user's own locks among the arm's movements and the spread before it (not those the
    // user just locked to lock this hand, a_c.lockAsk) - Unbake puts exactly those back. A bake again (a baked hand that took hold
    // of her again) keeps the first one's record
    inline std::uint8_t BakeRecordDof(int a_side, int i) { return i < 7 ? ArmDof(a_side, i) : SD(a_side, dFingerSpread); }
    template <class N>
    void Bake(Rig<N>& a_rig, int a_side, HandContact& a_c)
    {
        if (!a_c.locked) {
            a_c.priorLocks = 0;
            for (int i = 0; i < 8; ++i) {
                const auto& st = a_rig.dof[BakeRecordDof(a_side, i)];
                if (st.locked && !(i < 7 && ((a_c.lockAsk >> i) & 1u))) a_c.priorLocks = std::uint8_t(a_c.priorLocks | (1u << i)), a_c.priorTarget[std::size_t(i)] = st.target;
            }
        }
        auto put = [&](int d, float a_value) {
            if (!a_rig.dofLive[d] || !std::isfinite(a_value)) return;
            auto& st = a_rig.dof[d];
            st.target = st.smooth = std::clamp(a_value, a_rig.lo[d], a_rig.hi[d]);
            st.vel = 0.0f;
            st.locked = st.touched = true;
        };
        for (int k = 0; k < 7; ++k) {
            put(ArmDof(a_side, k), a_c.arm[std::size_t(k)]);
            a_c.lockedArm[std::size_t(k)] = a_rig.dofLive[ArmDof(a_side, k)];
        }
        for (int f = 0; f < 5; ++f) put(GD(a_side, f), a_c.grasp.grip[std::size_t(f)]);
        put(SD(a_side, dFingerSpread), a_c.spread);
        put(TD(a_side), a_c.grasp.thumbSpread);   // the thumb's spread, as its grips
        if (a_rig.hand[std::size_t(a_side)].shape > 0.0f) put(HS(a_side), a_rig.hand[std::size_t(a_side)].shape);   // its shape, as its grips
        a_c.locked = a_c.gripsBaked = true;
        a_c.lockAsk = 0;
    }
    // ... and let go of all of that (eases back, as an unlocked point does). The user's own locks from before the bake
    // stay, back at their own values (one the user has unlocked since stays unlocked); everything else the bake locked lets go
    template <class N>
    void Unbake(Rig<N>& a_rig, int a_side, HandContact& a_c)
    {
        for (int i = 0; i < 8; ++i) {
            auto& st = a_rig.dof[BakeRecordDof(a_side, i)];
            if (!((a_c.priorLocks >> i) & 1u)) st.locked = false;
            else if (st.locked && !st.held) st.target = a_c.priorTarget[std::size_t(i)];
        }
        for (int f = 0; f < 5; ++f) a_rig.dof[GD(a_side, f)].locked = false;
        a_rig.dof[TD(a_side)].locked = false;   // the thumb's spread too
        a_rig.dof[HS(a_side)].locked = false;   // the hand's shape too
        a_c.locked = a_c.gripsBaked = false;
        a_c.lockedArm = {};
        a_c.priorLocks = a_c.lockAsk = 0;
    }
    // a baked hand that rests on no one any more (it can't reach her, she left, her skin or her bone is gone, the option
    // off, a profile without her): its grips let go - they close on her, on nothing they are a fist - and its spread is the
    // user's again. The arm stays as it was locked, and so does the record: the user's unlock still frees what the bake locked
    template <class N>
    void LetGoGrips(Rig<N>& a_rig, int a_side, HandContact& a_c)
    {
        if (!a_c.gripsBaked) return;
        for (int f = 0; f < 5; ++f) a_rig.dof[GD(a_side, f)].locked = false;
        a_rig.dof[TD(a_side)].locked = false;   // the thumb's spread too
        a_rig.dof[HS(a_side)].locked = false;   // the hand's shape too
        auto& sp = a_rig.dof[SD(a_side, dFingerSpread)];
        if (!((a_c.priorLocks >> 7) & 1u)) sp.locked = false;
        else if (sp.locked && !sp.held) sp.target = a_c.priorTarget[7];
        a_c.gripsBaked = false;
    }
    // the record dropped, the locks left as they are (a profile just set every lock anew)
    inline void ForgetBake(HandContact& a_c)
    {
        a_c.locked = a_c.gripsBaked = false;
        a_c.lockedArm = {};
        a_c.priorLocks = a_c.lockAsk = 0;
    }
    // what a contact keeps from the one before it on that hand (a new engage, a drop): the authored hand, the bake's record,
    // the arm's locks a frame ago
    inline void CarryRecord(const HandContact& a_from, HandContact& a_to)
    {
        a_to.authored = a_from.authored, a_to.haveAuthored = a_from.haveAuthored;
        a_to.locked = a_from.locked, a_to.gripsBaked = a_from.gripsBaked, a_to.lockedArm = a_from.lockedArm;
        a_to.priorLocks = a_from.priorLocks, a_to.priorTarget = a_from.priorTarget;
        a_to.armLocks = a_from.armLocks;
    }

    // ------------------------------------------------------------------------------------------------ profiles
    // A locked contact in a stage's profile, as lines a profile keeps (Profiles.h ParseStage: "<position> <name> = <number>"):
    //   <pos> left hand on <her bone's node name> = <her position in the scene>
    //   <pos> left hand on x | y | z | nx | ny | nz | fx | fy | fz = <the spot in that bone's space (its units)>
    //   <pos> left hand on kind = 0 flat, 1 wrap, 2 cup, 3 concave
    // An older build keeps such lines and applies none of them (no movement has those names).
    struct SavedContact
    {
        int         partner = -1;   // her position in the scene
        std::string bone;           // the anchor's node name (an engine bone)
        V3          u, n, f;
        Kind        kind = Kind::kFlat;
    };
    inline std::string ContactName(int a_side, std::string_view a_what) { return std::string(a_side == 0 ? "left" : "right") + " hand on " + std::string(a_what); }
    inline constexpr const char* kContactFields[9] = { "x", "y", "z", "nx", "ny", "nz", "fx", "fy", "fz" };

    // the lines, appended as V{ position, name, value } (Profiles.h's ProfileValue)
    template <class V>
    void ContactLines(std::vector<V>& a_out, int a_position, int a_side, const SavedContact& a_c)
    {
        if (a_c.bone.empty() || a_c.partner < 0) return;
        a_out.push_back(V{ a_position, ContactName(a_side, a_c.bone), float(a_c.partner) });
        const float v[9] = { a_c.u.x, a_c.u.y, a_c.u.z, a_c.n.x, a_c.n.y, a_c.n.z, a_c.f.x, a_c.f.y, a_c.f.z };
        for (int i = 0; i < 9; ++i) a_out.push_back(V{ a_position, ContactName(a_side, kContactFields[i]), v[i] });
        a_out.push_back(V{ a_position, ContactName(a_side, "kind"), float(int(a_c.kind)) });
    }
    // a_slot's lines of one position and side (V: .position, .movement, .value); false: none there, or not all of them
    template <class V>
    bool ParseContactLines(const std::vector<V>& a_slot, int a_position, int a_side, const Anatomy& a_an, SavedContact& a_out)
    {
        a_out = {};
        const std::string prefix = ContactName(a_side, "");
        float             v[9]{};
        int               have = 0;   // bit i: field i, 9: kind, 10: the bone
        for (const V& x : a_slot) {
            if (x.position != a_position || x.movement.size() <= prefix.size() || x.movement.compare(0, prefix.size(), prefix) != 0 || !std::isfinite(x.value)) continue;
            const std::string_view what = std::string_view(x.movement).substr(prefix.size());
            bool                   field = false;
            for (int i = 0; i < 9; ++i)
                if (what == kContactFields[i]) v[i] = x.value, have |= 1 << i, field = true;
            if (field) continue;
            if (what == "kind") {
                const int k = int(x.value);
                if (float(k) == x.value && k >= 0 && k <= 3) a_out.kind = Kind(k), have |= 1 << 9;
                continue;
            }
            for (int b = 0; b < kBoneCount; ++b)
                if (what == a_an.boneNames[std::size_t(b)]) {
                    const int p = int(x.value);
                    if (float(p) == x.value && p >= 0 && p <= 32) a_out.bone = a_an.boneNames[std::size_t(b)], a_out.partner = p, have |= 1 << 10;
                }
        }
        if (have != (1 << 11) - 1) {
            a_out = {};
            return false;
        }
        a_out.u = { v[0], v[1], v[2] }, a_out.n = Norm({ v[3], v[4], v[5] }, { 0, 0, 1 }), a_out.f = Norm({ v[6], v[7], v[8] }, { 0, 1, 0 });
        return true;
    }
    // a placed, locked contact as it would be saved (false: nothing to save)
    inline bool SavedOf(const HandContact& a_c, const Anatomy& a_an, int a_partnerPosition, SavedContact& a_out)
    {
        a_out = {};
        if (!a_c.Placed() || !a_c.locked || a_c.anchor >= kBoneCount || a_partnerPosition < 0) return false;
        a_out.partner = a_partnerPosition, a_out.bone = a_an.boneNames[a_c.anchor], a_out.u = a_c.u, a_out.n = a_c.n, a_out.f = a_c.f, a_out.kind = a_c.kind;
        return true;
    }
    // a saved contact put back (after the profile's own values were applied: the arm's locked movements are its fallback):
    // it engages again on her (a_partner, her ContactActor::id) and stays locked
    template <class N>
    void RestoreContact(HandContact& a_c, const SavedContact& a_s, std::uint32_t a_partner, const Rig<N>& a_rig, const Anatomy& a_an, int a_side)
    {
        std::uint8_t bone = kNoBone;
        for (int b = 0; b < kBoneCount; ++b)
            if (a_s.bone == a_an.boneNames[std::size_t(b)]) bone = std::uint8_t(b);
        if (bone == kNoBone) return;
        HandContact c;
        c.authored = a_c.authored, c.haveAuthored = a_c.haveAuthored;
        c.phase = Phase::kEngaging, c.restoring = c.restored = true, c.partner = a_partner;
        c.anchor = bone, c.u = c.home = a_s.u, c.n = Norm(a_s.n, { 0, 0, 1 }), c.f = Norm(a_s.f, { 0, 1, 0 }), c.kind = a_s.kind;
        c.locked = true;
        // the grips the profile locked are this contact's (let go if it can't be put back); no lock of the user's from before
        // it (the profile set every lock anew)
        c.gripsBaked = true;
        for (int k = 0; k < 7; ++k) {
            c.lockedArm[std::size_t(k)] = a_rig.dof[ArmDof(a_side, k)].locked;
            if (c.lockedArm[std::size_t(k)]) c.armLocks = std::uint8_t(c.armLocks | (1u << k));
        }
        for (int k = 0; k < 7; ++k) c.arm[std::size_t(k)] = a_rig.dof[ArmDof(a_side, k)].target;
        a_c = c;
    }

    // ------------------------------------------------------------------------------------------------ the pass
    // one actor, as the pass sees it: whose hands may be placed, and on whom (its layers)
    template <class N>
    struct ContactActor
    {
        Rig<N>*                         rig = nullptr;        // this frame, after PostFrameA
        std::uint32_t                   id = 0;               // who it is (the same every frame, never 0)
        std::array<HandContact, 2>*     contacts = nullptr;   // its hands' contacts (kept by the caller, over a 3D rebuild too)
        std::array<const HandShape*, 2> shape{};              // its hands from its own hand mesh (null / not ok: the authored hand)
        // as someone a hand rests on: her layers (Surface.h), and how this frame's are skinned within the hands' reach
        // (main.cpp: CarriedWorlds + Skin per mesh; false: no surface this frame)
        std::span<const SF::Layer>      layers;
        const void*                     ctx = nullptr;
        bool (*prepare)(const void* a_ctx, std::span<const SF::Sphere> a_reach) = nullptr;
    };

    struct ContactEvent
    {
        enum class What : std::uint8_t
        {
            kPlaced,
            kCantReach,
            kLetGo
        };
        What          what = What::kPlaced;
        std::uint32_t owner = 0, partner = 0;
        std::uint8_t  side = 0;
        Kind          kind = Kind::kFlat;
        float         radius = 0.0f;   // the limb's / the cup's (0: flat)
        bool          around = false;  // a limb: the fingers around it (else along)
        std::uint8_t  anchor = kNoBone;
        bool          fromMesh = false;
        bool          quiet = false;   // the log's only - a baked hand the scene took out of its reach (nothing on the HUD)
        bool          deep = false;    // "can't reach" - it reached her, but can't rest there without going into her skin
    };

    struct ContactStats
    {
        int partners = 0;     // skinned this frame
        int checks = 0;       // hands checked for a touch
        int engaging = 0, placed = 0, releasing = 0;
        int fieldQueries = 0;
        int looking = 0, riding = 0, still = 0;   // hands resting on someone that looked at her skin, rode her, stayed still
        // where the pass' time went this frame (ms): her skin skinned (prepare), the arm solved, it checked on her skin (and
        // the spot slipped), the fingers closed
        double prepareMs = 0.0, solveMs = 0.0, checkMs = 0.0, graspMs = 0.0;
    };

    // the part of her a bone is (the log's words)
    inline const char* RegionOf(int a_bone)
    {
        if (a_bone == kPelvis) return "hips";
        if (a_bone == kSpine0 || a_bone == kSpine1) return "waist";
        if (a_bone == kSpine2) return "chest";
        if (a_bone == kNeck) return "neck";
        if (a_bone == kHead) return "head";
        if (a_bone == kPreBreastL || a_bone == kPreBreastR) return "breast";
        if (a_bone == kRoot || a_bone == kCOM || a_bone >= kBoneCount) return "body";
        switch ((a_bone - kSideBase) % kPerSide) {
        case sClavicle: return "shoulder";
        case sUpperArm: return "upper arm";
        case sForearm:
        case sForearmTwist1:
        case sForearmTwist2: return "forearm";
        case sThigh: return "thigh";
        case sCalf: return "calf";
        case sFoot:
        case sToe: return "foot";
        default: return "hand";
        }
    }
    // "<owner>'s left hand on <partner>'s waist (cylinder r 9.8, fingers around) - placed" / "... can't reach <partner> there" / "... let go of <partner>"
    inline std::string EventLine(const ContactEvent& a_e, std::string_view a_owner, std::string_view a_partner)
    {
        const char* hand = a_e.side == 0 ? "left" : "right";
        char        buf[320];
        if (a_e.what == ContactEvent::What::kPlaced) {
            char shape[96];
            if (a_e.kind == Kind::kWrap) std::snprintf(shape, sizeof shape, "cylinder r %.1f, fingers %s", double(a_e.radius), a_e.around ? "around" : "along");
            else if (a_e.kind == Kind::kCup) std::snprintf(shape, sizeof shape, "cup r %.1f", double(a_e.radius));
            else std::snprintf(shape, sizeof shape, "%s", a_e.kind == Kind::kConcave ? "concave" : "flat");
            std::snprintf(buf, sizeof buf, "%.*s's %s hand on %.*s's %s (%s%s) - placed", int(a_owner.size()), a_owner.data(), hand, int(a_partner.size()), a_partner.data(),
                RegionOf(a_e.anchor), shape, a_e.fromMesh ? "" : ", our own hand shape");
        } else if (a_e.what == ContactEvent::What::kCantReach) {
            // (one that reached her but would go into her skin there says so)
            if (a_e.deep)
                std::snprintf(buf, sizeof buf, "%.*s's %s hand can't rest on %.*s there without going in - let go", int(a_owner.size()), a_owner.data(), hand, int(a_partner.size()),
                    a_partner.data());
            else std::snprintf(buf, sizeof buf, "%.*s's %s hand can't reach %.*s there - let go", int(a_owner.size()), a_owner.data(), hand, int(a_partner.size()), a_partner.data());
        } else {
            std::snprintf(buf, sizeof buf, "%.*s's %s hand let go of %.*s", int(a_owner.size()), a_owner.data(), hand, int(a_partner.size()), a_partner.data());
        }
        return buf;
    }
    // the HUD's: "left hand can't reach her there" (a_her: the partner is a woman)
    inline std::string HudLine(const ContactEvent& a_e, bool a_her)
    {
        if (a_e.what != ContactEvent::What::kCantReach || a_e.quiet) return {};
        return std::string(a_e.side == 0 ? "left" : "right") + (a_e.deep ? " hand can't rest on " : " hand can't reach ") + (a_her ? "her" : "him") + " there";
    }

    // a hand on its owner's own body (the assistant asks for it: Assist.h's self placement) reads his skin as anyone's
    // (a_skip: SkipFor - his hands, an arm of his whose hand rests on someone) and never the reaching side's arm: it moves after the
    // query (a hand on it would chase itself)
    inline constexpr std::uint8_t SideArm(int a_side)
    {
        return a_side == 0 ? static_cast<std::uint8_t>(SF::kCatArmL | SF::kCatForearmL | SF::kCatHandL) : static_cast<std::uint8_t>(SF::kCatArmR | SF::kCatForearmR | SF::kCatHandR);
    }
    inline constexpr std::uint8_t OwnSkip(std::uint8_t a_skip, int a_side) { return static_cast<std::uint8_t>(a_skip | SideArm(a_side)); }
    // ... the hand's own contact on his own body reads neither of his arms: the other one moves as well (dragged, posed across
    // him: a hand resting on his chest is never "in his skin" for an arm passing over it - the posing assistant keeps that arm off it)
    inline constexpr std::uint8_t SelfSkip(std::uint8_t a_skip) { return static_cast<std::uint8_t>(a_skip | SideArm(0) | SideArm(1)); }

    namespace detail
    {
        // the hand may rest on its owner's own body - the assistant asks for it, or it rests (rested) there
        template <class A>
        bool OwnBody(const A& a_e, const HandContact& a_c)
        {
            return a_e.id != 0 && (a_c.assistPartner == a_e.id || a_c.partner == a_e.id);
        }
        // a hand resting on someone laid in its relaxed shape (ContactSettings::shape): one the assistant brought, and one
        // whose shape the user's pose holds already (a baked hand put back, a profile's) - a hand placed any other way keeps the
        // animation's fingers, its grips on them, as ever
        template <class N>
        bool Shaped(const Rig<N>& a_rig, int a_side, const HandContact& a_c, const Values& a_user, const ContactSettings& a_cs)
        {
            return a_cs.shape && a_rig.dofLive[HS(a_side)] && (a_c.assisted || a_user.v[HS(a_side)] > 0.5f);
        }
        // the hand can be drawn: its point is shown and live, its arm's movements and bones are there
        template <class N>
        bool HandUsable(const Rig<N>& a_rig, int a_side)
        {
            if (!a_rig.handleLive[SH(a_side, hHand)]) return false;
            for (int k = 0; k < 7; ++k)
                if (!a_rig.dofLive[ArmDof(a_side, k)]) return false;
            for (int b : { int(sUpperArm), int(sForearm), int(sHand) })
                if (!a_rig.alive[SB(a_side, b)]) return false;
            return true;
        }
        // the user poses this hand: one of its arm's movements held (a drag, a wheel), or its hand point's own movements
        // locked - the wrist's bend or sideways (the forearm's twist is the forearm point's too). An arm locked only above the
        // hand (its upper arm, its forearm) carries a hand the animation moves: that hand is the animation's, never placed (the
        // pass adds a baked hand and a lock asked for while it rests)
        template <class N>
        bool ArmPosed(const Rig<N>& a_rig, int a_side, bool* a_held = nullptr, bool* a_locked = nullptr)
        {
            bool held = false;
            for (int k = 0; k < 7; ++k) held |= a_rig.dof[ArmDof(a_side, k)].held;
            const bool locked = a_rig.dof[SD(a_side, dWristFlex)].locked || a_rig.dof[SD(a_side, dWristDev)].locked;
            if (a_held) *a_held = held;
            if (a_locked) *a_locked = locked;
            return held || locked;
        }
        // the arm's locks as bits (kArmSideDofs' order)
        template <class N>
        std::uint8_t ArmLockBits(const Rig<N>& a_rig, int a_side)
        {
            std::uint8_t b = 0;
            for (int k = 0; k < 7; ++k)
                if (a_rig.dof[ArmDof(a_side, k)].locked) b = std::uint8_t(b | (1u << k));
            return b;
        }
        // the least distance from a point to any of her live bones
        template <class N>
        float BoneDistance(const Rig<N>& a_rig, const V3& a_x)
        {
            float d2 = 3e38f;
            for (int b = 0; b < kBoneCount; ++b)
                if (a_rig.Has(b) && a_rig.alive[std::size_t(b)]) {
                    const V3 d = a_rig.post.t[std::size_t(b)] - a_x;
                    d2 = (std::min)(d2, Dot(d, d));
                }
            return std::sqrt(d2);
        }
        // a signature of a pose (its bits): a hand's look at her skin is due again when what it read has changed
        inline std::uint64_t SigOf(std::uint64_t h, const void* a_p, std::size_t a_bytes)
        {
            const auto* w = static_cast<const std::uint32_t*>(a_p);
            for (std::size_t i = 0; i < a_bytes / 4; ++i) h = (h ^ w[i]) * 0x100000001B3ull;
            return h;
        }
        inline std::uint64_t SigOf(std::uint64_t h, const Snap& a_s)
        {
            h = SigOf(h, a_s.R.data(), sizeof(a_s.R));
            h = SigOf(h, a_s.t.data(), sizeof(a_s.t));
            return SigOf(h, a_s.s.data(), sizeof(a_s.s));
        }
        // the weight rising: a smoothstep over 3 engage taus (0.36 s) - the feel of a first-order 0.12 s rise (engageTau), but it
        // lands on 1 exactly (the solved hand itself, not 1 % of the user's pose still in it)
        inline void Rise(HandContact& c, float dt, const ContactSettings& cs)
        {
            if (!(dt > 0.0f)) return;
            if (c.ramp <= 0.0f && c.weight > 0.0f) {   // (a weight already there: the ramp from where it is)
                float lo = 0.0f, hi = 1.0f;
                for (int k = 0; k < 20; ++k) (Smoothstep(0.0f, 1.0f, 0.5f * (lo + hi)) < c.weight ? lo : hi) = 0.5f * (lo + hi);
                c.ramp = 0.5f * (lo + hi);
            }
            // (taking hold again after an ease back, kRetakeRise - the way there is the hand's frames blended)
            c.ramp = (std::min)(1.0f, c.ramp + dt / (std::max)(1e-3f, c.retake ? kRetakeRise : 3.0f * cs.engageTau));
            if (c.ramp >= 1.0f) c.retake = false;
            c.weight = c.ramp >= 1.0f ? 1.0f : Smoothstep(0.0f, 1.0f, c.ramp);
            c.wvel = 0.0f;
        }
        // a unit direction turned from a toward b by the fraction t of the angle between them (opposite ways: about
        // a direction square to a)
        inline V3 SlerpDir(const V3& a, const V3& b, float t)
        {
            const float d = std::clamp(Dot(a, b), -1.0f, 1.0f);
            if (d > 0.9995f) return Norm(a + (b - a) * t, b);
            if (d < -0.9995f) {
                const V3 p = Norm(Cross(a, std::fabs(a.z) < 0.9f ? V3{ 0, 0, 1 } : V3{ 1, 0, 0 }), { 1, 0, 0 });
                return Norm(a * std::cos(kPi * t) + p * std::sin(kPi * t), b);
            }
            const float th = std::acos(d), s = std::sin(th);
            return Norm(a * (std::sin((1.0f - t) * th) / s) + b * (std::sin(t * th) / s), b);
        }
        // eases its weight back to 0 as a let-go point does (critically damped, the engine's return speed)
        inline void Fall(HandContact& c, float dt, const Tuning& tu)
        {
            if (!(dt > 0.0f)) return;
            float x = c.weight, v = c.wvel;
            c.ramp = 0.0f;
            CriticalStep(x, v, tu.returnSpeed, (std::min)(dt, 0.25f));
            c.weight = x, c.wvel = v;
            if (c.weight < 1e-4f && std::fabs(c.wvel) < 1e-3f) c.weight = 0.0f, c.wvel = 0.0f;
            c.weight = std::clamp(c.weight, 0.0f, 1.0f);
        }
    }

    // a placed hand's arm range for its solve (ContactPass; LOCK RULE's look ahead: KeepMiss) - this frame's range; a hand the
    // assistant brought keeps its elbow (never folded through), its forearm's twist and its wrist inside their comfortable bands - each a
    // total, as wide as the assistant's own arm a_ua needs (its arm lies inside them: the palm is laid on her from there, no corkscrewed
    // forearm, no broken wrist) - and its upper arm's twist within 25 deg of the assistant's (the elbow stays where the assistant put it,
    // never flipped up to lay the palm)
    template <class N>
    void ArmBox(const Rig<N>& a_rig, const Anatomy& a_an, int a_side, const HandContact& a_c, const Arm& a_ua, bool a_keepOn, const ContactSettings& a_cs, Arm& a_lo, Arm& a_hi)
    {
        const int s = a_side;
        for (int k = 0; k < 7; ++k) a_lo[std::size_t(k)] = a_rig.lo[ArmDof(s, k)], a_hi[std::size_t(k)] = a_rig.hi[ArmDof(s, k)];
        if (!(a_c.assisted && a_cs.assistBox && !a_c.unboxed)) return;
        struct Band
        {
            int   k;
            float lo, hi;
        };
        for (const Band b : { Band{ 3, Deg(0.0f), Deg(145.0f) }, Band{ 4, Deg(-60.0f), Deg(60.0f) }, Band{ 5, Deg(-40.0f), Deg(40.0f) }, Band{ 6, Deg(-22.0f), Deg(26.0f) } }) {
            const int         d = ArmDof(s, b.k);
            const std::size_t k = std::size_t(b.k);
            if (!a_an.dofs[d].limited) continue;
            const float m = a_rig.measured[d], u = a_ua[k];
            a_lo[k] = (std::max)(a_lo[k], (std::min)(b.lo - m, u)), a_hi[k] = (std::min)(a_hi[k], (std::max)(b.hi - m, u));
            if (!(a_lo[k] <= a_hi[k])) a_lo[k] = a_hi[k] = std::clamp(u, a_rig.lo[d], a_rig.hi[d]);
        }
        // (a locked hand - its arm the bake's - never outside it where her motion and his carried it since, and while another drag
        // must keep it there - keepOn - as far again about the arm it has now: it follows them)
        float tlo = a_ua[2] - Deg(25.0f), thi = a_ua[2] + Deg(25.0f);
        if (a_c.locked) tlo = (std::min)(tlo, a_c.arm[2] - (a_keepOn ? Deg(25.0f) : 0.0f)), thi = (std::max)(thi, a_c.arm[2] + (a_keepOn ? Deg(25.0f) : 0.0f));
        a_lo[2] = (std::max)(a_lo[2], (std::min)(tlo, a_hi[2])), a_hi[2] = (std::min)(a_hi[2], (std::max)(thi, a_lo[2]));
    }

    // LOCK RULE's look ahead (Assist.h Block) - a locked hand resting on someone, its owner's values a_user (as another drag would
    // leave him: the dragged one's own, else as he is) and its spot at a_S, facing a_N, its fingers along a_T (as that drag would carry
    // it; a_t1: its skin's bend's way, HandContact::t1, as carried): how far off its spot the contact's next steady solve would leave its
    // palm - that very solve from the arm it has (its range and comfortable box with another drag keeping it, its turn a frame, its pull
    // toward the arm it rests with), on her skin there as its last look left it (nothing of her read). Its bone's units
    template <class N>
    float KeepMiss(const Rig<N>& a_rig, const Anatomy& a_an, int a_side, const HandContact& a_c, const HandShape& a_hs, const Values& a_user, const V3& a_S, const V3& a_N,
        const V3& a_T, const V3& a_t1, const ContactSettings& a_cs, float a_dt)
    {
        if (!a_hs.ok || !Finite(a_S) || !Finite(a_N)) return 0.0f;
        Snap base;
        ArmBase(a_rig, a_an, a_user, a_side, true, base, true);
        const Arm ua = ArmValues(a_rig, a_user, a_side);
        Arm       lo{}, hi{}, blo{}, bhi{};
        ArmBox(a_rig, a_an, a_side, a_c, ua, true, a_cs, lo, hi);
        const float most = a_cs.rate * (std::max)(a_dt, 1.0f / 120.0f);
        for (int k = 0; k < 7; ++k) {
            const std::size_t i = std::size_t(k);
            blo[i] = (std::max)(lo[i], a_c.arm[i] - most), bhi[i] = (std::min)(hi[i], a_c.arm[i] + most);
            if (!(blo[i] <= bhi[i])) blo[i] = bhi[i] = std::clamp(a_c.arm[i], lo[i], hi[i]);
        }
        ArmTarget tg;
        const V3 n = Norm(a_N, { 0, 0, 1 });
        tg.S = a_S, tg.N = n, tg.T = Norm(Tangent(a_T, n), Norm(Cross(n, { 0, 0, 1 }), { 1, 0, 0 })), tg.press = a_cs.press - a_c.pressAdj, tg.tolerance = a_cs.tolerance;
        if (a_c.assisted) tg.prior = kAssistPrior;
        // (her skin there as its last look left it - its kind and bend, round the spot where the drag carries it - and the hand's probes it
        // rides with: a resting palm laid as the contact lays it, its probes kept out of that skin)
        const V3    t1 = Norm(Tangent(a_t1, n), Norm(Cross(n, { 0, 0, 1 }), { 1, 0, 0 }));
        const Patch patch = PatchOf(a_c.kind, a_S, n, Cross(n, t1), a_c.k1, a_c.k2);
        HandProbes  hp{};
        if (a_c.rideOk) hp = a_c.rideHp, tg.patch = &patch, tg.bias = a_c.bias.data(), tg.rest = a_c.kind != Kind::kWrap;
        Arm x = a_c.arm;
        const ArmResult  r = SolveArm(a_rig, a_an, a_side, base, a_user, a_hs, hp, tg, ua, blo, bhi, x, a_cs.steadyIterations + kHardIterations);
        return std::isfinite(r.palmMiss) ? r.palmMiss : 9.0f;
    }

    // the whole frame's pass (main.cpp: after every actor's PostFrameA, before every actor's PostFrameB; a_actors: the
    // actors of one scene, each one's partners all the others). Writes each actor's Rig::hand and its contacts, nothing
    // else of the rig (Bake / Unbake: the dof states of a hand locked or unlocked this frame). An undrawn actor's hands
    // stay as they are; with the option off, or no posed hand near anyone, nothing is read and every weight is 0.
    template <class N>
    void ContactPass(std::span<ContactActor<N>> a_actors, const Anatomy& a_an, const ContactSettings& a_cs, float a_dt, const Tuning& a_tu,
        std::vector<ContactEvent>* a_events = nullptr, ContactStats* a_stats = nullptr)
    {
        const float dt = std::isfinite(a_dt) ? std::clamp(a_dt, 0.0f, 0.25f) : 0.0f;
        ContactStats st;
        using Clock = std::chrono::steady_clock;
        auto msSince = [](Clock::time_point a_t) { return std::chrono::duration<double, std::milli>(Clock::now() - a_t).count(); };
        auto         event = [&](const ContactActor<N>& e, int s, const HandContact& c, ContactEvent::What w, bool a_mesh, bool a_quiet = false) {
            if (!a_events) return;
            ContactEvent ev;
            ev.what = w, ev.owner = e.id, ev.partner = c.partner, ev.side = std::uint8_t(s), ev.kind = c.kind, ev.around = c.around, ev.anchor = c.anchor, ev.fromMesh = a_mesh;
            ev.quiet = a_quiet, ev.deep = w == ContactEvent::What::kCantReach && c.deepFail;
            ev.radius = c.kind == Kind::kWrap ? 1.0f / (std::max)(c.k1, 1e-3f) : c.kind == Kind::kCup ? 2.0f / (std::max)(c.k1 + c.k2, 1e-3f) : 0.0f;
            a_events->push_back(ev);
        };
        auto find = [&](std::uint32_t id) -> ContactActor<N>* {
            for (auto& a : a_actors)
                if (a.id == id && a.rig) return &a;
            return nullptr;
        };
        // (a baked hand that lets go of her keeps its record and its arm's locks; its grips let go - LetGoGrips)
        auto release = [&](ContactActor<N>& e, int s, HandContact& c, Why w) {
            if (c.phase == Phase::kOff || c.phase == Phase::kReleasing) return;
            const bool wasPlaced = c.phase == Phase::kPlaced || c.good;
            c.phase = Phase::kReleasing, c.why = w;
            c.armed = w != Why::kCantReach;
            if (c.eased) c.arm = c.fallArm;   // (an eased hand let go falls on from where it is drawn)
            c.lockAsk = 0, c.outTime = c.offSkin = c.holdTime = 0.0f, c.eased = false;
            // (a baked hand the scene took out of its reach while the user isn't holding it: the log's, not the HUD's)
            bool held = false;
            detail::ArmPosed(*e.rig, s, &held);
            const bool quiet = c.locked && !held;
            if (c.locked) LetGoGrips(*e.rig, s, c);
            if (w == Why::kCantReach && !c.backFirst) event(e, s, c, ContactEvent::What::kCantReach, true, quiet);
            else if (w == Why::kLetGo && wasPlaced) event(e, s, c, ContactEvent::What::kLetGo, true);
        };
        auto drop = [&](ContactActor<N>& e, int s, HandContact& c) {   // at once (it can't be drawn)
            if (c.phase == Phase::kPlaced) event(e, s, c, ContactEvent::What::kLetGo, true);
            if (c.locked) LetGoGrips(*e.rig, s, c);
            HandContact n;
            CarryRecord(c, n);
            n.why = Why::kDropped;
            c = n;
            e.rig->hand[std::size_t(s)] = HandBlend{};
        };

        // 1. each hand: can it take part, is it posed, its shape, its user-layer palm; who it may be near
        struct Work
        {
            bool             can = false, posing = false, held = false, locked = false;
            bool             idle = false;   // couldn't reach her there, waits for the user's hand (nothing read)
            bool             still = false;  // resting, nothing it reads moved since its last look at her skin: as it is (stillHz)
            std::uint64_t    sig = 0;        // what it reads, this frame (detail::SigOf)
            bool             needTurn = false, wait = false;   // taking hold of someone near: needs the frame's turn; didn't get it
            bool             ride = false;   // riding her this frame (ContactSettings::lookHz): her skin under its spot alone
            bool             easedIdle = false;   // eased back, its look not due: it falls as it does, nothing read
            bool             lookDue = false;     // riding (or eased) with its look due by the clock alone: it waits for a look slot
            bool             rideCan = false;     // ... and, not given one, may ride a frame more (else it idles eased)
            const HandShape* hs = nullptr;
            Frame            user;
            V3               palm;
            float            reach = 10.0f;
        };
        std::vector<std::array<Work, 2>> work(a_actors.size());
        std::vector<std::vector<SF::Sphere>> spheres(a_actors.size());
        bool any = false;
        // each actor's pose as a hand on her reads it (her post, which of her hands rest) and as an owner's arm is solved
        // from it (his pre, his values and ranges) - worked out once a frame, for the hands that may skip a look at her skin
        std::vector<std::uint64_t> sigHer(a_actors.size(), 0), sigHis(a_actors.size(), 0);
        auto herSig = [&](std::size_t p) {
            if (!sigHer[p]) {
                const auto& q = a_actors[p];
                const int   hands = q.contacts ? ((*q.contacts)[0].Placed() ? 1 : 0) | ((*q.contacts)[1].Placed() ? 2 : 0) : 0;
                std::uint64_t h = detail::SigOf(0xCBF29CE484222325ull + std::uint64_t(hands), q.rig->post);
                for (const auto& l : q.layers) {   // (her skins: the same ones, as many vertices - a garment put on or taken off)
                    const std::uintptr_t id[2] = { reinterpret_cast<std::uintptr_t>(l.mesh), l.mesh ? l.mesh->Vertices() : 0u };
                    h = detail::SigOf(h, id, sizeof(id));
                }
                sigHer[p] = h | 1u;
            }
            return sigHer[p];
        };
        auto hisSig = [&](std::size_t p) {
            if (!sigHis[p]) {
                const auto&  r = *a_actors[p].rig;
                const Values v = CurrentValues(r);
                std::uint64_t h = detail::SigOf(0x84222325CBF29CE4ull, r.pre);
                h = detail::SigOf(h, v.v.data(), sizeof(v.v));
                h = detail::SigOf(h, r.lo.data(), sizeof(r.lo));
                sigHis[p] = detail::SigOf(h, r.hi.data(), sizeof(r.hi)) | 1u;
            }
            return sigHis[p];
        };
        // whose skin a hand needs: its partner's (placed), or anyone's it is near (a touch) - a_push: asks for it (else only
        // tells whether it would)
        auto reachOut = [&](std::size_t i, int s, bool a_push) {
            const auto& e = a_actors[i];
            const auto& w = work[i][std::size_t(s)];
            const auto& c = (*e.contacts)[std::size_t(s)];
            bool        would = false;
            for (std::size_t p = 0; p < a_actors.size(); ++p) {
                auto& q = a_actors[p];
                if ((p == i && !detail::OwnBody(e, c)) || !q.rig || !q.prepare) continue;   // (his own body - asked for it)
                const bool mine = c.Placed() && q.id == c.partner;
                const float sc = q.rig->Has(kRoot) ? std::fabs(q.rig->post.s[kRoot]) : 1.0f;
                if (!mine && (c.Placed() || detail::BoneDistance(*q.rig, w.palm) > a_cs.nearBones * (std::max)(sc, 0.2f))) continue;
                would = true;
                if (!a_push) continue;
                // (a hand resting on her the user doesn't hold: around its spot alone - the user's own palm is no part of it)
                if (!(c.phase == Phase::kPlaced && !w.held)) spheres[p].push_back({ w.palm, w.reach });
                if (mine && c.anchor < kBoneCount && q.rig->Has(c.anchor)) {
                    spheres[p].push_back({ FrameOf(q.rig->post, c.anchor).At(c.u), w.reach });
                    // a slipped spot's home too (its way back, and how far it slipped, are taken on her skin)
                    if (!c.spot.Same(c.homeSpot)) spheres[p].push_back({ FrameOf(q.rig->post, c.anchor).At(c.home), 2.0f * (std::max)(sc, 0.2f) });
                }
                any = true;
            }
            return would;
        };
        // a hand riding her this frame (ContactSettings::lookHz): her skin round its spot alone - its normal there, a slip's walk; a
        // slipped one's home too (its fingers read her skin where they lay at its last look, skinned there alone: SpotPlane)
        auto rideOn = [&](std::size_t i, int s) {
            auto&                  w = work[i][std::size_t(s)];
            const auto&            c = (*a_actors[i].contacts)[std::size_t(s)];
            const ContactActor<N>* q = find(c.partner);
            if (!q || !q->rig || c.anchor >= kBoneCount) return;
            const std::size_t p = std::size_t(q - a_actors.data());
            const float       sc = (std::max)(q->rig->Has(kRoot) ? std::fabs(q->rig->post.s[kRoot]) : 1.0f, 0.2f);
            const Frame       Aq = FrameOf(q->rig->post, c.anchor);
            spheres[p].push_back({ Aq.At(c.u), kRideReach * sc });
            if (!c.spot.Same(c.homeSpot)) spheres[p].push_back({ Aq.At(c.home), 0.5f * sc });
            any = true, w.ride = true;
            w.sig = hisSig(i) * 0x9E3779B97F4A7C15ull ^ herSig(p);   // (a ride that moves nothing of it is a settled look's: step 3)
        };
        for (std::size_t i = 0; i < a_actors.size(); ++i) {
            auto& e = a_actors[i];
            if (!e.rig || !e.contacts) continue;
            Rig<N>& rig = *e.rig;
            for (int s = 0; s < 2; ++s) {
                auto& w = work[i][std::size_t(s)];
                auto& c = (*e.contacts)[std::size_t(s)];
                if (rig.undrawn) continue;   // (as it is: B draws nothing new)
                // a baked hand, resting or not (its record outlives the contact): the user's unlock of any movement the bake
                // locked (the right button on its point, a reset) frees what the bake locked and puts the user's own locks back;
                // resting, it lets go
                if (c.locked) {
                    bool unlocked = false;
                    for (int k = 0; k < 7; ++k) {
                        const auto& ds = rig.dof[ArmDof(s, k)];
                        unlocked |= c.lockedArm[std::size_t(k)] && !ds.locked && !ds.held;
                    }
                    if (unlocked) {
                        Unbake(rig, s, c);
                        release(e, s, c, Why::kLetGo);
                    }
                }
                // a lock the user asks for while it rests (an arm movement's lock going on: the right button, a drag let go with
                // 'keep on release') - only that bakes it; a lock already there when it took hold is no lock of this hand
                {
                    const std::uint8_t now = detail::ArmLockBits(rig, s);
                    c.lockAsk = c.Placed() && !c.locked ? std::uint8_t((c.lockAsk | (now & ~c.armLocks)) & now) : std::uint8_t(0);
                    c.armLocks = now;
                }
                w.can = a_cs.enabled && detail::HandUsable(rig, s);
                if (!w.can) {
                    if (c.phase != Phase::kOff || rig.hand[std::size_t(s)].weight != 0.0f) drop(e, s, c);
                    continue;
                }
                w.posing = detail::ArmPosed(rig, s, &w.held, &w.locked) || c.locked || c.lockAsk != 0;
                // LOCK RULE - a hand locked where it rests is held by its hand point's drag alone (its wrist): a drag of its forearm
                // or its upper arm swings the arm round its palm kept on its spot, as her motion does
                // (its comfortable box no more from then on - it would follow the user's swing off its spot: HandContact::unboxed)
                if (w.held && c.locked && c.Placed() && !rig.dof[SD(s, dWristFlex)].held && !rig.dof[SD(s, dWristDev)].held) w.held = false, c.unboxed = true;
                if (!w.posing && c.phase == Phase::kOff) {
                    c.armed = true;
                    if (rig.hand[std::size_t(s)].weight != 0.0f) rig.hand[std::size_t(s)] = HandBlend{};
                    continue;
                }
                const HandShape* hs = e.shape[std::size_t(s)];
                if (!hs || !hs->ok) {
                    if (!c.haveAuthored) c.authored = AuthoredHand(rig, a_an, s), c.haveAuthored = c.authored.ok;
                    hs = &c.authored;
                }
                if (!hs->ok) {
                    if (c.phase != Phase::kOff) drop(e, s, c);
                    w.can = false;
                    continue;
                }
                w.hs = hs;
                w.user = FrameOf(rig.post, SB(s, sHand));
                w.palm = w.user.At(hs->palmPoint);
                w.reach = hs->radius * w.user.s + a_cs.engage + 2.0f;
                if (c.phase == Phase::kReleasing) continue;   // (no skin needed: it lifts off)
                // a hand nothing asks to take hold (ContactSettings::trigger: the assistant's ask alone, or none) reads no
                // one's skin and takes hold of no one - a baked one taking hold again as ever
                if (c.phase == Phase::kOff && a_cs.trigger != 0 && !c.locked && !(a_cs.trigger == 1 && c.assistPartner != 0)) {
                    w.idle = true;
                    continue;
                }
                // nor for one that couldn't reach her there and waits for the user to take hold of its arm again (step 3 finds
                // no skin and leaves it unarmed, as it would anyway: it costs nothing a frame)
                if (c.phase == Phase::kOff && !c.armed && c.why == Why::kCantReach && !w.held && !c.locked) {
                    w.idle = true;   // (and step 3 looks at no one's skin for it either - another hand may have her skinned)
                    continue;
                }
                // resting with nothing to finish (placed - drawn or rising -, the user not holding it, not failing, no slip or class change
                // pending, nothing lifted at its last look) and nothing it reads moved since that look (her pose, his, the user's values -
                // bit for bit): a still frame, its look due only 1 / stillHz after the last - nothing of hers skinned, nothing solved,
                // its arm and fingers as they are (what a look would find is what the last one found)
                if (c.phase == Phase::kPlaced && c.realOk && !w.held && !c.restoring && !c.eased && !(c.failTime > 0.0f) &&
                    !(c.lostTime > 0.0f) && !(c.kindHold > 0.0f) && c.slip.x == 0.0f && c.slip.y == 0.0f && c.slip.z == 0.0f)
                    if (const ContactActor<N>* q = find(c.partner); q) {   // (his own body too)
                        w.sig = hisSig(i) * 0x9E3779B97F4A7C15ull ^ herSig(std::size_t(q - a_actors.data()));
                        w.still = w.sig == c.realSig && c.realAge + dt < 1.0f / (std::max)(a_cs.stillHz, 0.01f);
                    }
                // whose skin it needs: its partner's (placed), or anyone's it is near (a touch)
                // (one touching someone or taking hold of her waits for the frame's turn - below)
                if (w.still) continue;
                // a look due by the clock alone (lookHz) waits for one of the frame's look slots (ContactSettings::lookSlots,
                // below): the hand that has waited longest gets it, the others ride a frame more or idle eased
                const bool due = !(c.realAge + dt < 1.0f / (std::max)(a_cs.lookHz, 0.01f));
                // eased back (a baked hand its arm couldn't keep on her) - it falls as it does; it looks at her skin only every
                // 1 / lookHz (whether it may take hold again): nothing of her read in between
                if (c.phase == Phase::kPlaced && c.eased && !w.held && !c.restoring) {
                    if (!due) {
                        w.easedIdle = true;
                        continue;
                    }
                    if (a_cs.lookSlots > 0) {
                        w.lookDue = true;
                        continue;
                    }
                }
                // riding her - its last look left nothing to finish, the user not holding it, its next look not due (lookHz):
                // her skin under its spot alone
                if (c.phase == Phase::kPlaced && c.rideOk && !w.held && !c.restoring && !c.eased && c.weight >= 1.0f && !c.rising && !c.turning &&
                    !(c.failTime > 0.0f) && !(c.kindHold > 0.0f) && c.anchor < kBoneCount)
                    if (const ContactActor<N>* q = find(c.partner); q && q->rig && q->prepare && q->rig->Has(c.anchor)) {   // (his own too)
                        if (!due) {
                            rideOn(i, s);
                            continue;
                        }
                        if (a_cs.lookSlots > 0) {
                            w.lookDue = true, w.rideCan = true;
                            continue;
                        }
                    }
                if (c.phase == Phase::kOff || c.phase == Phase::kEngaging) w.needTurn = reachOut(i, s, false);
                else reachOut(i, s, true);
            }
        }
        // the frame's look slots (ContactSettings::lookSlots) - to the looks due by the clock alone that have waited longest; the
        // others ride a frame more (nothing it saw asked for a look) or, eased back, fall a frame more as they do
        {
            int turns = a_cs.lookSlots > 0 ? a_cs.lookSlots : 1 << 30;
            for (;;) {
                std::size_t bi = 0;
                int         bs = -1;
                float       most = -1.0f;
                for (std::size_t i = 0; i < a_actors.size(); ++i)
                    for (int s = 0; s < 2; ++s) {
                        if (!work[i][std::size_t(s)].lookDue) continue;
                        const float waited = (*a_actors[i].contacts)[std::size_t(s)].realAge;
                        if (waited > most) most = waited, bi = i, bs = s;
                    }
                if (bs < 0) break;
                auto& w = work[bi][std::size_t(bs)];
                w.lookDue = false;
                if (turns > 0) --turns, reachOut(bi, bs, true);
                else if (w.rideCan) rideOn(bi, bs);
                else w.easedIdle = true;
            }
        }
        // the frame's turns to take hold (ContactSettings::engageSlots): to those that have waited longest (in order where
        // even); the others wait a frame as they are - no skin, no look, their weight as it was
        {
            int turns = a_cs.engageSlots > 0 ? a_cs.engageSlots : 1 << 30;
            for (;;) {
                std::size_t bi = 0;
                int         bs = -1;
                float       most = -1.0f;
                for (std::size_t i = 0; i < a_actors.size(); ++i)
                    for (int s = 0; s < 2; ++s) {
                        const auto& w = work[i][std::size_t(s)];
                        if (!w.needTurn || w.wait) continue;
                        const float waited = (*a_actors[i].contacts)[std::size_t(s)].waitTime;
                        if (waited > most) most = waited, bi = i, bs = s;
                    }
                if (bs < 0) break;
                auto& w = work[bi][std::size_t(bs)];
                if (turns > 0) {
                    --turns;
                    w.needTurn = false;
                    (*a_actors[bi].contacts)[std::size_t(bs)].waitTime = 0.0f;
                    reachOut(bi, bs, true);
                } else {
                    w.wait = true;
                    (*a_actors[bi].contacts)[std::size_t(bs)].waitTime += (std::max)(dt, 1e-4f);
                }
            }
        }
        // 2. each partner skinned once, within every hand's reach
        std::vector<bool> ready(a_actors.size(), false);
        if (any)
            for (std::size_t p = 0; p < a_actors.size(); ++p)
                if (!spheres[p].empty() && a_actors[p].prepare) {
                    const auto t0 = Clock::now();
                    ready[p] = a_actors[p].prepare(a_actors[p].ctx, spheres[p]);
                    st.prepareMs += msSince(t0);
                    st.partners += ready[p] ? 1 : 0;
                }
        // her skip: her hands and genitals always, an arm of hers while her own hand on that side is placed (it moves after this)
        auto skipOf = [&](const ContactActor<N>& q) {
            bool l = false, r = false;
            if (q.contacts) l = (*q.contacts)[0].Placed(), r = (*q.contacts)[1].Placed();
            return SF::SkipFor(l, r);
        };

        // 3. each hand's frame
        for (std::size_t i = 0; i < a_actors.size(); ++i) {
            auto& e = a_actors[i];
            if (!e.rig || !e.contacts || e.rig->undrawn) continue;
            Rig<N>&      rig = *e.rig;
            const Values user = CurrentValues(rig);
            for (int s = 0; s < 2; ++s) {
                auto&       w = work[i][std::size_t(s)];
                auto&       c = (*e.contacts)[std::size_t(s)];
                HandBlend&  hb = rig.hand[std::size_t(s)];
                // LOCK RULE (HandContact::keepOn) - read once, cleared for the next frame; and kKeepAfter after the drag (what it
                // moved, let go unlocked, eases back meanwhile)
                if (c.keepOn) c.keepFor = kKeepAfter;
                if (c.keepOn && c.keepLead) c.keepLeadFor = kKeepAfter;
                const bool keepOn = c.locked && (c.keepOn || c.keepFor > 0.0f);
                const bool keepLead = keepOn && (c.keepLead || c.keepLeadFor > 0.0f);   // (the drag can move it: kKeepLead)
                c.keepOn = false, c.keepLead = false, c.keepFor = (std::max)(0.0f, c.keepFor - dt), c.keepLeadFor = (std::max)(0.0f, c.keepLeadFor - dt);
                if (!w.can || !w.hs) continue;
                if (w.wait) continue;   // (its turn to take hold is a later frame's - as it is, drawn as it was)
                const HandShape& hs = *w.hs;
                const bool       mesh = hs.fromMesh;

                // the lock: locking a placed hand bakes it once it is fully drawn (a lock asked for while it rests - lockAsk;
                // and a baked hand that took hold of her again bakes its grips again); unlocking it lets it go (step 1); a hand the
                // user no longer poses lets go
                if (c.Placed()) {
                    if (!w.posing) release(e, s, c, Why::kLetGo);
                    else if (c.phase == Phase::kPlaced && c.weight >= 1.0f && (c.lockAsk != 0 || (c.locked && !c.gripsBaked))) Bake(rig, s, c);
                }
                if (c.phase == Phase::kReleasing) {
                    detail::Fall(c, dt, a_tu);
                    if (c.weight <= 0.0f) {
                        c.phase = Phase::kOff;
                        hb = HandBlend{};
                    } else hb.weight = c.weight;
                    ++st.releasing;
                    continue;
                }

                if (w.easedIdle) {   // eased back, between its looks (step 1): it falls as it does
                    c.realAge += dt;
                    detail::Fall(c, dt, a_tu);
                    hb.weight = c.weight, hb.arm = c.fallArm, hb.grip = c.grasp.grip, hb.spread = c.spread;
                    hb.thumb = rig.dofLive[TD(s)] ? c.grasp.thumbSpread : std::numeric_limits<float>::quiet_NaN();
                    hb.shape = detail::Shaped(rig, s, c, user, a_cs) ? 1.0f : std::numeric_limits<float>::quiet_NaN();   // its relaxed shape
                    ++st.placed;
                    continue;
                }
                ContactActor<N>* partner = nullptr;
                std::size_t      pi = 0;
                if (c.Placed()) {
                    partner = find(c.partner);
                    if (partner) pi = std::size_t(partner - a_actors.data());
                    if (!partner) {   // she left the scene
                        release(e, s, c, Why::kLetGo);
                        detail::Fall(c, dt, a_tu), hb.weight = c.weight;
                        continue;
                    }
                }

                // ---- off: does the posed palm touch anyone's skin?
                if (c.phase == Phase::kOff) {
                    if (!w.posing) continue;
                    if (w.idle) {   // as if no one's skin were near (it stays unarmed: only the user's hand arms it)
                        c.lastPalm = w.palm, c.lastDist = 1e9f, c.offSkin += dt;
                        continue;
                    }
                    float           bestD = 1e9f;
                    SF::SkinHit     bestHit;
                    std::size_t     bestP = 0;
                    bool            bestBack = false;
                    for (std::size_t p = 0; p < a_actors.size(); ++p) {
                        if (!ready[p] || (p == i && !detail::OwnBody(e, c))) continue;
                        auto&             q = a_actors[p];
                        // asked by the assistant - only the one it asks for
                        if (a_cs.trigger == 1 && c.assistPartner != 0 && !c.locked && q.id != c.assistPartner) continue;
                        const std::uint8_t skip = p == i ? SelfSkip(skipOf(q)) : skipOf(q);   // (his own: not his arms)
                        LayerField         lf{ q.layers, skip };
                        const Field        fd = FieldOf(lf);
                        ++st.checks;
                        SF::SkinHit h = SF::NearestOf(q.layers, w.palm, 6.0f, skip);
                        // (a palm deep inside: its nearest skin may be her other side - only where its path crossed in)
                        if (c.lastDist > 0.0f && c.lastDist < 1e8f && (!h.ok || h.dist < 0.0f)) {
                            const V3    back = c.lastPalm - w.palm;
                            const float len = Len(back);
                            if (len > 1e-4f && len < 40.0f) {
                                const SF::SkinHit x = SF::OutermostAlong(q.layers, w.palm, back, 0.0f, len, skip);
                                if (x.ok) h = x;
                            }
                        }
                        if (!h.ok || h.anchor >= kBoneCount || !q.rig->Has(h.anchor) || !q.rig->alive[h.anchor]) continue;
                        const float dist = Dot(w.palm - h.point, h.normal);
                        if (dist < -2.5f) continue;
                        const V3    nu = Norm(w.user.Dir(hs.palmNormal));
                        const float facing = -Dot(nu, h.normal);
                        float       nearest = dist;
                        for (int k = 0; k < hs.nPalm; ++k) nearest = (std::min)(nearest, fd(w.user.At(hs.palm[std::size_t(k)]), 3.0f));
                        st.fieldQueries += hs.nPalm;
                        // by (the palm toward the skin) or through; its back first: tried, placed only if a seed turns the palm round
                        bool engage = false, backFirst = false;
                        if (facing < -0.3f) {
                            float nb = dist;
                            for (int k = 0; k < hs.nBack; ++k) nb = (std::min)(nb, fd(w.user.At(hs.back[std::size_t(k)]), 3.0f));
                            st.fieldQueries += hs.nBack;
                            engage = backFirst = nb < a_cs.engage || dist < 0.0f;
                        } else {
                            // (a hand the assistant asks to take hold of her - its palm brought to its goal, facing her: within
                            // kAssistEngage of her skin too - its fingertips on her curve, her breast's, kept its palm off her; the contact lays it on)
                            const bool  asked = a_cs.trigger == 1 && c.assistPartner == q.id && p != i;   // (a partner's skin: his own is near anyway)
                            const float within = asked ? (std::max)(a_cs.engage, kAssistEngage * (std::max)(w.user.s, 0.2f)) : a_cs.engage;
                            engage = (nearest < within && facing > (nearest < a_cs.engage ? 0.3f : 0.5f)) || dist < 0.0f;
                        }
                        if (engage && dist < bestD) bestD = dist, bestHit = h, bestP = p, bestBack = backFirst;
                    }
                    if (bestD > 1e8f) {   // nothing touched: may touch again once it was off the skin
                        c.lastPalm = w.palm, c.lastDist = 1e9f;
                        for (std::size_t p = 0; p < a_actors.size(); ++p)
                            if (ready[p] && p != i) {
                                LayerField lf{ a_actors[p].layers, skipOf(a_actors[p]) };
                                c.lastDist = (std::min)(c.lastDist, FieldOf(lf)(w.palm, 6.0f));
                            }
                        // (one that couldn't reach her there tries again only once the user moves it - a locked hand on a
                        // partner moving in and out of its reach would take her and let go of her in turn; a baked one, once its
                        // palm has been off her skin kRearmHold: she went out of its reach, it takes her again when she is back)
                        if (c.lastDist > a_cs.engage + 1.0f) {
                            c.offSkin += dt;
                            if (c.why != Why::kCantReach || w.held || (c.locked && c.offSkin >= kRearmHold)) c.armed = true;
                        } else c.offSkin = 0.0f;
                        continue;
                    }
                    if (!c.armed) {
                        c.lastPalm = w.palm, c.lastDist = bestD, c.offSkin = 0.0f;
                        continue;
                    }
                    // engage: the spot, what it rests on, the fingers' way
                    auto&       q = a_actors[bestP];
                    const Frame A = FrameOf(q.rig->post, bestHit.anchor);
                    HandContact n;
                    CarryRecord(c, n);   // (a baked hand keeps its record)
                    n.phase = Phase::kEngaging, n.partner = q.id, n.anchor = bestHit.anchor, n.backFirst = bestBack;
                    // asked by the assistant - or a baked hand it brought taking hold of her again (its arm as it was brought)
                    n.assisted = a_cs.assistKeep && ((a_cs.trigger == 1 && c.assistPartner != 0 && c.assistPartner == q.id) || (c.locked && c.assisted && c.partner == q.id));
                    n.u = n.home = A.Local(bestHit.point), n.n = Norm(A.LocalDir(bestHit.normal), { 0, 0, 1 });
                    n.spot = n.homeSpot = SpotOf(q.layers, bestHit);   // (on her mesh from here on)
                    n.k1 = bestHit.curved ? bestHit.k1 : 0.0f, n.k2 = bestHit.curved ? bestHit.k2 : 0.0f;
                    n.t1 = Norm(A.LocalDir(bestHit.t1), { 1, 0, 0 });
                    n.kind = RawKind(n.k1, n.k2);
                    n.arm = n.userPrev = ArmValues(rig, user, s);
                    n.lastPalm = w.palm, n.lastDist = bestD;
                    c = n;
                    partner = &q, pi = bestP;
                }
                if (!partner || (!ready[pi] && !w.still)) {   // no skin of hers this frame (a still frame needs none)
                    c.lostTime += dt;
                    if (c.lostTime > a_cs.failHold) release(e, s, c, Why::kLetGo);
                    if (c.phase == Phase::kReleasing) detail::Fall(c, dt, a_tu);
                    hb.weight = c.weight;
                    continue;
                }
                const Rig<N>&      her = *partner->rig;
                const std::uint8_t skip = partner == &e ? SelfSkip(skipOf(*partner)) : skipOf(*partner);   // (his own body: not his arms)
                LayerField         lf{ partner->layers, skip };
                const Field        real = FieldOf(lf);
                if (c.anchor >= kBoneCount || !her.Has(c.anchor) || !her.alive[c.anchor]) {   // her bone cut away
                    release(e, s, c, Why::kLetGo);
                    detail::Fall(c, dt, a_tu), hb.weight = c.weight;
                    continue;
                }

                // ---- the spot this frame: on her skin itself (her mesh's; her bone's space keeps it for a profile)
                // the user moving this arm (its own values changing: a drag, a wheel) - not only holding it still (she may move
                // away under a still hand: that is no pull)
                {
                    const Arm ua0 = ArmValues(rig, user, s);
                    float     change = 0.0f;
                    for (int k = 0; k < 7; ++k) change = (std::max)(change, std::fabs(ua0[std::size_t(k)] - c.userPrev[std::size_t(k)]));
                    c.moving = change > 1e-3f ? 0.3f : (std::max)(0.0f, c.moving - dt);
                    c.userPrev = ua0;
                }
                const bool  dragging = w.held && c.moving > 0.0f;
                const Frame A = FrameOf(her.post, c.anchor);
                const V3    S0 = A.At(c.u), N0 = Norm(A.Dir(c.n), { 0, 0, 1 });
                const bool  restoring = c.restoring;   // (a saved spot: put back onto her skin within 4 units, its fingers' way kept)
                const float scale = (std::max)(A.s, 0.2f);
                // the time its look at her real skin covers (the frames it skipped since its last, and this one): what eases
                // with time on that look eases over all of it
                const float dtr = dt + c.realAge;
                // what this look starts from - a look that changes none of it (kSettled) leaves the hand settled: still frames may follow
                const Arm                  armBefore = c.arm;
                const std::array<float, 5> gripBefore = c.grasp.grip;
                const V3                   uBefore = c.u, nBefore = c.n;
                const float                pressBefore = c.pressAdj, spreadBefore = c.spread, k1Before = c.k1, k2Before = c.k2, thumbBefore = c.grasp.thumbSpread;
                const V3                   t1Before = c.t1;
                const auto                 biasBefore = c.bias, seenBefore = c.seen;
                // (a still frame - nothing moved: the spot as it is)
                if (!w.still) {
                    // the spot is ON her mesh (MeshSpot: a triangle of the layer it touched, the weights in it), so it
                    // rides her skin exactly - her morphs, her bones, the skin's own slide over them - and is never laid anew. It moves
                    // over her skin only under the user's drag (laid on what is outermost there as the user walks it), by a slip under a
                    // palm its arm can't keep on it (below, after the arm) and back toward where it was put after one (kHomeSpeed)
                    SF::SkinHit h;
                    if (!restoring && c.spot.Ok()) {
                        if (dragging && c.phase == Phase::kPlaced) {   // the user drags it: the spot walks toward where the user's palm is over her skin
                            // (by the user's palm's own motion over her, in her bone - aimed at the palm itself, a palm deep in her walked
                            // the spot on around her body as its tangent plane turned, onto her back)
                            V3          step = Tangent(w.palm - A.At(c.userLocal), N0);
                            const float l = Len(step), most = 2.0f * (std::max)(w.user.s, 0.2f);
                            if (l > most) step = step * (most / l);
                            if (l > 1e-5f) {
                                const MeshSpot ms = SpotOf(partner->layers, SF::OutermostAlong(partner->layers, S0 + step, N0, -2.0f, 2.0f, skip));
                                if (ms.Ok()) c.spot = ms;
                                else SpotWalk(partner->layers, c.spot, step, skip);
                            }
                            c.homeSpot = c.spot;   // (where it is put now)
                        } else if (c.phase == Phase::kPlaced && !c.spot.Same(c.homeSpot) && !keepOn) {   // slipped: back toward where it was put
                            // (LOCK RULE - not while another drag keeps it, keepOn: a locked palm stays where it rests, no glide home)
                            const SF::SkinHit at = SpotHit(partner->layers, c.spot, skip, false), hh = SpotHit(partner->layers, c.homeSpot, skip, false);
                            if (at.ok && hh.ok) {
                                const V3    d = hh.point - at.point;
                                const float l = Len(d), most = kHomeSpeed * dt * scale;
                                if (l <= most) c.spot = c.homeSpot;
                                else if (most > 0.0f) SpotWalk(partner->layers, c.spot, d * (most / l), skip);
                            }
                        }
                        h = SpotHit(partner->layers, c.spot, skip, !w.ride);   // (a ride's: its point and normal - her bend there at its looks)
                    }
                    c.userLocal = A.Local(w.palm);   // (the next frame's walk)
                    if (!h.ok) {   // no spot on her mesh (put back from a profile, her layer rebuilt into another mesh, its triangle not skinned
                                   // this frame): laid on her skin under where it was (a profile's: within 4 units)
                        h = SF::OutermostAlong(partner->layers, S0, N0, -2.0f, 2.0f, skip);
                        if (!h.ok) h = SF::NearestOf(partner->layers, S0, restoring ? 4.0f : 3.0f, skip);
                        if (h.ok) {
                            c.spot = SpotOf(partner->layers, h);
                            // (where it was put stays - but for a spot put back, one taking hold, or one whose own layer is gone)
                            if (c.phase != Phase::kPlaced || restoring || !SpotLayer(partner->layers, c.homeSpot)) c.homeSpot = c.spot;
                        }
                    }
                    if (!h.ok) {
                        c.lostTime += dt;
                        if (c.lostTime > a_cs.failHold || restoring) {
                            release(e, s, c, restoring ? Why::kCantReach : Why::kLetGo);
                            detail::Fall(c, dt, a_tu), hb.weight = c.weight;
                            continue;
                        }
                    } else {
                        c.lostTime = 0.0f;
                        c.u = A.Local(h.point);
                        if (c.phase != Phase::kPlaced || restoring || dragging) c.home = c.u;   // (where it is put: engaging, walked, put back)
                        else if (c.spot.Same(c.homeSpot)) c.home = c.u;
                        else if (const SF::SkinHit hh = SpotHit(partner->layers, c.homeSpot, skip, false); hh.ok) c.home = A.Local(hh.point);
                        c.n = Norm(A.LocalDir(h.normal), c.n);
                        if (h.curved) {
                            const float a = restoring ? 1.0f : 1.0f - std::exp(-dtr / (std::max)(1e-3f, a_cs.classTau));
                            c.k1 += (h.k1 - c.k1) * a, c.k2 += (h.k2 - c.k2) * a;
                            V3 t1 = A.LocalDir(h.t1);
                            if (Dot(t1, c.t1) < 0.0f) t1 = -t1;
                            c.t1 = Norm(c.t1 + (t1 - c.t1) * a, t1);
                        }
                        c.restoring = false;
                    }
                }
                const V3 S = A.At(c.u), Nn = Norm(A.Dir(c.n), { 0, 0, 1 });
                const V3 t1 = Norm(Tangent(A.Dir(c.t1), Nn), Norm(Cross(Nn, { 0, 0, 1 }), { 1, 0, 0 })), t2 = Cross(Nn, t1);
                // its class: switched only past the margin, held so long
                bool reclass = false;
                if (!keepOn) {   // (a locked hand another drag must keep where it rests keeps its grip too - LOCK RULE)
                    const Kind raw = RawKind(c.k1, c.k2);
                    if (raw != c.kind && RawKind(c.k1, c.k2, 1.0f - a_cs.classMargin) == raw && RawKind(c.k1, c.k2, 1.0f + a_cs.classMargin) == raw) {
                        c.kindHold += dt;
                        if (c.kindHold >= a_cs.classHold) c.kind = raw, c.kindHold = 0.0f, reclass = true;
                    } else c.kindHold = 0.0f;
                }
                // the fingers' way: kept in her bone; chosen anew when it engages or its class changes
                const V3 fUser = Norm(Tangent(w.user.Dir(hs.fingerDir), Nn), t2);
                if (c.phase == Phase::kEngaging && c.seed == 0 && !restoring) reclass = true;
                V3 T = Norm(Tangent(A.Dir(c.f), Nn), fUser);
                if (reclass) {
                    const float r = 1.0f / (std::max)(c.k1, 1e-3f);
                    // (a cup the assistant brought: the way the hand came - its template's arm - not the skin's bend's)
                    if (c.kind == Kind::kFlat || c.kind == Kind::kConcave || (c.assisted && c.kind == Kind::kCup)) T = fUser, c.around = false;
                    else {
                        const V3    ar = Dot(fUser, t1) >= 0.0f ? t1 : -t1, al = Dot(fUser, t2) >= 0.0f ? t2 : -t2;
                        const float aa = AngleDeg(fUser, ar), aal = AngleDeg(fUser, al);
                        // a limb under a radius of 7 (a neck, an arm, a calf) is grabbed around it unless the fingers lie nearly along it
                        c.around = c.kind == Kind::kWrap && r < 7.0f ? aa < aal + 45.0f : aa <= aal;
                        // a limb's hand that couldn't keep out of her that way tries the other way round, then the user's own
                        // way (its grip a flat hand's: however it can)
                        if (c.kind == Kind::kWrap && c.attempt == 1) c.around = !c.around;
                        T = c.around ? ar : al;
                        if (c.kind == Kind::kWrap && c.attempt >= 2) T = fUser, c.around = false;
                        // a hand the assistant brought keeps the fingers' way its template's arm gave it (round a limb
                        // or not, as the nearer way says)
                        else if (c.assisted) T = fUser;
                    }
                    // a drawn hand's fingers turn to their new way at kTurnRate (the hand's frame turned on her skin,
                    // never snapped round through her); one not drawn yet takes it at once
                    if (c.phase == Phase::kPlaced && c.weight > 0.0f) c.fGoal = Norm(A.LocalDir(T), { 0, 1, 0 }), c.turning = true, T = Norm(Tangent(A.Dir(c.f), Nn), fUser);
                    else c.f = Norm(A.LocalDir(T), { 0, 1, 0 }), c.turning = false;
                }
                if (c.turning) {
                    const V3    nl = Norm(c.n, { 0, 0, 1 }), a = Norm(Tangent(c.f, nl), { 0, 1, 0 }), b = Norm(Tangent(c.fGoal, nl), a);
                    const float ang = std::atan2(Dot(Cross(a, b), nl), Dot(a, b)), most = kTurnRate * dt;
                    if (std::fabs(ang) <= most) c.f = b, c.turning = false;
                    else {
                        const float th = ang > 0.0f ? most : -most;
                        c.f = Norm(a * std::cos(th) + Cross(nl, a) * std::sin(th), a);
                    }
                    T = Norm(Tangent(A.Dir(c.f), Nn), fUser);
                }
                const Patch patch = PatchOf(c.kind, S, Nn, t2, c.k1, c.k2);

                // ---- the arm
                auto tPhase = Clock::now();
                // (a still frame - nothing it reads moved since its last look - solves nothing: the arm as it is)
                Snap base;
                if (!w.still) ArmBase(rig, a_an, user, s, true, base, true);   // (the arm alone - all the pass reads)
                // a hand that lies on her (flat, in a hollow, cupped - not round a limb) is solved with its thumb laid back as far as
                // it goes (its grasp then spreads it only as far back as it must): a thumb under the palm holds no palm up. Round a
                // limb: as drawn. And such a palm rests (ArmTarget::rest)
                const bool       lies = c.kind != Kind::kWrap;
                const float      thumbArm = c.grasp.have ? c.grasp.thumbSpread : user.v[TD(s)];
                // (a ride's probes: the last look's - rideHp)
                // (round a limb its fingers as drawn - at their straightest they reach into the limb's far side and lift the palm off it.
                // And settling after its starts as well - what it is checked by there is what would be drawn)
                const bool       wrapDrawn = !lies && c.grasp.have && (c.phase == Phase::kPlaced || c.seed >= (std::min)(a_cs.seeds, 6));
                // a hand resting on her is drawn in its relaxed shape (HS), its grips closing it from there - taking hold, its probes
                // are the hand as the user's pose has it (its fingertips straightened out ahead of the drawn hand would hold a palm off a round hip
                // it then never seats on); resting, it goes on relaxing from there at kShapeRise (no jump of its probes as it takes hold)
                float shapeK = 0.0f;
                if (detail::Shaped(rig, s, c, user, a_cs)) {
                    const float u = std::clamp(user.v[HS(s)], 0.0f, 1.0f);
                    c.shapeNow = c.phase == Phase::kPlaced ? (std::min)(1.0f, (std::max)(c.shapeNow + kShapeRise * dt, u)) : u;
                    shapeK = c.shapeNow;
                }
                const HandProbes hp = w.still ? HandProbes{} : w.ride ? c.rideHp : ProbesOf(rig, a_an, s, base, user, hs, nullptr, lies ? nullptr : &thumbArm, wrapDrawn ? &c.grasp.grip : nullptr, shapeK);
                Arm              lo{}, hi{}, ua = ArmValues(rig, user, s);
                ArmBox(rig, a_an, s, c, ua, keepOn, a_cs, lo, hi);   // (its range, its comfortable box - KeepMiss' too)
                // nothing drawn yet: this frame's own lift (a seed's isn't the next one's) - only while its starts are
                // tried - settling after them and rising from there, the lift goes on from frame to frame (one arm, warm: reset at the rise's
                // first frame, a hand settled off a limb would rise into it and let go)
                if (!(c.weight > 0.0f) && c.phase == Phase::kEngaging && c.seed < (std::min)(a_cs.seeds, 6)) c.pressAdj = 0.0f;
                ArmTarget tg;
                tg.S = S, tg.N = Nn, tg.T = T, tg.press = a_cs.press - c.pressAdj, tg.tolerance = a_cs.tolerance, tg.patch = &patch, tg.bias = c.bias.data();
                tg.rest = lies;
                if (c.assisted) tg.prior = kAssistPrior;   // (the assistant's template arm)
                ArmResult res;
                // no flips: once placed (or warm), a movement turns at most rate x dt a frame - every solve of the frame (the lifts'
                // too), and never out of this frame's range (the range wins: the engine would clamp it anyway)
                const bool  seeding = c.phase == Phase::kEngaging && c.seed < (std::min)(a_cs.seeds, 6);
                const Arm   armPrev = c.arm;
                const float most = a_cs.rate * (std::max)(dt, 1.0f / 120.0f);
                bool        loose = false;   // (an eased hand's arm taken from another start this frame: no turn limit)
                auto        rateLimit = [&](Arm& x) {
                    if (seeding || loose) return;
                    for (int k = 0; k < 7; ++k)
                        x[std::size_t(k)] = std::clamp(std::clamp(x[std::size_t(k)], armPrev[std::size_t(k)] - most, armPrev[std::size_t(k)] + most), lo[std::size_t(k)], hi[std::size_t(k)]);
                };
                // ... and the solve itself kept to that box (the range and the turn a frame allows): the best arm within
                // it, not the best anywhere cut back joint by joint - a far answer (another branch of the arm) clamped that way is a
                // pose no solve chose, its palm anywhere (in her)
                Arm blo = lo, bhi = hi;
                if (!seeding)
                    for (int k = 0; k < 7; ++k) {
                        const std::size_t i = std::size_t(k);
                        blo[i] = (std::max)(lo[i], armPrev[i] - most), bhi[i] = (std::min)(hi[i], armPrev[i] + most);
                        if (!(blo[i] <= bhi[i])) blo[i] = bhi[i] = std::clamp(armPrev[i], lo[i], hi[i]);
                    }
                if (seeding) {
                    // two seeds a frame: the user's own arm, the forearm turned +-60, the arm twisted +-35 with the elbow 30 more
                    // bent, all three; the one kept is warm started meanwhile (her pose moves)
                    static constexpr float kSeeds[6][3] = { { 0, 0, 0 }, { 60, 0, 0 }, { -60, 0, 0 }, { 0, 35, 30 }, { 0, -35, 30 }, { 70, 30, 50 } };
                    bool kept = false;
                    if (c.seed > 0) {
                        Arm x = c.arm;
                        res = SolveArm(rig, a_an, s, base, user, hs, hp, tg, ua, lo, hi, x, a_cs.steadyIterations);
                        c.arm = x, c.best = res.cost, c.good = res.palmMiss < 0.5f && res.deepest > -0.3f && res.normalDeg < 30.0f, kept = true;
                    }
                    for (int n = 0; n < 2 && c.seed < (std::min)(a_cs.seeds, 6); ++n, ++c.seed) {
                        Arm x = ua;
                        // (a hand the assistant brought starts from its arm alone - the template's: no other way round)
                        if (!c.assisted) x[4] += Deg(kSeeds[c.seed][0]), x[2] += Deg(kSeeds[c.seed][1]), x[3] += Deg(kSeeds[c.seed][2]);
                        const ArmResult r = SolveArm(rig, a_an, s, base, user, hs, hp, tg, ua, lo, hi, x, a_cs.seedIterations);
                        const bool      good = r.palmMiss < 0.5f && r.deepest > -0.3f && r.normalDeg < 30.0f;
                        // a better start wins (a good one over one that isn't; else by cost - by half once one is drawn)
                        const bool better = !kept || (good && !c.good) || (good == c.good && r.cost < c.best * (c.weight > 0.0f ? 0.5f : 1.0f));
                        if (better) c.arm = x, c.best = r.cost, c.good = good, res = r, kept = true;
                    }
                } else if (!w.still) {
                    Arm x = c.arm;
                    // (the engine's time step 0 - a paused game - moves nothing: the arm as it is, measured)
                    res = SolveArm(rig, a_an, s, base, user, hs, hp, tg, ua, blo, bhi, x, dt > 0.0f ? a_cs.steadyIterations : 0);
                    // a frame her motion outran (its palm still off its spot, a probe in - the iterations spent, or
                    // stalled against a limit with its damping grown): solved on afresh, at most kHardIterations more - a palm left in
                    // her for a frame pops out the next (a jolt)
                    if (dt > 0.0f && (res.palmMiss > 0.15f * scale || res.deepest < -(a_cs.tolerance + 0.05f))) {
                        const int done = res.iterations;
                        res = SolveArm(rig, a_an, s, base, user, hs, hp, tg, ua, blo, bhi, x, kHardIterations);
                        res.iterations += done;
                    }
                    // eased back (its arm couldn't keep it on her) its arm isn't drawn as solved: one start of the
                    // seeds' tried a frame, in turn - an arm caught in her by the turn a frame allows takes another way to her (it is
                    // drawn again only rising from where it is drawn)
                    if (c.eased && c.phase == Phase::kPlaced && dt > 0.0f) {
                        static constexpr float kTurns[6][3] = { { 0, 0, 0 }, { 60, 0, 0 }, { -60, 0, 0 }, { 0, 35, 30 }, { 0, -35, 30 }, { 70, 30, 50 } };
                        const int       k6 = c.reseed++ % 6;
                        Arm             y = ua;
                        if (!c.assisted) y[4] += Deg(kTurns[k6][0]), y[2] += Deg(kTurns[k6][1]), y[3] += Deg(kTurns[k6][2]);
                        const ArmResult r = SolveArm(rig, a_an, s, base, user, hs, hp, tg, ua, lo, hi, y, a_cs.seedIterations);
                        if (r.palmMiss < 0.3f * scale && r.deepest > -0.3f && r.cost < 0.5f * res.cost) x = y, res = r, loose = true, blo = lo, bhi = hi;
                    }
                    rateLimit(x);
                    c.arm = x;
                }
                if (!w.still) c.iterations = res.iterations, c.cost = res.cost, c.palmMiss = res.palmMiss, c.solveProbe = res.deepestProbe;
                st.solveMs += msSince(tPhase), tPhase = Clock::now();

                // ---- checked on her real skin: each probe's offset from the stand-in (into the next solve); one in too deep lifts the hand
                Values v = user;
                for (int k = 0; k < 7; ++k) v.v[ArmDof(s, k)] = c.arm[std::size_t(k)];
                if (shapeK > 0.0f) v.v[HS(s)] = shapeK;   // (its fingers as drawn: in its relaxed shape)
                Snap hand = base;
                if (!w.still) ArmFK(rig, a_an, v, s, kArmJointBits, base, hand);
                float       deepest = 1e9f;
                const float ease = 1.0f - std::exp(-dtr / 0.5f);
                bool        lifted = false;
                // (drawn, at most kLiftMost a frame - or kLiftRate a second, a skin coming in faster than that at a low frame
                // rate)
                float       liftLeft = c.weight > 0.0f ? (std::max)(kLiftMost, kLiftRate * dt) : 3.0f;
                float       restErr = c.restErr;   // a resting palm's probes on average above where they rest (ArmTarget::rest), on her real skin
                float       handDeep = c.handDeep;   // ... and its palm's, back's and edges' nearest to her skin (the hand as drawn, but its fingers)
                if (w.still || w.ride) deepest = c.deepest;   // (no look at her skin this frame - what its last one found)
                else ++c.tick;
                for (int pass = 0; !w.still && !w.ride; ++pass) {   // (still in after the lift: the offsets taken again, solved again - turned off the skin, not only lifted; 3 times at most, the last one measured)
                    deepest = 1e9f, handDeep = 1e9f;
                    restErr = 0.0f;
                    for (int k = 0; k < kProbes; ++k) {
                        if (!hp.on[std::size_t(k)]) continue;
                        float       depth = 0.0f;
                        const V3    p = ProbeWorld(hand, s, hp, k, &depth);
                        const float pd = patch.Dist(p) - depth;
                        float       rd = pd;
                        // read: near the stand-in, or near the real skin when last read (the stand-in knows nothing of a jaw or a
                        // shoulder beside a neck), or its turn (a quarter of the rest a frame) - the rest are well off her
                        const float seen = c.seen[std::size_t(k)];
                        // (a lift's pass again: those near her, the rest can't have come in)
                        if (pass > 0 ? pd < 1.5f || seen < 1.5f : pd < 1.5f || seen < 2.0f || ((c.tick + std::uint32_t(k)) & 3u) == 0u) {
                            // read within 1 first - a probe further off her can't hold the solve (its offset matters only to one
                            // nearer); read within 2 only where the stand-in has it near or in, or it was near her at its last read (further
                            // off her, or deep in her past the short read, is what the 2-unit read tells apart)
                            float reach = 1.0f;
                            rd = real(p, reach) - depth;
                            // (and within 2 for the hand's own skin probes too, a quarter of them a look in turn, and within 3 for
                            // any it last read in her - read only within 1, a heel deep in her jaw beside a neck reads as "nothing", as far off her,
                            // whatever its depth)
                            const bool deepRead = (k < kPad0 && ((c.tick + std::uint32_t(k)) & 3u) == 0u) || seen < 0.0f;   // (a quarter of them a look, in turn)
                            if (rd + depth >= reach - 1e-3f && (pd < 1.0f || seen < 1.5f || deepRead)) reach = seen < 0.0f ? 3.0f : 2.0f, rd = real(p, reach) - depth, ++st.fieldQueries;
                            c.seen[std::size_t(k)] = rd + depth >= reach - 1e-3f ? 3.0f : rd + depth;   // (nothing within reach: 3)
                            ++st.fieldQueries;
                        } else rd = seen - depth;
                        c.bias[std::size_t(k)] = c.seen[std::size_t(k)] < 2.5f ? std::clamp(rd - pd, -2.0f, 2.0f) : 0.0f;
                        // (the thumb's probes steer the solve but lift nothing: as far open as it goes its side can face what the palm
                        // rests on - its grasp moves it, and says when it can't get out)
                        // (nor do the wrist's and the forearm's: a forearm lying along her thigh is no hand in her - lifting
                        // the palm off its spot for it only jolts the hand; they steer the solve)
                        const bool thumb = (k >= kPad0 && k < kPad0 + 4) || (k >= kThumb0 && k < kThumb0 + kThumbProbes) || k == kWrist || k == kForearm;
                        if (!thumb && rd < deepest) deepest = rd, c.deepProbe = k;
                        if (k < kPad0) handDeep = (std::min)(handDeep, rd);
                        if (tg.rest && k >= kPalm0 && k < kPalm0 + hs.nPalm)
                            restErr += rd - Dot(hs.palmPoint - hs.palm[std::size_t(k - kPalm0)], hs.palmNormal) * FrameOf(hand, SB(s, sHand)).s + tg.press;
                    }
                    if (tg.rest) restErr /= float((std::max)(hs.nPalm, 1));
                    // (only past the tolerance by a margin - the solve itself keeps a probe at the tolerance, so a lift at it
                    // would lift the hand a hair every frame, on and on; and drawn, at most kLiftMost a frame - no jolt)
                    // (the lift spent, still solved again on the offsets just read - a probe her motion pushed in this
                    // frame comes out this frame, not the next: no jolt)
                    // (while its starts are tried it lifts as well - without, a hand round a neck seldom keeps its thumb on it)
                    if (!(deepest < -(a_cs.verifyDeep + kLiftMargin)) || pass == 3 || (!seeding && !(dt > 0.0f))) break;
                    // (... but a probe past failDeep comes out at once, whatever the rate - her skin coming in faster than
                    // kLiftRate would push the drawn hand into her for frames, and a hand in her would ease back over and over)
                    const float lift = (std::min)(-deepest - a_cs.verifyDeep, (std::max)(liftLeft, -deepest - a_cs.failDeep));
                    if (lift > 0.0f) {
                        lifted = true;
                        liftLeft -= lift;
                        c.pressAdj = (std::min)(c.pressAdj + lift, 3.0f);
                        tg.press = a_cs.press - c.pressAdj;
                    }
                    Arm x = c.arm;
                    res = SolveArm(rig, a_an, s, base, user, hs, hp, tg, ua, blo, bhi, x, lift > 0.0f ? 2 : 4);
                    rateLimit(x);
                    c.arm = x;
                    for (int k = 0; k < 7; ++k) v.v[ArmDof(s, k)] = c.arm[std::size_t(k)];
                    ArmFK(rig, a_an, v, s, kArmJointBits, base, hand);
                }
                // riding her - the hand's own skin probes nearest her at its last look, each over the spot of her skin it
                // lay over then (SpotPlane: as her skin moves) with its offset then. One past the tolerance lifts the hand off her this very
                // frame, as a look's lift does, and ends the ride (on the stand-in alone, her skin moving its own way under
                // the hand's edge would take it into her for the frames till the next look)
                float guardDeep = 9.0f;
                if (w.ride && dt > 0.0f) {
                    auto guards = [&]() {
                        float m = 9.0f;
                        for (std::size_t i = 0; i < c.guardK.size(); ++i) {
                            const int k = c.guardK[i];
                            V3        P0, nP;
                            if (k < 0 || k >= kPad0 || !hp.on[std::size_t(k)] || !c.guardSpot[i].Ok() || !SpotPlane(partner->layers, c.guardSpot[i], P0, nP)) continue;
                            float    depth = 0.0f;
                            const V3 p = ProbeWorld(hand, s, hp, k, &depth);
                            m = (std::min)(m, Dot(p - P0, nP) - depth + c.guardBias[i]);
                        }
                        return m;
                    };
                    guardDeep = guards();
                    if (guardDeep < -(a_cs.verifyDeep + kLiftMargin)) {
                        const float lift = (std::min)(-guardDeep - a_cs.verifyDeep, (std::max)(liftLeft, -guardDeep - a_cs.failDeep));
                        lifted = true, c.rideOk = false;
                        c.pressAdj = (std::min)(c.pressAdj + lift, 3.0f);
                        tg.press = a_cs.press - c.pressAdj;
                        Arm x = c.arm;
                        res = SolveArm(rig, a_an, s, base, user, hs, hp, tg, ua, blo, bhi, x, 2);
                        rateLimit(x);
                        c.arm = x;
                        for (int k = 0; k < 7; ++k) v.v[ArmDof(s, k)] = c.arm[std::size_t(k)];
                        ArmFK(rig, a_an, v, s, kArmJointBits, base, hand);
                        guardDeep = guards();
                    }
                } else if (!w.still && c.phase == Phase::kPlaced) {
                    // (... at a look: those nearest her as it leaves the hand - the ride's)
                    std::array<float, 4> nearest{ 9.0f, 9.0f, 9.0f, 9.0f };   // (not "near": a Windows header's macro)
                    c.guardK.fill(-1);
                    for (int k = 0; k < kPad0; ++k) {
                        if (!hp.on[std::size_t(k)] || !(c.seen[std::size_t(k)] < 1.0f)) continue;
                        const float x = c.seen[std::size_t(k)];
                        for (std::size_t i = 0; i < nearest.size(); ++i)
                            if (x < nearest[i]) {
                                for (std::size_t j = nearest.size() - 1; j > i; --j) nearest[j] = nearest[j - 1], c.guardK[j] = c.guardK[j - 1];
                                nearest[i] = x, c.guardK[i] = std::int8_t(k);
                                break;
                            }
                    }
                    for (std::size_t i = 0; i < c.guardK.size(); ++i) {
                        const int k = c.guardK[i];
                        V3        P0, nP;
                        float     depth = 0.0f;
                        const V3  p = k >= 0 ? ProbeWorld(hand, s, hp, k, &depth) : V3{};
                        if (k < 0 || !NearestSpot(partner->layers, p, 1.5f, skip, c.guardSpot[i]) || !SpotPlane(partner->layers, c.guardSpot[i], P0, nP)) {
                            c.guardK[i] = -1;
                            continue;
                        }
                        c.guardBias[i] = c.seen[std::size_t(k)] - Dot(p - P0, nP);   // (seen: the probe point's own distance - its depth added back)
                        st.fieldQueries += 1;
                    }
                }
                // (the palm as drawn - after the turn's rate limit - from where it was asked to be)
                const V3 palmNow = FrameOf(hand, SB(s, sHand)).At(hs.palmPoint);
                // (a resting palm: off its spot across her skin, and its probes on average above where they rest)
                auto missOf = [&](const V3& a_palm, const V3& a_spot) {
                    if (!tg.rest) return Len(a_palm - (a_spot - Nn * tg.press));
                    const V3 t = Tangent(a_palm - a_spot, Nn);
                    return std::sqrt(Dot(t, t) + (std::max)(restErr, 0.0f) * (std::max)(restErr, 0.0f));
                };
                if (!w.still) c.palmMiss = missOf(palmNow, S);   // (a still frame: as it was)
                // the press given back: what the solve couldn't press in (its probes held the palm higher than asked) is asked no more -
                // no tug of war between the press and the probes; else back toward the full press
                // (a palm at its press with its probes at the tolerance: as it is - easing back there would only press a probe in
                // and lift it again, a hair a frame)
                // (only a probe holds the palm up: a palm the arm can't bring down to her is no press to give back - it is short of
                // its spot, which the fail rule sees)
                if (!lifted && !w.still && !w.ride) {
                    const float above = tg.rest ? restErr : Dot(palmNow - (S - Nn * tg.press), Nn);
                    const bool  held = deepest < -(a_cs.tolerance - 0.05f);
                    if (held && above > kPressSlack) c.pressAdj = (std::min)(c.pressAdj + (above - kPressSlack) * (1.0f - std::exp(-dtr / 0.1f)), 3.0f);
                    else if (!held) c.pressAdj -= c.pressAdj * ease;
                }
                // the palm as the arm could put it, off its spot across her skin: the spot slips under it over her skin
                // (Surface.h WalkOn - never off her, never onto another layer) to within kSlipLead of it, no further than kSlipMost
                // from where it was put; it walks back there (above) once the arm follows. Not solved again: the next frame lays the
                // palm on the spot where it slipped to. (Under the user's drag too: the drag walks the spot ahead to where the user's
                // palm is over her, the slip holds it where the arm can bring the palm - it goes as fast as the arm follows)
                float missAcross = c.missAcross;   // (the palm from its spot across her skin, once it slipped: what a hand resting on her keeps small)
                if (!w.still) {   // (a still frame: nothing slips where nothing moved - what its last look found)
                    const V3    off = Tangent(palmNow - S, Nn);
                    // (LOCK RULE - a locked hand another drag must keep - keepOn - stays on its spot: it slips only once its
                    // palm is kKeepLead off it - the drag is held back before that, Assist.h's hold - never crept along by a palm its strained
                    // arm leaves a hair off it frame after frame)
                    const float lo2 = Len(off), lead = (keepLead ? kKeepLead : kSlipLead) * scale;
                    missAcross = lo2;
                    if (c.phase == Phase::kPlaced && lo2 > lead && c.spot.Ok()) {
                        V3                move = off * (1.0f - lead / lo2);
                        const SF::SkinHit hh = SpotHit(partner->layers, c.homeSpot, skip, false);
                        if (hh.ok) {   // (no further than kSlipMost from where it was put)
                            const V3    to = Tangent(S + move - hh.point, Nn);
                            const float l = Len(to), most = kSlipMost * scale;
                            if (l > most) move = Tangent(hh.point + to * (most / l) - S, Nn);
                        } else if (!c.spot.Same(c.homeSpot)) move = {};   // (where it was put isn't on her skin this frame: no further)
                        if (Len(move) > 1e-6f) {
                            SpotWalk(partner->layers, c.spot, move, skip);
                            if (const SF::SkinHit h2 = SpotHit(partner->layers, c.spot, skip, false); h2.ok) {
                                c.u = A.Local(h2.point), c.n = Norm(A.LocalDir(h2.normal), c.n);
                                missAcross = Len(Tangent(palmNow - h2.point, Norm(h2.normal, Nn)));
                                // (a resting palm: off its spot across her skin, and its probes on average above where they rest)
                                c.palmMiss = tg.rest ? std::sqrt(missAcross * missAcross + (std::max)(restErr, 0.0f) * (std::max)(restErr, 0.0f))
                                                     : Len(palmNow - (h2.point - Norm(h2.normal, Nn) * tg.press));
                            }
                        }
                    }
                    c.slip = c.u - c.home;   // (how far it has slipped from where it was put, her bone's units: the log's)
                }
                // ... and its fingers' way: one its arm can't turn the hand to (past kRollLead) turns to within kRollLead
                // of the way the hand lies - the arm then keeps the palm on its spot rather than straining after the turn (a hand at its
                // arm's limits shifting its palm a little each frame). Not while it turns to a new class' way, nor under the user's drag,
                // nor around a limb (its fingers' way is the grip itself: a wrap turned off it digs its fingers in)
                if (!w.still && c.phase == Phase::kPlaced && !dragging && !c.turning && c.kind != Kind::kWrap) {
                    const V3    nl = Norm(c.n, { 0, 0, 1 });
                    const V3    a = Norm(Tangent(c.f, nl), { 0, 1, 0 });
                    const V3    b = Norm(Tangent(A.LocalDir(FrameOf(hand, SB(s, sHand)).Dir(hs.fingerDir)), nl), a);
                    const float ang = std::atan2(Dot(Cross(a, b), nl), Dot(a, b)), lead = Deg(kRollLead);
                    if (std::fabs(ang) > lead) {
                        const float th = ang > 0.0f ? ang - lead : ang + lead;
                        c.f = Norm(a * std::cos(th) + Cross(nl, a) * std::sin(th), a);
                    }
                }

                // ---- the fingers, on her real skin
                st.checkMs += msSince(tPhase), tPhase = Clock::now();
                const float spreadUser = user.v[SD(s, dFingerSpread)];
                c.spread = c.kind == Kind::kCup ? std::clamp(spreadUser + a_cs.cupSpread, rig.lo[SD(s, dFingerSpread)], rig.hi[SD(s, dFingerSpread)]) : spreadUser;
                v.v[SD(s, dFingerSpread)] = c.spread;
                // (a ride's - the last look's, and as far again as its palm has risen off its spot since: a hand its arm lifts off
                // her is seen at once)
                const float palmUp = Dot(palmNow - S, Nn);
                // (... at a look its palm's, back's and edges' nearest, then each finger as drawn - not the fingers at their straightest the
                // check reads: round a limb those reach her where the hand drawn floats)
                float nearDrawn = w.still ? c.nearDrawn : w.ride ? c.nearDrawn + (std::max)(0.0f, palmUp - c.upLook) : handDeep;   // (the hand as drawn, its nearest probe - off her past kEaseMiss: no hand resting on her)
                // (nothing drawn before a good start: no fingers to close; a still frame keeps its grips. Eased back
                // it grasps too, within the budget - its fingers as they would rest on her are what says whether it may take hold again; with
                // the grips of before its ease it would read a finger in her and ease again the frame after taking hold)
                if (!w.still && !w.ride && (c.good || c.phase == Phase::kPlaced)) {
                    const Field                coarse = FieldOf(patch);
                    const std::array<float, 5> gripPrev = c.grasp.grip;
                    const float                thumbPrev = c.grasp.thumbSpread;
                    const bool                 drawn = c.weight > 0.0f && c.grasp.have;
                    // (a limb taken the user's own way, however it can: a flat hand's grip)
                    const Kind        gk = c.kind == Kind::kWrap && c.attempt >= 2 ? Kind::kFlat : c.kind;
                    // (the fingers this look grasps - taking hold, one a frame in turn (a fresh hand's search of all five costs
                    // 1.7 ms a frame; it settles till each had its turn: kEngageFingers); rising or resting, the user not holding it, half of
                    // them a look in turn; the user's drag, a class switched: all of them)
                    unsigned mask = 0x1Fu;
                    int      budget = 0;
                    if (c.phase == Phase::kEngaging) mask = 1u << (c.graspTurn++ % 5u);
                    else {
                        // (and those due - a ride saw one going in, a look measured one in her as drawn, a budget left one
                        // out; the user not holding it, within kGraspBudget looks at her real skin - every finger a look, or the thumb
                        // stepping round a limb, costs 1 to 4 ms a frame; the fingers left out are measured as drawn, below)
                        if (!w.held && !reclass && c.grasp.have) mask = ((c.grasp.half ^= 1u) ? 0x07u : 0x18u) | (c.fingersDue & 0x1Fu);
                        if (!w.held) budget = kGraspBudget;
                    }
                    const GraspResult gr = Grasp(rig, a_an, s, hand, v, hs, gk, real, a_cs, c.grasp, !reclass, gk == Kind::kWrap && c.around ? &patch : nullptr, &coarse, mask, budget, c.assisted);
                    c.fingersDue = std::uint8_t((c.fingersDue & ~gr.mask) | (mask & ~gr.mask));
                    if (c.phase == Phase::kEngaging && !seeding) c.settleN = std::uint8_t((std::min)(int(c.settleN) + 1, 255));
                    // a drawn finger closes and opens at most kGripRate a second (0.05 a frame): no snap (the next frame goes on
                    // from where it is) - the thumb's spread as well. What the grasp found is kept (gripGoal): the frames riding her
                    // until the next look go on toward it at the same rate
                    std::array<bool, 5> held{};
                    c.gripGoal = c.grasp.grip, c.thumbGoal = c.grasp.thumbSpread;
                    if (drawn) {
                        const float most = (std::min)(0.05f, kGripRate * dt);
                        for (int f = 0; f < 5; ++f) {
                            const float g = std::clamp(c.grasp.grip[std::size_t(f)], gripPrev[std::size_t(f)] - most, gripPrev[std::size_t(f)] + most);
                            held[std::size_t(f)] = g != c.grasp.grip[std::size_t(f)];
                            c.grasp.grip[std::size_t(f)] = g;
                        }
                        const float ts = std::clamp(c.grasp.thumbSpread, thumbPrev - most, thumbPrev + most);
                        held[0] = held[0] || ts != c.grasp.thumbSpread;
                        c.grasp.thumbSpread = ts;
                    }
                    st.fieldQueries += gr.evaluations * 4;
                    // (a finger the rate held back isn't where the grasp measured it - measured again where it is drawn, for how
                    // far off her or in her the hand as drawn is: nearDrawn - a baked hand's rules use it; one the user holds keeps the
                    // grasp's own measure)
                    for (int f = 0; f < 5; ++f) {
                        float d = gr.deepest[std::size_t(f)];
                        V3    at = gr.at[std::size_t(f)];   // (where its deepest probe is)
                        // a finger this look didn't grasp is measured as drawn too (its last grasp's measure is of the hand
                        // as it was then); one in her past the tolerance opens at the grip's rate and is due at the next look
                        const bool left = !((gr.mask >> f) & 1u) && c.grasp.have && c.phase == Phase::kPlaced && gr.deepest[std::size_t(f)] < 0.3f;   // (near her at its last grasp)
                        bool       opened = false;
                        if ((held[std::size_t(f)] || left) && gr.deepest[std::size_t(f)] > -9.0f) {
                            auto measure = [&](float a_g, V3& a_at) {
                                v.v[GD(s, f)] = a_g;
                                if (f == 0 && rig.dofLive[TD(s)]) v.v[TD(s)] = c.grasp.thumbSpread;
                                Snap fs = hand;
                                ArmFK(rig, a_an, v, s, FingerJointBits(f), hand, fs, FingerJointBits(f));
                                V3        q[4 + kThumbProbes];
                                const int nq = FingerProbesWorld(fs, s, f, hs, q);
                                float     m = 1.5f;
                                for (int k = 0; k < nq; ++k)
                                    if (const float x = real(q[k], 1.5f); x < m) m = x, a_at = q[k];
                                st.fieldQueries += nq;
                                return m;
                            };
                            d = measure(c.grasp.grip[std::size_t(f)], at);
                            if (left && d < -((std::min)(a_cs.tolerance, a_cs.fingerTolerance) + 0.05f)) {
                                c.fingersDue = std::uint8_t(c.fingersDue | (1u << f));
                                const int gd = GD(s, f);
                                if (drawn && f != 0 && rig.dofLive[gd]) {
                                    const float g0 = c.grasp.grip[std::size_t(f)], go = (std::max)(rig.lo[gd], g0 - (std::min)(0.05f, kGripRate * dt));
                                    V3          ao = at;
                                    if (go < g0)
                                        if (const float dOpen = measure(go, ao); dOpen > d) c.grasp.grip[std::size_t(f)] = go, c.gripGoal[std::size_t(f)] = go, d = dOpen, at = ao, opened = true;
                                    v.v[gd] = c.grasp.grip[std::size_t(f)];
                                }
                            }
                        }
                        nearDrawn = (std::min)(nearDrawn, d);
                        deepest = (std::min)(deepest, left ? d : gr.deepest[std::size_t(f)]);
                        // (its pads as drawn on the stand-in against her real skin there - a ride's guess of the finger where it lies
                        // on nothing of her it could follow)
                        if (d > -9.0f) c.fingerBias[std::size_t(f)] = d - detail::FingerOnPatch(rig, a_an, v, s, f, c.grasp.grip[std::size_t(f)], hand, hs, patch);
                        // a finger grasped this look (or measured again as drawn) near her skin: its deepest probe's spot on
                        // her mesh, and its offset from that spot's plane - a ride reads her skin there as it moves (a breast's side under the
                        // little finger moves its own way, not as the stand-in at the palm does)
                        if (((gr.mask >> f) & 1u) || held[std::size_t(f)] || opened) {
                            V3 P0, nP;
                            if (d > -9.0f && d < 1.0f && NearestSpot(partner->layers, at, 1.5f, skip, c.tipSpot[std::size_t(f)]) &&
                                SpotPlane(partner->layers, c.tipSpot[std::size_t(f)], P0, nP))
                                c.tipBias[std::size_t(f)] = d - detail::FingerOnPlane(rig, a_an, v, s, f, c.grasp.grip[std::size_t(f)], hand, hs, P0, nP);
                            else c.tipSpot[std::size_t(f)] = MeshSpot{};
                            st.fieldQueries += 3;
                        }
                    }
                }
                else if (w.ride && c.weight > 0.0f && c.grasp.have) {   // riding her - its fingers on toward what its last look found
                    const float most = (std::min)(0.05f, kGripRate * dt);
                    // (... each finger as drawn on her skin where it lay at the last look - that spot's plane as her skin moves, its offset
                    // then added (the stand-in's guess where it lay on nothing near): one in past the tolerance opens at the grip's rate and
                    // ends the ride - the next frame looks at her skin, every finger. A guess on the stand-in alone would
                    // miss her skin moving its own way under the far fingers)
                    c.grasp.thumbSpread = std::clamp(c.thumbGoal, c.grasp.thumbSpread - most, c.grasp.thumbSpread + most);
                    if (rig.dofLive[TD(s)]) v.v[TD(s)] = c.grasp.thumbSpread;
                    // (its palm, back and edges: the last look's, as far as the palm moved off her since; or those nearest her
                    // as read on her skin now - guardDeep)
                    const float handPart = (std::min)(c.handDeep + (palmUp - c.upLook), guardDeep);
                    float       fingers = 9.0f;
                    for (int f = 0; f < 5; ++f) {
                        const int   gd = GD(s, f);
                        const float g0 = c.grasp.grip[std::size_t(f)], g1 = std::clamp(c.gripGoal[std::size_t(f)], g0 - most, g0 + most);
                        V3          P0, nP;
                        const bool  on = c.tipSpot[std::size_t(f)].Ok() && SpotPlane(partner->layers, c.tipSpot[std::size_t(f)], P0, nP);
                        auto        est = [&](float a_g) {
                            return on ? detail::FingerOnPlane(rig, a_an, v, s, f, a_g, hand, hs, P0, nP) + c.tipBias[std::size_t(f)]
                                             : detail::FingerOnPatch(rig, a_an, v, s, f, a_g, hand, hs, patch) + c.fingerBias[std::size_t(f)];
                        };
                        float g = g1, e1 = est(g1);
                        // (closing on toward its last look's grip only while that keeps it out of her past the tolerance - her
                        // skin may have come nearer since: a finger closing on into it would go into her)
                        if (g1 > g0 && e1 < -(std::min)(a_cs.tolerance, a_cs.fingerTolerance))
                            if (const float e0 = est(g0); e0 > e1) g = g0, e1 = e0;
                        if (e1 < -((std::min)(a_cs.tolerance, a_cs.fingerTolerance) + 0.05f)) {   // (the fingers' tolerance)
                            c.rideOk = false, c.fingersDue = std::uint8_t(c.fingersDue | (1u << f));   // (that finger due at the next look)
                            // (opened at the grip's rate from where it was drawn - not the thumb: opened, its tip turns into what the palm faces)
                            if (f != 0 && rig.dofLive[gd]) {
                                const float go = (std::max)(rig.lo[gd], g0 - most);
                                if (go < g1)
                                    if (const float eo = est(go); eo > e1) g = go, e1 = eo;
                            }
                        }
                        c.grasp.grip[std::size_t(f)] = g, v.v[gd] = g;
                        fingers = (std::min)(fingers, e1);
                    }
                    // (the ride's measures - the hand's nearest part and its deepest - from its fingers as read now)
                    nearDrawn = (std::min)(handPart, fingers);
                    deepest = (std::min)(handPart, fingers);
                }
                st.graspMs += msSince(tPhase);
                c.deepest = deepest;

                // ---- engaged, failed, pulled off
                if (c.phase == Phase::kEngaging) {
                    // (nothing is drawn while it takes hold - the rise starts once placed, the way it takes chosen: a
                    // way that doesn't fit is never drawn, so trying another one never mixes two arms)
                    if (c.seed >= (std::min)(a_cs.seeds, 6)) {
                        // checked on her real skin as it would be drawn (the seeds see the stand-in): it fits only as
                        // the fail rule keeps a hand - nothing of it past failDeep in her skin, its palm within failMiss of its spot (one taken
                        // deeper would rise onto her and let go a moment later); till then it settles - its lift going on, nothing drawn - at most
                        // failHold, and at least till each finger was grasped on the arm it has (kEngageFingers). One that doesn't fit is never
                        // drawn: a limb's hand that can't keep out of her this way (a neck's: its heel in her jaw, its edge in her shoulder)
                        // tries the other way round, then the user's own way - however it can; else it can't rest there (one that reached
                        // her but would go into her skin says so: deepFail)
                        // a hand on its owner's own body never takes hold with its back pressed into another's body past kSelfOther
                        // (her own breast cupped while she is pressed to him: no room for the hand there)
                        bool clear = true;
                        if (partner == &e) {
                            const Frame Hh = FrameOf(hand, SB(s, sHand));
                            std::array<V3, 16> q{};
                            int                nq = 0;
                            for (int k = 0; k < hs.nBack && nq < 8; ++k) q[std::size_t(nq++)] = Hh.At(hs.back[std::size_t(k)]);
                            for (int f = 1; f < 5; ++f) {   // (its knuckles and its fingertips as drawn)
                                V3        pads[4];
                                const int n = FingerPadsWorld(hand, s, f, hs, pads);
                                if (n > 0) q[std::size_t(nq++)] = pads[0];
                                if (n > 1) q[std::size_t(nq++)] = pads[n - 1];
                            }
                            for (std::size_t p = 0; p < a_actors.size() && clear; ++p) {
                                if (p == i || !a_actors[p].rig || a_actors[p].layers.empty()) continue;
                                LayerField  lo{ a_actors[p].layers, skipOf(a_actors[p]) };
                                const Field fo = FieldOf(lo);
                                for (int k = 0; k < nq && clear; ++k) clear = fo(q[std::size_t(k)], 2.0f) >= -kSelfOther;
                            }
                        }
                        const bool fits = c.good && deepest >= -a_cs.failDeep && c.palmMiss <= a_cs.failMiss && clear;
                        if (c.good && (!fits || c.settleN < kEngageFingers) && c.settle < a_cs.failHold) c.settle += dt;
                        else if (!fits && c.assisted && a_cs.assistBox && !c.unboxed) {
                            // a hand the assistant brought that can't rest there inside its comfortable box tries again
                            // without it - the box is how it rests, not whether it may (no event: still taking hold)
                            c.unboxed = true, c.seed = 0, c.good = false, c.weight = c.ramp = c.wvel = 0.0f;
                            c.settle = 0.0f, c.settleN = 0;
                        } else if (!fits && c.kind == Kind::kWrap && !c.restored && c.attempt < 2) {
                            // (still taking hold: no event; the little weight of the way that didn't fit back to 0 - the next way's seeds aren't drawn)
                            ++c.attempt, c.seed = 0, c.good = false, c.weight = c.ramp = c.wvel = 0.0f;
                            c.settle = 0.0f, c.settleN = 0;
                        } else if (fits) {
                            c.phase = Phase::kPlaced, c.backFirst = false;
                            event(e, s, c, ContactEvent::What::kPlaced, mesh);
                        } else {
                            c.deepFail = c.good && c.palmMiss <= a_cs.failMiss;
                            release(e, s, c, Why::kCantReach);
                        }
                    }
                } else {
                    if (!c.eased) detail::Rise(c, dt, a_cs);
                    // (a baked hand nobody holds is judged as it rests on her - its palm across her skin from its spot
                    // and how far its nearest part is off her skin: a hand tilted against its arm's limits rests on its edge, its palm
                    // higher than asked. One the user holds: its palm's whole miss)
                    const bool baked = c.locked && !w.held;
                    // (one depth rule - the engage's fit: a hand that took hold lets go of her, or eases back, for depth only
                    // sunk in her a whole unit (below); its lift and its fingers keep it out of her. Failing is its palm the arm can't bring
                    // to its spot: out of its reach)
                    const bool fail = (baked ? missAcross : c.palmMiss) > a_cs.failMiss;
                    // (a frame that holds again takes back one that didn't, no more: a hand in and out of the depth limit frame by
                    // frame fails too)
                    const float dte = c.eased ? dtr : dt;   // (an eased hand's look covers the frames it idled since its last)
                    c.failTime = fail ? c.failTime + dte : (std::max)(0.0f, c.failTime - dte);
                    if (c.locked && !w.held) {
                        // a baked hand (the user locked it there and lets the scene run) never lets go of her for a stretch its arm
                        // can't keep it on her: it eases back to where it was locked (its weight falls as a let-go's, its grips let go),
                        // still taking hold of the same spot, and takes hold again once its arm keeps it there kRetakeHold - no event,
                        // nothing on the HUD. Only once she is out of its reach (its palm kBakedMiss off its spot kBakedHold) it lets go.
                        // (a palm off its spot past kEaseMiss - its spot slipped as far as it may - eases back at once: a hand
                        // drawn fully rests on her)
                        // (riding her - its nearest part only guessed - its palm risen kEaseUp over where it presses in is off her too)
                        const bool riseOff = w.ride && palmUp + tg.press > kEaseUp * scale;
                        // (sunk in her - a hand still rising by its hand itself: its fingers open as it rises, its lift and
                        // its grasp keep them out; one drawn fully by its nearest part as drawn)
                        const float sinkAt = c.weight < 1.0f ? handDeep : nearDrawn;
                        const bool  offNow = missAcross > kEaseMiss * scale || nearDrawn > kEaseMiss * scale || sinkAt < -kEaseDeep * scale || riseOff;
                        c.failTime = (std::min)(c.failTime, 2.0f * a_cs.failHold);
                        // a ride only guesses how far its hand is off her skin (its palm's rise, its fingers on her skin's
                        // planes) - one that seems off looks the next frame, and only what a look sees eases it back (eased on a ride's guess, a
                        // hand her motion lifted for a frame would let go of her and take hold again, on and on). Its palm off its spot across her
                        // skin is no guess (her skin there is read, the palm drawn): that eases it back at once, ride or look
                        // only what a look sees decides (a ride's measures are guesses: one that seems beyond its reach
                        // looks the next frame). In her past kEaseDeep it eases back at once (its arm can't keep it out of her: no hand drawn
                        // sunk in her - waiting first would draw it deep into her in a moving scene). Beyond its reach otherwise
                        // (its palm off its spot across her skin, off her skin, failing) it stays drawn at the best its arm can do, and eases
                        // back only after kEaseAfter of that on end (an ease a frame after a take-hold, and the next take-hold a moment later, would pump the hand); eased back,
                        // it takes hold again after kRetakeHold back in its reach on end - and no sooner than kRetakeEvery after its last one
                        const bool beyond = offNow || fail;
                        const bool sinks = sinkAt < -kEaseDeep * scale;
                        if (w.ride) {
                            if (beyond) c.rideOk = false;
                        } else {
                            c.offTime = offNow ? c.offTime + dte : 0.0f;
                            c.sinceRetake = (std::min)(c.sinceRetake + dtr, 1e9f);   // (the time since its last look - its rides' and still frames' too)
                            if (!c.eased) {
                                c.beyondTime = beyond ? c.beyondTime + dte : 0.0f;
                                // (LOCK RULE - never while another drag must keep it: keepOn)
                                if (!keepOn && (sinks || c.beyondTime >= kEaseAfter)) {
                                    c.eased = true, c.fallArm = c.arm, LetGoGrips(rig, s, c), c.offTime = 0.0f, c.holdTime = 0.0f;
                                    c.easeWhy = std::uint8_t(sinks ? 3 : missAcross > kEaseMiss * scale ? 1 : nearDrawn > kEaseMiss * scale ? 2 : 4);
                                }
                            } else {
                                c.holdTime = beyond ? 0.0f : c.holdTime + dte;
                                if (c.holdTime >= kRetakeHold && c.sinceRetake >= kRetakeEvery)
                                    c.eased = false, c.retake = true, c.sinceRetake = 0.0f, c.beyondTime = 0.0f;
                            }
                        }
                        c.outTime = c.palmMiss > kBakedMiss * (std::max)(A.s, 0.2f) ? c.outTime + dte : 0.0f;
                        if (c.outTime > kBakedHold && !keepOn) c.deepFail = false, release(e, s, c, Why::kCantReach);
                        else if (c.eased) detail::Fall(c, dt, a_tu);   // (its idle frames fell each)
                    } else {
                        c.eased = false;   // (a baked hand the user takes hold of again is the user's: drawn as it rests)
                        // (the palm twice the miss off its spot: at once. Its palm the arm can't bring to its spot -
                        // the user's own drag out of its reach - is the only "can't reach"; depth lets go only of a hand sunk in her a whole
                        // unit (her motion pushing it in past what its arm can take out) or a finger stuck in her that can't open out (Grasp's
                        // -9), said as such - "can't rest on her there")
                        const bool sunk = deepest < -4.0f * a_cs.tolerance;
                        if (c.failTime > a_cs.failHold || sunk || c.palmMiss > 2.0f * a_cs.failMiss) {
                            c.deepFail = sunk && c.palmMiss <= a_cs.failMiss;
                            release(e, s, c, Why::kCantReach);
                        }
                    }
                    if (dragging && c.phase == Phase::kPlaced) {   // (pulled off: only while the user moves it)
                        // (a palm pushed deep into her is no pull - past the query's reach the field reads it as far
                        // off: its height over the spot says which side it is on)
                        const float du = (std::min)(real(w.palm, a_cs.release + 1.0f), Dot(w.palm - S, Nn));
                        ++st.fieldQueries;
                        c.farTime = du > a_cs.release ? c.farTime + dt : 0.0f;
                        if (c.farTime > a_cs.releaseHold) release(e, s, c, Why::kLetGo);
                    } else c.farTime = 0.0f;
                }
                // (a rise cut short by a release falls from the very arm drawn: the fall's blend starts there)
                if (c.phase == Phase::kReleasing && c.rising && c.weight > 0.0f)
                    for (int k = 0; k < 7; ++k) c.arm[std::size_t(k)] = ua[std::size_t(k)] + (c.riseArm[std::size_t(k)] - ua[std::size_t(k)]) / c.weight;
                if (c.phase == Phase::kReleasing) detail::Fall(c, dt, a_tu);
                // a hand rising onto her is drawn on the way between the user's hand and its resting one - its palm
                // point, its palm's and its fingers' ways blended by the weight, the arm solved onto that (warm from the arm drawn a
                // frame ago, drawn toward the movements' own blend), its grips and spread blended as values. The movements blended one
                // by one instead (two arms far apart) pass through what lies between them. Letting go (and easing back) blends the
                // values: it eases back as every point does
                if ((c.phase == Phase::kPlaced || c.phase == Phase::kEngaging) && !c.eased && c.ramp > 0.0f && c.weight > 0.0f && c.weight < 1.0f) {
                    const float wr = c.weight;
                    if (!c.rising) {   // (from the arm drawn now: the user's, or a fall's blend)
                        const float w0 = std::clamp(hb.weight, 0.0f, 1.0f);
                        for (int k = 0; k < 7; ++k) c.riseArm[std::size_t(k)] = ua[std::size_t(k)] + w0 * (hb.arm[std::size_t(k)] - ua[std::size_t(k)]);
                    }
                    const Frame Hu = w.user, Hc = FrameOf(hand, SB(s, sHand));
                    const V3    nu = Norm(Hu.Dir(hs.palmNormal), { 0, 0, -1 }), nc = Norm(Hc.Dir(hs.palmNormal), nu);
                    const V3    fu = Norm(Tangent(Hu.Dir(hs.fingerDir), nu), Norm(Cross(nu, { 0, 0, 1 }), { 1, 0, 0 })), fc = Norm(Tangent(Hc.Dir(hs.fingerDir), nc), fu);
                    // (the hand stays as it is drawn while its fingers open - the first third of the rise - then goes its way)
                    const float wa = wr < 1.0f / 3.0f ? 0.0f : Smoothstep(0.0f, 1.0f, (wr - 1.0f / 3.0f) * 1.5f);
                    const V3    nw = detail::SlerpDir(nu, nc, wa);
                    ArmTarget   tb;
                    tb.S = Hu.At(hs.palmPoint) + (Hc.At(hs.palmPoint) - Hu.At(hs.palmPoint)) * wa;
                    // (its probes kept off her as the arm's own solve keeps them: the stand-in and each probe's offset from her skin)
                    tb.N = -nw, tb.T = Norm(Tangent(detail::SlerpDir(fu, fc, wa), nw), fc), tb.press = 0.0f, tb.patch = &patch, tb.bias = c.bias.data(), tb.tolerance = a_cs.tolerance;
                    // (each probe as deep as the user's own pose has it, kRiseAllow more, at most: its depth there as this solve
                    // sees her skin - the user's own hand, hovering, may lie in her; its fingers at their straightest, as the
                    // solve's own probes)
                    std::array<float, kProbes> allow{};
                    if (wa > 0.0f) {
                        Snap hu = base;
                        ArmFK(rig, a_an, user, s, kArmJointBits, base, hu);
                        for (int k = 0; k < kProbes; ++k) {
                            allow[std::size_t(k)] = kRiseFloor;
                            if (!hp.on[std::size_t(k)]) continue;
                            float    depth = 0.0f;
                            const V3 p = ProbeWorld(hu, s, hp, k, &depth);
                            allow[std::size_t(k)] = (std::max)(kRiseFloor, -(std::min)(patch.Dist(p) - depth + c.bias[std::size_t(k)], 0.0f) + kRiseAllow);
                        }
                        tb.tolerances = allow.data();
                    }
                    Arm toward{}, x = c.riseArm, rlo = lo, rhi = hi;
                    for (int k = 0; k < 7; ++k) {   // (the turn a frame allows, as the arm's own solve: a box the solve keeps to)
                        const std::size_t i = std::size_t(k);
                        toward[i] = ua[i] + (c.arm[i] - ua[i]) * wa;
                        rlo[i] = (std::max)(lo[i], c.riseArm[i] - most), rhi[i] = (std::min)(hi[i], c.riseArm[i] + most);
                        if (!(rlo[i] <= rhi[i])) rlo[i] = rhi[i] = std::clamp(c.riseArm[i], lo[i], hi[i]);
                    }
                    if (wa > 0.0f) SolveArm(rig, a_an, s, base, user, hs, hp, tb, toward, rlo, rhi, x, kRiseIterations);
                    c.riseArm = x, c.rising = true;
                    // (drawn as DrawnValues blends: user + weight x (hb - user) is the frame blend's arm - the weight stays the rise's own)
                    hb.weight = wr;
                    for (int k = 0; k < 7; ++k) hb.arm[std::size_t(k)] = ua[std::size_t(k)] + (x[std::size_t(k)] - ua[std::size_t(k)]) / wr;
                    // (its fingers open first - those that end more open than the user has them, by a third of the rise: the user's own
                    // curl, hovering, can lie in her - while the hand stays; the hand then comes down onto her, turning, and its fingers
                    // close onto her as it lands, from 0.7 of the rise on)
                    hb.spread = c.spread;
                    // (the thumb's spread goes its way by two thirds of the rise - out round a limb before the fingers close, back
                    // beside the index on flat skin)
                    Values vr = user;
                    for (int k = 0; k < 7; ++k) vr.v[ArmDof(s, k)] = x[std::size_t(k)];
                    vr.v[SD(s, dFingerSpread)] = c.spread;
                    if (rig.dofLive[TD(s)]) {
                        const float tu = user.v[TD(s)], tc = c.grasp.thumbSpread;
                        const float drawn = tu + (tc - tu) * (std::min)(1.0f, 1.5f * wr);
                        hb.thumb = tu + (drawn - tu) / wr, vr.v[TD(s)] = drawn;
                    } else hb.thumb = std::numeric_limits<float>::quiet_NaN();
                    // its relaxed shape - as the thumb's spread, by two thirds of the rise
                    if (shapeK > 0.0f) {
                        const float su = user.v[HS(s)], drawn = su + (shapeK - su) * (std::min)(1.0f, 1.5f * wr);
                        hb.shape = su + (drawn - su) / wr, vr.v[HS(s)] = drawn;
                    } else hb.shape = std::numeric_limits<float>::quiet_NaN();
                    // (... and none of a finger as drawn on the way in her past the tolerance - on the stand-in, with the finger's
                    // offset from her skin at the last look: one that would be is opened till it isn't, as far as it opens)
                    Snap hr = base;
                    ArmFK(rig, a_an, vr, s, kArmJointBits, base, hr);
                    for (int f = 0; f < 5; ++f) {
                        const int   d = GD(s, f);
                        // (around a limb as far open as they go - they turn round it on the way; elsewhere as open as they end up)
                        const float gu = user.v[d], g = c.grasp.grip[std::size_t(f)];
                        const float gl = c.kind == Kind::kWrap && rig.dofLive[d] ? (std::min)(rig.lo[d], g) : (std::min)(gu, g);
                        float       drawn = wr < 1.0f / 3.0f ? gu + (gl - gu) * (3.0f * wr) : wr < 0.7f ? gl : gl + (g - gl) * ((wr - 0.7f) / 0.3f);
                        if (f != 0 && rig.dofLive[d] && c.grasp.have)   // (not the thumb: opened, its tip turns into what the palm faces)
                            for (int q = 0; q < 12 && drawn > rig.lo[d]; ++q) {
                                if (detail::FingerOnPatch(rig, a_an, vr, s, f, drawn, hr, hs, patch) + c.fingerBias[std::size_t(f)] >= -(std::min)(a_cs.tolerance, a_cs.fingerTolerance)) break;
                                drawn = (std::max)(rig.lo[d], drawn - 0.1f);
                            }
                        hb.grip[std::size_t(f)] = gu + (drawn - gu) / wr;
                    }
                } else {
                    c.rising = false;
                    hb.weight = c.weight;
                    // (eased back, it falls from the arm it had then - the solve going on meanwhile is the contact's)
                    hb.arm = c.eased && c.phase == Phase::kPlaced ? c.fallArm : c.arm, hb.grip = c.grasp.grip, hb.spread = c.spread;
                    hb.thumb = rig.dofLive[TD(s)] ? c.grasp.thumbSpread : std::numeric_limits<float>::quiet_NaN();   // the thumb's spread
                    hb.shape = shapeK > 0.0f ? shapeK : std::numeric_limits<float>::quiet_NaN();   // its relaxed shape
                }
                // its look at her real skin - one frame more since it (still), or this frame's: what it read, and whether it
                // left nothing to finish (resting fully drawn, nothing lifted, no slip on, no class switched or turning, not failing)
                if (w.still) c.realAge += dt;
                else if (w.ride) {   // a ride - no look at her skin: the next one covers its time; one it can't keep on her looks the next frame
                    c.realAge += dt, c.missAcross = missAcross;
                    // (... one that moved nothing of it, bit for bit, settled as a look that changed nothing: still frames may follow while
                    // nothing it reads moves)
                    float moved = (std::max)({ Len(c.u - uBefore), Len(c.n - nBefore), std::fabs(c.pressAdj - pressBefore), std::fabs(c.spread - spreadBefore),
                        std::fabs(c.grasp.thumbSpread - thumbBefore) });
                    for (int k = 0; k < 7; ++k) moved = (std::max)(moved, std::fabs(c.arm[std::size_t(k)] - armBefore[std::size_t(k)]));
                    for (int f = 0; f < 5; ++f) moved = (std::max)(moved, std::fabs(c.grasp.grip[std::size_t(f)] - gripBefore[std::size_t(f)]));
                    c.realOk = moved <= kSettled && c.phase == Phase::kPlaced && !c.eased && !(c.failTime > 0.0f);
                    if (c.realOk) c.realSig = w.sig;
                    // (... or its palm risen off its spot)
                    const float up = Dot(FrameOf(hand, SB(s, sHand)).At(hs.palmPoint) - S, Nn) + tg.press;
                    if (!(c.palmMiss <= kRideMiss * scale) || !(up <= kRideMiss * scale) || res.deepest < -(a_cs.tolerance + 0.05f) || c.failTime > 0.0f || c.phase != Phase::kPlaced || c.eased)
                        c.rideOk = false;
                }
                else {
                    c.realAge = 0.0f, c.realSig = w.sig;
                    c.missAcross = missAcross, c.nearDrawn = nearDrawn, c.restErr = restErr, c.upLook = palmUp, c.handDeep = handDeep;
                    float moved = (std::max)({ Len(c.u - uBefore), Len(c.n - nBefore), std::fabs(c.pressAdj - pressBefore), std::fabs(c.spread - spreadBefore),
                        std::fabs(c.grasp.thumbSpread - thumbBefore) });
                    for (int k = 0; k < 7; ++k) moved = (std::max)(moved, std::fabs(c.arm[std::size_t(k)] - armBefore[std::size_t(k)]));
                    for (int f = 0; f < 5; ++f) moved = (std::max)(moved, std::fabs(c.grasp.grip[std::size_t(f)] - gripBefore[std::size_t(f)]));
                    // (... and what it read of her: her bend there, its probes' reads - still easing toward hers or not)
                    moved = (std::max)({ moved, std::fabs(c.k1 - k1Before), std::fabs(c.k2 - k2Before), Len(c.t1 - t1Before) });
                    for (int k = 0; k < kProbes; ++k)
                        moved = (std::max)({ moved, std::fabs(c.bias[std::size_t(k)] - biasBefore[std::size_t(k)]), std::fabs(c.seen[std::size_t(k)] - seenBefore[std::size_t(k)]) });
                    c.realOk = c.phase == Phase::kPlaced && c.weight >= 1.0f && !c.rising && !c.turning && !lifted && !reclass && !c.eased && !(c.failTime > 0.0f) &&
                               c.slip.x == 0.0f && c.slip.y == 0.0f && c.slip.z == 0.0f && moved <= kSettled;
                    // the ride's frame - the hand bone in its spot's triangle as this look leaves it - and whether it may ride
                    // (resting fully drawn, nothing lifted, no class switched or turning, not failing, its spot where it was put)
                    c.rideOk = false;
                    Frame Tf;
                    if (c.phase == Phase::kPlaced && SpotFrame(partner->layers, c.spot, Tf)) {
                        c.rideN = Tf.R.TMul(Norm(A.Dir(c.n), Tf.R.Col(2))), c.rideHp = hp;
                        c.rideOk = c.weight >= 1.0f && !c.rising && !c.turning && !reclass && !c.eased && !(c.failTime > 0.0f) && !dragging && !(c.offTime > 0.0f);
                    }
                }
                if (c.phase == Phase::kEngaging) ++st.engaging;
                else if (c.phase == Phase::kPlaced) ++st.placed, ++(w.still ? st.still : w.ride ? st.riding : st.looking);
            }
        }
        if (a_stats) *a_stats = st;
    }
}
