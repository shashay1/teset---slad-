// What the poser (src\poser\main.cpp, Fabulous Poser's code) and the touch session (src\Touch.cpp) ask of each other.
#pragma once

#include <cstdint>

namespace SKSE
{
    class LoadInterface;
}

namespace Bridge
{
    // ---- answered by the touch session (Touch.cpp), asked by the poser
    void TouchFrame();                  // once a frame on the main thread (the poser's frame hook)
    void TouchMessage(std::uint32_t a_type);   // SKSE's messages (the plugin has one listener: the poser's)
    bool TouchActive();                 // a touch session is on (the player counts as in a scene)
    bool TouchHas(std::uint32_t a_id);  // this actor is in it
    bool PoseMode();                    // its pose mode: the poser's points are up without the show key

    struct BreastAsk
    {
        float lift = 0.0f, side = 0.0f, twist = 0.0f;   // -1 .. 1 of each movement's range
    };
    bool BreastWanted(int a_side, BreastAsk& a_out);   // the hand is on that breast (0 left, 1 right) right now
    // her head: chin up + / down -, a turn, a tilt (-1 .. 1 of each range); false = left to the animation
    bool HeadWanted(float a_out[3]);
    // TKL gaze (2026-11-19): she looks toward the camera - her neck a small share of the way (at most neckDeg from where
    // her head was when it began), her eyes the rest (radians at most, signs for the facegen's axes). false = not now
    struct GazeAsk
    {
        float neckDeg = 6.0f, share = 0.3f, eyeH = 0.4f, eyeV = 0.25f, signH = 1.0f, signV = 1.0f, eyeRate = 8.0f;
        bool  debug = false;
    };
    bool GazeWanted(GazeAsk& a_out);
    // her whole body turned about her pelvis, degrees: forward / back, sideways, about her up (a_out may be null); false = not at all
    bool BodyTilt(float a_out[3]);
    // the pose mode's whole body point let go: what it set goes into the session's tilt (degrees)
    void TiltAdd(const float a_add[3]);
    void TouchMouse(float a_dx, float a_dy);
    bool TouchDragFree();   // TKL: a part held with the panel's focus let go: the hook keeps every input event from the game
    void TouchDragButton(int a_device, int a_id, bool a_pressed, bool a_fresh);   // ... and tells the session its buttons   // TKL: the mouse's raw travel (the input hook), for the touch session's drags
    void TiltZero();         // TKL: her whole-body point was reset: the session's turn goes too
    bool TakePoseReset();    // TKL: the touch panel's pose reset asked (once): every direct pose lets go
    // the player's hand reaches for the spot under the page's cursor (0 .. 1 of the screen); a_side 0 left, 1 right
    bool ReachWanted(float& a_x, float& a_y, int& a_side);

    // an input event as the poser's hook reads it; true = taken out of the game's input
    // (the session's start click in a dialogue, the pose mode's Esc / Tab)
    bool InputSeen(bool a_move, int a_device, int a_id, bool a_fresh, bool a_panelOpen);

    // ---- answered by the poser, asked by the plugin's entry / the touch session
    bool PoserLoad(const SKSE::LoadInterface* a_skse);
    void PoserScene(bool a_start, std::uint32_t a_player, std::uint32_t a_partner);
    bool PoserReady();
    // her skin as it is drawn this frame (the poser's Surface.h; main thread, after the poser's frame): the first skin under a
    // point of the screen (0 .. 1) around a seed / the outermost skin along a line - the spot and its outward normal
    bool SkinUnder(std::uint32_t a_actor, float a_x, float a_y, const float a_seed[3], float a_reach, float a_point[3], float a_normal[3]);
    bool SkinOutermost(std::uint32_t a_actor, const float a_from[3], const float a_dir[3], float a_reach, float a_point[3], float a_normal[3]);
    bool SkinNearest(std::uint32_t a_actor, const float a_at[3], float a_reach, float a_point[3], float a_normal[3]);   // the skin nearest a point
    // a_count points (x, y, z each): how far the nearest of them is outside her skin (- = inside her)
    bool SkinClear(std::uint32_t a_actor, const float* a_points, int a_count, float& a_least);
    bool SkinDepths(std::uint32_t a_actor, const float* a_points, int a_count, float* a_each);   // ... each point's own (1e9: no skin near)
    void SkinStale(std::uint32_t a_actor);   // her shape changed (a morph): read her skin again now
    void PoserFrameHookWanted();
}
