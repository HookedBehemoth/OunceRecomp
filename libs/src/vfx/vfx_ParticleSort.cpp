#include "nn/util/util_Sort.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

#include <cmath>

// The particle renderer's draw order (vfx_particle_sort_runs): one (key, record) entry per live particle, newest
// first, then sorted by the renderer's sort kind. Its own translation unit: the vfx tests that link
// vfx_Renderer.cpp define SortParticles as a stub.
namespace nn::vfx {
namespace {

// Keys closer than this compare as equal (the value sorts then order by record)
constexpr f32 SortKeyTolerance = 1e-6f;

// The record of the i-th newest particle: counting back from the ring's head
s32 GetNewestParticleRecord(const Emitter* pEmitter, s32 i) {
    const s32 capacity = pEmitter->GetParticleCapacity();
    return (pEmitter->GetParticleHead() + capacity - i) % capacity;
}

const u8* GetAttributeRecord(const Emitter* pEmitter, const ParticleAttributeRef& attr, s32 record) {
    const ParticleAttributeBuffer& buffer = pEmitter->GetAttributeBuffer();
    return buffer.pData + buffer.stride * static_cast<s64>(record) + attr.offset;
}

// A particle's scalar attribute (the value sorts' key)
f32 GetParticleValue(const Emitter* pEmitter, const ParticleAttributeRef& attr, s32 record) {
    switch (attr.source) {
    case ParticleAttributeSource_LifeSlot:
        return pEmitter->GetLifeSlots()[record].birthTime;
    case ParticleAttributeSource_CpuSlot18:
        return pEmitter->GetCpuSlots()[record].unk18;
    case ParticleAttributeSource_CpuSlot1c:
        return pEmitter->GetCpuSlots()[record].unk1c;
    case ParticleAttributeSource_CpuSlot20:
        return pEmitter->GetCpuSlots()[record].unk20;
    case ParticleAttributeSource_CpuSlot24:
        return pEmitter->GetCpuSlots()[record].unk24;
    default:
        return *reinterpret_cast<const f32*>(GetAttributeRecord(pEmitter, attr, record));
    }
}

// A particle's vector attribute (the depth sort's position)
nn::util::Float3 GetParticleVector(const Emitter* pEmitter, const ParticleAttributeRef& attr, s32 record) {
    switch (attr.source) {
    case ParticleAttributeSource_CpuSlot00:
        return pEmitter->GetCpuSlots()[record].unk00;
    case ParticleAttributeSource_CpuSlot0c:
        return pEmitter->GetCpuSlots()[record].unk0c;
    case ParticleAttributeSource_CpuSlot28:
        return pEmitter->GetCpuSlots()[record].unk28;
    default:
        return *reinterpret_cast<const nn::util::Float3*>(GetAttributeRecord(pEmitter, attr, record));
    }
}

// Larger value first; values within the tolerance by record
bool CompareValueDescending(const SortRunEntry& a, const SortRunEntry& b) {
    if (std::fabs(a.key - b.key) < SortKeyTolerance) return a.index < b.index;
    return a.key > b.key;
}

// Smaller value first; values within the tolerance by record
bool CompareValueAscending(const SortRunEntry& a, const SortRunEntry& b) {
    if (std::fabs(a.key - b.key) < SortKeyTolerance) return a.index < b.index;
    return a.key < b.key;
}

bool CompareDepth(const SortRunEntry& a, const SortRunEntry& b) {
    return a.key < b.key;
}

// The particle's depth: its world position (its matrix times the position) through the block's view matrix (+0x40, columns), z / w
f32 CalcParticleDepth(const nn::util::MatrixColumnMajor4x3f& matrix, const nn::util::Float3& position,
                      const ViewParam& view) {
    nn::util::Float3 world;
    world.x = matrix.c[0].x * position.x + matrix.c[1].x * position.y + matrix.c[2].x * position.z + matrix.c[3].x;
    world.y = matrix.c[0].y * position.x + matrix.c[1].y * position.y + matrix.c[2].y * position.z + matrix.c[3].y;
    world.z = matrix.c[0].z * position.x + matrix.c[1].z * position.y + matrix.c[2].z * position.z + matrix.c[3].z;
    const f32 z = view.view.c[0].z * world.x + view.view.c[1].z * world.y + view.view.c[2].z * world.z + view.view.c[3].z;
    const f32 w = view.view.c[0].w * world.x + view.view.c[1].w * world.y + view.view.c[2].w * world.z + view.view.c[3].w;
    const f32 invW = 1.0f / w;
    return invW * z;
}

}  // namespace

void ParticleRenderer::SortParticles(SortRuns& runs, s32* pOutCount, RenderInfo& info) {
    Emitter* pEmitter = info.pEmitter;
    const s32 count = runs.liveCount;
    SortRunEntry* pEntries = reinterpret_cast<SortRunEntry*>(runs.pBuffer);

    const s32 kind = static_cast<s32>(*m_pSortEnabled);
    switch (kind) {
    case ParticleSortKind_ValueDescending:
    case ParticleSortKind_ValueAscending: {
        for (s32 i = 0; i < count; ++i) {
            const s32 record = GetNewestParticleRecord(pEmitter, i);
            const ParticleAttributeRef attr = pEmitter->GetSortValueAttribute();
            pEntries[i].index = record;
            pEntries[i].key = GetParticleValue(pEmitter, attr, record);
        }
        if (runs.liveCount != 0) {
            if (kind == ParticleSortKind_ValueDescending) {
                nn::util::Sort(pEntries, pEntries + runs.liveCount, CompareValueDescending);
            } else {
                nn::util::Sort(pEntries, pEntries + runs.liveCount, CompareValueAscending);
            }
        }
        break;
    }
    case ParticleSortKind_Depth: {
        const ViewParam& view = *info.pView;
        for (s32 i = 0; i < count; ++i) {
            const s32 record = GetNewestParticleRecord(pEmitter, i);
            const nn::util::MatrixColumnMajor4x3f matrix = CalcParticleMatrix(info, i);
            const ParticleAttributeRef attr = pEmitter->GetPositionAttribute();
            const nn::util::Float3 position = GetParticleVector(pEmitter, attr, record);
            pEntries[i].index = record;
            pEntries[i].key = CalcParticleDepth(matrix, position, view);
        }
        if (runs.liveCount != 0) nn::util::Sort(pEntries, pEntries + runs.liveCount, CompareDepth);
        break;
    }
    case ParticleSortKind_Callback: {
        for (s32 i = 0; i < count; ++i) {
            pEntries[i].index = GetNewestParticleRecord(pEmitter, i);
            pEntries[i].key = 0.0f;
        }
        *pOutCount = count;
        const ParticleSortCallback pCallback = info.pSystem->GetParticleSortCallback();
        if (!pCallback) return;
        ParticleAccessor accessor;
        accessor.index = -1;
        accessor.pAttributes = static_cast<const ParticleAttributeBuffer*>(info.pEmitterField1f8);
        accessor.ppLifeSlots = static_cast<const ParticleLifeSlot* const*>(info.pEmitterField970);
        accessor.ppCpuSlots = static_cast<const ParticleCpuSlot* const*>(info.pEmitterField988);
        accessor.unk20 = 0;
        accessor.unk28 = 0;
        ParticleSortArgs args;
        args.pEmitter = info.pEmitter;
        args.pAccessor = &accessor;
        args.pView = info.pView;
        args.pCamera = info.pCamera;
        pCallback(pEntries, pOutCount, &args);
        return;
    }
    default:
        return;
    }
    *pOutCount = count;
}

}  // namespace nn::vfx
