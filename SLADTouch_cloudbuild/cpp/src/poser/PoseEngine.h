// Fabulous Poser: applies the posing offsets to one actor's skeleton, on top of whatever the animation (and the
// plugins before us in the frame) made of it this frame.
//
// How a frame goes (main thread, in front of Accurate Penetration in Main::Update's frame hook):
//   PreFrame
//     0. Undrawn   - a frame the animation didn't draw him (our mark still on his pelvis, ApplyOps): he is left
//                    exactly as he is - steps 1, 2b, 3, 4, 5 don't run - so nothing of ours goes on twice, whatever else
//                    lays his bones meanwhile.
//     1. UndoStale - a joint whose local rotation is still bit-for-bit what we wrote last frame was NOT refreshed by
//                    the animation (a bone no animation drives, such as the breast roots ...): it gets back exactly the
//                    local rotation it had before our offset (kept from last frame) and its subtree is turned back with
//                    it, so nothing is ever applied twice and nothing drifts.
//     2. Snapshot  - world transforms of every bone we use (and which bones a dismemberment shrank away).
//     2b. Kneel    - a standing man's hips moved up / down and forward / back, his legs laid again to keep their footing (Kneel.h);
//                    the snapshot then holds that pose, and everything after builds on it.
//     3. Measure   - each joint's total angle against its anatomical zero -> how far our offset may go this frame.
//   (the user's input lands here: drags move targets, clamped to those ranges)
//   PostFrame
//     4. Smooth    - each movement eases toward what the user asked (drag: a quick first-order follow; released: a
//                    critically damped return, no overshoot), clamped to the range.
//     5. Apply     - ancestors first, each joint's offset becomes one world rotation about the joint; the joint's whole
//                    subtree is turned rigidly (what SMP / CBPC / PPA / other plugins put in the children's world
//                    transforms rides along, nothing is recomputed) and its local rotation is set to match, so whatever
//                    recomputes the skeleton later in the frame reproduces the pose.
//     6. Handles   - where each interaction point is now.
// PostFrame comes in two halves, so a posed hand can rest on someone's skin in between:
//   PostFrameA     - 4, then the pose with the user's values (post), nothing written to the skeleton.
//   (the hand contact runs here, on every actor's post: it writes a blend per hand - Rig::hand)
//   PostFrameB     - 5 and 6 with the drawn values (DrawnValues: the user's, a placed hand's arm, grips and spread blended
//                    in by its weight; with no weight anywhere they are the user's, bit for bit - and A's turns are used
//                    as they are).
// PostFrame = A then B.
// The engine only sees a SkelAccess (function pointers), so this very code also runs outside the game, on the real XPMSE
// skeletons.
#pragma once

#include "Anatomy.h"
#include "Kneel.h"

#include <algorithm>
#include <bitset>
#include <cstring>

namespace SP
{
    template <class N>
    struct SkelAccess
    {
        M3 (*worldR)(N);
        V3 (*worldT)(N);
        float (*worldS)(N);
        M3 (*localR)(N);
        void (*setLocalR)(N, const M3&);
        N (*parent)(N);
        void (*rotateSubtree)(N, const V3& a_pivot, const M3& a_q);   // rigid: every descendant's world transform
        // the kneel (his hips moved up / down, forward / back: his pelvis' / spine's subtrees shifted, their local translations set to match)
        V3 (*localT)(N);
        void (*setLocalT)(N, const V3&);
        void (*translateSubtree)(N, const V3& a_delta);               // rigid: every descendant's world translation
    };

    inline bool SameBits(const V3& a, const V3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

    // Fabulous Poser 1.1: how far a joint may go
    //   kAnatomical  the measured anatomical limits (the joint's total angle) and the caps on our offset - as before
    //   kLoose       every measured range 1.5x as wide (centred on it), the caps x1.5
    //   kFree        no measured limits at all; the caps x2, never past 175 deg (an offset can't turn a joint round onto
    //                itself and flip). The skeleton checks (broken / flung / shrunk bones) stay in every mode
    enum class Freedom : std::uint8_t
    {
        kAnatomical,
        kLoose,
        kFree
    };
    inline constexpr float kWideCap = 3.0543262f;   // 175 deg

    // the offset caps of a movement in a mode
    inline void FreedomCaps(Freedom a_f, float a_capLo, float a_capHi, float& a_lo, float& a_hi)
    {
        const float k = a_f == Freedom::kFree ? 2.0f : a_f == Freedom::kLoose ? 1.5f : 1.0f;
        a_lo = std::max(a_capLo * k, -kWideCap), a_hi = std::min(a_capHi * k, kWideCap);
    }
    // a measured range in a mode (kFree doesn't use one)
    inline void FreedomRange(Freedom a_f, float& a_lo, float& a_hi)
    {
        if (a_f != Freedom::kLoose) return;
        const float w = 0.25f * (a_hi - a_lo);
        a_lo -= w, a_hi += w;
    }

    struct Tuning
    {
        float dragFollow = 0.035f;   // s, how quickly a dragged joint follows the mouse
        float returnSpeed = 9.0f;    // 1/s, the released joint's return (critically damped; ~0.6 s to settle)
        float holdFollow = 0.06f;    // s, a locked joint settling where it was left
        float maxReleaseVel = 3.0f;  // rad/s, the speed a released joint keeps (no flinging)
    };

    struct DofState
    {
        float target = 0.0f;    // what the user asked for (offset on top of the animation)
        float smooth = 0.0f;    // eased value, clamped to the joint's range
        float vel = 0.0f;
        bool  locked = false;   // stays when let go
        bool  held = false;     // being dragged / wheeled right now
        bool  touched = false;  // ever moved since the actor was added (log)

        bool Active() const { return held || locked || std::fabs(smooth) > 1e-4f || std::fabs(target) > 1e-4f || std::fabs(vel) > 1e-3f; }
    };

    struct Snap
    {
        std::array<M3, kBoneCount>    R{};
        std::array<V3, kBoneCount>    t{};
        std::array<float, kBoneCount> s{};
    };

    struct BallState
    {
        float flex = 0.0f, abd = 0.0f;   // the animation's angles this frame
        bool  valid = false;
        bool  haveFlex = false;           // flex is held over from an earlier frame near the pole
    };

    // one joint's turn (world rotation about the joint, its subtree turned rigidly)
    struct Op
    {
        int j = 0;
        M3  q;
    };

    // how steadily a man has stood on his feet - the least standing weight (StandingWeight) in each 0.1 s of the
    // last 2 s of frames the animation drew (0: not seen standing yet), and the gate the kneel opens by (StandingGate).
    // Carried over when his 3D is rebuilt mid-scene
    struct StanceWindow
    {
        static constexpr int   kBuckets = 20;
        static constexpr float kBucket = 0.1f;    // s
        static constexpr float kClose = 0.5f;     // s: how long the gate takes to shut from open ...
        static constexpr float kOpen = 0.5f;      // s: ... and to open from shut
        std::array<float, kBuckets> low{};
        int                         head = 0;
        float                       age = 0.0f;   // s into the newest bucket
        float                       gate = 0.0f;
    };

    // the value each movement is applied with (a_override: one movement at another value, for the drag mapping)
    struct Values
    {
        std::array<float, kDofCount> v{};
    };

    // one posed hand resting on someone's skin, as the hand contact solved it this frame - its arm (kArmSideDofs'
    // order), its grips (thumb .. little finger) and its spread - and how much of that is drawn: 0 = the user's pose
    // exactly, 1 = the contact's. DrawnValues reads it; the user's own values (the drag, the lock) are never touched by it
    struct HandBlend
    {
        float                weight = 0.0f;
        std::array<float, 7> arm{};
        std::array<float, 5> grip{};
        float                spread = 0.0f;
        // the thumb's spread (TD) - not a number: none of the contact's, the user's stays (a blend made without it)
        float                thumb = std::numeric_limits<float>::quiet_NaN();
        // the hand's shape (HS: 1 - the fingers laid to their relaxed shape, the grips closing them from there) - not a
        // number: none of the contact's, the user's stays (as the thumb's)
        float                shape = std::numeric_limits<float>::quiet_NaN();
    };

    template <class N>
    struct Rig
    {
        std::array<N, kBoneCount>                       node{};
        std::array<std::bitset<kBoneCount>, kBoneCount> sub{};       // sub[a][b]: b is in a's subtree (a itself included)
        std::array<bool, kDofCount>                     dofOk{};
        std::array<bool, kHandleCount>                  handleOk{};
        bool                                            player = false, female = true;
        bool                                            touch = false;   // TKL: a touch session's woman (her whole body point)
        bool                                            playerWhole = false;   // the player gets every point of his / her sex (main.cpp: PlayerPoints = 2)
        Freedom                                         freedom = Freedom::kAnatomical;   // set by the caller (the ini / MCM)

        std::array<DofState, kDofCount> dof{};

        // last frame's writes (the stale check / undo)
        std::array<M3, kBoneCount>   base{};      // the joint's local rotation before our offset
        std::array<M3, kBoneCount>   written{};   // the local rotation we left on it
        std::array<bool, kBoneCount> wrote{};
        // the kneel's carriers (the pelvis, and the spine where it doesn't hang under the pelvis - XPMSE has them
        // side by side under the COM's helper nodes): their local translations before / after its shift. Bones only
        // the animation and we write. [0], the pelvis, also carries our mark (UndrawnMark): written on every frame we
        // pose anything
        std::array<V3, 2>            baseT{}, writtenT{};
        std::array<bool, 2>          wroteT{};
        // this frame: the animation didn't draw him (our mark is still on his pelvis) - he is left exactly as he is
        bool                         undrawn = false;

        // this frame
        Snap                           raw;       // after the undo, before anything of ours (the animation's pose)
        Snap                           pre;       // raw with the kneel (his hips moved, his legs laid again), before our other offsets
        Snap                           post;      // with all our offsets (as drawn)
        // the kneel this frame: the hips' shift (world), how each leg holds him, the legs' turns (applied after
        // the shift, before every other offset)
        bool                           kneelActive = false;
        V3                             kneelShift{};
        V3                             kneelForward{ 0.0f, 1.0f, 0.0f };   // his level forward this frame (LevelForward)
        float                          kneelHeight = 0.0f;                 // the height laid this frame (the asked one - or below it, for forward / back)
        float                          standing = 0.0f;   // how much he stands on his feet this frame (StandingWeight)
        StanceWindow                   stance;            // ... and how steadily: the kneel's range is scaled by its gate
        // how much he is on his knees this frame (KneelingWeight), how steadily (forward / back only there), and
        // the arc his hips swing on about his knees this frame (along up)
        float                          kneeling = 0.0f;
        StanceWindow                   kneelStance;
        float                          kneelArc = 0.0f;
        std::array<LegHold, 2>         holds{};
        std::array<bool, 2>            legKneels{};   // this leg takes part (its thigh, calf and foot are there)
        std::array<KneelContact, 2>    contacts{};    // where it must stay this frame (world)
        std::array<Op, 6>              kneelOps{};
        int                            nKneelOps = 0;
        std::bitset<kBoneCount>        alive{};   // present and not shrunk away (a dismembered limb is scaled to ~0)
        std::array<bool, kDofCount>    dofLive{};
        std::array<bool, kHandleCount> handleLive{};
        std::array<float, kDofCount>   measured{}, reliable{}, lo{}, hi{};
        std::array<std::array<float, 15>, kDofCount> partLo{}, partHi{};
        std::array<std::array<float, 15>, 2> fingerMeas{};   // each finger joint's total bend this frame (the curl's parts' order)
        std::array<BallState, kBallCount> balls{};
        std::array<V3, kHandleCount>   hpos{}, hfacing{};
        std::array<bool, kHandleCount> hfacingSet{};
        int                            staleJoints = 0, opsApplied = 0;   // counters for the log
        int                            brokenKind = 0, brokenBone = -1;   // why the last snapshot failed (1 not finite, 2 flung, 3 shrunk, 4 not a rotation)
        float                          brokenValue = 0.0f;
        // each hand's rest on someone's skin (left, right) - the hand contact writes it between PostFrameA and
        // PostFrameB; a weight of 0 draws the user's pose bit for bit
        std::array<HandBlend, 2>       hand{};
        // PostFrameA's pose, for PostFrameB: the values it posed with and the turns they took (post holds the
        // pose). B lays these very turns when it draws the same values (nothing placed); this frame only
        Values                         valsA{};
        std::array<Op, kBoneCount>     opsA{};
        int                            nOpsA = 0;
        bool                           haveA = false;

        bool Has(int a_bone) const { return node[a_bone] != N{}; }
        bool AnyActive() const
        {
            for (auto& d : dof)
                if (d.Active()) return true;
            return false;
        }
    };

    // the kneel's carriers on this skeleton - his pelvis, and his spine unless it hangs under the pelvis (as in
    // the vanilla skeleton: then the pelvis carries it); never one under another. a_out[0] is the pelvis
    template <class N>
    int KneelCarriers(const Rig<N>& a_rig, int (&a_out)[2])
    {
        a_out[0] = kPelvis, a_out[1] = kSpine0;
        return a_rig.Has(kSpine0) && !a_rig.sub[kPelvis][kSpine0] ? 2 : 1;
    }

    // ------------------------------------------------------------------------------------------------ setup
    // after the bones are resolved (node[] filled, sub[] built): which movements / points this skeleton can do
    template <class N>
    void DecideCapabilities(Rig<N>& a_rig, const Anatomy& a_an)
    {
        for (int d = 0; d < kDofCount; ++d) {
            const auto& def = a_an.dofs[d];
            if (def.height) {   // the kneel: his root, pelvis and spine (the spine under or beside the pelvis), a whole leg under the pelvis
                bool leg = false;
                for (int s = 0; s < 2; ++s)
                    leg |= a_rig.Has(SB(s, sThigh)) && a_rig.Has(SB(s, sCalf)) && a_rig.Has(SB(s, sFoot)) && a_rig.Has(kPelvis) && a_rig.sub[kPelvis][SB(s, sThigh)];
                a_rig.dofOk[d] = a_rig.Has(kRoot) && a_rig.Has(kPelvis) && a_rig.Has(kSpine0) && a_rig.sub[kRoot][kPelvis] && a_rig.sub[kRoot][kSpine0] &&
                                 !a_rig.sub[kSpine0][kPelvis] && leg;
                continue;
            }
            if (def.tilt) {   // TKL: no joint - a touch session turns her whole body with it
                a_rig.dofOk[d] = a_rig.touch && !a_rig.player && a_rig.Has(kPelvis);
                continue;
            }
            bool ok = def.nparts > 0;
            for (int i = 0; ok && i < def.nparts; ++i) {
                const auto& p = def.parts[i];
                ok = a_rig.Has(p.joint) && (p.in != AxisIn::kBone || a_rig.Has(p.frame));
                if (ok && p.limited) ok = a_rig.Has(p.limit.zeroBone) && a_rig.Has(p.limit.pointerBone) && a_rig.Has(p.limit.axisBone);
            }
            if (ok && def.limited) ok = a_rig.Has(def.limit.zeroBone) && a_rig.Has(def.limit.pointerBone) && a_rig.Has(def.limit.axisBone);
            a_rig.dofOk[d] = ok;
        }
        for (int h = 0; h < kHandleCount; ++h) {
            const auto& def = a_an.handles[h];
            bool        ok = a_rig.Has(def.anchor) && (def.toward == kNoBone || a_rig.Has(def.toward));
            // the player's own points - with playerWhole every point anyone of his / her sex has, else his / her
            // arms and hands (a man also his thighs, knees, feet and kneel)
            if (a_rig.player && !a_rig.playerWhole && !def.player && !(def.playerMale && !a_rig.female)) ok = false;   // (a man player's thighs, knees and feet too)
            if (def.femaleOnly && !a_rig.female) ok = false;
            if (def.maleOnly && a_rig.female) ok = false;
            if (def.touchOnly && (!a_rig.touch || a_rig.player)) ok = false;
            bool anyDof = false;
            for (int i = 0; i < def.ndrag; ++i) anyDof |= a_rig.dofOk[def.drag[i]];
            a_rig.handleOk[h] = ok && anyDof;
        }
        // the kneel only where a point shows it (a man's) - nobody else ever gets one, not from a profile either
        for (int d = 0; d < kDofCount; ++d) {
            if (!a_an.dofs[d].height || !a_rig.dofOk[d]) continue;
            bool shown = false;
            for (int h = 0; h < kHandleCount; ++h) {
                if (!a_rig.handleOk[h]) continue;
                const auto& def = a_an.handles[h];
                for (int i = 0; i < def.ndrag; ++i) shown |= def.drag[i] == d;
            }
            a_rig.dofOk[d] = shown;
        }
        // a grip only where its hand's point is (a placed hand is a posed one)
        for (int d = 0; d < kDofCount; ++d) {
            const std::uint8_t o = a_an.dofs[d].ownerHandle;
            if (o != kNoHandle && !a_rig.handleOk[o]) a_rig.dofOk[d] = false;
        }
    }

    // ------------------------------------------------------------------------------------------------ 1. undo
    template <class N>
    void UndoStale(Rig<N>& a_rig, const SkelAccess<N>& a)
    {
        a_rig.staleJoints = 0;
        for (int j = kBoneCount - 1; j >= 0; --j) {   // descendants first (the enum order is parents-first)
            if (a_rig.wrote[j]) {
                a_rig.wrote[j] = false;
                N n = a_rig.node[j];
                // still bit for bit what we wrote: not refreshed by the animation (refreshed: nothing of ours is left)
                if (n && a.localR(n).SameBits(a_rig.written[j])) {
                    if (N p = a.parent(n)) {
                        // turn the subtree from where it is to (parent now) * (the local it had before us); then that exact local
                        const M3 want = Orthonormalize(a.worldR(p)) * a_rig.base[j];
                        const M3 undo = Orthonormalize(want * Orthonormalize(a.worldR(n)).T());
                        a.rotateSubtree(n, a.worldT(n), undo);
                        a.setLocalR(n, a_rig.base[j]);
                        ++a_rig.staleJoints;
                    }
                }
            }
            // the kneel's shift (and our mark), the same way - a carrier's local translation still bit for bit
            // what we left: its subtree goes back to (parent now) * (the translation it had before us), then that exact
            // local. (After every joint below it has had its own turn taken back.)
            for (int c = 0; c < 2; ++c) {
                if (j != (c == 0 ? kPelvis : kSpine0) || !a_rig.wroteT[c]) continue;
                a_rig.wroteT[c] = false;
                N n = a_rig.node[j];
                if (!n || !SameBits(a.localT(n), a_rig.writtenT[c])) continue;   // (the animation drew it again)
                N p = a.parent(n);
                if (!p) continue;
                const V3 want = a.worldT(p) + Orthonormalize(a.worldR(p)) * (a_rig.baseT[c] * a.worldS(p));
                a.translateSubtree(n, want - a.worldT(n));
                a.setLocalT(n, a_rig.baseT[c]);
                ++a_rig.staleJoints;
            }
        }
    }

    // ------------------------------------------------------------------------------------------------ 2. snapshot
    template <class N>
    bool Snapshot(Rig<N>& a_rig, const SkelAccess<N>& a, const Anatomy& a_an)
    {
        a_rig.alive.reset();
        a_rig.brokenKind = 0, a_rig.brokenBone = -1, a_rig.brokenValue = 0.0f;
        auto broken = [&](int a_kind, int a_bone, float a_value) {
            a_rig.brokenKind = a_kind, a_rig.brokenBone = a_bone, a_rig.brokenValue = a_value;
            return false;
        };
        for (int b = 0; b < kBoneCount; ++b) {
            N n = a_rig.node[b];
            if (!n) continue;
            a_rig.pre.R[b] = a.worldR(n);
            a_rig.pre.t[b] = a.worldT(n);
            a_rig.pre.s[b] = a.worldS(n);
            if (!a_rig.pre.R[b].Finite() || !Finite(a_rig.pre.t[b]) || !std::isfinite(a_rig.pre.s[b])) return broken(1, b, 0.0f);
            const V3& t = a_rig.pre.t[b];
            const float extent = std::max({ std::fabs(t.x), std::fabs(t.y), std::fabs(t.z) });
            if (extent > 1e7f) return broken(2, b, extent);   // flung
        }
        const float rootScale = a_rig.Has(kRoot) ? std::fabs(a_rig.pre.s[kRoot]) : 1.0f;
        if (rootScale < 0.2f) return broken(3, kRoot, rootScale);   // a shrunk body double (a severed head's body)
        // a bone far off her body, or one whose rotation isn't a rotation any more - another mod's broken transform
        // (e.g. a ragdoll's hands thrown to 2e7 / 2e12 units; the 1e7 above catches that only at the very end). Nothing
        // is posed on it, none of it drawn. (Rounding is ~1e-6; 0.1 leaves room for a skeleton file's own imperfect matrix.)
        if (a_rig.Has(kRoot)) {
            const float reach = 400.0f * std::max(1.0f, rootScale);
            for (int b = 0; b < kBoneCount; ++b) {
                if (!a_rig.Has(b)) continue;
                const float d = Len(a_rig.pre.t[b] - a_rig.pre.t[kRoot]);
                if (d > reach) return broken(2, b, d);
            }
        }
        for (int b = 0; b < kBoneCount; ++b) {
            if (!a_rig.Has(b)) continue;
            const float e = OrthoError(a_rig.pre.R[b]);
            if (e > 0.1f) return broken(4, b, e);
        }
        for (int b = 0; b < kBoneCount; ++b)
            if (a_rig.Has(b) && a_rig.pre.s[b] >= 0.2f * rootScale) a_rig.alive.set(b);
        // the bones a dismemberment shrank take their movements and points with them
        for (int d = 0; d < kDofCount; ++d) {
            bool live = a_rig.dofOk[d];
            for (int b = 0; live && b < kBoneCount; ++b)
                if (a_rig.Has(b) && !a_rig.alive[b] && DofUsesBone(a_an.dofs[d], b)) live = false;
            a_rig.dofLive[d] = live;
        }
        for (int h = 0; h < kHandleCount; ++h) {
            const auto& def = a_an.handles[h];
            bool        live = a_rig.handleOk[h] && a_rig.alive[def.anchor] && (def.toward == kNoBone || a_rig.alive[def.toward]);
            bool        anyDof = false;
            for (int i = 0; i < def.ndrag; ++i) anyDof |= a_rig.dofLive[def.drag[i]];
            a_rig.handleLive[h] = live && anyDof;
        }
        a_rig.post = a_rig.pre;
        return true;
    }

    // ------------------------------------------------------------------------------------------------ 3. measure
    inline float MeasureAngle(const Snap& a_snap, const Measure& m, float* a_reliable)
    {
        const V3 ptr = Norm(a_snap.R[m.pointerBone] * m.pointer);
        const V3 axis = Norm(a_snap.R[m.axisBone] * m.axis);
        if (m.kind == MeasureKind::kElevation) {
            if (a_reliable) *a_reliable = 1.0f;
            return std::asin(std::clamp(Dot(ptr, axis), -1.0f, 1.0f)) - m.zero.x;
        }
        const V3 zero = a_snap.R[m.zeroBone] * m.zero;
        return SignedAngle(zero, ptr, axis, a_reliable);
    }

    // allowed offset range from a measured total angle: never past the limits, never "correcting" the animation
    inline void OffsetRange(float a_measured, float a_reliable, float a_lo, float a_hi, float a_capLo, float a_capHi, float& a_outLo, float& a_outHi)
    {
        const float w = Smoothstep(0.30f, 0.55f, a_reliable);
        const float measLo = std::min(0.0f, a_lo - a_measured), measHi = std::max(0.0f, a_hi - a_measured);
        a_outLo = a_capLo + w * (std::max(a_capLo, measLo) - a_capLo);
        a_outHi = a_capHi + w * (std::min(a_capHi, measHi) - a_capHi);
    }

    // the bone's direction in the ball joint's frame as (flex, abd)
    inline void BallAngles(const BallJoint& b, const Snap& a_snap, float& a_flex, float& a_abd, float& a_cosAbd)
    {
        const V3 d = Norm(a_snap.R[b.frame].TMul(a_snap.R[b.joint] * V3{ 0.0f, 0.0f, 1.0f }), b.zero);   // XPMSE limbs run along local +z
        const float s = std::clamp(Dot(d, b.e1), -1.0f, 1.0f);
        a_abd = std::asin(s);
        a_cosAbd = std::sqrt(std::max(0.0f, 1.0f - s * s));
        a_flex = std::atan2(Dot(d, b.e2), Dot(d, b.zero));
    }

    template <class N>
    void MeasureAll(Rig<N>& a_rig, const Anatomy& a_an)
    {
        for (int k = 0; k < kBallCount; ++k) {
            const auto& b = a_an.balls[k];
            auto&       st = a_rig.balls[k];
            if (!a_rig.alive[b.joint] || !a_rig.alive[b.frame]) {
                st = {};
                continue;
            }
            float flex = 0.0f, abd = 0.0f, c = 1.0f;
            BallAngles(b, a_rig.pre, flex, abd, c);
            st.abd = abd;
            // near the pole (bone pointing straight out sideways) flex means nothing: keep the last good one
            if (c >= 0.25f || !st.haveFlex) st.flex = flex, st.haveFlex = c >= 0.25f;
            st.valid = true;
        }
        const Freedom fr = a_rig.freedom;
        const bool    noLimits = fr == Freedom::kFree;
        // each finger joint's total bend (the hand's shape lays it from there)
        for (int s = 0; s < 2; ++s) {
            const auto& curl = a_an.dofs[SD(s, dFingerCurl)];
            for (int i = 0; i < curl.nparts && i < 15; ++i)
                a_rig.fingerMeas[std::size_t(s)][std::size_t(i)] =
                    a_rig.dofLive[SD(s, dFingerCurl)] && curl.parts[i].limited ? MeasureAngle(a_rig.pre, curl.parts[i].limit, nullptr) : 0.0f;
        }
        for (int d = 0; d < kDofCount; ++d) {
            if (!a_rig.dofLive[d] || a_an.dofs[d].height) continue;   // (the kneel's range is KneelFrame's)
            const auto& def = a_an.dofs[d];
            float       capLo = 0.0f, capHi = 0.0f;
            FreedomCaps(fr, def.capLo, def.capHi, capLo, capHi);
            if (def.ball >= 0 && a_rig.balls[def.ball].valid) {
                const auto& st = a_rig.balls[def.ball];
                a_rig.measured[d] = def.ballAbd ? st.abd : st.flex;
                a_rig.reliable[d] = 1.0f;
                float lo = def.coordLo, hi = def.coordHi;
                FreedomRange(fr, lo, hi);
                if (noLimits) a_rig.lo[d] = capLo, a_rig.hi[d] = capHi;
                else OffsetRange(a_rig.measured[d], 1.0f, lo, hi, capLo, capHi, a_rig.lo[d], a_rig.hi[d]);
            } else if (def.limited) {
                float rel = 0.0f;
                a_rig.measured[d] = MeasureAngle(a_rig.pre, def.limit, &rel);
                a_rig.reliable[d] = rel;
                float lo = def.limit.lo, hi = def.limit.hi;
                FreedomRange(fr, lo, hi);
                if (noLimits) a_rig.lo[d] = capLo, a_rig.hi[d] = capHi;
                else OffsetRange(a_rig.measured[d], rel, lo, hi, capLo, capHi, a_rig.lo[d], a_rig.hi[d]);
            } else {
                a_rig.measured[d] = 0.0f, a_rig.reliable[d] = 0.0f;
                a_rig.lo[d] = capLo, a_rig.hi[d] = capHi;
            }
            for (int i = 0; i < def.nparts; ++i) {
                const auto& p = def.parts[i];
                if (!p.limited) continue;
                // a grip's part is its finger's curl part (the very measure): the curl's range, already taken
                if (def.limitDof != kNoDof && def.limitPart[i] >= 0 && def.limitDof < d && a_rig.dofLive[def.limitDof]) {
                    a_rig.partLo[d][i] = a_rig.partLo[def.limitDof][def.limitPart[i]];
                    a_rig.partHi[d][i] = a_rig.partHi[def.limitDof][def.limitPart[i]];
                    continue;
                }
                if (noLimits) {   // (a finger joint on its own: no limit either)
                    a_rig.partLo[d][i] = -kPi, a_rig.partHi[d][i] = kPi;
                    continue;
                }
                float       rel = 0.0f;
                const float m = MeasureAngle(a_rig.pre, p.limit, &rel);
                float       lo = p.limit.lo, hi = p.limit.hi;
                FreedomRange(fr, lo, hi);
                OffsetRange(m, rel, lo, hi, -kPi, kPi, a_rig.partLo[d][i], a_rig.partHi[d][i]);
            }
        }
    }

    // ------------------------------------------------------------------------------------------------ 4. smooth
    // critically damped step toward 0 (x relative to the target), exact for any dt
    inline void CriticalStep(float& x, float& v, float w, float dt)
    {
        const float e = std::exp(-w * dt);
        const float c = v + w * x;
        const float nx = (x + c * dt) * e;
        const float nv = (v - w * c * dt) * e;
        x = nx, v = nv;
    }

    inline void SmoothDof(DofState& s, float a_lo, float a_hi, float dt, const Tuning& tu)
    {
        if (!(dt > 0.0f)) dt = 1e-4f;
        dt = std::min(dt, 0.25f);   // a long hitch eases, it doesn't jump
        if (s.held) {
            const float prev = s.smooth;
            s.smooth += (s.target - s.smooth) * (1.0f - std::exp(-dt / std::max(1e-3f, tu.dragFollow)));
            s.vel = std::clamp((s.smooth - prev) / dt, -tu.maxReleaseVel, tu.maxReleaseVel);
        } else {
            if (!s.locked) s.target = 0.0f;
            float x = s.smooth - s.target;
            float v = s.vel;
            CriticalStep(x, v, s.locked ? 1.0f / std::max(1e-3f, tu.holdFollow) : tu.returnSpeed, dt);
            s.smooth = s.target + x;
            s.vel = v;
            if (std::fabs(x) < 1e-5f && std::fabs(v) < 1e-4f) s.smooth = s.target, s.vel = 0.0f;
        }
        if (s.smooth < a_lo) s.smooth = a_lo, s.vel = std::max(0.0f, s.vel);
        if (s.smooth > a_hi) s.smooth = a_hi, s.vel = std::min(0.0f, s.vel);
        if (!std::isfinite(s.smooth) || !std::isfinite(s.vel) || !std::isfinite(s.target)) s = DofState{};
    }

    template <class N>
    void SmoothAll(Rig<N>& a_rig, float dt, const Tuning& tu)
    {
        for (int d = 0; d < kDofCount; ++d) {
            if (d == kHipHeight || d == kHipForward) continue;   // the kneel eases in PreFrame (KneelFrame), before the pose is measured
            if (!a_rig.dofOk[d]) {
                a_rig.dof[d] = DofState{};
                continue;
            }
            if (!a_rig.dofLive[d]) {   // its limb is cut off this frame: let go, keep nothing
                a_rig.dof[d].held = false, a_rig.dof[d].locked = false;
                a_rig.dof[d].target = a_rig.dof[d].smooth = a_rig.dof[d].vel = 0.0f;
                continue;
            }
            SmoothDof(a_rig.dof[d], a_rig.lo[d], a_rig.hi[d], dt, tu);
        }
    }

    // ------------------------------------------------------------------------------------------------ 2b. the kneel
    // A standing man's hips straight up / down along the world's up and forward / back along his level forward, his
    // legs laid again (Kneel.h); on his knees, lying or sitting its range is closed (his hips stay the animation's). It
    // goes on before everything else of ours - the other movements (his thighs, knees, feet included) are measured and
    // applied on top of it, so their limits see the knee the kneel bent and a posed foot moves from where the kneel
    // left it.
    inline constexpr V3 kWorldUp{ 0.0f, 0.0f, 1.0f };

    // the knee's hinge (+ = bends), local to the thigh - Anatomy.h's "knee" movement turns about it in the thigh's
    // frame; a zero vector if that isn't so (the leg then takes no part: an unoriented hinge could bend it backward)
    inline V3 KneeAxisOf(const Anatomy& a_an, int a_side)
    {
        const auto& knee = a_an.dofs[SD(a_side, dKneeFlex)];
        return knee.nparts > 0 && knee.parts[0].in == AxisIn::kBone && knee.parts[0].frame == SB(a_side, sThigh) ? knee.parts[0].axis : V3{};
    }

    template <class N>
    KneelLeg LegFrom(const Rig<N>& a_rig, const Anatomy& a_an, const Snap& a_s, int a_side)
    {
        const int th = SB(a_side, sThigh), ca = SB(a_side, sCalf), fo = SB(a_side, sFoot);
        KneelLeg  l;
        l.hip = a_s.t[th], l.knee = a_s.t[ca], l.ankle = a_s.t[fo];
        l.thigh = a_s.R[th], l.calf = a_s.R[ca], l.foot = a_s.R[fo];
        l.kneeAxis = KneeAxisOf(a_an, a_side);
        l.l1 = Len(l.knee - l.hip), l.l2 = Len(l.ankle - l.knee);
        (void)a_rig;
        return l;
    }

    // his level forward this frame (the kneel's forward / back): the body's forward through his COM as the animation
    // has it, laid level (a body bent over still faces where it did) - else through his root, else the world's +y
    template <class N>
    V3 LevelForward(const Rig<N>& a_rig, const Anatomy& a_an)
    {
        auto level = [](const V3& v) { return V3{ v.x, v.y, 0.0f }; };
        if (a_rig.Has(kCOM)) {
            const V3 f = level(a_rig.raw.R[kCOM] * a_an.comForward);
            if (Len(f) > 0.3f) return Norm(f);
        }
        if (a_rig.Has(kRoot)) {
            const V3 f = level(a_rig.raw.R[kRoot] * a_an.rootForward);
            if (Len(f) > 0.3f) return Norm(f);
        }
        return { 0.0f, 1.0f, 0.0f };
    }

    // the kneel's shift (world, game units: up / down along the world's up, forward / back along his level forward)
    // laid onto a snapshot: the carriers' subtrees shifted, then each taking-part leg's thigh / calf / foot turned
    // toward this frame's contacts (ancestors first, each subtree rigidly). a_ops: the turns, for ApplyOps (null: the
    // snapshot only - the drag mapping's what-if)
    template <class N>
    void ApplyKneel(const Rig<N>& a_rig, const Anatomy& a_an, const V3& a_shift, Snap& a_s, std::array<Op, 6>* a_ops, int* a_nops,
        float a_rise = std::numeric_limits<float>::quiet_NaN())   // (SolveKneel's a_rise - the kneel's own up, without the arc)
    {
        if (a_nops) *a_nops = 0;
        const V3 shift = a_shift;
        KneelLeg legs[2];
        for (int s = 0; s < 2; ++s)
            if (a_rig.legKneels[s]) legs[s] = LegFrom(a_rig, a_an, a_s, s);   // (before the shift)
        int       car[2];
        const int ncar = KneelCarriers(a_rig, car);
        for (int b = 0; b < kBoneCount; ++b) {
            if (!a_rig.Has(b)) continue;
            bool moved = false;
            for (int c = 0; c < ncar; ++c) moved |= a_rig.sub[car[c]][b];
            if (moved) a_s.t[b] += shift;
        }
        for (int s = 0; s < 2; ++s) {
            if (!a_rig.legKneels[s]) continue;
            const LegPose pose = SolveLeg(legs[s], a_rig.contacts[s], a_rig.holds[s], shift, kWorldUp, a_rise);
            const int     joints[3] = { SB(s, sThigh), SB(s, sCalf), SB(s, sFoot) };
            const M3      want[3] = { pose.thigh, pose.calf, pose.foot };
            for (int k = 0; k < 3; ++k) {
                const int j = joints[k];
                const M3  q = Orthonormalize(want[k] * a_s.R[j].T());   // from where it is now (its parent turned already)
                if (q.IsIdentity(1e-7f) || !q.Finite()) continue;
                const V3 piv = a_s.t[j];
                for (int b = 0; b < kBoneCount; ++b)
                    if (a_rig.sub[j][b] && a_rig.Has(b)) {
                        a_s.R[b] = q * a_s.R[b];
                        a_s.t[b] = piv + q * (a_s.t[b] - piv);
                    }
                if (a_ops && a_nops && *a_nops < 6) (*a_ops)[(*a_nops)++] = { j, q };
            }
        }
    }

    // the kneel's gate (0..1) after a drawn frame where he stands this much (a_standing) - it is a standing man's,
    // steadily: the least of the last 2 s, so a man thrusting between a knee and his foot, an animation that dips into a
    // kneel, never gets it, and one stood up after kneeling gets it once he has stood the whole 2 s. It follows that over
    // half a second each way (his hips don't jump when the animation drops him to his knees in a few frames, nor when he
    // has stood long enough)
    inline float StandingGate(StanceWindow& a_w, float a_standing, float dt)
    {
        dt = std::isfinite(dt) ? std::clamp(dt, 0.0f, 0.5f) : 0.0f;
        const float w = std::isfinite(a_standing) ? std::clamp(a_standing, 0.0f, 1.0f) : 0.0f;
        a_w.age += dt;
        while (a_w.age >= StanceWindow::kBucket) {   // (a long frame fills every bucket it spans with this one)
            a_w.age -= StanceWindow::kBucket;
            a_w.head = (a_w.head + 1) % StanceWindow::kBuckets;
            a_w.low[a_w.head] = w;
        }
        a_w.low[a_w.head] = std::min(a_w.low[a_w.head], w);
        float least = 1.0f;
        for (float x : a_w.low) least = std::min(least, x);
        a_w.gate = least >= a_w.gate ? std::min(least, a_w.gate + dt / StanceWindow::kOpen) : std::max(least, a_w.gate - dt / StanceWindow::kClose);
        return a_w.gate;
    }

    // PreFrame's part, on a frame the animation drew him: where his legs hold him and how (as the animation shows
    // them), the kneel's range this frame, its easing (the input of the frame before moved its target), and pre = the
    // animation's pose with it
    template <class N>
    void KneelFrame(Rig<N>& a_rig, const Anatomy& a_an, float dt, const Tuning& tu)
    {
        a_rig.kneelActive = false, a_rig.kneelShift = {}, a_rig.nKneelOps = 0, a_rig.standing = 0.0f, a_rig.kneeling = 0.0f, a_rig.kneelArc = 0.0f;
        for (int d : { int(kHipHeight), int(kHipForward) }) a_rig.measured[d] = 0.0f, a_rig.reliable[d] = 0.0f, a_rig.lo[d] = 0.0f, a_rig.hi[d] = 0.0f;
        a_rig.holds = {}, a_rig.legKneels = {};
        auto letGo = [&](int d) {   // (no kneel here: let go, keep nothing)
            auto& st = a_rig.dof[d];
            if (!a_rig.dofOk[d]) st = DofState{};
            st.held = false, st.locked = false;
            st.target = st.smooth = st.vel = 0.0f;
        };
        const bool fwdOk = a_rig.dofOk[kHipForward] && a_rig.dofLive[kHipForward];
        if (!fwdOk) letGo(kHipForward);
        if (!a_rig.dofOk[kHipHeight] || !a_rig.dofLive[kHipHeight]) {
            letGo(kHipHeight), letGo(kHipForward);
            a_rig.kneelHeight = 0.0f;
            return;
        }
        const int d = kHipHeight;
        auto&     st = a_rig.dof[d];
        auto&     sf = a_rig.dof[kHipForward];
        a_rig.kneelForward = LevelForward(a_rig, a_an);
        const V3 fwd = a_rig.kneelForward;
        const float       scale = a_rig.Has(kRoot) ? std::max(0.2f, std::fabs(a_rig.raw.s[kRoot])) : 1.0f;
        const KneelLimits lim = KneelLimitsFor(int(a_rig.freedom));
        const float       capLo = lim.capLo * scale, capHi = lim.capHi * scale;
        KneelLeg legs[2];
        for (int s = 0; s < 2; ++s) {
            const int th = SB(s, sThigh), ca = SB(s, sCalf), fo = SB(s, sFoot);
            // (a cut leg - or one without an oriented knee hinge - moves with him)
            a_rig.legKneels[s] = a_rig.alive[th] && a_rig.alive[ca] && a_rig.alive[fo] && a_rig.sub[kPelvis][th] && Len(KneeAxisOf(a_an, s)) > 0.5f;
            if (!a_rig.legKneels[s]) continue;
            legs[s] = LegFrom(a_rig, a_an, a_rig.raw, s);
            a_rig.contacts[s] = ContactOf(legs[s]);
            a_rig.holds[s] = HoldOf(legs[s], kWorldUp);
        }
        // a standing man's: it goes on as steadily as he has stood on his feet - not on his knees, lying, sitting (his
        // height stays the animation's). The range now (what the mouse can reach) narrows with the gate; a held / locked
        // value eases toward the gate x the asked value (inside the legs' own range), so the gate shutting / reopening
        // brings his hips back into the animation / back over half a second whatever the legs' range, and the asked
        // value waits; a let-go one eases back as every point does. Never past the legs' own range
        a_rig.standing = StandingWeight(a_rig.holds[0], a_rig.holds[1]);
        const float gate = StandingGate(a_rig.stance, a_rig.standing, dt);
        // on his knees (as steadily, its own 2 s) forward / back is his too - only that: up / down keeps the
        // standing gate. A standing man's kneeling gate stays shut, so there only the standing gate counts
        a_rig.kneeling = KneelingWeight(a_rig.holds[0], a_rig.holds[1]);
        const float kneelGate = StandingGate(a_rig.kneelStance, a_rig.kneeling, dt);
        const float fwdGate = std::max(gate, kneelGate);
        auto        ease = [&](DofState& a_st, int a_d, float a_lo, float a_hi, float a_gate) {
            const float legsLo = std::min(a_lo, 0.0f), legsHi = std::max(a_hi, 0.0f);   // never past where the animation is
            a_rig.lo[a_d] = legsLo * a_gate, a_rig.hi[a_d] = legsHi * a_gate;
            if (a_st.held || a_st.locked) {
                const float asked = a_st.target;
                a_st.target = a_gate * std::clamp(asked, legsLo, legsHi);
                SmoothDof(a_st, legsLo, legsHi, dt, tu);
                if (a_st.held || a_st.locked) a_st.target = asked;
            } else {
                SmoothDof(a_st, legsLo, legsHi, dt, tu);
            }
            return std::fabs(a_st.smooth) < 1e-4f ? 0.0f : a_st.smooth;
        };
        // forward / back first: only its caps bound it (LegRangeAlong - the legs' bounds are up / down's); then up /
        // down, its range with forward / back on - and where forward / back took a standing leg past its straight bound,
        // his hips come down just as far as it needs (the asked height waits: back to it as forward / back goes)
        float vf = 0.0f;
        if (fwdOk) {
            const float cap = lim.fwdCap * scale;
            float       flo = -cap, fhi = cap;
            for (int s = 0; s < 2; ++s) {
                if (!a_rig.legKneels[s]) continue;
                float l = -cap, h = cap;
                LegRangeAlong(legs[s], a_rig.contacts[s], a_rig.holds[s], fwd, kWorldUp * a_rig.kneelHeight, lim, -cap, cap, l, h);
                flo = std::max(flo, l), fhi = std::min(fhi, h);
                // (a kneeling leg adds no bound - KneelArc keeps his hips from sinking past the thigh's lean; a
                // bound here would close on the held value as the animation leans him and snap him back)
            }
            vf = ease(sf, kHipForward, flo, fhi, fwdGate);
        }
        // on his knees his hips swing about the knees on the floor - the deepest any kneeling leg needs, so no knee
        // ever lifts off (the other one presses in a little, as going down does)
        // (each leg weighted by how much it kneels - a leg that doesn't counts as 0, so the choice never jumps)
        float arc = 0.0f;
        if (vf != 0.0f) {
            bool any = false;
            for (int s = 0; s < 2; ++s) {
                if (!a_rig.legKneels[s]) continue;
                const float k = Smoothstep(0.2f, 0.5f, KneelUpright(a_rig.holds[s]));
                const float t = k > 0.0f ? KneelArc(legs[s], a_rig.contacts[s], fwd * vf, kWorldUp, lim) * k : 0.0f;
                arc = any ? std::min(arc, t) : t, any = true;
            }
            if (!std::isfinite(arc) || std::fabs(arc) < 1e-4f) arc = 0.0f;
        }
        a_rig.kneelArc = arc;
        const V3 base = arc != 0.0f ? fwd * vf + kWorldUp * arc : fwd * vf;
        float    lo = capLo, hi = capHi, forced = capHi;   // (forced: no cap unless a leg needs the hips down - never below 0 otherwise)
        for (int s = 0; s < 2; ++s) {
            if (!a_rig.legKneels[s]) continue;
            float l = capLo, h = capHi;
            LegRange(legs[s], a_rig.contacts[s], a_rig.holds[s], kWorldUp, lim, capLo, capHi, l, h, base, &forced);
            lo = std::max(lo, l), hi = std::min(hi, h);
        }
        float v = std::min(ease(st, d, lo, hi, gate), forced);
        if (std::fabs(v) < 1e-4f) v = 0.0f;
        a_rig.kneelHeight = v;
        if (v == 0.0f && vf == 0.0f) return;
        const V3 shift = arc != 0.0f ? kWorldUp * (v + arc) + fwd * vf : kWorldUp * v + fwd * vf;
        if (arc != 0.0f) ApplyKneel(a_rig, a_an, shift, a_rig.pre, &a_rig.kneelOps, &a_rig.nKneelOps, v);   // (the arc never slides a knee)
        else ApplyKneel(a_rig, a_an, shift, a_rig.pre, &a_rig.kneelOps, &a_rig.nKneelOps);
        a_rig.kneelActive = true;
        a_rig.kneelShift = shift;
    }

    // ------------------------------------------------------------------------------------------------ 5. apply
    // (Values: see the top)
    template <class N>
    Values CurrentValues(const Rig<N>& a_rig)
    {
        Values out;
        for (int d = 0; d < kDofCount; ++d) out.v[d] = a_rig.dofLive[d] ? a_rig.dof[d].smooth : 0.0f;
        return out;
    }

    // the values she is drawn with - the user's (CurrentValues), and for each hand resting on someone's skin its
    // arm, grips and spread blended in by its weight (v = user + w * (contact - user)), never past this frame's ranges.
    // A hand with no weight (0, or not a number) leaves every value the user's, bit for bit
    template <class N>
    Values DrawnValues(const Rig<N>& a_rig)
    {
        Values out = CurrentValues(a_rig);
        for (int s = 0; s < 2; ++s) {
            const HandBlend& h = a_rig.hand[std::size_t(s)];
            if (!(h.weight > 0.0f)) continue;
            const float w = std::min(h.weight, 1.0f);
            auto        blend = [&](int d, float a_contact) {
                if (!a_rig.dofLive[d] || !std::isfinite(a_contact)) return;
                const float u = out.v[d];
                const float v = w >= 1.0f ? a_contact : u + w * (a_contact - u);   // (fully placed: the contact's very values)
                out.v[d] = std::isfinite(v) ? std::min(std::max(v, a_rig.lo[d]), a_rig.hi[d]) : u;
            };
            for (int k = 0; k < 7; ++k) blend(ArmDof(s, k), h.arm[std::size_t(k)]);
            for (int f = 0; f < 5; ++f) blend(GD(s, f), h.grip[std::size_t(f)]);
            blend(SD(s, dFingerSpread), h.spread);
            blend(TD(s), h.thumb);   // (not a number: the user's)
            blend(HS(s), h.shape);   // (and the hand's shape)
        }
        return out;
    }

    // the angle one part turns its joint by (finger joints clamp on their own)
    template <class N>
    float PartAngle(const Rig<N>& a_rig, const Anatomy& a_an, const Values& a_val, int d, int i)
    {
        const auto& def = a_an.dofs[d];
        const auto& p = def.parts[i];
        float       a = p.share * a_val.v[d];
        if (p.limited) {
            if (def.shape && def.limitDof != kNoDof && def.limitPart[i] >= 0) {
                // the hand's shape: its share of the way from where the joint is (the animation's, the curl's on it) to the
                // relaxed shape - the curl's part as the grip's, inside the joint's limits
                const int   c = def.limitDof, ci = def.limitPart[i], s = (c - kSideDofBase) / kDofsPerSide;
                const float curl = a_rig.dofLive[c] ? PartAngle(a_rig, a_an, a_val, c, ci) : 0.0f;
                int         f = 0, j = 0;
                CurlPartFinger(ci, f, j);
                const float k = std::clamp(a_val.v[d], 0.0f, 1.0f);
                const float now = a_rig.fingerMeas[std::size_t(s)][std::size_t(ci)] + curl;
                // (the thumb: as it is - its opposition is its spread's, its grip the grasp's; laid any other way its tip turns into
                // what the palm rests on. But a thumb joint bent back is raised to the least a relaxed thumb has -
                // kThumbFloor: its first joint -40 deg, the others -10 - and never moved where it is inside that)
                if (f == 0) {
                    const float fl = Deg(kThumbFloor[j]);
                    a = now < fl ? k * (fl - now) : 0.0f;
                } else a = k * (Deg(kRelaxed[f][j]) - now);
                a = std::clamp(a, a_rig.partLo[d][i] - curl, a_rig.partHi[d][i] - curl);
            } else if (def.limitDof != kNoDof && def.limitPart[i] >= 0) {
                // a grip: it turns the joint on top of the curl's part, about the same axis - the two together stay
                // inside the joint's limits (this part's range is that very joint's), whatever the mode (Free: within
                // half a turn either way). The range always holds 0, so a grip never moves a finger the other way
                const int   c = def.limitDof, ci = def.limitPart[i];
                const float curl = a_rig.dofLive[c] ? PartAngle(a_rig, a_an, a_val, c, ci) : 0.0f;
                // ... on top of the hand's shape too (its own part on the joint: the same index), and - laid to the relaxed
                // shape - opened no further than the joint's straightest (kStraightest: no finger bent back)
                const int   s = (c - kSideDofBase) / kDofsPerSide, hsd = HS(s);
                const float sk = c == SD(s, dFingerCurl) && a_rig.dofLive[hsd] ? std::clamp(a_val.v[hsd], 0.0f, 1.0f) : 0.0f;
                float       shape = 0.0f, lo = a_rig.partLo[d][i] - curl;
                if (sk > 0.0f) {
                    shape = PartAngle(a_rig, a_an, a_val, hsd, ci);
                    int f = 0, j = 0;
                    CurlPartFinger(ci, f, j);
                    lo -= shape;
                    const float floor = Deg(kStraightest[f][j]) - (a_rig.fingerMeas[std::size_t(s)][std::size_t(ci)] + curl + shape);
                    if (floor > lo) lo += sk * (floor - lo);
                }
                a = std::clamp(a, (std::min)(lo, 0.0f), (std::max)(a_rig.partHi[d][i] - curl - shape, 0.0f));
            } else {
                a = std::clamp(a, a_rig.partLo[d][i], a_rig.partHi[d][i]);
            }
        }
        return a;
    }

    // the world rotation joint j gets (from the snapshot as it is now, ancestors already turned); identity if none
    template <class N>
    M3 JointRotation(const Rig<N>& a_rig, const Anatomy& a_an, const Snap& a_snap, const Values& a_val, int j, bool& a_any)
    {
        a_any = false;
        M3 stages[4];
        for (int d = 0; d < kDofCount; ++d) {
            if (!a_rig.dofLive[d] || a_val.v[d] == 0.0f || a_an.dofs[d].ball >= 0) continue;
            const auto& def = a_an.dofs[d];
            for (int i = 0; i < def.nparts; ++i) {
                const auto& p = def.parts[i];
                if (p.joint != j) continue;
                const float ang = PartAngle(a_rig, a_an, a_val, d, i);
                if (ang == 0.0f) continue;
                const V3 axis = p.in == AxisIn::kBone ? a_snap.R[p.frame] * p.axis : a_snap.R[j] * p.axis;
                stages[p.stage] = AxisAngle(axis, ang) * stages[p.stage];   // later parts of a stage apply after earlier ones
                a_any = true;
            }
        }
        M3 q = stages[3] * stages[2] * stages[1] * stages[0];
        // a ball joint's two angles (after its own twist, stage 0)
        const int k = a_an.ballOf[j];
        if (k >= 0 && a_rig.balls[k].valid) {
            const auto& b = a_an.balls[k];
            const float df = a_rig.dofLive[b.flexDof] ? a_val.v[b.flexDof] : 0.0f;
            const float da = a_rig.dofLive[b.abdDof] ? a_val.v[b.abdDof] : 0.0f;
            if (df != 0.0f || da != 0.0f) {
                const M3    F = a_snap.R[b.frame];
                const float f0 = a_rig.balls[k].flex;
                const M3    local = AxisAngle(b.aFlex, f0 + df) * AxisAngle(b.aAbd, da) * AxisAngle(b.aFlex, -f0);
                q = F * local * F.T() * q;
                a_any = true;
            }
        }
        return q;
    }

    // our offsets on a snapshot (ancestors first); the list of joint rotations it took
    template <class N>
    int ComputeOps(const Rig<N>& a_rig, const Anatomy& a_an, const Values& a_val, Snap& a_snap, std::array<Op, kBoneCount>* a_ops)
    {
        int nops = 0;
        for (int j = 0; j < kBoneCount; ++j) {   // the enum order is parents-first
            if (!a_rig.Has(j) || !a_rig.alive[j]) continue;
            bool     any = false;
            const M3 q = Orthonormalize(JointRotation(a_rig, a_an, a_snap, a_val, j, any));
            if (!any || q.IsIdentity(1e-7f) || !q.Finite()) continue;
            const V3 piv = a_snap.t[j];
            for (int b = 0; b < kBoneCount; ++b)
                if (a_rig.sub[j][b] && a_rig.Has(b)) {
                    a_snap.R[b] = q * a_snap.R[b];
                    a_snap.t[b] = piv + q * (a_snap.t[b] - piv);
                }
            if (a_ops) (*a_ops)[nops] = { j, q };
            ++nops;
        }
        return nops;
    }

    // with the values to draw (PostFrameB: DrawnValues); the short form draws the user's own
    template <class N>
    void ApplyOps(Rig<N>& a_rig, const SkelAccess<N>& a, const Anatomy& a_an, const Values& a_val)
    {
        a_rig.opsApplied = 0;
        auto turn = [&](int j, const M3& q) {
            N n = a_rig.node[j];
            N p = n ? a.parent(n) : N{};
            if (!p) return;
            if (!a_rig.wrote[j]) a_rig.base[j] = a.localR(n);   // the animation's (or the stale-restored) local, before us
            a.rotateSubtree(n, a.worldT(n), q);
            a.setLocalR(n, Orthonormalize(Orthonormalize(a.worldR(p)).T() * a.worldR(n)));
            a_rig.written[j] = a.localR(n);   // exactly what the node now holds
            a_rig.wrote[j] = true;
            ++a_rig.opsApplied;
        };
        // the kneel first (as PreFrame laid it into pre): the carriers' shift, then his legs' turns
        if (a_rig.kneelActive) {
            int       car[2];
            const int ncar = KneelCarriers(a_rig, car);
            for (int c = 0; c < ncar; ++c) {
                N           n = a_rig.node[car[c]];
                N           p = n ? a.parent(n) : N{};
                const float sp = p ? a.worldS(p) : 0.0f;
                if (!p || !(std::fabs(sp) > 1e-6f)) continue;
                const V3 cur = a.localT(n);
                a_rig.baseT[c] = cur;   // the animation's
                a.translateSubtree(n, a_rig.kneelShift);
                // the same shift in the local translation, so whatever recomputes the skeleton later keeps him there
                a.setLocalT(n, cur + Orthonormalize(a.worldR(p)).TMul(a_rig.kneelShift) * (1.0f / sp));
                a_rig.writtenT[c] = a.localT(n);   // exactly what the node now holds
                a_rig.wroteT[c] = true;
                ++a_rig.opsApplied;
            }
            for (int k = 0; k < a_rig.nKneelOps; ++k) turn(a_rig.kneelOps[k].j, a_rig.kneelOps[k].q);
        }
        std::array<Op, kBoneCount> ops{};
        const Op*                  list = ops.data();
        int                        nops = 0;
        // the very values PostFrameA posed with - its turns as they are (and post is its pose already); else the pose
        // anew with these
        if (a_rig.haveA && std::memcmp(a_rig.valsA.v.data(), a_val.v.data(), sizeof(a_val.v)) == 0) {
            list = a_rig.opsA.data(), nops = a_rig.nOpsA;
        } else {
            a_rig.post = a_rig.pre;
            nops = ComputeOps(a_rig, a_an, a_val, a_rig.post, &ops);
        }
        a_rig.haveA = false;
        for (int k = 0; k < nops; ++k) turn(list[k].j, list[k].q);
        // our mark: whenever anything of ours is on him, his pelvis' local translation is left a hair (1e-4 unit,
        // in its parent's up) off what it holds - nothing anyone sees. The animation writes every bone's translation
        // each frame it draws him, so the next drawn frame wipes the mark; on a frame it doesn't (off screen, paused,
        // a far actor's skipped step) the mark is still there bit for bit, and PreFrame leaves him exactly as he is -
        // whatever else lays his bones in between (another plugin, say), nothing of ours is ever laid twice
        if (a_rig.opsApplied > 0) {
            N n = a_rig.node[kPelvis];
            if (n && a.parent(n)) {
                const V3 cur = a.localT(n);
                if (!a_rig.wroteT[0]) a_rig.baseT[0] = cur;   // (the kneel wrote it already: its base is the animation's)
                V3 m = cur;
                m.z += 1e-4f;
                if (m.z == cur.z) m.z = std::nextafter(cur.z, cur.z + 1.0f);   // (a translation too large for 1e-4 to show)
                a.setLocalT(n, m);
                a_rig.writtenT[0] = a.localT(n);
                a_rig.wroteT[0] = true;
            }
        }
    }
    template <class N>
    void ApplyOps(Rig<N>& a_rig, const SkelAccess<N>& a, const Anatomy& a_an)
    {
        ApplyOps(a_rig, a, a_an, CurrentValues(a_rig));
    }

    // ------------------------------------------------------------------------------------------------ the arm alone
    // For the hand contact's solver: one side's arm turned by a set of values exactly as ComputeOps turns it, without the
    // rest of the body - a few joints instead of every movement on every joint. Joint and bone sets are bits of SideBone
    // (bit k = the side's bone SB(side, k)).
    inline constexpr std::uint32_t kArmJointBits =
        (1u << sUpperArm) | (1u << sForearm) | (1u << sHand) | (1u << sForearmTwist1) | (1u << sForearmTwist2);   // the 7 arm movements' joints
    constexpr std::uint32_t        FingerJointBits(int a_finger) { return 7u << (sFinger + 3 * a_finger); }   // one finger's 3 joints (0 thumb .. 4 little)
    inline constexpr std::uint32_t kFingerJointBits = 0x7FFFu << sFinger;                                     // all 15
    inline constexpr std::uint32_t kArmChainBits = kArmJointBits | kFingerJointBits;                          // the arm and its hand

    // JointRotation over the joint's own parts (Anatomy::jointParts holds JointRotation's parts in its order: the very same
    // rotation, bit for bit, without looking through every movement for them); a_rot(b): bone b's world rotation as the
    // turns so far have left it
    template <class N, class Rot>
    M3 JointRotationOf(const Rig<N>& a_rig, const Anatomy& a_an, const Values& a_val, int j, Rot&& a_rot, bool& a_any)
    {
        a_any = false;
        M3          stages[4];
        const auto& jp = a_an.jointParts[j];
        for (int n = 0; n < jp.n; ++n) {
            const int d = jp.dof[n], i = jp.part[n];
            if (!a_rig.dofLive[d] || a_val.v[d] == 0.0f || a_an.dofs[d].ball >= 0) continue;
            const auto& p = a_an.dofs[d].parts[i];
            const float ang = PartAngle(a_rig, a_an, a_val, d, i);
            if (ang == 0.0f) continue;
            const V3 axis = p.in == AxisIn::kBone ? a_rot(p.frame) * p.axis : a_rot(j) * p.axis;
            stages[p.stage] = AxisAngle(axis, ang) * stages[p.stage];   // later parts of a stage apply after earlier ones
            a_any = true;
        }
        M3        q = stages[3] * stages[2] * stages[1] * stages[0];
        const int k = a_an.ballOf[j];
        if (k >= 0 && a_rig.balls[k].valid) {
            const auto& b = a_an.balls[k];
            const float df = a_rig.dofLive[b.flexDof] ? a_val.v[b.flexDof] : 0.0f;
            const float da = a_rig.dofLive[b.abdDof] ? a_val.v[b.abdDof] : 0.0f;
            if (df != 0.0f || da != 0.0f) {
                const M3    F = a_rot(b.frame);
                const float f0 = a_rig.balls[k].flex;
                const M3    local = AxisAngle(b.aFlex, f0 + df) * AxisAngle(b.aAbd, da) * AxisAngle(b.aFlex, -f0);
                q = F * local * F.T() * q;
                a_any = true;
            }
        }
        return q;
    }

    // the snapshot ArmFK starts from: pre with a_val's offsets on everything but this side's arm - the movements on its
    // joints at 0 (a_fingers: on its finger joints too - the curl, the spread, the grips), so the arm lies where the
    // rest of the body puts it (and, without a_fingers, its fingers as a_val curls them). The whole body, bit for bit
    // ComputeOps with those values (each joint by its own parts: JointRotationOf). With a_armOnly only this side's arm (its
    // chain and every bone carrying it) turned, the very same bits; the rest of the body left as pre has it
    template <class N>
    void ArmBase(const Rig<N>& a_rig, const Anatomy& a_an, const Values& a_val, int a_side, bool a_fingers, Snap& a_out, bool a_armOnly = false)
    {
        const std::uint32_t joints = a_fingers ? kArmChainBits : kArmJointBits;
        const int           b0 = SB(a_side, 0);
        Values              v = a_val;
        for (int d = 0; d < kDofCount; ++d) {
            const auto& def = a_an.dofs[d];
            for (int i = 0; i < def.nparts; ++i) {
                const int k = def.parts[i].joint - b0;
                if (k >= 0 && k < kPerSide && ((joints >> k) & 1u)) {
                    v.v[d] = 0.0f;
                    break;
                }
            }
        }
        a_out = a_rig.pre;
        auto rot = [&](int b) -> const M3& { return a_out.R[b]; };
        // a_armOnly: only the joints that carry this side's hand (the chest's, the spine's, the clavicle's...) and the
        // arm's own (its fingers') - a joint elsewhere turns none of the arm's bones, nor any bone their axes are measured on (the
        // arm's parts read its own bones and the chest, all carried by these): the arm's bones the very same, a third of the work
        const int hand = SB(a_side, sHand);
        for (int j = 0; j < kBoneCount; ++j) {   // (ComputeOps' loop: parents first)
            if (!a_rig.Has(j) || !a_rig.alive[j]) continue;
            if (a_armOnly && !a_rig.sub[j][hand]) {
                const int k = j - b0;
                if (!(k >= 0 && k < kPerSide && ((kArmChainBits >> k) & 1u))) continue;
            }
            bool     any = false;
            const M3 q = Orthonormalize(JointRotationOf(a_rig, a_an, v, j, rot, any));
            if (!any || q.IsIdentity(1e-7f) || !q.Finite()) continue;
            const V3 piv = a_out.t[j];
            for (int b = 0; b < kBoneCount; ++b)
                if (a_rig.sub[j][b] && a_rig.Has(b)) {
                    a_out.R[b] = q * a_out.R[b];
                    a_out.t[b] = piv + q * (a_out.t[b] - piv);
                }
        }
    }

    // a_out's arm bones (a_bones) = a_base's, turned at the joints in a_joints (and a_bones) by a_val - the same parts in
    // the same order with the same arithmetic as ComputeOps, so:
    //   the whole arm, bit for bit ComputeOps: a_base = ArmBase(fingers too), a_joints = kArmChainBits
    //   the 7 arm movements alone: a_base = ArmBase(not the fingers), a_joints = kArmJointBits - the arm's own bones bit for
    //     bit, its fingers riding the hand as they lie in a_base (ComputeOps to rounding); a_bones = kArmJointBits leaves
    //     the fingers out (cheapest: the hand alone)
    //   one finger: a_base = the whole-arm base turned at kArmJointBits, a_joints = a_bones = FingerJointBits(f) - bit for bit
    // Nothing else of a_out is written or read (a frame outside a_bones - the chest, a finger's hand - comes from a_base).
    // a_val: the values the arm is posed with (only the movements on the joints turned matter)
    template <class N>
    void ArmFK(const Rig<N>& a_rig, const Anatomy& a_an, const Values& a_val, int a_side, std::uint32_t a_joints, const Snap& a_base, Snap& a_out,
        std::uint32_t a_bones = kArmChainBits)
    {
        a_bones &= kArmChainBits;
        a_joints &= a_bones;
        const int b0 = SB(a_side, 0);
        for (int k = 0; k < kPerSide; ++k)
            if ((a_bones >> k) & 1u) {
                const int b = b0 + k;
                a_out.R[b] = a_base.R[b], a_out.t[b] = a_base.t[b], a_out.s[b] = a_base.s[b];
            }
        auto mine = [&](int b) {
            const int k = b - b0;
            return k >= 0 && k < kPerSide && ((a_bones >> k) & 1u);
        };
        auto rot = [&](int b) -> const M3& { return mine(b) ? a_out.R[b] : a_base.R[b]; };
        for (int k = 0; k < kPerSide; ++k) {   // parents first, as ComputeOps
            if (!((a_joints >> k) & 1u)) continue;
            const int j = b0 + k;
            if (!a_rig.Has(j) || !a_rig.alive[j]) continue;
            bool     any = false;
            const M3 q = Orthonormalize(JointRotationOf(a_rig, a_an, a_val, j, rot, any));
            if (!any || q.IsIdentity(1e-7f) || !q.Finite()) continue;
            const V3 piv = a_out.t[j];
            for (int m = 0; m < kPerSide; ++m) {
                if (!((a_bones >> m) & 1u)) continue;
                const int b = b0 + m;
                if (a_rig.sub[j][b] && a_rig.Has(b)) {
                    a_out.R[b] = q * a_out.R[b];
                    a_out.t[b] = piv + q * (a_out.t[b] - piv);
                }
            }
        }
    }

    // ------------------------------------------------------------------------------------------------ 6. handles
    inline void HandleAt(const HandleDef& def, const Snap& a_snap, V3& a_pos, V3* a_facing)
    {
        V3 p = a_snap.t[def.anchor];
        if (def.toward != kNoBone) p = p + (a_snap.t[def.toward] - p) * def.f;
        a_pos = p + a_snap.R[def.anchor] * (def.nudge * a_snap.s[def.anchor]);
        if (a_facing) *a_facing = Len(def.facing) > 0.5f ? Norm(a_snap.R[def.anchor] * def.facing) : V3{};
    }

    template <class N>
    void PlaceHandles(Rig<N>& a_rig, const Anatomy& a_an)
    {
        for (int h = 0; h < kHandleCount; ++h) {
            if (!a_rig.handleLive[h]) continue;
            const auto& def = a_an.handles[h];
            HandleAt(def, a_rig.post, a_rig.hpos[h], &a_rig.hfacing[h]);
            a_rig.hfacingSet[h] = Len(def.facing) > 0.5f;
        }
    }

    // how the point moves per radian of one of its movements, measured on the engine's own pose function (the drag
    // mapping then agrees with what is drawn whatever the joint's parameterization - ball joints, chains, clamps)
    template <class N>
    V3 HandleVelocity(const Rig<N>& a_rig, const Anatomy& a_an, int h, int d)
    {
        if (a_an.dofs[d].tilt) {   // TKL: her whole body: the point goes up for a tilt, to her right for a lean (10 units a radian)
            const V3 side = a_rig.pre.R[kRoot] * V3{ 1.0f, 0.0f, 0.0f };
            return d == kBodyPitch ? kWorldUp * 10.0f : side * 10.0f;
        }
        Values val = CurrentValues(a_rig);
        V3     pos[2];
        if (a_an.dofs[d].height) {   // the kneel (game units): the animation's pose, this movement either side (the other as it is), the rest on top
            const float eps = 0.25f;
            for (int k = 0; k < 2; ++k) {
                Snap        s = a_rig.raw;
                const float up = a_rig.dof[kHipHeight].smooth + (d == kHipHeight ? (k == 0 ? -eps : eps) : 0.0f);
                const float fw = a_rig.dof[kHipForward].smooth + (d == kHipForward ? (k == 0 ? -eps : eps) : 0.0f);
                ApplyKneel(a_rig, a_an, kWorldUp * up + a_rig.kneelForward * fw, s, nullptr, nullptr);
                ComputeOps(a_rig, a_an, val, s, nullptr);
                HandleAt(a_an.handles[h], s, pos[k], nullptr);
            }
            return (pos[1] - pos[0]) * (1.0f / (2.0f * eps));
        }
        const float eps = Deg(0.5f);
        for (int k = 0; k < 2; ++k) {
            Values v = val;
            v.v[d] += (k == 0 ? -eps : eps);
            Snap s = a_rig.pre;
            ComputeOps(a_rig, a_an, v, s, nullptr);
            HandleAt(a_an.handles[h], s, pos[k], nullptr);
        }
        return (pos[1] - pos[0]) * (1.0f / (2.0f * eps));
    }

    // our mark (ApplyOps) still on his pelvis - the animation didn't draw him since we last posed him
    template <class N>
    bool UndrawnMark(const Rig<N>& a_rig, const SkelAccess<N>& a)
    {
        return a_rig.wroteT[0] && a_rig.node[kPelvis] && SameBits(a.localT(a_rig.node[kPelvis]), a_rig.writtenT[0]);
    }

    // A frame for one actor, in two halves (the user's input lands in between, with this frame's ranges known):
    // PreFrame = undo + snapshot + the kneel (eased here, a frame after the input that moved it, so everything
    // else is measured on the pose with it) + measure; false = the skeleton is broken this frame (non-finite / flung /
    // a shrunk body double) and PostFrame must not run.
    // A frame the animation didn't draw him (UndrawnMark) leaves him exactly as he is - nothing undone, nothing
    // laid on him, nothing eased (that goes on once he is drawn again): whatever anyone else lays on his bones in
    // between, nothing of ours goes on twice. Only the snapshot is taken (where his points are)
    template <class N>
    bool PreFrame(Rig<N>& a_rig, const SkelAccess<N>& a, const Anatomy& a_an, float dt, const Tuning& tu)
    {
        a_rig.haveA = false;   // a new frame - nothing of PostFrameA's yet
        a_rig.undrawn = UndrawnMark(a_rig, a);
        if (a_rig.undrawn) {
            a_rig.staleJoints = 0, a_rig.kneelActive = false, a_rig.nKneelOps = 0;
            if (!Snapshot(a_rig, a, a_an)) return false;
            a_rig.raw = a_rig.pre;
            return true;
        }
        UndoStale(a_rig, a);
        if (!Snapshot(a_rig, a, a_an)) return false;
        a_rig.raw = a_rig.pre;
        KneelFrame(a_rig, a_an, dt, tu);
        MeasureAll(a_rig, a_an);
        return true;
    }
    // (the short form: a 60 fps frame, the default tuning - the plugin passes its own)
    template <class N>
    bool PreFrame(Rig<N>& a_rig, const SkelAccess<N>& a, const Anatomy& a_an)
    {
        return PreFrame(a_rig, a, a_an, 1.0f / 60.0f, Tuning{});
    }

    // PostFrame's first half - the easing, then post = the pose with the user's values (pre + ComputeOps), nothing
    // written to the skeleton (an undrawn frame: nothing at all). What the hand contact reads, for everyone, before
    // anyone is drawn
    template <class N>
    void PostFrameA(Rig<N>& a_rig, const Anatomy& a_an, float dt, const Tuning& tu)
    {
        a_rig.haveA = false;
        if (a_rig.undrawn) return;
        SmoothAll(a_rig, dt, tu);
        a_rig.valsA = CurrentValues(a_rig);
        a_rig.post = a_rig.pre;
        a_rig.nOpsA = ComputeOps(a_rig, a_an, a_rig.valsA, a_rig.post, &a_rig.opsA);
        a_rig.haveA = true;
    }
    // ... and its second: the pose drawn with DrawnValues (the user's, with each placed hand blended in), the points
    template <class N>
    void PostFrameB(Rig<N>& a_rig, const SkelAccess<N>& a, const Anatomy& a_an)
    {
        if (a_rig.undrawn) {   // (as he is: post = pre)
            a_rig.opsApplied = 0;
            a_rig.haveA = false;
            PlaceHandles(a_rig, a_an);
            return;
        }
        ApplyOps(a_rig, a, a_an, DrawnValues(a_rig));
        PlaceHandles(a_rig, a_an);
    }

    template <class N>
    void PostFrame(Rig<N>& a_rig, const SkelAccess<N>& a, const Anatomy& a_an, float dt, const Tuning& tu)
    {
        PostFrameA(a_rig, a_an, dt, tu);
        PostFrameB(a_rig, a, a_an);
    }
}
