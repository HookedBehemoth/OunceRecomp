// Writing an emitter's data for the GPU (Emitter::WriteGpuData): its values, its particles, the list of the live ones
// and its uniform block.

#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_EmitterBlockData.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "vfx_StripeRenderer.h"

namespace nn::vfx {
namespace {

constexpr s32 NoDirtyBegin = 0x7fffffff;
constexpr s32 NoDirtyEnd = -1;

nn::util::Float4 ToPoint(const nn::util::Float4& v) {
    return {v.x, v.y, v.z, 1.0f};
}

// A column of the product of two matrices; the second's columns have three parts
nn::util::Float4 MultiplyDirection(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float4& v) {
    const auto sum = [&v](f32 a, f32 b, f32 c) { return nn::util::math::fma(c, v.z, nn::util::math::fma(b, v.y, a * v.x)); };
    return {sum(m.c[0].x, m.c[1].x, m.c[2].x), sum(m.c[0].y, m.c[1].y, m.c[2].y), sum(m.c[0].z, m.c[1].z, m.c[2].z),
            sum(m.c[0].w, m.c[1].w, m.c[2].w)};
}

nn::util::MatrixColumnMajor4x3f Multiply(const nn::util::MatrixColumnMajor4x3f& a,
                                         const nn::util::MatrixColumnMajor4x3f& b) {
    nn::util::MatrixColumnMajor4x3f out;
    for (s32 i = 0; i < 3; ++i) out.c[i] = MultiplyDirection(a, b.c[i]);
    const nn::util::Float4 moved = MultiplyDirection(a, b.c[3]);
    out.c[3] = {moved.x + a.c[3].x, moved.y + a.c[3].y, moved.z + a.c[3].z, 1.0f};
    return out;
}

}  // namespace

void System::InvokeEmitterGpuWrite(Emitter* pEmitter, EmitterGpuWriteInfo& info) {
    for (CallbackObject* pObj : m_EmitterGpuWrite) pObj->OnEmitterGpuWrite(pEmitter, info);
}

void Emitter::CopyEmitterValues(s32 copy) {
    if (!m_EmitterBuffer.IsValid()) return;
    if (m_pTimeChannel != nullptr) *m_pTimeChannel = m_Time;
    const u32 begin = m_EmitterAttributes.dirtyByteBegin;
    const u32 end = m_EmitterAttributes.dirtyByteEnd;
    if (begin < end) {
        nn::util::CopyMemory(m_EmitterBuffer.GetMapped(copy) + begin, m_EmitterAttributes.pData + begin, end - begin);
    }
}

// The records that changed since this GPU buffer's last copy: each buffer is copied to once in a few frames
void Emitter::CopyParticles(s32 copy, s32 bufferCount) {
    if (!IsCpuEmitter() || !m_Buffer288.IsValid()) return;
    for (s32 i = 0; i < bufferCount; ++i) {
        m_CopyDirtyBegin[i] = nn::util::Min(m_CopyDirtyBegin[i], m_AttributeBuffer.dirtyBegin);
        m_CopyDirtyEnd[i] = nn::util::Max(m_CopyDirtyEnd[i], m_AttributeBuffer.dirtyEnd);
    }

    u8* pMapped = m_Buffer288.GetMapped(copy);
    const s32 begin = m_CopyDirtyBegin[copy];
    const s32 end = m_CopyDirtyEnd[copy];
    if (m_AttributeBuffer.recordCount < 2) {
        nn::util::CopyMemory(pMapped, m_AttributeBuffer.pData, m_AttributeBuffer.size);
    } else if (begin <= end) {
        const u64 offset = m_AttributeBuffer.stride * begin;
        nn::util::CopyMemory(pMapped + offset, m_AttributeBuffer.pData + offset,
                             m_AttributeBuffer.stride * (end - begin + 1));
    }
    m_CopyDirtyBegin[copy] = NoDirtyBegin;
    m_CopyDirtyEnd[copy] = NoDirtyEnd;
}

void Emitter::WriteBlock(const EmitterGpuWriteInfo& info) {
    const EmitterSet& set = *info.pEmitterSet;
    nn::util::MatrixColumnMajor4x3f setMatrix = set.GetMatrix();
    setMatrix.c[3] = ToPoint(setMatrix.c[3]);
    nn::util::MatrixColumnMajor4x3f local = CalcLocalMatrix();
    local.c[3] = ToPoint(local.c[3]);
    nn::util::MatrixColumnMajor4x3f localUnit = CalcLocalUnitMatrix();
    localUnit.c[3] = ToPoint(localUnit.c[3]);

    EmitterBlockData block;
    block.worldMatrix = Multiply(setMatrix, local);
    block.setMatrix = setMatrix;
    block.setUnitMatrix = set.GetUnitMatrix();
    block.setUnitMatrix.c[3] = ToPoint(block.setUnitMatrix.c[3]);
    block.localMatrix = local;
    block.localUnitMatrix = localUnit;
    block.setAxisLengths = {set.GetAxisLengths().x, set.GetAxisLengths().y, set.GetAxisLengths().z};
    block.timeSinceCopy = m_TimeSinceCopy;
    block.emitterScale = GetScale();
    block.computeEmitCount = m_ComputeEmitCount;
    block.setScale = {set.GetScale()[0], set.GetScale()[1], set.GetScale()[2]};
    block.computeCounterE0 = m_ComputeCounterE0;
    block.color = set.GetColor();
    block.fadeValue = m_FadeValue;
    block.fadeScale = m_FadeScale;
    block.vector330 = {set.GetVector330().x, set.GetVector330().y, set.GetVector330().z};
    const nn::util::Float4 wind = info.pSystem->GetWind();
    block.wind = {wind.x, wind.y, wind.z};
    nn::util::CopyMemory(m_EmitterBlock4f0.GetMapped(info.copy), &block, sizeof(block));
}

void Emitter::WriteBuffers(const EmitterGpuWriteInfo& info) {
    CopyEmitterValues(info.copy);
    CopyParticles(info.copy, info.pSystem->GetBufferCount());
    if (m_ParticleBuffer.IsValid() && m_LiveCount > 0) {
        nn::util::CopyMemory(m_ParticleBuffer.GetMapped(info.copy), m_pLiveList, m_LiveCount * sizeof(LiveListEntry));
    }
    if (m_EmitterBlock4f0.IsValid()) WriteBlock(info);
}

// (of the engine's modules, renderers and callback objects only the stripes have something to write)
void Emitter::WriteEngineGpuData(const EmitterGpuWriteInfo& info) {
    WriteBuffers(info);
    for (const u8 index : m_CopyRenderers) m_ppRenderers[index]->OnCopy(info.copy);
}

void Emitter::WriteGpuData(EmitterGpuWriteInfo& info) {
    WriteBuffers(info);
    GpuWriteInfo write;
    write.pSystem = info.pSystem;
    write.pEmitterSet = info.pEmitterSet;
    write.pEmitter = this;
    write.userData = info.userData;
    write.copy = info.copy;
    for (const u8 index : m_GpuWriteModules) m_ppModules[index]->OnGpuWrite(write);
    for (const u8 index : m_CopyRenderers) m_ppRenderers[index]->OnCopy(info.copy);
    for (const u8 index : m_GpuWriteRenderers) m_ppRenderers[index]->OnGpuWrite(write);
    for (const u8 index : m_GpuWriteSecondRenderers) m_ppRenderers[index]->WriteModules(write);
    info.pSystem->InvokeEmitterGpuWrite(this, info);
}

bool EmitterSet::IsGpuWriteNeeded() const {
    return m_Alive == 1 && (m_IsInitPending & 1) == 0 && (m_IsFinished & 1) == 0;
}

void EmitterSet::ListDrawnEmitters() {
    s32 count = 0;
    for (s32 i = 0; i < m_DrawOrderCount; ++i) {
        Emitter* pEmitter = m_ppDrawOrder[i];
        if (pEmitter == nullptr || !pEmitter->IsInitialized() || pEmitter->IsFinished()) continue;
        if (m_OwnerGated == 1) {
            const EmitterOwner* pOwner = pEmitter->GetOwner();
            if (pOwner == nullptr || !pOwner->IsReady()) continue;
        }
        m_ppEmitters[count++] = pEmitter;
    }
    m_EmitterCount = count;
}

EmitterGpuWriteInfo EmitterSet::MakeGpuWriteInfo(s32 copy, const SetGpuWriteInfo& setInfo) {
    EmitterGpuWriteInfo info;
    info.pSystem = setInfo.pSystem;
    info.pEmitterSet = this;
    info.userData = setInfo.userData;
    info.copy = copy;
    return info;
}

void EmitterSet::WriteGpuData(s32 copy, const SetGpuWriteInfo& setInfo) {
    if (!IsGpuWriteNeeded()) return;
    EmitterGpuWriteInfo info = MakeGpuWriteInfo(copy, setInfo);
    for (s32 i = 0; i < m_AllEmitterCount; ++i) {
        if (m_ppAllEmitters[i]->IsInitialized()) m_ppAllEmitters[i]->WriteGpuData(info);
    }
    ListDrawnEmitters();
}

void EmitterSet::WriteEngineGpuData(s32 copy, const SetGpuWriteInfo& setInfo) {
    if (!IsGpuWriteNeeded()) return;
    const EmitterGpuWriteInfo info = MakeGpuWriteInfo(copy, setInfo);
    for (s32 i = 0; i < m_AllEmitterCount; ++i) {
        if (m_ppAllEmitters[i]->IsInitialized()) m_ppAllEmitters[i]->WriteEngineGpuData(info);
    }
    ListDrawnEmitters();
}

}  // namespace nn::vfx
