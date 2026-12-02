#include "tera/tera_GroundSelect.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"
#include "nvn/nvn_Enum.h"
#include "tera/tera_Height.h"

namespace tera {
namespace {

constexpr f32 kLog2E = 1.4426950216293335f;
constexpr f32 kHeightBoundsScale = 65535.0f;
constexpr f32 kFixedHeightScale = 16384.0f;

constexpr u32 kMaxGridLevels = 16;
constexpr u32 kMaxGridCells = 0x640;

/// Child patch centre offset in units of the child's own size.
constexpr f32 kChildCentreOffset[4][2] = {
    {-0.5f, -0.5f},
    {0.5f, -0.5f},
    {-0.5f, 0.5f},
    {0.5f, 0.5f},
};

/// Virtual quarter UV centre within its parent tile.
constexpr f32 kQuarterUvCentre[4][2] = {
    {0.25f, 0.25f},
    {0.75f, 0.25f},
    {0.25f, 0.75f},
    {0.75f, 0.75f},
};

using Vec3 = nn::util::Float3;

Vec3 SubVec3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 AddScaledVec3(const Vec3& a, const Vec3& b, f32 s) { return {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s}; }

f32 Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

f32 DistSq(const Vec3& a, const Vec3& b) {
    const Vec3 d = SubVec3(a, b);
    return (d.x * d.x + d.y * d.y) + d.z * d.z;
}

s32 RoundHalfAwayFromZero(f32 value) {
    return static_cast<s32>(std::lround(value));
}

s32 FloorToS32(f32 value) {
    return static_cast<s32>(std::floor(value));
}

// ---- Residency & Resource Queries ----

bool IsNodeUsable(const GroundStage& stage, const Node* node) {
    const ResidencyBitset bitset = stage.residency->GetActiveBitset();
    if (!bitset.IsResident(node->id)) return false;
    const Resource* resource = node->FindResource(stage.descriptor->slot);
    return resource != nullptr && resource->IsReady();
}

void InvalidatePoolRange(agl::detail::MemoryPool* pool, u64 offset, u64 size) {
    if (pool == nullptr || (pool->GetNvnFlags() & nvn::MemoryPoolFlags_CpuCached) == 0) return;
    const u64 alignedLo = offset & ~0x3full;
    const u64 alignedHi = (offset + size + 0x3full) & ~0x3full;
    tera::InvalidateMappedRange(pool, static_cast<s64>(alignedLo), static_cast<s64>(alignedHi - alignedLo));
}

void InvalidateResourceMemory(Resource* resource) {
    ResourceData* data = resource->data;
    InvalidatePoolRange(data->map0_pool, data->map0_offset, data->map0_size);
    InvalidatePoolRange(data->map1_pool, data->map1_offset, data->map1_size);

    u32 expected = resource->flags;
    const u32 clearMask = ~static_cast<u32>(ResourceFlag::kInvalidate);
    while (!__atomic_compare_exchange_n(&resource->flags, &expected, expected & clearMask, false,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
}

Descriptor* FindSceneDescriptor(const Scene& scene, u8 descriptorId) {
    // The engine's search only skips a count of 0 and steps until its end (!=): a negative count runs on past the
    // array, as this begin / end walk does.
    for (Descriptor* desc : scene.descriptors) {
        if (desc->id == descriptorId) return desc;
    }
    return Descriptor::Default();
}

// ---- Height Bounds & 3D Patch Distance ----

struct HeightRange {
    f32 minY;
    f32 maxY;
};

HeightRange SampleNodeHeightRange(const Node* ancestor, const Resource* resource, const ViewParams& view,
                                  u32 level, f32 uMin, f32 vMin) {
    const s32 depth = static_cast<s32>(level - ancestor->GetLevel());
    f32 normHi;
    f32 normLo;

    if (depth <= 0) {
        normHi = static_cast<f32>(resource->height_hi) / kFixedHeightScale;
        normLo = static_cast<f32>(resource->height_lo) / kFixedHeightScale;
    } else {
        const ResourceData* data = resource->data;
        const s32 mip = std::max<s32>(1, static_cast<s32>(data->height_image.level_count) - depth - 1);
        const HeightBoundsLevel& bounds = data->height_image.levels[mip];

        const f32 fx = (uMin + bounds.offset_x) * static_cast<f32>(bounds.scale_x);
        const f32 fz = (vMin + bounds.offset_z) * static_cast<f32>(bounds.scale_z);
        const s32 maxX = static_cast<s32>(bounds.dim_x) - 1;
        const s32 maxZ = static_cast<s32>(bounds.dim_z) - 1;

        const f32 clampedFx = fx < 0.0f ? 0.0f : (fx + 1.0f > static_cast<f32>(bounds.dim_x) ? static_cast<f32>(maxX) : fx);
        const f32 clampedFz = fz < 0.0f ? 0.0f : (fz + 1.0f > static_cast<f32>(bounds.dim_z) ? static_cast<f32>(maxZ) : fz);
        const s32 ix = std::clamp(FloorToS32(clampedFx), 0, maxX);
        const s32 iz = std::clamp(FloorToS32(clampedFz), 0, maxZ);

        const u32 layerBias = data->height_image.layer_count == 0 ? data->height_image.levels[0].size : 0u;
        const u32 cellIndex = static_cast<u32>(iz) * bounds.dim_x + static_cast<u32>(ix);
        const u8* texel = bounds.texels + (cellIndex * bounds.texel_stride - layerBias);

        u16 rawHi;
        u16 rawLo;
        nn::util::CopyMemory(&rawHi, texel, sizeof(rawHi));
        nn::util::CopyMemory(&rawLo, texel + 2, sizeof(rawLo));
        normHi = static_cast<f32>(rawHi) / kHeightBoundsScale;
        normLo = static_cast<f32>(rawLo) / kHeightBoundsScale;
    }

    const f32 span = view.height_hi - view.height_lo;
    const f32 yA = span * normHi + view.height_lo;
    const f32 yB = span * normLo + view.height_lo;
    return {yB < yA ? yB : yA, yB < yA ? yA : yB};
}

/// Iteratively subdivides a bilinear quad toward the quadrant closest to `eye`
/// (up to 10 halvings, stopping early once the centre moves by less than 1 unit).
Vec3 ClosestPointOnBilinearPatch(Vec3 c00, Vec3 c10, Vec3 c01, Vec3 c11, const Vec3& eye) {
    Vec3 prevCentre = c00;
    Vec3 centre = c00;

    for (s32 iter = 0; iter < 10; ++iter) {
        const Vec3 topEdge = SubVec3(c10, c00);
        const Vec3 botEdge = SubVec3(c11, c01);

        const Vec3 topQuarter = AddScaledVec3(c00, topEdge, 0.25f);
        const Vec3 botQuarter = AddScaledVec3(c01, botEdge, 0.25f);
        const Vec3 topThreeQuarter = AddScaledVec3(c00, topEdge, 0.75f);
        const Vec3 botThreeQuarter = AddScaledVec3(c01, botEdge, 0.75f);

        const Vec3 leftSpan = SubVec3(botQuarter, topQuarter);
        const Vec3 rightSpan = SubVec3(botThreeQuarter, topThreeQuarter);

        const Vec3 q00 = AddScaledVec3(topQuarter, leftSpan, 0.25f);
        const Vec3 q01 = AddScaledVec3(topQuarter, leftSpan, 0.75f);
        const Vec3 q10 = AddScaledVec3(topThreeQuarter, rightSpan, 0.25f);
        const Vec3 q11 = AddScaledVec3(topThreeQuarter, rightSpan, 0.75f);

        const f32 d00 = DistSq(eye, q00);
        const f32 d10 = DistSq(eye, q10);
        const f32 d01 = DistSq(eye, q01);
        const f32 d11 = DistSq(eye, q11);
        const f32 minDist = std::min(std::min(d00, d10), std::min(d01, d11));

        if (minDist == d00) {
            c01 = AddScaledVec3(c00, SubVec3(c01, c00), 0.5f);
            c10 = AddScaledVec3(c00, topEdge, 0.5f);
            c11 = AddScaledVec3(c00, SubVec3(c11, c00), 0.5f);
        } else if (minDist == d10) {
            c00 = AddScaledVec3(c10, SubVec3(c00, c10), 0.5f);
            c01 = AddScaledVec3(c10, SubVec3(c01, c10), 0.5f);
            c11 = AddScaledVec3(c10, SubVec3(c11, c10), 0.5f);
        } else if (minDist == d01) {
            c00 = AddScaledVec3(c01, SubVec3(c00, c01), 0.5f);
            c10 = AddScaledVec3(c01, SubVec3(c10, c01), 0.5f);
            c11 = AddScaledVec3(c01, botEdge, 0.5f);
        } else {
            c00 = AddScaledVec3(c11, SubVec3(c00, c11), 0.5f);
            c10 = AddScaledVec3(c11, SubVec3(c10, c11), 0.5f);
            c01 = AddScaledVec3(c11, SubVec3(c01, c11), 0.5f);
        }

        const Vec3 topMid = AddScaledVec3(c00, SubVec3(c10, c00), 0.5f);
        const Vec3 botMid = AddScaledVec3(c01, SubVec3(c11, c01), 0.5f);
        centre = AddScaledVec3(topMid, SubVec3(botMid, topMid), 0.5f);

        const f32 delta = std::fabs(centre.x - prevCentre.x) + std::fabs(centre.y - prevCentre.y) +
                          std::fabs(centre.z - prevCentre.z);
        prevCentre = centre;
        if (delta < 1.0f) break;
    }
    return centre;
}

/// Closest point on triangle (a, b, c) to query point `p` (Ericson's Voronoi region test).
Vec3 ClosestPointOnTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = SubVec3(b, a);
    const Vec3 ac = SubVec3(c, a);
    const Vec3 ap = SubVec3(p, a);
    const f32 d1 = Dot(ab, ap);
    const f32 d2 = Dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;

    const Vec3 bp = SubVec3(p, b);
    const f32 d3 = Dot(ab, bp);
    const f32 d4 = Dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;

    const Vec3 cp = SubVec3(p, c);
    const f32 d5 = Dot(ab, cp);
    const f32 d6 = Dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;

    const f32 vc = d1 * d4 - d2 * d3;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        return AddScaledVec3(a, ab, d1 / (d1 - d3));
    }

    const f32 vb = d5 * d2 - d6 * d1;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        return AddScaledVec3(a, ac, d2 / (d2 - d6));
    }

    const f32 va = d3 * d6 - d4 * d5;
    const f32 e43 = d4 - d3;
    const f32 e56 = d5 - d6;
    if (va <= 0.0f && e43 >= 0.0f && e56 >= 0.0f) {
        return AddScaledVec3(b, SubVec3(c, b), e43 / (e43 + e56));
    }

    const f32 denom = vc + (va + vb);
    return AddScaledVec3(AddScaledVec3(a, ab, vb / denom), ac, vc / denom);
}

// ---- Quadtree Selection Walk ----

struct SelectionWalk {
    GroundStage* stage;
    ViewParams* view;
    const f32* eye;
    BucketStore* buckets;
    WorkList* lists[2];
    WorkList* activeList;
    LodRange* lodRanges;
    f32 leafSize;
    f32 cullDistance;
    u8 minLevel;
    u8 maxLevel;
    bool classifyDistance;
    s32 recordCounter;
    bool poolOverflowed;
};

void ClassifyRecordDistance(Record* record, u8 baseFlags, const ViewParams& view, f32 nearDist, f32 farDist) {
    u32 cls;
    if (view.class_ranges[1].end < nearDist) {
        cls = 2u;
    } else {
        cls = (view.class_ranges[0].end < nearDist) ? 1u : 0u;
    }
    cls = std::max<u32>(cls, view.min_class) & 3u;

    const u8 preservedFlags = baseFlags & ~static_cast<u8>(RecordFlag::kClassMask);
    record->flags = static_cast<u8>(preservedFlags | cls);

    if (cls < 2u) {
        const f32 promoteThreshold = view.class_ranges[cls + 1u].start;
        if (farDist > promoteThreshold) {
            record->flags = static_cast<u8>(preservedFlags | ((cls + 1u) & 3u));
        }
    }
}

void InsertRecordIntoBucket(BucketStore* store, Record* record) {
    // Non-half records go into the odd bucket for their level; half records into the even bucket.
    u32 bucketIndex = (1u & ~(static_cast<u32>(record->flags) >> 2)) | (static_cast<u32>(record->level) << 1);
    if (bucketIndex >= static_cast<u32>(store->buckets.size())) bucketIndex = 0u;

    Bucket& bucket = store->buckets[static_cast<s32>(bucketIndex)];
    if (bucket.page_count == 0 || bucket.page_count == 128) {
        if (bucket.page_count == 128) bucket.page_count = 0;
        const s32 pageIndex = store->pages_used++;
        Record** page = (static_cast<u32>(pageIndex) < static_cast<u32>(store->pool->pages.size()))
                            ? store->pool->pages.data() + static_cast<s64>(pageIndex) * 128
                            : nullptr;
        bucket.page_index++;
        bucket.pages[bucket.page_index] = page;
    }
    bucket.pages[bucket.page_index][bucket.page_count++] = record;
}

/// Evaluates a single quadtree node or virtual sub-patch, decides whether it is a leaf
/// or should subdivide further, and records visible patches into the level buckets.
/// Returns true if traversal should stop at this patch (leaf, culled, or pool full).
bool TestAndRecordPatch(SelectionWalk& walk, Node* node, Node* ancestor, const f32 centre[2], f32 size, u32 level,
                        u32 parentIndex, f32 u, f32 v, f32 uvScale, f32 heightU, f32 heightV, f32 heightUvSize) {
    GroundStage* stage = walk.stage;
    ViewParams* view = walk.view;
    Resource* resource = ancestor->FindResource(stage->descriptor->slot);
    if (resource->NeedsInvalidate()) InvalidateResourceMemory(resource);

    const f32 halfHeightUv = heightUvSize * 0.5f;
    const f32 huMin = heightU - halfHeightUv;
    const f32 hvMin = heightV - halfHeightUv;
    const HeightRange heightRange = SampleNodeHeightRange(ancestor, resource, *view, level, huMin, hvMin);

    const f32 halfSize = size * 0.5f;
    const f32 minX = centre[0] - halfSize;
    const f32 maxX = centre[0] + halfSize;
    const f32 minZ = centre[1] - halfSize;
    const f32 maxZ = centre[1] + halfSize;

    const f32 eyeX = walk.eye[0];
    const f32 eyeY = walk.eye[1];
    const f32 eyeZ = walk.eye[2];

    f32 nearDist = 0.0f;
    f32 farDist = 0.0f;
    f32 cornerHeights[4] = {eyeY, eyeY, eyeY, eyeY};
    bool isLeaf = true;

    if (view->mode_3d != 1) {
        const f32 closestX = std::clamp(eyeX, minX, maxX);
        const f32 closestZ = std::clamp(eyeZ, minZ, maxZ);
        const f32 dx = eyeX - closestX;
        const f32 dz = eyeZ - closestZ;
        nearDist = std::sqrt(dx * dx + dz * dz);

        if (size >= walk.leafSize && nearDist <= walk.lodRanges[level].end && level <= walk.maxLevel) {
            isLeaf = false;
        }
        if (isLeaf) {
            const f32 farX = (std::fabs(eyeX - minX) < std::fabs(eyeX - maxX)) ? maxX : minX;
            const f32 farZ = (std::fabs(eyeZ - minZ) < std::fabs(eyeZ - maxZ)) ? maxZ : minZ;
            const f32 fdx = eyeX - farX;
            const f32 fdz = eyeZ - farZ;
            farDist = std::sqrt(fdx * fdx + fdz * fdz);
        }
    } else {
        ResourceData* data = resource->data;
        HeightSampler sampler{};
        sampler.image = &data->height_image;
        sampler.unk_08 = 0;
        sampler.unk_09 = 1;
        sampler.texel_info = TextureFormatEntry(data->height_image.levels[0].format)->float_texels;

        const s32 nodeDepth = static_cast<s32>(level - node->GetLevel());
        const s32 coarseMip = static_cast<s32>(data->height_image.level_count) - nodeDepth - 1;
        u32 boundLevel = static_cast<u32>(std::max<s32>(0, coarseMip));

        if (nodeDepth > 0) {
            const f32 huMax = heightU + halfHeightUv;
            const f32 hvMax = heightV + halfHeightUv;
            if (coarseMip >= 1) {
                f32 eyeNorm = (eyeY - view->height_lo) / (view->height_hi - view->height_lo);
                HeightSamplerBounded bounded{&sampler, &boundLevel, view, &eyeNorm};
                cornerHeights[0] = HeightSampleBounded(&bounded, huMin, hvMin);
                cornerHeights[1] = HeightSampleBounded(&bounded, huMax, hvMin);
                cornerHeights[2] = HeightSampleBounded(&bounded, huMin, hvMax);
                cornerHeights[3] = HeightSampleBounded(&bounded, huMax, hvMax);
            } else {
                cornerHeights[0] = HeightSample(view, &sampler, huMin, hvMin);
                cornerHeights[1] = HeightSample(view, &sampler, huMax, hvMin);
                cornerHeights[2] = HeightSample(view, &sampler, huMin, hvMax);
                cornerHeights[3] = HeightSample(view, &sampler, huMax, hvMax);
            }
        } else {
            const f32 normHi = static_cast<f32>(resource->height_hi) / kFixedHeightScale;
            const f32 normLo = static_cast<f32>(resource->height_lo) / kFixedHeightScale;
            const f32 span = view->height_hi - view->height_lo;
            const f32 clamped = std::clamp((eyeY - view->height_lo) / span, normLo, normHi);
            const f32 clampedY = span * clamped + view->height_lo;
            for (f32& h : cornerHeights) h = clampedY;
        }

        const Vec3 eyePos{eyeX, eyeY, eyeZ};
        const Vec3 corners[4] = {
            {minX, cornerHeights[0], minZ},
            {maxX, cornerHeights[1], minZ},
            {minX, cornerHeights[2], maxZ},
            {maxX, cornerHeights[3], maxZ},
        };

        Vec3 closest{};
        if (nodeDepth >= 1) {
            closest = ClosestPointOnBilinearPatch(corners[0], corners[1], corners[2], corners[3], eyePos);
        } else {
            // Pick the 3 corners other than the farthest from the eye and project onto their triangle.
            u32 farthestIdx = 0;
            f32 bestDistSq = Dot(SubVec3(eyePos, corners[0]), SubVec3(eyePos, corners[0]));
            for (u32 i = 1; i < 4; ++i) {
                const Vec3 delta = SubVec3(eyePos, corners[i]);
                const f32 dSq = Dot(delta, delta);
                if (dSq > bestDistSq) {
                    bestDistSq = dSq;
                    farthestIdx = i;
                }
            }
            closest = ClosestPointOnTriangle(eyePos, corners[(farthestIdx + 1u) & 3u],
                                             corners[farthestIdx ^ 2u], corners[((farthestIdx ^ 2u) + 1u) & 3u]);
        }

        const Vec3 diff = SubVec3(eyePos, closest);
        nearDist = std::sqrt(Dot(diff, diff));
        if (size >= walk.leafSize && nearDist <= walk.lodRanges[level].end && level <= walk.maxLevel) {
            isLeaf = false;
        }
        if (isLeaf) {
            f32 maxCornerDistSq = 0.0f;
            for (const Vec3& c : corners) {
                const Vec3 delta = SubVec3(eyePos, c);
                maxCornerDistSq = std::max(maxCornerDistSq, Dot(delta, delta));
            }
            farDist = std::sqrt(maxCornerDistSq);
        }
    }

    if (!(nearDist <= walk.cullDistance)) return true;

    const s32 recordIdx = walk.recordCounter;
    if (recordIdx >= stage->record_pool.size()) {
        walk.poolOverflowed = true;
        return true;
    }
    walk.recordCounter = recordIdx + 1;

    u8 recordFlags = isLeaf ? static_cast<u8>(RecordFlag::kLeaf) : 0u;
    if (level != 0 && walk.lodRanges[level - 1].end < nearDist) {
        recordFlags |= static_cast<u8>(RecordFlag::kHalf);
    }

    Record* record = &stage->record_pool[recordIdx];
    record->index = static_cast<u16>(recordIdx);
    record->parent_index = static_cast<u16>(parentIndex);
    record->level = static_cast<u8>(level);

    const u8 mergedFlags = static_cast<u8>((record->flags & 0xf3u) | recordFlags);
    if (isLeaf && walk.classifyDistance) {
        ClassifyRecordDistance(record, mergedFlags, *view, nearDist, farDist);
    } else {
        record->flags = static_cast<u8>((mergedFlags & 0xfcu) | 2u);
    }

    const f32 halfUvScale = uvScale * 0.5f;
    record->centre = {centre[0], centre[1]};
    record->size = size;
    record->height_min = heightRange.minY;
    record->height_max = heightRange.maxY;
    record->texture.node = nullptr;
    record->placement = {Float16(u - halfUvScale), Float16(v - halfUvScale), uvScale, node};
    record->distance = nearDist;
    record->far_distance = farDist;
    for (int i = 0; i < 4; ++i) {
        record->corner_heights[i] = cornerHeights[i];
        record->neighbours[i] = nullptr;
    }
    record->entry = nullptr;

    InsertRecordIntoBucket(walk.buckets, record);
    return isLeaf;
}

Node* FindUsableAncestor(const GroundStage& stage, Node* start, f32& u, f32& v, f32& scale) {
    Node* ancestor = start;
    while (ancestor != nullptr && !IsNodeUsable(stage, ancestor)) {
        ancestor->AscendUvToParent(u, v, scale);
        ancestor = ancestor->parent;
    }
    return ancestor;
}

void SplitVirtualPatch(SelectionWalk& walk, WorkList* nextList, const WorkItem& item, u32 parentRecordIndex) {
    const f32 childSize = item.size * 0.5f;
    const f32 childUvScale = item.uv[2] * 0.5f;
    const f32 childHeightUvScale = item.height_uv[2] * 0.5f;

    for (int quadrant = 0; quadrant < 4; ++quadrant) {
        WorkItem* child = nextList->alloc();
        if (child == nullptr) continue;

        const f32 ox = kChildCentreOffset[quadrant][0];
        const f32 oz = kChildCentreOffset[quadrant][1];
        child->node = item.node;
        child->ancestor = item.ancestor;
        child->parent_index = parentRecordIndex;
        child->level = item.level + 1u;
        child->centre[0] = childSize * ox + item.centre[0];
        child->centre[1] = childSize * oz + item.centre[1];
        child->size = childSize;
        child->uv[0] = childUvScale * ox + item.uv[0];
        child->uv[1] = childUvScale * oz + item.uv[1];
        child->uv[2] = childUvScale;
        child->height_uv[0] = childHeightUvScale * ox + item.height_uv[0];
        child->height_uv[1] = childHeightUvScale * oz + item.height_uv[1];
        child->height_uv[2] = childHeightUvScale;
        nextList->pushBack(child);
    }
}

void ExpandRealNode(SelectionWalk& walk, WorkList* nextList, const WorkItem& item, u32 parentRecordIndex) {
    Node* node = item.node;
    const f32 halfSize = item.size * 0.5f;
    u32 realChildMask = 0;

    // Enqueue resident real quadtree children first.
    if (node->GetLevel() < walk.minLevel) {
        for (int quadrant = 0; quadrant < 4; ++quadrant) {
            Node* child = node->children[quadrant];
            if (child == nullptr) continue;

            const s32 ascendSteps = std::min<s32>(walk.view->child_ascend, static_cast<s32>(child->GetLevel()));
            Node* checkNode = child;
            for (s32 step = 0; step < ascendSteps; ++step) checkNode = checkNode->parent;
            if (!IsNodeUsable(*walk.stage, checkNode)) continue;

            if (WorkItem* next = nextList->alloc()) {
                next->node = child;
                next->ancestor = nullptr;
                next->parent_index = parentRecordIndex;
                next->level = child->GetLevel();
                next->centre[0] = halfSize * kChildCentreOffset[quadrant][0] + item.centre[0];
                next->centre[1] = halfSize * kChildCentreOffset[quadrant][1] + item.centre[1];
                next->size = halfSize;
                next->uv[0] = next->uv[1] = 0.5f;
                next->uv[2] = 1.0f;
                next->height_uv[0] = next->height_uv[1] = 0.5f;
                next->height_uv[2] = 1.0f;
                nextList->pushBack(next);
            }
            realChildMask |= 1u << quadrant;
        }
        if (realChildMask == 0xfu) return;
    }

    // Any missing quadrants are subdivided virtually from the first usable ancestor.
    f32 parentU = 0.5f;
    f32 parentV = 0.5f;
    f32 quarterHeightScale = 0.5f;
    Node* ancestor = FindUsableAncestor(*walk.stage, node, parentU, parentV, quarterHeightScale);

    const f32 subSize = halfSize * 0.5f;
    const f32 subHeightScale = quarterHeightScale * 0.5f;

    for (int quadrant = 0; quadrant < 4; ++quadrant) {
        if ((realChildMask >> quadrant) & 1u) continue;

        const f32 quarterCentre[2] = {
            halfSize * kChildCentreOffset[quadrant][0] + item.centre[0],
            halfSize * kChildCentreOffset[quadrant][1] + item.centre[1],
        };
        const f32 quarterHeightU = parentU + quarterHeightScale * kChildCentreOffset[quadrant][0];
        const f32 quarterHeightV = parentV + quarterHeightScale * kChildCentreOffset[quadrant][1];
        const f32 quarterU = kQuarterUvCentre[quadrant][0];
        const f32 quarterV = kQuarterUvCentre[quadrant][1];

        const u32 quarterRecordIndex = static_cast<u32>(walk.recordCounter);
        if (TestAndRecordPatch(walk, node, ancestor, quarterCentre, halfSize, item.level + 1u, parentRecordIndex,
                               quarterU, quarterV, 0.5f, quarterHeightU, quarterHeightV, quarterHeightScale)) {
            continue;
        }

        if (nextList->isFull()) continue;
        for (int sub = 0; sub < 4; ++sub) {
            WorkItem* subItem = nextList->alloc();
            if (subItem == nullptr) continue;

            const f32 ox = kChildCentreOffset[sub][0];
            const f32 oz = kChildCentreOffset[sub][1];
            subItem->node = node;
            subItem->ancestor = ancestor;
            subItem->parent_index = quarterRecordIndex;
            subItem->level = item.level + 2u;
            subItem->centre[0] = subSize * ox + quarterCentre[0];
            subItem->centre[1] = subSize * oz + quarterCentre[1];
            subItem->size = subSize;
            subItem->uv[0] = quarterU + 0.25f * ox;
            subItem->uv[1] = quarterV + 0.25f * oz;
            subItem->uv[2] = 0.25f;
            subItem->height_uv[0] = subHeightScale * ox + quarterHeightU;
            subItem->height_uv[1] = subHeightScale * oz + quarterHeightV;
            subItem->height_uv[2] = subHeightScale;
            nextList->pushBack(subItem);
        }
    }
}

void FlushBucketsToStage(GroundStage* stage, BucketStore* buckets, bool overflowed) {
    if (overflowed) {
        for (Record& rec : stage->record_pool) {
            rec.flags &= ~static_cast<u8>(RecordFlag::kLeaf);
        }
        stage->records.clear();
        return;
    }

    // Flatten deepest-level buckets first so each level's leaves form one contiguous run.
    for (s32 b = buckets->buckets.size() - 1; b >= 0; --b) {
        Bucket& bucket = buckets->buckets[b];
        if (bucket.page_count == 0) continue;

        for (s32 p = 0; p < bucket.page_index; ++p) {
            for (s32 e = 0; e < 128 && !stage->records.isFull(); ++e) {
                stage->records.pushBack(bucket.pages[p][e]);
            }
        }
        for (s32 e = 0; e < bucket.page_count && !stage->records.isFull(); ++e) {
            stage->records.pushBack(bucket.pages[bucket.page_index][e]);
        }

        bucket.pages[0] = nullptr;
        bucket.page_index = -1;
        bucket.page_count = 0;
    }
    buckets->pages_used = 0;
}

// ---- Neighbour Grid & Linking ----

Heap* GetThreadHeap(HeapManager* mgr) {
    const auto* state = reinterpret_cast<const ThreadHeapState*>(Thread::GetTlsValue(HeapManager::GetTlsSlot()));
    return state == nullptr ? mgr->root_heap : state->current_heap;
}

NeighbourGrid* CreateHeapNeighbourGrid() {
    Heap* overrideHeap = Heap::GetOverride();
    HeapManager* mgr = HeapManager::GetInstance();

    void* gridMem = (mgr == nullptr) ? Heap::AlignedAlloc(8, sizeof(NeighbourGrid))
                                     : (overrideHeap ? overrideHeap : GetThreadHeap(mgr))->Alloc(sizeof(NeighbourGrid), 8);
    auto* grid = static_cast<NeighbourGrid*>(gridMem);
    grid->levels.setBuffer(0, nullptr);

    void* levelsMem = nullptr;
    if (mgr == nullptr) {
        levelsMem = Heap::AlignedAlloc(8, sizeof(NeighbourLevel) * kMaxGridLevels);
    } else {
        Heap* allocHeap = overrideHeap ? overrideHeap : GetThreadHeap(mgr);
        if (allocHeap == nullptr) return grid;
        levelsMem = allocHeap->Alloc(sizeof(NeighbourLevel) * kMaxGridLevels, 8);
    }

    if (levelsMem != nullptr) {
        grid->levels.setBuffer(static_cast<s32>(kMaxGridLevels), static_cast<NeighbourLevel*>(levelsMem));
        for (NeighbourLevel& level : grid->levels) {
            level.bounds.SetUndef();
        }
    }
    return grid;
}

void DestroyHeapNeighbourGrid(NeighbourGrid* grid) {
    Heap* heap = Heap::GetOverride();
    if (grid->levels.data() != nullptr) {
        Heap::Free(grid->levels.data(), heap);
        grid->levels.setBuffer(0, nullptr);
    }
    Heap::FreeObject(heap, grid);
}

void PopulateNeighbourGrid(GroundStage* stage, NeighbourGrid* grid, u32 maxLevel) {
    u32 presentLevelsMask = 0;
    s32 i = 0;
    const s32 recordCount = stage->records.size();

    while (i < recordCount) {
        s32 firstLeaf = i;
        while (!stage->records[firstLeaf]->IsLeaf()) ++firstLeaf;

        Record* first = stage->records[firstLeaf];
        const u32 level = first->level;
        NeighbourLevel& gridLevel = grid->levels[static_cast<s32>(level)];

        gridLevel.bounds.Set(first->centre);
        gridLevel.cell_size = first->size;
        gridLevel.level = level;

        s32 runEnd = i;
        for (; runEnd < recordCount; ++runEnd) {
            const Record* rec = stage->records[runEnd];
            if (!rec->IsLeaf()) continue;
            if (rec->level != level) break;
            gridLevel.bounds.Extend(rec->centre);
        }

        const nn::util::Float2 extent = gridLevel.bounds.GetSize();
        gridLevel.width = RoundHalfAwayFromZero(extent.x / gridLevel.cell_size) + 1;
        gridLevel.height = RoundHalfAwayFromZero(extent.y / gridLevel.cell_size) + 1;

        const u32 cellCount = static_cast<u32>(gridLevel.width) * static_cast<u32>(gridLevel.height);
        if (cellCount != 0) {
            const u32 clearCount = std::min(cellCount, kMaxGridCells);
            nn::util::FillMemory(gridLevel.cells, 0, clearCount * sizeof(Record*));
        }

        const f32 invCell = 1.0f / gridLevel.cell_size;
        for (s32 k = firstLeaf; k < runEnd; ++k) {
            Record* rec = stage->records[k];
            if (!rec->IsLeaf()) continue;
            const s32 ix = RoundHalfAwayFromZero((rec->centre.x - gridLevel.bounds.min.x) * invCell);
            const s32 iz = RoundHalfAwayFromZero((rec->centre.y - gridLevel.bounds.min.y) * invCell);
            gridLevel.cells[static_cast<u32>(iz * gridLevel.width + ix)] = rec;
        }

        presentLevelsMask |= 1u << (level & 31u);
        i = runEnd;
    }

    for (u32 lvl = 0; lvl <= maxLevel; ++lvl) {
        if (((presentLevelsMask >> (lvl & 31u)) & 1u) == 0) {
            grid->levels[static_cast<s32>(lvl)].width = 0;
            grid->levels[static_cast<s32>(lvl)].height = 0;
        }
    }
}

void LinkSameLevelNeighbours(NeighbourLevel& level) {
    if (level.width < 1 || level.height < 1) return;

    for (s32 row = 0; row < level.height; ++row) {
        const s32 rowOffset = row * level.width;
        const s32 prevRowOffset = (row - 1) * level.width;

        for (s32 col = 0; col < level.width; ++col) {
            Record* current = level.cells[rowOffset + col];
            if (current == nullptr) continue;

            if (col > 0) {
                Record* left = level.cells[rowOffset + col - 1];
                if (left != nullptr) {
                    left->Neighbour(NeighbourSide::kPlusX) = current;
                    current->Neighbour(NeighbourSide::kMinusX) = left;
                }
            }
            if (row > 0) {
                Record* above = level.cells[prevRowOffset + col];
                if (above != nullptr) {
                    above->Neighbour(NeighbourSide::kPlusZ) = current;
                    current->Neighbour(NeighbourSide::kMinusZ) = above;
                }
            }
        }
    }
}

/// Searches one coarser level for any missing neighbours of `record` along edges where
/// `record` aligns with a coarser cell boundary. Returns true once all four sides are linked.
bool LinkFromCoarserLevel(Record* record, const NeighbourLevel& fineLevel, const NeighbourLevel& coarseLevel,
                          u32 levelShift, f32 fineLoX, f32 fineLoZ) {
    const f32 coarseHalf = coarseLevel.cell_size * 0.5f;
    const f32 coarseOriginX = coarseLevel.bounds.min.x - coarseHalf;
    const f32 coarseOriginZ = coarseLevel.bounds.min.y - coarseHalf;
    const f32 invFineCell = 1.0f / fineLevel.cell_size;

    const s32 fineIx = RoundHalfAwayFromZero((fineLoX - coarseOriginX) * invFineCell);
    const s32 fineIz = RoundHalfAwayFromZero((fineLoZ - coarseOriginZ) * invFineCell);
    const s32 coarseX = fineIx >> (levelShift & 31u);
    const s32 coarseZ = fineIz >> (levelShift & 31u);

    if (coarseX < -1 || coarseZ < -1 || coarseX > coarseLevel.width || coarseZ > coarseLevel.height) {
        return false;
    }

    const s32 highMask = static_cast<s32>(0xffffffffu << (levelShift & 31u));
    const s32 lowMask = ~highMask;
    const s32 w = coarseLevel.width;
    const s32 h = coarseLevel.height;

    if (record->Neighbour(NeighbourSide::kMinusX) == nullptr && coarseX >= 1 && coarseZ >= 0 && coarseZ < h &&
        (fineIx & lowMask) == 0) {
        record->Neighbour(NeighbourSide::kMinusX) = coarseLevel.cells[coarseZ * w + (coarseX - 1)];
    }

    if (record->Neighbour(NeighbourSide::kPlusX) == nullptr && coarseX < w - 1 && coarseZ >= 0 && coarseZ < h &&
        (fineIx | highMask) == -1) {
        record->Neighbour(NeighbourSide::kPlusX) = coarseLevel.cells[coarseZ * w + (coarseX + 1)];
    }

    if (record->Neighbour(NeighbourSide::kMinusZ) == nullptr && coarseX >= 0 && coarseX < w && coarseZ >= 1 &&
        coarseZ <= h && (fineIz & lowMask) == 0) {
        record->Neighbour(NeighbourSide::kMinusZ) = coarseLevel.cells[(coarseZ - 1) * w + coarseX];
    }

    if (record->Neighbour(NeighbourSide::kPlusZ) == nullptr) {
        if (coarseX >= 0 && coarseX < w && coarseZ < h - 1 && (fineIz | highMask) == -1) {
            record->Neighbour(NeighbourSide::kPlusZ) = coarseLevel.cells[(coarseZ + 1) * w + coarseX];
        } else if (coarseX != -1) {
            return false;
        }
    }

    return record->Neighbour(NeighbourSide::kMinusX) != nullptr &&
           record->Neighbour(NeighbourSide::kPlusX) != nullptr &&
           record->Neighbour(NeighbourSide::kMinusZ) != nullptr &&
           record->Neighbour(NeighbourSide::kPlusZ) != nullptr;
}

NeighbourGrid* LinkNeighbours(GroundStage* stage, const ViewParams& view) {
    const u32 maxLevel = stage->records[0]->level;
    const bool useHeapWork = (stage->flags & static_cast<u8>(StageFlag::kHeapWork)) != 0;
    NeighbourGrid* grid = useHeapWork
                              ? CreateHeapNeighbourGrid()
                              : &stage->work->grid;

    PopulateNeighbourGrid(stage, grid, maxLevel);

    const bool searchAllCoarserLevels = (view.mode_3d & 1u) != 0;
    for (s32 lvl = static_cast<s32>(maxLevel); lvl >= 0; --lvl) {
        NeighbourLevel& level = grid->levels[lvl];
        LinkSameLevelNeighbours(level);

        if (lvl == 0 || level.width < 1 || level.height < 1) continue;

        const s32 stopLevel = searchAllCoarserLevels ? 0 : std::max<s32>(0, lvl - 1);
        for (s32 row = 0; row < level.height; ++row) {
            for (s32 col = 0; col < level.width; ++col) {
                Record* rec = level.cells[row * level.width + col];
                if (rec == nullptr) continue;

                const f32 half = rec->size * 0.5f;
                const f32 loX = rec->centre.x - half;
                const f32 loZ = rec->centre.y - half;

                for (s32 coarseLvl = lvl - 1, shift = 1; coarseLvl >= stopLevel; --coarseLvl, ++shift) {
                    if (LinkFromCoarserLevel(rec, level, grid->levels[coarseLvl], static_cast<u32>(shift), loX, loZ)) {
                        break;
                    }
                }
            }
        }
    }
    return grid;
}

// ---- Corner Height Stitching (3D Mode) ----

void StitchEdgeHeights(Record* target, const Record* neighbour, int axis, int dstA, int dstB, int srcA, int srcB) {
    const f32 targetSize = target->size;
    const f32 neighbourSize = neighbour->size;
    const f32 targetAxis = axis == 0 ? target->centre.x : target->centre.y;
    const f32 neighbourAxis = axis == 0 ? neighbour->centre.x : neighbour->centre.y;
    const f32 neighbourLo = neighbourAxis - neighbourSize * 0.5f;
    const f32 targetLo = targetAxis - targetSize * 0.5f;
    const f32 targetHi = targetAxis + targetSize * 0.5f;

    const f32 t0 = (targetLo - neighbourLo) / neighbourSize;
    const f32 t1 = (targetHi - neighbourLo) / neighbourSize;
    const f32 hA = neighbour->corner_heights[srcA];
    const f32 hB = neighbour->corner_heights[srcB];
    target->corner_heights[dstA] = (hB - hA) * t0 + hA;
    target->corner_heights[dstB] = (hB - hA) * t1 + hA;
}

void StitchCornerHeights(GroundStage* stage) {
    struct EdgeMapping {
        NeighbourSide side;
        int axis;
        int dstA, dstB;
        int srcA, srcB;
    };
    static constexpr EdgeMapping kEdges[4] = {
        {NeighbourSide::kMinusZ, 0, 0, 1, 2, 3},
        {NeighbourSide::kMinusX, 1, 0, 2, 1, 3},
        {NeighbourSide::kPlusX, 1, 1, 3, 0, 2},
        {NeighbourSide::kPlusZ, 0, 2, 3, 0, 1},
    };

    for (s32 i = stage->records.size() - 1; i >= 0; --i) {
        Record* rec = stage->records[i];
        if (!rec->IsLeaf()) continue;

        // Same-size neighbours first, then differently-sized (coarser) neighbours win on shared edges.
        for (const EdgeMapping& edge : kEdges) {
            Record* nb = rec->Neighbour(edge.side);
            if (nb != nullptr && rec->size == nb->size) {
                StitchEdgeHeights(rec, nb, edge.axis, edge.dstA, edge.dstB, edge.srcA, edge.srcB);
            }
        }
        for (const EdgeMapping& edge : kEdges) {
            Record* nb = rec->Neighbour(edge.side);
            if (nb != nullptr && rec->size != nb->size) {
                StitchEdgeHeights(rec, nb, edge.axis, edge.dstA, edge.dstB, edge.srcA, edge.srcB);
            }
        }
    }
}

// ---- Leaf Texture Placement ----

void ResolveLeafTextures(GroundStage* stage, NeighbourGrid* grid) {
    if ((stage->flags & static_cast<u8>(StageFlag::kHeapWork)) != 0) {
        DestroyHeapNeighbourGrid(grid);
    }

    const ResidencyBitset bitset = stage->residency->GetActiveBitset();
    const Descriptor* desc = stage->descriptor;

    for (Record* rec : stage->records) {
        if (!rec->IsLeaf()) continue;

        // Re-anchor record UV to the first ancestor present in the second residency bitset.
        f32 u = static_cast<f32>(rec->placement.u_half);
        f32 v = static_cast<f32>(rec->placement.v_half);
        f32 scale = rec->placement.uv_scale;
        Node* node = rec->placement.node;
        while (!bitset.IsResidentSecond(node->id)) {
            node->AscendUvToParent(u, v, scale);
            node = node->parent;
        }
        rec->placement = {Float16(u), Float16(v), scale, node};

        // From the re-anchored node, walk up to the first resident ancestor with a ready texture.
        f32 texU = static_cast<f32>(rec->placement.u_half);
        f32 texV = static_cast<f32>(rec->placement.v_half);
        Node* texNode = node;
        while (true) {
            const Resource* res = bitset.IsResident(texNode->id) ? texNode->FindResource(desc->slot) : nullptr;
            if (res != nullptr && res->IsReady()) break;
            texNode->AscendUvToParent(texU, texV, scale);
            texNode = texNode->parent;
        }
        rec->texture = {Float16(texU), Float16(texV), scale, texNode};
    }
}

// ---- Seams & Per-Frame Stage Constants ----

bool NeedsSeam(const Record* rec, const Record* neighbour, u32 recTexLevel, f32 minScale, const LodRanges& ranges) {
    const Node* nbTexNode = neighbour->texture.node;
    if (rec->texture.node == nbTexNode) return false;

    const u32 nbTexLevel = nbTexNode->GetLevel();
    if (neighbour->level == rec->level && nbTexLevel == recTexLevel) return false;

    const u32 nbDrawnLevel = neighbour->level + (neighbour->IsHalfRes() ? 1u : 0u);
    const u32 recDrawnLevel = rec->level + (rec->IsHalfRes() ? 1u : 0u);
    if (nbDrawnLevel == recDrawnLevel && neighbour->distance < rec->distance) return false;

    if (!(neighbour->texture.uv_scale >= minScale)) return true;
    if (nbTexLevel > recTexLevel) return true;

    const s32 texDepthDiff = std::abs(static_cast<s32>((neighbour->level + recTexLevel) - (nbTexLevel + rec->level)));
    if (texDepthDiff != 1) return texDepthDiff != 0;
    if (neighbour->level != rec->level) return true;
    return !(rec->far_distance < ranges.levels[rec->level - 1].start);
}

void EmitSeam(GroundStage* stage, NeighbourSide side, Record* rec, Record* neighbour, u32 recordBase,
              sead::PtrArray<Seam>& list) {
    const s32 index = stage->seams_x.size() + stage->seams_z.size();
    const u32 poolSlot = static_cast<u32>(index) + recordBase;
    Seam* seam = &stage->seam_pool[static_cast<s32>(poolSlot)];
    seam->side = side;
    seam->index = static_cast<u16>(index);
    seam->record = rec;
    seam->neighbour = neighbour;
    seam->pair = nullptr;

    if (poolSlot < static_cast<u32>(stage->seam_pool.size())) {
        list.pushBack(seam);
    }
}

TileFractions CalcTileFractions(const Descriptor& desc) {
    const f32 total = static_cast<f32>(static_cast<u32>(desc.texels) + (static_cast<u32>(desc.border) << 1));
    const f32 inner = static_cast<f32>(desc.texels) / total;
    const f32 border = static_cast<f32>(desc.border) / total;
    return {{inner, inner}, {border, border}};
}

/// The block's current copy is the frame's; its CPU address follows (null without a mapping).
void SelectFrameCopy(agl::UniformBlock& block, u32 frameParity) {
    const u32 copy = frameParity & 0xfu;
    block.SetCopies(static_cast<u8>((block.GetCopies() & 0xfu) | (copy << agl::UniformBlock::kCurrentCopyShift)));

    const agl::GPUMemBlockBase* memory = block.GetMemBlock();
    const agl::detail::MemoryPool* pool = memory != nullptr ? memory->GetMemoryPool() : nullptr;
    const bool mapped = pool != nullptr && pool->GetCpuAddress() != nullptr;
    block.SetCpuAddress(mapped ? block.MapElement(0) : nullptr);
}

void CollectSeamsAndWriteConstants(GroundStage* stage, const Scene& scene, const ViewContext& ctx, u32 stageIndex,
                                   u32 frameParity) {
    const LodRanges& ranges = *stage->GetLodRanges();
    const Descriptor* desc = FindSceneDescriptor(scene, stage->descriptor_id);

    if (!stage->records.empty()) {
        struct SeamSideTarget {
            NeighbourSide side;
            sead::PtrArray<Seam>& list;
        };
        const SeamSideTarget sideTargets[4] = {
            {NeighbourSide::kMinusZ, stage->seams_z},
            {NeighbourSide::kMinusX, stage->seams_x},
            {NeighbourSide::kPlusX, stage->seams_x},
            {NeighbourSide::kPlusZ, stage->seams_z},
        };

        const f32 minScale = static_cast<f32>(ctx.resolution) / static_cast<f32>(desc->texels);
        for (Record* rec : stage->records) {
            if (rec->level == 0) break;
            if (!rec->IsLeaf()) continue;

            const u32 recTexLevel = rec->texture.node->GetLevel();
            for (const SeamSideTarget& target : sideTargets) {
                Record* nb = rec->Neighbour(target.side);
                if (nb != nullptr && NeedsSeam(rec, nb, recTexLevel, minScale, ranges)) {
                    EmitSeam(stage, target.side, rec, nb, ctx.record_base, target.list);
                }
            }
        }
    }
    SeamListSort(stage->seams_z.size(), stage->seams_z.data());
    SeamListSort(stage->seams_x.size(), stage->seams_x.data());

    // LOD morph rows: level 0 maps [end0, 4*end0], levels 1..15 map [start_{k-1}, end_{k-1}].
    {
        const f32 start = ranges.levels[0].end;
        const f32 end = start * 4.0f;
        const f32 span = end - start;
        stage->lod_rows[0] = {start, end, 1.0f / span, start / span};
    }
    for (int k = 1; k < 16; ++k) {
        const f32 start = ranges.levels[k - 1].start;
        const f32 end = ranges.levels[k - 1].end;
        const f32 span = end - start;
        stage->lod_rows[k] = {start, end, 1.0f / span, start / span};
    }

    // Distance class linear remap parameters.
    const ViewParams& view = *ctx.view;
    for (int c = 0; c < 3; ++c) {
        const f32 invSpan = 1.0f / (view.class_ranges[c].end - view.class_ranges[c].start);
        stage->class_params[c].reserved = 0;
        stage->class_params[c].scale = invSpan;
        stage->class_params[c].bias = -(view.class_ranges[c].start * invSpan);
    }

    // Tile and grid resolution constants.
    const Descriptor& ownDesc = *stage->descriptor;
    const f32 tileSize = static_cast<f32>(static_cast<u32>(ownDesc.texels) + (static_cast<u32>(ownDesc.border) << 1));
    const f32 invTile = 1.0f / tileSize;
    stage->tile_size = tileSize;
    stage->inv_tile_size = invTile;
    stage->one_minus_inv_tile_size = 1.0f - invTile;
    stage->half_texel = 0.5f / tileSize;
    stage->world_size = scene.root_size * scene.world_scale;
    stage->stage_index = stageIndex;

    const f32 fullRes = static_cast<f32>(ctx.resolution);
    const f32 halfRes = static_cast<f32>(ctx.resolution >> 1);
    stage->full_resolution = {fullRes, fullRes * 0.5f, 1.0f / fullRes, 2.0f / fullRes};
    stage->half_resolution = {halfRes, halfRes * 0.5f, 1.0f / halfRes, 2.0f / halfRes};

    stage->tile_fractions[0] = CalcTileFractions(ownDesc);
    for (s32 i = 0; i < stage->extra_descriptors.size(); i++) {   // (a count below 1 writes none)
        stage->tile_fractions[1 + i] = CalcTileFractions(*stage->extra_descriptors[i]);
    }
    stage->output_extra_count = static_cast<u32>(stage->extra_descriptors.size());

    SelectFrameCopy(stage->buffers[0], frameParity);
    SelectFrameCopy(stage->buffers[1], frameParity);
    (void)__atomic_exchange_n(&stage->entry_count, 0u, __ATOMIC_RELAXED);
    (void)__atomic_exchange_n(&stage->pair_count, 0u, __ATOMIC_RELAXED);
}

bool SeamCompareGreater(const Seam* a, const Seam* b) {
    const uptr recA = reinterpret_cast<uptr>(a->record);
    const uptr recB = reinterpret_cast<uptr>(b->record);
    if (recA != recB) return recA > recB;
    return reinterpret_cast<uptr>(a->neighbour) > reinterpret_cast<uptr>(b->neighbour);
}

void SiftDownMinHeap(Seam** items, s32 startPos, s32 heapSize, Seam* value) {
    s32 hole = startPos;
    while (hole * 2 <= heapSize) {
        s32 child = hole * 2;
        if (child < heapSize && SeamCompareGreater(items[child - 1], items[child])) {
            ++child;
        }
        Seam* smallestChild = items[child - 1];
        if (!SeamCompareGreater(value, smallestChild)) break;
        items[hole - 1] = smallestChild;
        hole = child;
    }
    items[hole - 1] = value;
}

bool AreRootResourcesReady(const GroundStage& stage, const Node* root) {
    if (root == nullptr) return false;
    const Resource* mainRes = root->FindResource(stage.descriptor->slot);
    const ResidencyBitset bitset = stage.residency->GetActiveBitset();
    if (mainRes == nullptr || !mainRes->IsReady() || !bitset.IsResident(root->id) ||
        !bitset.IsResidentSecond(root->id)) {
        return false;
    }

    auto checkList = [root](const Array<Descriptor*>& list) {
        for (const Descriptor* desc : list) {
            const u8 slot = desc->slot;
            if (((root->resource_mask >> (slot & 31u)) & 1u) == 0) continue;
            const Resource* res = root->FindResource(slot);
            if (res == nullptr || !res->IsReady()) return false;
        }
        return true;
    };
    return checkList(stage.residency->list_a) && checkList(stage.residency->list_b);
}

}  // namespace

u8 GroundSelect(GroundStage* stage, Scene* scene, ViewContext* ctx, u32 stageIndex, u32 frameParity) {
    const u8 active = (stage->flags >> 1) & 1u;
    if (active == 0) return 0;

    // Resolve primary and extra texture descriptors for this stage.
    stage->descriptor = FindSceneDescriptor(*scene, stage->descriptor_id);
    stage->extra_descriptors.clear();
    for (s32 i = 0; i < stage->extra_ids.size(); i++) {   // (a count below 1 resolves none)
        stage->extra_descriptors.pushBack(FindSceneDescriptor(*scene, stage->extra_ids[i]));
    }

    // Derive max virtual subdivision bias from tile texels relative to grid resolution.
    const u32 texelsPerVertex = ctx->resolution == 0 ? 0u : (stage->descriptor->texels / ctx->resolution);
    const s32 levelBias = std::max<s32>(0, RoundHalfAwayFromZero(nn::util::Log(static_cast<f32>(texelsPerVertex)) * kLog2E));

    LodRanges* ranges = stage->GetLodRanges();
    ViewParams* view = ctx->view;

    if (AreRootResourcesReady(*stage, scene->root)) {
        const bool useHeapWork = (stage->flags & static_cast<u8>(StageFlag::kHeapWork)) != 0;
        const WorkParts work = useHeapWork ? GroundWorkCreate(stage)
                                           : WorkParts{stage->work->buckets,
                                                       {&stage->work->lists[0], &stage->work->lists[1]}};

        SelectionWalk walk{};
        walk.stage = stage;
        walk.view = view;
        walk.eye = ctx->eye;
        walk.buckets = work.buckets;
        walk.lists[0] = work.lists[0];
        walk.lists[1] = work.lists[1];
        walk.activeList = work.lists[0];
        walk.lodRanges = ranges->levels;
        walk.leafSize = ranges->leaf_size;
        walk.cullDistance = view->cull_distance;
        walk.minLevel = static_cast<u8>(std::min<s32>(scene->max_level, view->min_level_cap));
        walk.maxLevel = static_cast<u8>(std::min<s32>(scene->max_level, view->max_level_cap) + levelBias);
        walk.classifyDistance = (scene->flags & static_cast<u32>(SceneFlag::kClassify)) != 0;
        walk.recordCounter = static_cast<s32>(ctx->record_base);
        walk.poolOverflowed = false;

        // Seed the breadth-first walk with the root node.
        work.lists[0]->clear();
        if (WorkItem* rootItem = work.lists[0]->alloc()) {
            const f32 scale = scene->world_scale;
            rootItem->node = scene->root;
            rootItem->ancestor = nullptr;
            rootItem->parent_index = 0;
            rootItem->level = scene->root->GetLevel();
            rootItem->centre[0] = scale * scene->root_x + scene->offset_x;
            rootItem->centre[1] = scale * scene->root_z + scene->offset_z;
            rootItem->size = scale * scene->root_size;
            rootItem->uv[0] = rootItem->uv[1] = 0.5f;
            rootItem->uv[2] = 1.0f;
            rootItem->height_uv[0] = rootItem->height_uv[1] = 0.5f;
            rootItem->height_uv[2] = 1.0f;
            work.lists[0]->pushBack(rootItem);
        }

        u32 listIndex = 0;
        while (!walk.activeList->empty()) {
            WorkList* currentList = walk.activeList;
            listIndex ^= 1u;
            WorkList* nextList = walk.lists[listIndex];
            walk.activeList = nextList;
            nextList->clear();

            for (WorkItem* itemPtr : *currentList) {
                const WorkItem& item = *itemPtr;
                Node* node = item.node;

                if (item.level != node->GetLevel()) {
                    const u32 thisRecordIdx = static_cast<u32>(walk.recordCounter);
                    if (!TestAndRecordPatch(walk, node, item.ancestor, item.centre, item.size, item.level,
                                            item.parent_index, item.uv[0], item.uv[1], item.uv[2],
                                            item.height_uv[0], item.height_uv[1], item.height_uv[2])) {
                        SplitVirtualPatch(walk, nextList, item, thisRecordIdx);
                    }
                    continue;
                }

                if (!node->HasData()) continue;

                f32 heightU = 0.5f;
                f32 heightV = 0.5f;
                f32 heightScale = 1.0f;
                Node* ancestor = FindUsableAncestor(*stage, node, heightU, heightV, heightScale);

                const u32 thisRecordIdx = static_cast<u32>(walk.recordCounter);
                if (!TestAndRecordPatch(walk, node, ancestor, item.centre, item.size, item.level,
                                        item.parent_index, 0.5f, 0.5f, 1.0f, heightU, heightV, heightScale)) {
                    ExpandRealNode(walk, nextList, item, thisRecordIdx);
                }
            }
        }

        FlushBucketsToStage(stage, work.buckets, walk.poolOverflowed);
        if (useHeapWork) GroundWorkDestroy(stage, work);
    }

    if (!stage->records.empty()) {
        NeighbourGrid* grid = LinkNeighbours(stage, *view);
        if ((view->mode_3d & 1u) != 0) StitchCornerHeights(stage);

        for (Record* rec : stage->records) {
            if (rec->IsHalfRes()) rec->level = static_cast<u8>(rec->level - 1);
        }
        ResolveLeafTextures(stage, grid);
    }

    CollectSeamsAndWriteConstants(stage, *scene, *ctx, stageIndex, frameParity);
    return active;
}

void SeamListSort(s32 count, Seam** items) {
    if (count < 2) return;

    // Build a min-heap so repeated extraction places elements in descending order.
    for (s32 i = count / 2; i >= 1; --i) {
        SiftDownMinHeap(items, i, count, items[i - 1]);
    }
    for (s32 end = count; end > 1; --end) {
        Seam* displaced = items[end - 1];
        items[end - 1] = items[0];
        SiftDownMinHeap(items, 1, end - 1, displaced);
    }
}

}  // namespace tera
