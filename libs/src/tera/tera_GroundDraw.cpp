#include "tera/tera_GroundDraw.h"

#include <bit>
#include <cmath>
#include <cstring>

namespace tera {
namespace {

/// Length-prefixed bfres string (u16 length followed by null-terminated ASCII text).
struct ResStringView {
    const char* raw;
    const char* c_str() const { return raw + 2; }
};

void WriteTextureUvBlock(TextureUvBlock& out, const TileFractions& fractions, const TexturePlacement& placement,
                         f32 worldSize) {
    const f32 u = static_cast<f32>(placement.u_half);
    const f32 v = static_cast<f32>(placement.v_half);
    const u32 tileDivisions = 1u << placement.node->GetLevel();

    out.uv_scale = fractions.inner[0] * placement.uv_scale;
    out.tile_world_size = worldSize / static_cast<f32>(tileDivisions);
    out.u_offset = std::fma(fractions.inner[0], u, fractions.border[0]);
    out.v_offset = std::fma(fractions.inner[1], v, fractions.border[1]);
}

void WriteEntryTextureBlocks(const GroundStage& stage, const TextureEntry& entry, TextureUvBlock& outMain,
                             TextureUvBlock outExtras[5]) {
    if (entry.main.node != nullptr) {
        WriteTextureUvBlock(outMain, stage.tile_fractions[0], entry.main, stage.world_size);
    }
    for (u32 k = 0; k < stage.output_extra_count; ++k) {
        if (entry.extras[k].node != nullptr) {
            WriteTextureUvBlock(outExtras[k], stage.tile_fractions[1 + k], entry.extras[k], stage.world_size);
        }
    }
}

PatchInverseBlock MakeInverseBlock(const Record& record) {
    const f32 invSize = 1.0f / record.size;
    return {
        invSize,
        invSize,
        std::fma(-record.centre.x, invSize, 0.5f),
        std::fma(-record.centre.y, invSize, 0.5f),
    };
}

template <typename BlockT>
void WriteSharedPatchHeader(const GroundStage& stage, BlockT& block, const Record& record) {
    const ClassRangeParams& classRange = stage.class_params[record.GetDistanceClass()];
    block.level = static_cast<f32>(record.level);
    block.stage_index = static_cast<f32>(stage.stage_index);
    block.lod_inv_span = stage.lod_rows[record.level].inv_span;
    block.lod_start_over_span = stage.lod_rows[record.level].start_over_span;
    block.resolution = record.IsHalfRes() ? stage.half_resolution : stage.full_resolution;
    block.inv_tile_size = stage.inv_tile_size;
    block.pad_44 = 0.0f;
    block.class_scale = classRange.scale;
    block.class_bias = classRange.bias;
}

}  // namespace

__attribute__((weak)) u64 IndexBuffer::GetBufferAddress() const { return 0; }

__attribute__((weak)) bool GridMesh::IsDrawVfuncDefault(u32) const { return true; }

bool ShapeParse(const char* name, u8 pass, ShapeInfo* out) {
    const char* str = ResStringView{name}.c_str();
    auto startsWith = [str](const char* prefix) { return std::strncmp(str, prefix, std::strlen(prefix)) == 0; };

    if (startsWith("Normal")) {
        const char* suffix = str + 6;
        if (std::strncmp(suffix, "Near", 4) == 0) {
            *out = {ShapeKind::kNormalNear, 1u, true, suffix};
            return true;
        }
        if (std::strncmp(suffix, "Middle", 6) == 0) {
            *out = {ShapeKind::kNormalMiddle, 2u, true, suffix};
            return true;
        }
        if (std::strncmp(suffix, "Far", 3) == 0) {
            *out = {ShapeKind::kNormalFar, 4u, true, suffix};
            return true;
        }
        return false;
    }

    if (startsWith("ZOnly")) {
        if (pass != static_cast<u8>(TerrainPass::kDepth)) return false;
        *out = {ShapeKind::kZOnly, 1u, false, str + 5};
        return true;
    }

    if (startsWith("Degeneracy")) {
        const char* axis = str + 10;
        if (std::strcmp(axis, "Y") == 0) {
            *out = {ShapeKind::kSeamZ, 4u, false, axis};
            return true;
        }
        if (std::strcmp(axis, "X") == 0) {
            *out = {ShapeKind::kSeamX, 4u, false, axis};
            return true;
        }
        return false;
    }

    return false;
}

bool ShapeGate(const ShapeInfo& shape, u8 pass, u8 sceneFlags21, bool cascadesDisabled) {
    const bool plainTerrain = (sceneFlags21 & static_cast<u8>(TerrainSceneFlag::kPlain)) != 0;
    const bool isDeformableShape = std::strstr(shape.rest, "Deformable") != nullptr;
    if (isDeformableShape == plainTerrain) return false;

    if (pass == static_cast<u8>(TerrainPass::kCascade)) {
        const bool cascadesEnabled = (sceneFlags21 & static_cast<u8>(TerrainSceneFlag::kCascades)) != 0;
        if (!cascadesEnabled || cascadesDisabled) return false;
    }
    return true;
}

void RecordTextureEntry(GroundStage* stage, TextureEntry* entry, const Record* record) {
    entry->main = record->texture;
    if (stage->extra_descriptors.empty()) return;

    const f32 baseU = static_cast<f32>(record->placement.u_half);
    const f32 baseV = static_cast<f32>(record->placement.v_half);

    s32 extraIdx = 0;
    for (const Descriptor* extraDesc : stage->extra_descriptors) {
        const u8 slot = extraDesc->slot;
        TexturePlacement& out = entry->extras[extraIdx++];

        if (slot == 0xff) {
            out = {record->placement.u_half, record->placement.v_half, record->placement.uv_scale, nullptr};
            continue;
        }

        f32 u = baseU;
        f32 v = baseV;
        f32 scale = record->placement.uv_scale;
        Node* node = record->placement.node;

        while (node != nullptr) {
            const Resource* res = node->FindResource(slot);
            if (res != nullptr && res->IsReady()) break;
            node->AscendUvToParent(u, v, scale);
            node = node->parent;
        }

        out = {Float16(u), Float16(v), scale, node};
    }
}

void RecordBlockWrite(GroundStage* stage, Record* record) {
    if (record->entry != nullptr) return;

    const u32 entryIndex = stage->entry_count++;
    TextureEntry* entry = &stage->entries[static_cast<s32>(entryIndex)];
    TextureEntry* boundedEntry = stage->entries.at(static_cast<s32>(entryIndex));
    RecordTextureEntry(stage, boundedEntry, record);
    if (record->entry != nullptr) return;
    record->entry = boundedEntry;

    auto* block = stage->buffers[0].MapBlock<RecordUniformBlock>(record->index);
    const f32 halfSize = record->size * 0.5f;

    block->size[0] = record->size;
    block->size[1] = record->size;
    block->min_corner[0] = record->centre.x - halfSize;
    block->min_corner[1] = record->centre.y - halfSize;
    for (int i = 0; i < 4; ++i) block->corner_heights[i] = record->corner_heights[i];

    WriteSharedPatchHeader(*stage, *block, *record);
    block->inverse = MakeInverseBlock(*record);
    WriteEntryTextureBlocks(*stage, *entry, block->main_texture, block->extra_textures);
}

void SeamBlockWrite(GroundStage* stage, Seam* seam) {
    const u32 pairIndex = stage->pair_count++;
    const bool recordFirst = (seam->side == NeighbourSide::kPlusX || seam->side == NeighbourSide::kPlusZ);
    Record* first = recordFirst ? seam->record : seam->neighbour;
    Record* second = recordFirst ? seam->neighbour : seam->record;

    if (first->entry == nullptr) RecordBlockWrite(stage, first);
    if (second->entry == nullptr) RecordBlockWrite(stage, second);

    SeamPair* pair = &stage->pairs[static_cast<s32>(pairIndex)];
    pair->first = first->entry;
    pair->second = second->entry;
    SeamPair* boundedPair = stage->pairs.at(static_cast<s32>(pairIndex));
    if (seam->pair != nullptr) return;
    seam->pair = boundedPair;

    auto* block = stage->buffers[1].MapBlock<SeamUniformBlock>(seam->index);
    const Record& rec = *seam->record;
    const f32 size = rec.size;
    const f32 half = size * 0.5f;
    const f32 cx = rec.centre.x;
    const f32 cz = rec.centre.y;
    const f32* h = rec.corner_heights;

    f32 edgeHeights[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    switch (seam->side) {
    case NeighbourSide::kMinusZ:
        block->size[0] = size;
        block->size[1] = 1.0f;
        block->min_corner[0] = cx - half;
        block->min_corner[1] = cz - half;
        edgeHeights[0] = h[0];
        edgeHeights[1] = h[1];
        edgeHeights[2] = h[0];
        edgeHeights[3] = h[1];
        break;
    case NeighbourSide::kMinusX:
        block->size[0] = 1.0f;
        block->size[1] = size;
        block->min_corner[0] = cx - half;
        block->min_corner[1] = cz - half;
        edgeHeights[0] = h[0];
        edgeHeights[1] = h[0];
        edgeHeights[2] = h[2];
        edgeHeights[3] = h[2];
        break;
    case NeighbourSide::kPlusX:
        block->size[0] = 1.0f;
        block->size[1] = size;
        block->min_corner[0] = cx + half;
        block->min_corner[1] = cz - half;
        edgeHeights[0] = h[1];
        edgeHeights[1] = h[1];
        edgeHeights[2] = h[3];
        edgeHeights[3] = h[3];
        break;
    case NeighbourSide::kPlusZ:
        block->size[0] = size;
        block->size[1] = 1.0f;
        block->min_corner[0] = cx - half;
        block->min_corner[1] = cz + half;
        edgeHeights[0] = h[2];
        edgeHeights[1] = h[3];
        edgeHeights[2] = h[2];
        edgeHeights[3] = h[3];
        break;
    }

    for (int i = 0; i < 4; ++i) block->edge_heights[i] = edgeHeights[i];
    WriteSharedPatchHeader(*stage, *block, rec);
    block->first_inverse = MakeInverseBlock(*first);
    WriteEntryTextureBlocks(*stage, *pair->first, block->first_main_texture, block->first_extra_textures);
    block->second_inverse = MakeInverseBlock(*second);
    WriteEntryTextureBlocks(*stage, *pair->second, block->second_main_texture, block->second_extra_textures);
}

u64 UniformGpuAddress(UniformBuffer* buffer, u32 index) {
    return buffer->GetGpuAddress(index);
}

DrawCallArgs MakePatchDrawCall(GridMesh* mesh, s32 baseInstance) {
    DrawCallArgs args{};
    args.base_instance = baseInstance;

    if (!mesh->IsDrawVfuncDefault(0x28)) {
        args.call = PatchDrawCall::kMeshVfunc28;
        return args;
    }
    args.count = mesh->index_count;
    if (!mesh->IsDrawVfuncDefault(0x30)) {
        args.call = PatchDrawCall::kMeshVfunc30;
        return args;
    }
    if (args.count == 0) {
        args.call = PatchDrawCall::kNone;
        return args;
    }

    const IndexBuffer& ib = *mesh->indices;
    args.base_vertex = mesh->base_vertex;
    args.mode = ib.mode;
    args.index_type = ib.index_type;
    args.index_address = ib.GetBufferAddress() + static_cast<u64>(ib.index_size * mesh->first_index);

    if (baseInstance != 0) {
        args.call = PatchDrawCall::kElementsInstanced;
    } else {
        args.call = (args.base_vertex == 0) ? PatchDrawCall::kElements : PatchDrawCall::kElementsBaseVertex;
    }
    return args;
}

GroundDrawsResult BuildGroundDraws(GroundStage* stage, const ShapeInfo& shape, u8 pass, const u64* mask,
                                   u32 resolution, GridMesh* const meshes[6], PatchDraw* outDraws, u32 maxDraws) {
    GroundDrawsResult result{};
    const bool isMainPass =
        (pass == static_cast<u8>(TerrainPass::kMain) || pass == static_cast<u8>(TerrainPass::kMain2));
    result.blend = shape.blend_kind && isMainPass && ((shape.class_mask & 1u) != 0);

    const s32 log2Res = 31 - std::countl_zero(resolution);
    const RecordMask recordMask{mask};

    auto recordDraw = [&](const PatchDraw& draw) {
        if (outDraws != nullptr && result.draw_count < maxDraws) {
            outDraws[result.draw_count] = draw;
        }
        result.draw_count++;

        const DrawCallArgs call = MakePatchDrawCall(meshes[draw.mesh], draw.base_instance);
        if (call.call != PatchDrawCall::kMeshVfunc28 && call.call != PatchDrawCall::kMeshVfunc30) {
            result.vertex_total += call.count - 2;
        }
    };

    if (shape.kind == ShapeKind::kSeamZ || shape.kind == ShapeKind::kSeamX) {
        const bool isXSeam = (shape.kind == ShapeKind::kSeamX);
        const sead::PtrArray<Seam>& seamList = isXSeam ? stage->seams_x : stage->seams_z;

        for (Seam* seam : seamList) {
            Record* rec = seam->record;
            Record* nb = seam->neighbour;
            if (!rec->IsLeaf() || !recordMask.IsVisible(rec->index)) continue;
            if (!nb->IsLeaf() || !recordMask.IsVisible(nb->index)) continue;

            if (seam->pair == nullptr) SeamBlockWrite(stage, seam);
            const u32 halfMesh = (rec->IsHalfRes() || nb->IsHalfRes()) ? 1u : 0u;

            PatchDraw draw{};
            draw.kind = PatchKind::kSeam;
            draw.mesh = static_cast<u8>((isXSeam ? 4u : 2u) + halfMesh);
            draw.base_instance = log2Res - static_cast<s32>(halfMesh);
            draw.record = rec;
            draw.neighbour = nb;
            draw.textures[0] = seam->pair ? seam->pair->first : nullptr;
            draw.textures[1] = seam->pair ? seam->pair->second : nullptr;
            draw.block_address = stage->buffers[1].GetGpuAddress(seam->index);
            draw.block_size = stage->buffers[1].size;
            recordDraw(draw);
        }
        return result;
    }

    for (Record* rec : stage->records) {
        if (!rec->IsLeaf()) continue;
        if (((shape.class_mask >> rec->GetDistanceClass()) & 1u) == 0) continue;
        if (!recordMask.IsVisible(rec->index) || recordMask.IsHidden(rec->index)) continue;

        if (rec->entry == nullptr) RecordBlockWrite(stage, rec);
        const u32 halfMesh = rec->IsHalfRes() ? 1u : 0u;

        PatchDraw draw{};
        draw.kind = PatchKind::kRecord;
        draw.mesh = static_cast<u8>(halfMesh);
        draw.base_instance = log2Res - static_cast<s32>(halfMesh);
        draw.record = rec;
        draw.textures[0] = rec->entry;
        draw.block_address = stage->buffers[0].GetGpuAddress(rec->index);
        draw.block_size = stage->buffers[0].size;
        recordDraw(draw);
    }
    return result;
}

}  // namespace tera
