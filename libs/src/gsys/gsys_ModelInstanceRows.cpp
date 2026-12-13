#include "game/game_PreActorBakes.h"
#include "gsys/gsys_BakeEntry.h"
#include "gsys/gsys_ModelInstance.h"
#include "gsys/gsys_ViewCreate.h"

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
    unk80 &= ~(Unk80_SeeThrough | Unk80_Opaque);
    flags &= static_cast<u16>(~ModelInstanceFlag::kContext);
    if (opacity < 1.0f) {
        unk80 |= Unk80_SeeThrough;
        flags |= ModelInstanceFlag::kContext;
    } else {
        unk80 |= Unk80_Opaque;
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

void WriteShapeBlockLodSeed(LodSeedList& list, const ShapeMemberTable& table) {
    if (list.count == 0 || !list.pEntries) return;

    LodSeedEntry* const pEnd = list.pEntries + static_cast<s64>(list.count);
    for (LodSeedEntry* pEntry = list.pEntries; pEntry != pEnd; ++pEntry) {
        ModelInstance& inst = *pEntry->pInstance;
        LodSeedPlacement& p = *pEntry->pPlacement;

        f32 hi[3];
        f32 lo[3];
        bool fromRadius = (p.pBounds == nullptr);
        if (!fromRadius) {
            const ActorInfoValues& b = *p.pBounds;
            for (s32 i = 0; i < 3; ++i) {
                hi[i] = b.boxMax[i];
                lo[i] = b.boxMin[i];
            }
            fromRadius = (lo[0] == 0.0f && lo[1] == 0.0f && lo[2] == 0.0f &&
                          hi[0] == 0.0f && hi[1] == 0.0f && hi[2] == 0.0f);
        }
        if (fromRadius) {
            const f32 r = inst.pWorldSphere[3];
            for (s32 i = 0; i < 3; ++i) {
                hi[i] = r;
                lo[i] = -r;
            }
        }

        nn::g3d::LodSeedUnit* pUnit = p.pUnit;
        const f32 seed = static_cast<f32>(inst.pResource->placementHash) * 0x1p-32f;

        f32 waterFogType = 0.0f;
        bool toInstance = true;
        if (pUnit) {
            if (pUnit->pInfo) {
                ModelInfo& info = *pUnit->pInfo;
                if ((info.flags & ModelInfoFlag::WaterVolume) != 0u) {
                    waterFogType = static_cast<f32>(p.waterFogType);
                }
                info.startCoefficient = p.lodStartDistCoef;
                info.maxLevelScale = p.lodMaxLevelDistScale;
            }
            toInstance = pUnit->hasInstanceSet;
        }

        const nn::util::Float4 scale = {inst.scale.x, inst.scale.y, inst.scale.z,
                                        MaxScale(MaxScale(inst.scale.x, inst.scale.y), inst.scale.z)};
        const nn::util::Float4 boundsMin = {lo[0], lo[1], lo[2], 0.0f};
        const nn::util::Float4 boundsMax = {hi[0], hi[1], hi[2], 0.0f};
        const nn::util::Float4 generalInstanceParams = {p.generalInstanceParams[0], p.generalInstanceParams[1],
                                                        p.generalInstanceParams[2], p.generalInstanceParams[3]};
        const nn::util::Float4 params = {std::bit_cast<f32>(p.row5[0]), std::bit_cast<f32>(p.row5[1]),
                                         std::bit_cast<f32>(p.row5[2]), waterFogType};
        const nn::util::Float4 id = {std::bit_cast<f32>(pEntry->word18), 0.0f, 0.0f, 0.0f};

        if (toInstance) {
            WriteInstanceMember(inst, table, ShapeMemberTable::Member_Seed, seed);
            WriteInstanceRow(inst, table, nn::g3d::Row_Scale, scale);
            WriteInstanceRow(inst, table, nn::g3d::Row_BoundsMin, boundsMin);
            WriteInstanceRow(inst, table, nn::g3d::Row_BoundsMax, boundsMax);
            WriteInstanceRow(inst, table, nn::g3d::Row_GeneralInstanceParams, generalInstanceParams);
            WriteInstanceRow(inst, table, nn::g3d::Row_Params, params);
            WriteInstanceRow(inst, table, nn::g3d::Row_Id, id);
        } else {
            nn::g3d::ShapeUnit& u = pUnit->shapes;
            nn::g3d::WriteShapeUnitSeed(seed, u, table);
            nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_Scale, scale);
            nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_BoundsMin, boundsMin);
            nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_BoundsMax, boundsMax);
            nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_GeneralInstanceParams, generalInstanceParams);
            nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_Params, params);
            nn::g3d::WriteShapeUnitRow(u, table, nn::g3d::Row_Id, id);
        }

        __atomic_fetch_or(&p.flags, LodSeedPlacement::Flag_Written, __ATOMIC_SEQ_CST);
    }
}

}  // namespace gsys
