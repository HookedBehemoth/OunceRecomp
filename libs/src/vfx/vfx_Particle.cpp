// Storing a particle's values (ParticleAccessor) and finding a free particle record.
#include <cstdlib>

#include "engine/engine_System.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_Vector.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

u8* GetAttribute(const ParticleAccessor& particle, const ParticleAttributeRef& attr) {
    const ParticleAttributeBuffer& buffer = *particle.pAttributes;
    return buffer.pData + buffer.stride * static_cast<s64>(particle.index) + attr.offset;
}

void MarkDirty(ParticleAccessor& particle) {
    ParticleAttributeBuffer& buffer = *particle.pAttributes;
    buffer.dirtyBegin = nn::util::Min(buffer.dirtyBegin, particle.index);
    buffer.dirtyEnd = nn::util::Max(buffer.dirtyEnd, particle.index);
}

// A slot's scalar a source names; null: the attribute buffer's
f32* GetSlotFloat(ParticleAttributeSource source, ParticleLifeSlot* pLife, ParticleCpuSlot* pCpu) {
    switch (source) {
    case ParticleAttributeSource_LifeSlot:
        return &pLife->birthTime;
    case ParticleAttributeSource_CpuSlot18:
        return &pCpu->random0;
    case ParticleAttributeSource_CpuSlot1c:
        return &pCpu->random1;
    case ParticleAttributeSource_CpuSlot20:
        return &pCpu->random2;
    case ParticleAttributeSource_CpuSlot24:
        return &pCpu->random3;
    default:
        return nullptr;
    }
}

}  // namespace

void ParticleAccessor::SetFloat(const ParticleAttributeRef& attr, f32 value) {
    if (f32* pSlot = GetSlotFloat(attr.source, pLifeSlot, pCpuSlot)) {
        *pSlot = value;
        return;
    }
    f32* pValue = reinterpret_cast<f32*>(GetAttribute(*this, attr));
    if (*pValue == value) return;
    *pValue = value;
    MarkDirty(*this);
}

void ParticleAccessor::SetInt(const ParticleAttributeRef& attr, s32 value) {
    if (attr.source == ParticleAttributeSource_Lifespan) {
        pLifeSlot->lifespan = value;
        return;
    }
    s32* pValue = reinterpret_cast<s32*>(GetAttribute(*this, attr));
    if (*pValue == value) return;
    *pValue = value;
    MarkDirty(*this);
}

void ParticleAccessor::SetFloat3(const ParticleAttributeRef& attr, const nn::util::Float3& value) {
    switch (attr.source) {
    case ParticleAttributeSource_CpuSlot00:
        pCpuSlot->position = value;
        return;
    case ParticleAttributeSource_CpuSlot0c:
        pCpuSlot->velocity = value;
        return;
    case ParticleAttributeSource_CpuSlot28:
        pCpuSlot->lastDelta = value;
        return;
    default:
        break;
    }
    nn::util::Float3* pValue = reinterpret_cast<nn::util::Float3*>(GetAttribute(*this, attr));
    if (pValue->x == value.x && pValue->y == value.y && pValue->z == value.z) return;
    *pValue = value;
    MarkDirty(*this);
}

void ParticleAccessor::SetFloat4(const ParticleAttributeRef& attr, const nn::util::Float4& value) {
    nn::util::Float4* pValue = reinterpret_cast<nn::util::Float4*>(GetAttribute(*this, attr));
    if (pValue->x == value.x && pValue->y == value.y && pValue->z == value.z && pValue->w == value.w) return;
    *pValue = value;
    MarkDirty(*this);
}

void Emitter::SetParticleFloat4(const ParticleAttributeRef& attr, s32 index, const nn::util::Float4& value) {
    ParticleAttributeBuffer& buffer = *m_pParticleAttributes;
    auto* pValue = reinterpret_cast<nn::util::Float4*>(buffer.pData + buffer.stride * static_cast<s64>(index) + attr.offset);
    if (pValue->x == value.x && pValue->y == value.y && pValue->z == value.z && pValue->w == value.w) return;
    *pValue = value;
    buffer.dirtyBegin = nn::util::Min(buffer.dirtyBegin, index);
    buffer.dirtyEnd = nn::util::Max(buffer.dirtyEnd, index);
}

f32 Emitter::GetParticleFloat(const ParticleAttributeRef& attr, s32 index) const {
    if (const f32* pSlot = GetSlotFloat(attr.source, &m_pLifeSlots[index], &m_pCpuSlots[index])) return *pSlot;
    if (attr.pBuffer != m_pParticleAttributes) {
        engine::Fatal("vfx: a particle attribute read through another emitter's attribute buffer");
        std::abort();
    }
    const ParticleAttributeBuffer& buffer = *m_pParticleAttributes;
    return *reinterpret_cast<const f32*>(buffer.pData + buffer.stride * static_cast<s64>(index) + attr.offset);
}

s32 Emitter::GetParticleInt(const ParticleAttributeRef& attr, s32 index) const {
    if (attr.source == ParticleAttributeSource_Lifespan) return m_pLifeSlots[index].lifespan;
    if (attr.pBuffer != m_pParticleAttributes) {
        engine::Fatal("vfx: a particle attribute read through another emitter's attribute buffer");
        std::abort();
    }
    const ParticleAttributeBuffer& buffer = *m_pParticleAttributes;
    return *reinterpret_cast<const s32*>(buffer.pData + buffer.stride * static_cast<s64>(index) + attr.offset);
}

s32 Emitter::FindDeadRecord(s32 start) const {
    const s32 capacity = m_ComputeParticleCount;
    for (s32 i = 0; i < capacity; ++i) {
        const s32 record = (start + i) % capacity;
        const u8* pRecord = m_AttributeBuffer.pData + m_AttributeBuffer.stride * static_cast<s64>(record);

        f32 birthTime;
        switch (m_SortValueAttribute.source) {
        case ParticleAttributeSource_LifeSlot:
            birthTime = m_pLifeSlots[record].birthTime;
            break;
        case ParticleAttributeSource_CpuSlot18:
            birthTime = m_pCpuSlots[record].random0;
            break;
        case ParticleAttributeSource_CpuSlot1c:
            birthTime = m_pCpuSlots[record].random1;
            break;
        case ParticleAttributeSource_CpuSlot20:
            birthTime = m_pCpuSlots[record].random2;
            break;
        case ParticleAttributeSource_CpuSlot24:
            birthTime = m_pCpuSlots[record].random3;
            break;
        default:
            birthTime = *reinterpret_cast<const f32*>(pRecord + m_SortValueAttribute.offset);
            break;
        }
        if (birthTime < 0.0f) return record;

        const s32 lifespan = m_LifespanAttribute.source == ParticleAttributeSource_Lifespan
                                 ? m_pLifeSlots[record].lifespan
                                 : *reinterpret_cast<const s32*>(pRecord + m_LifespanAttribute.offset);
        const f32 age = m_Time - birthTime;
        const bool isAlive = age >= 0.0f && age < static_cast<f32>(lifespan);
        if (!isAlive) return record;
    }
    return -1;
}

void EmitterSet::SetMatrix(const nn::util::MatrixColumnMajor4x3f& matrix) {
    m_MatrixAxisX = matrix.c[0];
    m_MatrixAxisY = matrix.c[1];
    m_MatrixAxisZ = matrix.c[2];
    const nn::util::Float4& translation = matrix.c[3];
    m_SortAxis[0] = translation.x;
    m_SortAxis[1] = translation.y;
    m_SortAxis[2] = translation.z;
    m_SortAxis[3] = translation.w;

    f32 lengths[3];
    for (s32 i = 0; i < 3; ++i) {
        const nn::util::Float4& axis = matrix.c[i];
        const f32 length = nn::util::math::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z + axis.w * axis.w);
        const f32 inverse = length > 0.0f ? 1.0f / length : 0.0f;
        lengths[i] = length;
        m_World[i][0] = axis.x * inverse;
        m_World[i][1] = axis.y * inverse;
        m_World[i][2] = axis.z * inverse;
        m_World[i][3] = axis.w * inverse;
    }
    m_AxisLengths = {lengths[0], lengths[1], lengths[2], 0.0f};
    m_World[3][0] = translation.x;
    m_World[3][1] = translation.y;
    m_World[3][2] = translation.z;
    m_World[3][3] = translation.w;
}

}  // namespace nn::vfx
