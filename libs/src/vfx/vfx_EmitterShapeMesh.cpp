// The mesh shape: particles at a mesh's vertices, along their normals
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_Random.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_StatefulModules.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

u64 ParseMeshNumber(const char* pText) { return std::strtoull(pText, nullptr, 10); }

nn::util::Float3 Normalize(const nn::util::Float3& v) {
    const f32 lengthSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lengthSq == 0.0f) return {0.0f, 0.0f, 0.0f};
    const f32 inverse = 1.0f / std::sqrt(lengthSq);
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

}  // namespace

bool EmitterShapeMeshResource::OnInit(const char* pData, ModuleResourceInitInfo& info) {
    if (FindInt(&pEmissionType, "EmitterEmissionType") != FindResult::Found) return false;
    // A record of the renderers' shape: bits 10..12 of +0x18 are 1 when it names a mesh
    u64 bits = 0;
    std::memcpy(&bits, pData + 0x18, sizeof(bits));
    if ((bits & 0x1c00) != 0x400) return true;
    const NameTable& meshes = reinterpret_cast<const RendererData*>(pData)->meshes;
    const s32 index = meshes.count > 0 ? meshes.Find(meshes.ppNames[0]) : -1;
    if (index < 0) return true;
    meshId = ParseMeshNumber(meshes.GetValue<const char*>(index));
    pPrimitive = FindPrimitive(*info.pOwner, meshId);
    return true;
}

// f_8127f1d0: each vertex a particle
s32 EmitterShapeMeshResource::ChangeMaxParticleCount(const MaxParticleArgs&, s32 count) const {
    if (pPrimitive == nullptr || *pEmissionType != 0) return count;
    return pPrimitive->GetVertexCount() * count;
}

bool EmitterShapeMeshModule::OnInit(ModuleInitInfo&) {
    return FindInt(&m_pEmissionType, "EmitterEmissionType") == FindResult::Found &&
           FindFloat3(&m_pScale, "EmitterScale") == FindResult::Found &&
           FindFloat(&m_pPositionRandom, "EmissionPositionRandom") == FindResult::Found &&
           FindBool(&m_pIsInitialVelocityScaled, "IsInitialVelocityScaled") == FindResult::Found;
}

bool EmitterShapeMeshModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const EmitterShapeMeshResource&>(*GetResource());
    info.pEmitter->SetShapeMeshId(resource.meshId);
    info.pEmitter->SetShapeType(0xf);
    m_Vertex = 0;
    return true;
}

// Every vertex once (not times the count)
s32 EmitterShapeMeshModule::ModifyEmitCount(EmitBatchInfo&, s32 count) {
    const Primitive* pPrimitive = static_cast<const EmitterShapeMeshResource&>(*GetResource()).pPrimitive;
    if (pPrimitive == nullptr || *m_pEmissionType != 0) return count;
    return pPrimitive->GetVertexCount();
}

bool EmitterShapeMeshModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                         EmitShapeInfo& info) {
    const Primitive* pPrimitive = static_cast<const EmitterShapeMeshResource&>(*GetResource()).pPrimitive;
    Random* pRandom = info.pRandom;
    if (pPrimitive == nullptr) {
        // a random point of the ball and a random direction
        const f32 jitter = *m_pPositionRandom;
        pOutPosition->x = pRandom->GetF32Signed() * jitter + 0.0f;
        pOutPosition->y = pRandom->GetF32Signed() * jitter + 0.0f;
        pOutPosition->z = pRandom->GetF32Signed() * jitter + 0.0f;
        const f32 x = pRandom->GetF32Signed();
        const f32 y = pRandom->GetF32Signed();
        const f32 z = pRandom->GetF32Signed();
        *pOutDirection = Normalize(Normalize({x, y, z}));
        return true;
    }

    const bool isRandom = *m_pEmissionType == 1;
    const s32 vertex =
        isRandom ? static_cast<s32>(pRandom->GetU32Below(static_cast<u32>(pPrimitive->GetVertexCount()))) : m_Vertex;
    const nn::util::Float3 position = pPrimitive->GetPosition(vertex);
    const nn::util::Float4& setScale = info.pEmitterSet->GetVector2c0();
    const nn::util::Float3& scale = *m_pScale;
    pOutPosition->x = scale.x * setScale.x * position.x;
    pOutPosition->y = scale.y * setScale.y * position.y;
    pOutPosition->z = scale.z * setScale.z * position.z;
    const f32 jitter = *m_pPositionRandom;
    if (isRandom) {
        const nn::util::Float3 unit = GetRandomUnitVector(pRandom);
        pOutPosition->x += unit.x * jitter;
        pOutPosition->y += jitter * unit.y;
        pOutPosition->z += jitter * unit.z;
    } else {
        pOutPosition->x += pRandom->GetF32Signed() * jitter;
        pOutPosition->y += pRandom->GetF32Signed() * jitter;
        pOutPosition->z += pRandom->GetF32Signed() * jitter;
    }
    nn::util::Float3 direction = pPrimitive->GetNormal(vertex);
    if (m_pIsInitialVelocityScaled != nullptr && *m_pIsInitialVelocityScaled == 1) {
        const f32 red = pPrimitive->GetColor0(vertex).x;
        direction = {direction.x * red, direction.y * red, direction.z * red};
    }
    *pOutDirection = direction;
    if (!isRandom) {
        ++m_Vertex;
        if (m_Vertex >= pPrimitive->GetVertexCount()) m_Vertex = 0;
    }
    return true;
}

}  // namespace nn::vfx
