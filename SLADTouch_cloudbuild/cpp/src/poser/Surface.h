// Fabulous Poser: the skin probe - what a skinned shape's own vertex data holds, read straight from the bytes the
// engine keeps for it and the 64-bit vertex descriptor that says how they are laid out. It only reads and reports (one
// log line per shape): nothing is written anywhere, nothing is drawn. No game types in here: it works on the bytes and
// the descriptor it is handed alone, whatever shape they came from.
//
// The descriptor (BSGraphics::VertexDesc):
//   bits  0- 3   the vertex size / 4 (the stride)
//   bits  4-43   the offset / 4 of attribute a in nibble a + 1 (a = position, uv, uv2, normal, tangent, colour, skinning,
//                land data, eye data, instance data - the engine's order)
//   bits 44-55   flags: attribute a present at bit 44 + a; bit 54 the full-precision flag
// Positions: the engine's own size of a layout (LayoutSize = VertexDesc::GetSize) counts 16 bytes for a position (3
// floats + the bitangent's x). A vertex whose stride is that size holds full-precision positions; 8 bytes less, half
// precision (3 halves + the bitangent's x). Skinned shapes keep full-precision positions without setting the
// full-precision flag, so the flag is never trusted: the sizes decide. A layout that fits neither, holds land or instance
// data, or has an attribute past the end of the vertex or over another one is reported and never read.
// Skinning: 4 half-precision weights, then 4 bytes of bone indices. The indices are the skin instance's own (an index
// into its bone list, the same in every partition), not a partition's palette.
// A dynamic shape (a FaceGen head) keeps its positions apart, 4 floats per vertex in its dynamic data (copied under that
// shape's lock); its partition's vertex data then has no positions, only uvs and the skinning.
//
// Every read is bounded by the vertex count it is given: vertex v's bytes are [v * stride, (v + 1) * stride). Nothing is
// cached: a descriptor and its data are read together, every time - another plugin may swap a shape's vertex data for a
// copy with another layout and back while it runs.
#pragma once

#include "PoseMath.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <emmintrin.h>   // SSE2 (every x64 CPU): Skin's matrices four lanes at a time, the very arithmetic of the plain code

namespace SP::Surface
{
    // ------------------------------------------------------------------------------------------------ the descriptor
    // vertex attributes, in the engine's order (BSGraphics::Vertex::Attribute)
    enum Attribute : int
    {
        kPosition = 0,
        kUV,
        kUV2,
        kNormal,
        kTangent,   // the engine's "binormal"
        kColour,
        kSkinning,
        kLandData,
        kEyeData,
        kInstanceData,
        kAttributeCount
    };

    inline constexpr std::uint32_t kFullPrecisionFlag = 0x400;   // flag bit 10 (descriptor bit 54): never trusted, see above

    inline constexpr std::uint32_t Nibble(std::uint64_t a_desc, int a_index) { return static_cast<std::uint32_t>(a_desc >> (4 * a_index)) & 0xF; }
    inline constexpr std::uint32_t StrideOf(std::uint64_t a_desc) { return Nibble(a_desc, 0) * 4; }
    inline constexpr std::uint32_t FlagsOf(std::uint64_t a_desc) { return static_cast<std::uint32_t>(a_desc >> 44) & 0xFFF; }
    inline constexpr bool          HasAttribute(std::uint64_t a_desc, int a_attribute)
    {
        return a_attribute >= 0 && a_attribute < kAttributeCount && ((FlagsOf(a_desc) >> a_attribute) & 1) != 0;
    }
    // the byte offset of an attribute in the vertex (meaningful only when it is there)
    inline constexpr std::uint32_t OffsetOf(std::uint64_t a_desc, int a_attribute)
    {
        return a_attribute >= 0 && a_attribute < kAttributeCount ? Nibble(a_desc, a_attribute + 1) * 4 : 0;
    }

    // the engine's size of a layout, exactly as BSGraphics::VertexDesc::GetSize counts it: a position 16 bytes, a tangent
    // only with a normal, land and instance data nothing
    inline constexpr std::uint32_t LayoutSize(std::uint64_t a_desc)
    {
        const std::uint32_t f = FlagsOf(a_desc);
        std::uint32_t       n = 0;
        if (f & (1u << kPosition)) n += 16;
        if (f & (1u << kUV)) n += 4;
        if (f & (1u << kUV2)) n += 4;
        if (f & (1u << kNormal)) {
            n += 4;
            if (f & (1u << kTangent)) n += 4;
        }
        if (f & (1u << kColour)) n += 4;
        if (f & (1u << kSkinning)) n += 12;
        if (f & (1u << kEyeData)) n += 4;
        return n;
    }

    enum class Positions : std::uint8_t
    {
        kNone,   // none in this data (a dynamic shape's are in its dynamic data)
        kFull,   // 3 floats (+ the bitangent's x)
        kHalf    // 3 halves (+ the bitangent's x)
    };

    // the bytes an attribute takes in a vertex (0: one this never reads - land / instance data)
    inline constexpr std::uint32_t AttributeBytes(int a_attribute, Positions a_positions)
    {
        switch (a_attribute) {
        case kPosition:
            return a_positions == Positions::kHalf ? 8u : 16u;
        case kSkinning:
            return 12u;
        case kUV:
        case kUV2:
        case kNormal:
        case kTangent:
        case kColour:
        case kEyeData:
            return 4u;
        default:
            return 0u;
        }
    }

    struct VertexLayout
    {
        std::uint64_t desc = 0;     // the descriptor it was decoded from (0: a dynamic shape's dynamic data)
        std::uint32_t stride = 0;   // bytes per vertex
        std::uint32_t size = 0;     // LayoutSize(desc)
        std::uint32_t flags = 0;    // the 12 flag bits
        Positions     positions = Positions::kNone;
        std::int32_t  offset[kAttributeCount]{ -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };   // byte offset of each attribute there, -1 absent
        const char*   problem = "not decoded";   // nullptr: a layout this reads; else why not

        bool Ok() const { return problem == nullptr; }
        bool Has(int a_attribute) const { return a_attribute >= 0 && a_attribute < kAttributeCount && offset[a_attribute] >= 0; }
    };

    // a partition's vertex data: its descriptor -> where everything is, and whether it can be read
    inline VertexLayout DecodeLayout(std::uint64_t a_desc)
    {
        VertexLayout l;
        l.desc = a_desc;
        l.stride = StrideOf(a_desc);
        l.size = LayoutSize(a_desc);
        l.flags = FlagsOf(a_desc);
        for (int a = 0; a < kAttributeCount; ++a)
            if (HasAttribute(a_desc, a)) l.offset[a] = static_cast<std::int32_t>(OffsetOf(a_desc, a));
        if (l.stride == 0) {
            l.problem = "no vertex size";
            return l;
        }
        if (l.Has(kLandData) || l.Has(kInstanceData)) {
            l.problem = "land or instance data";
            return l;
        }
        if (l.Has(kPosition)) {
            if (l.stride == l.size) l.positions = Positions::kFull;
            else if (l.stride + 8 == l.size) l.positions = Positions::kHalf;
            else {
                l.problem = "a vertex size that fits neither full nor half precision positions";
                return l;
            }
        } else if (l.stride != l.size) {
            l.problem = "a vertex size that isn't the layout's";
            return l;
        }
        for (int a = 0; a < kAttributeCount; ++a) {
            if (!l.Has(a)) continue;
            const std::uint32_t at = static_cast<std::uint32_t>(l.offset[a]), end = at + AttributeBytes(a, l.positions);
            if (end > l.stride) {
                l.problem = "an attribute past the end of the vertex";
                return l;
            }
            for (int b = a + 1; b < kAttributeCount; ++b) {
                if (!l.Has(b)) continue;
                const std::uint32_t bt = static_cast<std::uint32_t>(l.offset[b]), bend = bt + AttributeBytes(b, l.positions);
                if (at < bend && bt < end) {
                    l.problem = "attributes over one another";
                    return l;
                }
            }
        }
        l.problem = nullptr;
        return l;
    }

    // a dynamic shape's dynamic data (BSDynamicTriShape): a_dataSize bytes for a_vertices vertices, each starting with its
    // position as 3 floats (the engine keeps 4: x, y, z, w)
    inline VertexLayout DynamicLayout(std::uint32_t a_dataSize, std::uint32_t a_vertices)
    {
        VertexLayout l;
        l.flags = 1u << kPosition;
        if (a_vertices == 0) {
            l.problem = "no vertices";
            return l;
        }
        l.stride = a_dataSize / a_vertices;
        l.size = l.stride;
        if (l.stride < 12 || l.stride % 4 != 0) {
            l.problem = "dynamic data too small for its vertices";
            return l;
        }
        l.positions = Positions::kFull;
        l.offset[kPosition] = 0;
        l.problem = nullptr;
        return l;
    }

    // ------------------------------------------------------------------------------------------------ reading vertices
    // IEEE half -> float, exact for every one of the 65536 values (infinities and NaNs stay what they are)
    inline float HalfToFloat(std::uint16_t a_h)
    {
        const std::uint32_t sign = static_cast<std::uint32_t>(a_h & 0x8000u) << 16;
        const std::uint32_t exp = (a_h >> 10) & 0x1Fu;
        std::uint32_t       man = a_h & 0x3FFu;
        std::uint32_t       bits;
        if (exp == 0x1F) bits = sign | 0x7F800000u | (man << 13);
        else if (exp != 0) bits = sign | ((exp + 112u) << 23) | (man << 13);
        else if (man == 0) bits = sign;
        else {   // a subnormal half is a normal float
            std::uint32_t e = 113;
            while ((man & 0x400u) == 0) {
                man <<= 1;
                --e;
            }
            bits = sign | (e << 23) | ((man & 0x3FFu) << 13);
        }
        return std::bit_cast<float>(bits);
    }

    // vertex a_v of a_count vertices at a_data (a_count * stride bytes): the address of its attribute, or nullptr when the
    // layout can't be read, hasn't that attribute, or a_v is past the end
    inline const std::uint8_t* AttributeAt(const std::uint8_t* a_data, std::uint32_t a_count, const VertexLayout& a_layout, std::uint32_t a_v, int a_attribute)
    {
        if (!a_data || !a_layout.Ok() || a_v >= a_count || !a_layout.Has(a_attribute)) return nullptr;
        return a_data + static_cast<std::size_t>(a_v) * a_layout.stride + static_cast<std::uint32_t>(a_layout.offset[a_attribute]);
    }

    // its position (skin space, as stored); false when there is none to read (a_out is left alone)
    inline bool ReadPosition(const std::uint8_t* a_data, std::uint32_t a_count, const VertexLayout& a_layout, std::uint32_t a_v, V3& a_out)
    {
        if (a_layout.positions == Positions::kNone) return false;
        const std::uint8_t* p = AttributeAt(a_data, a_count, a_layout, a_v, kPosition);
        if (!p) return false;
        if (a_layout.positions == Positions::kFull) {
            float f[3];
            std::memcpy(f, p, sizeof(f));
            a_out = { f[0], f[1], f[2] };
        } else {
            std::uint16_t h[3];
            std::memcpy(h, p, sizeof(h));
            a_out = { HalfToFloat(h[0]), HalfToFloat(h[1]), HalfToFloat(h[2]) };
        }
        return true;
    }

    struct VertexSkin
    {
        float        weight[4]{};
        std::uint8_t bone[4]{};   // into the skin instance's bone list
    };

    // its 4 weights and bone indices; false when the layout has no skinning (a_out is left alone)
    inline bool ReadSkin(const std::uint8_t* a_data, std::uint32_t a_count, const VertexLayout& a_layout, std::uint32_t a_v, VertexSkin& a_out)
    {
        const std::uint8_t* p = AttributeAt(a_data, a_count, a_layout, a_v, kSkinning);
        if (!p) return false;
        std::uint16_t h[4];
        std::memcpy(h, p, sizeof(h));
        for (int j = 0; j < 4; ++j) a_out.weight[j] = HalfToFloat(h[j]);
        std::memcpy(a_out.bone, p + 8, 4);
        return true;
    }

    // ------------------------------------------------------------------------------------------------ the checks
    inline constexpr float kWeightTolerance = 1e-3f;   // |sum of a vertex's weights - 1| a skin may have (half precision)

    struct WeightStats
    {
        bool          read = false;      // the layout has skinning and every vertex was read
        std::uint32_t vertices = 0;
        std::uint32_t unweighted = 0;    // no weight above 0
        std::uint32_t pastBones = 0;     // a weight above 0 on an index that isn't below the bone count
        std::uint32_t badWeights = 0;    // a negative or non-finite weight
        std::uint32_t offSum = 0;        // weighted vertices whose sum is off 1 by more than the tolerance
        float         maxSumError = 0.0f;   // max |sum - 1| over the weighted vertices
        int           maxInfluences = 0;    // most weights above 0 on one vertex
        int           maxIndex = -1;        // the largest index with a weight above 0

        bool Ok() const { return read && unweighted == 0 && pastBones == 0 && badWeights == 0 && offSum == 0; }
    };

    // every vertex's weights: do they sum to 1, does each weighted index name one of the skin's a_bones bones
    inline WeightStats WeightCheck(const std::uint8_t* a_data, std::uint32_t a_count, const VertexLayout& a_layout, std::uint32_t a_bones,
        float a_tolerance = kWeightTolerance)
    {
        WeightStats s;
        if (!a_data || !a_layout.Ok() || !a_layout.Has(kSkinning)) return s;
        for (std::uint32_t v = 0; v < a_count; ++v) {
            VertexSkin k;
            if (!ReadSkin(a_data, a_count, a_layout, v, k)) return s;
            ++s.vertices;
            float sum = 0.0f;
            int   infl = 0;
            bool  bad = false;
            for (int j = 0; j < 4; ++j) {
                const float w = k.weight[j];
                if (!std::isfinite(w) || w < 0.0f) {
                    bad = true;
                    continue;
                }
                sum += w;
                if (w <= 0.0f) continue;
                ++infl;
                s.maxIndex = (std::max)(s.maxIndex, static_cast<int>(k.bone[j]));
                if (k.bone[j] >= a_bones) ++s.pastBones;
            }
            s.badWeights += bad ? 1u : 0u;
            s.maxInfluences = (std::max)(s.maxInfluences, infl);
            if (infl == 0) {
                ++s.unweighted;
                continue;
            }
            const float err = std::fabs(sum - 1.0f);
            s.maxSumError = (std::max)(s.maxSumError, err);
            if (err > a_tolerance) ++s.offSum;
        }
        s.read = true;
        return s;
    }

    inline constexpr std::uint64_t kFnvBasis = 0xCBF29CE484222325ull, kFnvPrime = 0x100000001B3ull;
    inline std::uint64_t           Fnv1a(const void* a_bytes, std::size_t a_n, std::uint64_t a_hash = kFnvBasis)
    {
        const auto* b = static_cast<const std::uint8_t*>(a_bytes);
        for (std::size_t i = 0; i < a_n; ++i) a_hash = (a_hash ^ b[i]) * kFnvPrime;
        return a_hash;
    }

    struct RestStats
    {
        bool          read = false;   // the layout has positions and every vertex was read
        std::uint32_t vertices = 0, nonFinite = 0;
        V3            lo{}, hi{};     // the box around the finite positions
        std::uint64_t hash = kFnvBasis;   // FNV-1a of every position as read (x, y, z: 3 floats, 12 bytes per vertex)

        V3 Extent() const { return vertices > nonFinite ? hi - lo : V3{}; }
    };

    // the rest positions as stored: their box and a hash of them. The same mesh read from its file gives the same hash;
    // any change to a position (a body morph written into the data) gives another
    inline RestStats RestStatsOf(const std::uint8_t* a_data, std::uint32_t a_count, const VertexLayout& a_layout)
    {
        RestStats s;
        if (!a_data || !a_layout.Ok() || a_layout.positions == Positions::kNone) return s;
        bool first = true;
        for (std::uint32_t v = 0; v < a_count; ++v) {
            V3 p;
            if (!ReadPosition(a_data, a_count, a_layout, v, p)) return s;
            ++s.vertices;
            const float xyz[3] = { p.x, p.y, p.z };
            s.hash = Fnv1a(xyz, sizeof(xyz), s.hash);
            if (!Finite(p)) {
                ++s.nonFinite;
                continue;
            }
            if (first) s.lo = s.hi = p, first = false;
            s.lo = { (std::min)(s.lo.x, p.x), (std::min)(s.lo.y, p.y), (std::min)(s.lo.z, p.z) };
            s.hi = { (std::max)(s.hi.x, p.x), (std::max)(s.hi.y, p.y), (std::max)(s.hi.z, p.z) };
        }
        s.read = true;
        return s;
    }

    struct TriangleStats
    {
        std::uint32_t triangles = 0;
        std::uint32_t pastVertices = 0;   // a triangle with an index that isn't below the vertex count
        std::uint32_t degenerate = 0;     // two corners the same vertex
        std::uint32_t maxIndex = 0;
        std::uint32_t lists = 0;          // index lists read (partitions with triangles)
        std::uint32_t missing = 0;        // partitions with triangles but no index list
    };

    // one partition's triangle list (3 indices each, into the shape's shared vertex data), added to a_into
    inline void TriangleCheck(const std::uint16_t* a_indices, std::uint32_t a_triangles, std::uint32_t a_vertices, TriangleStats& a_into)
    {
        if (a_triangles == 0) return;
        if (!a_indices) {
            ++a_into.missing;
            return;
        }
        ++a_into.lists;
        for (std::uint32_t t = 0; t < a_triangles; ++t) {
            const std::uint32_t a = a_indices[3 * static_cast<std::size_t>(t)], b = a_indices[3 * static_cast<std::size_t>(t) + 1],
                                c = a_indices[3 * static_cast<std::size_t>(t) + 2];
            ++a_into.triangles;
            a_into.maxIndex = (std::max)(a_into.maxIndex, (std::max)(a, (std::max)(b, c)));
            if (a >= a_vertices || b >= a_vertices || c >= a_vertices) ++a_into.pastVertices;
            if (a == b || b == c || a == c) ++a_into.degenerate;
        }
    }

    // ------------------------------------------------------------------------------------------------ one shape
    inline constexpr std::uint32_t kMinProbeVertices = 300;   // fewer: an accessory (a strap, a buckle), not a body

    // why the probe leaves a shape out (nullptr: it is read). a_hairOrEyes: its shader is the hair tint or the eye one
    inline const char* SkipReason(std::string_view a_name, bool a_hidden, bool a_skinned, bool a_hairOrEyes, std::uint32_t a_vertices)
    {
        if (a_hidden) return "hidden";
        if (a_name.find("[Ovl") != std::string_view::npos || a_name.find("[SOvl") != std::string_view::npos) return "an overlay";
        if (!a_skinned) return "not skinned";
        if (a_hairOrEyes) return "hair or eyes";
        if (a_vertices < kMinProbeVertices) return "under 300 vertices";
        return nullptr;
    }

    // what is read from one skin partition (NiSkinPartition::Partition and its buffData)
    struct PartitionInput
    {
        const std::uint8_t*  raw = nullptr;       // buffData->rawVertexData
        std::uint64_t        desc = 0;            // buffData->vertexDesc (its 8 bytes), read together with raw
        const std::uint16_t* indices = nullptr;   // buffData->rawIndexData, else the partition's triList
        std::uint32_t        triangles = 0;       // the partition's triangle count
        bool                 visible = true;      // a dismember partition the game shows (editorVisible)
    };

    struct ShapeInput
    {
        std::string_view                name;
        bool                            dynamic = false;     // a BSDynamicTriShape: positions in its dynamic data
        std::uint32_t                   vertices = 0;        // NiSkinPartition::vertexCount (the shared vertex data's)
        std::uint32_t                   bones = 0;           // the skin's bone count (NiSkinData::GetBoneCount)
        std::span<const PartitionInput> partitions;
        const std::uint8_t*             dynamicData = nullptr;   // a dynamic shape: a copy of its dynamic data, taken under its lock
        std::uint32_t                   dynamicSize = 0;         // that copy's bytes
        std::uint32_t                   dynamicVertices = 0;     // the shape's own vertex count
    };

    struct ShapeReport
    {
        std::string   name;
        bool          dynamic = false;
        std::uint32_t vertices = 0, bones = 0, partitions = 0, hiddenPartitions = 0;
        std::uint32_t dataBlocks = 0;      // different vertex data pointers among the partitions
        bool          layoutsDiffer = false;   // a partition whose descriptor isn't partition 0's
        bool          noData = false;      // partition 0 has no vertex data
        VertexLayout  layout;              // partition 0's vertex data
        VertexLayout  positionLayout;      // where the positions were read: that data, or the dynamic data
        bool          positionsFromDynamic = false;
        WeightStats   weights;
        RestStats     rest;
        TriangleStats triangles;
    };

    inline ShapeReport ProbeShape(const ShapeInput& a_in)
    {
        ShapeReport r;
        r.name = std::string(a_in.name);
        r.dynamic = a_in.dynamic;
        r.vertices = a_in.vertices;
        r.bones = a_in.bones;
        r.partitions = static_cast<std::uint32_t>(a_in.partitions.size());
        const std::uint8_t* blocks[64]{};
        for (std::size_t p = 0; p < a_in.partitions.size(); ++p) {
            const auto& pi = a_in.partitions[p];
            r.hiddenPartitions += pi.visible ? 0u : 1u;
            if (pi.desc != a_in.partitions[0].desc) r.layoutsDiffer = true;
            bool seen = false;
            for (std::uint32_t i = 0; i < r.dataBlocks && i < 64; ++i) seen = seen || blocks[i] == pi.raw;
            if (!seen && pi.raw) {
                if (r.dataBlocks < 64) blocks[r.dataBlocks] = pi.raw;
                ++r.dataBlocks;
            }
            TriangleCheck(pi.indices, pi.triangles, a_in.vertices, r.triangles);
        }
        if (a_in.partitions.empty()) {
            r.layout.problem = "no partitions";
            return r;
        }
        const auto& p0 = a_in.partitions[0];
        r.noData = p0.raw == nullptr;
        r.layout = DecodeLayout(p0.desc);
        if (!r.noData && r.layout.Ok()) r.weights = WeightCheck(p0.raw, a_in.vertices, r.layout, a_in.bones);
        if (a_in.dynamic) {
            r.positionLayout = DynamicLayout(a_in.dynamicSize, a_in.dynamicVertices);
            r.positionsFromDynamic = true;
            if (a_in.dynamicData) r.rest = RestStatsOf(a_in.dynamicData, a_in.dynamicVertices, r.positionLayout);
        } else {
            r.positionLayout = r.layout;
            if (!r.noData) r.rest = RestStatsOf(p0.raw, a_in.vertices, r.layout);
        }
        return r;
    }

    inline const char* PositionsText(Positions a_p) { return a_p == Positions::kFull ? "full" : a_p == Positions::kHalf ? "half" : "none"; }

    // the shape's log line (main.cpp puts the actor in front)
    inline std::string ShapeLine(const ShapeReport& r, double a_ms)
    {
        std::string s = std::format("'{}' {}: {} verts, {} partition(s) ({} hidden), {} bones, data blocks {}{}; desc {:016X} stride {}", r.name,
            r.dynamic ? "dynamic" : "tri", r.vertices, r.partitions, r.hiddenPartitions, r.bones, r.dataBlocks, r.layoutsDiffer ? " (layouts differ)" : "",
            r.layout.desc, r.layout.stride);
        if (r.noData) s += ", no vertex data";
        if (!r.layout.Ok()) s += std::format(", not read: {}", r.layout.problem);
        else {
            s += std::format(", positions {}", PositionsText(r.layout.positions));
            if (r.layout.Has(kColour)) s += std::format(", colour at {}", r.layout.offset[kColour]);
            if (r.layout.Has(kSkinning)) s += std::format(", skin at {}", r.layout.offset[kSkinning]);
        }
        const auto& w = r.weights;
        if (w.read)
            s += std::format("; weights {} (max sum error {:.5f}, {} past the bones, {} unweighted, {} bad, {} off, up to {} per vertex, top index {})", w.Ok() ? "ok" : "BAD",
                w.maxSumError, w.pastBones, w.unweighted, w.badWeights, w.offSum, w.maxInfluences, w.maxIndex);
        else s += "; weights not read";
        const auto& q = r.rest;
        if (q.read) {
            const V3 e = q.Extent();
            s += std::format("; rest {} {:016X} extent {:.2f} x {:.2f} x {:.2f}{}", r.positionsFromDynamic ? "(dynamic)" : "(vertex data)", q.hash, e.x, e.y, e.z,
                q.nonFinite ? std::format(" ({} not finite)", q.nonFinite) : std::string());
        } else {
            s += std::format("; rest not read{}", r.positionLayout.problem ? std::format(" ({})", r.positionLayout.problem) : std::string());
        }
        const auto& t = r.triangles;
        s += std::format("; {} triangles in {} list(s) ({} past the vertices, {} degenerate{}); {:.3f} ms", t.triangles, t.lists, t.pastVertices, t.degenerate,
            t.missing ? std::format(", {} without indices", t.missing) : std::string(), a_ms);
        return s;
    }

    // the actor's summary line, after its shapes' lines (main.cpp puts the actor in front)
    inline std::string ActorLine(int a_read, int a_skipped, std::string_view a_skips, std::uint64_t a_vertices, double a_ms)
    {
        return std::format("{} shape(s) read, {} left out{}, {} vertices, {:.3f} ms", a_read, a_skipped,
            a_skips.empty() ? std::string() : std::format(" ({})", a_skips), a_vertices, a_ms);
    }

    // ================================================================================================ the surface
    // What a posed hand rests on: another actor's skin and clothes as the game draws them. Built once per 3D from the same
    // reads as the probe (the live vertex data carries the body morphs; a FaceGen head's positions are its dynamic data),
    // in bounded steps so the scan can be spread over frames. Then per frame, only for an actor a posed hand is near: the
    // bones' skinning matrices, the vertices within the hands' reach skinned on the CPU, a hash grid over them, and the
    // queries - the nearest point on the skin (its outward normal, the bone it moves with, how it curves) and the outermost
    // layer along a line (clothes over the skin, the skin where it shows). Nothing is written to the game; no game types.
    //
    // The scan copies what it needs (positions, weights, triangles) and keeps no pointer: every step is handed a fresh
    // read, and the per-frame work only uses the copy - another plugin may swap the vertex data (and its layout) at any
    // time and free the old one.

    // ------------------------------------------------------------------------------------------------ transforms
    // NiTransform's meaning: p' = R (s p) + t; a child's world = parent world * local
    struct Xf
    {
        M3    R;
        V3    t;
        float s = 1.0f;
    };
    inline V3 Apply(const Xf& a_x, const V3& a_p) { return a_x.R * (a_p * a_x.s) + a_x.t; }
    inline Xf Mul(const Xf& a, const Xf& b) { return { a.R * b.R, a.t + a.R * (b.t * a.s), a.s * b.s }; }
    // the exact inverse (a stored rotation is a rotation only to a few parts in a million: its transpose would leave that
    // error, 0.0004 units on a body)
    inline Xf Inverse(const Xf& a_x)
    {
        Xf          r;
        const auto& m = a_x.R.m;
        double      c[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                const int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
                c[i][j] = double(m[i1][j1]) * m[i2][j2] - double(m[i1][j2]) * m[i2][j1];   // the cofactor of m[i][j]
            }
        const double det = m[0][0] * c[0][0] + m[0][1] * c[0][1] + m[0][2] * c[0][2];
        if (std::fabs(det) > 1e-12) {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) r.R.m[i][j] = static_cast<float>(c[j][i] / det);
        } else r.R = a_x.R.T();
        r.s = a_x.s != 0.0f ? 1.0f / a_x.s : 0.0f;
        r.t = r.R * (a_x.t * -r.s);
        return r;
    }

    // where bone b will be once this frame's pose is written: every write moves a whole subtree rigidly, so a bone the
    // engine doesn't track moves exactly as its nearest tracked ancestor a does - post(b) = post(a) * live(a)^-1 * live(b)
    inline Xf CarryToPosed(const Xf& a_postA, const Xf& a_liveA, const Xf& a_liveB) { return Mul(a_postA, Mul(Inverse(a_liveA), a_liveB)); }

    // a skinning matrix (bone world * skin-to-bone): 3 x 4, row-major, the scale folded in
    struct SkinMat
    {
        float m[12]{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
        V3    operator*(const V3& p) const
        {
            return { m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11] };
        }
    };
    inline SkinMat ToMat(const Xf& a_x)
    {
        SkinMat k;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) k.m[r * 4 + c] = a_x.R.m[r][c] * a_x.s;
        k.m[3] = a_x.t.x, k.m[7] = a_x.t.y, k.m[11] = a_x.t.z;
        return k;
    }

    // ------------------------------------------------------------------------------------------------ names
    inline char LowerAscii(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
    inline bool IStartsWith(std::string_view a_s, std::string_view a_w)
    {
        if (a_s.size() < a_w.size()) return false;
        for (std::size_t i = 0; i < a_w.size(); ++i)
            if (LowerAscii(a_s[i]) != LowerAscii(a_w[i])) return false;
        return true;
    }
    inline bool IContains(std::string_view a_s, std::string_view a_w)
    {
        for (std::size_t i = 0; i + a_w.size() <= a_s.size(); ++i)
            if (IStartsWith(a_s.substr(i), a_w)) return true;
        return false;
    }

    // ------------------------------------------------------------------------------------------------ a skin's bones
    inline constexpr std::uint8_t kNoTracked = 0xFF;

    // what a vertex is left out of a query for. A vertex belongs to an arm / hand part when that part's bones carry more
    // than half of its weight, to the genitals at a quarter (the region another plugin moves): an arm whose own hand is
    // being placed moves after the query (a hand on it would chase itself), hands are no surface for a hand, the genitals
    // and anus are left to the animation
    enum Category : std::uint8_t
    {
        kCatArmL = 1 << 0,       // upper arm + its twists
        kCatForearmL = 1 << 1,   // forearm + its twists
        kCatHandL = 1 << 2,      // hand + fingers
        kCatArmR = 1 << 3,
        kCatForearmR = 1 << 4,
        kCatHandR = 1 << 5,
        kCatGenital = 1 << 6,
        kCatUnusable = 1 << 7,   // no finite position or no weight: never skinned, never queried
    };
    inline constexpr std::uint8_t kCatArms = kCatArmL | kCatForearmL | kCatHandL | kCatArmR | kCatForearmR | kCatHandR;
    // every arm part and the genitals: no arm ever anchors a hand (the queries' default)
    inline constexpr std::uint8_t kSkipArmsAndGenitals = kCatArms | kCatGenital;
    // hands and genitals only ...
    inline constexpr std::uint8_t kSkipAlways = kCatHandL | kCatHandR | kCatGenital;
    // ... plus a side's arm while that partner has a hand of her own placed on that side (her arm moves after the query)
    inline constexpr std::uint8_t SkipFor(bool a_leftPlaced, bool a_rightPlaced)
    {
        return static_cast<std::uint8_t>(kSkipAlways | (a_leftPlaced ? kCatArmL | kCatForearmL : 0) | (a_rightPlaced ? kCatArmR | kCatForearmR : 0));
    }

    // the genitals' and anus' bones (and the skeleton's group nodes above them)
    inline bool GenitalBone(std::string_view a_name)
    {
        for (std::string_view w : { "Genital", "Schlong", "Scrot", "Pussy", "Vagina", "Clit", "Labia", "Anus", "Anal" })
            if (IContains(a_name, w)) return true;
        return false;
    }
    // a tracked bone the animation drives: all of them but the breast roots (helpers a physics chain hangs from)
    inline bool AnimatedBone(std::string_view a_tracked) { return !IContains(a_tracked, "PreBreast"); }
    // the arm part a tracked bone is ("NPC L UpperArm [LUar]" -> kCatArmL ..), 0 for the rest
    inline std::uint8_t ArmCategory(std::string_view a_tracked)
    {
        const bool l = IStartsWith(a_tracked, "NPC L "), r = IStartsWith(a_tracked, "NPC R ");
        if (!l && !r) return 0;
        if (IContains(a_tracked, "Finger") || IContains(a_tracked, "Hand")) return l ? kCatHandL : kCatHandR;
        if (IContains(a_tracked, "Forearm")) return l ? kCatForearmL : kCatForearmR;
        if (IContains(a_tracked, "UpperArm")) return l ? kCatArmL : kCatArmR;
        return 0;
    }

    struct SkinBone
    {
        Xf           skinToBone;               // the skin data's own (NiSkinData bone data)
        std::uint8_t carry = kNoTracked;       // the nearest tracked bone at or above it: it moves as that one does
        std::uint8_t anchor = kNoTracked;      // the nearest ANIMATED tracked bone at or above it: what a hand on it rides
        std::uint8_t category = 0;             // a Category bit, 0 for none
        bool         carrySelf = false;        // it is that tracked bone itself
    };

    // one skin bone, from its name, its ancestors' names (the live scene graph's parents, nearest first) and the names of
    // the bones the engine tracks (in its own order: carry / anchor are indices into it). A physics bone (breast, butt,
    // belly, thigh helpers) carries with and anchors to the animated bone it hangs from: a breast to Spine2 (past the
    // breast root), the butt to the pelvis, the belly to Spine1
    inline SkinBone ClassifyBone(std::string_view a_name, std::span<const std::string_view> a_ancestors, std::span<const std::string> a_tracked, const Xf& a_skinToBone)
    {
        SkinBone b;
        b.skinToBone = a_skinToBone;
        auto trackedIndex = [&](std::string_view n) -> int {
            for (std::size_t i = 0; i < a_tracked.size() && i < kNoTracked; ++i)
                if (a_tracked[i] == n) return static_cast<int>(i);
            return -1;
        };
        bool genital = GenitalBone(a_name);
        for (std::size_t k = 0; k <= a_ancestors.size(); ++k) {
            const std::string_view n = k == 0 ? a_name : a_ancestors[k - 1];
            const int              t = trackedIndex(n);
            if (t < 0) {
                if (b.carry == kNoTracked) genital = genital || GenitalBone(n);
                continue;
            }
            if (b.carry == kNoTracked) b.carry = static_cast<std::uint8_t>(t), b.carrySelf = k == 0;
            if (AnimatedBone(n)) {
                b.anchor = static_cast<std::uint8_t>(t);
                break;
            }
        }
        b.category = genital ? kCatGenital : b.anchor != kNoTracked ? ArmCategory(a_tracked[b.anchor]) : 0;
        return b;
    }

    // ------------------------------------------------------------------------------------------------ roles
    enum class Role : std::uint8_t
    {
        kSkin,          // the body's skin (its shader is the skin tint)
        kHead,          // a FaceGen head
        kClothing,      // anything else drawn: a layer a hand rests on too
        kProxy,         // a low-poly body double (an invisible or physics shape the size of the body): never a layer
        kCollision,     // a physics collision shell ("Virtual..."): never a layer
        kInvisible,     // nothing of it is drawn
        kOverlay,
        kHairOrEyes,
        kHidden,
        kNotSkinned,
        kSmall,         // under 300 vertices
        kNoTriangles,   // every partition hidden (dismembered, or under an armour)
        kUnreadable,    // its data can't be read
    };
    inline bool        IsLayer(Role a_r) { return a_r == Role::kSkin || a_r == Role::kHead || a_r == Role::kClothing; }
    inline const char* RoleText(Role a_r)
    {
        switch (a_r) {
        case Role::kSkin: return "skin";
        case Role::kHead: return "head";
        case Role::kClothing: return "clothing";
        case Role::kProxy: return "proxy, never touched";
        case Role::kCollision: return "collision shell, never touched";
        case Role::kInvisible: return "invisible, never touched";
        case Role::kOverlay: return "overlay";
        case Role::kHairOrEyes: return "hair or eyes";
        case Role::kHidden: return "hidden";
        case Role::kNotSkinned: return "not skinned";
        case Role::kSmall: return "under 300 vertices";
        case Role::kNoTriangles: return "no triangles shown";
        default: return "unreadable";
        }
    }

    struct ShapeTraits
    {
        bool hidden = false;       // app-culled (its own or an ancestor's hidden flag)
        bool skinned = true;       // a skin instance with data, partition and bones
        bool hairOrEyes = false;   // the hair tint or the eye shader
        bool skinTint = false;     // the body skin's shader (the FaceGen RGB tint material)
        bool faceGen = false;      // a FaceGen head's shader
        bool invisible = false;    // drawn with nothing to see (no shader, or an alpha of 0)
    };

    // a physics collision shell an outfit brings ("VirtualBody", "VirtualHead" ..): any name starting "Virtual"
    inline bool CollisionShell(std::string_view a_name) { return IStartsWith(a_name, "Virtual"); }

    // the role a shape's own data gives it (the same order of reasons as SkipReason); the body-double rule needs the
    // actor's other shapes: SettleRoles
    inline Role FirstRole(std::string_view a_name, const ShapeTraits& a_t, std::uint32_t a_vertices, bool a_dynamic)
    {
        if (CollisionShell(a_name)) return Role::kCollision;
        if (a_t.hidden) return Role::kHidden;
        if (a_name.find("[Ovl") != std::string_view::npos || a_name.find("[SOvl") != std::string_view::npos) return Role::kOverlay;
        if (!a_t.skinned) return Role::kNotSkinned;
        if (a_t.hairOrEyes) return Role::kHairOrEyes;
        if (a_vertices < kMinProbeVertices) return Role::kSmall;
        if (a_t.invisible) return Role::kInvisible;
        if (a_t.faceGen || a_dynamic) return Role::kHead;
        if (a_t.skinTint) return Role::kSkin;
        return Role::kClothing;
    }

    // ------------------------------------------------------------------------------------------------ the mesh
    struct Bound
    {
        V3    c;
        float r = -1.0f;   // < 0: empty
    };
    struct Capsule   // a bone's vertices as a capsule (principal axis, 10 .. 90 % of its length, median radius)
    {
        V3    a, b;      // the axis' ends (skin space)
        float r = 0.0f;
        bool  ok = false;
    };

    struct SurfaceMesh
    {
        std::string                               name;
        Role                                      role = Role::kUnreadable;
        std::string                               roleWhy;   // a proxy: why
        bool                                      dynamic = false;
        std::uint32_t                             partitions = 0, hiddenPartitions = 0, droppedTriangles = 0;
        std::vector<SkinBone>                     bones;
        std::vector<V3>                           rest;       // skin space, as the game holds them
        std::vector<std::array<float, 4>>         weight;     // normalised to a sum of 1
        std::vector<std::array<std::uint8_t, 4>>  bone;       // GLOBAL: into bones (the skin instance's list)
        std::vector<std::uint8_t>                 dominant;   // the largest weight's bone (0xFF: unusable)
        std::vector<std::uint8_t>                 category;   // Category bits
        std::vector<std::array<std::uint32_t, 3>> tris;       // the shown partitions' triangles
        std::vector<std::uint32_t>                ringStart, ring;       // each vertex's triangles
        std::vector<std::uint32_t>                bucketStart, bucket;   // each bone's dominated vertices, in chunks
        // the chunks a frame skins (a bone's vertices split in space to kChunkMax at most): chunk c is
        // bucket[chunkStart[c] .. chunkStart[c + 1]); its rest sphere, every bone its vertices follow, its triangles
        // (every one a vertex of it is a corner of) and their other corners (skinned with it, so those are whole)
        std::vector<std::uint32_t>                chunkStart;
        std::vector<std::uint8_t>                 chunkBone;
        std::vector<Bound>                        chunkBound;
        std::vector<float>                        chunkWMin;    // the least weight any of its vertices has on its bone
        std::vector<float>                        chunkEdge;    // the longest rest edge of its triangles
        std::vector<std::uint32_t>                chunkInflStart, chunkOuterStart, chunkOuter, chunkTriStart, chunkTri;
        std::vector<std::uint8_t>                 chunkInfl;
        // what skinning reads of bucket[k]'s vertex, at k (a chunk's vertices one run in memory, not spread over the
        // mesh's arrays: a frame skins a chunk at a time)
        struct SkinVert
        {
            V3                          rest;
            std::array<float, 4>        weight{};
            std::array<std::uint8_t, 4> bone{};
        };
        std::vector<SkinVert>                     skinOrder;
        std::vector<Capsule>                      capsule;               // per bone
        float                                     maxEdge = 0.0f;        // the longest rest edge
        // the farthest any vertex lies from a bone weighting it (that bone's units: its skin-to-bone applied) - worked out by
        // the scan; a frame's skinning culls the whole mesh by it. -1: not known (never culled whole)
        float                                     reach = -1.0f;
        V3                                        lo, hi;                // the rest box
        std::uint32_t                             leftArms = 0, leftHands = 0, leftGenitals = 0, unusable = 0;

        std::uint32_t Vertices() const { return static_cast<std::uint32_t>(rest.size()); }
        std::uint32_t Capsules() const
        {
            std::uint32_t n = 0;
            for (auto& c : capsule) n += c.ok ? 1u : 0u;
            return n;
        }
    };

    // ------------------------------------------------------------------------------------------------ the scan
    // what decides a shape's topology: a change restarts the scan (and, in game, rescans the shape)
    struct ScanKey
    {
        std::uint32_t vertices = 0, bones = 0, partitions = 0, dynamicVertices = 0;
        bool          dynamic = false;
        std::uint64_t parts = kFnvBasis;   // every partition's triangle count and whether it is shown
        bool          operator==(const ScanKey&) const = default;
    };
    inline ScanKey KeyOf(const ShapeInput& a_in)
    {
        ScanKey k;
        k.vertices = a_in.vertices;
        k.bones = a_in.bones;
        k.partitions = static_cast<std::uint32_t>(a_in.partitions.size());
        k.dynamic = a_in.dynamic;
        k.dynamicVertices = a_in.dynamic ? a_in.dynamicVertices : 0;
        for (const auto& p : a_in.partitions) {
            const std::uint32_t v[2] = { p.triangles, p.visible ? 1u : 0u };
            k.parts = Fnv1a(v, sizeof(v), k.parts);
        }
        return k;
    }

    // a cheap fingerprint of a shape's rest positions (every 61st vertex): a body morph applied in place changes it
    inline std::uint64_t RestSignature(const ShapeInput& a_in)
    {
        if (a_in.partitions.empty()) return 0;
        VertexLayout        l;
        const std::uint8_t* d;
        std::uint32_t       n;
        if (a_in.dynamic) l = DynamicLayout(a_in.dynamicSize, a_in.dynamicVertices), d = a_in.dynamicData, n = a_in.dynamicVertices;
        else l = DecodeLayout(a_in.partitions[0].desc), d = a_in.partitions[0].raw, n = a_in.vertices;
        std::uint64_t h = kFnvBasis;
        for (std::uint32_t v = 0; v < n; v += 61) {
            V3 p;
            if (!ReadPosition(d, n, l, v, p)) return 0;
            const float xyz[3] = { p.x, p.y, p.z };
            h = Fnv1a(xyz, sizeof(xyz), h);
        }
        return h;
    }

    namespace detail
    {
        // symmetric 3 x 3 eigen decomposition (Jacobi): A is destroyed, V's columns are the vectors
        inline void SymEigen3(double A[3][3], double V[3][3], double d[3])
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) V[i][j] = i == j ? 1.0 : 0.0;
            for (int sweep = 0; sweep < 50; ++sweep) {
                const double off = std::fabs(A[0][1]) + std::fabs(A[0][2]) + std::fabs(A[1][2]);
                if (off < 1e-14) break;
                for (int p = 0; p < 2; ++p)
                    for (int q = p + 1; q < 3; ++q) {
                        if (std::fabs(A[p][q]) < 1e-18) continue;
                        const double th = (A[q][q] - A[p][p]) / (2.0 * A[p][q]);
                        const double t = (th >= 0 ? 1.0 : -1.0) / (std::fabs(th) + std::sqrt(th * th + 1.0));
                        const double c = 1.0 / std::sqrt(t * t + 1.0), s = t * c;
                        for (int k = 0; k < 3; ++k) {
                            const double akp = A[k][p], akq = A[k][q];
                            A[k][p] = c * akp - s * akq;
                            A[k][q] = s * akp + c * akq;
                        }
                        for (int k = 0; k < 3; ++k) {
                            const double apk = A[p][k], aqk = A[q][k];
                            A[p][k] = c * apk - s * aqk;
                            A[q][k] = s * apk + c * aqk;
                        }
                        for (int k = 0; k < 3; ++k) {
                            const double vkp = V[k][p], vkq = V[k][q];
                            V[k][p] = c * vkp - s * vkq;
                            V[k][q] = s * vkp + c * vkq;
                        }
                    }
            }
            for (int i = 0; i < 3; ++i) d[i] = A[i][i];
        }
    }

    // builds one shape's SurfaceMesh in steps of bounded work: Begin once, then Step with a fresh read of the shape each
    // time (never a pointer kept from an earlier one) until it says kDone. A unit is about one vertex or triangle read,
    // indexed or sorted: a 16384-unit step on a full body mesh takes about 0.75 ms at most. kChanged: the shape's topology isn't
    // what Begin saw (begin again); kFailed: its data can't be read (why says what)
    inline constexpr std::uint32_t kChunkMax = 64;   // vertices in a chunk, at most

    struct ShapeScan
    {
        enum class Status : std::uint8_t
        {
            kIdle,
            kMore,
            kDone,
            kChanged,
            kFailed
        };
        enum class Phase : std::uint8_t
        {
            kRead,
            kTriangles,
            kRingCount,
            kRingFill,
            kWeights,
            kBuckets,
            kChunks,
            kCapsules,
            kDone
        };

        SurfaceMesh   mesh;
        Status        status = Status::kIdle;
        Phase         phase = Phase::kRead;
        const char*   why = nullptr;
        std::uint64_t units = 0;   // work done so far
        std::uint32_t steps = 0;

        void Begin(const ShapeInput& a_in, Role a_role, std::span<const SkinBone> a_bones)
        {
            *this = ShapeScan{};
            key_ = KeyOf(a_in);
            mesh.name = std::string(a_in.name);
            mesh.role = a_role;
            mesh.dynamic = a_in.dynamic;
            mesh.partitions = key_.partitions;
            for (const auto& p : a_in.partitions) mesh.hiddenPartitions += p.visible ? 0u : 1u;
            mesh.bones.assign(a_bones.begin(), a_bones.end());
            if (a_bones.size() != a_in.bones || a_in.bones == 0 || a_in.bones > 255 || a_in.partitions.empty() || a_in.vertices == 0) {
                Fail(a_in.bones > 255 ? "more than 255 bones" : a_bones.size() != a_in.bones ? "its bones weren't all given" : "no vertices, bones or partitions");
                return;
            }
            const std::uint32_t n = a_in.vertices;
            mesh.rest.resize(n);
            mesh.weight.resize(n);
            mesh.bone.resize(n);
            mesh.category.assign(n, 0);
            mesh.dominant.assign(n, 0xFF);
            std::uint64_t tris = 0;
            for (const auto& p : a_in.partitions) tris += p.visible ? p.triangles : 0u;
            mesh.tris.reserve(static_cast<std::size_t>(tris));
            status = Status::kMore;
        }

        Status Step(const ShapeInput& a_in, std::uint32_t a_units)
        {
            if (status != Status::kMore) return status;
            ++steps;
            if (!(KeyOf(a_in) == key_)) {
                status = Status::kChanged;
                why = "its mesh changed";
                return status;
            }
            std::uint32_t left = a_units ? a_units : 1;
            while (left && status == Status::kMore) {
                switch (phase) {
                case Phase::kRead: Read(a_in, left); break;
                case Phase::kTriangles: Triangles(a_in, left); break;
                case Phase::kRingCount: RingCount(left); break;
                case Phase::kRingFill: RingFill(left); break;
                case Phase::kWeights: Weights(left); break;
                case Phase::kBuckets: Buckets(left); break;
                case Phase::kChunks: Chunks(left); break;
                case Phase::kCapsules: Capsules(left); break;
                case Phase::kDone: status = Status::kDone; break;
                }
            }
            if (phase == Phase::kDone && status == Status::kMore) status = Status::kDone;
            return status;
        }

        bool Done() const { return status == Status::kDone; }

    private:
        ScanKey                                   key_;
        std::uint32_t                             cursor_ = 0, part_ = 0;
        std::vector<std::uint32_t>                fill_;
        std::vector<float>                        scratch_;
        std::vector<std::uint32_t>                mark_, inChunk_, outer_;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> stack_;
        std::vector<SkinMat>                      boneMat_;   // the reach's (Weights)
        float                                     reach_ = 0.0f;

        void Fail(const char* a_why)
        {
            status = Status::kFailed;
            why = a_why;
        }
        void Take(std::uint32_t& a_left, std::uint32_t a_n)
        {
            a_n = (std::max)(a_n, 1u);
            units += a_n;
            a_left = a_left > a_n ? a_left - a_n : 0;
        }
        void Next(Phase a_p)
        {
            phase = a_p;
            cursor_ = 0;
            part_ = 0;
        }

        // positions (the vertex data's, or a dynamic shape's own) and the skinning, read together from this step's data
        void Read(const ShapeInput& a_in, std::uint32_t& a_left)
        {
            const auto&         p0 = a_in.partitions[0];
            const VertexLayout  l = DecodeLayout(p0.desc);
            const std::uint32_t n = a_in.vertices;
            if (!p0.raw || !l.Ok() || !l.Has(kSkinning)) return Fail("its vertex data can't be read");
            VertexLayout        pl = l;
            const std::uint8_t* pd = p0.raw;
            if (a_in.dynamic) {
                pl = DynamicLayout(a_in.dynamicSize, a_in.dynamicVertices);
                pd = a_in.dynamicData;
                if (!pd || !pl.Ok() || a_in.dynamicVertices != n) return Fail("its dynamic positions can't be read");
            } else if (l.positions == Positions::kNone) return Fail("its vertex data has no positions");
            const std::uint32_t end = (std::min)(n, cursor_ + a_left);
            const std::uint32_t nb = a_in.bones;
            for (std::uint32_t v = cursor_; v < end; ++v) {
                V3         p{};
                VertexSkin k;
                const bool got = ReadPosition(pd, n, pl, v, p) && ReadSkin(p0.raw, n, l, v, k);
                std::array<float, 4>        w{};
                std::array<std::uint8_t, 4> b{};
                float                       sum = 0.0f;
                for (int j = 0; got && j < 4; ++j) {
                    const float x = k.weight[j];
                    if (!(x > 0.0f) || !std::isfinite(x) || k.bone[j] >= nb) continue;
                    w[j] = x, b[j] = k.bone[j], sum += x;
                }
                const bool usable = got && sum > 0.0f && Finite(p);
                if (usable)
                    for (auto& x : w) x /= sum;
                mesh.rest[v] = usable ? p : V3{};
                mesh.weight[v] = w;
                mesh.bone[v] = b;
                if (!usable) mesh.category[v] |= kCatUnusable;
            }
            Take(a_left, end - cursor_);
            cursor_ = end;
            if (cursor_ >= n) Next(Phase::kTriangles);
        }

        // every shown partition's triangles (global indices into the shared vertices)
        void Triangles(const ShapeInput& a_in, std::uint32_t& a_left)
        {
            const std::uint32_t n = a_in.vertices;
            while (a_left && part_ < a_in.partitions.size()) {
                const auto& pi = a_in.partitions[part_];
                if (!pi.visible || pi.triangles == 0) {
                    ++part_, cursor_ = 0;
                    Take(a_left, 1);
                    continue;
                }
                if (!pi.indices) return Fail("a partition's triangles can't be read");
                const std::uint32_t end = (std::min)(pi.triangles, cursor_ + a_left);
                for (std::uint32_t t = cursor_; t < end; ++t) {
                    const std::uint32_t a = pi.indices[3 * std::size_t(t)], b = pi.indices[3 * std::size_t(t) + 1], c = pi.indices[3 * std::size_t(t) + 2];
                    if (a >= n || b >= n || c >= n || a == b || b == c || a == c ||
                        ((mesh.category[a] | mesh.category[b] | mesh.category[c]) & kCatUnusable)) {
                        ++mesh.droppedTriangles;
                        continue;
                    }
                    mesh.tris.push_back({ a, b, c });
                }
                Take(a_left, end - cursor_);
                cursor_ = end;
                if (cursor_ >= pi.triangles) ++part_, cursor_ = 0;
            }
            if (part_ >= a_in.partitions.size()) {
                mesh.ringStart.assign(std::size_t(n) + 1, 0);
                Next(Phase::kRingCount);
            }
        }

        // the one-ring (each vertex's triangles), counted then filled; the longest rest edge on the way
        void RingCount(std::uint32_t& a_left)
        {
            const std::uint32_t nt = static_cast<std::uint32_t>(mesh.tris.size());
            const std::uint32_t end = (std::min)(nt, cursor_ + a_left);
            float               e2 = mesh.maxEdge * mesh.maxEdge;
            for (std::uint32_t t = cursor_; t < end; ++t) {
                const auto& c = mesh.tris[t];
                for (int j = 0; j < 3; ++j) {
                    ++mesh.ringStart[c[j] + 1];
                    const V3 e = mesh.rest[c[j]] - mesh.rest[c[(j + 1) % 3]];
                    e2 = (std::max)(e2, Dot(e, e));
                }
            }
            mesh.maxEdge = std::sqrt(e2);
            Take(a_left, end - cursor_);
            cursor_ = end;
            if (cursor_ >= nt) {
                for (std::size_t v = 0; v + 1 < mesh.ringStart.size(); ++v) mesh.ringStart[v + 1] += mesh.ringStart[v];
                mesh.ring.resize(mesh.ringStart.back());
                fill_.assign(mesh.ringStart.begin(), mesh.ringStart.end() - 1);
                Take(a_left, mesh.Vertices() / 8);
                Next(Phase::kRingFill);
            }
        }
        void RingFill(std::uint32_t& a_left)
        {
            const std::uint32_t nt = static_cast<std::uint32_t>(mesh.tris.size());
            const std::uint32_t end = (std::min)(nt, cursor_ + a_left);
            for (std::uint32_t t = cursor_; t < end; ++t)
                for (std::uint32_t c : mesh.tris[t]) mesh.ring[fill_[c]++] = t;
            Take(a_left, end - cursor_);
            cursor_ = end;
            if (cursor_ >= nt) {
                const std::size_t nb = mesh.bones.size();
                mesh.bucketStart.assign(nb + 1, 0);
                mesh.lo = { 3e38f, 3e38f, 3e38f };
                mesh.hi = { -3e38f, -3e38f, -3e38f };
                Next(Phase::kWeights);
            }
        }

        // each vertex's dominant bone and what it is left out for; the buckets counted, their boxes
        void Weights(std::uint32_t& a_left)
        {
            const std::uint32_t n = mesh.Vertices();
            const std::uint32_t end = (std::min)(n, cursor_ + a_left);
            // and the mesh's reach (SurfaceMesh::reach): each vertex's farthest from a bone weighting it - every vertex, each
            // bone's skin-to-bone matrix built once (boneMat_) - worked out here, as the mesh is read, not by a frame's skinning
            if (cursor_ == 0) {
                boneMat_.resize(mesh.bones.size());
                for (std::size_t i = 0; i < mesh.bones.size(); ++i) boneMat_[i] = ToMat(mesh.bones[i].skinToBone);
                reach_ = 0.0f;
            }
            for (std::uint32_t v = cursor_; v < end; ++v)
                for (int j = 0; j < 4; ++j)
                    if (mesh.weight[v][std::size_t(j)] > 0.0f && mesh.bone[v][std::size_t(j)] < boneMat_.size())
                        reach_ = (std::max)(reach_, Len(boneMat_[mesh.bone[v][std::size_t(j)]] * mesh.rest[v]));
            for (std::uint32_t v = cursor_; v < end; ++v) {
                if (mesh.category[v] & kCatUnusable) {
                    ++mesh.unusable;
                    continue;
                }
                const auto& w = mesh.weight[v];
                const auto& b = mesh.bone[v];
                float       part[7]{};
                int         dom = -1;
                for (int j = 0; j < 4; ++j) {
                    if (!(w[j] > 0.0f)) continue;
                    if (dom < 0 || w[j] > w[dom]) dom = j;
                    const std::uint8_t c = mesh.bones[b[j]].category;
                    for (int k = 0; k < 7; ++k)
                        if (c & (1u << k)) part[k] += w[j];
                }
                std::uint8_t cat = 0;
                for (int k = 0; k < 6; ++k)
                    if (part[k] > 0.5f) cat |= static_cast<std::uint8_t>(1u << k);
                if (part[6] >= 0.25f) cat |= kCatGenital;
                mesh.category[v] |= cat;
                mesh.leftArms += (cat & (kCatArmL | kCatForearmL | kCatArmR | kCatForearmR)) ? 1u : 0u;
                mesh.leftHands += (cat & (kCatHandL | kCatHandR)) ? 1u : 0u;
                mesh.leftGenitals += (cat & kCatGenital) ? 1u : 0u;
                const std::uint8_t d = b[dom];
                mesh.dominant[v] = d;
                ++mesh.bucketStart[std::size_t(d) + 1];
                const V3& p = mesh.rest[v];
                mesh.lo ={ (std::min)(mesh.lo.x, p.x), (std::min)(mesh.lo.y, p.y), (std::min)(mesh.lo.z, p.z) };
                mesh.hi = { (std::max)(mesh.hi.x, p.x), (std::max)(mesh.hi.y, p.y), (std::max)(mesh.hi.z, p.z) };
            }
            Take(a_left, end - cursor_);
            cursor_ = end;
            if (cursor_ >= n) {
                const std::size_t nb = mesh.bones.size();
                for (std::size_t i = 0; i < nb; ++i) mesh.bucketStart[i + 1] += mesh.bucketStart[i];
                mesh.bucket.resize(mesh.bucketStart.back());
                fill_.assign(mesh.bucketStart.begin(), mesh.bucketStart.end() - 1);
                if (mesh.lo.x > mesh.hi.x) mesh.lo = mesh.hi = V3{};
                mesh.reach = std::isfinite(reach_) ? reach_ : -1.0f;
                boneMat_.clear();
                Next(Phase::kBuckets);
            }
        }

        // the buckets filled
        void Buckets(std::uint32_t& a_left)
        {
            const std::uint32_t n = mesh.Vertices();
            const std::uint32_t end = (std::min)(n, cursor_ + a_left);
            for (std::uint32_t v = cursor_; v < end; ++v) {
                const std::uint8_t d = mesh.dominant[v];
                if (d != 0xFF) mesh.bucket[fill_[d]++] = v;
            }
            Take(a_left, end - cursor_);
            cursor_ = end;
            if (cursor_ >= n) {
                mesh.chunkStart.assign(1, 0);
                mesh.chunkBone.clear(), mesh.chunkBound.clear(), mesh.chunkInfl.clear(), mesh.chunkOuter.clear(), mesh.chunkWMin.clear(), mesh.chunkEdge.clear();
                mesh.chunkInflStart.assign(1, 0);
                mesh.chunkOuterStart.assign(1, 0);
                mesh.chunkTri.clear();
                mesh.chunkTriStart.assign(1, 0);
                mesh.skinOrder.assign(mesh.bucket.size(), SurfaceMesh::SkinVert{});
                mark_.assign(mesh.tris.size(), 0xFFFFFFFFu);
                inChunk_.assign(n, 0xFFFFFFFFu);
                outer_.assign(n, 0xFFFFFFFFu);
                Next(Phase::kChunks);
            }
        }

        // one bone's bucket a step: split in space (the longest side of the box at its median) to kChunkMax vertices at
        // most; each chunk's rest sphere, the bones its vertices follow, its triangles' longest edge and other corners
        void Chunks(std::uint32_t& a_left)
        {
            const std::uint32_t nb = static_cast<std::uint32_t>(mesh.bones.size());
            while (a_left && cursor_ < nb) {
                const std::uint32_t bone = cursor_++, b0 = mesh.bucketStart[bone], b1 = mesh.bucketStart[bone + 1];
                std::uint32_t       cost = 1;
                stack_.assign(1, { b0, b1 });
                while (!stack_.empty()) {
                    const auto [s, e] = stack_.back();
                    stack_.pop_back();
                    if (e <= s) continue;
                    V3 lo{ 3e38f, 3e38f, 3e38f }, hi{ -3e38f, -3e38f, -3e38f };
                    for (std::uint32_t k = s; k < e; ++k) {
                        const V3& p = mesh.rest[mesh.bucket[k]];
                        lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
                        hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
                    }
                    cost += e - s;
                    if (e - s > kChunkMax) {
                        const V3  d = hi - lo;
                        const int axis = d.x >= d.y && d.x >= d.z ? 0 : d.y >= d.z ? 1 : 2;
                        auto      key = [&](std::uint32_t v) { const V3& p = mesh.rest[v]; return axis == 0 ? p.x : axis == 1 ? p.y : p.z; };
                        const std::uint32_t mid = s + (e - s) / 2;
                        std::nth_element(mesh.bucket.begin() + s, mesh.bucket.begin() + mid, mesh.bucket.begin() + e,
                            [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
                        stack_.push_back({ mid, e });   // the lower half is popped first: chunks stay in order
                        stack_.push_back({ s, mid });
                        continue;
                    }
                    const std::uint32_t c = static_cast<std::uint32_t>(mesh.chunkBone.size());
                    Bound               bd{ (lo + hi) * 0.5f, 0.0f };
                    std::array<std::uint64_t, 4> infl{};
                    float                        wmin = 1.0f, e2 = 0.0f;
                    for (std::uint32_t k = s; k < e; ++k) inChunk_[mesh.bucket[k]] = c;
                    for (std::uint32_t k = s; k < e; ++k) {
                        const std::uint32_t v = mesh.bucket[k];
                        mesh.skinOrder[k] = { mesh.rest[v], mesh.weight[v], mesh.bone[v] };
                        bd.r = (std::max)(bd.r, Len(mesh.rest[v] - bd.c));
                        float own = 0.0f;
                        for (int j = 0; j < 4; ++j) {
                            if (!(mesh.weight[v][j] > 0.0f)) continue;
                            infl[mesh.bone[v][j] >> 6] |= 1ull << (mesh.bone[v][j] & 63);
                            if (mesh.bone[v][j] == bone) own += mesh.weight[v][j];
                        }
                        wmin = (std::min)(wmin, own);
                        for (std::uint32_t r = mesh.ringStart[v]; r < mesh.ringStart[v + 1]; ++r) {
                            const std::uint32_t t = mesh.ring[r];
                            if (mark_[t] == c) continue;
                            mark_[t] = c;
                            mesh.chunkTri.push_back(t);
                            const auto& tc = mesh.tris[t];
                            for (int j = 0; j < 3; ++j) {
                                const V3 d = mesh.rest[tc[j]] - mesh.rest[tc[(j + 1) % 3]];
                                e2 = (std::max)(e2, Dot(d, d));
                                if (inChunk_[tc[j]] != c && outer_[tc[j]] != c) outer_[tc[j]] = c, mesh.chunkOuter.push_back(tc[j]);
                            }
                            ++cost;
                        }
                    }
                    for (std::uint32_t j = 0; j < 256; ++j)
                        if (infl[j >> 6] & (1ull << (j & 63))) mesh.chunkInfl.push_back(static_cast<std::uint8_t>(j));
                    mesh.chunkBone.push_back(static_cast<std::uint8_t>(bone));
                    mesh.chunkBound.push_back(bd);
                    mesh.chunkWMin.push_back(wmin);
                    mesh.chunkEdge.push_back(std::sqrt(e2));
                    mesh.chunkStart.push_back(e);
                    mesh.chunkInflStart.push_back(static_cast<std::uint32_t>(mesh.chunkInfl.size()));
                    mesh.chunkOuterStart.push_back(static_cast<std::uint32_t>(mesh.chunkOuter.size()));
                    mesh.chunkTriStart.push_back(static_cast<std::uint32_t>(mesh.chunkTri.size()));
                }
                Take(a_left, cost);
            }
            if (cursor_ >= nb) {
                mesh.capsule.assign(nb, Capsule{});
                Next(Phase::kCapsules);
            }
        }

        // a capsule per bone (12 vertices or more): the fallback when a shape can't be skinned
        void Capsules(std::uint32_t& a_left)
        {
            const std::uint32_t nb = static_cast<std::uint32_t>(mesh.bones.size());
            while (a_left && cursor_ < nb) {
                const std::uint32_t i = cursor_++, b0 = mesh.bucketStart[i], cnt = mesh.bucketStart[i + 1] - b0;
                Take(a_left, 3 * cnt + 1);
                if (cnt < 12) continue;
                double m[3]{};
                for (std::uint32_t k = 0; k < cnt; ++k) {
                    const V3& p = mesh.rest[mesh.bucket[b0 + k]];
                    m[0] += p.x, m[1] += p.y, m[2] += p.z;
                }
                for (double& x : m) x /= cnt;
                double A[3][3]{};
                for (std::uint32_t k = 0; k < cnt; ++k) {
                    const V3&    p = mesh.rest[mesh.bucket[b0 + k]];
                    const double d[3] = { p.x - m[0], p.y - m[1], p.z - m[2] };
                    for (int r = 0; r < 3; ++r)
                        for (int c = 0; c < 3; ++c) A[r][c] += d[r] * d[c];
                }
                double E[3][3], ev[3];
                detail::SymEigen3(A, E, ev);
                int top = 0;
                for (int k = 1; k < 3; ++k)
                    if (ev[k] > ev[top]) top = k;
                const V3 axis = Norm(V3{ float(E[0][top]), float(E[1][top]), float(E[2][top]) }, { 0, 0, 1 });
                const V3 mean{ float(m[0]), float(m[1]), float(m[2]) };
                scratch_.resize(cnt);
                for (std::uint32_t k = 0; k < cnt; ++k) scratch_[k] = Dot(mesh.rest[mesh.bucket[b0 + k]] - mean, axis);
                std::nth_element(scratch_.begin(), scratch_.begin() + cnt / 10, scratch_.end());
                const float a0 = scratch_[cnt / 10];
                std::nth_element(scratch_.begin(), scratch_.begin() + cnt * 9 / 10, scratch_.end());
                const float a1 = scratch_[cnt * 9 / 10];
                Capsule c;
                c.a = mean + axis * a0;
                c.b = mean + axis * a1;
                for (std::uint32_t k = 0; k < cnt; ++k) {
                    const V3    d = mesh.rest[mesh.bucket[b0 + k]] - mean;
                    const float s = std::clamp(Dot(d, axis), a0, a1);
                    scratch_[k] = Len(d - axis * s);
                }
                std::nth_element(scratch_.begin(), scratch_.begin() + cnt / 2, scratch_.end());
                c.r = scratch_[cnt / 2];
                c.ok = std::isfinite(c.r) && Finite(c.a) && Finite(c.b);
                mesh.capsule[i] = c;
            }
            if (cursor_ >= nb) {
                fill_.clear(), fill_.shrink_to_fit();
                scratch_.clear(), stack_.clear();
                mark_ = {}, inChunk_ = {}, outer_ = {};
                phase = Phase::kDone;
                status = Status::kDone;
            }
        }
    };

    // the role rules that need the actor's other shapes, once all are scanned:
    //   a layer with no triangles shown is none;
    //   a body double - a non-head shape about the body's size (80 % of its height, 60 % of its width) with under a
    //   quarter of its vertices: an invisible, occlusion or physics shape, not morphed with the body - is never a layer
    //   (where the body morphs inward it would stand out of her skin, and a hand would rest on nothing)
    // The body: the biggest skin shape, else the biggest clothing
    inline void SettleRoles(std::span<SurfaceMesh* const> a_shapes)
    {
        for (auto* m : a_shapes)
            if (m && IsLayer(m->role) && m->tris.empty()) m->role = Role::kNoTriangles;
        const SurfaceMesh* body = nullptr;
        for (Role want : { Role::kSkin, Role::kClothing }) {
            for (auto* m : a_shapes)
                if (m && m->role == want && (!body || m->Vertices() > body->Vertices())) body = m;
            if (body) break;
        }
        if (!body) return;
        const V3 be = body->hi - body->lo;
        for (auto* m : a_shapes) {
            if (!m || m == body || (m->role != Role::kSkin && m->role != Role::kClothing)) continue;
            const V3 e = m->hi - m->lo;
            if (e.z >= 0.8f * be.z && e.x >= 0.6f * be.x && std::uint64_t(m->Vertices()) * 4 < body->Vertices()) {
                m->role = Role::kProxy;
                m->roleWhy = std::format("a low-poly body double: {} of the body's {} vertices, {:.2f} x {:.2f} x {:.2f} to its {:.2f} x {:.2f} x {:.2f}", m->Vertices(),
                    body->Vertices(), e.x, e.y, e.z, be.x, be.y, be.z);
            }
        }
    }

    // the scan's log line for a shape (main.cpp puts the actor in front)
    inline std::string MeshLine(const SurfaceMesh& m, double a_ms)
    {
        const V3 e = m.hi - m.lo;
        return std::format("'{}' {}{}: {} verts, {} triangles ({} of {} partition(s) hidden, {} dropped), {} bones, left out {} arm / {} hand / {} genital / {} unusable; "
                           "edge {:.2f}, extent {:.2f} x {:.2f} x {:.2f}, {} chunks, {} capsules; {:.3f} ms",
            m.name, RoleText(m.role), m.roleWhy.empty() ? std::string() : std::format(" ({})", m.roleWhy), m.Vertices(), m.tris.size(), m.hiddenPartitions,
            m.partitions, m.droppedTriangles, m.bones.size(), m.leftArms, m.leftHands, m.leftGenitals, m.unusable, m.maxEdge, e.x, e.y, e.z, m.chunkBound.size(),
            m.Capsules(), a_ms);
    }

    // ------------------------------------------------------------------------------------------------ per frame
    // the world of each skin bone once this frame's pose is written: a_live its live world, a_trackedLive / a_trackedPost
    // the engine's own bones before / after (a_trackedOk: that bone was resolved); a bone with no tracked ancestor stays live
    inline void CarriedWorlds(const SurfaceMesh& a_m, std::span<const Xf> a_live, std::span<const Xf> a_trackedLive, std::span<const Xf> a_trackedPost,
        std::span<const std::uint8_t> a_trackedOk, std::vector<Xf>& a_out)
    {
        a_out.resize(a_m.bones.size());
        for (std::size_t i = 0; i < a_m.bones.size(); ++i) {
            const Xf           live = i < a_live.size() ? a_live[i] : Xf{};
            const std::uint8_t c = a_m.bones[i].carry;
            const bool ok = c != kNoTracked && c < a_trackedLive.size() && c < a_trackedPost.size() && (a_trackedOk.empty() || (c < a_trackedOk.size() && a_trackedOk[c]));
            a_out[i] = !ok ? live : a_m.bones[i].carrySelf ? a_trackedPost[c] : CarryToPosed(a_trackedPost[c], a_trackedLive[c], live);
        }
    }

    struct Sphere
    {
        V3    c;
        float r = 0.0f;
    };

    inline constexpr std::uint32_t kSkinCap = 25000;   // vertices skinned per actor per frame, at most
    inline constexpr float         kGridCell = 2.0f;
    inline constexpr float         kNormalDisc = 1.5f;        // the disc a hit's normal is smoothed over
    inline constexpr float         kCurvatureRadius = 4.0f;   // the patch its curvature is fitted on
    // the least a pose is taken to stretch a chunk's triangles' edges past its longest rest edge (the culling's margin and
    // the queries' reach); Skin measures it in turn and uses what it saw (x 1.1, easing back 1 % a frame)
    inline constexpr float kStretch = 1.5f;
    inline constexpr float kStretchMost = 4.0f;   // ... and the most it learns (25-degree poses stretch an edge 2.3 x, measured)
    // every point of a triangle has a corner within 1 / sqrt(3) of its longest edge (an equilateral one's middle, the
    // farthest): a query finds every triangle it needs through the corners within this much of the longest edge
    inline constexpr float kNearestCorner = 0.6f;

    // a uniform grid over this frame's skinned vertices (cell 2), dense over their box (no bucket shared by far cells: a
    // query never walks cells or strangers it can't reach) - each column of cells (z
    // fastest) one run of ids, a query walks only the columns its sphere meets and only the run its sphere spans in each;
    // the box itself tells a query that can't reach any of them at once (named HashGrid for its role, not its layout)
    struct HashGrid
    {
        float                      cell = kGridCell;
        V3                         lo, bmin, bmax;   // the grid's corner; the box of its ids
        std::int32_t               nx = 0, ny = 0, nz = 0;
        std::vector<std::uint32_t> start, items, keys, fill;

        // (a_cell a power of 2: a_v / a_cell to the bit)
        static std::int32_t Cell(float a_v, float a_cell)
        {
            const float         x = a_v / a_cell;
            const std::int32_t  i = static_cast<std::int32_t>((std::clamp)(x, -2e9f, 2e9f));
            return i - (x < static_cast<float>(i) ? 1 : 0);   // floor
        }
        void Build(const std::vector<V3>& a_p, const std::vector<std::uint32_t>& a_ids)
        {
            if (a_ids.empty()) {
                items.clear(), nx = ny = nz = 0;
                return;
            }
            V3 b0 = a_p[a_ids[0]], b1 = b0;
            for (std::uint32_t id : a_ids) {
                const V3& q = a_p[id];
                b0 = { (std::min)(b0.x, q.x), (std::min)(b0.y, q.y), (std::min)(b0.z, q.z) };
                b1 = { (std::max)(b1.x, q.x), (std::max)(b1.y, q.y), (std::max)(b1.z, q.z) };
            }
            Build(a_p, a_ids, b0, b1);
        }
        // ... with their box known (Skin keeps it as it skins them)
        void Build(const std::vector<V3>& a_p, const std::vector<std::uint32_t>& a_ids, const V3& a_min, const V3& a_max)
        {
            items.clear(), nx = ny = nz = 0;
            if (a_ids.empty()) return;
            bmin = a_min, bmax = a_max;
            // (a cell size of 2, coarser only where the box would hold far more cells than ids: a body flung apart)
            const double limit = 8.0 * double(a_ids.size()) + 4096.0;
            cell = kGridCell;
            lo = bmin;
            // (coarser until it holds no more cells than that, however far apart they are - a vertex a physics glitch
            // flings 1e9 off would make billions of cells; a box past any float's reach: one cell)
            for (;;) {
                nx = Cell(bmax.x - lo.x, cell) + 1, ny = Cell(bmax.y - lo.y, cell) + 1, nz = Cell(bmax.z - lo.z, cell) + 1;
                if (double(nx) * double(ny) * double(nz) <= limit) break;
                if (!(cell < 1e30f)) {
                    nx = ny = nz = 1;
                    break;
                }
                cell *= 2.0f;
            }
            const std::size_t cells = std::size_t(nx) * std::size_t(ny) * std::size_t(nz);
            start.assign(cells + 1, 0);
            keys.resize(a_ids.size());
            items.resize(a_ids.size());
            // (q - lo >= 0: truncation is the floor; times the inverse of a power of 2 is the division to the bit)
            const float        inv = 1.0f / cell;
            const std::int32_t mx = nx - 1, my = ny - 1, mz = nz - 1;
            for (std::size_t i = 0; i < a_ids.size(); ++i) {
                const V3&          q = a_p[a_ids[i]];
                // (kept within the grid - a float cast past an int is no index)
                const std::int32_t x = static_cast<std::int32_t>(std::clamp((q.x - lo.x) * inv, 0.0f, float(mx))), y = static_cast<std::int32_t>(std::clamp((q.y - lo.y) * inv, 0.0f, float(my))),
                                   z = static_cast<std::int32_t>(std::clamp((q.z - lo.z) * inv, 0.0f, float(mz)));
                keys[i] = std::uint32_t((std::size_t(x) * std::size_t(ny) + std::size_t(y)) * std::size_t(nz) + std::size_t(z));
                ++start[keys[i] + 1];
            }
            for (std::size_t i = 0; i < cells; ++i) start[i + 1] += start[i];
            fill.assign(start.begin(), start.end() - 1);
            for (std::size_t i = 0; i < a_ids.size(); ++i) items[fill[keys[i]]++] = a_ids[i];
        }
        // nothing of it within a_r of a_c (its box out of reach)
        bool Beyond(const V3& a_c, float a_r) const
        {
            if (items.empty()) return true;
            const float out = (std::max)({ std::fabs(a_c.x), std::fabs(a_c.y), std::fabs(a_c.z), std::fabs(bmin.x), std::fabs(bmin.y), std::fabs(bmin.z) });
            const float r = a_r * 1.0001f + 1e-4f + out * 5e-7f;
            const float dx = (std::max)({ bmin.x - a_c.x, 0.0f, a_c.x - bmax.x }), dy = (std::max)({ bmin.y - a_c.y, 0.0f, a_c.y - bmax.y }),
                        dz = (std::max)({ bmin.z - a_c.z, 0.0f, a_c.z - bmax.z });
            return dx * dx + dy * dy + dz * dz > r * r;
        }
        // every id in the cells the sphere a_c, a_r meets (and a few beside it: the caller measures)
        template <class F>
        void Visit(const V3& a_c, float a_r, F&& a_f) const
        {
            if (items.empty() || !Finite(a_c) || !(a_r >= 0.0f) || Beyond(a_c, a_r)) return;
            // (a margin of a few float steps at these coordinates: a scene far out in a cell rounds every difference)
            const float        out = (std::max)({ std::fabs(a_c.x), std::fabs(a_c.y), std::fabs(a_c.z), std::fabs(lo.x), std::fabs(lo.y), std::fabs(lo.z) });
            const float        r = a_r * 1.0001f + 1e-4f + out * 5e-7f, r2 = r * r;
            const std::int32_t x0 = (std::max)(Cell(a_c.x - r - lo.x, cell), 0), x1 = (std::min)(Cell(a_c.x + r - lo.x, cell), nx - 1);
            const std::int32_t y0 = (std::max)(Cell(a_c.y - r - lo.y, cell), 0), y1 = (std::min)(Cell(a_c.y + r - lo.y, cell), ny - 1);
            for (std::int32_t x = x0; x <= x1; ++x) {
                const float sx = lo.x + float(x) * cell, dx = (std::max)({ sx - a_c.x, 0.0f, a_c.x - (sx + cell) });
                for (std::int32_t y = y0; y <= y1; ++y) {
                    const float sy = lo.y + float(y) * cell, dy = (std::max)({ sy - a_c.y, 0.0f, a_c.y - (sy + cell) });
                    const float d2 = dx * dx + dy * dy;
                    if (d2 > r2) continue;
                    const float        h = std::sqrt(r2 - d2);
                    const std::int32_t z0 = (std::max)(Cell(a_c.z - h - lo.z, cell), 0), z1 = (std::min)(Cell(a_c.z + h - lo.z, cell), nz - 1);
                    if (z1 < z0) continue;
                    const std::size_t col = (std::size_t(x) * std::size_t(ny) + std::size_t(y)) * std::size_t(nz);
                    for (std::uint32_t k = start[col + std::size_t(z0)], e = start[col + std::size_t(z1) + 1]; k < e; ++k) a_f(items[k]);
                }
            }
        }
    };

    // one mesh this frame
    struct Posed
    {
        std::uint32_t              frame = 0;   // bumped by every Skin; 0: never skinned
        std::vector<SkinMat>       K;           // per skin bone
        std::vector<__m128>        cols;        // ... its 4 columns (x, y, z, translation), for the skinning's lanes
        std::vector<float>         scale;       // K's uniform scale
        std::vector<Bound>         world;       // per chunk: its world bound
        std::vector<V3>            p;           // world positions, where stamp == frame
        std::vector<std::uint32_t> stamp;
        std::vector<std::uint8_t>  level;       // 1: a chosen chunk's vertex; 2: only a corner completing its triangles
        std::vector<float>         edgeOf;      // per chunk: its triangles' longest rest edge as far as the pose may stretch it
        std::vector<std::uint32_t> verts;       // skinned this frame
        HashGrid                   grid;
        float                      edge = 0.0f;   // the longest edge a usable triangle may have this frame (the queries' reach)
        float                      stretch = kStretch;   // how far a pose stretches a chunk's edges: learned, frame to frame
        bool                       measured = false;     // every chosen chunk was measured once
        bool                       capped = false;   // the cap cut the reach short
        std::uint32_t              chunks = 0;       // chunks chosen
        // scratch
        mutable std::vector<std::uint32_t> triMark, vertMark, queue;
        mutable std::uint32_t              triStamp = 0, vertStamp = 0;
        std::vector<std::pair<float, std::uint32_t>> cand;
        std::vector<std::uint32_t>                   chosen;
        std::vector<float>                           froOf;    // |K_j - K_d| this frame, for the bone d in froFor[j]
        std::vector<std::uint8_t>                    froFor;
        std::uint32_t                                bonesFrame = 0;   // the frame K was posed (== frame: this frame's - SkinnedAt)

        bool Has(std::uint32_t v) const { return frame != 0 && v < stamp.size() && stamp[v] == frame; }
        bool Chosen(std::uint32_t v) const { return Has(v) && level[v] == 1; }
    };

    // this frame's skinning matrices: bone i's world (CarriedWorlds) * its skin-to-bone
    inline bool PoseBones(const SurfaceMesh& a_m, std::span<const Xf> a_worlds, Posed& a_out)
    {
        const std::size_t nb = a_m.bones.size();
        if (a_worlds.size() != nb) return false;
        a_out.K.resize(nb);
        a_out.cols.resize(nb * 4);
        a_out.scale.resize(nb);
        for (std::size_t i = 0; i < nb; ++i) {
            const Xf k = Mul(a_worlds[i], a_m.bones[i].skinToBone);
            a_out.K[i] = ToMat(k);
            a_out.scale[i] = std::fabs(k.s);
            const float* m = a_out.K[i].m;
            for (int c = 0; c < 4; ++c) a_out.cols[i * 4 + std::size_t(c)] = _mm_setr_ps(m[c], m[4 + c], m[8 + c], 0.0f);
        }
        return true;
    }

    // skins what is within reach: every chunk whose world bound meets a reach sphere (grown by the longest edge, so no
    // triangle reaching into a sphere is cut), nearest first up to a_cap vertices; then the other corners of every
    // triangle a chosen vertex is a corner of. A query uses a triangle only with a chosen corner (its edge is measured).
    // No reach spheres: everything. Returns the vertices skinned
    inline std::uint32_t Skin(const SurfaceMesh& a_m, std::span<const Xf> a_worlds, std::span<const Sphere> a_reach, std::uint32_t a_cap, Posed& a_out)
    {
        auto& o = a_out;
        if (++o.frame == 0) {
            std::fill(o.stamp.begin(), o.stamp.end(), 0u);
            o.frame = 1;
        }
        o.verts.clear();
        o.chosen.clear();
        o.capped = false;
        o.chunks = 0;
        o.edge = 0.0f;
        const std::uint32_t nv = a_m.Vertices();
        if (o.stamp.size() != nv) o.stamp.assign(nv, 0), o.p.assign(nv, V3{}), o.level.assign(nv, 0);
        const std::size_t nc = a_m.chunkBound.size();
        if (nv == 0 || a_m.chunkStart.size() != nc + 1 || a_m.chunkOuterStart.size() != nc + 1 || a_m.chunkTriStart.size() != nc + 1 || a_m.chunkEdge.size() != nc ||
            a_m.chunkWMin.size() != nc || !PoseBones(a_m, a_worlds, o)) {
            o.grid.Build(o.p, o.verts);
            return 0;
        }
        o.bonesFrame = o.frame;   // (its bones posed this frame - a vertex outside every chosen chunk may be skinned alone: SkinnedAt)
        // the whole mesh out of every reach sphere - its bones' box grown by its farthest vertex from a bone weighting it (a
        // vertex is a weighted mean of its bones' carries of it: within that of one of them): none of it skinned (a head's shapes
        // while a hand rests on her belly; the body's own chunks are culled one by one below). The reach is the scan's
        // (SurfaceMesh::reach): never a walk over every vertex in a frame
        if (!a_reach.empty() && a_m.reach >= 0.0f) {
            V3    lo{ 3e38f, 3e38f, 3e38f }, hi{ -3e38f, -3e38f, -3e38f };
            float sm = 0.0f;
            for (const Xf& w : a_worlds) lo = { (std::min)(lo.x, w.t.x), (std::min)(lo.y, w.t.y), (std::min)(lo.z, w.t.z) }, hi = { (std::max)(hi.x, w.t.x), (std::max)(hi.y, w.t.y), (std::max)(hi.z, w.t.z) }, sm = (std::max)(sm, std::fabs(w.s));
            const float grow = a_m.reach * sm * 1.001f + 1e-3f;
            bool        reached = !(std::isfinite(grow) && Finite(lo) && Finite(hi));
            for (const auto& s : a_reach) {
                const V3 q{ std::clamp(s.c.x, lo.x, hi.x), std::clamp(s.c.y, lo.y, hi.y), std::clamp(s.c.z, lo.z, hi.z) };
                reached = reached || Len(s.c - q) <= s.r + grow;
            }
            if (!reached) {
                o.grid.Build(o.p, o.verts);
                return 0;
            }
        }
        // each chunk's world bound. Its vertices are weighted means (weights summing to 1) of their bones' matrices
        // applied to them: they lie within the bound of the spheres those bones carry the rest sphere to; and within the
        // sphere its own bone carries it to, grown by the rest of their weight (at most 1 - the chunk's least own
        // weight) times how far another bone's matrix takes them from it. The smaller of the two
        o.world.assign(nc, Bound{});
        o.edgeOf.assign(nc, 0.0f);
        o.cand.clear();
        // (|K_j - K_d| is the bones' own, the same for every chunk of bone d: worked out once per pair a frame - a
        // bone's chunks come one after another; each influence's carried centre kept for the spread)
        const std::size_t nbk = o.K.size();
        o.froOf.resize(nbk), o.froFor.assign(nbk, 0xFFu);
        std::uint8_t lastD = 0xFFu;
        V3           cjs[256];
        for (std::size_t c = 0; c < nc; ++c) {
            const Bound& b = a_m.chunkBound[c];
            const auto   i0 = a_m.chunkInflStart[c], i1 = a_m.chunkInflStart[c + 1];
            if (b.r < 0.0f || i1 == i0) continue;
            const std::uint8_t d = a_m.chunkBone[c];
            const SkinMat&     Kd = o.K[d];
            const V3           cd = Kd * b.c;
            V3                 mean{};
            float              rmax = 0.0f, smax = 0.0f, other = 0.0f;
            if (d != lastD) std::fill(o.froFor.begin(), o.froFor.end(), std::uint8_t(0xFFu)), lastD = d;
            for (auto k = i0; k < i1; ++k) {
                const std::uint8_t j = a_m.chunkInfl[k];
                const V3           cj = o.K[j] * b.c;
                cjs[k - i0] = cj;
                mean += cj;
                rmax = (std::max)(rmax, b.r * o.scale[j]);
                smax = (std::max)(smax, o.scale[j]);
                if (j == d) continue;
                if (o.froFor[j] != d) {
                    float fro = 0.0f;   // |K_j - K_d| (Frobenius, over the 3 x 3: at least its largest stretch)
                    for (int r = 0; r < 3; ++r)
                        for (int q = 0; q < 3; ++q) fro += (o.K[j].m[r * 4 + q] - Kd.m[r * 4 + q]) * (o.K[j].m[r * 4 + q] - Kd.m[r * 4 + q]);
                    o.froOf[j] = std::sqrt(fro), o.froFor[j] = d;
                }
                other = (std::max)(other, Len(cj - cd) + o.froOf[j] * b.r);
            }
            mean = mean * (1.0f / float(i1 - i0));
            float spread = 0.0f;
            for (auto k = i0; k < i1; ++k) spread = (std::max)(spread, Len(cjs[k - i0] - mean));
            const Bound wa{ mean, spread + rmax }, wb{ cd, b.r * o.scale[d] * 1.0001f + (1.0f - a_m.chunkWMin[c]) * other };
            const Bound w = wb.r < wa.r ? wb : wa;
            o.world[c] = w;
            if (!Finite(w.c) || !std::isfinite(w.r)) continue;
            // grown by its triangles' longest edge (as far as the pose may stretch it): no triangle reaching into a sphere
            // is cut
            const float margin = a_m.chunkEdge[c] * smax * (std::max)(o.stretch, kStretch);
            o.edgeOf[c] = a_m.chunkEdge[c] * smax;
            float key = 0.0f;
            bool        in = a_reach.empty();
            if (!in) {
                key = 3e38f;
                for (const auto& s : a_reach) {
                    const float dd = Len(w.c - s.c);
                    if (dd - w.r - s.r - margin <= 0.0f) in = true, key = (std::min)(key, dd - w.r);
                }
            }
            if (in) o.cand.push_back({ key, static_cast<std::uint32_t>(c) });
        }
        std::sort(o.cand.begin(), o.cand.end());
        // x, y and z in three lanes, each lane the plain code's own sums in its order ((m0 x + m1 y) + m2 z) + m3, times
        // the weight, added on - the same bits, a third of the instructions; the box of what is skinned kept on the way
        __m128     bmin = _mm_set1_ps(3e38f), bmax = _mm_set1_ps(-3e38f);
        const auto cols = o.cols.data();
        o.verts.reserve(nv);
        auto skinAt = [&](std::uint32_t v, const V3& r, const std::array<float, 4>& w, const std::array<std::uint8_t, 4>& bi, std::uint8_t a_level) {
            const __m128 X = _mm_set1_ps(r.x), Y = _mm_set1_ps(r.y), Z = _mm_set1_ps(r.z);
            __m128       acc = _mm_setzero_ps();
            for (int j = 0; j < 4; ++j)
                if (w[j] > 0.0f) {
                    const __m128* c = cols + std::size_t(bi[j]) * 4;
                    const __m128  t = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(c[0], X), _mm_mul_ps(c[1], Y)), _mm_mul_ps(c[2], Z)), c[3]);
                    acc = _mm_add_ps(acc, _mm_mul_ps(t, _mm_set1_ps(w[j])));
                }
            alignas(16) float out[4];
            _mm_store_ps(out, acc);
            const V3 a{ out[0], out[1], out[2] };
            if (!Finite(a)) return;
            bmin = _mm_min_ps(bmin, acc), bmax = _mm_max_ps(bmax, acc);
            o.p[v] = a;
            o.stamp[v] = o.frame;
            o.level[v] = a_level;
            o.verts.push_back(v);
        };
        auto skinVertex = [&](std::uint32_t v, std::uint8_t a_level) {
            if (a_m.category[v] & kCatUnusable) return;
            skinAt(v, a_m.rest[v], a_m.weight[v], a_m.bone[v], a_level);
        };
        // (a chunk's own vertices from their run in skinOrder - a bucket holds none unusable)
        const bool    runs = a_m.skinOrder.size() == a_m.bucket.size();
        std::uint32_t total = 0;
        for (const auto& [key, c] : o.cand) {
            const std::uint32_t c0 = a_m.chunkStart[c], c1 = a_m.chunkStart[c + 1];
            if (total > 0 && total + (c1 - c0) > a_cap) {
                o.capped = true;
                continue;
            }
            total += c1 - c0;
            o.chosen.push_back(c);
            if (runs)
                for (std::uint32_t k = c0; k < c1; ++k) {
                    const auto& sv = a_m.skinOrder[k];
                    skinAt(a_m.bucket[k], sv.rest, sv.weight, sv.bone, 1);
                }
            else
                for (std::uint32_t k = c0; k < c1; ++k) skinVertex(a_m.bucket[k], 1);
        }
        o.chunks = static_cast<std::uint32_t>(o.chosen.size());
        // the other corners of the chosen vertices' triangles (so those are whole)
        for (std::uint32_t c : o.chosen)
            for (std::uint32_t k = a_m.chunkOuterStart[c]; k < a_m.chunkOuterStart[c + 1]; ++k)
                if (!o.Has(a_m.chunkOuter[k])) skinVertex(a_m.chunkOuter[k], 2);
        // how far past its chunk's longest rest edge the pose stretches an edge of those triangles (they are whole: none
        // has an unusable corner): measured on every chosen chunk the first frame, then on a quarter of them a frame in
        // turn; what was seen (x 1.1, easing back 1 % a frame) is the margin and the queries' longest edge
        float seen = 0.0f;
        for (std::uint32_t c : o.chosen) {
            if (o.measured && (c & 3u) != (o.frame & 3u)) continue;
            float ce2 = 0.0f;
            for (std::uint32_t k = a_m.chunkTriStart[c]; k < a_m.chunkTriStart[c + 1]; ++k) {
                const auto& t = a_m.tris[a_m.chunkTri[k]];
                const V3    a = o.p[t[0]], b = o.p[t[1]], d = o.p[t[2]];
                ce2 = (std::max)({ ce2, Dot(b - a, b - a), Dot(d - b, d - b), Dot(a - d, a - d) });
            }
            if (o.edgeOf[c] > 1e-6f) seen = (std::max)(seen, std::sqrt(ce2) / o.edgeOf[c]);
        }
        o.measured = o.measured || !o.chosen.empty();
        // (at most kStretchMost - a bone a physics glitch flings for a frame stretches her triangles hundreds of times: unbounded,
        // that reach would skin her whole body and slow every query while it eased back; bounded, such a frame costs one frame)
        o.stretch = std::clamp((std::max)({ kStretch, o.stretch * 0.99f, std::isfinite(seen) ? seen * 1.1f : kStretch }), kStretch, kStretchMost);
        float edge = 0.0f;
        for (std::uint32_t c : o.chosen) edge = (std::max)(edge, o.edgeOf[c]);
        o.edge = edge * o.stretch * 1.0001f + 1e-4f;
        {
            alignas(16) float b0[4], b1[4];
            _mm_store_ps(b0, bmin), _mm_store_ps(b1, bmax);
            o.grid.Build(o.p, o.verts, V3{ b0[0], b0[1], b0[2] }, V3{ b1[0], b1[1], b1[2] });
        }
        return static_cast<std::uint32_t>(o.verts.size());
    }

    // one vertex where this frame's skinning puts it: skinned already, or now from the bones Skin posed this frame (the very
    // sums Skin's lanes make, to the bit) - nothing written. false: the mesh's bones weren't posed this frame, or it can't be skinned
    inline bool SkinnedAt(const SurfaceMesh& a_m, const Posed& a_ps, std::uint32_t a_v, V3& a_out)
    {
        if (a_ps.frame == 0 || a_ps.bonesFrame != a_ps.frame || a_v >= a_m.Vertices() || a_m.category.size() != a_m.Vertices() || a_m.weight.size() != a_m.Vertices() ||
            a_m.bone.size() != a_m.Vertices() || (a_m.category[a_v] & kCatUnusable))
            return false;
        if (a_ps.Has(a_v)) {
            a_out = a_ps.p[a_v];
            return Finite(a_out);
        }
        const V3&    r = a_m.rest[a_v];
        const auto&  w = a_m.weight[a_v];
        const auto&  bi = a_m.bone[a_v];
        const __m128 X = _mm_set1_ps(r.x), Y = _mm_set1_ps(r.y), Z = _mm_set1_ps(r.z);
        __m128       acc = _mm_setzero_ps();
        for (int j = 0; j < 4; ++j)
            if (w[std::size_t(j)] > 0.0f) {
                if (std::size_t(bi[std::size_t(j)]) * 4 + 3 >= a_ps.cols.size()) return false;
                const __m128* c = a_ps.cols.data() + std::size_t(bi[std::size_t(j)]) * 4;
                const __m128  t = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(c[0], X), _mm_mul_ps(c[1], Y)), _mm_mul_ps(c[2], Z)), c[3]);
                acc = _mm_add_ps(acc, _mm_mul_ps(t, _mm_set1_ps(w[std::size_t(j)])));
            }
        alignas(16) float out[4];
        _mm_store_ps(out, acc);
        a_out = { out[0], out[1], out[2] };
        return Finite(a_out);
    }

    // ------------------------------------------------------------------------------------------------ queries
    struct SkinHit
    {
        bool          ok = false;
        V3            point;                  // on the surface (world)
        V3            normal{ 0, 0, 1 };      // outward, unit: the area-weighted face normals within kNormalDisc
        V3            faceNormal{ 0, 0, 1 };  // the hit triangle's own
        float         dist = 0.0f;            // the query point's signed distance from it (+ outside)
        float         along = 0.0f;           // OutermostAlong: where on the line (x + along * n)
        std::uint32_t tri = 0;
        float         bary[3]{};
        int           layer = -1;             // which of the layers (NearestOf / OutermostAlong); 0 for Nearest
        std::uint8_t  skinBone = 0xFF;        // the dominant skin bone there (into that mesh's bones)
        std::uint8_t  anchor = kNoTracked;    // the nearest animated tracked bone it moves with
        bool          curved = false;         // the quadric fit had enough points
        float         k1 = 0.0f, k2 = 0.0f;   // principal curvatures (1 / units): convex > 0, k1 >= k2
        V3            t1, t2;                 // their directions: unit, tangent (t1 around a limb, t2 along it)
        std::uint16_t fitPoints = 0;
        float         fitRms = 0.0f;
        bool          capsule = false;        // the capsule fallback's
    };

    namespace detail
    {
        inline std::uint32_t NextStamp(std::vector<std::uint32_t>& a_marks, std::uint32_t& a_stamp, std::size_t a_size)
        {
            if (a_marks.size() != a_size) a_marks.assign(a_size, 0), a_stamp = 0;
            if (++a_stamp == 0) {
                std::fill(a_marks.begin(), a_marks.end(), 0u);
                a_stamp = 1;
            }
            return a_stamp;
        }
        inline bool Usable(const SurfaceMesh& m, const Posed& ps, std::uint32_t v, std::uint8_t skip) { return ps.Has(v) && !(m.category[v] & skip); }
        // all corners skinned and none left out, one of them a chosen chunk's (so the frame's edge bound covers it)
        inline bool TriUsable(const SurfaceMesh& m, const Posed& ps, std::uint32_t t, std::uint8_t skip)
        {
            const auto& c = m.tris[t];
            return Usable(m, ps, c[0], skip) && Usable(m, ps, c[1], skip) && Usable(m, ps, c[2], skip) &&
                   (ps.level[c[0]] == 1 || ps.level[c[1]] == 1 || ps.level[c[2]] == 1);
        }
        inline V3 FaceCross(const SurfaceMesh& m, const Posed& ps, std::uint32_t t)
        {
            const auto& c = m.tris[t];
            return Cross(ps.p[c[1]] - ps.p[c[0]], ps.p[c[2]] - ps.p[c[0]]);
        }

        // the closest point on a triangle (Ericson, Real-Time Collision Detection 5.1.5) and its barycentric weights
        inline V3 ClosestOnTriangle(const V3& p, const V3& a, const V3& b, const V3& c, float o[3])
        {
            const V3    ab = b - a, ac = c - a, ap = p - a;
            const float d1 = Dot(ab, ap), d2 = Dot(ac, ap);
            if (d1 <= 0.0f && d2 <= 0.0f) return o[0] = 1, o[1] = 0, o[2] = 0, a;
            const V3    bp = p - b;
            const float d3 = Dot(ab, bp), d4 = Dot(ac, bp);
            if (d3 >= 0.0f && d4 <= d3) return o[0] = 0, o[1] = 1, o[2] = 0, b;
            const float vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f && d1 - d3 > 0.0f) {
                const float v = d1 / (d1 - d3);
                return o[0] = 1 - v, o[1] = v, o[2] = 0, a + ab * v;
            }
            const V3    cp = p - c;
            const float d5 = Dot(ab, cp), d6 = Dot(ac, cp);
            if (d6 >= 0.0f && d5 <= d6) return o[0] = 0, o[1] = 0, o[2] = 1, c;
            const float vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f && d2 - d6 > 0.0f) {
                const float w = d2 / (d2 - d6);
                return o[0] = 1 - w, o[1] = 0, o[2] = w, a + ac * w;
            }
            const float va = d3 * d6 - d5 * d4;
            if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f && (d4 - d3) + (d5 - d6) > 0.0f) {
                const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
                return o[0] = 0, o[1] = 1 - w, o[2] = w, b + (c - b) * w;
            }
            const float sum = va + vb + vc;
            if (!(std::fabs(sum) > 1e-30f)) {   // no area: its nearest corner
                const float da = Dot(ap, ap), db = Dot(bp, bp), dc = Dot(cp, cp);
                if (da <= db && da <= dc) return o[0] = 1, o[1] = 0, o[2] = 0, a;
                if (db <= dc) return o[0] = 0, o[1] = 1, o[2] = 0, b;
                return o[0] = 0, o[1] = 0, o[2] = 1, c;
            }
            const float v = vb / sum, w = vc / sum;
            return o[0] = 1 - v - w, o[1] = v, o[2] = w, a + ab * v + ac * w;
        }

        // N x N normal equations, solved (Gaussian elimination, partial pivoting); false when singular
        template <int N>
        inline bool SolveN(double (&A)[N][N], double (&b)[N], double (&x)[N])
        {
            double scale = 0.0;
            for (int i = 0; i < N; ++i) scale = (std::max)(scale, std::fabs(A[i][i]));
            if (!(scale > 0.0)) return false;
            for (int c = 0; c < N; ++c) {
                int p = c;
                for (int r = c + 1; r < N; ++r)
                    if (std::fabs(A[r][c]) > std::fabs(A[p][c])) p = r;
                if (std::fabs(A[p][c]) < 1e-13 * scale) return false;
                if (p != c) {
                    for (int k = 0; k < N; ++k) std::swap(A[p][k], A[c][k]);
                    std::swap(b[p], b[c]);
                }
                for (int r = c + 1; r < N; ++r) {
                    const double f = A[r][c] / A[c][c];
                    for (int k = c; k < N; ++k) A[r][k] -= f * A[c][k];
                    b[r] -= f * b[c];
                }
            }
            for (int r = N - 1; r >= 0; --r) {
                double s = b[r];
                for (int k = r + 1; k < N; ++k) s -= A[r][k] * x[k];
                x[r] = s / A[r][r];
            }
            return true;
        }

        // the principal curvatures at the hit, from the skinned vertices within kCurvatureRadius in the frame of the hit's
        // normal (u, v tangent, h along it): h = a u^2 + b uv + c v^2 + d u + e v + f + g h^2 by weighted least squares - an
        // implicit quadric, exact on a sphere and a cylinder (a plain height quadric reads a radius-5 cylinder 10 % tight)
        // - then its shape operator at the hit
        inline void Curvature(const SurfaceMesh& m, const Posed& ps, std::uint8_t skip, SkinHit& h)
        {
            const V3    n = h.normal;
            const V3    u = Norm(Cross(n, std::fabs(n.z) < 0.9f ? V3{ 0, 0, 1 } : V3{ 1, 0, 0 }), { 1, 0, 0 });
            const V3    v = Cross(n, u);
            const float R = kCurvatureRadius;
            double      A[7][7]{}, B[7]{}, wsum = 0.0;
            int         count = 0;
            const auto  st = NextStamp(ps.vertMark, ps.vertStamp, m.Vertices());
            ps.queue.clear();
            ps.grid.Visit(h.point, R, [&](std::uint32_t q) {
                if (ps.vertMark[q] == st || !Usable(m, ps, q, skip)) return;
                ps.vertMark[q] = st;
                const V3    d = ps.p[q] - h.point;
                const float r2 = Dot(d, d);
                if (r2 > R * R) return;
                const double du = Dot(d, u), dv = Dot(d, v), hh = Dot(d, n), w = 1.0 - r2 / (R * R) + 1e-3;
                const double phi[7] = { du * du, du * dv, dv * dv, du, dv, 1.0, hh * hh };
                for (int i = 0; i < 7; ++i) {
                    for (int j = 0; j < 7; ++j) A[i][j] += w * phi[i] * phi[j];
                    B[i] += w * phi[i] * hh;
                }
                wsum += w;
                ps.queue.push_back(q);
                ++count;
            });
            h.fitPoints = static_cast<std::uint16_t>((std::min)(count, 65535));
            if (count < 8) return;
            double top = 0.0;
            for (int i = 0; i < 7; ++i) top = (std::max)(top, A[i][i]);
            A[6][6] += 1e-6 * top;   // a flat patch has no h^2 to fit: g stays 0
            double Ac[7][7], Bc[7], x[7];
            std::memcpy(Ac, A, sizeof(A));
            std::memcpy(Bc, B, sizeof(B));
            if (!SolveN(Ac, Bc, x)) return;
            double rss = 0.0;
            for (std::uint32_t q : ps.queue) {
                const V3     d = ps.p[q] - h.point;
                const double du = Dot(d, u), dv = Dot(d, v), hh = Dot(d, n), r2 = Dot(d, d), w = 1.0 - r2 / (R * R) + 1e-3;
                const double f = x[0] * du * du + x[1] * du * dv + x[2] * dv * dv + x[3] * du + x[4] * dv + x[5] + x[6] * hh * hh;
                rss += w * (hh - f) * (hh - f);
            }
            h.fitRms = static_cast<float>(std::sqrt(rss / (std::max)(wsum, 1e-9)));
            // the surface G = quadric - h = 0: tangents (1, 0, d), (0, 1, e); second form = tangents' Hessian / |grad G|
            const double gd = x[3], ge = x[4], gg = x[6];
            const double E = 1 + gd * gd, F = gd * ge, G = 1 + ge * ge, W = std::sqrt(1 + gd * gd + ge * ge);
            const double L = (2 * x[0] + 2 * gg * gd * gd) / W, M = (x[1] + 2 * gg * gd * ge) / W, N = (2 * x[2] + 2 * gg * ge * ge) / W;
            const double det = E * G - F * F;
            if (!(det > 1e-12)) return;
            const double S00 = (G * L - F * M) / det, S01 = (G * M - F * N) / det, S10 = (E * M - F * L) / det, S11 = (E * N - F * M) / det;
            const double tr = S00 + S11, dt = S00 * S11 - S01 * S10, disc = std::sqrt((std::max)(0.0, tr * tr * 0.25 - dt));
            const double lmin = tr * 0.5 - disc, lmax = tr * 0.5 + disc;
            // convex (bending away from the outward normal) is positive: k = -lambda; k1 the larger, from the smaller lambda
            h.k1 = static_cast<float>(-lmin);
            h.k2 = static_cast<float>(-lmax);
            double ea = S01, eb = lmin - S00;
            const double fa = lmin - S11, fb = S10;
            if (ea * ea + eb * eb < fa * fa + fb * fb) ea = fa, eb = fb;
            V3 t1 = ea * ea + eb * eb > 1e-24 ? (u + n * float(gd)) * float(ea) + (v + n * float(ge)) * float(eb) : u;
            t1 = Norm(t1 - n * Dot(t1, n), u);
            h.t1 = t1;
            h.t2 = Norm(Cross(n, t1), v);
            h.curved = std::isfinite(h.k1) && std::isfinite(h.k2);
            if (!h.curved) h.k1 = h.k2 = 0.0f;
        }

        // a hit's normal (the face normals within kNormalDisc, by area, fading out), its sign, its anchor and curvature
        inline void Finish(const SurfaceMesh& m, const Posed& ps, const V3& a_x, std::uint8_t skip, SkinHit& h)
        {
            h.faceNormal = Norm(FaceCross(m, ps, h.tri), { 0, 0, 1 });
            const auto st = NextStamp(ps.triMark, ps.triStamp, m.tris.size());
            ps.queue.clear();
            ps.queue.push_back(h.tri);
            ps.triMark[h.tri] = st;
            V3 sum = FaceCross(m, ps, h.tri);
            for (std::size_t qi = 0; qi < ps.queue.size() && ps.queue.size() < 512; ++qi) {
                for (std::uint32_t c : m.tris[ps.queue[qi]])
                    for (std::uint32_t k = m.ringStart[c]; k < m.ringStart[c + 1]; ++k) {
                        const std::uint32_t t = m.ring[k];
                        if (ps.triMark[t] == st) continue;
                        ps.triMark[t] = st;
                        if (!TriUsable(m, ps, t, skip)) continue;
                        const auto& tc = m.tris[t];
                        const float d = Len((ps.p[tc[0]] + ps.p[tc[1]] + ps.p[tc[2]]) * (1.0f / 3.0f) - h.point);
                        if (d > kNormalDisc) continue;
                        sum += FaceCross(m, ps, t) * (1.0f - d / kNormalDisc);
                        ps.queue.push_back(t);
                    }
            }
            h.normal = Norm(sum, h.faceNormal);
            const V3    d = a_x - h.point;
            const float l = Len(d);
            h.dist = l < 1e-6f ? 0.0f : Dot(d, h.normal) >= 0.0f ? l : -l;
            // the bones there: the corners' weights by the barycentric weights, summed per skin bone and per anchor
            std::uint8_t ids[12], anchors[12];
            float        bw[12]{}, aw[12]{};
            int          nb = 0, na = 0;
            for (int c = 0; c < 3; ++c) {
                const std::uint32_t vtx = m.tris[h.tri][c];
                for (int j = 0; j < 4; ++j) {
                    const float w = h.bary[c] * m.weight[vtx][j];
                    if (!(w > 0.0f)) continue;
                    const std::uint8_t b = m.bone[vtx][j], a = m.bones[b].anchor;
                    int k = 0;
                    while (k < nb && ids[k] != b) ++k;
                    if (k == nb) ids[nb++] = b;
                    bw[k] += w;
                    if (a == kNoTracked) continue;
                    k = 0;
                    while (k < na && anchors[k] != a) ++k;
                    if (k == na) anchors[na++] = a;
                    aw[k] += w;
                }
            }
            int topB = -1, topA = -1;
            for (int k = 0; k < nb; ++k)
                if (topB < 0 || bw[k] > bw[topB]) topB = k;
            for (int k = 0; k < na; ++k)
                if (topA < 0 || aw[k] > aw[topA]) topA = k;
            h.skinBone = topB >= 0 ? ids[topB] : 0xFF;
            h.anchor = topA >= 0 ? anchors[topA] : kNoTracked;
            Curvature(m, ps, skip, h);
        }

        // Möller - Trumbore, both faces: where the line o + t d crosses the triangle
        inline bool RayTriangle(const V3& o, const V3& d, const V3& a, const V3& b, const V3& c, float& t, float bary[3])
        {
            const V3    e1 = b - a, e2 = c - a, pv = Cross(d, e2);
            const float det = Dot(e1, pv);
            if (std::fabs(det) < 1e-12f) return false;
            const float inv = 1.0f / det;
            const V3    tv = o - a;
            const float u = Dot(tv, pv) * inv;
            if (u < -1e-5f || u > 1.0f + 1e-5f) return false;
            const V3    qv = Cross(tv, e1);
            const float v = Dot(d, qv) * inv;
            if (v < -1e-5f || u + v > 1.0f + 1e-5f) return false;
            t = Dot(e2, qv) * inv;
            bary[0] = 1.0f - u - v, bary[1] = u, bary[2] = v;
            return std::isfinite(t);
        }
    }

    // the nearest point within a_maxDist of a_x on one mesh's skinned triangles (none with a corner in a_skip's parts)
    inline SkinHit Nearest(const SurfaceMesh& a_m, const Posed& a_ps, const V3& a_x, float a_maxDist, std::uint8_t a_skip = kSkipArmsAndGenitals)
    {
        SkinHit h;
        if (a_ps.frame == 0 || a_ps.verts.empty() || a_ps.p.size() != a_m.Vertices() || !Finite(a_x) || !(a_maxDist > 0.0f)) return h;
        const std::uint8_t skip = static_cast<std::uint8_t>(a_skip | kCatUnusable);
        // (a corner within its distance + 0.6 of the longest edge, kNearestCorner - the same triangles, fewer looked at)
        const float        edge = kNearestCorner * a_ps.edge, reach = a_maxDist + edge;
        float              dv2 = reach * reach;
        bool               any = false;
        a_ps.grid.Visit(a_x, reach, [&](std::uint32_t v) {
            if (a_m.category[v] & skip) return;
            const V3    d = a_ps.p[v] - a_x;
            const float d2 = Dot(d, d);
            if (d2 <= dv2) dv2 = d2, any = true;
        });
        if (!any) return h;
        // the nearest point's triangle has a corner within its distance + 0.6 of the longest edge: gather from there
        float gather = (std::min)(std::sqrt(dv2), a_maxDist) + edge, best2 = std::numeric_limits<float>::infinity();
        for (int pass = 0; pass < 3; ++pass) {
            const auto st = detail::NextStamp(a_ps.triMark, a_ps.triStamp, a_m.tris.size());
            a_ps.grid.Visit(a_x, gather, [&](std::uint32_t v) {
                if (a_m.category[v] & skip) return;
                const V3 dv = a_ps.p[v] - a_x;
                if (Dot(dv, dv) > gather * gather) return;
                for (std::uint32_t k = a_m.ringStart[v]; k < a_m.ringStart[v + 1]; ++k) {
                    const std::uint32_t t = a_m.ring[k];
                    if (a_ps.triMark[t] == st) continue;
                    a_ps.triMark[t] = st;
                    if (!detail::TriUsable(a_m, a_ps, t, skip)) continue;
                    const auto& c = a_m.tris[t];
                    float       b[3];
                    const V3    q = detail::ClosestOnTriangle(a_x, a_ps.p[c[0]], a_ps.p[c[1]], a_ps.p[c[2]], b);
                    const V3    d = q - a_x;
                    const float d2 = Dot(d, d);
                    if (d2 < best2) best2 = d2, h.tri = t, h.point = q, h.bary[0] = b[0], h.bary[1] = b[1], h.bary[2] = b[2];
                }
            });
            const float need = (std::isfinite(best2) ? (std::min)(std::sqrt(best2), a_maxDist) : a_maxDist) + edge;
            if (need <= gather * 1.0001f) break;
            gather = need;
        }
        if (!(best2 <= a_maxDist * a_maxDist)) return h;
        h.ok = true;
        h.layer = 0;
        detail::Finish(a_m, a_ps, a_x, skip, h);
        return h;
    }

    // a mesh with this frame's skinning: one layer of what an actor shows
    struct Layer
    {
        const SurfaceMesh* mesh = nullptr;
        const Posed*       posed = nullptr;
    };

    // the nearest point over an actor's layers (proxies, collision shells and the like are never one)
    inline SkinHit NearestOf(std::span<const Layer> a_layers, const V3& a_x, float a_maxDist, std::uint8_t a_skip = kSkipArmsAndGenitals)
    {
        SkinHit best;
        for (std::size_t i = 0; i < a_layers.size(); ++i) {
            const auto& l = a_layers[i];
            if (!l.mesh || !l.posed || !IsLayer(l.mesh->role)) continue;
            SkinHit h = Nearest(*l.mesh, *l.posed, a_x, a_maxDist, a_skip);
            if (!h.ok) continue;
            const float d = std::fabs(h.dist), bd = std::fabs(best.dist);
            if (!best.ok || d < bd || (d == bd && l.mesh->role == Role::kSkin)) h.layer = static_cast<int>(i), best = h;
        }
        return best;
    }

    // the outermost surface crossing the line a_x + t a_n (t in [a_tMin, a_tMax]) over an actor's layers: what is seen
    // from outside along a_n - clothes over the skin, the skin where it shows through them. Its normal, bones and
    // curvature are that layer's; dist is a_x's signed distance from it, along = t
    inline SkinHit OutermostAlong(std::span<const Layer> a_layers, const V3& a_x, const V3& a_n, float a_tMin, float a_tMax, std::uint8_t a_skip = kSkipArmsAndGenitals)
    {
        SkinHit     best;
        const V3    n = Norm(a_n);
        const float lenN = Len(n);
        if (!(lenN > 0.5f) || !Finite(a_x) || !(a_tMax >= a_tMin)) return best;
        const std::uint8_t skip = static_cast<std::uint8_t>(a_skip | kCatUnusable);
        const V3           A = a_x + n * a_tMin, B = a_x + n * a_tMax, mid = (A + B) * 0.5f;
        const float        half = 0.5f * (a_tMax - a_tMin);
        for (std::size_t i = 0; i < a_layers.size(); ++i) {
            const auto& l = a_layers[i];
            if (!l.mesh || !l.posed || !IsLayer(l.mesh->role)) continue;
            const SurfaceMesh& m = *l.mesh;
            const Posed&       ps = *l.posed;
            if (ps.frame == 0 || ps.verts.empty() || ps.p.size() != m.Vertices()) continue;
            // (a corner within 0.6 of the longest edge, not all of them within it: the nearest corner of any point of a
            // triangle is within 1 / sqrt(3) of its longest edge - the same triangles, a third of the vertices looked at)
            const float pad = kNearestCorner * ps.edge;
            if (ps.grid.Beyond(mid, half + pad)) continue;
            const auto  st = detail::NextStamp(ps.triMark, ps.triStamp, m.tris.size());
            bool        found = false;
            float       bt = -std::numeric_limits<float>::infinity(), bb[3]{};
            std::uint32_t btri = 0;
            ps.grid.Visit(mid, half + pad, [&](std::uint32_t v) {
                if (m.category[v] & skip) return;
                // within 0.6 of the longest edge of the segment: every triangle crossing it has a corner that near
                const V3    q = ps.p[v];
                const float s = std::clamp(Dot(q - a_x, n), a_tMin, a_tMax);
                const V3    off = q - (a_x + n * s);
                if (Dot(off, off) > pad * pad) return;
                for (std::uint32_t k = m.ringStart[v]; k < m.ringStart[v + 1]; ++k) {
                    const std::uint32_t t = m.ring[k];
                    if (ps.triMark[t] == st) continue;
                    ps.triMark[t] = st;
                    if (!detail::TriUsable(m, ps, t, skip)) continue;
                    const auto& c = m.tris[t];
                    float       tt, b[3];
                    if (!detail::RayTriangle(a_x, n, ps.p[c[0]], ps.p[c[1]], ps.p[c[2]], tt, b) || tt < a_tMin || tt > a_tMax) continue;
                    if (tt > bt) bt = tt, btri = t, bb[0] = b[0], bb[1] = b[1], bb[2] = b[2], found = true;
                }
            });
            if (!found) continue;
            if (best.ok && !(bt > best.along || (bt == best.along && m.role == Role::kSkin))) continue;
            SkinHit h;
            h.ok = true;
            h.layer = static_cast<int>(i);
            h.tri = btri;
            h.bary[0] = bb[0], h.bary[1] = bb[1], h.bary[2] = bb[2];
            h.along = bt;
            h.point = a_x + n * bt;
            detail::Finish(m, ps, a_x, skip, h);
            best = h;
        }
        return best;
    }

    // a spot ON a mesh - one of its triangles and the barycentric weights in it. Its corners are skinned every frame with
    // the very matrices the rest of the skin is (its morphs, its bones, a physics bone's motion as the skin has it): the spot
    // rides that skin exactly and is never laid anew. HitOn: the spot this frame as a hit (its normal, bones and curvature as
    // a query's; a_full false: its point and normal alone); not ok when its triangle isn't skinned this frame (or has a corner in
    // a_skip's parts)
    inline SkinHit HitOn(const SurfaceMesh& a_m, const Posed& a_ps, std::uint32_t a_tri, const float a_bary[3], std::uint8_t a_skip = kSkipArmsAndGenitals, bool a_full = true)
    {
        SkinHit h;
        const std::uint8_t skip = static_cast<std::uint8_t>(a_skip | kCatUnusable);
        if (a_ps.frame == 0 || a_ps.verts.empty() || a_ps.p.size() != a_m.Vertices() || a_tri >= a_m.tris.size() || a_m.category.size() != a_m.Vertices() ||
            !detail::TriUsable(a_m, a_ps, a_tri, skip))
            return h;
        float b[3] = { (std::max)(a_bary[0], 0.0f), (std::max)(a_bary[1], 0.0f), (std::max)(a_bary[2], 0.0f) };
        const float sum = b[0] + b[1] + b[2];
        if (!(sum > 1e-6f) || !std::isfinite(sum)) return h;
        for (float& x : b) x /= sum;
        const auto& c = a_m.tris[a_tri];
        h.point = a_ps.p[c[0]] * b[0] + a_ps.p[c[1]] * b[1] + a_ps.p[c[2]] * b[2];
        if (!Finite(h.point)) return h;
        h.ok = true;
        h.layer = 0;
        h.tri = a_tri;
        h.bary[0] = b[0], h.bary[1] = b[1], h.bary[2] = b[2];
        if (a_full) {
            detail::Finish(a_m, a_ps, h.point, skip, h);
            return h;
        }
        // (its normal alone: the face normals within kNormalDisc by area, fading out - Finish's)
        h.faceNormal = Norm(detail::FaceCross(a_m, a_ps, a_tri), { 0, 0, 1 });
        const auto st = detail::NextStamp(a_ps.triMark, a_ps.triStamp, a_m.tris.size());
        a_ps.queue.clear();
        a_ps.queue.push_back(a_tri);
        a_ps.triMark[a_tri] = st;
        V3 sumN = detail::FaceCross(a_m, a_ps, a_tri);
        for (std::size_t qi = 0; qi < a_ps.queue.size() && a_ps.queue.size() < 512; ++qi)
            for (std::uint32_t v : a_m.tris[a_ps.queue[qi]])
                for (std::uint32_t k = a_m.ringStart[v]; k < a_m.ringStart[v + 1]; ++k) {
                    const std::uint32_t t = a_m.ring[k];
                    if (a_ps.triMark[t] == st) continue;
                    a_ps.triMark[t] = st;
                    if (!detail::TriUsable(a_m, a_ps, t, skip)) continue;
                    const auto& tc = a_m.tris[t];
                    const float d = Len((a_ps.p[tc[0]] + a_ps.p[tc[1]] + a_ps.p[tc[2]]) * (1.0f / 3.0f) - h.point);
                    if (d > kNormalDisc) continue;
                    sumN += detail::FaceCross(a_m, a_ps, t) * (1.0f - d / kNormalDisc);
                    a_ps.queue.push_back(t);
                }
        h.normal = Norm(sumN, h.faceNormal);
        return h;
    }

    namespace detail
    {
        // a point's barycentric weights in a triangle (in its plane)
        inline bool Barycentric(const V3& p, const V3& a, const V3& b, const V3& c, float o[3])
        {
            const V3     v0 = b - a, v1 = c - a, v2 = p - a;
            const double d00 = Dot(v0, v0), d01 = Dot(v0, v1), d11 = Dot(v1, v1), d20 = Dot(v2, v0), d21 = Dot(v2, v1);
            const double den = d00 * d11 - d01 * d01;
            if (!(std::fabs(den) > 1e-18 * (std::max)(1.0, d00 * d11))) return false;
            const double v = (d11 * d20 - d01 * d21) / den, w = (d00 * d21 - d01 * d20) / den;
            o[0] = static_cast<float>(1.0 - v - w), o[1] = static_cast<float>(v), o[2] = static_cast<float>(w);
            return std::isfinite(o[0]) && std::isfinite(o[1]) && std::isfinite(o[2]);
        }
        // the other triangle with the edge u-w (none: the mesh's rim there)
        inline bool AcrossEdge(const SurfaceMesh& m, std::uint32_t a_tri, std::uint32_t u, std::uint32_t w, std::uint32_t& a_out)
        {
            for (std::uint32_t k = m.ringStart[u]; k < m.ringStart[u + 1]; ++k) {
                const std::uint32_t t = m.ring[k];
                if (t == a_tri) continue;
                const auto& c = m.tris[t];
                if (c[0] == w || c[1] == w || c[2] == w) return a_out = t, true;
            }
            return false;
        }
        // ... or across a seam: the same edge on twin corners (vertices at the very place of u and w - a mesh is split along its
        // texture's seams), usable this frame. a_u / a_w: the corners that edge has there
        inline bool AcrossSeam(const SurfaceMesh& m, const Posed& ps, std::uint32_t a_tri, std::uint32_t u, std::uint32_t w, std::uint8_t skip, std::uint32_t& a_out,
            std::uint32_t& a_u, std::uint32_t& a_w)
        {
            constexpr int kMaxTwins = 8;
            std::uint32_t tu[kMaxTwins], tw[kMaxTwins];
            int           nu = 0, nw = 0;
            const float   eps = 1e-3f * (std::max)(1.0f, ps.edge);
            auto          twins = [&](std::uint32_t v, std::uint32_t* a_t, int& a_n) {
                a_t[a_n++] = v;
                const V3 at = ps.p[v];
                ps.grid.Visit(at, eps, [&](std::uint32_t q) {
                    if (q == v || a_n >= kMaxTwins || !ps.Has(q) || (m.category[q] & skip)) return;
                    for (int i = 0; i < a_n; ++i)
                        if (a_t[i] == q) return;
                    const V3 d = ps.p[q] - at;
                    if (Dot(d, d) <= eps * eps) a_t[a_n++] = q;
                });
            };
            twins(u, tu, nu), twins(w, tw, nw);
            for (int i = 0; i < nu; ++i)
                for (int j = 0; j < nw; ++j) {
                    if (i == 0 && j == 0) continue;   // (the edge itself: AcrossEdge's)
                    std::uint32_t t = 0;
                    if (AcrossEdge(m, a_tri, tu[i], tw[j], t) && t != a_tri && TriUsable(m, ps, t, skip)) return a_out = t, a_u = tu[i], a_w = tw[j], true;
                }
            return false;
        }
    }

    // the spot walked over the mesh's surface by a_move (world units; laid on each triangle it crosses, its length kept):
    // triangle to triangle across their shared edges, never off the surface, never onto another mesh. It stops at the mesh's rim
    // and at a triangle not skinned this frame or in a_skip's parts. Returns how far it went (world units)
    inline float WalkOn(const SurfaceMesh& a_m, const Posed& a_ps, std::uint32_t& a_tri, float a_bary[3], const V3& a_move, std::uint8_t a_skip = kSkipArmsAndGenitals)
    {
        const std::uint8_t skip = static_cast<std::uint8_t>(a_skip | kCatUnusable);
        if (a_ps.frame == 0 || a_ps.p.size() != a_m.Vertices() || a_tri >= a_m.tris.size() || a_m.ringStart.size() != a_m.Vertices() + 1 || !Finite(a_move) ||
            !detail::TriUsable(a_m, a_ps, a_tri, skip))
            return 0.0f;
        std::uint32_t t = a_tri;
        float         b[3] = { a_bary[0], a_bary[1], a_bary[2] };
        V3            rem = a_move;
        float         went = 0.0f;
        for (int step = 0; step < 64; ++step) {
            const float L = Len(rem);
            if (!(L > 1e-6f)) break;
            const auto& c = a_m.tris[t];
            const V3    A = a_ps.p[c[0]], B = a_ps.p[c[1]], C = a_ps.p[c[2]];
            const V3    n = Norm(Cross(B - A, C - A));
            V3          r = rem - n * Dot(rem, n);
            const float lr = Len(r);
            if (!(lr > 1e-7f)) break;
            r = r * (L / lr);
            const V3 pos = A * b[0] + B * b[1] + C * b[2];
            float    bq[3];
            if (!detail::Barycentric(pos + r, A, B, C, bq)) break;
            if (bq[0] >= 0.0f && bq[1] >= 0.0f && bq[2] >= 0.0f) {   // (it ends in this triangle)
                b[0] = bq[0], b[1] = bq[1], b[2] = bq[2];
                went += L;
                break;
            }
            // the edge it leaves by: the weight that reaches 0 first
            float f = 1.0f;
            int   e = -1;
            for (int i = 0; i < 3; ++i)
                if (bq[i] < 0.0f) {
                    const float den = b[i] - bq[i];
                    const float fi = den > 1e-12f ? (std::max)(b[i], 0.0f) / den : 0.0f;
                    if (e < 0 || fi < f) f = fi, e = i;
                }
            f = std::clamp(f, 0.0f, 1.0f);
            float be[3];
            for (int i = 0; i < 3; ++i) be[i] = (std::max)(b[i] + (bq[i] - b[i]) * f, 0.0f);
            be[e] = 0.0f;
            const float s = be[0] + be[1] + be[2];
            if (!(s > 1e-9f)) break;
            for (float& x : be) x /= s;
            went += L * f;
            rem = r * (1.0f - f);
            b[0] = be[0], b[1] = be[1], b[2] = be[2];
            std::uint32_t u = c[std::size_t((e + 1) % 3)], w = c[std::size_t((e + 2) % 3)];
            std::uint32_t nt = 0;
            // (over the edge, or over a seam there; else the rim, or skin it may not walk onto: it stops on the edge)
            if (!(detail::AcrossEdge(a_m, t, u, w, nt) && detail::TriUsable(a_m, a_ps, nt, skip)) && !detail::AcrossSeam(a_m, a_ps, t, u, w, skip, nt, u, w)) break;
            const auto& nc = a_m.tris[nt];
            float       nb[3]{};
            for (int i = 0; i < 3; ++i) nb[i] = nc[std::size_t(i)] == u ? be[(e + 1) % 3] : nc[std::size_t(i)] == w ? be[(e + 2) % 3] : 0.0f;
            t = nt;
            b[0] = nb[0], b[1] = nb[1], b[2] = nb[2];
        }
        a_tri = t;
        a_bary[0] = b[0], a_bary[1] = b[1], a_bary[2] = b[2];
        return went;
    }

    // the capsule fallback: the nearest point on the bones' capsules (fitted at the scan, carried by this frame's
    // matrices - PoseBones or Skin must have run), when a shape can't be skinned this frame
    inline SkinHit NearestCapsule(const SurfaceMesh& a_m, const Posed& a_ps, const V3& a_x, float a_maxDist, std::uint8_t a_skip = kSkipArmsAndGenitals)
    {
        SkinHit h;
        if (a_ps.K.size() != a_m.bones.size() || a_m.capsule.size() != a_m.bones.size() || !Finite(a_x)) return h;
        float bestD = a_maxDist;
        for (std::size_t i = 0; i < a_m.bones.size(); ++i) {
            const Capsule& c = a_m.capsule[i];
            if (!c.ok || (a_m.bones[i].category & a_skip)) continue;
            const V3    a = a_ps.K[i] * c.a, b = a_ps.K[i] * c.b, ab = b - a;
            const float r = c.r * a_ps.scale[i], l2 = Dot(ab, ab);
            const float s = l2 > 1e-12f ? std::clamp(Dot(a_x - a, ab) / l2, 0.0f, 1.0f) : 0.0f;
            const V3    q = a + ab * s, d = a_x - q;
            const float dl = Len(d), sd = dl - r;
            if (!(sd < bestD) && h.ok) continue;
            if (!(sd <= a_maxDist)) continue;
            const V3 axis = Norm(ab, { 0, 0, 1 });
            V3       n = dl > 1e-6f ? d * (1.0f / dl) : Norm(Cross(axis, std::fabs(axis.z) < 0.9f ? V3{ 0, 0, 1 } : V3{ 1, 0, 0 }));
            bestD = sd;
            h = SkinHit{};
            h.ok = true;
            h.capsule = true;
            h.layer = 0;
            h.normal = h.faceNormal = n;
            h.point = q + n * r;
            h.dist = sd;
            h.skinBone = static_cast<std::uint8_t>(i);
            h.anchor = a_m.bones[i].anchor;
            const bool cap = s <= 0.0f || s >= 1.0f;
            h.curved = r > 1e-4f;
            h.k1 = h.curved ? 1.0f / r : 0.0f;
            h.k2 = cap ? h.k1 : 0.0f;
            h.t1 = Norm(Cross(axis, n), Norm(Cross(n, { 0, 0, 1 }), { 1, 0, 0 }));
            h.t2 = Norm(Cross(n, h.t1), axis);
        }
        return h;
    }
}
