// Fabulous Poser: how the points look - a colour per body area, glowing and 70% transparent; a white rim and a
// bigger, brighter body when the cursor is on one or it's being dragged; a white centre dot when it's locked; dimmer
// and smaller when its skin faces away from the camera; the cursor a white ring with a dark outline and a dot.
// A hand resting on someone - two white rings round its point.
#pragma once

#include "Interaction.h"
#include "Overlay.h"

namespace SP
{
    struct Style
    {
        float colors[int(Category::kCount)][3] = {
            { 0.30f, 0.85f, 1.00f },   // head   - cyan
            { 1.00f, 0.84f, 0.30f },   // torso  - gold
            { 1.00f, 0.45f, 0.78f },   // breast - pink
            { 0.40f, 1.00f, 0.50f },   // arm    - green
            { 0.80f, 1.00f, 0.35f },   // hand   - lime
            { 1.00f, 0.58f, 0.22f },   // leg    - orange
            { 0.78f, 0.50f, 1.00f },   // foot   - violet
            { 1.00f, 0.30f, 0.30f },   // hips   - red (the kneel - its own colour on the player too)
        };
        float player[3] = { 0.40f, 0.62f, 1.00f };   // the player's own points (all of them; the kneel keeps its red) - blue
        float opacity = 0.30f;                       // a point's body: 70% transparent
        float glow = 0.32f;
        float size = 1.0f;
        float cursorSize = 1.0f;
    };

    // the cursor's look at a_at - the points' cursor and the panel's (Panel.h) alike; a little smaller while a
    // point is dragged
    inline OverlayItem CursorItem(const V2& a_at, float a_screenH, const Style& a_st, bool a_dragging)
    {
        OverlayItem cur;
        cur.x = a_at.x, cur.y = a_at.y;
        cur.r = 0.0065f * a_screenH * a_st.cursorSize * (a_dragging ? 0.8f : 1.0f);
        cur.rgb[0] = cur.rgb[1] = cur.rgb[2] = 1.0f;
        cur.coreA = 0.0f, cur.glowA = 0.12f;
        cur.ringR = 0.45f, cur.ringA = 0.95f, cur.ringW = 0.11f, cur.outlineA = 0.55f;
        cur.dotA = 0.9f;
        return cur;
    }

    inline void BuildOverlay(const std::vector<ScreenPoint>& a_points, const V2& a_cursor, bool a_cursorOn, bool a_dragging, float a_fade, float a_screenH,
        const Style& a_st, OverlayFrame& a_out)
    {
        a_out.items.clear();
        a_out.fade = a_fade;
        auto add = [&](const ScreenPoint& p) {
            OverlayItem it;
            it.x = p.pos.x, it.y = p.pos.y;
            it.r = p.radius;
            const float* c = p.player && p.cat != Category::kHips ? a_st.player : a_st.colors[int(p.cat)];
            it.rgb[0] = c[0], it.rgb[1] = c[1], it.rgb[2] = c[2];
            it.coreA = a_st.opacity, it.glowA = a_st.glow;
            if (!p.front) it.coreA *= 0.4f, it.glowA *= 0.3f, it.r *= 0.85f;
            if (p.hovered || p.dragged) {
                it.r *= p.dragged ? 1.25f : 1.3f;
                it.coreA = std::min(0.75f, std::max(it.coreA, a_st.opacity * (p.dragged ? 2.5f : 2.1f)));
                it.glowA = std::min(0.7f, a_st.glow * 1.7f);
                it.ringR = 0.5f, it.ringA = p.dragged ? 1.0f : 0.9f, it.ringW = 0.07f;
            } else if (p.locked) {
                it.ringR = 0.5f, it.ringA = 0.45f, it.ringW = 0.05f;
            }
            if (p.locked) it.dotA = 0.85f;
            // a hand resting on someone (ScreenPoint.placed) - a double ring: its rim, at least as bright as a
            // locked point's, and a second ring outside it (one more item: a ring alone)
            if (p.placed && it.ringA < (p.front ? 0.6f : 0.35f)) it.ringR = 0.5f, it.ringA = p.front ? 0.6f : 0.35f, it.ringW = std::max(it.ringW, 0.05f);
            a_out.items.push_back(it);
            if (p.placed) {
                OverlayItem o = it;
                o.coreA = o.glowA = o.dotA = o.outlineA = 0.0f;
                o.ringR = 0.74f, o.ringA = p.front ? 0.7f : 0.35f, o.ringW = 0.05f;
                a_out.items.push_back(o);
            }
        };
        // back first, then front, then the one under the cursor / being dragged, then the cursor
        for (auto& p : a_points)
            if (!p.front && !p.hovered && !p.dragged) add(p);
        for (auto& p : a_points)
            if (p.front && !p.hovered && !p.dragged) add(p);
        for (auto& p : a_points)
            if (p.hovered || p.dragged) add(p);
        if (a_cursorOn) a_out.items.push_back(CursorItem(a_cursor, a_screenH, a_st, a_dragging));
    }
}
