// Fabulous Poser: small vector / rotation math, the same conventions as the engine's NiMatrix3 (row-major
// m[row][col], column vectors: v' = M * v; a node's world rotation = parent world * local). Header-only and free of
// game types, so the exact code the plugin runs also runs outside the game.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace SP
{
    constexpr float kPi = 3.14159265358979f;
    constexpr float Deg(float a_deg) { return a_deg * kPi / 180.0f; }
    constexpr float ToDeg(float a_rad) { return a_rad * 180.0f / kPi; }

    struct V3
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;

        constexpr V3 operator+(const V3& o) const { return { x + o.x, y + o.y, z + o.z }; }
        constexpr V3 operator-(const V3& o) const { return { x - o.x, y - o.y, z - o.z }; }
        constexpr V3 operator-() const { return { -x, -y, -z }; }
        constexpr V3 operator*(float s) const { return { x * s, y * s, z * s }; }
        V3&          operator+=(const V3& o) { return x += o.x, y += o.y, z += o.z, *this; }
        V3&          operator-=(const V3& o) { return x -= o.x, y -= o.y, z -= o.z, *this; }
    };

    constexpr float Dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    constexpr V3    Cross(const V3& a, const V3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline float    Len(const V3& v) { return std::sqrt(Dot(v, v)); }
    inline V3       Norm(const V3& v, const V3& a_fallback = { 0.0f, 0.0f, 0.0f })
    {
        const float l = Len(v);
        return l > 1e-8f ? v * (1.0f / l) : a_fallback;
    }
    inline bool Finite(const V3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

    struct M3
    {
        float m[3][3]{ { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };

        static M3 FromCols(const V3& a, const V3& b, const V3& c)
        {
            M3 r;
            r.m[0][0] = a.x, r.m[1][0] = a.y, r.m[2][0] = a.z;
            r.m[0][1] = b.x, r.m[1][1] = b.y, r.m[2][1] = b.z;
            r.m[0][2] = c.x, r.m[1][2] = c.y, r.m[2][2] = c.z;
            return r;
        }
        V3 Col(int c) const { return { m[0][c], m[1][c], m[2][c] }; }
        V3 operator*(const V3& v) const
        {
            return { m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z };
        }
        M3 operator*(const M3& o) const
        {
            M3 r;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][0] * o.m[0][j] + m[i][1] * o.m[1][j] + m[i][2] * o.m[2][j];
            return r;
        }
        M3 T() const
        {
            M3 r;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) r.m[i][j] = m[j][i];
            return r;
        }
        V3 TMul(const V3& v) const   // T() * v
        {
            return { m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z, m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z,
                m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z };
        }
        bool IsIdentity(float a_eps = 1e-7f) const
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    if (std::fabs(m[i][j] - (i == j ? 1.0f : 0.0f)) > a_eps) return false;
            return true;
        }
        bool Finite() const
        {
            for (auto& r : m)
                for (float v : r)
                    if (!std::isfinite(v)) return false;
            return true;
        }
        bool SameBits(const M3& o) const   // exact equality (stale-pose detection: nothing rewrote what we wrote)
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    if (m[i][j] != o.m[i][j]) return false;
            return true;
        }
    };

    // right-hand rotation by a_rad about the unit axis k (Rodrigues)
    inline M3 AxisAngle(const V3& a_k, float a_rad)
    {
        const V3    k = Norm(a_k, { 0.0f, 0.0f, 1.0f });
        const float c = std::cos(a_rad), s = std::sin(a_rad), t = 1.0f - c;
        M3          r;
        r.m[0][0] = c + k.x * k.x * t;
        r.m[0][1] = k.x * k.y * t - k.z * s;
        r.m[0][2] = k.x * k.z * t + k.y * s;
        r.m[1][0] = k.y * k.x * t + k.z * s;
        r.m[1][1] = c + k.y * k.y * t;
        r.m[1][2] = k.y * k.z * t - k.x * s;
        r.m[2][0] = k.z * k.x * t - k.y * s;
        r.m[2][1] = k.z * k.y * t + k.x * s;
        r.m[2][2] = c + k.z * k.z * t;
        return r;
    }

    // Gram-Schmidt on the columns (keeps column 2 = the bone axis of XPMSE limbs most exact)
    inline M3 Orthonormalize(const M3& a)
    {
        const V3 z = Norm(a.Col(2), { 0.0f, 0.0f, 1.0f });
        V3       x = a.Col(0);
        x = Norm(x - z * Dot(x, z), { 1.0f, 0.0f, 0.0f });
        const V3 y = Cross(z, x);
        return M3::FromCols(x, y, z);
    }

    // how far a matrix is from a rotation: the largest |c_i . c_j - (i == j)| over its columns (a NaN counts as huge)
    inline float OrthoError(const M3& a)
    {
        float worst = 0.0f;
        for (int i = 0; i < 3; ++i)
            for (int j = i; j < 3; ++j) {
                const float e = std::fabs(Dot(a.Col(i), a.Col(j)) - (i == j ? 1.0f : 0.0f));
                if (!(e <= worst)) worst = std::isfinite(e) ? e : 3e38f;
            }
        return worst;
    }

    // angle (radians, -pi..pi) about the axis a_axis from a_from to a_to, both seen in the plane perpendicular to the
    // axis; a_reliable (0..1) tells how far both vectors are from lying along the axis (0 = the angle means nothing)
    inline float SignedAngle(const V3& a_from, const V3& a_to, const V3& a_axis, float* a_reliable = nullptr)
    {
        const V3    n = Norm(a_axis, { 0.0f, 0.0f, 1.0f });
        const V3    f = a_from - n * Dot(a_from, n);
        const V3    t = a_to - n * Dot(a_to, n);
        const float lf = Len(f), lt = Len(t);
        const float nf = Len(a_from), nt = Len(a_to);
        if (a_reliable) *a_reliable = (nf > 1e-6f && nt > 1e-6f) ? std::min(lf / nf, lt / nt) : 0.0f;
        if (lf < 1e-6f || lt < 1e-6f) return 0.0f;
        return std::atan2(Dot(Cross(f, t), n), Dot(f, t));
    }

    inline float Smoothstep(float a_e0, float a_e1, float a_x)
    {
        const float t = std::clamp((a_x - a_e0) / (a_e1 - a_e0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // angle of a rotation matrix (0..pi); atan2 of the skew part keeps small angles exact (acos of the trace can't
    // tell anything under ~0.04 deg apart in float)
    inline float RotationAngle(const M3& r)
    {
        const float c = (r.m[0][0] + r.m[1][1] + r.m[2][2] - 1.0f) * 0.5f;
        const V3    k{ r.m[2][1] - r.m[1][2], r.m[0][2] - r.m[2][0], r.m[1][0] - r.m[0][1] };
        return std::atan2(Len(k) * 0.5f, c);
    }

    struct V2
    {
        float x = 0.0f, y = 0.0f;
        constexpr V2 operator+(const V2& o) const { return { x + o.x, y + o.y }; }
        constexpr V2 operator-(const V2& o) const { return { x - o.x, y - o.y }; }
        constexpr V2 operator*(float s) const { return { x * s, y * s }; }
    };
    constexpr float Dot(const V2& a, const V2& b) { return a.x * b.x + a.y * b.y; }
    inline float    Len(const V2& v) { return std::sqrt(Dot(v, v)); }
    inline V2       Norm(const V2& v, const V2& a_fallback = { 0.0f, -1.0f })
    {
        const float l = Len(v);
        return l > 1e-8f ? v * (1.0f / l) : a_fallback;
    }
}
