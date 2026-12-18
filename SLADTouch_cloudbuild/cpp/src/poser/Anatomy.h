// Fabulous Poser: the body model - which bones exist, what each interaction point moves and how far.
//
// Everything is written in the body's own terms (+x = her right, +y = forward, +z = up, in the XPMSE bind pose) and
// turned into the bones' local axes by Build() from the real skeletons' bind data (BindData.h, generated from the
// installed XPMSE skeletons). Every rotation axis is oriented by Build() itself: "positive" always means the named
// movement (look up, bend forward, raise the thigh, bend the knee, curl the fingers ...), checked by moving a real
// point of the bind skeleton - nothing here depends on a hand-typed sign.
//
// A DOF ("degree of freedom") is one anatomical movement. It is spread over one or more joints (parts): the head nod
// is 40% neck + 60% head, a forward bend is spread over the three spine bones, a fist over 15 finger joints. Its limits
// are on the TOTAL angle of the joint (the animation's angle plus ours, measured against an anatomical zero), so a
// joint the animation already bends far can't be bent further, and a pose the animation puts beyond a limit is never
// "corrected" - only made no worse. Offset caps hold when the measurement means nothing (a degenerate view of it).
#pragma once

#include "BindData.h"
#include "PoseMath.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace SP
{
    // ------------------------------------------------------------------------------------------------ bones
    enum Bone : std::uint8_t
    {
        kRoot,
        kCOM,
        kPelvis,
        kSpine0,
        kSpine1,
        kSpine2,
        kNeck,
        kHead,
        kPreBreastL,
        kPreBreastR,
        kSideBase,   // + side * kPerSide + one of the SideBone values
    };
    enum SideBone : std::uint8_t
    {
        sClavicle,
        sUpperArm,
        sForearm,
        sHand,
        sForearmTwist1,
        sForearmTwist2,
        sThigh,
        sCalf,
        sFoot,
        sToe,
        sFinger,   // + finger * 3 + joint (finger 0 = thumb .. 4 = pinky, joint 0..2)
        kPerSide = sFinger + 15,
    };
    constexpr int           kBoneCount = kSideBase + 2 * kPerSide;
    constexpr std::uint8_t  kNoBone = 0xFF;
    constexpr std::uint8_t  SB(int a_side, int a_bone) { return static_cast<std::uint8_t>(kSideBase + a_side * kPerSide + a_bone); }
    constexpr std::uint8_t  Finger(int a_side, int a_finger, int a_joint) { return SB(a_side, sFinger + a_finger * 3 + a_joint); }

    inline std::string BoneName(int a_bone)
    {
        static const char* center[] = { "NPC Root [Root]", "NPC COM [COM ]", "NPC Pelvis [Pelv]", "NPC Spine [Spn0]", "NPC Spine1 [Spn1]",
            "NPC Spine2 [Spn2]", "NPC Neck [Neck]", "NPC Head [Head]", "NPC L PreBreast", "NPC R PreBreast" };
        if (a_bone < kSideBase) return center[a_bone];
        const int  side = (a_bone - kSideBase) / kPerSide, b = (a_bone - kSideBase) % kPerSide;
        const char S = side == 0 ? 'L' : 'R';
        static const char* fmt[] = { "Clavicle [#Clv]", "UpperArm [#Uar]", "Forearm [#Lar]", "Hand [#Hnd]", "ForearmTwist1 [#Lt1]", "ForearmTwist2 [#Lt2]",
            "Thigh [#Thg]", "Calf [#Clf]", "Foot [#ft ]", "Toe0 [#Toe]" };
        if (b < sFinger) {
            std::string n = std::string("NPC ") + S + " " + fmt[b];
            n[n.find('#')] = S;
            return n;
        }
        const int f = (b - sFinger) / 3, j = (b - sFinger) % 3;
        char      buf[64];
        std::snprintf(buf, sizeof buf, "NPC %c Finger%d%d [%cF%d%d]", S, f, j, S, f, j);
        return buf;
    }

    // ------------------------------------------------------------------------------------------------ definitions
    enum class AxisIn : std::uint8_t
    {
        kBone,   // fixed in another (ancestor) bone's frame: world axis = R(frame) * axis
        kSelf,   // fixed in the joint's own animated frame: world axis = R(joint, before our offset) * axis
    };

    // a measured angle, each vector fixed in its bone's local frame:
    //   kTurn:      from the zero direction (zeroBone) to the pointer (pointerBone), about the axis (axisBone)
    //   kElevation: how far the pointer leans toward the reference direction (axisBone's 'axis'), i.e. asin(p . ref),
    //               minus the same at bind (zero holds that bind value in zero.x) - a turn about the reference's
    //               perpendicular can't change it, so a head that is already turned still measures its nod right
    enum class MeasureKind : std::uint8_t
    {
        kTurn,
        kElevation
    };
    struct Measure
    {
        MeasureKind  kind = MeasureKind::kTurn;
        std::uint8_t zeroBone = kNoBone, pointerBone = kNoBone, axisBone = kNoBone;
        V3           zero, pointer, axis;
        float        lo = 0.0f, hi = 0.0f;   // radians
    };

    struct Part
    {
        std::uint8_t joint = kNoBone;
        float        share = 1.0f;
        AxisIn       in = AxisIn::kBone;
        std::uint8_t frame = kNoBone;   // AxisIn::kBone
        V3           axis;              // local, in 'frame' (kBone) or in the joint (kSelf); oriented: +angle = the movement
        std::uint8_t stage = 1;         // order on the joint: 0 (self) first .. 3 last
        bool         limited = false;   // a per-part limit (finger joints)
        Measure      limit;
    };

    enum Dof : std::uint8_t
    {
        kHeadPitch,
        kHeadYaw,
        kHeadRoll,
        kSpineBend,
        kSpineTwist,
        kSpineSide,
        kSideDofBase,   // + side * kDofsPerSide + one of the SideDof values
    };
    enum SideDof : std::uint8_t
    {
        dBreastLift,
        dBreastSide,
        dBreastTwist,    // the wheel on a breast: rolls it about its own forward axis
        dShoulderRaise,
        dShoulderSwing,
        dShoulderRot,
        dElbowFlex,
        dForearmPron,
        dWristFlex,
        dWristDev,
        dFingerCurl,
        dFingerSpread,   // the wheel on the fingers: fans them apart / together
        dHipFlex,
        dHipAbd,
        dHipRot,
        dKneeFlex,
        dAnkleFlex,
        dAnkleTurn,
        dAnkleRoll,
        dToeCurl,
        kDofsPerSide,
    };
    // the kneel - a standing man's hips straight up / down, in game units (no joint of its own: PoseEngine.h
    // KneelFrame, Kneel.h). After the sides, so every older movement keeps its number
    constexpr std::uint8_t kHipHeight = static_cast<std::uint8_t>(kSideDofBase + 2 * kDofsPerSide);
    constexpr std::uint8_t kHipForward = static_cast<std::uint8_t>(kHipHeight + 1);   // ... and forward / back along his level forward
    // the grips - how far each finger closes onto what a placed hand rests on (thumb 0 .. little finger 4, per
    // side). After the kneel, so every older movement keeps its number
    constexpr std::uint8_t kGripBase = static_cast<std::uint8_t>(kHipForward + 1);
    constexpr std::uint8_t GD(int a_side, int a_finger) { return static_cast<std::uint8_t>(kGripBase + a_side * 5 + a_finger); }
    // the thumb's spread - its first joint out of the palm's plane (+ toward what the palm holds: around a neck's far
    // side; - back beside the index: a hand flat on a belly), per side. After the grips, so every older movement keeps its number
    constexpr std::uint8_t kThumbSpreadBase = static_cast<std::uint8_t>(kGripBase + 10);
    constexpr std::uint8_t TD(int a_side) { return static_cast<std::uint8_t>(kThumbSpreadBase + a_side); }
    // the hand's shape - how far each finger joint is laid from where the animation (and the fingers' curl) put it to the
    // hand's relaxed shape (kRelaxed): 0 none .. 1 all of it; a placed hand's (its grips then close it from there, the joints in their
    // natural ratios - never a joint bent back, never a fingertip folded onto itself). Per side, after the thumb's spread
    constexpr std::uint8_t kHandShapeBase = static_cast<std::uint8_t>(kThumbSpreadBase + 2);
    constexpr std::uint8_t HS(int a_side) { return static_cast<std::uint8_t>(kHandShapeBase + a_side); }
    // TKL: her whole body turned about her pelvis - forward / back, to her sides, about her own up (radians; no joint of its own:
    // a touch session turns her with them, main.cpp TouchGround). After the hand's shape, so every older movement keeps its number
    constexpr std::uint8_t kBodyTiltBase = static_cast<std::uint8_t>(kHandShapeBase + 2);
    constexpr std::uint8_t kBodyPitch = kBodyTiltBase, kBodyRoll = static_cast<std::uint8_t>(kBodyTiltBase + 1), kBodyYaw = static_cast<std::uint8_t>(kBodyTiltBase + 2);
    constexpr int          kDofCount = kBodyTiltBase + 3;
    // ... the relaxed shape (deg, each joint's total bend as its curl part measures it: the fingers' MCP / PIP / DIP - a light cascade
    // from the index to the little finger - and the thumb's CMC / MCP / IP), and the straightest a grip may open a joint of it to
    inline constexpr float kRelaxed[5][3] = { { -22.0f, 14.0f, 10.0f }, { 8.0f, 14.0f, 9.0f }, { 10.0f, 16.0f, 10.0f }, { 13.0f, 19.0f, 12.0f }, { 16.0f, 22.0f, 13.0f } };
    inline constexpr float kStraightest[5][3] = { { -35.0f, -4.0f, -4.0f }, { -8.0f, 0.0f, 0.0f }, { -8.0f, 0.0f, 0.0f }, { -8.0f, 0.0f, 0.0f }, { -8.0f, 0.0f, 0.0f } };
    // ... and the least a thumb joint is bent in a relaxed hand (deg: its first joint, MCP, IP) - a thumb bent back past it is raised to it
    inline constexpr float kThumbFloor[3] = { -40.0f, -10.0f, -10.0f };
    constexpr std::uint8_t kNoDof = 0xFF;
    constexpr std::uint8_t kNoHandle = 0xFF;   // a movement no point owns (DofDef::ownerHandle)
    constexpr std::uint8_t SD(int a_side, int a_dof) { return static_cast<std::uint8_t>(kSideDofBase + a_side * kDofsPerSide + a_dof); }
    // the arm's 7 movements, in the order a placed hand keeps them (PoseEngine.h HandBlend::arm)
    inline constexpr std::array<std::uint8_t, 7> kArmSideDofs{ dShoulderSwing, dShoulderRaise, dShoulderRot, dElbowFlex, dForearmPron, dWristFlex, dWristDev };
    constexpr std::uint8_t ArmDof(int a_side, int a_k) { return SD(a_side, kArmSideDofs[static_cast<std::size_t>(a_k)]); }

    struct DofDef
    {
        std::string                   name;          // "head nod", "left knee" ... (log / HUD)
        std::array<Part, 15>          parts{};
        std::uint8_t                  nparts = 0;
        bool                          limited = false;
        Measure                       limit;         // the joint's total angle (DOF level)
        float                         capLo = 0.0f, capHi = 0.0f;   // offset caps (radians, or curl units)
        float                         wheelStep = 0.0f;             // radians per mouse-wheel notch (wheel DOFs)
        std::int8_t                   ball = -1;     // one of the two angles of a ball joint (see BallJoint)
        bool                          ballAbd = false;
        float                         coordLo = 0.0f, coordHi = 0.0f;   // ball joints: limits of the angle itself
        // Fabulous Poser 1.1, for the drag when the view doesn't show the way a movement goes: is + "up" (+1) or "down"
        // (-1); is + "open" - away from her middle - (+1), "close" (-1) or neither (0)
        std::int8_t                   upSign = 1, openSign = 0;
        // a shift in game units, not a turn (the kneel: caps, wheel step and drag in units); and the most one
        // pixel of a drag moves it, x the drag speed (radians for a turn - 0.03 = 1.7 deg; units for a shift)
        bool                          height = false;
        bool                          tilt = false;    // TKL: her whole body's tilt - no joint, a touch session's (kBodyTiltBase)
        float                         pxCap = 0.03f;
        // the grips: each part shares its joint's limits with another movement's part on that joint (the finger's
        // curl) - the two together never leave them (PoseEngine.h PartAngle); and the point that owns the movement (no
        // point drags or wheels a grip: it is that hand's)
        std::uint8_t                  limitDof = kNoDof;
        std::array<std::int8_t, 15>   limitPart{ -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
        std::uint8_t                  ownerHandle = kNoHandle;
        // the hand's shape (HS): each part turns its joint by the value's share of the way to kRelaxed (PoseEngine.h
        // PartAngle), not by a fixed angle
        bool                          shape = false;
    };
    // the finger and joint of the fingers' curl part i (Build's order: the index .. little finger's three joints, then the thumb's)
    constexpr void CurlPartFinger(int a_part, int& a_finger, int& a_joint)
    {
        if (a_part < 12) a_finger = 1 + a_part / 3, a_joint = a_part % 3;
        else a_finger = 0, a_joint = a_part - 12;
    }

    // Shoulder and hip: the bone's direction in the torso / pelvis frame as two anatomical angles,
    //   D(flex, abd) = R(aFlex, flex) * R(aAbd, abd) * zero       (zero = hanging straight down)
    // so flex = atan2(D . e2, D . zero), abd = asin(D . e1) with e1 = aAbd x zero (outward), e2 = aFlex x zero (forward).
    // Our offsets ADD to the animation's angles exactly: the joint turns by
    //   Q = R(aFlex, flex + dFlex) * R(aAbd, dAbd) * R(aFlex, -flex)
    // which takes D(flex, abd) to D(flex + dFlex, abd + dAbd). Raise and spread never leak into each other, a raised
    // thigh spreads outward (horizontally) the way a raised thigh does, and both limits are exact.
    struct BallJoint
    {
        std::uint8_t joint = kNoBone, frame = kNoBone;
        V3           zero, aFlex, aAbd, e1, e2;   // in the frame bone's local space
        std::uint8_t flexDof = kNoDof, abdDof = kNoDof;
    };
    constexpr int kBallCount = 4;   // left / right shoulder, left / right hip

    enum class Category : std::uint8_t
    {
        kHead,
        kTorso,
        kBreast,
        kArm,
        kHand,
        kLeg,
        kFoot,
        kHips,   // the kneel
        kCount
    };

    enum Handle : std::uint8_t
    {
        hForehead,
        hCheekL,
        hCheekR,
        hCrown,
        hChest,
        kSideHandleBase,   // + side * kHandlesPerSide + one of the SideHandle values
    };
    enum SideHandle : std::uint8_t
    {
        hBreast,
        hUpperArm,
        hForearm,
        hHand,
        hFingers,
        hThigh,
        hShin,
        hFoot,
        hToes,
        kHandlesPerSide,
    };
    constexpr std::uint8_t hKneel = static_cast<std::uint8_t>(kSideHandleBase + 2 * kHandlesPerSide);   // a man's lower back
    constexpr std::uint8_t hBodyTilt = static_cast<std::uint8_t>(hKneel + 1);   // TKL: her whole body (touch sessions)
    constexpr int          kHandleCount = hBodyTilt + 1;
    constexpr std::uint8_t SH(int a_side, int a_handle) { return static_cast<std::uint8_t>(kSideHandleBase + a_side * kHandlesPerSide + a_handle); }

    struct HandleDef
    {
        std::string                 name;
        Category                    cat = Category::kHead;
        std::uint8_t                anchor = kNoBone;    // the point rides this bone
        std::uint8_t                toward = kNoBone;    // ... at fraction f of the way to this bone (limb middles)
        float                       f = 0.0f;
        V3                          nudge;               // + this, in the anchor's local frame (times its scale)
        V3                          facing;              // outward skin normal in the anchor's frame (0 = a limb seen from all sides)
        std::array<std::uint8_t, 2> drag{ kNoDof, kNoDof };   // [0] = the "up/down" movement, [1] = the "sideways" one
        std::uint8_t                ndrag = 0;
        std::uint8_t                wheel = kNoDof;      // the mouse wheel's movement (twist), if any
        bool                        player = false;      // shown on the player's own body (arms and hands - and a man's kneel)
        bool                        femaleOnly = false;
        bool                        maleOnly = false;    // the kneel
        bool                        touchOnly = false;   // TKL: only on a touch session's woman (the whole body point)
        bool                        playerMale = false;  // on a man player's own body too (his thighs, knees and feet, with his kneel)
        std::uint8_t                side = 2;            // 0 left, 1 right, 2 middle
    };

    // the movements that turn one joint, in the order PoseEngine.h's JointRotation meets them (by movement, then
    // part) - for the arm's own forward kinematics (ArmFK), which turns a few joints without looking at every movement
    struct JointParts
    {
        std::uint8_t                n = 0;
        std::array<std::uint8_t, 8> dof{}, part{};
    };

    struct Anatomy
    {
        std::array<DofDef, kDofCount>       dofs{};
        std::array<HandleDef, kHandleCount> handles{};
        std::array<BallJoint, kBallCount>   balls{};
        std::array<std::int8_t, kBoneCount> ballOf{};   // joint -> ball index or -1
        std::array<JointParts, kBoneCount>  jointParts{};   // each joint's parts (PoseEngine.h ArmFK)
        std::array<std::string, kBoneCount> boneNames{};
        // the body's forward (+Y of the bind pose) in the COM's and the root's own axes (the kneel's forward / back)
        V3                                  comForward{ 0.0f, 1.0f, 0.0f }, rootForward{ 0.0f, 1.0f, 0.0f };
        // what Build() decided (for the log)
        std::vector<std::string>            notes;
    };

    // ------------------------------------------------------------------------------------------------ build
    namespace detail
    {
        struct BindSkel
        {
            std::array<M3, kBoneCount> R{};
            std::array<V3, kBoneCount> t{};
            std::array<bool, kBoneCount> have{};
        };

        inline BindSkel LoadBind(const Bind::Bone* a_bones, std::size_t a_count)
        {
            BindSkel s;
            for (int b = 0; b < kBoneCount; ++b) {
                const auto name = BoneName(b);
                for (std::size_t i = 0; i < a_count; ++i)
                    if (name == a_bones[i].name) {
                        for (int r = 0; r < 3; ++r)
                            for (int c = 0; c < 3; ++c) s.R[b].m[r][c] = a_bones[i].R[r][c];
                        s.t[b] = { a_bones[i].t[0], a_bones[i].t[1], a_bones[i].t[2] };
                        s.have[b] = true;
                    }
                if (!s.have[b]) throw std::runtime_error("bind data has no bone '" + name + "'");
            }
            return s;
        }
    }

    // a_bones: the female bind data (the male skeleton's rotations are identical - bindgen checks it)
    inline Anatomy Build(const Bind::Bone* a_bones = Bind::kFemale, std::size_t a_count = sizeof(Bind::kFemale) / sizeof(Bind::kFemale[0]))
    {
        using namespace detail;
        const BindSkel B = LoadBind(a_bones, a_count);
        Anatomy        A;
        for (int b = 0; b < kBoneCount; ++b) A.boneNames[b] = BoneName(b);

        auto toLocal = [&](int a_bone, const V3& a_body) { return B.R[a_bone].TMul(a_body); };
        auto pos = [&](int a_bone) { return B.t[a_bone]; };
        auto axisOf = [&](int a_bone, const V3& a_local) { return B.R[a_bone] * a_local; };   // a bone's local axis in body terms
        // +angle about the axis must move a_tip (relative to a_pivot) toward a_want
        auto orient = [&](V3 a_axis, const V3& a_pivot, const V3& a_tip, const V3& a_want, const std::string& a_what) {
            const float d = Dot(Cross(a_axis, a_tip - a_pivot), Norm(a_want));
            if (std::fabs(d) < 1e-3f) throw std::runtime_error("axis orientation undecidable: " + a_what);
            if (d < 0.0f) a_axis = -a_axis;
            return a_axis;
        };
        // the same for a direction vector (twists)
        auto orientVec = [&](V3 a_axis, const V3& a_vec, const V3& a_want, const std::string& a_what) {
            const float d = Dot(Cross(a_axis, a_vec), Norm(a_want));
            if (std::fabs(d) < 1e-3f) throw std::runtime_error("twist orientation undecidable: " + a_what);
            if (d < 0.0f) a_axis = -a_axis;
            return a_axis;
        };
        auto measure = [&](int a_zeroBone, const V3& a_zeroBody, int a_pointerBone, const V3& a_pointerBody, int a_axisBone, const V3& a_axisBody,
                           float a_loDeg, float a_hiDeg) {
            Measure m;
            m.zeroBone = std::uint8_t(a_zeroBone), m.pointerBone = std::uint8_t(a_pointerBone), m.axisBone = std::uint8_t(a_axisBone);
            m.zero = Norm(toLocal(a_zeroBone, a_zeroBody));
            m.pointer = Norm(toLocal(a_pointerBone, a_pointerBody));
            m.axis = Norm(toLocal(a_axisBone, a_axisBody));
            m.lo = Deg(a_loDeg), m.hi = Deg(a_hiDeg);
            return m;
        };
        auto addPart = [&](DofDef& d, int a_joint, float a_share, AxisIn a_in, int a_frame, const V3& a_axisBody, int a_stage) {
            Part& p = d.parts[d.nparts++];
            p.joint = std::uint8_t(a_joint), p.share = a_share, p.in = a_in, p.stage = std::uint8_t(a_stage);
            p.frame = a_in == AxisIn::kBone ? std::uint8_t(a_frame) : kNoBone;
            p.axis = Norm(toLocal(a_in == AxisIn::kBone ? a_frame : a_joint, a_axisBody));
            return std::ref(p);
        };

        const V3 X{ 1, 0, 0 }, Y{ 0, 1, 0 }, Z{ 0, 0, 1 };
        A.ballOf.fill(-1);
        // a ball joint (shoulder / hip): both DOFs get the joint as their one part (for the bookkeeping: bones used,
        // capabilities); the rotation itself comes from the BallJoint (PoseEngine)
        auto ballJoint = [&](int a_index, int a_joint, int a_frame, int a_flexDof, int a_abdDof, const V3& a_flexBody, const V3& a_abdBody, float a_flexLo,
                             float a_flexHi, float a_abdLo, float a_abdHi) {
            if (std::fabs(Dot(a_flexBody, a_abdBody)) > 1e-3f || std::fabs(a_flexBody.z) > 1e-3f || std::fabs(a_abdBody.z) > 1e-3f)
                throw std::runtime_error("ball joint axes must be orthogonal to each other and to 'down'");
            auto& b = A.balls[a_index];
            b.joint = std::uint8_t(a_joint), b.frame = std::uint8_t(a_frame);
            b.zero = Norm(toLocal(a_frame, -Z));
            b.aFlex = Norm(toLocal(a_frame, a_flexBody));
            b.aAbd = Norm(toLocal(a_frame, a_abdBody));
            b.e1 = Norm(Cross(b.aAbd, b.zero));
            b.e2 = Norm(Cross(b.aFlex, b.zero));
            b.flexDof = std::uint8_t(a_flexDof), b.abdDof = std::uint8_t(a_abdDof);
            A.ballOf[a_joint] = std::int8_t(a_index);
            for (int k = 0; k < 2; ++k) {
                auto& d = A.dofs[k == 0 ? a_flexDof : a_abdDof];
                Part& p = d.parts[d.nparts++];
                p.joint = std::uint8_t(a_joint), p.share = 1.0f, p.in = AxisIn::kBone, p.frame = std::uint8_t(a_frame), p.stage = 1;
                p.axis = k == 0 ? b.aFlex : b.aAbd;
                d.ball = std::int8_t(a_index), d.ballAbd = k == 1;
                d.coordLo = Deg(k == 0 ? a_flexLo : a_abdLo), d.coordHi = Deg(k == 0 ? a_flexHi : a_abdHi);
            }
        };
        // surface points measured on femalehead.nif / femalebody_1.nif, in bind body space
        const V3 headT = pos(kHead);
        const V3 forehead = headT + V3{ 0.0f, 9.2f, 7.0f }, nose = headT + V3{ 0.0f, 11.2f, 0.45f }, crown = headT + V3{ 0.0f, 2.0f, 11.2f };
        const V3 sternum{ 0.0f, 4.6f, 102.3f };
        const V3 neckAxis = Norm(pos(kHead) - pos(kNeck));

        // a lean measure: asin(pointer . ref) against its bind value (see MeasureKind::kElevation)
        auto elevation = [&](int a_pointerBone, const V3& a_pointerBody, int a_refBone, const V3& a_refBody, float a_loDeg, float a_hiDeg) {
            Measure m;
            m.kind = MeasureKind::kElevation;
            m.pointerBone = std::uint8_t(a_pointerBone), m.axisBone = std::uint8_t(a_refBone), m.zeroBone = std::uint8_t(a_refBone);
            m.pointer = Norm(toLocal(a_pointerBone, a_pointerBody));
            m.axis = Norm(toLocal(a_refBone, a_refBody));
            m.zero = { std::asin(std::clamp(Dot(Norm(a_pointerBody), Norm(a_refBody)), -1.0f, 1.0f)), 0.0f, 0.0f };
            m.lo = Deg(a_loDeg), m.hi = Deg(a_hiDeg);
            return m;
        };

        // ---- head (neck 40-50%, head the rest). Nod and tilt turn about the head's (and neck's) OWN axes, as it
        // faces right now, so "look up" is a nod whichever way the animation has her looking; the turn is about the
        // neck's long axis. Nod / tilt are measured as how far the face / the side of the head leans out of the
        // chest's horizontal plane, which a turn can't change.
        const V3 spine2Up = axisOf(kSpine2, Z), spine2Fwd = axisOf(kSpine2, Y);
        {
            auto& d = A.dofs[kHeadPitch];
            d.name = "head nod";
            const V3 ax = orient(X, pos(kHead), forehead, Z, d.name);   // + = looks up
            addPart(d, kNeck, 0.4f, AxisIn::kSelf, kNoBone, ax, 0);
            addPart(d, kHead, 0.6f, AxisIn::kSelf, kNoBone, ax, 0);
            d.limited = true;
            // the face's lean out of the chest's level. Up reaches far: on all fours the chest's level holds a
            // face looking straight down, and a hanging head must still lift until she looks ahead - a nod of 120 deg
            d.limit = elevation(kHead, Y, kSpine2, spine2Up, -50.0f, 85.0f);
            d.capLo = Deg(-60.0f), d.capHi = Deg(120.0f);
        }
        {
            auto& d = A.dofs[kHeadYaw];
            d.name = "head turn";
            const V3 ax = orient(neckAxis, pos(kHead), nose, -X, d.name);   // + = turns to her left
            addPart(d, kNeck, 0.5f, AxisIn::kBone, kSpine2, ax, 3);
            addPart(d, kHead, 0.5f, AxisIn::kBone, kNeck, ax, 3);
            d.limited = true;
            d.limit = measure(kSpine2, Y, kHead, Y, kSpine2, ax, -75.0f, 75.0f);
            d.capLo = Deg(-85.0f), d.capHi = Deg(85.0f);
            d.wheelStep = Deg(5.0f);   // the wheel on the forehead / the top of the head
        }
        {
            auto& d = A.dofs[kHeadRoll];
            d.name = "head tilt";
            const V3 ax = orient(Y, pos(kHead), crown, X, d.name);   // + = tilts toward her right shoulder
            addPart(d, kNeck, 0.5f, AxisIn::kSelf, kNoBone, ax, 0);
            addPart(d, kHead, 0.5f, AxisIn::kSelf, kNoBone, ax, 0);
            d.limited = true;
            d.limit = elevation(kHead, -X, kSpine2, spine2Up, -40.0f, 40.0f);   // her left side rises as she tilts right
            d.capLo = Deg(-45.0f), d.capHi = Deg(45.0f);
            d.wheelStep = Deg(4.0f);   // the wheel on a cheek
        }
        // ---- spine (30 / 35 / 35); bend and lean measured as how far the chest's up leans toward the pelvis'
        // forward / right (a twist can't fake those)
        auto spineParts = [&](DofDef& d, const V3& ax, int a_stage) {
            addPart(d, kSpine0, 0.30f, AxisIn::kBone, kPelvis, ax, a_stage);
            addPart(d, kSpine1, 0.35f, AxisIn::kBone, kSpine0, ax, a_stage);
            addPart(d, kSpine2, 0.35f, AxisIn::kBone, kSpine1, ax, a_stage);
        };
        {
            auto& d = A.dofs[kSpineBend];
            d.name = "upper body bend";
            const V3 ax = orient(X, pos(kSpine0), sternum, Y, d.name);   // + = bends forward
            spineParts(d, ax, 1);
            d.limited = true;
            d.limit = elevation(kSpine2, spine2Up, kPelvis, Y, -25.0f, 45.0f);
            d.capLo = Deg(-35.0f), d.capHi = Deg(55.0f);
        }
        {
            auto& d = A.dofs[kSpineTwist];
            d.name = "upper body twist";
            const V3 ax = orient(Z, pos(kSpine0), sternum, -X, d.name);   // + = chest turns to her left
            spineParts(d, ax, 3);
            d.limited = true;
            d.limit = measure(kPelvis, spine2Fwd, kSpine2, spine2Fwd, kPelvis, ax, -40.0f, 40.0f);
            d.capLo = Deg(-45.0f), d.capHi = Deg(45.0f);
        }
        {
            auto& d = A.dofs[kSpineSide];
            d.name = "upper body lean";
            const V3 ax = orient(Y, pos(kSpine0), pos(kSpine2) + spine2Up * 10.0f, X, d.name);   // + = leans to her right
            spineParts(d, ax, 2);
            d.limited = true;
            d.limit = elevation(kSpine2, spine2Up, kPelvis, X, -30.0f, 30.0f);
            d.capLo = Deg(-35.0f), d.capHi = Deg(35.0f);
            d.wheelStep = Deg(4.0f);
        }

        for (int s = 0; s < 2; ++s) {
            const char* sn = s == 0 ? "left" : "right";
            const V3    out{ s == 0 ? -1.0f : 1.0f, 0.0f, 0.0f }, med = -out;
            const int   pre = s == 0 ? kPreBreastL : kPreBreastR;
            const int   clav = SB(s, sClavicle), ua = SB(s, sUpperArm), fa = SB(s, sForearm), hand = SB(s, sHand);
            const int   th = SB(s, sThigh), calf = SB(s, sCalf), foot = SB(s, sFoot), toe = SB(s, sToe);
            const V3    breastFront = V3{ out.x * 5.6f, 8.2f, 95.5f };   // measured front of the breast (bind, zero sliders)
            const V3    palm = -axisOf(hand, Y);                         // the palm's outward normal
            const V3    toeDir = axisOf(toe, Z);
            auto        nm = [&](const char* a_what) { return std::string(sn) + " " + a_what; };

            {
                auto& d = A.dofs[SD(s, dBreastLift)];
                d.name = nm("breast lift");
                addPart(d, pre, 1.0f, AxisIn::kBone, kSpine2, orient(X, pos(pre), breastFront, Z, d.name), 1);   // + = up
                d.capLo = Deg(-18.0f), d.capHi = Deg(28.0f);
            }
            {
                auto& d = A.dofs[SD(s, dBreastSide)];
                d.name = nm("breast sideways");
                addPart(d, pre, 1.0f, AxisIn::kBone, kSpine2, orient(Z, pos(pre), breastFront, out, d.name), 3);   // + = outward
                d.capLo = Deg(-20.0f), d.capHi = Deg(20.0f);
            }
            {
                // Fabulous Poser 1.1: the wheel on a breast - a roll about its own forward line (root to front), between
                // the lift and the sideways turn
                auto& d = A.dofs[SD(s, dBreastTwist)];
                d.name = nm("breast roll");
                const V3 fwd = Norm(breastFront - pos(pre));
                addPart(d, pre, 1.0f, AxisIn::kBone, kSpine2, orient(fwd, pos(pre), pos(pre) + Z, out, d.name), 2);   // + = its top rolls outward
                d.capLo = Deg(-25.0f), d.capHi = Deg(25.0f);
                d.wheelStep = Deg(3.0f);
            }
            // the shoulder: a ball joint in the chest's frame (swing = forward / up, raise = out to the side)
            {
                auto&    sw = A.dofs[SD(s, dShoulderSwing)];
                auto&    rs = A.dofs[SD(s, dShoulderRaise)];
                sw.name = nm("arm swing"), rs.name = nm("arm raise");
                const V3 aFlex = orient(X, pos(ua), pos(fa), Y, sw.name);    // + = forward and up (flexion)
                const V3 aAbd = orient(Y, pos(ua), pos(fa), out, rs.name);   // + = out to the side (abduction)
                ballJoint(s * 2 + 0, ua, kSpine2, SD(s, dShoulderSwing), SD(s, dShoulderRaise), aFlex, aAbd, -55.0f, 170.0f, -20.0f, 85.0f);
                sw.capLo = Deg(-160.0f), sw.capHi = Deg(160.0f);
                rs.capLo = Deg(-110.0f), rs.capHi = Deg(110.0f);
            }
            {
                auto& d = A.dofs[SD(s, dShoulderRot)];
                d.name = nm("arm twist");
                const V3 ax = orientVec(axisOf(ua, Z), pos(hand) - pos(fa), med, d.name);   // + = internal rotation
                addPart(d, ua, 1.0f, AxisIn::kSelf, kNoBone, ax, 0);
                d.capLo = Deg(-70.0f), d.capHi = Deg(70.0f);
                d.wheelStep = Deg(6.0f);
            }
            {
                auto& d = A.dofs[SD(s, dElbowFlex)];
                d.name = nm("elbow");
                const V3 ax = orient(axisOf(ua, X), pos(fa), pos(hand), Y, d.name);   // + = bends
                addPart(d, fa, 1.0f, AxisIn::kBone, ua, ax, 1);
                d.limited = true;
                d.limit = measure(ua, axisOf(ua, Z), fa, axisOf(fa, Z), ua, ax, -4.0f, 148.0f);
                d.capLo = Deg(-150.0f), d.capHi = Deg(150.0f);
            }
            {
                auto& d = A.dofs[SD(s, dForearmPron)];
                d.name = nm("forearm twist");
                const V3 ax = orientVec(axisOf(fa, Z), palm, -Y, d.name);   // + = pronation (palm turns back / down)
                addPart(d, hand, 1.0f, AxisIn::kBone, fa, ax, 3);
                addPart(d, SB(s, sForearmTwist1), 0.65f, AxisIn::kBone, fa, ax, 3);
                addPart(d, SB(s, sForearmTwist2), 0.3f, AxisIn::kBone, fa, ax, 3);
                // measured on the knuckle line (the hand's x): a wrist bend turns the hand about that very line, so it
                // can't fake a forearm twist the way the palm's normal would
                const V3 knuckles = axisOf(hand, X);
                d.limited = true;
                d.limit = measure(fa, knuckles, hand, knuckles, fa, ax, -85.0f, 85.0f);
                d.capLo = Deg(-90.0f), d.capHi = Deg(90.0f);
                d.wheelStep = Deg(8.0f);
            }
            const V3 midBase = pos(Finger(s, 2, 0));
            {
                auto& d = A.dofs[SD(s, dWristFlex)];
                d.name = nm("wrist bend");
                const V3 ax = orient(axisOf(hand, X), pos(hand), midBase, palm, d.name);   // + = toward the palm
                addPart(d, hand, 1.0f, AxisIn::kSelf, kNoBone, ax, 0);
                d.limited = true;
                d.limit = measure(fa, axisOf(fa, Z), hand, axisOf(hand, Z), hand, ax, -65.0f, 75.0f);
                d.capLo = Deg(-80.0f), d.capHi = Deg(80.0f);
            }
            {
                auto& d = A.dofs[SD(s, dWristDev)];
                d.name = nm("wrist sideways");
                const V3 ax = orient(axisOf(hand, Y), pos(hand), midBase, pos(Finger(s, 4, 0)) - pos(Finger(s, 1, 0)), d.name);   // + = toward the little finger
                addPart(d, hand, 1.0f, AxisIn::kSelf, kNoBone, ax, 0);
                d.limited = true;
                d.limit = measure(fa, axisOf(fa, Z), hand, axisOf(hand, Z), hand, ax, -22.0f, 35.0f);
                d.capLo = Deg(-40.0f), d.capHi = Deg(40.0f);
            }
            {
                auto& d = A.dofs[SD(s, dFingerCurl)];
                d.name = nm("fingers");
                // fingers 1..4: each joint about its own x (the knuckle axis), toward the palm
                for (int f = 1; f <= 4; ++f)
                    for (int j = 0; j < 3; ++j) {
                        const int  jb = Finger(s, f, j);
                        const int  parent = j == 0 ? hand : Finger(s, f, j - 1);
                        const V3   dir = axisOf(jb, Z);
                        const V3   tip = j < 2 ? pos(Finger(s, f, j + 1)) : pos(jb) + dir * 1.5f;
                        const V3   ax = orient(axisOf(jb, X), pos(jb), tip, palm, d.name);
                        Part&      p = addPart(d, jb, j == 0 ? 0.85f : j == 1 ? 1.0f : 0.7f, AxisIn::kSelf, kNoBone, ax, 0);
                        p.limited = true;
                        p.limit = measure(parent, axisOf(parent, Z), jb, dir, jb, ax, j == 0 ? -25.0f : -5.0f, j == 0 ? 90.0f : j == 1 ? 105.0f : 80.0f);
                    }
                // the thumb: of its x / y axes, the one that brings its tip toward the middle of the palm
                const V3 palmMid = (pos(hand) + (pos(Finger(s, 1, 0)) + pos(Finger(s, 2, 0)) + pos(Finger(s, 3, 0)) + pos(Finger(s, 4, 0))) * 0.25f) * 0.5f + palm * 1.0f;
                for (int j = 0; j < 3; ++j) {
                    const int jb = Finger(s, 0, j);
                    const int parent = j == 0 ? hand : Finger(s, 0, j - 1);
                    const V3  dir = axisOf(jb, Z);
                    const V3  tip = j < 2 ? pos(Finger(s, 0, j + 1)) : pos(jb) + dir * 1.5f;
                    V3        best{};
                    float     bestScore = -1e9f;
                    for (const V3& cand : { axisOf(jb, X), -axisOf(jb, X), axisOf(jb, Y), -axisOf(jb, Y) }) {
                        const float sc = Dot(Norm(Cross(cand, tip - pos(jb))), Norm(palmMid - tip));
                        if (sc > bestScore) bestScore = sc, best = cand;
                    }
                    Part& p = addPart(d, jb, j == 0 ? 0.35f : 0.55f, AxisIn::kSelf, kNoBone, best, 0);
                    p.limited = true;
                    p.limit = measure(parent, axisOf(parent, Z), jb, dir, jb, best, -30.0f, 60.0f);
                    if (s == 0)
                        A.notes.push_back(std::string("thumb joint ") + std::to_string(j) + " curls about its local " +
                                          (std::fabs(Dot(Norm(best), axisOf(jb, X))) > 0.9f ? "x" : "y") + " (score " + std::to_string(bestScore) + ")");
                }
                d.capLo = -0.35f, d.capHi = 1.6f;
            }
            {
                // Fabulous Poser 1.1: the wheel on the fingers - they fan apart about the palm's normal (in the hand's
                // frame, after the curl): the index toward the thumb, the ring and little fingers the other way, the
                // middle finger stays the reference. Each finger's axis is oriented on its own, so every share is +
                auto&    d = A.dofs[SD(s, dFingerSpread)];
                d.name = nm("finger spread");
                const V3 across = pos(Finger(s, 4, 0)) - pos(Finger(s, 1, 0));   // index -> little finger
                const struct
                {
                    int   f;
                    float share, toward;
                } fan[] = { { 1, 1.0f, -1.0f }, { 3, 0.55f, 1.0f }, { 4, 1.0f, 1.0f } };
                for (const auto& k : fan) {
                    const int jb = Finger(s, k.f, 0);
                    addPart(d, jb, k.share, AxisIn::kBone, hand, orient(palm, pos(jb), pos(Finger(s, k.f, 1)), across * k.toward, d.name), 2);
                }
                d.capLo = Deg(-12.0f), d.capHi = Deg(25.0f);   // - = together, + = spread
                d.wheelStep = Deg(3.0f);
            }
            // the hip: a ball joint in the pelvis' frame (raise = knee forward / up, spread = outward)
            {
                auto&    fl = A.dofs[SD(s, dHipFlex)];
                auto&    ab = A.dofs[SD(s, dHipAbd)];
                fl.name = nm("thigh raise"), ab.name = nm("thigh spread");
                const V3 aFlex = orient(X, pos(th), pos(calf), Y, fl.name);   // + = knee forward and up
                const V3 aAbd = orient(Y, pos(th), pos(calf), out, ab.name);  // + = outward
                ballJoint(s * 2 + 1, th, kPelvis, SD(s, dHipFlex), SD(s, dHipAbd), aFlex, aAbd, -25.0f, 130.0f, -25.0f, 75.0f);
                fl.capLo = Deg(-140.0f), fl.capHi = Deg(140.0f);
                ab.capLo = Deg(-90.0f), ab.capHi = Deg(90.0f);
            }
            {
                auto& d = A.dofs[SD(s, dHipRot)];
                d.name = nm("leg twist");
                const V3 ax = orientVec(axisOf(th, Z), axisOf(th, Y), med, d.name);   // + = internal rotation (knee / toes turn in)
                addPart(d, th, 1.0f, AxisIn::kSelf, kNoBone, ax, 0);
                d.capLo = Deg(-40.0f), d.capHi = Deg(40.0f);
                d.wheelStep = Deg(5.0f);
            }
            {
                auto& d = A.dofs[SD(s, dKneeFlex)];
                d.name = nm("knee");
                const V3 ax = orient(axisOf(th, X), pos(calf), pos(foot), -Y, d.name);   // + = bends (heel back)
                addPart(d, calf, 1.0f, AxisIn::kBone, th, ax, 1);
                d.limited = true;
                d.limit = measure(th, axisOf(th, Z), calf, axisOf(calf, Z), th, ax, -3.0f, 150.0f);
                d.capLo = Deg(-150.0f), d.capHi = Deg(150.0f);
            }
            {
                auto& d = A.dofs[SD(s, dAnkleFlex)];
                d.name = nm("ankle");
                const V3 ax = orient(axisOf(calf, X), pos(foot), pos(toe), Z, d.name);   // + = toes up
                addPart(d, foot, 1.0f, AxisIn::kBone, calf, ax, 1);
                d.limited = true;
                d.limit = measure(calf, axisOf(foot, Z), foot, axisOf(foot, Z), calf, ax, -55.0f, 25.0f);
                d.capLo = Deg(-70.0f), d.capHi = Deg(70.0f);
            }
            {
                auto& d = A.dofs[SD(s, dAnkleTurn)];
                d.name = nm("foot turn");
                const V3 ax = orient(axisOf(calf, Z), pos(foot), pos(toe), med, d.name);   // + = toes inward
                addPart(d, foot, 1.0f, AxisIn::kBone, calf, ax, 3);
                d.capLo = Deg(-25.0f), d.capHi = Deg(25.0f);
                d.wheelStep = Deg(4.0f);   // the wheel on the toes
            }
            {
                auto& d = A.dofs[SD(s, dAnkleRoll)];
                d.name = nm("foot roll");
                const V3 ax = orientVec(axisOf(foot, Z), -axisOf(foot, Y), med, d.name);   // + = the sole turns inward
                addPart(d, foot, 1.0f, AxisIn::kSelf, kNoBone, ax, 0);
                d.capLo = Deg(-20.0f), d.capHi = Deg(20.0f);
                d.wheelStep = Deg(4.0f);
            }
            {
                auto& d = A.dofs[SD(s, dToeCurl)];
                d.name = nm("toes");
                const V3 ax = orient(axisOf(foot, X), pos(toe), pos(toe) + toeDir * 3.0f, -Z, d.name);   // + = curl down
                addPart(d, toe, 1.0f, AxisIn::kBone, foot, ax, 1);
                d.capLo = Deg(-35.0f), d.capHi = Deg(45.0f);
            }
            (void)clav;
        }

        // ---- the kneel: his hips straight up / down, in game units. No joint of its own (its range comes from
        // his legs each frame - Kneel.h; these caps are its anatomical ones at a scale of 1, KneelLimitsFor's)
        {
            auto& d = A.dofs[kHipHeight];
            d.name = "kneel";
            d.height = true;
            d.capLo = -45.0f, d.capHi = 30.0f;
            d.wheelStep = 1.0f;   // (a unit a notch - the point's wheel is forward / back's; this one only drags)
            d.pxCap = 1.0f;       // a drag pixel moves his hips a unit at most (x the drag speed)
        }
        // TKL: her whole body's tilt (radians)
        {
            const char* names[3] = { "body tilt", "body lean", "body turn" };
            const float caps[3] = { 90.0f, 60.0f, 180.0f };
            for (int i = 0; i < 3; ++i) {
                auto& d = A.dofs[kBodyTiltBase + i];
                d.name = names[i];
                d.tilt = true;
                d.capLo = Deg(-caps[i]), d.capHi = Deg(caps[i]);
                d.wheelStep = Deg(5.0f);
                d.pxCap = 0.012f;
            }
        }
        // ... and forward / back along his level forward (+ = forward), in game units; the kneel point's left / right
        // drag and its wheel (from in front of him or behind, where a drag can't show forward)
        {
            auto& d = A.dofs[kHipForward];
            d.name = "hips forward";
            d.height = true;
            d.capLo = -20.0f, d.capHi = 20.0f;
            d.wheelStep = 1.0f;
            d.pxCap = 1.0f;
        }
        // ---- the grips: one per finger, set by a placed hand (no point shows or drags them - the hand point owns
        // them). Each turns its finger's three joints exactly as the fingers' curl does (the same parts: joint, own axis,
        // share, measured limit), on top of it; PartAngle keeps curl + grip inside each joint's limits. In curl units, so
        // a grip of 0.5 closes that finger as a curl of 0.5 would; - opens it (a thumb laid flat)
        for (int s = 0; s < 2; ++s) {
            static const char* fingerName[] = { "thumb", "index", "middle", "ring", "little" };
            const auto&        curl = A.dofs[SD(s, dFingerCurl)];
            for (int f = 0; f < 5; ++f) {
                auto& d = A.dofs[GD(s, f)];
                d.name = std::string(s == 0 ? "left " : "right ") + fingerName[f] + " grip";
                for (int i = 0; i < curl.nparts; ++i) {
                    const int jb = curl.parts[i].joint;
                    if (jb < Finger(s, f, 0) || jb > Finger(s, f, 2)) continue;
                    d.limitPart[d.nparts] = std::int8_t(i);
                    d.parts[d.nparts++] = curl.parts[i];
                }
                if (d.nparts != 3) throw std::runtime_error(d.name + ": " + std::to_string(d.nparts) + " joints, not 3");
                d.limitDof = SD(s, dFingerCurl);
                d.ownerHandle = SH(s, hHand);
                d.capLo = -1.6f, d.capHi = 1.6f;
            }
        }
        // ---- the thumb's spread: its first joint about the axis across its curl's (of its local x / y, the one the curl
        // doesn't use), + toward the palm's side - the thumb leaves the palm's plane toward what the palm holds (a neck's far side);
        // - lays it back beside the index (flat on a belly: the curl alone can't, its first joint opens a few degrees at most).
        // Its own measured limit: from the bind's angle (the hand's fingers' way to the thumb's bone, about that axis) 40 deg
        // back to 50 deg out; set by a placed hand only, as the grips
        for (int s = 0; s < 2; ++s) {
            const int   hand = SB(s, sHand), j0 = Finger(s, 0, 0);
            const auto& curl = A.dofs[SD(s, dFingerCurl)];
            V3          curlAxis = axisOf(j0, X);
            for (int i = 0; i < curl.nparts; ++i)
                if (curl.parts[i].joint == j0) curlAxis = B.R[j0] * curl.parts[i].axis;
            const V3 cand = std::fabs(Dot(Norm(curlAxis), axisOf(j0, X))) > 0.9f ? axisOf(j0, Y) : axisOf(j0, X);
            const V3 tip = pos(Finger(s, 0, 2)) + axisOf(Finger(s, 0, 2), Z) * 1.5f;
            const V3 palmSide = -axisOf(hand, Y);   // (the palm's outward normal, as the hand's movements above take it)
            auto&    d = A.dofs[TD(s)];
            d.name = std::string(s == 0 ? "left " : "right ") + "thumb spread";
            const V3 ax = orient(cand, pos(j0), tip, palmSide, d.name);
            Part&    p = addPart(d, j0, 1.0f, AxisIn::kSelf, kNoBone, ax, 0);
            const float bindDeg = ToDeg(SignedAngle(axisOf(hand, Z), axisOf(j0, Z), ax));
            p.limited = true;
            p.limit = measure(hand, axisOf(hand, Z), j0, axisOf(j0, Z), j0, ax, bindDeg - 40.0f, bindDeg + 50.0f);
            d.ownerHandle = SH(s, hHand);
            d.capLo = Deg(-45.0f), d.capHi = Deg(55.0f);
        }
        // ---- the hand's shape: on every finger joint, as the fingers' curl (its very parts: joint, axis, measured limit)
        // - set by a placed hand only, as the grips
        for (int s = 0; s < 2; ++s) {
            const auto& curl = A.dofs[SD(s, dFingerCurl)];
            auto&       d = A.dofs[HS(s)];
            d.name = std::string(s == 0 ? "left " : "right ") + "hand shape";
            if (curl.nparts != 15) throw std::runtime_error(d.name + ": the fingers' curl has " + std::to_string(curl.nparts) + " parts, not 15");
            for (int i = 0; i < curl.nparts; ++i) {
                d.limitPart[d.nparts] = std::int8_t(i);
                d.parts[d.nparts] = curl.parts[i];
                d.parts[d.nparts].share = 1.0f;
                ++d.nparts;
            }
            d.limitDof = SD(s, dFingerCurl);
            d.ownerHandle = SH(s, hHand);
            d.shape = true;
            d.capLo = 0.0f, d.capHi = 1.0f;
        }
        A.comForward = toLocal(kCOM, Y), A.rootForward = toLocal(kRoot, Y);

        // Fabulous Poser 1.1: which way is "up" / "open" for the movements the orbs drag (used where the view doesn't show
        // the way a movement goes - see Interaction.h)
        A.dofs[kSpineBend].upSign = -1;   // + bends her forward: the chest goes down
        for (int s = 0; s < 2; ++s) {
            A.dofs[SD(s, dBreastSide)].openSign = 1;
            A.dofs[SD(s, dShoulderRaise)].openSign = 1;
            A.dofs[SD(s, dShoulderRot)].openSign = -1;   // + turns the arm in: the bent forearm swings toward her middle
            A.dofs[SD(s, dWristDev)].openSign = -1;      // + toward the little finger: inward, palm forward
            A.dofs[SD(s, dFingerSpread)].openSign = 1;
            A.dofs[SD(s, dHipAbd)].openSign = 1;
            A.dofs[SD(s, dHipRot)].openSign = -1;        // + turns the leg in: the bent lower leg swings in
            A.dofs[SD(s, dAnkleTurn)].openSign = -1;     // + turns the toes in
            A.dofs[SD(s, dToeCurl)].upSign = -1;         // + curls them down
        }

        // ---- interaction points
        auto handle = [&](int a_id, const std::string& a_name, Category a_cat, int a_anchor, int a_toward, float a_f, const V3& a_nudge,
                          const V3& a_facing, std::initializer_list<int> a_drag, int a_wheel, bool a_player, int a_side) {
            auto& h = A.handles[a_id];
            h.name = a_name, h.cat = a_cat, h.anchor = std::uint8_t(a_anchor), h.toward = a_toward < 0 ? kNoBone : std::uint8_t(a_toward), h.f = a_f;
            h.nudge = a_nudge, h.facing = a_facing, h.player = a_player, h.side = std::uint8_t(a_side);
            for (int d : a_drag) h.drag[h.ndrag++] = std::uint8_t(d);
            h.wheel = a_wheel < 0 ? kNoDof : std::uint8_t(a_wheel);
        };
        // Fabulous Poser 1.1: every point has a wheel movement - the head points the one their drag doesn't do
        handle(hForehead, "forehead", Category::kHead, kHead, -1, 0.0f, toLocal(kHead, forehead - headT), { 0, 1, 0 }, { kHeadPitch }, kHeadYaw, false, 2);
        handle(hCheekL, "left cheek", Category::kHead, kHead, -1, 0.0f, toLocal(kHead, { -4.4f, 7.6f, 1.0f }), Norm(toLocal(kHead, { -0.75f, 0.66f, 0.0f })),
            { kHeadYaw }, kHeadRoll, false, 0);
        handle(hCheekR, "right cheek", Category::kHead, kHead, -1, 0.0f, toLocal(kHead, { 4.4f, 7.6f, 1.0f }), Norm(toLocal(kHead, { 0.75f, 0.66f, 0.0f })),
            { kHeadYaw }, kHeadRoll, false, 1);
        handle(hCrown, "top of the head", Category::kHead, kHead, -1, 0.0f, toLocal(kHead, crown - headT), Norm(toLocal(kHead, { 0.0f, 0.3f, 0.95f })),
            { kHeadRoll }, kHeadYaw, false, 2);
        handle(hChest, "chest", Category::kTorso, kSpine2, -1, 0.0f, toLocal(kSpine2, sternum - pos(kSpine2)), Norm(toLocal(kSpine2, Y)),
            { kSpineBend, kSpineTwist }, kSpineSide, false, 2);
        for (int s = 0; s < 2; ++s) {
            const char* sn = s == 0 ? "left " : "right ";
            const V3    out{ s == 0 ? -1.0f : 1.0f, 0.0f, 0.0f };
            const int   pre = s == 0 ? kPreBreastL : kPreBreastR;
            const V3    breastFront = V3{ out.x * 5.6f, 8.2f + 2.5f, 95.5f };
            auto        n = [&](const char* a_what) { return std::string(sn) + a_what; };
            handle(SH(s, hBreast), n("breast"), Category::kBreast, pre, -1, 0.0f, toLocal(pre, breastFront - pos(pre)), Norm(toLocal(pre, Y)),
                { SD(s, dBreastLift), SD(s, dBreastSide) }, SD(s, dBreastTwist), false, s);
            A.handles[SH(s, hBreast)].femaleOnly = true;
            handle(SH(s, hUpperArm), n("upper arm"), Category::kArm, SB(s, sUpperArm), SB(s, sForearm), 0.5f, {}, {},
                { SD(s, dShoulderSwing), SD(s, dShoulderRaise) }, SD(s, dShoulderRot), true, s);
            // Fabulous Poser 1.1: every limb orb drags two ways - [0] up / down, [1] left / right (open / close)
            handle(SH(s, hForearm), n("forearm"), Category::kArm, SB(s, sForearm), SB(s, sHand), 0.55f, {}, {}, { SD(s, dElbowFlex), SD(s, dShoulderRot) },
                SD(s, dForearmPron), true, s);
            handle(SH(s, hHand), n("hand"), Category::kHand, SB(s, sHand), Finger(s, 2, 0), 0.5f, { 0.0f, 1.3f, 0.0f }, { 0, 1, 0 },
                { SD(s, dWristFlex), SD(s, dWristDev) }, SD(s, dForearmPron), true, s);
            handle(SH(s, hFingers), n("fingers"), Category::kHand, Finger(s, 2, 1), Finger(s, 2, 2), 0.4f, { 0.0f, 0.7f, 0.0f }, { 0, 1, 0 },
                { SD(s, dFingerCurl), SD(s, dFingerSpread) }, SD(s, dFingerSpread), true, s);
            handle(SH(s, hThigh), n("thigh"), Category::kLeg, SB(s, sThigh), SB(s, sCalf), 0.45f, { 0.0f, 2.5f, 0.0f }, {},
                { SD(s, dHipFlex), SD(s, dHipAbd) }, SD(s, dHipRot), false, s);
            A.handles[SH(s, hThigh)].playerMale = true;   // a man player opens / closes his legs (his kneel bends his knees)
            handle(SH(s, hShin), n("shin"), Category::kLeg, SB(s, sCalf), SB(s, sFoot), 0.42f, { 0.0f, 2.0f, 0.0f }, {}, { SD(s, dKneeFlex), SD(s, dHipRot) }, SD(s, dHipRot), false, s);
            A.handles[SH(s, hShin)].playerMale = true;   // and his knees, his feet
            handle(SH(s, hFoot), n("foot"), Category::kFoot, SB(s, sFoot), SB(s, sToe), 0.55f, { 0.0f, 2.2f, 0.0f }, { 0, 1, 0 },
                { SD(s, dAnkleFlex), SD(s, dAnkleTurn) }, SD(s, dAnkleRoll), false, s);
            A.handles[SH(s, hFoot)].playerMale = true;
            handle(SH(s, hToes), n("toes"), Category::kFoot, SB(s, sToe), -1, 0.0f, { 0.0f, 0.9f, 2.6f }, { 0, 1, 0 }, { SD(s, dToeCurl), SD(s, dAnkleTurn) }, SD(s, dAnkleTurn), false, s);
        }
        // the kneel - on a man's lower back, just above the pelvis bone (out of the way of his and her other
        // points in every position); up / down moves his hips up / down, left / right forward / back, the wheel forward /
        // back a unit a notch. A man player gets it too
        handle(hKneel, "kneel", Category::kHips, kPelvis, -1, 0.0f, toLocal(kPelvis, V3{ 0.0f, -8.0f, 4.0f }), Norm(toLocal(kPelvis, -Y)), { kHipHeight, kHipForward },
            kHipForward, true, 2);
        A.handles[hKneel].maleOnly = true;
        // TKL: her whole body - in front of her pelvis: up / down tilts her back / forward, left / right to her sides, the wheel
        // turns her about her own up
        handle(hBodyTilt, "whole body", Category::kHips, kPelvis, -1, 0.0f, toLocal(kPelvis, V3{ 0.0f, 10.0f, -1.0f }), Norm(toLocal(kPelvis, Y)), { kBodyPitch, kBodyRoll },
            kBodyYaw, false, 2);
        A.handles[hBodyTilt].touchOnly = true;
        // each joint's parts, by movement then part (JointRotation's order)
        for (int d = 0; d < kDofCount; ++d)
            for (int i = 0; i < A.dofs[d].nparts; ++i) {
                auto& jp = A.jointParts[A.dofs[d].parts[i].joint];
                if (jp.n >= jp.dof.size()) throw std::runtime_error("too many movements on " + A.boneNames[A.dofs[d].parts[i].joint]);
                jp.dof[jp.n] = std::uint8_t(d), jp.part[jp.n] = std::uint8_t(i), ++jp.n;
            }
        return A;
    }

    inline const Anatomy& GetAnatomy()
    {
        static const Anatomy a = Build();
        return a;
    }

    // which joints a DOF can turn (for the "is the whole chain there" check)
    inline bool DofUsesBone(const DofDef& d, int a_bone)
    {
        for (int i = 0; i < d.nparts; ++i)
            if (d.parts[i].joint == a_bone || (d.parts[i].in == AxisIn::kBone && d.parts[i].frame == a_bone)) return true;
        if (d.limited && (d.limit.zeroBone == a_bone || d.limit.pointerBone == a_bone || d.limit.axisBone == a_bone)) return true;
        return false;
    }
}
