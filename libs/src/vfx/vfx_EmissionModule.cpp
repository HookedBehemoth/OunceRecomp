// The emission modules: when an emitter emits, and what a new particle starts with.

#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_StatefulModules.h"
#include "vfx_VectorEst.h"

namespace nn::vfx {
namespace {

// The set matrix's columns times (x, y, z), all four lanes: the first product, then the other two fused on
nn::util::Float4 CombineColumns(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float4& v) {
    const auto lane = [&](f32 a, f32 b, f32 c) { return nn::util::math::fma(c, v.z, nn::util::math::fma(b, v.y, a * v.x)); };
    return {lane(m.c[0].x, m.c[1].x, m.c[2].x), lane(m.c[0].y, m.c[1].y, m.c[2].y),
            lane(m.c[0].z, m.c[1].z, m.c[2].z), lane(m.c[0].w, m.c[1].w, m.c[2].w)};
}

}  // namespace

// The particles owed this frame. The first emission's frame counts from the start time.
f32 EmissionTimeBasedModule::CalcEmissionCount(f32 step, f32 time, f32 rate, f32 randomScale, f32* pPhase) {
    f32 count = 0.0f;
    const s32 intervals = static_cast<s32>(m_Phase / m_CurrentInterval);
    for (s32 i = 0; i < intervals; ++i) count = nn::util::math::fma(randomScale, rate, count);

    if ((m_IsFirstEmissionDone & 1) != 0) return count;
    m_IsFirstEmissionDone = 1;
    if (!(m_CurrentInterval < step)) return nn::util::math::fmax(count, 1.0f);

    f32 end = time + step;
    if (m_IsOneTime) end = nn::util::Min(end, m_EndTime);
    const f32 elapsed = (end - m_StartTime) / m_CurrentInterval;
    *pPhase += elapsed - nn::util::math::floor(elapsed);
    count = rate * elapsed;
    if (m_IsOneTime) count = rate < count ? count : rate;
    return count;
}

void EmissionTimeBasedModule::OnCalc(f32 step, ModuleCalcInfo& info) {
    if (*info.pIsEmissionEnabled != 1) return;
    const f32 time = info.pEmitter->GetTime();
    if (time < m_StartTime) return;
    if (m_IsOneTime && (m_IsFirstEmissionDone & 1) != 0 && time >= m_EndTime) return;

    f32 phase = nn::util::math::fmod(m_Phase, m_CurrentInterval);
    const f32 rate = *m_pEmissionRate * info.pEmitterSet->GetEmissionRateScale();
    const f32 random = m_EmissionRateRandom != 0.0f ? info.pRandom->GetF32() : 0.0f;
    const f32 randomScale = random * (m_EmissionRateRandom / -100.0f) + 1.0f;

    m_Accumulator += CalcEmissionCount(step, time, rate, randomScale, &phase);
    const s32 count = static_cast<s32>(nn::util::math::floor(m_Accumulator));
    if (count > 0) {
        EmitInfo emit;
        emit.pSystem = info.pSystem;
        emit.pEmitterSet = info.pEmitterSet;
        emit.pEmitter = info.pEmitter;
        emit.pRandom = info.pRandom;
        emit.userData = info.userData;
        emit.core = info.core;
        emit.setMatrix = info.pEmitter->GetSetMatrix();
        emit.emitterMatrix = info.pEmitter->CalcLocalMatrix();
        info.pEmitter->EmitParticles(count, emit);

        const f32 interval = m_EmissionInterval + nn::util::math::round(info.pRandom->GetF32() * m_RandomEmissionInterval);
        m_CurrentInterval = interval * info.pEmitterSet->GetEmissionIntervalScale();
        m_Accumulator -= static_cast<f32>(count);
    }

    if (m_IsOneTime) step = nn::util::Min(step, nn::util::Max(m_EndTime - (time + step), 0.0f));
    m_Phase = phase + step;
}

void EmissionTimeBasedModule::Reset() {
    m_Accumulator = 0.0f;
    m_IsFirstEmissionDone = 0;
    m_CurrentInterval = m_EmissionInterval;
    m_Phase = m_EmissionInterval;
}

bool RandomnessModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo&) {
    f32 values[4];
    for (f32& value : values) value = m_Random.GetF32();
    for (s32 i = 0; i < 4; ++i) particle.SetFloat(m_ValueAttributes[i], values[i]);
    return true;
}

// The emitter's three matrix rows
void EmitterMatrixPerParticleModule::OnAttributeBind(AttributeBindInfo& info) {
    m_RowAttributes[0] = info.pEmitter->GetEmitterMatrixRow0Attribute();
    m_RowAttributes[1] = info.pEmitter->GetEmitterMatrixRow1Attribute();
    m_RowAttributes[2] = info.pEmitter->GetEmitterMatrixRow2Attribute();
}

bool EmitterMatrixPerParticleModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    particle.pLifeSlot->birthTime = info.pEmitter->GetTime();

    // (fused per column, and no + 0 on the first three)
    const nn::util::MatrixColumnMajor4x3f& set = info.setMatrix;
    const nn::util::MatrixColumnMajor4x3f& local = info.emitterMatrix;
    nn::util::MatrixColumnMajor4x3f matrix;
    for (s32 i = 0; i < 3; ++i) matrix.c[i] = CombineColumns(set, local.c[i]);
    const nn::util::Float4 moved = CombineColumns(set, local.c[3]);
    matrix.c[3] = {set.c[3].x + moved.x, set.c[3].y + moved.y, set.c[3].z + moved.z, set.c[3].w + moved.w};
    nn::util::MatrixRowMajor4x3f rows;
    nn::util::MatrixConvert(&rows, matrix);
    for (s32 i = 0; i < 3; ++i) {
        particle.SetFloat4(m_RowAttributes[i], {rows.m[i][0], rows.m[i][1], rows.m[i][2], rows.m[i][3]});
    }
    return true;
}

// Shape type 0; the radius its resource found, else its own
bool EmitterShapePointModule::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(0);
    const auto& res = static_cast<const RandomEmissionPositionResource&>(*GetResource());
    m_pRandomPositionRadius = res.pRandomPositionRadius;
    if (m_pRandomPositionRadius == nullptr) FindFloat(&m_pRandomPositionRadius, "RandomEmissionPositionRadius");
    return true;
}

bool EmitterShapePointModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                           EmitShapeInfo& info) {
    const nn::util::Float3 offset = GetRandomUnitVector(info.pRandom);
    const f32 radius = *m_pRandomPositionRadius;
    *pOutPosition = {nn::util::math::fma(radius, offset.x, 0.0f), nn::util::math::fma(radius, offset.y, 0.0f), nn::util::math::fma(radius, offset.z, 0.0f)};

    nn::util::Float3 direction;
    direction.x = info.pRandom->GetF32Signed();
    direction.y = info.pRandom->GetF32Signed();
    direction.z = info.pRandom->GetF32Signed();
    *pOutDirection = NormalizeEst(NormalizeEst(direction));
    return true;
}

}  // namespace nn::vfx
