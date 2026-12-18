// Fabulous Poser: the points drawn as part of the game's own UI - in a small Scaleform menu of the plugin's (an
// empty 1280x720 movie), with Scaleform's drawing API, the way TrueHUD draws its debug shapes.
//
// Why: an upscaler that hands the game a smaller stand-in swap chain (DLSS / FSR / frame generation proxies, e.g.
// Skyrim Upscaler) builds the picture on the screen on its own - points drawn over the stand-in in Present never show.
// The game's UI does show (the upscaler carries it over), and a menu of our own is shown or hidden by us alone.
//
// Each item (a point, the cursor) gets a clip of its own. Its look - glow, body, dark outline, white rim, centre dot -
// is drawn into the clip once, at a fixed size, and drawn again only when the look changes (hovered, locked, the far
// side of the body ...). Every frame each clip is only moved, scaled and faded (one call). Clips keep their look
// between frames: an item whose look a free clip already has takes that clip, and the clips' depths are swapped into
// the items' order (back to front: the far side, the near side, the one under the cursor, the cursor).
//
// The game side is the Api: CreateClip, Redraw, SwapDepths, Place, Hide. No game types in here: the movie is
// reached through the Api alone.
#pragma once

#include "Overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace SP
{
    // one shape of an item's look, in units of the item's radius (r = 1: the edge of its body)
    struct UiShape
    {
        enum Kind : std::uint8_t
        {
            kDisc,   // filled circle
            kRing    // circle line (width in item radii)
        };
        Kind          kind = kDisc;
        float         radius = 1.0f, width = 0.0f;
        std::uint32_t rgb = 0xFFFFFF;   // 0xRRGGBB
        float         alpha = 1.0f;     // 0..1
    };

    inline std::uint32_t PackRGB(const float* a_c)
    {
        auto c = [](float v) { return static_cast<std::uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return (c(a_c[0]) << 16) | (c(a_c[1]) << 8) | c(a_c[2]);
    }

    // an overlay item's look as shapes, back to front - the D3D overlay's (Overlay.hlsl) in flat layers: uv radius 1
    // there is 2 radii here (the quad reaches out to the end of the glow, the body ends at uv 0.5)
    inline void ItemShapes(const OverlayItem& a_it, std::vector<UiShape>& a_out)
    {
        a_out.clear();
        const std::uint32_t c = PackRGB(a_it.rgb);
        auto add = [&](UiShape::Kind k, float r, float w, std::uint32_t rgb, float a) {
            if (a > 0.004f && r > 0.0f) a_out.push_back({ k, r, w, rgb, std::min(1.0f, a) });
        };
        // the halo: falls off from the body's edge to twice its radius (the shader's (1 - smoothstep(0.3, 1, d))^2)
        if (a_it.glowA > 0.0f) {
            const float g = a_it.glowA * 0.55f;
            add(UiShape::kDisc, 1.65f, 0.0f, c, 0.16f * g);
            add(UiShape::kDisc, 1.35f, 0.0f, c, 0.30f * g);
            add(UiShape::kDisc, 1.12f, 0.0f, c, 0.45f * g);
        }
        add(UiShape::kDisc, 1.0f, 0.0f, c, a_it.coreA);   // the body (0.30 = 70% see-through)
        const float ringR = a_it.ringR * 2.0f, ringW = a_it.ringW * 2.0f;
        if (a_it.outlineA > 0.0f && ringR > 0.0f) add(UiShape::kRing, ringR, ringW * 2.8f, 0x000000, a_it.outlineA);   // dark outline (the cursor)
        if (a_it.ringA > 0.0f && ringR > 0.0f) add(UiShape::kRing, ringR, ringW, 0xFFFFFF, a_it.ringA);                  // white rim
        if (a_it.dotA > 0.0f) add(UiShape::kDisc, 0.32f, 0.0f, 0xFFFFFF, a_it.dotA);                                     // centre dot
    }

    // the look as one number (the same look = the same key; alphas to 1/1000, sizes to 1/1000 of a radius)
    inline std::uint64_t ShapesKey(const std::vector<UiShape>& a_shapes)
    {
        std::uint64_t h = 1469598103934665603ull;
        auto mix = [&](std::uint64_t v) {
            h ^= v;
            h *= 1099511628211ull;
        };
        mix(a_shapes.size());
        for (const auto& s : a_shapes) {
            mix(s.kind);
            mix(static_cast<std::uint64_t>(std::lround(s.radius * 1000.0f)));
            mix(static_cast<std::uint64_t>(std::lround(s.width * 1000.0f)));
            mix(s.rgb);
            mix(static_cast<std::uint64_t>(std::lround(s.alpha * 1000.0f)));
        }
        return h;
    }

    struct UiRect
    {
        float left = 0.0f, top = 0.0f, right = 1280.0f, bottom = 720.0f;
    };

    // what the menu draws: the overlay's items in the pixel space they were measured in
    struct UiFrame
    {
        OverlayFrame frame;
        float        width = 0.0f, height = 0.0f;   // that pixel space
        float        scale = 1.0f;                  // the ini's UiPointScale
    };

    // the clip's own size: a shape of radius 1 is drawn with this radius (stage units), the clip is scaled from it
    constexpr float kUiUnit = 100.0f;

    // an item's place on the movie's stage: the visible frame rectangle maps to the whole screen (as TrueHUD maps
    // the game camera's 0..1 screen position into it)
    struct UiPlace
    {
        float x = 0.0f, y = 0.0f, scalePct = 100.0f;
    };
    inline UiPlace ToStage(const OverlayItem& a_it, float a_w, float a_h, const UiRect& a_rect, float a_scale)
    {
        UiPlace     p;
        const float rw = a_rect.right - a_rect.left, rh = a_rect.bottom - a_rect.top;
        p.x = a_rect.left + (a_it.x / a_w) * rw;
        p.y = a_rect.top + (a_it.y / a_h) * rh;
        const float rStage = a_it.r * (rh / a_h) * a_scale;
        p.scalePct = rStage / kUiUnit * 100.0f;
        return p;
    }

    template <class Api>
    class UiCanvas
    {
    public:
        struct Stats
        {
            int created = 0, redrawn = 0, swapped = 0, placed = 0, hidden = 0;
        };

        // one frame: the items back to front; an empty frame (or fade 0) hides every clip
        void Update(Api& a_api, const UiFrame& a_f, const UiRect& a_rect, Stats* a_stats = nullptr)
        {
            Stats st;
            const auto& items = a_f.frame.items;
            const bool  show = !items.empty() && a_f.frame.fade > 0.0f && a_f.width > 0.0f && a_f.height > 0.0f;
            const std::size_t n = show ? items.size() : 0;
            // the looks wanted
            want_.resize(n);
            for (std::size_t i = 0; i < n; ++i) {
                ItemShapes(items[i], want_[i].shapes);
                want_[i].key = ShapesKey(want_[i].shapes);
                want_[i].clip = -1;
            }
            // 1. the clips that have the look already
            for (auto& c : clips_) c.taken = false;
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t k = 0; k < clips_.size(); ++k)
                    if (!clips_[k].taken && clips_[k].key == want_[i].key && clips_[k].drawn) {
                        clips_[k].taken = true;
                        want_[i].clip = int(k);
                        break;
                    }
            // 2. the rest: a new clip while there are fewer than the items + kSpare (free clips keep their looks for
            // later - the cursor going back and forth over points finds its looks again), else the free clip used
            // longest ago, drawn again
            for (std::size_t i = 0; i < n; ++i) {
                if (want_[i].clip >= 0) continue;
                int k = -1;
                if (clips_.size() >= n + kSpare)
                    for (std::size_t j = 0; j < clips_.size(); ++j)
                        if (!clips_[j].taken && (k < 0 || clips_[j].used < clips_[std::size_t(k)].used)) k = int(j);
                if (k < 0) {
                    k = int(clips_.size());
                    const int depth = k + 1;
                    if (!a_api.CreateClip(k, depth)) break;   // (the movie refused: the rest stay undrawn this frame)
                    clips_.push_back(Clip{});
                    clips_[k].depth = depth;
                    depthClip_.resize(std::size_t(depth) + 1, -1);
                    depthClip_[depth] = k;
                    ++st.created;
                }
                clips_[k].taken = true;
                a_api.Redraw(k, want_[i].shapes);
                clips_[k].key = want_[i].key, clips_[k].drawn = true;
                want_[i].clip = k;
                ++st.redrawn;
            }
            // 3. depths in the items' order: the i-th item's clip at depth i + 1
            for (std::size_t i = 0; i < n; ++i) {
                const int k = want_[i].clip;
                if (k < 0) continue;
                const int d = int(i) + 1;
                if (clips_[k].depth == d) continue;
                const int other = depthClip_[d];   // (every depth 1..clips is held by one clip)
                a_api.SwapDepths(k, d);
                const int old = clips_[k].depth;
                clips_[k].depth = d, depthClip_[d] = k;
                if (other >= 0) clips_[other].depth = old;
                depthClip_[old] = other;
                ++st.swapped;
            }
            // 4. every item placed (position, size, fade); the clips left over hidden
            ++frameNo_;
            for (std::size_t i = 0; i < n; ++i) {
                const int k = want_[i].clip;
                if (k < 0) continue;
                const UiPlace p = ToStage(items[i], a_f.width, a_f.height, a_rect, a_f.scale);
                a_api.Place(k, p.x, p.y, p.scalePct, a_f.frame.fade * 100.0f);
                clips_[k].visible = true;
                clips_[k].used = frameNo_;
                ++st.placed;
            }
            for (std::size_t k = 0; k < clips_.size(); ++k)
                if (!clips_[k].taken && clips_[k].visible) {
                    a_api.Hide(int(k));
                    clips_[k].visible = false;
                    ++st.hidden;
                }
            if (a_stats) *a_stats = st;
        }

        // the movie was made anew (its clips are gone)
        void Reset()
        {
            clips_.clear();
            depthClip_.clear();
        }
        std::size_t Clips() const { return clips_.size(); }
        int         DepthOf(int a_clip) const { return clips_[std::size_t(a_clip)].depth; }
        bool        Visible(int a_clip) const { return clips_[std::size_t(a_clip)].visible; }
        std::uint64_t KeyOf(int a_clip) const { return clips_[std::size_t(a_clip)].key; }

        static constexpr std::size_t kSpare = 24;   // hidden clips kept with their looks, beyond the items shown

    private:
        struct Clip
        {
            std::uint64_t key = 0, used = 0;   // its look; the frame it was last shown
            int           depth = 0;
            bool          drawn = false, taken = false, visible = false;
        };
        struct Want
        {
            std::vector<UiShape> shapes;
            std::uint64_t        key = 0;
            int                  clip = -1;
        };
        std::vector<Clip> clips_;
        std::vector<int>  depthClip_;   // depth -> clip (depth 0 unused)
        std::vector<Want> want_;
        std::uint64_t     frameNo_ = 0;
    };
}
