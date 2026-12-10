// gsys' foliage module (custom module 2): new particles take the place, rotation, texture, scale and age of the
// leaves the GPU cut (FoliageGatherList::cutItems); without foliage they start with no rotation and no spin
// (docs/graphics/vfx-sim.md "Foliage")
#include "gsys/gsys_VfxFoliage.h"
#include "nn/util/util_MinMax.h"

#include <bit>
#include <cstring>
#include <memory>

#include "gsys/gsys_Foliage.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

constexpr s32 kMaxLeaves = 128;
constexpr f32 kTiny = std::bit_cast<f32>(0x29a00000u);   // g_83e604ac

bool IsSet(const u8* pValue) { return pValue != nullptr && *pValue == 1; }

// The particle value types of the module's finders +0x88 / +0x90 / +0xa0
constexpr nn::vfx::AttributeType kTypeFloat = nn::vfx::AttributeType::Float;
constexpr nn::vfx::AttributeType kTypeFloat2 = nn::vfx::AttributeType::Float2;
constexpr nn::vfx::AttributeType kTypeFloat4 = nn::vfx::AttributeType::Float4;

// The cut leaves of the frame before ([[foliage system]+0xf0]+0x338's gather list: the buffer not being filled)
const FoliageGatherList* FindCutLeaves() {
    if (s_pFoliageSystem == nullptr || (s_pFoliageSystem->flags30 & FoliageSystem::Flag30_NoShaderTable) != 0) return nullptr;
    const FoliageCullContext* pContext = s_pFoliageSystem->pCullContext;
    if (pContext == nullptr || pContext->pScene == nullptr) return nullptr;
    return &pContext->pScene->gather;
}
u32 ReadBuffer(const FoliageGatherList& list) {
    const u32 buffer = 1 - list.cutItemBuffer;
    return buffer > 1 ? 0 : buffer;
}

nn::util::Float3 Normalize(const nn::util::Float3& v, f32 sign) {
    const f32 length = nn::util::math::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (!(kTiny < length)) return {0.0f, 0.0f, 0.0f};
    const f32 inverse = 1.0f / length;
    return {inverse * (sign * v.x), inverse * (sign * v.y), inverse * (sign * v.z)};
}
nn::util::Float3 Cross(const nn::util::Float3& a, const nn::util::Float3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// The leaf's rotation (f_805e83f0): the basis X = Y x Z, Y = Z x direction, Z = -normal, as the 3x3 the engine
// inverts (by its D's squared length) and turns into a quaternion {x, y, z, w}
nn::util::Float4 LeafRotation(const nn::util::Float3& direction, const nn::util::Float3& normal) {
    const nn::util::Float3 a = Normalize(direction, 1.0f);
    const nn::util::Float3 b = Normalize(normal, -1.0f);
    const nn::util::Float3 c = Normalize(Cross(b, a), 1.0f);
    const nn::util::Float3 d = Cross(c, b);
    // m[row][column], the columns D, C, B (as the engine's registers: also when D is 0, where it keeps them)
    f32 m00, m01, m02, m10, m11, m12, m20, m21, m22;
    const f32 lengthSquared = d.x * d.x + d.y * d.y + d.z * d.z;
    if (lengthSquared != 0.0f) {
        const f32 s = 1.0f / lengthSquared;
        m00 = s * d.x;
        m10 = s * d.y;
        m20 = s * d.z;
        m01 = s * (d.z * b.y - d.y * b.z);
        m11 = s * (d.x * b.z - d.z * b.x);
        m21 = s * (d.y * b.x - d.x * b.y);
        m02 = s * (d.y * c.z - d.z * c.y);
        m12 = s * (d.z * c.x - d.x * c.z);
        m22 = s * (d.x * c.y - d.y * c.x);
    } else {
        m00 = d.x;
        m01 = d.y;
        m02 = d.z;
        m10 = c.x;
        m11 = c.y;
        m12 = c.z;
        m20 = b.x;
        m21 = b.y;
        m22 = b.z;
    }
    const f32 ww = (m00 + m11 + m22) * 0.25f + 0.25f;
    const f32 xx = ww - (m11 + m22) * 0.5f;
    const f32 yy = ww - (m00 + m22) * 0.5f;
    const f32 zz = ww - (m00 + m11) * 0.5f;
    enum { X, Y, Z, W } largest;
    if (ww <= xx) {
        largest = xx <= yy ? (zz < yy ? Y : Z) : (zz < xx ? X : Z);
    } else if (ww <= yy) {
        largest = zz < yy ? Y : Z;
    } else {
        largest = zz < ww ? W : Z;
    }
    switch (largest) {
        case X: {
            const f32 x = nn::util::math::sqrt(xx);
            const f32 s = 0.25f / x;
            return {x, s * (m01 + m10), s * (m02 + m20), s * (m21 - m12)};
        }
        case Y: {
            const f32 y = nn::util::math::sqrt(yy);
            const f32 s = 0.25f / y;
            return {s * (m01 + m10), y, s * (m12 + m21), s * (m02 - m20)};
        }
        case Z: {
            const f32 z = nn::util::math::sqrt(zz);
            const f32 s = 0.25f / z;
            return {s * (m02 + m20), s * (m12 + m21), z, s * (m10 - m01)};
        }
        default: {
            const f32 w = nn::util::math::sqrt(ww);
            const f32 s = 0.25f / w;
            return {s * (m21 - m12), s * (m02 - m20), s * (m10 - m01), w};
        }
    }
}

// The foliage module (vtable g_84b3a640, 0x178 bytes; the engine's slots +0x318 / +0x330 / +0x358)
class FoliageModule final : public nn::vfx::Module {
public:
    // f_82be75e0: its particle values and its own; the leaves are chosen at the first frame
    bool OnStart(nn::vfx::ModuleStartInfo&) override {
        m_IsListWanted = 1;
        m_HasRotation = Find(&m_Rotation, "Rotation", kTypeFloat4);
        m_HasAngularVelocity = Find(&m_AngularVelocity, "AngularVelocity", kTypeFloat4);
        m_HasTextureIndex = Find(&m_TextureIndex, "TextureIndex", kTypeFloat);
        FindBool(&m_pEnableFoliage, "EnableFoliage");
        FindInt(&m_pFoliageType, "FoliageType");
        FindFloat(&m_pFoliageDecreaseRatio, "FoliageDecreaseRatio");
        m_HasScale = Find(&m_Scale, "Scale", kTypeFloat2);
        m_HasShootLeafId = Find(&m_ShootLeafId, "ShootLeafId", kTypeFloat);
        m_HasYoung = Find(&m_Young, "Young", kTypeFloat);
        m_HasWither = Find(&m_Wither, "Wither", kTypeFloat);
        return true;
    }

    void OnCalcBegin(f32 step, nn::vfx::ModuleCalcBeginInfo& info) override;
    bool OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) override;

    bool HasStartEvent() const override { return true; }          // f_82be7920
    bool HasCalcBeginEvent() const override { return true; }      // f_82be7930
    bool HasParticleInitEvent() const override { return true; }   // f_82be7950

private:
    u8 Find(nn::vfx::ParticleAttributeRef* pOut, std::string_view name, nn::vfx::AttributeType type) {
        return FindParticleValue(pOut, name, type) == nn::vfx::FindResult::Found ? 1 : 0;
    }

    nn::vfx::ParticleAttributeRef m_Rotation{};          // +0x30: a quaternion
    nn::vfx::ParticleAttributeRef m_AngularVelocity{};   // +0x48
    nn::vfx::ParticleAttributeRef m_TextureIndex{};      // +0x60
    nn::vfx::ParticleAttributeRef m_Scale{};             // +0x78: Float2
    nn::vfx::ParticleAttributeRef m_ShootLeafId{};       // +0x90
    nn::vfx::ParticleAttributeRef m_Young{};             // +0xa8
    nn::vfx::ParticleAttributeRef m_Wither{};            // +0xc0
    const u8* m_pEnableFoliage = nullptr;                // +0xd8
    const s32* m_pFoliageType = nullptr;                 // +0xe0: 1 and 2: the cut items of those kinds, else kind 0
    const f32* m_pFoliageDecreaseRatio = nullptr;        // +0xe8: of the items skipped
    u8 m_Leaves[kMaxLeaves] = {};                        // +0xf0: the cut items the particles take, by particle
    s32 m_LeafCount = 0;                                 // +0x170
    u8 m_IsListWanted = 0;                               // +0x174
    // (the engine writes a value it did not find at the record's start; here such values are left alone)
    u8 m_HasRotation = 0;
    u8 m_HasAngularVelocity = 0;
    u8 m_HasTextureIndex = 0;
    u8 m_HasScale = 0;
    u8 m_HasShootLeafId = 0;
    u8 m_HasYoung = 0;
    u8 m_HasWither = 0;
};
static_assert(sizeof(FoliageModule) == 0x178 + 8);

// f_82be7750: once, the cut items of its kind, every (1 / (1 - ratio))th
void FoliageModule::OnCalcBegin(f32, nn::vfx::ModuleCalcBeginInfo&) {
    if (m_IsListWanted != 1) return;
    m_IsListWanted = 0;
    if (!IsSet(m_pEnableFoliage)) return;
    m_LeafCount = 0;
    const FoliageGatherList* pList = FindCutLeaves();
    if (pList == nullptr) return;
    const u32 buffer = ReadBuffer(*pList);
    const s32 count = nn::util::Min<s32>(static_cast<s32>(pList->cutItemCounts[buffer]), kMaxLeaves);
    const FoliageCutItemBuffer& items = pList->cutItems[buffer];
    const f32 ratio = m_pFoliageDecreaseRatio != nullptr ? *m_pFoliageDecreaseRatio : 0.0f;
    const f32 step = 0.0f <= ratio ? 1.0f / (1.0f - nn::util::Min(ratio, 1.0f)) : 1.0f;
    for (s32 i = 0; i < kMaxLeaves; ++i) {
        const f32 at = nn::util::math::floor(step * static_cast<f32>(i));
        if (!(at < static_cast<f32>(count))) return;
        const s32 index = static_cast<s32>(at);
        const FoliageCutItem& item = items.pItems[static_cast<u32>(index) < items.capacity ? index : 0];
        bool isTaken;
        if (m_pFoliageType == nullptr || *m_pFoliageType == 0) isTaken = item.kind == 0;
        else if (*m_pFoliageType == 1) isTaken = item.kind == 1;
        else isTaken = item.kind == 2;
        if (!isTaken) continue;
        m_Leaves[m_LeafCount < kMaxLeaves ? m_LeafCount : 0] = static_cast<u8>(index);
        ++m_LeafCount;
    }
}

// f_805e83f0 (+0x358): false (the particle dies) past the leaves taken
bool FoliageModule::OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) {
    if (!IsSet(m_pEnableFoliage)) {
        if (m_HasRotation) particle.SetFloat4(m_Rotation, {0.0f, 0.0f, 0.0f, 0.0f});
        if (m_HasAngularVelocity) particle.SetFloat4(m_AngularVelocity, {0.0f, 0.0f, 0.0f, 0.0f});
        return true;
    }
    if (m_LeafCount <= particle.index) return false;
    const u8 leaf = m_Leaves[particle.index < kMaxLeaves ? particle.index : 0];
    const FoliageGatherList* pList = FindCutLeaves();
    if (pList == nullptr) return false;
    const FoliageCutItemBuffer& items = pList->cutItems[ReadBuffer(*pList)];
    const FoliageCutItem& item = items.pItems[leaf < items.capacity ? leaf : 0];

    if (m_HasTextureIndex) particle.SetFloat(m_TextureIndex, static_cast<f32>(item.unk14));
    if (m_HasScale) {
        nn::vfx::ParticleAttributeRef scaleY = m_Scale;
        scaleY.offset += sizeof(f32);
        particle.SetFloat(m_Scale, item.unk18);
        particle.SetFloat(scaleY, item.unk1c);
    }
    // the shoot kinds (1 and 2) are 0.5
    if (m_HasShootLeafId) {
        particle.SetFloat(m_ShootLeafId, static_cast<u32>(item.kind - 1) > 1 ? static_cast<f32>(item.unitKind) : 0.5f);
    }
    if (m_HasYoung) particle.SetFloat(m_Young, std::bit_cast<f32>(item.unk08));
    if (m_HasWither) particle.SetFloat(m_Wither, std::bit_cast<f32>(item.unk0c));
    if (m_HasRotation) particle.SetFloat4(m_Rotation, LeafRotation(item.unk2c, item.unk38));
    if (m_HasAngularVelocity) particle.SetFloat4(m_AngularVelocity, {0.0f, 0.0f, 0.0f, 0.0f});

    // its place: the item's (a kind 2 item's half its height up its normal), in the emitter's space
    nn::util::Float3 world = item.unk20;
    if (item.kind == 2) {
        const f32 half = item.unk1c * 0.5f;
        world = {world.x + item.unk38.x * half, world.y + item.unk38.y * half, world.z + item.unk38.z * half};
    }
    nn::util::MatrixColumnMajor4x3f inverse;
    nn::util::MatrixInverse(&inverse, info.pEmitter->CalcParticleEmitterMatrix(particle));
    nn::util::Float3 local;
    nn::util::VectorTransform(&local, world, inverse);
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), local);
    return true;
}

class FoliageResource final : public nn::vfx::ModuleResource {
public:
    nn::vfx::Module* CreateModule(nn::vfx::ModuleCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            pMemory = info.pAllocator->Allocate(sizeof(FoliageModule), alignof(FoliageModule));
        } else if (info.pContext != nullptr && info.pContext->GetHostSetHeap() != nullptr) {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(FoliageModule), 8);
        }
        if (pMemory == nullptr) return nullptr;
        std::memset(pMemory, 0, sizeof(FoliageModule));
        auto* pModule = std::construct_at(static_cast<FoliageModule*>(pMemory));
        return pModule->Init(*this, info) ? pModule : nullptr;
    }
    nn::vfx::AlignedSize GetModuleSize() override { return {sizeof(FoliageModule), alignof(FoliageModule)}; }
};

}  // namespace

nn::vfx::ModuleResource* CreateVfxFoliageResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(FoliageResource), alignof(FoliageResource));
    return pMemory != nullptr ? std::construct_at(static_cast<FoliageResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
