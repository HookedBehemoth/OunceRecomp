// Emission by distance, and what a new particle starts with (inherited velocity, the particle renderer).
#include <algorithm>
#include <cmath>

#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {

namespace {

constexpr f32 UniformDifference = 1.1920929e-07f;

nn::util::Float4 Lerp(const nn::util::Float4& a, const nn::util::Float4& b, f32 t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t};
}

nn::util::Float4 TransformPoint(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float4& p) {
    return {m.c[0].x * p.x + m.c[1].x * p.y + m.c[2].x * p.z + m.c[3].x,
            m.c[0].y * p.x + m.c[1].y * p.y + m.c[2].y * p.z + m.c[3].y,
            m.c[0].z * p.x + m.c[1].z * p.y + m.c[2].z * p.z + m.c[3].z,
            m.c[0].w * p.x + m.c[1].w * p.y + m.c[2].w * p.z + m.c[3].w};
}

}  // namespace

void EmissionDistanceBasedModule::OnCalc(f32 step, ModuleCalcInfo& info) {
    if (*info.pIsEmissionEnabled != 1) return;
    Emitter& emitter = *info.pEmitter;
    const f32 time = emitter.GetTime();

    const nn::util::Float4 last = m_LastPosition;
    const nn::util::Float3 translate = emitter.CalcTranslate();
    const nn::util::MatrixColumnMajor4x3f setMatrix = info.pEmitterSet->GetMatrix();
    const nn::util::Float4 position = TransformPoint(setMatrix, {translate.x, translate.y, translate.z, 1.0f});
    m_LastPosition = position;

    if (time < m_StartTime || (m_IsOneTime == 1 && m_EndTime <= time)) return;
    if (m_Accumulator < 0.0f) {
        m_Accumulator = 0.0f;
        return;
    }
    const nn::util::Float4 move = {position.x - last.x, position.y - last.y, position.z - last.z, position.w - last.w};
    const f32 moved = std::sqrt(move.x * move.x + move.y * move.y + move.z * move.z + move.w * move.w);
    const f32 frames = std::fabs(step);
    if (moved < frames * *m_pIgnoredDistance) return;
    const f32 minDistance = frames * *m_pMinDistance;
    const f32 distance = moved < minDistance ? minDistance : std::min(moved, frames * *m_pMaxDistance);
    m_Accumulator += distance / *m_pDistancePerParticle;
    if (m_Accumulator < 1.0f) return;

    const f32 whole = std::trunc(m_Accumulator);
    m_Accumulator -= whole;
    const s32 count = std::min(static_cast<s32>(whole), m_MaxParticleCount - emitter.GetLiveCount());
    if (count < 1) return;

    EmitInfo emit;
    emit.pSystem = info.pSystem;
    emit.pEmitterSet = info.pEmitterSet;
    emit.pEmitter = info.pEmitter;
    emit.pRandom = info.pRandom;
    emit.unk20 = info.unk20;
    emit.unk28 = info.unk28;
    emit.setMatrix = emitter.GetSetMatrix();
    emit.emitterMatrix = emitter.CalcLocalMatrix();
    const nn::util::Float4 setEnd = emit.setMatrix.c[3];
    const nn::util::Float4 emitterEnd = emit.emitterMatrix.c[3];
    for (s32 i = 1; i <= count; ++i) {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(count);
        emit.setMatrix.c[3] = Lerp(emitter.GetPreviousSetMatrix().c[3], setEnd, t);
        emit.emitterMatrix.c[3] = Lerp(emitter.GetPreviousLocalMatrix().c[3], emitterEnd, t);
        emitter.EmitParticles(1, emit);
    }
}

// The emitter's move since the last frame, in the emitter's space, as a speed
bool InheritVelocityModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    if (emitter.GetTime() == 0.0f) return true;

    nn::util::MatrixColumnMajor4x3f world;
    nn::util::MatrixMultiply(&world, info.setMatrix, info.emitterMatrix);
    const nn::util::Float4 last = TransformPoint(emitter.GetPreviousSetMatrix(), emitter.GetPreviousLocalMatrix().c[3]);
    const nn::util::Float3 moved = {world.c[3].x - last.x, world.c[3].y - last.y, world.c[3].z - last.z};

    // the world matrix's inverse (of its axes) by cofactors; none: nothing is inherited
    const nn::util::Float4 &a = world.c[0], &b = world.c[1], &c = world.c[2];
    const nn::util::Float3 rows[3] = {
        {b.y * c.z - b.z * c.y, b.z * c.x - b.x * c.z, b.x * c.y - b.y * c.x},
        {c.y * a.z - c.z * a.y, c.z * a.x - c.x * a.z, c.x * a.y - c.y * a.x},
        {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x},
    };
    const f32 determinant = a.x * rows[0].x + a.y * rows[0].y + a.z * rows[0].z;
    const f32 scale = determinant != 0.0f ? *m_pRate / (determinant * m_Step) : 0.0f;
    f32 inherited[3];
    for (s32 i = 0; i < 3; ++i) {
        inherited[i] = (rows[i].x * moved.x + rows[i].y * moved.y + rows[i].z * moved.z) * scale;
    }

    const f32 speed =
        std::sqrt(inherited[0] * inherited[0] + inherited[1] * inherited[1] + inherited[2] * inherited[2]);
    const f32 limit = speed > *m_pMaxSpeed ? *m_pMaxSpeed / speed : 1.0f;
    const nn::util::Float3 velocity = particle.pCpuSlot->unk0c;
    particle.SetFloat3(m_VelocityAttribute, {velocity.x + inherited[0] * limit, velocity.y + inherited[1] * limit,
                                             velocity.z + inherited[2] * limit});
    return true;
}

// The rotation, and the scale less its random part. A uniform random part uses one random number for all axes.
bool ParticleRenderer::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    const ParticleCpuSlot& slot = *particle.pCpuSlot;
    const nn::util::Float3 random = {slot.unk18, slot.unk1c, slot.unk20};
    particle.SetFloat3(m_RotateAttribute, *m_pParticleRotate);

    const nn::util::Float3& percent = *m_pParticleScaleRandomPercent;
    const bool isUniform = std::fabs(percent.x - percent.y) < UniformDifference &&
                           std::fabs(percent.x - percent.z) < UniformDifference;
    const nn::util::Float4& setScale = info.pEmitterSet->GetParticleScale();
    nn::util::Float3 scale;
    scale.x = m_pParticleScale->x * setScale.x * (1.0f - random.x * (percent.x / 100.0f));
    scale.y = m_pParticleScale->y * setScale.y * (1.0f - (isUniform ? random.x : random.y) * (percent.y / 100.0f));
    scale.z = m_pParticleScale->z * setScale.z * (1.0f - (isUniform ? random.x : random.z) * (percent.z / 100.0f));
    particle.SetFloat3(m_ScaleAttribute, scale);
    return true;
}

}  // namespace nn::vfx
