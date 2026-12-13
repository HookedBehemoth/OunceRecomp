#include "tera/tera_GroundDraw.h"

#include <bit>
#include <cstring>

#include <algorithm>
#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawRecord.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderJob.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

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
    out.u_offset = nn::util::math::fma(u, fractions.inner[0], fractions.border[0]);
    out.v_offset = nn::util::math::fma(v, fractions.inner[1], fractions.border[1]);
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
        nn::util::math::fma(-record.centre.x, invSize, 0.5f),
        nn::util::math::fma(-record.centre.y, invSize, 0.5f),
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
    block.unk_44 = classRange.unk_04;
    block.class_scale = classRange.scale;
    block.class_bias = classRange.bias;
}

}  // namespace

bool ShapeParse(const char* name, TerrainPass pass, ShapeInfo* out) {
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
        if (pass != TerrainPass::kDepth) return false;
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

bool ShapeGate(const ShapeInfo& shape, TerrainPass pass, u8 sceneFlags21, bool cascadesDisabled) {
    const bool plainTerrain = (sceneFlags21 & static_cast<u8>(TerrainSceneFlag::kPlain)) != 0;
    const bool isDeformableShape = std::strstr(shape.rest, "Deformable") != nullptr;
    if (isDeformableShape == plainTerrain) return false;

    if (pass == TerrainPass::kCascade) {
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

    for (s32 i = 0; i < stage->extra_descriptors.size(); i++) {
        const u8 slot = stage->extra_descriptors[i]->slot;
        TexturePlacement& out = entry->extras[i];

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

    // (draw jobs of several threads meet here: an entry each, and the first one's counts)
    const s32 entryIndex = static_cast<s32>(nn::os::AtomicRef<u32>(stage->entry_count).fetch_add(1));
    TextureEntry* entry = &stage->entries[entryIndex];
    TextureEntry* boundedEntry = stage->entries.at(entryIndex);
    RecordTextureEntry(stage, boundedEntry, record);
    TextureEntry* none = nullptr;
    if (!nn::os::AtomicRef<TextureEntry*>(record->entry).compare_exchange_strong(none, boundedEntry)) return;

    auto* block = reinterpret_cast<RecordUniformBlock*>(stage->buffers[0].MapElement(record->index));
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
    const s32 pairIndex = static_cast<s32>(nn::os::AtomicRef<u32>(stage->pair_count).fetch_add(1));
    const bool recordFirst = (seam->side == NeighbourSide::kPlusX || seam->side == NeighbourSide::kPlusZ);
    Record* first = recordFirst ? seam->record : seam->neighbour;
    Record* second = recordFirst ? seam->neighbour : seam->record;

    if (first->entry == nullptr) RecordBlockWrite(stage, first);
    if (second->entry == nullptr) RecordBlockWrite(stage, second);

    SeamPair* pair = &stage->pairs[pairIndex];
    pair->first = first->entry;
    pair->second = second->entry;
    SeamPair* boundedPair = stage->pairs.at(pairIndex);
    SeamPair* none = nullptr;
    if (!nn::os::AtomicRef<SeamPair*>(seam->pair).compare_exchange_strong(none, boundedPair)) return;

    auto* block = reinterpret_cast<SeamUniformBlock*>(stage->buffers[1].MapElement(seam->index));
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

bool IsRecordDrawn(const Record& record, const ShapeInfo& shape, RecordMask mask) {
    if (!record.IsLeaf()) return false;
    if (((shape.class_mask >> record.GetDistanceClass()) & 1u) == 0) return false;
    return mask.IsVisible(record.index) && !mask.IsHidden(record.index);
}

bool IsSeamDrawn(const Seam& seam, RecordMask mask) {
    if (!seam.record->IsLeaf() || !mask.IsVisible(seam.record->index)) return false;
    return seam.neighbour->IsLeaf() && mask.IsVisible(seam.neighbour->index);
}

GroundDrawsResult BuildGroundDraws(GroundStage* stage, const ShapeInfo& shape, TerrainPass pass, const u64* mask,
                                   u32 resolution, GridMesh* const meshes[6], PatchDraw* outDraws, u32 maxDraws) {
    GroundDrawsResult result{};
    const bool isMainPass = (pass == TerrainPass::kMain || pass == TerrainPass::kMain2);
    result.blend = shape.blend_kind && isMainPass && ((shape.class_mask & 1u) != 0);

    const s32 log2Res = 31 - std::countl_zero(resolution);
    const RecordMask recordMask{mask};

    auto recordDraw = [&](const PatchDraw& draw) {
        if (outDraws != nullptr && result.draw_count < maxDraws) {
            outDraws[result.draw_count] = draw;
        }
        result.draw_count++;

        result.vertex_total += static_cast<s32>(meshes[draw.mesh]->index_count) - 2;
    };

    if (shape.kind == ShapeKind::kSeamZ || shape.kind == ShapeKind::kSeamX) {
        const bool isXSeam = (shape.kind == ShapeKind::kSeamX);
        const sead::PtrArray<Seam>& seamList = isXSeam ? stage->seams_x : stage->seams_z;

        for (Seam* seam : seamList) {
            Record* rec = seam->record;
            Record* nb = seam->neighbour;
            if (!IsSeamDrawn(*seam, recordMask)) continue;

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
            draw.block_address = stage->buffers[1].GetElementGpuAddress(seam->index);
            draw.block_size = stage->buffers[1].GetSize();
            recordDraw(draw);
        }
        return result;
    }

    for (Record* rec : stage->records) {
        if (!IsRecordDrawn(*rec, shape, recordMask)) continue;

        if (rec->entry == nullptr) RecordBlockWrite(stage, rec);
        const u32 halfMesh = rec->IsHalfRes() ? 1u : 0u;

        PatchDraw draw{};
        draw.kind = PatchKind::kRecord;
        draw.mesh = static_cast<u8>(halfMesh);
        draw.base_instance = log2Res - static_cast<s32>(halfMesh);
        draw.record = rec;
        draw.textures[0] = rec->entry;
        draw.block_address = stage->buffers[0].GetElementGpuAddress(rec->index);
        draw.block_size = stage->buffers[0].GetSize();
        recordDraw(draw);
    }
    return result;
}



// The baked ambient occlusion, the baked light and the custom textures
u8 g_ExtraDescriptorIds[3] = {0x8a, 0x92, 0x9a};

namespace {

constexpr u32 kTextureSlots = 32;
constexpr s32 kNoSlot = -1;
constexpr u8 kGroundDescriptor = 0;
constexpr u8 kExtra0Descriptor = 8;
constexpr u8 kExtra1Descriptor = 1;
constexpr u32 kTerrainFlags = 0xc;
constexpr u32 kTerrainOverrideMode = 0xfe;
constexpr u8 kDepthLess = 3;

const Descriptor* FindDescriptor(const Scene& scene, u8 id) {
    for (s32 i = 0; i < scene.descriptors.size(); i++) {
        if (scene.descriptors[i]->id == id) return scene.descriptors[i];
    }
    return Descriptor::Default();
}

/// The textures bound for one shape: what each of the program's texture slots holds.
class ShapeTextures {
public:
    ShapeTextures(const ShapeProgram& program, const ShapeMaterial& material, agl::DrawHolder& holder)
        : m_Program(program), m_Material(material), m_Holder(holder) {
        std::fill(m_Samplers, m_Samplers + kTextureSlots, kNoSlot);
        for (s32 i = 0; i < program.sampler_count; i++) m_Samplers[program.samplers[i].texture_slot] = i;
    }

    /// The slot, or none when the program does not sample it
    s32 FindSlot(s32 slot) const { return slot != kNoSlot && m_Samplers[slot] != kNoSlot ? slot : kNoSlot; }

    void Bind(s32 slot, const agl::TexData& texture) {
        if (slot == kNoSlot) return;
        m_Textures[slot] = &texture;
        BindSampler(m_Samplers[slot]);
    }

    /// The node's texture of the descriptor, unless the slot already holds the node's
    void BindNode(s32 slot, const Node* node, const Descriptor& descriptor) {
        if (slot == kNoSlot || m_Nodes[slot] == node) return;
        m_Nodes[slot] = node;
        Bind(slot, node->FindResource(descriptor.slot)->data->texture);
    }

private:
    void BindSampler(s32 sampler) {
        const ProgramSampler& s = m_Program.samplers[sampler];
        const agl::TexData* texture = m_Textures[s.texture_slot];
        if (texture == nullptr) {
            const MaterialTexture* own = m_Material.textures[s.texture_slot];
            texture = own != nullptr ? own->data : nullptr;
        }
        if (texture == nullptr) return;
        const nn::gfx::DescriptorSlot samplerId = m_Program.resource->sampler_ids[s.texture_slot];
        if (!texture->slot.IsValid() || !samplerId.IsValid()) return;
        agl::BindTextureIds(m_Holder.pCommands, s.location, static_cast<s32>(texture->slot.GetIndex()), static_cast<u16>(samplerId.GetIndex()));
    }

    const ShapeProgram& m_Program;
    const ShapeMaterial& m_Material;
    agl::DrawHolder& m_Holder;
    s32 m_Samplers[kTextureSlots];
    const Node* m_Nodes[kTextureSlots] = {};
    const agl::TexData* m_Textures[kTextureSlots] = {};
};

}  // namespace

const DrawGlobals* DrawGlobals::GetInstance() { return static_cast<const DrawGlobals*>(hr_pDrawGlobals); }
DrawGlobals& DrawGlobals::Get() { return *const_cast<DrawGlobals*>(GetInstance()); }
const TerrainManager* TerrainManager::GetInstance() {
    return static_cast<const TerrainManager*>(hr_pTerrainManager);
}

bool DrawGlobals::IsTerrainDrawn() const {
    if ((flags & kTerrainFlags) != kTerrainFlags || busy != 0) return false;
    if ((config->flags & 1u) == 0) return false;
    if (draw_override == nullptr) return true;
    return (draw_override->flags & 1u) == 0 && draw_override->mode == kTerrainOverrideMode;
}

void Drawable::DrawShape(u32 viewIndex, const DrawArgs& args) {
    agl::DrawContext* ctx = args.ctx;
    auto& holder = *reinterpret_cast<agl::DrawHolder*>(ctx->pJob);
    const auto pass = static_cast<TerrainPass>(ctx->passByte);
    const Scene* scene = drawer;
    const DrawerUnit* unit = static_cast<const DrawerUnit*>(scene->view_slots[0]);
    const DrawViewEntry& entry = scene->views[viewIndex < static_cast<u32>(scene->views.size()) ? static_cast<s32>(viewIndex) : 0];
    const DrawView& view = *entry.view;
    const DrawGlobals& globals = *DrawGlobals::GetInstance();
    const TerrainManager& manager = *TerrainManager::GetInstance();
    GridMesh* const* meshes = pass == TerrainPass::kAltMeshes ? manager.cube_meshes : view.meshes;

    if (!globals.IsTerrainDrawn()) return;
    if ((view.flags & DrawView::Flag_NoDraw) != 0 || scene->root == nullptr) return;

    GroundStage* stage = nullptr;
    for (s32 i = 0; i < view.stages.size(); i++) {
        if (static_cast<const StageHeader*>(view.stages[i])->type == kGroundStageType) {
            stage = static_cast<GroundStage*>(view.stages[i]);
            break;
        }
    }

    const u32* materials = unit->material_indices;
    const u32* found = std::find(materials, materials + DrawerUnit::kMaterialCount, args.shape->material_index);
    if (found == materials + DrawerUnit::kMaterialCount) return;
    const MaterialTextureSlots& unitSlots = unit->texture_slots[found - materials];

    ShapeInfo shape;
    if (!ShapeParse(args.shape->GetName(), pass, &shape)) return;
    if (args.locations == nullptr || args.locations->table == nullptr) return;
    const LocationTable& locations = *args.locations->table;
    if (!ShapeGate(shape, pass, scene->settings->flags, manager.cascades_disabled)) return;

    MaskCacheArgs lookup;
    lookup.cache = &cache;
    lookup.drawer_view = viewIndex;
    lookup.ctx = ctx;
    lookup.cameras = static_cast<const CameraTable*>(ctx->pRenderPass);
    lookup.workers = globals.config->workers;
    lookup.deformables = &scene->deformables;
    lookup.occluder = entry.occluder;
    lookup.stage = stage;
    lookup.alt_far = manager.cube_far;
    lookup.cascades = globals.config->cascades;
    const RecordMask mask{MaskCacheLookup(lookup)->mask};

    const auto& program = *static_cast<const ShapeProgram*>(args.shape->resource->passes[ctx->passByte].pProgram);
    ShapeTextures bound(program, args.shape->GetMaterial(), holder);
    agl::record::BindBlock(entry.view_block, holder, locations.GetBlockLocation(unit->view_block), 0);

    const s32 ground = bound.FindSlot(unitSlots.ground);
    const s32 groundSecond = bound.FindSlot(unitSlots.ground_second);
    const s32 extraSlots[5] = {bound.FindSlot(unitSlots.extra0), bound.FindSlot(unitSlots.extra1),
                               bound.FindSlot(unitSlots.extra2), bound.FindSlot(unitSlots.extra3),
                               bound.FindSlot(unitSlots.extra4)};
    const Descriptor& groundDescriptor = *FindDescriptor(*scene, kGroundDescriptor);
    const Descriptor* extraDescriptors[5] = {
        FindDescriptor(*scene, kExtra0Descriptor),       FindDescriptor(*scene, kExtra1Descriptor),
        FindDescriptor(*scene, g_ExtraDescriptorIds[0]), FindDescriptor(*scene, g_ExtraDescriptorIds[1]),
        FindDescriptor(*scene, g_ExtraDescriptorIds[2]),
    };
    auto bindExtras = [&](const TextureEntry& textures) {
        for (u32 k = 0; k < 5; k++) {
            const Node* node = textures.extras[k].node;
            if (k >= 2 && node == nullptr) continue;   // the drawer's own texture stays
            bound.BindNode(extraSlots[k], node, *extraDescriptors[k]);
        }
    };

    meshes[0]->BeginPrimitiveRestart(holder);
    for (u32 k = 0; k < 3; k++) bound.Bind(extraSlots[2 + k], textures[k].data);
    const u32 patchLocation = locations.GetBlockLocation(unit->patch_block);
    const s32 log2Resolution = 31 - std::countl_zero(meshes[0]->GetCellsX());

    const bool mainPass = pass == TerrainPass::kMain || pass == TerrainPass::kMain2;
    const bool blend = mainPass && shape.blend_kind && (shape.class_mask & 1u) != 0;
    if (blend) {
        agl::DrawState state = ctx->GetDrawState();
        state.depthTest = 1;
        state.depthWrite = 0;
        state.depthFunc = kDepthLess;
        agl::record::Apply(state, holder);
    }

    s32 triangles = 0;
    if (shape.kind == ShapeKind::kSeamZ || shape.kind == ShapeKind::kSeamX) {
        const bool alongX = shape.kind == ShapeKind::kSeamX;
        for (Seam* seam : alongX ? stage->seams_x : stage->seams_z) {
            if (!IsSeamDrawn(*seam, mask)) continue;
            if (seam->pair == nullptr) SeamBlockWrite(stage, seam);
            agl::record::BindBlock(stage->buffers[1], holder, patchLocation, seam->index);
            bound.BindNode(ground, seam->pair->first->main.node, groundDescriptor);
            bound.BindNode(groundSecond, seam->pair->second->main.node, groundDescriptor);
            bindExtras(*seam->pair->first);
            const u32 half = seam->record->IsHalfRes() || seam->neighbour->IsHalfRes() ? 1u : 0u;
            GridMesh* mesh = meshes[(alongX ? 4u : 2u) + half];
            triangles += mesh->Draw(holder, log2Resolution - static_cast<s32>(half)) - 2;
        }
    } else {
        for (Record* record : stage->records) {
            if (!IsRecordDrawn(*record, shape, mask)) continue;
            if (record->entry == nullptr) RecordBlockWrite(stage, record);
            agl::record::BindBlock(stage->buffers[0], holder, patchLocation, record->index);
            bound.BindNode(ground, record->texture.node, groundDescriptor);
            bindExtras(*record->entry);
            const u32 half = record->IsHalfRes() ? 1u : 0u;
            triangles += meshes[half]->Draw(holder, log2Resolution - static_cast<s32>(half)) - 2;
        }
    }

    meshes[0]->EndPrimitiveRestart(holder);
    if (blend) gsys::BindStateGroup(*reinterpret_cast<gsys::JobContext*>(ctx));
    ctx->triangleCount += triangles;
}


}  // namespace tera
