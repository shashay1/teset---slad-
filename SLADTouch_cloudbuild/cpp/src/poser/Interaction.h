// Fabulous Poser: the mouse side - hovering, grabbing and dragging the points, locking, the wheel.
//
// While the show key is held (in a scene) the camera stands still, a cursor appears and the points show. A point
// under the cursor lights up; dragging it with the left button moves its joint from where it is now (no snap).
// Fabulous Poser 1.1 - every orb but the head's: up / down raises / lowers it, left / right opens / closes it (away from
// / toward her middle), from any camera, both at once (InitDrag). The head's orbs, as before:
//   - the drag direction is the way the point moves on screen for that movement at the moment it's grabbed, so the
//     point follows the mouse from any camera angle; when the movement runs toward / away from the camera (nothing
//     to see on screen) the world's up / sideways is used instead;
//   - one pixel is one pixel of the point's travel where the view allows it, never faster than a fixed angular speed;
//   - an orb with two movements picks the one that matches the first few pixels of the drag
//     and keeps only that one until the button is let go - no movement on the other axis;
//   - the range of every joint is checked every frame (see Anatomy.h), the point just stops at the limit.
// Let go and an unlocked point eases back into the animation. The right button (or a lock key, if one is set) locks /
// unlocks the point being dragged or under the cursor: a locked point stays where it is. The middle button resets a
// point. The wheel twists the part under the cursor - every point has a wheel movement - held while the cursor stays on
// it. Holding the middle button (or the lock key) for a moment with no point under the cursor lets every point go.
// A hand resting on someone (HandContact.h): its points are dragged, locked, reset and let go as any point - the
// drag moves the user's own pose and the contact follows it; let go unlocked, it lifts off and eases back with the rest.
// A reset of its hand, forearm or upper-arm point and letting every point go also let go of whoever it rests on
// (contactDrops). Its hand point is drawn with a double ring (ScreenPoint.placed).
// The posing assistant (Assist.h): while a hand, forearm or upper-arm point is dragged the cursor moves as the
// mouse does (the aim) - while the assistant holds that hand the cursor stays where the user puts it and the drag's own pixels
// move nothing (the assistant poses him toward the spot under the cursor); what it holds stays held while the drag lasts, and
// that hand's points lock / unlock / reset every movement it set (SetAssist).
// With the assistant on (InteractionSettings::aimArms) a hand point's drag aims from its first frame: the cursor is the
// user's at once (never riding the point), and while the assistant holds a spot it is drawn on that spot - on the skin, easing onto
// it - so the aim sits on her body where the hand goes. Not an arm the user locked (ArmLocked); the forearm and upper-arm points'
// aim rides the point.
#pragma once

#include "PoseEngine.h"

#include <bitset>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace SP
{
    // world -> screen pixels (x right, y down); false when the point is behind the camera
    struct Projector
    {
        std::function<bool(const V3&, V2&, float&)> project;
        V3                                          camPos;
        float                                       width = 1920.0f, height = 1080.0f;

        // pixels per world unit at a point, for a direction across the view
        float PixelsPerUnit(const V3& a_p) const
        {
            const V3 view = Norm(a_p - camPos, { 0.0f, 1.0f, 0.0f });
            V3       across = Cross(view, { 0.0f, 0.0f, 1.0f });
            if (Len(across) < 0.2f) across = Cross(view, { 1.0f, 0.0f, 0.0f });
            across = Norm(across);
            V2    a, b;
            float da = 0.0f, db = 0.0f;
            if (!project(a_p, a, da) || !project(a_p + across, b, db)) return 0.0f;
            return Len(b - a);
        }
    };

    // the game's camera, for main.cpp's projector. The engine's own WorldPtToScreenPt3 divides by the ABSOLUTE
    // depth, so a point behind the camera comes back with a place on screen too - its mirror image through the lens.
    // AheadOfCamera: the point is in front of the camera (worldToCam's last row is the view direction and the depth
    // along it; the engine builds it so for every camera)
    inline bool AheadOfCamera(const float a_worldToCam[4][4], const V3& a_p)
    {
        return a_worldToCam[3][0] * a_p.x + a_worldToCam[3][1] * a_p.y + a_worldToCam[3][2] * a_p.z + a_worldToCam[3][3] > 1e-3f;
    }
    // the engine's screen point (x 0 left .. 1 right, y 0 bottom .. 1 top) in pixels (x right, y down). The same
    // for every camera pose: the engine's port is left 0, right 1, top 1, bottom 0, and its projection turns the camera's
    // own up toward the port's top - nothing to measure, nothing to flip
    inline V2 EngineScreenToPixels(float a_x, float a_y, float a_width, float a_height) { return { a_x * a_width, (1.0f - a_y) * a_height }; }

    struct InteractionSettings
    {
        float dragSpeed = 1.0f;       // multiplier on how far a drag turns a joint
        float cursorSpeed = 1.0f;     // mouse counts -> pixels (x screen height / 1080)
        float pointSize = 1.0f;
        bool  keepOnRelease = false;  // 1 = every point stays where it is let go (as if locked)
        float releaseAllHold = 0.8f;  // s the lock key is held with no point under the cursor to let every point go
        float decidePixels = 7.0f;    // drag length (at 1080p) before a two-movement point picks its axis
        // first person - the player's own head points hide while the camera is this near his / her head bone
        // (units x the body's scale; a camera in the head sits about 8 .. 12 units from that bone)
        float ownHeadNear = 25.0f;
        // a hand point's drag aims (the posing assistant on): the cursor is the user's from the drag's first frame - never
        // riding the point - and, on a spot the assistant holds, it is drawn there on the skin (SetAssist's marker), easing onto it.
        // smoothly - a frame it moves the mouse's own move and a little more: a jump of the spot (another body taking over, her
        // edge's magnet) crossed at an even pace in aimCross seconds, a few pixels at aimSlow px a second (at 1080p) - never in a frame
        bool  aimArms = false;
        float aimSlow = 180.0f, aimCross = 0.1f;
    };

    // one of the player's own head points while the camera is in that head (first person): neither drawn nor
    // picked - it would sit at or behind the lens, drawn huge or off its place, and a drag of it could carry the camera
    // along. Third person, the free camera, anyone else's points: never. A drag of it ends at once (EndFrame)
    template <class N>
    bool OwnHeadHidden(const Rig<N>& a_rig, const HandleDef& a_def, const V3& a_camPos, const InteractionSettings& a_cfg)
    {
        if (!a_rig.player || a_def.cat != Category::kHead || !a_rig.Has(kHead)) return false;
        const float scale = a_rig.Has(kRoot) ? std::max(std::fabs(a_rig.post.s[kRoot]), 0.2f) : 1.0f;
        return Len(a_rig.post.t[kHead] - a_camPos) < a_cfg.ownHeadNear * scale;
    }

    // an arm with one of its 7 movements locked (a hand locked where it rests, an arm the user locked) is no arm the posing
    // assistant poses: LOCK RULE - its points drag as any locked point, the user's own (the right button unlocks it to aim it)
    template <class N>
    bool ArmLocked(const Rig<N>& a_rig, int a_side)
    {
        if (a_side < 0 || a_side > 1) return false;
        for (int k = 0; k < 7; ++k)
            if (a_rig.dof[ArmDof(a_side, k)].locked) return true;
        return false;
    }

    // one point as drawn / picked this frame
    struct ScreenPoint
    {
        std::uint32_t actor = 0;
        std::uint8_t  handle = 0;
        V2            pos;
        float         depth = 0.0f;
        float         radius = 0.0f;
        bool          front = true;     // its skin faces the camera
        bool          player = false;
        Category      cat = Category::kHead;
        bool          locked = false;   // one of its movements is locked away from the animation
        bool          moved = false;    // it is away from the animation now
        bool          hovered = false;
        bool          dragged = false;
        bool          placed = false;   // a hand point whose hand rests on someone (HandContact.h)
    };

    template <class N>
    struct ActorEntry
    {
        std::uint32_t       id = 0;   // form id
        Rig<N>*             rig = nullptr;
        std::array<bool, 2> placed{};   // its left / right hand rests on someone (HandContact.h Placed(); SetPlaced after the pass)
    };

    // a hand whose contact (HandContact.h) the user let go of - the caller lets it go before the contact pass
    struct ContactDrop
    {
        std::uint32_t actor = 0;   // form id
        std::uint8_t  side = 0;    // 0 left, 1 right
    };

    template <class N>
    class Interaction
    {
    public:
        InteractionSettings     cfg;
        std::vector<std::string> messages;   // for the HUD (taken by the caller)
        // hands let go of whoever they rest on this frame - a middle-button reset of a hand, forearm or upper-arm
        // point (that hand), letting every point go (both hands of everyone): taken by the caller as the messages, each
        // let go before the contact pass (Profiles.h DropContact)
        std::vector<ContactDrop> contactDrops;

        // ---- state for drawing
        const std::vector<ScreenPoint>& Points() const { return points_; }
        V2                              Cursor() const { return cursor_; }
        bool                            Active() const { return active_; }
        bool                            Dragging() const { return drag_.phase != Phase::kNone; }
        float                           Fade() const { return fade_; }

        // ---- input (main thread, in the order it happened)
        void SetActive(bool a_on)
        {
            if (a_on == active_) return;
            active_ = a_on;
            if (!a_on) {
                EndDrag();
                ReleaseWheel();
                hovered_ = {};
                lockKeyDown_ = false;
                midDown_ = false;
            } else if (!cursorSet_) {
                cursor_ = { screenW_ * 0.5f, screenH_ * 0.5f };
                cursorSet_ = true;
            }
        }
        void MouseMove(float dx, float dy)
        {
            if (!active_) return;
            const float k = cfg.cursorSpeed * screenH_ / 1080.0f;
            const V2    d{ dx * k, dy * k };
            if (drag_.phase != Phase::kNone) {
                drag_.pending = drag_.pending + d;
                // the aim - where the user moves the cursor (Assist.h reads the spot under it)
                aim_ = { std::clamp(aim_.x + d.x, 0.0f, screenW_), std::clamp(aim_.y + d.y, 0.0f, screenH_) };
                aimTravel_ += Len(d);
                return;
            }
            cursor_ = { std::clamp(cursor_.x + d.x, 0.0f, screenW_), std::clamp(cursor_.y + d.y, 0.0f, screenH_) };
        }
        void Button(int a_button, bool a_down)
        {
            if (!active_) return;
            if (a_button == 0) {
                if (a_down) {
                    if (hovered_.valid && drag_.phase == Phase::kNone) StartDrag(hovered_);
                } else {
                    EndDrag();
                }
            } else if (a_button == 1 && a_down) {
                ToggleLockAtCursor();
            } else if (a_button == 2) {
                // Fabulous Poser 1.1: on a point it resets that point; held a moment on empty space it lets every point go
                if (a_down) {   // (every press starts over: a lost release never leaves it stuck)
                    midDown_ = true, midHeld_ = 0.0f, midDone_ = false;
                    midUsed_ = drag_.phase != Phase::kNone || hovered_.valid;
                    if (midUsed_) ResetAtCursor();
                } else if (!a_down) {
                    midDown_ = false;
                }
            }
        }
        void Wheel(int a_notches)
        {
            if (!active_ || a_notches == 0) return;
            const Ref r = drag_.phase != Phase::kNone ? drag_.ref : hovered_;
            if (!r.valid) return;
            auto* rig = Find(r.actor);
            if (!rig) return;
            const auto& def = an_->handles[r.handle];
            if (def.wheel == kNoDof || !rig->dofLive[def.wheel]) return;
            ForgetAssist(r);
            auto& st = rig->dof[def.wheel];
            if (!st.held) st.target = st.smooth;   // from where it is now
            st.held = st.touched = true;
            const float step = an_->dofs[def.wheel].wheelStep * float(a_notches);
            st.target = PushTarget(st.target, step, rig->lo[def.wheel], rig->hi[def.wheel]);
            wheel_ = { true, r.actor, r.handle };
            wheelDof_ = def.wheel;
            wheelCursor_ = cursor_;
        }
        void LockKey(bool a_down)
        {
            if (!active_) return;
            if (a_down && !lockKeyDown_) {
                lockKeyDown_ = true;
                lockHeld_ = 0.0f;
                releaseAllDone_ = false;
                if (drag_.phase != Phase::kNone || hovered_.valid) {
                    ToggleLockAtCursor();
                    lockKeyUsed_ = true;
                } else {
                    lockKeyUsed_ = false;
                }
            } else if (!a_down) {
                lockKeyDown_ = false;
            }
        }
        // TKL: a drag begun for the user (the touch session's reach: the player's hand point, the aim at a screen point)
        bool ForceDrag(std::uint32_t a_actor, std::uint8_t a_handle)
        {
            if (!active_) return false;
            if (drag_.phase != Phase::kNone) return drag_.ref.actor == a_actor && drag_.ref.handle == a_handle;
            Ref r;
            r.valid = true, r.actor = a_actor, r.handle = a_handle;
            StartDrag(r);
            return drag_.phase != Phase::kNone;
        }
        void ForceAim(const V2& a_px)
        {
            if (drag_.phase != Phase::kUndecided && drag_.phase != Phase::kDecided) return;   // (its first frame sets the aim on the point)
            const V2 to{ std::clamp(a_px.x, 0.0f, screenW_), std::clamp(a_px.y, 0.0f, screenH_) };
            aimTravel_ += Len(to - aim_);
            aim_ = to;
        }
        void ForceEnd() { EndDrag(); }

        void ReleaseAll(const char* a_why)
        {
            EndDrag();
            ReleaseWheel();
            assistDofs_.reset();   // (every movement lets go below - the assistant's too)
            for (auto& e : actors_) {
                for (auto& d : e.rig->dof) d.locked = false, d.held = false;
                for (std::uint8_t s = 0; s < 2; ++s) contactDrops.push_back({ e.id, s });   // and whoever their hands rest on
            }
            if (a_why) messages.push_back(a_why);
        }

        // the drag as the posing assistant reads it (Assist.h): whose point, which (false: no drag going on)
        bool DragOf(std::uint32_t& a_actor, std::uint8_t& a_handle) const
        {
            if (drag_.phase != Phase::kUndecided && drag_.phase != Phase::kDecided) return false;
            a_actor = drag_.ref.actor, a_handle = drag_.ref.handle;
            return true;
        }
        V2    Aim() const { return aim_; }
        float AimTravel() const { return aimTravel_ * 1080.0f / (screenH_ > 1.0f ? screenH_ : 1080.0f); }   // (pixels at 1080p)
        // ... the movements the drag itself holds right now
        std::bitset<kDofCount> DragDofs() const
        {
            std::bitset<kDofCount> b;
            if (drag_.phase == Phase::kNone) return b;
            for (int i = 0; i < drag_.ndof; ++i)
                if (drag_.phase != Phase::kDecided || drag_.both || i == drag_.axis) b.set(drag_.dofs[std::size_t(i)]);
            return b;
        }
        // ... and what the assistant did with it this frame (after the engine's first half, before the next frame's input): whether it
        // holds that hand (a_side) and the movements it holds - held while the drag lasts; they and every movement it held before on
        // that hand are locked / unlocked / reset with its hand, forearm and upper-arm points
        // a_marker - where the spot it holds is on screen (the aim's cursor is drawn there; null: none)
        void SetAssist(bool a_engaged, int a_side, const std::bitset<kDofCount>& a_dofs, const V2* a_marker = nullptr)
        {
            const bool dragging = drag_.phase == Phase::kUndecided || drag_.phase == Phase::kDecided;
            assistOn_ = a_engaged && dragging;
            assistEver_ = assistEver_ || assistOn_;   // (it held the hand at some time this drag)
            assistHeld_ = assistOn_ ? a_dofs : std::bitset<kDofCount>{};
            markerOn_ = assistOn_ && a_marker && std::isfinite(a_marker->x) && std::isfinite(a_marker->y);
            if (markerOn_) marker_ = { std::clamp(a_marker->x, 0.0f, screenW_), std::clamp(a_marker->y, 0.0f, screenH_) };
            if (!assistOn_ || a_side < 0 || a_side > 1) return;
            if (assistActor_ != drag_.ref.actor || assistSide_ != a_side) assistDofs_.reset();
            assistActor_ = drag_.ref.actor, assistSide_ = a_side;
            assistDofs_ |= a_dofs;
        }
        bool Assisting() const { return assistOn_; }
        bool Aiming() const { return aimDrag_ && drag_.phase != Phase::kNone; }   // the drag aims (InteractionSettings::aimArms)

        // after the contact pass (HandContact.h), whether an actor's hand rests on someone this frame (its look)
        void SetPlaced(std::uint32_t a_actor, int a_side, bool a_placed)
        {
            if (a_side < 0 || a_side > 1) return;
            for (auto& e : actors_)
                if (e.id == a_actor) e.placed[std::size_t(a_side)] = a_placed;
        }

        // gone at once (a menu, the pause, a fade, a load): no fade-out, nothing left to draw. Call SetActors first if
        // the actor list changed (a drag / wheel on a removed actor is dropped there without touching its rig).
        void Hide()
        {
            SetActive(false);
            fade_ = 0.0f;
            points_.clear();
            hovered_ = {};
        }

        // a rig the mouse can't reach this frame (out of range, letting go, its skeleton broken): nothing on it is held
        static void LetGoOf(Rig<N>& a_rig, bool a_keepOnRelease)
        {
            for (auto& st : a_rig.dof) {
                if (!st.held) continue;
                st.held = false;
                if (a_keepOnRelease && std::fabs(st.smooth) > 1e-3f) st.locked = true, st.target = st.smooth;
            }
        }

        // ---- per frame, FIRST (before any input of the frame): this frame's actors (a removed one's rig is gone)
        void SetActors(std::span<ActorEntry<N>> a_actors, const Anatomy& a_an)
        {
            an_ = &a_an;
            actors_.assign(a_actors.begin(), a_actors.end());
            if (drag_.phase != Phase::kNone && !Find(drag_.ref.actor)) drag_ = {};   // her scene ended under the cursor
            if (wheel_.valid && !Find(wheel_.actor)) wheel_ = {}, wheelDof_ = kNoDof;
            if (hovered_.valid && !Find(hovered_.actor)) hovered_ = {};
            std::erase_if(points_, [&](const ScreenPoint& p) { return !Find(p.actor); });
        }

        // ---- per frame, after every actor's PreFrame (ranges known) and the frame's input, before their PostFrame
        void ApplyInput(float dt)
        {
            if (!an_) return;
            SyncHeld();
            if (lockKeyDown_ && !lockKeyUsed_ && !releaseAllDone_) {
                lockHeld_ += dt;
                if (lockHeld_ >= cfg.releaseAllHold) {
                    ReleaseAll("All points let go");
                    releaseAllDone_ = true;
                }
            }
            if (midDown_ && !midUsed_ && !midDone_) {
                midHeld_ += dt;
                if (midHeld_ >= cfg.releaseAllHold) {
                    ReleaseAll("All points let go");
                    midDone_ = true;
                }
            }
            if (drag_.phase == Phase::kUndecided || drag_.phase == Phase::kDecided) DragStep();
        }

        // ---- per frame, after PostFrame (the pose as it will be drawn): project, pick, finish starting drags
        void EndFrame(const Projector& a_proj, float dt)
        {
            screenW_ = a_proj.width, screenH_ = a_proj.height;
            fade_ = std::clamp(fade_ + (active_ ? dt : -dt) / 0.12f, 0.0f, 1.0f);
            points_.clear();
            if (!active_ && fade_ <= 0.0f && drag_.phase == Phase::kNone) {   // nothing shown, nothing held: no projections
                hovered_ = {};
                if (wheel_.valid) ReleaseWheel();
                return;
            }
            if (drag_.phase == Phase::kStarting) InitDrag(a_proj);
            for (auto& e : actors_) {
                auto& rig = *e.rig;
                for (int h = 0; h < kHandleCount; ++h) {
                    if (!rig.handleLive[h]) continue;
                    const auto& def = an_->handles[h];
                    if (OwnHeadHidden(rig, def, a_proj.camPos, cfg)) continue;   // first person (a drag of it ends below)
                    ScreenPoint sp;
                    float       depth = 0.0f;
                    if (!a_proj.project(rig.hpos[h], sp.pos, depth) || depth <= 0.0f) continue;
                    if (sp.pos.x < -50.0f || sp.pos.y < -50.0f || sp.pos.x > screenW_ + 50.0f || sp.pos.y > screenH_ + 50.0f) continue;
                    sp.actor = e.id, sp.handle = std::uint8_t(h), sp.depth = depth;
                    const float ppu = a_proj.PixelsPerUnit(rig.hpos[h]);
                    sp.radius = cfg.pointSize * std::clamp(1.6f * ppu, 0.0065f * screenH_, 0.0125f * screenH_);
                    sp.front = !rig.hfacingSet[h] || Dot(rig.hfacing[h], Norm(a_proj.camPos - rig.hpos[h])) > -0.15f;
                    sp.player = rig.player;
                    sp.cat = def.cat;
                    for (std::uint8_t d : HandleDofs(def)) {
                        if (d == kNoDof || !rig.dofLive[d]) continue;
                        const auto& st = rig.dof[d];
                        if (st.locked && std::fabs(st.smooth) > 1e-3f) sp.locked = true;
                        if (std::fabs(st.smooth) > 1e-3f) sp.moved = true;
                    }
                    sp.dragged = drag_.phase != Phase::kNone && drag_.ref.actor == e.id && drag_.ref.handle == h;
                    // its hand rests on someone and is drawn so this frame
                    if (def.side < 2 && h == SH(def.side, hHand)) sp.placed = e.placed[def.side] && rig.hand[def.side].weight > 0.0f;
                    points_.push_back(sp);
                }
            }
            // the cursor rides the dragged point
            if (drag_.phase != Phase::kNone) {
                bool found = false;
                for (auto& p : points_)
                    if (p.dragged) {
                        cursor_ = p.pos, found = true;
                        p.hovered = true;
                        // while the assistant holds the hand the cursor stays where the user puts it (the spot);
                        // else the aim rides the point too
                        // ... and once it has held it this drag the aim stays the user's too (snapped back onto
                        // a hand lying on her it took hold again at once: the hand could never be dragged off her)
                        // a hand point's drag aims from its first frame (aimArms) - the cursor is the user's, drawn on the
                        // spot the assistant holds (its marker, on the skin), easing there; off any spot where the user puts it
                        if (aimDrag_) {
                            const V2 want = markerOn_ ? marker_ : aim_;
                            // (never a jump - the mouse's own move this frame and a little more; the farther, the faster)
                            // (the gap as the ease began sets its pace: crossed at an even speed, not slowing to a crawl at its end)
                            const float sc = screenH_ / 1080.0f, gap = Len(want - drawnAim_), mouse = Len(aim_ - aimLast_);
                            aimGap0_ = (std::max)(aimGap0_, gap);
                            const float speed = (std::max)(aimGap0_ / (std::max)(cfg.aimCross, 1e-3f), cfg.aimSlow * sc);
                            const float most = mouse + speed * std::clamp(dt, 0.0f, 0.1f);
                            if (drag_.phase == Phase::kStarting || !(gap > most)) drawnAim_ = want, aimGap0_ = 0.0f;
                            else drawnAim_ = drawnAim_ + (want - drawnAim_) * (most / gap);
                            if (!std::isfinite(drawnAim_.x) || !std::isfinite(drawnAim_.y)) drawnAim_ = want;
                            cursor_ = drawnAim_;
                        } else if (assistOn_ || assistEver_) cursor_ = aim_;
                        else if (drag_.phase != Phase::kStarting) aim_ = p.pos;
                    }
                aimLast_ = aim_;   // (the mouse's move a frame: the drawn aim's)
                if (!found && drag_.phase != Phase::kStarting) EndDrag();   // it went off screen / behind the camera
                return;
            }
            Pick();
            // a wheel-held movement lets go when the cursor leaves every point that uses it. Fabulous Poser 1.1: and only
            // when the CURSOR moves - a movement that carries its own point away from a still cursor (the chest's lean)
            // stays held until the mouse moves (or the point is locked)
            if (wheel_.valid) {
                bool still = Len(cursor_ - wheelCursor_) < 6.0f * screenH_ / 1080.0f;
                if (!still && hovered_.valid && hovered_.actor == wheel_.actor) {
                    const auto& def = an_->handles[hovered_.handle];
                    for (std::uint8_t d : HandleDofs(def)) still |= d == wheelDof_;
                }
                if (!still) ReleaseWheel();
            }
        }

    private:
        enum class Phase
        {
            kNone,
            kStarting,    // button went down this frame; the drag mapping is set up at EndFrame (pose as drawn)
            kUndecided,   // a two-movement point waiting for the first pixels
            kDecided
        };
        struct Ref
        {
            bool          valid = false;
            std::uint32_t actor = 0;
            std::uint8_t  handle = 0;
        };
        struct DragState
        {
            Phase                       phase = Phase::kNone;
            Ref                         ref;
            V2                          pending;   // mouse travel not yet turned into movement
            V2                          acc;       // travel since the grab (axis decision)
            std::array<std::uint8_t, 2> dofs{ kNoDof, kNoDof };
            int                         ndof = 0;
            std::array<V2, 2>           u{};       // screen direction of +1 rad
            std::array<float, 2>        gain{};    // rad per pixel
            int                         axis = -1;
            bool                        both = false;   // a limb orb - [0] up / down and [1] left / right at once
        };

        const Anatomy*              an_ = nullptr;
        std::vector<ActorEntry<N>>  actors_;
        std::vector<ScreenPoint>    points_;
        V2                          cursor_;
        bool                        cursorSet_ = false;
        bool                        active_ = false;
        float                       fade_ = 0.0f;
        float                       screenW_ = 1920.0f, screenH_ = 1080.0f;
        Ref                         hovered_;
        DragState                   drag_;
        Ref                         wheel_;
        std::uint8_t                wheelDof_ = kNoDof;
        V2                          wheelCursor_;   // where the cursor was at the last wheel notch
        bool                        lockKeyDown_ = false, lockKeyUsed_ = false, releaseAllDone_ = false;
        float                       lockHeld_ = 0.0f;
        bool                        midDown_ = false, midUsed_ = false, midDone_ = false;   // the middle button (1.1)
        float                       midHeld_ = 0.0f;
        // the posing assistant (Assist.h) - the cursor as the user moves it while dragging (the aim) and how far it went;
        // whether the assistant holds the dragged one's hand this frame (the drag's own pixels move nothing then: the aim says where)
        // and the movements it holds; the hand it last posed (its hand, forearm and upper-arm points lock / reset them all)
        V2                          aim_;
        float                       aimTravel_ = 0.0f;
        bool                        assistOn_ = false;
        bool                        assistEver_ = false;   // it held the hand at some time this drag (the aim is the user's)
        std::bitset<kDofCount>      assistHeld_;
        std::uint32_t               assistActor_ = 0;
        int                         assistSide_ = -1;
        std::bitset<kDofCount>      assistDofs_;
        // the drag aims (an arm point, InteractionSettings::aimArms); the spot the assistant holds on screen (its marker);
        // the cursor as drawn (easing onto the marker)
        bool                        aimDrag_ = false;
        bool                        markerOn_ = false;
        V2                          marker_, drawnAim_;
        V2                          aimLast_;   // the aim at the last frame's end
        float                       aimGap0_ = 0.0f;   // the drawn aim's gap to its marker as its ease began

        bool AssistPoint(const Ref& r, int a_side) const
        {
            return assistDofs_.any() && r.actor == assistActor_ && a_side == assistSide_ && a_side >= 0 && a_side < 2 &&
                   (r.handle == SH(a_side, hHand) || r.handle == SH(a_side, hForearm) || r.handle == SH(a_side, hUpperArm));
        }
        // another point of the assisted one dragged, wheeled or reset - the movements it owns are its own again (the
        // hand's points no longer lock / reset them)
        void ForgetAssist(const Ref& r)
        {
            if (!assistDofs_.any() || r.actor != assistActor_) return;
            const auto& def = an_->handles[r.handle];
            if (def.side < 2 && AssistPoint(r, def.side)) return;
            for (std::uint8_t d : HandleDofs(def))
                if (d != kNoDof) assistDofs_.reset(d);
        }

        Rig<N>* Find(std::uint32_t a_id)
        {
            for (auto& e : actors_)
                if (e.id == a_id) return e.rig;
            return nullptr;
        }

        // "held" is re-derived every frame from what the mouse holds right now (the drag's movement, the wheel's):
        // a drag cancelled any way at all (her scene ended, she went out of range, the 3D was rebuilt) can never
        // leave a joint held - it eases back (or stays, if locked) like any let-go point
        void SyncHeld()
        {
            for (auto& e : actors_) {
                for (int d = 0; d < kDofCount; ++d) {
                    bool want = false;
                    if (drag_.phase != Phase::kNone && drag_.ref.actor == e.id)
                        for (int i = 0; i < drag_.ndof; ++i)
                            if (drag_.dofs[i] == d && (drag_.phase != Phase::kDecided || drag_.both || i == drag_.axis)) want = true;
                    if (wheel_.valid && wheel_.actor == e.id && wheelDof_ == d) want = true;
                    // what the assistant holds on the dragged one while it holds that hand
                    if (assistOn_ && drag_.phase != Phase::kNone && drag_.ref.actor == e.id && assistHeld_.test(std::size_t(d))) want = true;
                    auto& st = e.rig->dof[d];
                    if (st.held && !want) {
                        st.held = false;
                        if (cfg.keepOnRelease && std::fabs(st.smooth) > 1e-3f) st.locked = true, st.target = st.smooth;
                    } else if (!st.held && want) {
                        st.held = true;
                        st.target = st.smooth;   // taken again from where it is
                    }
                }
            }
        }
        static std::array<std::uint8_t, 3> HandleDofs(const HandleDef& d) { return { d.drag[0], d.ndrag > 1 ? d.drag[1] : kNoDof, d.wheel }; }

        // a target pushed by the user: never further past the range than it already is
        static float PushTarget(float a_t, float a_delta, float a_lo, float a_hi)
        {
            const float n = a_t + a_delta;
            if (a_delta > 0.0f) return std::min(n, std::max(a_t, a_hi));
            if (a_delta < 0.0f) return std::max(n, std::min(a_t, a_lo));
            return a_t;
        }

        void StartDrag(const Ref& r)
        {
            auto* rig = Find(r.actor);
            if (!rig) return;
            ReleaseWheel();
            drag_ = {};
            drag_.phase = Phase::kStarting;
            drag_.ref = r;
            ForgetAssist(r);
            const auto& def = an_->handles[r.handle];
            for (int i = 0; i < def.ndrag; ++i)
                if (rig->dofLive[def.drag[i]]) drag_.dofs[drag_.ndof++] = def.drag[i];
            if (!drag_.ndof) return void(drag_ = {});
            for (int i = 0; i < drag_.ndof; ++i) {
                auto& st = rig->dof[drag_.dofs[i]];
                st.target = st.smooth;   // from where it is, no snap
                st.held = st.touched = true;
            }
        }

        void EndDrag()
        {
            assistOn_ = false, assistEver_ = false, assistHeld_.reset();   // (what it held lets go with the drag - SyncHeld)
            aimDrag_ = false, markerOn_ = false;
            if (drag_.phase == Phase::kNone) return;
            if (auto* rig = Find(drag_.ref.actor))
                for (int i = 0; i < drag_.ndof; ++i) {
                    auto& st = rig->dof[drag_.dofs[i]];
                    st.held = false;
                    if (cfg.keepOnRelease && std::fabs(st.smooth) > 1e-3f) st.locked = true, st.target = st.smooth;
                }
            drag_ = {};
        }

        void ReleaseWheel()
        {
            if (!wheel_.valid) return;
            if (auto* rig = Find(wheel_.actor)) {
                auto& st = rig->dof[wheelDof_];
                // a wheel movement that is also the drag's stays with the drag
                bool dragOwns = false;
                if (drag_.phase != Phase::kNone && drag_.ref.actor == wheel_.actor)
                    for (int i = 0; i < drag_.ndof; ++i) dragOwns |= drag_.dofs[i] == wheelDof_;
                if (!dragOwns) {
                    st.held = false;
                    if (cfg.keepOnRelease && std::fabs(st.smooth) > 1e-3f) st.locked = true, st.target = st.smooth;
                }
            }
            wheel_ = {};
            wheelDof_ = kNoDof;
        }

        // the drag's screen mapping, from the pose as the user sees it
        void InitDrag(const Projector& a_proj)
        {
            auto* rig = Find(drag_.ref.actor);
            if (!rig || !rig->handleLive[drag_.ref.handle]) return void(EndDrag());
            const int h = drag_.ref.handle;
            const V3  H = rig->hpos[h];
            V2        s0;
            float     depth = 0.0f;
            if (!a_proj.project(H, s0, depth) || depth <= 0.0f) return void(EndDrag());
            // the aim starts on the point (with what the mouse moved since the press)
            aim_ = { std::clamp(s0.x + drag_.pending.x, 0.0f, screenW_), std::clamp(s0.y + drag_.pending.y, 0.0f, screenH_) };
            aimTravel_ = Len(drag_.pending);
            assistOn_ = false, assistEver_ = false, assistHeld_.reset();
            // a hand point aims from here on (InteractionSettings::aimArms) - not an arm the user locked (ArmLocked: its drag
            // is the user's own, as any locked point's); the forearm and the upper-arm points as ever (the aim rides the point)
            {
                const auto& hd = an_->handles[h];
                aimDrag_ = cfg.aimArms && hd.side < 2 && h == SH(hd.side, hHand) && !ArmLocked(*rig, hd.side);
                markerOn_ = false, drawnAim_ = aim_, aimLast_ = aim_, aimGap0_ = 0.0f;
            }
            const float ppu = a_proj.PixelsPerUnit(H);
            const V3    right = Norm(Cross(Norm(H - a_proj.camPos, { 0, 1, 0 }), { 0.0f, 0.0f, 1.0f }), { 1, 0, 0 });
            std::array<V2, 2>    J{};
            std::array<V3, 2>    v{};
            std::array<float, 2> S{}, jl{};
            std::array<bool, 2>  vis{};
            for (int i = 0; i < drag_.ndof; ++i) {
                // of the user's own pose, a hand resting on someone too (the drag moves what the user asks for, the
                // contact follows it)
                v[i] = HandleVelocity(*rig, *an_, h, drag_.dofs[i]);   // world units per radian
                const float speed = Len(v[i]);
                S[i] = speed * ppu;                                    // pixels per radian if it moved across the view
                if (speed > 1e-5f) {
                    const float step = 0.25f;
                    V2          s1;
                    float       d1 = 0.0f;
                    if (a_proj.project(H + v[i] * (step / speed), s1, d1)) J[i] = (s1 - s0) * (speed / step);
                }
                jl[i] = Len(J[i]);
                vis[i] = jl[i] >= 0.2f * S[i] && jl[i] > 1e-3f;
            }
            // a movement the view hardly shows (it runs at / away from the camera): up / down if it mostly raises or
            // lowers the point in the world, else left / right by where it goes across the view
            auto worldSense = [&](int i, bool a_vertical) -> V2 {
                const float side = Dot(v[i], right);
                if (a_vertical) return { 0.0f, v[i].z >= 0.0f ? -1.0f : 1.0f };
                return { side >= 0.0f ? 1.0f : -1.0f, 0.0f };
            };
            // a's perpendicular, on the side the movement goes in the world (up first, else across the view)
            auto perp = [&](const V2& a, int b) {
                const V2 p{ -a.y, a.x };
                for (bool vertical : { true, false }) {
                    const float d = Dot(p, worldSense(b, vertical));
                    if (std::fabs(d) > 0.3f) return d > 0.0f ? p : V2{ a.y, -a.x };
                }
                return p;
            };
            // Fabulous Poser 1.1: a limb orb (every orb but the head's) drags two fixed ways from any camera, both at once:
            // up / down = its first movement (dragging up raises it), left / right = its second (dragging away from her
            // middle opens it). Where the view shows a movement's travel in its own direction the point follows the
            // cursor exactly; where it doesn't (the travel runs at the camera) up is up in the world - or the
            // movement's anatomical up - and outward is away from her middle on screen. The head's orbs keep the
            // mapping below
            const auto& hdef = an_->handles[h];
            if (hdef.cat != Category::kHead && drag_.ndof == 2) {
                const auto& A = an_->dofs[drag_.dofs[0]];
                const auto& B = an_->dofs[drag_.dofs[1]];
                float       uy = 0.0f, gy = 0.0f, ux = 0.0f, gx = 0.0f;
                if (vis[0] && std::fabs(J[0].y) >= 0.35f * jl[0]) uy = J[0].y < 0.0f ? -1.0f : 1.0f, gy = std::fabs(J[0].y);
                else if (Len(v[0]) > 1e-5f && std::fabs(v[0].z) >= 0.3f * Len(v[0])) uy = v[0].z > 0.0f ? -1.0f : 1.0f;
                else uy = A.upSign > 0 ? -1.0f : 1.0f;
                if (vis[1] && std::fabs(J[1].x) >= 0.35f * jl[1]) {
                    ux = J[1].x < 0.0f ? -1.0f : 1.0f, gx = std::fabs(J[1].x);
                } else if (B.height) {
                    // the kneel's forward / back seen from in front of him / behind (or above): what little of it the
                    // view shows across, else toward the camera = right (the wheel is the clean way from there)
                    if (vis[1] && std::fabs(J[1].x) > 0.05f * jl[1]) ux = J[1].x < 0.0f ? -1.0f : 1.0f;
                    else ux = Dot(v[1], a_proj.camPos - H) >= 0.0f ? 1.0f : -1.0f;
                } else {
                    const int   mid = hdef.cat == Category::kLeg || hdef.cat == Category::kFoot ? kPelvis : kSpine2;
                    const float side = rig->Has(mid) ? Dot(H - rig->post.t[mid], right) : 0.0f;   // + = right of her middle on screen
                    const float across = Dot(v[1], right);
                    if (B.openSign != 0 && std::fabs(side) > 1.0f) ux = (side > 0.0f ? 1.0f : -1.0f) * float(B.openSign);
                    else if (Len(v[1]) > 1e-5f && std::fabs(across) > 0.3f * Len(v[1])) ux = across > 0.0f ? 1.0f : -1.0f;
                    else ux = 1.0f;
                }
                drag_.u[0] = { 0.0f, uy }, drag_.u[1] = { ux, 0.0f };
                const float g[2] = { gy, gx };
                for (int i = 0; i < 2; ++i) drag_.gain[i] = std::min(cfg.dragSpeed / std::max({ g[i], 0.6f * S[i], 1.0f }), an_->dofs[drag_.dofs[i]].pxCap * cfg.dragSpeed);
                drag_.both = true;
                drag_.phase = Phase::kDecided;
                drag_.axis = -1;
                DragStep();
                return;
            }
            if (drag_.ndof == 1) {
                drag_.u[0] = vis[0] ? J[0] * (1.0f / jl[0]) : worldSense(0, std::fabs(v[0].z) >= std::fabs(Dot(v[0], right)));
            } else {
                const bool parallel = vis[0] && vis[1] && std::fabs(Dot(J[0] * (1.0f / jl[0]), J[1] * (1.0f / jl[1]))) > 0.9f;
                if (vis[0] && vis[1] && !parallel) {
                    drag_.u[0] = J[0] * (1.0f / jl[0]), drag_.u[1] = J[1] * (1.0f / jl[1]);
                } else if (vis[0] != vis[1] || parallel) {
                    // one movement shows (or both run the same way on screen): it keeps its own direction, the other
                    // gets the direction across it - it never steals a drag that follows the visible one
                    const int a = parallel ? (jl[0] >= jl[1] ? 0 : 1) : (vis[0] ? 0 : 1), b = 1 - a;
                    drag_.u[a] = J[a] * (1.0f / jl[a]);
                    drag_.u[b] = perp(drag_.u[a], b);
                } else {
                    // neither shows: up / down is the first ("raise"), sideways the second
                    drag_.u[0] = worldSense(0, true);
                    drag_.u[1] = worldSense(1, false);
                }
            }
            for (int i = 0; i < drag_.ndof; ++i)
                // follows the point where the view shows its travel; never faster than 1/(0.6 S), never over 1.7 deg / px
                // (the movement's own most per pixel - the kneel's is a unit) - both x the drag speed
                drag_.gain[i] = std::min(cfg.dragSpeed / std::max({ vis[i] ? jl[i] : 0.0f, 0.6f * S[i], 1.0f }), an_->dofs[drag_.dofs[i]].pxCap * cfg.dragSpeed);
            drag_.phase = drag_.ndof == 1 ? Phase::kDecided : Phase::kUndecided;
            drag_.axis = drag_.ndof == 1 ? 0 : -1;
            DragStep();
        }

        void DragStep()
        {
            auto* rig = Find(drag_.ref.actor);
            if (!rig) return void(drag_ = {});
            const V2 d = drag_.pending;
            drag_.pending = {};
            if (assistOn_ && drag_.phase == Phase::kDecided) return;   // the assistant poses it (the aim took the pixels)
            if (drag_.phase == Phase::kUndecided) {
                drag_.acc = drag_.acc + d;
                if (Len(drag_.acc) < cfg.decidePixels * screenH_ / 1080.0f) return;
                const V2    a = Norm(drag_.acc);
                const float c0 = std::fabs(Dot(a, drag_.u[0])), c1 = std::fabs(Dot(a, drag_.u[1]));
                if (std::fabs(Dot(drag_.u[0], drag_.u[1])) > 0.9f)
                    drag_.axis = std::fabs(a.y) >= std::fabs(a.x) ? 0 : 1;   // both run the same way on screen: up/down = [0]
                else
                    drag_.axis = c0 >= c1 ? 0 : 1;
                drag_.phase = Phase::kDecided;
                // the other movement is let go (eases back if it isn't locked)
                const int other = 1 - drag_.axis;
                rig->dof[drag_.dofs[other]].held = false;
                Move(*rig, drag_.axis, drag_.acc);   // the pixels that decided it count too
                return;
            }
            if (drag_.phase == Phase::kDecided) {
                if (drag_.both) Move(*rig, 0, d), Move(*rig, 1, d);   // (each takes its own axis of the mouse's travel)
                else Move(*rig, drag_.axis, d);
            }
        }

        void Move(Rig<N>& a_rig, int a_axis, const V2& a_pixels)
        {
            const int   d = drag_.dofs[a_axis];
            auto&       st = a_rig.dof[d];
            const float delta = drag_.gain[a_axis] * Dot(a_pixels, drag_.u[a_axis]);
            st.target = PushTarget(st.target, delta, a_rig.lo[d], a_rig.hi[d]);
        }

        void Pick()
        {
            const Ref prev = hovered_;
            hovered_ = {};
            if (!active_) return;
            float best = 1e9f;
            for (auto& p : points_) {
                const float pick = std::max(p.radius * 1.5f, 0.014f * screenH_) * (p.front ? 1.0f : 0.8f);
                const float dist = Len(p.pos - cursor_);
                if (dist > pick * ((prev.valid && prev.actor == p.actor && prev.handle == p.handle) ? 1.15f : 1.0f)) continue;
                float score = dist / pick + (p.front ? 0.0f : 0.5f);
                if (prev.valid && prev.actor == p.actor && prev.handle == p.handle) score -= 0.15f;   // no flicker between neighbours
                if (score < best) best = score, hovered_ = { true, p.actor, p.handle };
            }
            for (auto& p : points_) p.hovered = hovered_.valid && p.actor == hovered_.actor && p.handle == hovered_.handle;
        }

        void ToggleLockAtCursor()
        {
            const Ref r = drag_.phase != Phase::kNone ? drag_.ref : hovered_;
            if (!r.valid) return;
            auto* rig = Find(r.actor);
            if (!rig) return;
            const auto& def = an_->handles[r.handle];
            bool        allLocked = true, any = false;
            for (std::uint8_t d : HandleDofs(def)) {
                if (d == kNoDof || !rig->dofLive[d]) continue;
                any = true;
                allLocked &= rig->dof[d].locked;
            }
            if (!any) return;
            for (std::uint8_t d : HandleDofs(def)) {
                if (d == kNoDof || !rig->dofLive[d]) continue;
                auto& st = rig->dof[d];
                if (allLocked) {
                    st.locked = false;   // eases back unless it's being held
                } else {
                    st.locked = true;
                    if (!st.held) st.target = st.smooth;   // stays where it is
                }
            }
            // unlocked, the movements this point owns that no point drags (a hand's grips) let go too - locking never locks them
            if (allLocked)
                for (int d = 0; d < kDofCount; ++d)
                    if (an_->dofs[d].ownerHandle == r.handle && rig->dofLive[d]) rig->dof[d].locked = false;
            // the hand the assistant posed - every movement it set (the arm, the spine, the head, the hips) with it
            if (def.side < 2 && AssistPoint(r, def.side))
                for (int d = 0; d < kDofCount; ++d) {
                    if (!assistDofs_.test(std::size_t(d)) || !rig->dofLive[d]) continue;
                    auto& st = rig->dof[d];
                    if (allLocked) st.locked = false;
                    else st.locked = true, st.target = st.smooth;   // (where it is drawn now: what the user sees is what stays)
                }
            messages.push_back(def.name + (allLocked ? " unlocked" : " locked"));
        }

    public:
        bool tiltReset = false;   // TKL: her whole-body point was reset (main.cpp hands it to the touch session)
        // TKL: every point of everyone back to the animation (the touch panel's pose reset)
        void ResetAll()
        {
            EndDrag();
            ReleaseWheel();
            assistDofs_.reset(), assistOn_ = false, assistHeld_.reset();
            for (auto& e : actors_) {
                for (auto& d : e.rig->dof) d.locked = false, d.held = false, d.target = 0.0f;
                for (std::uint8_t s = 0; s < 2; ++s) contactDrops.push_back({ e.id, s });
            }
            tiltReset = true;
            messages.push_back("pose reset");
        }

    private:
        void ResetAtCursor()
        {
            const Ref r = drag_.phase != Phase::kNone ? drag_.ref : hovered_;
            if (!r.valid) return;
            auto* rig = Find(r.actor);
            if (!rig) return;
            if (drag_.phase != Phase::kNone) drag_ = {};
            const auto& def = an_->handles[r.handle];
            ForgetAssist(r);
            for (std::uint8_t d : HandleDofs(def)) {
                if (d == kNoDof) continue;
                auto& st = rig->dof[d];
                st.locked = false, st.held = false, st.target = 0.0f;
                if (d >= kBodyTiltBase && d < kBodyTiltBase + 3) tiltReset = true;
            }
            // and the movements it owns that no point drags (a hand's grips)
            for (int d = 0; d < kDofCount; ++d)
                if (an_->dofs[d].ownerHandle == r.handle) {
                    auto& st = rig->dof[d];
                    st.locked = false, st.held = false, st.target = 0.0f;
                }
            if (wheel_.valid && wheel_.actor == r.actor) ReleaseWheel();
            // the hand the assistant posed - every movement it set back to the animation too
            if (def.side < 2 && AssistPoint(r, def.side)) {
                for (int d = 0; d < kDofCount; ++d)
                    if (assistDofs_.test(std::size_t(d))) {
                        auto& st = rig->dof[d];
                        st.locked = false, st.held = false, st.target = 0.0f;
                    }
                assistDofs_.reset(), assistOn_ = false, assistHeld_.reset();
            }
            // a hand, forearm or upper-arm point - that hand lets go of whoever it rests on too
            if (def.side < 2 && (r.handle == SH(def.side, hHand) || r.handle == SH(def.side, hForearm) || r.handle == SH(def.side, hUpperArm)))
                contactDrops.push_back({ r.actor, def.side });
            messages.push_back(def.name + " reset");
        }
    };
}
