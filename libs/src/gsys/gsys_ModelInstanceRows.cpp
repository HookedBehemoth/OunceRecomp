#include "game/game_PreActorBakes.h"
#include "gsys/gsys_BakeEntry.h"
#include "gsys/gsys_ModelInstance.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/os/os_Atomic.h"

#include <bit>
#include <cstring>

namespace gsys {

namespace {

using nn::g3d::ShapeMemberTable;

/// A value into the instance's next copy
template <typename T>
void WriteNextCopy(ModelInstance& instance, u32 offset, s32 member, const T& value) {
    const u32 next = nn::g3d::RingNext(instance.ring);
    if (instance.pUniformBlock) {
        std::memcpy(instance.MapElement(next) + offset, &value, sizeof(value));
        FlushElement(*instance.pUniformBlock, instance.GetElement(next));
    }
    // (a copy past the last counts as the last)
    constexpr u32 LastCopy = ShapeMemberTable::CopyMax - 1;
    instance.MarkOtherCopies(member, next < LastCopy ? next : LastCopy);
    instance.flags |= ModelInstanceFlag::kMembersStored;
}

void WriteInstanceMember(ModelInstance& instance, const ShapeMemberTable& table, s32 member, f32 value) {
    WriteNextCopy(instance, table.offset[member], member, value);
}

void WriteInstanceRow(ModelInstance& instance, const ShapeMemberTable& table, s32 row, const nn::util::Float4& value) {
    WriteNextCopy(instance, table.offset[ShapeMemberTable::Member_Rows] + ShapeMemberTable::RowStride * row,
                  ShapeMemberTable::SingleMemberBits + row, value);
}

/// The larger of two scales (the second on a tie)
f32 MaxScale(f32 a, f32 b) { return a > b ? a : b; }

}  // namespace

void ModelInstance::SetOpacity(f32 opacity) {
    WriteInstanceMember(*this, ReadShapeMembers(), ShapeMemberTable::Member_Opacity, opacity);
    classBits &= ~(InstanceClassBit::SeeThrough | InstanceClassBit::Opaque);
    flags &= static_cast<u16>(~ModelInstanceFlag::kContext);
    if (opacity < 1.0f) {
        classBits |= InstanceClassBit::SeeThrough;
        flags |= ModelInstanceFlag::kContext;
    } else {
        classBits |= InstanceClassBit::Opaque;
    }
}

void ModelInstance::SetSeed(f32 seed, const ShapeMemberTable& table) {
    WriteInstanceMember(*this, table, ShapeMemberTable::Member_Seed, seed);
}

void ModelInstance::SetBakeWords(const BakeWords& words) {
    const nn::util::Float4 value = {0.0f, std::bit_cast<f32>(words.words[0]), std::bit_cast<f32>(words.words[1]), 0.0f};
    WriteInstanceRow(*this, ReadShapeMembers(), game::s_pBakeSystem->files.instanceRow, value);
}

void ModelInstance::ResetBakeWords() { SetBakeWords(BakeWords{}); }

void WriteShapeBlockLodSeed(LodSeedList& list) {
    if (list.count == 0) return;
    const ShapeMemberTable table = ReadShapeMembers();
    LodSeedEntry* const pEnd = list.pEntries + list.count;
    for (LodSeedEntry* pEntry = list.pEntries; pEntry != pEnd; ++pEntry) {
        ModelInstance& inst = *pEntry->pInstance;
        // (the placement: the game's resource of a placed instance is its actor slot)
        LodInstanceResource& placement = *const_cast<LodInstanceResource*>(inst.pResource);

        // the bounds: the actor's box, else the world sphere's radius around the origin
        const ActorInfoValues* pBounds = placement.pActorInfo->pValues;
        f32 hi[3];
        f32 lo[3];
        bool fromRadius = pBounds == nullptr;
        if (!fromRadius) {
            for (s32 i = 0; i < 3; ++i) {
                hi[i] = pBounds->modelAabbMax[i];
                lo[i] = pBounds->modelAabbMin[i];
            }
            fromRadius = lo[0] == 0.0f && lo[1] == 0.0f && lo[2] == 0.0f && hi[0] == 0.0f && hi[1] == 0.0f && hi[2] == 0.0f;
        }
        if (fromRadius) {
            const f32 r = inst.pWorldSphere[3];
            for (s32 i = 0; i < 3; ++i) {
                hi[i] = r;
                lo[i] = -r;
            }
        }
        const u32 hash = placement.placementHash;

        // (the game reads them in this order, 1 for what the placement's values lack; it sizes a container that is
        // not a dictionary and drops the count, which is not done here)
        const agl::utl::BymlIter& params = placement.controllerParams;
        const nn::util::Float4 generalInstanceParams = {
            agl::utl::BymlDict::GetFloatOrOne(params, "GameModelController_GeneralInstanceParam0"),
            agl::utl::BymlDict::GetFloatOrOne(params, "GameModelController_GeneralInstanceParam1"),
            agl::utl::BymlDict::GetFloatOrOne(params, "GameModelController_GeneralInstanceParam2"),
            agl::utl::BymlDict::GetFloatOrOne(params, "GameModelController_GeneralInstanceParam3")};
        // the model, once it and its dependencies are ready
        ModelUnit* pUnit = placement.pSlot != nullptr ? const_cast<ModelUnit*>(placement.pSlot->GetReadyUnit()) : nullptr;
        const f32 maxLevelScale = agl::utl::BymlDict::GetFloatOrOne(params, "GameModelController_LodMaxLevelDistScale");
        const f32 startCoefficient = agl::utl::BymlDict::GetFloatOrOne(params, "GameModelController_LodStartDistCoef");
        const f32 seed = static_cast<f32>(hash) * 0x1p-32f;

        f32 waterFogType = 0.0f;
        bool toInstance = true;
        if (pUnit != nullptr) {
            ModelInfo& info = *pUnit->pParams->pInfo;
            if ((info.flags & ModelInfoFlag::WaterVolume) != 0u) {
                s32 value = 0;
                agl::utl::BymlDict::TryGetInt(params, &value, "WaterFogType");
                waterFogType = static_cast<f32>(value);
            }
            info.startCoefficient = startCoefficient;
            info.maxLevelScale = maxLevelScale;
            toInstance = pUnit->pInstanceSet != nullptr;
        }

        const nn::util::Float3& s = inst.scale;
        const nn::util::Float4 scale = {s.x, s.y, s.z, MaxScale(MaxScale(s.x, s.y), s.z)};
        const nn::util::Float4 boundsMin = {lo[0], lo[1], lo[2], 0.0f};
        const nn::util::Float4 boundsMax = {hi[0], hi[1], hi[2], 0.0f};
        const nn::util::Float4 params5 = {placement.position.x, placement.position.y, placement.position.z, waterFogType};
        const nn::util::Float4 id = {std::bit_cast<f32>(pEntry->id), 0.0f, 0.0f, 0.0f};

        if (toInstance) {
            WriteInstanceMember(inst, table, ShapeMemberTable::Member_Seed, seed);
            WriteInstanceRow(inst, table, nn::g3d::Row_Scale, scale);
            WriteInstanceRow(inst, table, nn::g3d::Row_BoundsMin, boundsMin);
            WriteInstanceRow(inst, table, nn::g3d::Row_BoundsMax, boundsMax);
            WriteInstanceRow(inst, table, nn::g3d::Row_GeneralInstanceParams, generalInstanceParams);
            WriteInstanceRow(inst, table, nn::g3d::Row_Params, params5);
            WriteInstanceRow(inst, table, nn::g3d::Row_Id, id);
        } else {
            // every shape's block of the model (the shape count asked each time, as the game does)
            const auto rows = [&](auto write) {
                nn::g3d::ShapeUnit shapes;
                shapes.countIsDefault = false;
                shapes.countOverride = static_cast<s32>(pUnit->GetShapeItemCount());
                shapes.ring = pUnit->ring;
                shapes.pItems = pUnit->pShapeEntries;
                shapes.pDirty = reinterpret_cast<u64*>(pUnit->pShapeRecords);
                write(shapes);
                pUnit->ring = shapes.ring;
            };
            rows([&](nn::g3d::ShapeUnit& u) { nn::g3d::WriteShapeUnitSeed(seed, u, table); });
            rows([&](nn::g3d::ShapeUnit& u) { nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_Scale, scale); });
            rows([&](nn::g3d::ShapeUnit& u) { nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_BoundsMin, boundsMin); });
            rows([&](nn::g3d::ShapeUnit& u) { nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_BoundsMax, boundsMax); });
            rows([&](nn::g3d::ShapeUnit& u) {
                nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_GeneralInstanceParams, generalInstanceParams);
            });
            rows([&](nn::g3d::ShapeUnit& u) { nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_Params, params5); });
            rows([&](nn::g3d::ShapeUnit& u) { nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_Id, id); });
        }

        nn::os::AtomicRef<LodInstanceResourceFlag>(placement.flags).fetch_or(LodInstanceResourceFlag::LodSeedWritten);
    }
}

}  // namespace gsys
