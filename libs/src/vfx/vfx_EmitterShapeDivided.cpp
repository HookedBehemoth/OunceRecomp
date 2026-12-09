// The shapes that emit at even divisions: EmitterDivide16 (a line), EmitterDivide32 and EmitterDivide64 (a table's
// vertices on a sphere) and EmitterDivideCircle.
#include <cmath>
#include <initializer_list>

#include "engine/engine_Calls.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterShape.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_StatefulModules.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

constexpr f32 DegreesToRadians = 0.017453292f;
constexpr f32 RandomMargin = 0.001f;   // keeps a random division below the count
constexpr f32 ArcRandomMargin = 1e-06f;

bool FindAll(std::initializer_list<FindResult> results) {
    for (FindResult result : results) {
        if (result != FindResult::Found) return false;
    }
    return true;
}

nn::util::Float3 Normalize(const nn::util::Float3& v) {
    const f32 lengthSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lengthSq == 0.0f) return {0.0f, 0.0f, 0.0f};
    const f32 inverse = 1.0f / std::sqrt(lengthSq);
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

// The first vertex of a table of this many (engine::pDivide32Vertices: f_8127d070, engine::pDivide64Vertices:
// f_812839a0, which hold the tables of every count from 2 to 64 one after the other)
const nn::util::Float3* FindDivide32Vertices(s32 count) {
    constexpr s32 Counts[] = {2, 3, 4, 6, 8, 12, 20, 32};
    s32 start = 0;
    for (s32 tableCount : Counts) {
        if (tableCount == count) return reinterpret_cast<const nn::util::Float3*>(engine::pDivide32Vertices) + start;
        start += tableCount;
    }
    return nullptr;
}
const nn::util::Float3* FindDivide64Vertices(s32 count) {
    if (count < 2 || count > 64) return nullptr;
    return reinterpret_cast<const nn::util::Float3*>(engine::pDivide64Vertices) + (count * (count - 1) / 2 - 1);
}

// Whether a vertex is inside the latitude arc from +y (f_81464ec0)
bool IsInsideLatitude(f32 arcDegrees, const nn::util::Float3& vertex) {
    const f32 arc = arcDegrees * DegreesToRadians;
    if (arc > 3.1414928f) return true;
    f32 sin = 0.0f;
    f32 cos = 0.0f;
    nn::util::VectorSinCosEst(&sin, &cos, arc);
    return cos < vertex.y;
}

}  // namespace

// --- The resources ---------------------------------------------------------------------------------------------------

bool EmitterDivide16Resource::OnInit(const char*, ModuleResourceInitInfo&) {
    return FindAll({FindInt(&pEmissionType, "EmitterEmissionType"), FindInt(&pDivisionNum, "EmitterDivisionNum")});
}

bool EmitterDivide32Resource::OnInit(const char*, ModuleResourceInitInfo&) {
    return FindAll({FindInt(&pEmissionType, "EmitterEmissionType"), FindInt(&pDivisionNum, "EmitterDivisionNumType")});
}

bool EmitterDivide64Resource::OnInit(const char*, ModuleResourceInitInfo&) {
    return FindAll({FindInt(&pEmissionType, "EmitterDivide64EmissionType"), FindInt(&pDivisionNum, "EmitterDivideNum")});
}

bool EmitterDivideCircleResource::OnInit(const char*, ModuleResourceInitInfo&) {
    if (!FindAll({FindInt(&pEmissionType, "EmitterEmissionType"), FindInt(&pDivisionNum, "EmitterDivideNum")})) return false;
    FindInt(&pDivisionNumRandom, "EmitterDivideNumRandom");
    FindBool(&pIsStartArcRandom, "IsEmitterShapeStartArcRandomEnabled");
    FindBool(&pIsStoppingEmission, "IsStoppingEmissionEnabled");
    FindFloat(&pArc, "EmitterShapeArc");
    FindFloat(&pStartArc, "EmitterShapeStartArc");
    FindFloat(&pRandomArc, "EmitterRandomArc");
    FindFloat(&pPositionRandom, "EmissionPositionRandom");
    FindFloat3(&pRadius, "EmitterRadius");
    FindFloat3(&pShapeScale, "EmitterShapeScale");
    return true;
}

// --- EmitterDivide16 ------------------------------------------------------------------------------------------------

bool EmitterDivide16Module::OnInit(ModuleInitInfo&) {
    return FindAll({FindInt(&m_pEmissionType, "EmitterEmissionType"), FindInt(&m_pDivisionNum, "EmitterDivisionNum")});
}

bool EmitterDivide16Module::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(0xd);
    return FindAll({FindFloat(&m_pLength, "EmitterLength"), FindFloat(&m_pCenterPosition, "EmitterCenterPosition"),
                    FindInt(&m_pDivisionNumRandom, "EmitterDivisionNumRandom"), FindFloat3(&m_pScale, "EmitterScale"),
                    FindFloat(&m_pPositionRandom, "EmissionPositionRandom")});
}

void EmitterDivide16Module::OnCalc(f32, ModuleCalcInfo& info) {
    if (*m_pEmissionType != 0) {
        m_DivisionCount = 1;
        return;
    }
    const s32 count = *m_pDivisionNum;
    if (*m_pDivisionNumRandom == 0) {
        m_DivisionCount = count;
        return;
    }
    const f32 random = info.pRandom->GetF32();
    const f32 left = (random + -RandomMargin) * static_cast<f32>(count) *
                     (static_cast<f32>(*m_pDivisionNumRandom) / 100.0f);
    m_DivisionCount = count - static_cast<s32>(left);
}

s32 EmitterDivide16Module::ModifyEmitCount(EmitBatchInfo&, s32 count) {
    return *m_pEmissionType == 0 ? *m_pDivisionNum * count : count;
}

bool EmitterDivide16Module::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                        EmitShapeInfo& info) {
    s32 count = *m_pDivisionNum;
    switch (*m_pEmissionType) {
    case 2:
        m_DivisionCount = count;
        break;
    case 1:
        m_Division = static_cast<s32>((info.pRandom->GetF32() + -RandomMargin) * static_cast<f32>(count));
        break;
    case 0:
        count = m_DivisionCount;
        break;
    default:
        break;
    }
    const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    f32 length = 0.0f;
    f32 offset = 0.0f;
    if (count - 1 != 0) {
        length = m_pScale->z * *m_pLength * setScale.z;
        offset = length / static_cast<f32>(count - 1) * static_cast<f32>(m_Division);
    }
    const f32 z = offset + std::fma(*m_pCenterPosition, length, length) * -0.5f;
    const nn::util::Float3 unit = GetRandomUnitVector(info.pRandom);
    const f32 jitter = *m_pPositionRandom;
    *pOutPosition = {std::fma(jitter, unit.x, 0.0f), std::fma(jitter, unit.y, 0.0f), std::fma(jitter, unit.z, z)};
    *pOutDirection = {0.0f, 0.0f, 1.0f};
    const s32 next = m_Division + 1;
    m_Division = next == m_DivisionCount ? 0 : next;
    return true;
}

// --- EmitterDivide32, EmitterDivide64 -------------------------------------------------------------------------------

template <bool Is64>
bool EmitterDivideSphereModule<Is64>::OnInit(ModuleInitInfo&) {
    if constexpr (Is64) {
        return FindAll({FindInt(&m_pEmissionType, "EmitterDivide64EmissionType"),
                        FindInt(&m_pDivisionNum, "EmitterDivideNum")});
    } else {
        return FindAll({FindInt(&m_pEmissionType, "EmitterEmissionType"),
                        FindInt(&m_pDivisionNum, "EmitterDivisionNumType")});
    }
}

template <bool Is64>
bool EmitterDivideSphereModule<Is64>::OnStart(ModuleStartInfo& info) {
    info.pEmitter->SetShapeType(Is64 ? 6 : 5);
    return FindAll({FindFloat3(&m_pRadius, "EmitterRadius"),
                    FindInt(&m_pLatitudeAxisType, "EmitterShapeLatitudeAxisType"),
                    FindFloat(&m_pLatitudeArc, "EmitterLatitudeShapeArc"), FindFloat3(&m_pScale, "EmitterShapeScale"),
                    FindFloat(&m_pPositionRandom, "EmissionPositionRandom")});
}

template <bool Is64>
void EmitterDivideSphereModule<Is64>::OnCalc(f32, ModuleCalcInfo&) {
    if constexpr (Is64) {
        m_DivisionCount = *m_pEmissionType == 0 ? *m_pDivisionNum : 1;
    } else {
        m_VertexCount = *m_pDivisionNum;
        m_DivisionCount = *m_pEmissionType != 0 ? 1 : m_VertexCount;
    }
}

template <bool Is64>
s32 EmitterDivideSphereModule<Is64>::ModifyEmitCount(EmitBatchInfo&, s32 count) {
    return *m_pEmissionType == 0 ? *m_pDivisionNum * count : count;
}

template <bool Is64>
bool EmitterDivideSphereModule<Is64>::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                                  EmitShapeInfo& info) {
    const s32 count = Is64 ? *m_pDivisionNum : m_VertexCount;
    if (*m_pEmissionType == 1) {
        m_Division = static_cast<s32>(std::fma(info.pRandom->GetF32(), static_cast<f32>(count), -RandomMargin));
    } else if (*m_pEmissionType == 2) {
        m_DivisionCount = count;
    }
    const nn::util::Float3* pVertices = Is64 ? FindDivide64Vertices(count) : FindDivide32Vertices(count);
    bool isEmitted = false;
    if (pVertices != nullptr && m_Division >= 0 && m_Division < count) {
        nn::util::Float3 vertex = pVertices[m_Division];
        isEmitted = IsInsideLatitude(*m_pLatitudeArc, vertex);
        if (isEmitted) {
            RotateYToAxis(&vertex, *m_pLatitudeAxisType);
            const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
            const nn::util::Float3& radius = *m_pRadius;
            const nn::util::Float3& scale = *m_pScale;
            const nn::util::Float3 unit = GetRandomUnitVector(info.pRandom);
            const f32 jitter = *m_pPositionRandom;
            nn::util::Float3 direction{vertex.x + jitter * unit.x, vertex.y + jitter * unit.y,
                                       vertex.z + jitter * unit.z};
            if (direction.x == 0.0f && direction.y == 0.0f && direction.z == 0.0f) {
                const f32 x = info.pRandom->GetF32Signed();
                const f32 y = info.pRandom->GetF32Signed();
                const f32 z = info.pRandom->GetF32Signed();
                direction = {x, (x == 0.0f && y == 0.0f && z == 0.0f) ? 1.0f : y, z};
            }
            *pOutDirection = Normalize(direction);
            *pOutPosition = {jitter * unit.x + radius.x * scale.x * setScale.x * vertex.x,
                             jitter * unit.y + radius.y * scale.y * setScale.y * vertex.y,
                             jitter * unit.z + radius.z * scale.z * setScale.z * vertex.z};
        }
    }
    const s32 next = m_Division + 1;
    m_Division = next == m_DivisionCount ? 0 : next;
    return isEmitted;
}

template class EmitterDivideSphereModule<false>;
template class EmitterDivideSphereModule<true>;

// --- EmitterDivideCircle --------------------------------------------------------------------------------------------

bool EmitterDivideCircleModule::OnInit(ModuleInitInfo&) {
    const auto& resource = static_cast<const EmitterDivideCircleResource&>(*GetResource());
    if (resource.pEmissionType != nullptr) m_pEmissionType = resource.pEmissionType;
    else FindInt(&m_pEmissionType, "EmitterEmissionType");
    if (resource.pDivisionNum != nullptr) m_pDivisionNum = resource.pDivisionNum;
    else FindInt(&m_pDivisionNum, "EmitterDivideNum");
    return true;
}

bool EmitterDivideCircleModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const EmitterDivideCircleResource&>(*GetResource());
    info.pEmitter->SetShapeType(2);
    if (resource.pRadius != nullptr) m_pRadius = resource.pRadius;
    else FindFloat3(&m_pRadius, "EmitterRadius");
    if (resource.pArc != nullptr) m_pArc = resource.pArc;
    else FindFloat(&m_pArc, "EmitterShapeArc");
    if (resource.pStartArc != nullptr) m_pStartArc = resource.pStartArc;
    else FindFloat(&m_pStartArc, "EmitterShapeStartArc");
    if (resource.pIsStartArcRandom != nullptr) m_pIsStartArcRandom = resource.pIsStartArcRandom;
    else FindBool(&m_pIsStartArcRandom, "IsEmitterShapeStartArcRandomEnabled");
    if (resource.pRandomArc != nullptr) m_pRandomArc = resource.pRandomArc;
    else FindFloat(&m_pRandomArc, "EmitterRandomArc");
    if (resource.pDivisionNumRandom != nullptr) m_pDivisionNumRandom = resource.pDivisionNumRandom;
    else FindInt(&m_pDivisionNumRandom, "EmitterDivideNumRandom");
    if (resource.pShapeScale != nullptr) m_pShapeScale = resource.pShapeScale;
    else FindFloat3(&m_pShapeScale, "EmitterShapeScale");
    if (resource.pPositionRandom != nullptr) m_pPositionRandom = resource.pPositionRandom;
    else FindFloat(&m_pPositionRandom, "EmissionPositionRandom");
    return true;
}

void EmitterDivideCircleModule::OnEmitBatch(EmitBatchInfo& info, s32) {
    s32 count = *m_pDivisionNum;
    if (*m_pEmissionType == 0 && *m_pDivisionNumRandom > 0) {
        const f32 random = info.pRandom->GetF32();
        count -= static_cast<s32>(static_cast<f32>(*m_pDivisionNumRandom) / 100.0f * (random + -ArcRandomMargin) *
                                  static_cast<f32>(count));
        if (count < 2) count = 1;
    }
    m_DivisionCount = count;
    // a whole circle's last division would be its first
    s32 divisor = static_cast<s32>(*m_pArc) == 360 ? count : count - 1;
    if (divisor == 0) divisor = 1;
    m_ArcStep = *m_pArc / static_cast<f32>(divisor);
    m_RandomStartArc = info.pRandom->GetF32() * 360.0f;
    if (*m_pEmissionType == 0) m_Division = 0;
}

s32 EmitterDivideCircleModule::ModifyEmitCount(EmitBatchInfo&, s32 count) {
    return (*m_pEmissionType != 0 ? 1 : m_DivisionCount) * count;
}

bool EmitterDivideCircleModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                            EmitShapeInfo& info) {
    s32 division = m_Division;
    if (*m_pEmissionType == 1) {
        division = static_cast<s32>((info.pRandom->GetF32() + -ArcRandomMargin) * static_cast<f32>(m_DivisionCount));
    }
    const f32 start = *m_pIsStartArcRandom != 0 ? m_RandomStartArc : *m_pStartArc;
    const f32 randomArc = *m_pRandomArc;
    const f32 arc = *m_pArc;
    const f32 degrees =
        randomArc * info.pRandom->GetF32Signed() + start + m_ArcStep * static_cast<f32>(division) + arc * -0.5f;
    f32 sin = 0.0f;
    f32 cos = 0.0f;
    nn::util::VectorSinCosEst(&sin, &cos, degrees * DegreesToRadians);

    // the ring's point (f_81464360), and a random point of a sphere around it
    const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3& radius = *m_pRadius;
    const nn::util::Float3 scale{setScale.x * m_pShapeScale->x, setScale.y * m_pShapeScale->y,
                                 setScale.z * m_pShapeScale->z};
    const f32 jitter = *m_pPositionRandom;
    const f32 height = info.pRandom->GetF32Signed();
    const f32 ringRadius = std::sqrt(1.0f - height * height);
    f32 jitterSin = 0.0f;
    f32 jitterCos = 0.0f;
    const f32 turn = info.pRandom->GetF32();
    nn::util::VectorSinCosEst(&jitterSin, &jitterCos, (turn + turn) * 3.1415927f);
    pOutPosition->x = jitter * ringRadius * jitterCos + radius.x * scale.x * sin;
    pOutPosition->y = jitter * height + 0.0f;
    pOutPosition->z = jitter * ringRadius * jitterSin + radius.z * scale.z * cos;
    // the ring's direction (f_81464530): normalized twice
    *pOutDirection = Normalize(Normalize({sin, 0.0f, cos}));

    if (*m_pEmissionType != 1) {
        const s32 next = m_Division + 1;
        m_Division = next < *m_pDivisionNum ? next : 0;
    }
    return true;
}

}  // namespace nn::vfx
