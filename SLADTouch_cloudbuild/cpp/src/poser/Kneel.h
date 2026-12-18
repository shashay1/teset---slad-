// Fabulous Poser: the kneel - a standing man's hips straight up / down and forward / back, his legs keeping their
// footing.
//
// It is a standing man's: his height changes only as much as he stands on his feet (StandingWeight - a leg on its foot
// with its thigh hanging down from the hip, and no knee on the floor). On his knees, lying, sitting or squatting his
// height stays the animation's: the kneel's range closes to nothing there (a value set while he stood comes back when
// he stands again), and in between it narrows with how much he stands - no switching. Steadily (PoseEngine.h
// StandingGate): it opens once he has stood the whole last 2 s, so a thrust that lifts a kneeling leg onto its foot
// for a moment never pumps his hips.
// His hips (the pelvis and the spine, and everything under them) move along the world's up by the kneel's value and
// along his level forward by its forward / back value, in game units. Each leg is then laid again from what the
// animation shows it doing (any shift: up, down, forward, back or both; continuous weights, no switching -
// the kneeling and lying legs only ever see the little the narrowed range leaves while he goes between poses):
//   standing  (the knee above the ankle, the hips above the feet: standing, squatting, bending over, sitting with the
//             feet down): the foot stays exactly where it was, turned exactly as it was; the knee bends forward about
//             its own hinge and the leg swings at the hip to reach it (a two-bone reach). Up stops before the leg is
//             straight, down before the knee is bent shut; forward / back only at its caps (his height gives way).
//   kneeling  (the knee at or below the ankle - the shin flat, or the toes tucked under - with the hips above the
//             knees): the thigh points from the hips at where the knee was, so going down the knee presses into the
//             floor (a bed gives) by about the drop and slides nowhere - the animation's thrusts move nothing more
//             than they did. Going up it slides along the floor toward under the hips, the way the thigh leans (near
//             an upright thigh, with no lean to follow, it rises with him). The shin turns toward where the foot was,
//             the foot keeps its turn. Up stops at an upright thigh, down at the hip's least height above the knee (hipMin).
//   neither   (lying, sitting back, legs in the air): the leg moves with the hips, unchanged.
// A leg somewhere between two of these gets the blend of both. Where the foot / knee must stay (the contact) is given
// apart from the leg's shape, and every turn is taken from the bones as they are. Pure math on world positions /
// rotations, free of game types (it also runs outside the game).
#pragma once

#include "PoseMath.h"

#include <limits>

namespace SP
{
    // the smallest rotation that turns direction a_from into direction a_to
    inline M3 RotationBetween(const V3& a_from, const V3& a_to)
    {
        const V3    f = Norm(a_from), t = Norm(a_to);
        const V3    k = Cross(f, t);
        const float s = Len(k), c = Dot(f, t);
        if (s < 1e-7f) {
            if (c > 0.0f) return M3{};
            // opposite: a half turn about any axis square to it
            V3 p = Cross(f, { 1.0f, 0.0f, 0.0f });
            if (Len(p) < 0.1f) p = Cross(f, { 0.0f, 1.0f, 0.0f });
            return AxisAngle(Norm(p), kPi);
        }
        return AxisAngle(k * (1.0f / s), std::atan2(s, c));
    }

    // a rotation's axis and angle (0..pi); the axis of a (near) identity is z, of a half turn from its symmetric part
    inline void RotationAxisAngle(const M3& r, V3& a_axis, float& a_angle)
    {
        a_angle = RotationAngle(r);
        const V3 k{ r.m[2][1] - r.m[1][2], r.m[0][2] - r.m[2][0], r.m[1][0] - r.m[0][1] };
        if (Len(k) > 1e-6f && a_angle < kPi - 1e-3f) {
            a_axis = Norm(k);
            return;
        }
        if (a_angle < 1e-6f) {
            a_axis = { 0.0f, 0.0f, 1.0f };
            return;
        }
        // near a half turn: R + I = 2 a a^T, the largest column
        V3    best{ 0.0f, 0.0f, 1.0f };
        float bestLen = -1.0f;
        for (int c = 0; c < 3; ++c) {
            V3 col = r.Col(c);
            (&col.x)[c] += 1.0f;
            if (Len(col) > bestLen) bestLen = Len(col), best = col;
        }
        a_axis = Norm(best, { 0.0f, 0.0f, 1.0f });
    }

    // a_t of the way from rotation a to rotation b (a * (a^T b)^t)
    inline M3 RotationBlend(const M3& a, const M3& b, float a_t)
    {
        if (a_t <= 0.0f) return a;
        if (a_t >= 1.0f) return b;
        V3    axis;
        float angle = 0.0f;
        RotationAxisAngle(Orthonormalize(a.T() * b), axis, angle);
        return Orthonormalize(a * AxisAngle(axis, angle * a_t));
    }

    // one leg as it is now (world): the thigh, calf and foot bones' positions and rotations
    struct KneelLeg
    {
        V3    hip, knee, ankle;
        M3    thigh, calf, foot;
        V3    kneeAxis;            // the knee's hinge, local to the thigh (+ = bends the knee; Anatomy.h's "knee" movement)
        float l1 = 0.0f, l2 = 0.0f;   // thigh / shin lengths (0: from the positions)
        float Thigh() const { return l1 > 0.0f ? l1 : Len(knee - hip); }
        float Shin() const { return l2 > 0.0f ? l2 : Len(ankle - knee); }
    };
    // where the leg holds him (world): the knee and the ankle, and how the foot is turned
    struct KneelContact
    {
        V3 knee, ankle;
        M3 foot;
    };
    inline KneelContact ContactOf(const KneelLeg& a_leg) { return { a_leg.knee, a_leg.ankle, a_leg.foot }; }

    // how far the kneel may go (Freedom: anatomical / loose / free)
    struct KneelLimits
    {
        float reachMax = 0.985f;   // standing: the hip-to-ankle distance over the leg's length, at most (straight)
        float reachMin = 0.42f;    // ... at least (the knee bent shut)
        float hipMax = 0.99f;      // kneeling: the hip's height above the knee over the thigh's length, at most
        float hipMin = 0.40f;      // ... at least
        float capLo = -45.0f, capHi = 30.0f;   // game units at a scale of 1 (down / up), whatever the legs do
        float fwdCap = 20.0f;                  // ... forward / back, each way
    };
    inline KneelLimits KneelLimitsFor(int a_freedom)   // 0 anatomical, 1 loose, 2 free (PoseEngine.h Freedom)
    {
        KneelLimits l;
        if (a_freedom == 1) l.reachMax = 0.99f, l.reachMin = 0.32f, l.hipMin = 0.28f, l.capLo = -67.5f, l.capHi = 45.0f, l.fwdCap = 30.0f;
        if (a_freedom == 2) l.reachMax = 0.995f, l.reachMin = 0.22f, l.hipMin = 0.15f, l.capLo = -90.0f, l.capHi = 60.0f, l.fwdCap = 40.0f;
        return l;
    }

    // what the leg is doing: how much it stands on its foot / kneels on its knee (the rest: neither)
    struct LegHold
    {
        float stand = 0.0f, kneel = 0.0f;
        float shin = 0.0f, hipOverAnkle = 0.0f, hipOverKnee = 0.0f;   // the measures (for the log)
    };
    inline LegHold HoldOf(const KneelLeg& a_leg, const V3& a_up)
    {
        LegHold     h;
        const float l1 = a_leg.Thigh(), l2 = a_leg.Shin();
        if (l1 < 1e-3f || l2 < 1e-3f) return h;
        h.shin = Dot(a_leg.knee - a_leg.ankle, a_up) / l2;                    // 1 = shin straight up from the ankle
        h.hipOverAnkle = Dot(a_leg.hip - a_leg.ankle, a_up) / (l1 + l2);     // 1 = hip right above the ankle, leg straight
        h.hipOverKnee = Dot(a_leg.hip - a_leg.knee, a_up) / l1;              // 1 = thigh straight up from the knee
        // the two meet: a shin between flat and steep is the blend of both, never neither. A knee below its ankle is
        // the low end of the shin - it can only be resting on the floor (the toes tucked under)
        h.stand = Smoothstep(0.30f, 0.50f, h.shin) * Smoothstep(0.10f, 0.25f, h.hipOverAnkle);
        const float onKnee = h.shin < 0.0f ? 1.0f - Smoothstep(0.55f, 0.80f, -h.shin) : 1.0f - Smoothstep(0.30f, 0.50f, h.shin);
        h.kneel = onKnee * Smoothstep(0.05f, 0.25f, h.hipOverKnee);
        const float sum = h.stand + h.kneel;
        if (sum > 1.0f) h.stand /= sum, h.kneel /= sum;
        return h;
    }

    // how much he stands on his feet (0..1) - the kneel is a standing man's, his height changes only this much: a leg
    // standing on its foot with its thigh hanging down from the hip (a seat's or a squat's level thigh, a back-lying
    // man's raised knee don't count), and no knee on the floor (on one knee is kneeling). A leg that takes no part
    // (LegHold{}) counts for nothing
    inline float StandingWeight(const LegHold& a_left, const LegHold& a_right)
    {
        // (the thigh: fully standing up to ~50 deg from hanging straight down, none past ~66 - the man's standing legs in
        // OStim's animations are at 0.65 and up, even deep-kneed; a bed edge's / chair's seat 0.1 .. 0.45)
        auto onFoot = [](const LegHold& h) { return h.stand * Smoothstep(0.40f, 0.65f, h.hipOverKnee); };
        return std::max(onFoot(a_left), onFoot(a_right)) * (1.0f - std::max(a_left.kneel, a_right.kneel));
    }

    // how much a leg kneels upright (0..1) - its knee on the floor and its thigh up from it (within ~37 deg of
    // straight up, none past ~57): doggy style, kneeling behind / in front / over. Sat back on the heels the hips would
    // have to rise a lot to keep the knee planted - that stays the animation's
    inline float KneelUpright(const LegHold& a_h) { return a_h.kneel * Smoothstep(0.55f, 0.80f, a_h.hipOverKnee); }
    // how much he is on his knees, upright (0..1) - and no leg standing on its foot the way StandingWeight counts
    // one. There his hips go only forward / back (KneelArc), never up / down: his height stays the animation's
    inline float KneelingWeight(const LegHold& a_left, const LegHold& a_right)
    {
        auto onFoot = [](const LegHold& h) { return h.stand * Smoothstep(0.40f, 0.65f, h.hipOverKnee); };
        return std::max(KneelUpright(a_left), KneelUpright(a_right)) * (1.0f - std::max(onFoot(a_left), onFoot(a_right)));
    }

    namespace detail
    {
        // the hip shift t (along up) for which |p + t up| = a_r, the root nearest 0 on the given side; false if none
        inline bool ShiftForDistance(const V3& a_p, const V3& a_up, float a_r, bool a_upward, float& a_t)
        {
            // t^2 + 2 b t + (|p|^2 - r^2) = 0
            const float b = Dot(a_p, a_up), c = Dot(a_p, a_p) - a_r * a_r;
            const float disc = b * b - c;
            if (disc < 0.0f) return false;
            const float s = std::sqrt(disc);
            const float t1 = -b - s, t2 = -b + s;
            if (a_upward) {   // the smallest root >= 0
                if (t1 >= 0.0f) return a_t = t1, true;
                if (t2 >= 0.0f) return a_t = t2, true;
                return false;
            }
            if (t2 <= 0.0f) return a_t = t2, true;   // the largest root <= 0
            if (t1 <= 0.0f) return a_t = t1, true;
            return false;
        }
    }

    // the range of the hip shift (game units along up, from where the hips are now - and a_base on: the forward / back
    // shift) this leg allows, for each way it holds the body, from his hip to the contact; a limit he is already past
    // allows no movement further that way. A standing leg that a_base takes past its straight bound (or past the reach
    // the animation itself gives it, if that is straighter) needs the hips down: a_forced gets min'ed with how far (<= 0),
    // as much as the leg stands - forward / back on straight legs dips him by just that, never slides a foot (start it
    // above any height asked: it only ever caps)
    inline void LegRange(const KneelLeg& a_leg, const KneelContact& a_c, const LegHold& a_hold, const V3& a_up, const KneelLimits& a_lim, float a_capLo,
        float a_capHi, float& a_lo, float& a_hi, const V3& a_base = {}, float* a_forced = nullptr)
    {
        a_lo = a_capLo, a_hi = a_capHi;
        const float l1 = a_leg.Thigh(), l2 = a_leg.Shin();
        if (l1 < 1e-3f || l2 < 1e-3f) return;
        // a mode's limit counts more the more the leg is in that mode (no jump when the animation moves between them)
        auto take = [&](float a_w, float a_modeLo, float a_modeHi) {
            const float k = Smoothstep(0.2f, 0.5f, a_w);
            if (k <= 0.0f) return;
            a_lo = std::max(a_lo, a_capLo + (std::min(a_modeLo, 0.0f) - a_capLo) * k);
            a_hi = std::min(a_hi, a_capHi + (std::max(a_modeHi, 0.0f) - a_capHi) * k);
        };
        if (a_hold.stand > 0.0f) {
            const V3    p = a_leg.hip + a_base - a_c.ankle;
            const float len = l1 + l2, r0 = Len(p) / len;
            const float R = std::max(a_lim.reachMax * len, Len(a_leg.hip - a_c.ankle));   // the most it may reach (the animation's, if straighter)
            float       lo = a_capLo, hi = a_capHi, t = 0.0f;
            if (Len(p) >= R) {
                hi = 0.0f;
                // the dip: the first height going down where it reaches R again - only for a leg a_base truly took past it
                // (a hair over, not the animation's own reach to the last bit: rounding there must never pick the far root)
                const float b = Dot(p, a_up), disc = b * b - (Dot(p, p) - R * R);
                if (a_forced && Len(p) > R + 1e-3f && b > 0.0f && disc >= 0.0f)
                    *a_forced = std::min(*a_forced, std::min(0.0f, -b + std::sqrt(disc)) * Smoothstep(0.2f, 0.5f, a_hold.stand));
            } else if (detail::ShiftForDistance(p, a_up, R, true, t)) {
                hi = t;
            }
            if (r0 <= a_lim.reachMin) lo = 0.0f;
            else if (detail::ShiftForDistance(p, a_up, a_lim.reachMin * len, false, t)) lo = t;
            else lo = std::min(0.0f, -Dot(p, a_up));   // lowering never brings it that close: down to the nearest point
            take(a_hold.stand, lo, hi);
        }
        if (a_hold.kneel > 0.0f) {
            const float h0 = Dot(a_leg.hip + a_base - a_c.knee, a_up);
            take(a_hold.kneel, a_lim.hipMin * l1 - h0, a_lim.hipMax * l1 - h0);
        }
    }

    namespace detail
    {
        // the stretch of t around 0 where a_rMin <= |p + t d| <= a_rMax (d a unit direction), within the caps. Already
        // past a bound at t = 0 (the animation straightened / folded the leg past it): no room the way that goes further,
        // and the way back - out to the far end of the stretch it comes back into - stays open, so the range goes on
        // from what it was just before (no snap shut); false if t = 0 is outside it
        inline bool ReachInterval(const V3& a_p, const V3& a_d, float a_rMin, float a_rMax, float a_capLo, float a_capHi, float& a_lo, float& a_hi)
        {
            a_lo = a_hi = 0.0f;
            const float b = Dot(a_p, a_d), c = Dot(a_p, a_p);   // |p + t d|^2 = t^2 + 2 b t + c
            const float dMax = b * b - (c - a_rMax * a_rMax), dMin = b * b - (c - a_rMin * a_rMin);
            const float sMax = std::sqrt(std::max(0.0f, dMax)), t1 = -b - sMax, t2 = -b + sMax;   // the outer bound's roots
            const bool  hole = dMin > 0.0f;
            const float sMin = hole ? std::sqrt(dMin) : 0.0f, u1 = -b - sMin, u2 = -b + sMin;    // the inner bound's hole (u1, u2)
            // a hole only grazed counts little - it closes the way through it as it deepens (fully once it is ~1.4 units
            // deep at a leg's 0.42 bound: a knee folded past its comfort bound by that much at most), so nothing snaps
            // as it appears / goes
            const float w = hole ? Smoothstep(0.0f, 100.0f, dMin) : 0.0f;
            auto        through = [&](float a_stop, float a_far) { return a_stop + (a_far - a_stop) * (1.0f - w); };
            float       lo = 0.0f, hi = 0.0f;
            bool        inside = true;
            if (c > a_rMax * a_rMax) {   // too straight: only the way |p + t d| shrinks, to where the stretch it enters ends
                inside = false;
                if (dMax > 0.0f && b != 0.0f) {
                    if (b > 0.0f) lo = hole && u2 < 0.0f && u2 > t1 ? through(u2, t1) : t1;   // (t1 < t2 < 0: in at t2, out at the hole or t1)
                    else hi = hole && u1 > 0.0f && u1 < t2 ? through(u1, t2) : t2;
                } else if (b > 0.0f) {   // it never comes back within the bound this way: as far as the nearest it gets (the
                    lo = -b;             // shortest reach - a leg that reached it now reaches it then), where the stretch
                } else if (b < 0.0f) {   // above narrows to as the bound is passed
                    hi = -b;
                }
            } else if (c < a_rMin * a_rMin) {   // bent shut (0 in the hole): the way it grows out to the outer bound; the way
                inside = false;                 // deeper only as much as the hole is shallow
                if (b >= 0.0f) hi = t2, lo = through(0.0f, t1);
                else lo = t1, hi = through(0.0f, t2);
            } else {
                lo = t1, hi = t2;   // inside the outer bound
                if (hole) {         // the hole lies wholly on one side of 0
                    if (u1 >= 0.0f) hi = through(u1, t2);
                    else if (u2 <= 0.0f) lo = through(u2, t1);
                }
            }
            a_lo = std::min(std::max(lo, a_capLo), 0.0f), a_hi = std::max(std::min(hi, a_capHi), 0.0f);
            return inside;
        }
    }

    // the range of the hip shift along a level direction (a_dir, unit: his forward), from where the hips are with
    // a_base on (the up / down shift), this leg allows: its caps only - both of the leg's bounds are up / down's to keep
    // (LegRange with forward / back on: the knee folding shut stops the kneel going deeper, a leg pushed past straight
    // takes the hips down - a_forced), so the two never chase each other frame to frame (that would flick the hips of
    // a deep kneel pulled far back by many units a frame) and forward / back never snaps back on a straight leg
    inline void LegRangeAlong(const KneelLeg& a_leg, const KneelContact& a_c, const LegHold& a_hold, const V3& a_dir, const V3& a_base, const KneelLimits& a_lim,
        float a_capLo, float a_capHi, float& a_lo, float& a_hi)
    {
        a_lo = a_capLo, a_hi = a_capHi;
        const float l1 = a_leg.Thigh(), l2 = a_leg.Shin();
        if (l1 < 1e-3f || l2 < 1e-3f || a_hold.stand <= 0.0f) return;
        const float len = l1 + l2;
        float       lo = 0.0f, hi = 0.0f;
        detail::ReachInterval(a_leg.hip + a_base - a_c.ankle, a_dir, 0.0f, 1e6f, a_capLo, a_capHi, lo, hi);   // (no bound of its own: the caps)
        (void)a_lim, (void)len;
        const float k = Smoothstep(0.2f, 0.5f, a_hold.stand);   // (as LegRange's take: the more it stands, the more it limits)
        a_lo = a_capLo + (lo - a_capLo) * k, a_hi = a_capHi + (hi - a_capHi) * k;
    }

    // how far his hips go along a_up as they move by a_shift with this knee kept where it is - back onto the
    // sphere of the thigh's length about the knee (a lean forward / back from an upright thigh lowers him a little,
    // back toward upright raises him): the hip's height above the knee becomes sqrt(d0^2 - its level offset^2). Never
    // lower than hipMin x the thigh (or the animation's own height, if that is lower) - continuous everywhere, 0 for
    // no shift
    inline float KneelArc(const KneelLeg& a_leg, const KneelContact& a_c, const V3& a_shift, const V3& a_up, const KneelLimits& a_lim)
    {
        const float d0 = Len(a_leg.hip - a_c.knee);
        if (d0 < 1e-3f) return 0.0f;
        const float b0 = Dot(a_leg.hip - a_c.knee, a_up);   // the hip's height above the knee, the animation's
        const V3    p = a_leg.hip + a_shift - a_c.knee;
        const float b = Dot(p, a_up);
        const V3    q = p - a_up * b;
        const float floor = std::max(0.0f, std::min(a_lim.hipMin * a_leg.Thigh(), b0));
        const float h = std::sqrt(std::max(d0 * d0 - Dot(q, q), floor * floor));
        return h - b;
    }

    // the leg's new world rotations (thigh, calf, foot) once the hips moved by a_shift (world) - the hip is then at
    // hip + shift; each is a turn from the bone as it is now
    struct LegPose
    {
        M3 thigh, calf, foot;
    };

    namespace detail
    {
        // standing: the ankle to the contact, the foot turned as there; the knee bends forward (+ about its hinge) by
        // what the reach needs, the leg swings at the hip to reach it
        inline LegPose SolveStand(const KneelLeg& a_leg, const KneelContact& a_c, const V3& a_shift)
        {
            LegPose     out{ a_leg.thigh, a_leg.calf, a_leg.foot };
            const V3    u = a_leg.knee - a_leg.hip;                // thigh (unchanged by the shift)
            const V3    v = a_leg.ankle - a_leg.knee;              // shin
            const V3    T = a_c.ankle - (a_leg.hip + a_shift);     // where the ankle must be, from the new hip
            const float d = Len(T);
            if (d < 1e-3f) return out;
            const V3 n = Norm(a_leg.thigh * a_leg.kneeAxis, { 1.0f, 0.0f, 0.0f });
            // |u + R(n, b) v| = d: u . R v = a + b cos + c sin. phi = minus the knee's bend now, so phi + al is the turn
            // that leaves it bent forward by al: a knee at or past straight bends forward, never backward
            const V3    vPar = n * Dot(v, n), vPerp = v - vPar, w = Cross(n, vPerp);
            const float a = Dot(u, vPar), b = Dot(u, vPerp), c = Dot(u, w);
            const float e = 0.5f * (d * d - Dot(u, u) - Dot(v, v)) - a;
            const float rho = std::sqrt(b * b + c * c);
            float       beta = 0.0f;
            if (rho > 1e-6f) {
                const float phi = std::atan2(c, b), al = std::acos(std::clamp(e / rho, -1.0f, 1.0f));
                beta = phi + al;
                while (beta > kPi) beta -= 2.0f * kPi;
                while (beta < -kPi) beta += 2.0f * kPi;
            }
            const M3 bend = AxisAngle(n, beta);
            const V3 reach = u + bend * v;   // hip -> ankle after the bend
            const M3 swing = RotationBetween(reach, T);
            out.thigh = Orthonormalize(swing * a_leg.thigh);
            out.calf = Orthonormalize(swing * bend * a_leg.calf);
            out.foot = a_c.foot;
            return out;
        }

        // kneeling: the thigh points from the new hip at the contact's knee (the knee as near it as the thigh's length
        // allows - going down it presses in, nothing slides); going up the knee slides along the floor toward under the
        // hip instead, where the thigh leans enough to show the way. The shin from the new knee toward the contact's
        // ankle, the foot turned as there
        // (a_rise: the part of the shift that is the kneel's own up - the arc forward / back swings his hips on
        // keeps the knee where it is, it never slides it; NaN = all of the shift's up)
        inline LegPose SolveKneel(const KneelLeg& a_leg, const KneelContact& a_c, const V3& a_shift, const V3& a_up, float a_rise = std::numeric_limits<float>::quiet_NaN())
        {
            LegPose     out{ a_leg.thigh, a_leg.calf, a_leg.foot };
            const V3    H = a_leg.hip + a_shift, K = a_c.knee, A = a_c.ankle;
            const float l1 = a_leg.Thigh(), l2 = a_leg.Shin();
            if (l1 < 1e-3f || l2 < 1e-3f) return out;
            V3 kneeW = H + Norm(K - H, Norm(a_leg.knee - a_leg.hip)) * l1;
            if ((std::isnan(a_rise) ? Dot(a_shift, a_up) : a_rise) > 0.0f) {
                auto        flat = [&](const V3& p) { return p - a_up * Dot(p, a_up); };
                const float h = std::clamp(Dot(H - K, a_up), -l1, l1);
                const float r1 = std::sqrt(std::max(0.0f, l1 * l1 - h * h));   // how far the knee may be from under the hip
                const V3    lean = flat(K - H);                                 // under the hip -> the knee
                const float r0 = Len(lean);
                const float wl = Smoothstep(0.05f * l1, 0.12f * l1, r0);
                if (wl > 0.0f) {
                    const V3 slid = K + Norm(lean) * r1 - lean;                  // on the floor, the thigh's length from the hip
                    kneeW = H + Norm(kneeW + (slid - kneeW) * wl - H, kneeW - H) * l1;
                }
            }
            const V3 ankleW = kneeW + Norm(A - kneeW, Norm(a_leg.ankle - a_leg.knee)) * l2;
            out.thigh = Orthonormalize(RotationBetween(a_leg.knee - a_leg.hip, kneeW - H) * a_leg.thigh);
            const M3 calfAfterThigh = out.thigh * a_leg.thigh.T() * a_leg.calf;       // the calf carried by the thigh's turn
            const V3 shinCarried = calfAfterThigh * a_leg.calf.TMul(a_leg.ankle - a_leg.knee);
            out.calf = Orthonormalize(RotationBetween(shinCarried, ankleW - kneeW) * calfAfterThigh);
            out.foot = a_c.foot;
            return out;
        }
    }

    inline LegPose SolveLeg(const KneelLeg& a_leg, const KneelContact& a_c, const LegHold& a_hold, const V3& a_shift, const V3& a_up,
        float a_rise = std::numeric_limits<float>::quiet_NaN())   // (SolveKneel's a_rise)
    {
        const LegPose rigid{ a_leg.thigh, a_leg.calf, a_leg.foot };
        const float   act = std::clamp(a_hold.stand + a_hold.kneel, 0.0f, 1.0f);
        if (act <= 0.0f) return rigid;
        LegPose both;
        if (a_hold.kneel <= 0.0f) {
            both = detail::SolveStand(a_leg, a_c, a_shift);
        } else if (a_hold.stand <= 0.0f) {
            both = detail::SolveKneel(a_leg, a_c, a_shift, a_up, a_rise);
        } else {
            const LegPose s = detail::SolveStand(a_leg, a_c, a_shift), k = detail::SolveKneel(a_leg, a_c, a_shift, a_up, a_rise);
            const float   t = a_hold.stand / (a_hold.stand + a_hold.kneel);
            both = { RotationBlend(k.thigh, s.thigh, t), RotationBlend(k.calf, s.calf, t), RotationBlend(k.foot, s.foot, t) };
        }
        if (act >= 1.0f) return both;
        return { RotationBlend(rigid.thigh, both.thigh, act), RotationBlend(rigid.calf, both.calf, act), RotationBlend(rigid.foot, both.foot, act) };
    }
}
