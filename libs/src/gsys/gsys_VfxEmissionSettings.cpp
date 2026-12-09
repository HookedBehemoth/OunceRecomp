// gsys' EmissionSettings module (custom module 0): new particles put on the ground below them or at a fixed height,
// dropped under cover, given their actor's velocity, and killed when they fall through the ground, with an XLink event
// there (docs/graphics/vfx-sim.md "EmissionSettings")
#include "gsys/gsys_VfxEmissionSettings.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

// The physics world's query layers and the layers a ray hits (docs/graphics/vfx-sim.md "The collision filter")
constexpr u32 kLayerPlayer = 3;
constexpr u32 kLayerCharacter = 4;
constexpr u64 kMaskGround = 0x364;          // GroundObject, Water, GroundHighRes, GroundHighResRough, GroundStaticTree
constexpr u64 kMaskGroundNoWater = 0x344;   // the same without Water

// The materials of water, as the hook tests them (below 0x2c)
constexpr u64 kWaterMaterials = 0x803f0000000ull;
constexpr u64 kWaterClassMaterials = 0x80270000000ull;

// The game's ray query (vtable g_84c9e370's object, on the stack of vfx_emission_settings_particle_init; its filter
// info's vtable g_84cd7580's). Offsets as the hook fills them
struct RayQuery {
    alignas(16) u8 bytes[0x200] = {};

    template <typename T>
    T& At(usize offset) { return *reinterpret_cast<T*>(bytes + offset); }

    // as the hook's ground ray and contact ray fill it
    RayQuery(u32 layer, u64 mask, const nn::util::Float3& from, const nn::util::Float3& to) {
        At<const void*>(0x00) = engine::pRayQueryVtable + 0x10;
        At<nn::util::Float3>(0x08) = from;
        At<nn::util::Float3>(0x14) = to;
        At<u32>(0x3c) = 0xbf800000u;   // -1.0f
        At<void*>(0x60) = bytes + 0x128;
        At<u32>(0x84) = 1;
        At<u32>(0x90) = 1;
        At<u32>(0x114) = 1;
        At<u8>(0x118) = 4;
        At<const void*>(0x128) = engine::pCollisionFilterVtable + 0x10;
        At<u64>(0x130) = layer;
        At<u64>(0x138) = mask;
        At<u64>(0x140) = 0x07ffffffeeffffffull;
        At<u64>(0x148) = 0x3fffff;
        At<u64>(0x150) = 0x07ffffffeeffffffull;
        At<u64>(0x158) = 1;
    }

    // The world's lock around the cast ([[g_84c9df00]+0xc0] +0x30, then the lock's +0x18 / +0x20)
    static void* Lock(void* pQuery) {
        void* pWorld = *reinterpret_cast<void* const*>(static_cast<const u8*>(engine::pPhysicsSystem) + 0xc0);
        const u32 key = engine::CallVirtual<u32>("vfx_ray_query_key", 0x20 / 8, pQuery);
        void* pLock = engine::CallVirtual<void*>("vfx_ray_world_lock", 0x30 / 8, pWorld, key);
        engine::CallVirtual<void>("vfx_ray_lock_enter", 0x18 / 8, pLock);
        return pLock;
    }
    static void Unlock(void* pLock) { engine::CallVirtual<void>("vfx_ray_lock_leave", 0x20 / 8, pLock); }

    // Reset (phys_query_reset, its +0x68), cast (phys_query_cast, +0x70) and its +0x78 under
    // the world's lock. Returns the flags byte +0x118 as it was before the cast
    u8 Cast() {
        engine::CallVirtual<void>("vfx_ray_query_reset", 0x68 / 8, bytes);
        void* pLock = Lock(bytes);
        engine::CallVirtual<void>("vfx_ray_query_cast", 0x70 / 8, bytes, nullptr);
        engine::CallVirtual<void>("vfx_ray_query_end", 0x78 / 8, bytes);
        Unlock(pLock);
        const u8 flags = At<u8>(0x118);
        At<u8>(0x118) = static_cast<u8>((flags & 0xfc) | 2);
        return flags;
    }

    bool IsHit() { return At<u8>(0x20) == 1; }
    nn::util::Float3 HitPosition() { return At<nn::util::Float3>(0x24); }
    nn::util::Float3 HitNormal() { return At<nn::util::Float3>(0x30); }
    u32 HitMaterial() { return At<u32>(0x48); }
    u32 HitSubMaterial() { return At<u32>(0x4c); }

    // f_83a3b760: whether the body the ray hit (+0x120) is still in the world
    bool IsBodyThere() {
        void* pLock = Lock(bytes);
        bool isThere = false;
        const u64 body = At<u64>(0x120);
        if (body != ~0ull) {
            void* pBodies = *reinterpret_cast<void* const*>(static_cast<const u8*>(engine::pPhysicsSystem) + 0x600);
            const u32 key = engine::CallVirtual<u32>("vfx_ray_query_key", 0x20 / 8, bytes);
            const u8* pSpace = engine::CallVirtual<const u8*>("vfx_ray_body_space", 0x60 / 8, pBodies, key);
            void* pTable = *reinterpret_cast<void* const*>(pSpace + 0xe0);
            isThere = engine::CallVirtual<bool>("vfx_ray_body_valid", 0xf8 / 8, pTable, body);
        }
        Unlock(pLock);
        return isThere;
    }

    // The hit body's flags (+0x70), as the hook takes the body: tested first when the flags' bit 3 was set. (No body: the game reads through null; here the flags are 0)
    u64 HitBodyFlags(u8 flagsBefore) {
        const u8* pBody = At<const u8*>(0x178);
        if ((flagsBefore >> 3 & 1) != 0 && !IsBodyThere()) pBody = nullptr;
        return pBody != nullptr ? *reinterpret_cast<const u64*>(pBody + 0x70) : 0;
    }
};

bool IsSet(const u8* pValue) { return pValue != nullptr && *pValue == 1; }

// DisableIndoors' up-ray (in vfx_emission_settings_particle_init): the game's own query (vtables
// pUpRayQuery*), cast by vfx_emission_ray_cast in a query context of its own, with a frame heap in the query's 0x5c0
// bytes. The frame as the hook lays it out on its stack (its sp+0x30 ..); true: something of the layers 5, 6, 8, 9
// (mask 0x360, query layer 3) lies from 1 to 50 above the point
bool IsUnderCover(const nn::util::Float3& world) {
    struct alignas(16) Frame {
        u8 query[0x180];        // sp+0x30
        u8 heapMemory[0x5c0];   // sp+0x1b0: the frame heap's
        u8 context[0x410];      // sp+0x770 (f_803bd550 .. f_803bd8d0)
        u8 heapInfo[0x30];      // sp+0xb80: what the frame heap is made from
    };
    Frame frame{};
    u8* pQuery = frame.query;
    const auto at = [&](usize offset) { return pQuery + offset; };
    const auto put = [&]<typename T>(usize offset, T value) { std::memcpy(at(offset), &value, sizeof value); };

    std::memcpy(at(0x28), engine::pUpRayQueryDefaults, 0x24);
    put(0x4c, 0x7fc00000u);
    put(0x68, u64{0xbf800000u});
    put(0x10c, 1u);
    put(0x120, static_cast<const void*>(engine::pCollisionFilterVtable + 0x10));   // its filter: +0x128 layer, +0x130 mask
    put(0x128, u64{0xe});
    put(0x130, u64{0x3fffff});
    put(0x138, u64{0x07ffffffeeffffffull});
    put(0x140, u64{0x3fffff});
    put(0x148, u64{0x07ffffffeeffffffull});
    put(0x150, u64{1});
    put(0x78, static_cast<void*>(at(0x120)));
    put(0x00, static_cast<const void*>(engine::pUpRayQueryBaseVtable));
    put(0x170, static_cast<const void*>(engine::pUpRayQueryPartVtable));

    // the frame heap: +4 8 (its header 0x1c0 bytes), +0xc 1, +0x10 its name, +0x20 -1
    static const char kNoName[] = "no name";
    const auto putInfo = [&]<typename T>(usize offset, T value) { std::memcpy(frame.heapInfo + offset, &value, sizeof value); };
    putInfo(0x00, u64{0x800000000ull});
    putInfo(0x08, u64{0x100000000ull});
    putInfo(0x10, static_cast<const char*>(kNoName));
    putInfo(0x20, ~u64{0});
    void* pHeap = engine::CallCode<void*>("vfx_up_ray_heap", engine::addresses.pFrameHeapCreate, frame.heapInfo,
                                          frame.heapMemory, static_cast<u32>(sizeof frame.heapMemory));
    put(0x178, pHeap);
    put(0x168, pHeap);
    put(0x70, pHeap);
    put(0x00, static_cast<const void*>(engine::pUpRayQueryVtable));
    engine::CallCode<void>("vfx_up_ray_context", engine::addresses.pQueryContextInit, frame.context, 0.5f);

    u64 context = 0;
    std::memcpy(&context, frame.context + 8, sizeof context);
    put(0x08, context);
    put(0x10, nn::util::Float3{world.x, world.y + 1.0f, world.z});
    put(0x1c, nn::util::Float3{world.x, world.y + 50.0f, world.z});
    put(0x130, u64{0x360});
    u32 layer = 0;
    std::memcpy(&layer, at(0x128), sizeof layer);
    put(0x128, (layer & 0xffffffc0u) | 3u);
    u16 flags = 0;
    std::memcpy(&flags, at(0x110), sizeof flags);
    put(0x110, static_cast<u16>(flags | 0x2c));
    const bool isHit = engine::CallCode<bool>("vfx_emission_ray_cast", engine::addresses.pEmissionRayCast, pQuery);

    put(0x00, static_cast<const void*>(engine::pUpRayQueryVtable));
    engine::CallCode<void>("vfx_up_ray_context_end", engine::addresses.pQueryContextEnd, frame.context);
    put(0x00, static_cast<const void*>(engine::pUpRayQueryBaseVtable));
    put(0x170, static_cast<const void*>(engine::pUpRayQueryPartVtable));
    engine::CallVirtual<void>("vfx_up_ray_heap_end", 0x10 / 8, pHeap);
    return isHit;
}

// The text f_8045fd50 is given (a buffer's {text, size} and its 0x100 bytes after them)
struct NameBuffer {
    char* pText = text;
    s32 size = sizeof text;
    char text[0x100] = {};
};
static_assert(NN_OFFSETOF(NameBuffer, text) == 0xc);

// What f_8045fd50 fills: the effect's and the sound's XLink slot (a table, an index in it and the id the slot must still
// hold)
struct XLinkHandles {
    s8 effectTable = -1;
    u8 reserved01 = 0;
    s16 effectIndex = -1;
    s32 effectId = 0;
    s8 soundTable = -1;
    u8 reserved09 = 0;
    s16 soundIndex = -1;
    s32 soundId = 0;
};
static_assert(sizeof(XLinkHandles) == 0x10);

// The slot a handle names while it still holds its event, else null
u8* FindXLinkSlot(s8 table, s16 index, s32 id) {
    if (index == -1) return nullptr;
    u8* pSlot = engine::pXLinkSlotBases[table] + engine::pXLinkSlotStrides[table] * static_cast<u64>(static_cast<s64>(index));
    if (pSlot == nullptr || *reinterpret_cast<const s32*>(pSlot + 0x20) != id) return nullptr;
    return pSlot;
}

// f_80399ca0's result: the proc, its use count (+0x1b8) raised when isCounted
struct ProcUse {
    u8* pProc = nullptr;
    u8 isCounted = 0;
    u8 reserved09[7] = {};
};

// The game's proc of that name (murmur3) among the procs by name (their list at +0x50, a node's hash at its -0x20 and
// its link at -0x18)
const game::ProcLink* FindNamedProc(u32 nameHash) {
    const u8* pEnd = static_cast<const u8*>(engine::pNamedProcs) + 0x50;
    for (const u8* pNode = *reinterpret_cast<const u8* const*>(pEnd + 8); pNode != pEnd;
         pNode = *reinterpret_cast<const u8* const*>(pNode + 8)) {
        if (*reinterpret_cast<const u32*>(pNode - 0x20) == nameHash) return reinterpret_cast<const game::ProcLink*>(pNode - 0x18);
    }
    return nullptr;
}

// A particle's vector value where the engine keeps it (f_8003d220 / f_805ec900 then the kind's place)
nn::util::Float3 ReadParticleFloat3(const nn::vfx::ParticleAccessor& particle, const nn::vfx::ParticleAttributeRef& attr) {
    const u8* pCpu = reinterpret_cast<const u8*>(particle.pCpuSlot);
    switch (attr.source) {
        case nn::vfx::ParticleAttributeSource_CpuSlot00: return *reinterpret_cast<const nn::util::Float3*>(pCpu);
        case nn::vfx::ParticleAttributeSource_CpuSlot0c: return *reinterpret_cast<const nn::util::Float3*>(pCpu + 0xc);
        case nn::vfx::ParticleAttributeSource_CpuSlot28: return *reinterpret_cast<const nn::util::Float3*>(pCpu + 0x28);
        default: {
            const nn::vfx::ParticleAttributeBuffer* pBuffer = particle.pAttributes;
            const u8* pRecord = pBuffer->pData + pBuffer->stride * static_cast<s64>(particle.index) + attr.offset;
            return *reinterpret_cast<const nn::util::Float3*>(pRecord);
        }
    }
}

nn::util::Float3 Transform(const nn::util::MatrixColumnMajor4x3f& matrix, const nn::util::Float3& v) {
    nn::util::Float3 out;
    nn::util::VectorTransform(&out, v, matrix);
    return out;
}

// A world position back into the particle's emitter space (f_8003d280 with the inverse of f_805eabe0's matrix)
void SetWorldPosition(nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter,
                      const nn::util::Float3& world) {
    nn::util::MatrixColumnMajor4x3f inverse;
    nn::util::MatrixInverse(&inverse, emitter.CalcParticleEmitterMatrix(particle));
    particle.SetFloat3(emitter.GetPositionAttribute(), Transform(inverse, world));
}

// The EmissionSettings module (vtable g_84b3ae30, 0xe8 bytes; the engine's slots +0x318 / +0x358 / +0x360)
class EmissionSettingsModule final : public nn::vfx::Module {
public:
    // vfx_emission_settings_res_init: every value, missing ones left null (it starts either way)
    bool OnStart(nn::vfx::ModuleStartInfo&) override {
        FindBool(&m_pDisableIndoors, "DisableIndoors");
        FindBool(&m_pEnableGroundEmission, "EnableGroundEmission");
        FindBool(&m_pDisableOnWater, "DisableOnWater");
        FindBool(&m_pOnlyOnSoil, "OnlyOnSoil");
        FindBool(&m_pOnlyOnStone, "OnlyOnStone");
        FindBool(&m_pOnlyOnLava, "OnlyOnLava");
        FindBool(&m_pOnlyOnWater, "OnlyOnWater");
        FindBool(&m_pOnlyOnGrass, "OnlyOnGrass");
        FindBool(&m_pIgnoreWater, "IgnoreWater");
        FindBool(&m_pIgnoreKinematic, "IgnoreKinematic");
        FindBool(&m_pIgnoreDynamic, "IgnoreDynamic");
        FindFloat(&m_pHeightOffset, "HeightOffset");
        FindBool(&m_pInheritActorInitialVelocity, "InheritActorInitialVelocity");
        FindFloat(&m_pXZVelocityInheritRatio, "XZVelocityInheritRatio");
        FindFloat(&m_pYVelocityInheritRatio, "YVelocityInheritRatio");
        FindFloat(&m_pInheritSpeedLimit, "InheritSpeedLimit");
        FindBool(&m_pAlignRotationToInitialVelocity, "AlignRotationToInitialVelocity");
        FindBool(&m_pDestroyOnGroundContact, "DestroyOnGroundContact");
        FindBool(&m_pEmitXLinkOnGroundContact, "EmitXLinkOnGroundContact");
        FindBool(&m_pEnableFixedHeight, "EnableFixedHeight");
        FindFloat(&m_pHeightY, "HeightY");
        return true;
    }

    bool OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) override;
    void OnParticlePreCalc(f32 step, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticlePreCalcInfo& info) override;

    bool HasStartEvent() const override { return true; }               // f_82be7f50
    bool HasParticleInitEvent() const override { return true; }        // f_82be7f60
    bool HasParticlePreCalcEvent() const override { return true; }     // f_82be7f70

private:
    bool PutOnGround(nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter);
    void InheritActorVelocity(nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter,
                              const VfxSetUserData& userData);
    void FindGroundBelow(const nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter);
    void EmitContactXLink(const nn::vfx::EmitterSet& set);

    const u8* m_pDisableIndoors = nullptr;                  // +0x30
    const u8* m_pEnableGroundEmission = nullptr;            // +0x38
    const u8* m_pDisableOnWater = nullptr;                  // +0x40
    const u8* m_pOnlyOnSoil = nullptr;                      // +0x48
    const u8* m_pOnlyOnStone = nullptr;                     // +0x50
    const u8* m_pOnlyOnLava = nullptr;                      // +0x58
    const u8* m_pOnlyOnWater = nullptr;                     // +0x60
    const u8* m_pOnlyOnGrass = nullptr;                     // +0x68
    const u8* m_pIgnoreWater = nullptr;                     // +0x70
    const u8* m_pIgnoreKinematic = nullptr;                 // +0x78
    const u8* m_pIgnoreDynamic = nullptr;                   // +0x80
    const f32* m_pHeightOffset = nullptr;                   // +0x88
    const u8* m_pEnableFixedHeight = nullptr;               // +0x90
    const f32* m_pHeightY = nullptr;                        // +0x98
    const u8* m_pInheritActorInitialVelocity = nullptr;     // +0xa0
    const f32* m_pXZVelocityInheritRatio = nullptr;         // +0xa8
    const f32* m_pYVelocityInheritRatio = nullptr;          // +0xb0
    const f32* m_pInheritSpeedLimit = nullptr;              // +0xb8
    const u8* m_pAlignRotationToInitialVelocity = nullptr;  // +0xc0 (not read)
    const u8* m_pDestroyOnGroundContact = nullptr;          // +0xc8
    const u8* m_pEmitXLinkOnGroundContact = nullptr;        // +0xd0
    // +0xd8: the ground the last new particle's contact ray hit (x NaN: none yet, f_80875dc0), +0xe4: it was water
    nn::util::Float3 m_Ground = {std::bit_cast<f32>(0x7fc00000u), 0.0f, 0.0f};
    u8 m_IsGroundWater = 0;
};
static_assert(sizeof(EmissionSettingsModule) == 0xe8);

// EnableGroundEmission: the ground ray from 1 above the new particle to 600 below. false: the particle dies
bool EmissionSettingsModule::PutOnGround(nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter) {
    const nn::util::Float3 local = ReadParticleFloat3(particle, emitter.GetPositionAttribute());
    const nn::util::Float3 world = Transform(emitter.CalcParticleEmitterMatrix(particle), local);
    if (!(std::fabs(world.x) < 5000.0f && std::fabs(world.z) < 4000.0f)) return false;   // g_83e60fec, 4000

    RayQuery ray(kLayerCharacter, IsSet(m_pIgnoreWater) ? kMaskGroundNoWater : kMaskGround,
                 {world.x, world.y + 1.0f, world.z}, {world.x, world.y + -600.0f, world.z});
    const u8 flagsBefore = ray.Cast();
    if (!ray.IsHit()) return false;
    const u32 material = ray.HitMaterial();

    // the kinematic and dynamic bodies left out (the body's flags: bit 6, bit 7)
    bool isKept = true;
    if (IsSet(m_pIgnoreKinematic)) {
        const u64 body = ray.HitBodyFlags(flagsBefore);
        isKept = (body >> 6 & 1) != 0 || (body & 0x80) == 0;
    }
    if (IsSet(m_pIgnoreDynamic)) {
        const u64 body = ray.HitBodyFlags(flagsBefore);
        if ((body >> 6 & 1) == 0) isKept = isKept && (body >> 7 & 1) != 0;
    }
    if (!isKept) return false;

    const bool isWater = material < 0x2c && (1ull << material & kWaterMaterials) != 0;
    if (isWater && (*m_pDisableOnWater & 1) != 0) return false;

    // OnlyOn*: the material's class must be one of them (soil 1, stone 2, lava 4, water 8, grass 0x10)
    u32 only = (*m_pOnlyOnSoil | *m_pOnlyOnStone << 1 | *m_pOnlyOnLava << 2 | *m_pOnlyOnWater << 3) & 0xf;
    if (*m_pOnlyOnGrass != 0) only |= 0x10;
    if (only != 0) {
        u32 kind = 0;
        if (material == 2) kind = 0x10;
        else if (material < 0x2c && material == 7) kind = ray.HitSubMaterial() == 0x13 ? 4 : 2;
        else if (material < 0x2c && (1ull << material & kWaterClassMaterials) != 0) kind = 8;
        else if (material < 0x2c && material == 0x1f) kind = 4;
        else kind = material == 1 ? 1 : 0;
        if ((kind & only) == 0) return false;
    }
    if (ray.HitNormal().y < 0.05f) return false;   // g_83e60ab0: too steep

    SetWorldPosition(particle, emitter, {world.x, ray.HitPosition().y + *m_pHeightOffset, world.z});
    return true;
}

// InheritActorInitialVelocity: the actor's velocity (its proc +0x388), at most InheritSpeedLimit long, times the ratios a
// frame, added to the particle's in world space
void EmissionSettingsModule::InheritActorVelocity(nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter,
                                                  const VfxSetUserData& userData) {
    VfxSetUserDataOwner* pOwner = userData.pOwner;
    if (pOwner == nullptr || !pOwner->link.IsSet() || !pOwner->link.IsAlive()) return;
    pOwner->link.Touch();
    nn::os::MutexType* pUseLock = nullptr;
    const u8* pProc = static_cast<const u8*>(pOwner->link.Acquire(&pUseLock));
    if (pProc == nullptr) return;

    nn::util::Float3 actor = *reinterpret_cast<const nn::util::Float3*>(pProc + 0x388);
    const f32 limit = *m_pInheritSpeedLimit;
    const f32 length = std::sqrt(actor.x * actor.x + actor.y * actor.y + actor.z * actor.z);
    if (limit < length) {
        nn::util::Float3 unit{};
        if (length <= std::bit_cast<f32>(0x29a00000u)) {   // g_83e604ac
            unit = {0.0f, 0.0f, 0.0f};
        } else if (length == INFINITY) {
            const f32 s = std::bit_cast<f32>(0x1f139a6au);   // g_83e60ccc
            const nn::util::Float3 small = {actor.x * s, actor.y * s, actor.z * s};
            const f32 inverse = 1.0f / std::sqrt(small.x * small.x + small.y * small.y + small.z * small.z);
            unit = {inverse * small.x, inverse * small.y, inverse * small.z};
        } else {
            const f32 inverse = 1.0f / length;
            unit = {inverse * actor.x, inverse * actor.y, inverse * actor.z};
        }
        actor = {unit.x * limit, unit.y * limit, unit.z * limit};
    }
    const f32 perFrame = std::bit_cast<f32>(0x3c888866u);   // g_83e60bac (1/60)
    const f32 xz = *m_pXZVelocityInheritRatio * perFrame;
    const f32 y = *m_pYVelocityInheritRatio * perFrame;

    const nn::vfx::ParticleAttributeRef velocityAttr = emitter.GetDirectionAttribute();
    const nn::util::Float3 velocity = ReadParticleFloat3(particle, velocityAttr);
    const nn::util::MatrixColumnMajor4x3f rotation = emitter.CalcParticleEmitterRotation(particle);
    nn::util::Float3 world;
    nn::util::VectorTransformNormal(&world, velocity, rotation);
    world = {world.x + xz * actor.x, world.y + y * actor.y, world.z + xz * actor.z};
    nn::util::MatrixColumnMajor4x3f inverse;
    nn::util::MatrixInverse(&inverse, emitter.CalcParticleEmitterRotation(particle));
    nn::util::Float3 local;
    nn::util::VectorTransformNormal(&local, world, inverse);
    particle.SetFloat3(velocityAttr, local);
    if (pUseLock != nullptr) nn::os::UnlockMutex(pUseLock);
}

// DestroyOnGroundContact: the ground 500 below the new particle, kept for the contact test (and whether it is water)
void EmissionSettingsModule::FindGroundBelow(const nn::vfx::ParticleAccessor& particle, const nn::vfx::Emitter& emitter) {
    const nn::util::Float3 local = ReadParticleFloat3(particle, emitter.GetPositionAttribute());
    const nn::util::Float3 world = Transform(emitter.CalcParticleEmitterMatrix(particle), local);
    RayQuery ray(kLayerPlayer, kMaskGround, world, {world.x, world.y + -500.0f, world.z});
    ray.Cast();
    if (!ray.IsHit()) return;
    m_Ground = ray.HitPosition();
    if (std::bit_cast<u32>(m_Ground.x) == 0x7fc00000u) m_Ground = {0.0f, 0.0f, 0.0f};
    const u32 material = ray.HitMaterial();
    if (material < 0x2c && (1ull << material & kWaterMaterials) != 0) m_IsGroundWater = 1;
}

// vfx_emission_settings_particle_init (+0x358)
bool EmissionSettingsModule::OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) {
    const nn::vfx::Emitter& emitter = *info.pEmitter;
    if (*m_pEnableGroundEmission == 1 && !PutOnGround(particle, emitter)) return false;
    if (IsSet(m_pEnableFixedHeight)) {
        nn::util::Float3 world =
            Transform(emitter.CalcParticleEmitterMatrix(particle), ReadParticleFloat3(particle, emitter.GetPositionAttribute()));
        world.y = *m_pHeightY;
        SetWorldPosition(particle, emitter, world);
    }
    if (IsSet(m_pDisableIndoors)) {
        const nn::util::Float3 world =
            Transform(emitter.CalcParticleEmitterMatrix(particle), ReadParticleFloat3(particle, emitter.GetPositionAttribute()));
        if (IsUnderCover(world)) return false;
    }
    const auto* pUserData = static_cast<const VfxSetUserData*>(info.pEmitterSet->GetUserData());
    if (pUserData != nullptr && (*m_pInheritActorInitialVelocity & 1) != 0) InheritActorVelocity(particle, emitter, *pUserData);
    if (IsSet(m_pDestroyOnGroundContact)) FindGroundBelow(particle, emitter);
    return true;
}

// vfx_emission_settings_frame (+0x360): a particle at or below the kept ground dies (its lifespan 0), with the contact's
// XLink when EmitXLinkOnGroundContact
void EmissionSettingsModule::OnParticlePreCalc(f32, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticlePreCalcInfo& info) {
    if (info.pEmitter == nullptr || info.pEmitterSet == nullptr) return;
    if (!IsSet(m_pDestroyOnGroundContact)) return;
    if (std::bit_cast<u32>(m_Ground.x) == 0x7fc00000u) return;
    const nn::vfx::Emitter& emitter = *info.pEmitter;
    const nn::util::Float3 world =
        Transform(emitter.CalcParticleEmitterMatrix(particle), ReadParticleFloat3(particle, emitter.GetPositionAttribute()));
    if (m_Ground.y < world.y) return;
    particle.pLifeSlot->lifespan = 0;
    if (IsSet(m_pEmitXLinkOnGroundContact)) EmitContactXLink(*info.pEmitterSet);
}

// EmitXLinkOnGroundContact (in vfx_emission_settings_frame): the XLink of the proc named ReactionField emits
// "GroundContact_<owner's name>" (on water first "WaterContact_<name>", then the ground's effect or sound that it did
// not give), and its effect and its sound are put at the kept ground
void EmissionSettingsModule::EmitContactXLink(const nn::vfx::EmitterSet& set) {
    const auto* pUserData = static_cast<const VfxSetUserData*>(set.GetUserData());
    if (pUserData == nullptr) return;
    const VfxSetUserDataOwner* pOwner = pUserData->pOwner;
    if (pOwner == nullptr || pOwner->pInfo == nullptr || pOwner->pInfo->pResource == nullptr) return;
    const char* pName = pOwner->pInfo->pResource->pNameSource->pName;
    NameBuffer ground;
    NameBuffer water;
    std::snprintf(ground.text, sizeof ground.text, "GroundContact_%s", pName);   // util_buffer_format
    std::snprintf(water.text, sizeof water.text, "WaterContact_%s", pName);
    if (ground.text[0] == '\0') return;

    const game::ProcLink* pLink = FindNamedProc(nn::util::CalculateMurmur3Hash32("ReactionField", 0));
    if (pLink == nullptr || !pLink->IsAlive()) return;
    ProcUse use;
    engine::proc_link_use(&use, pLink);   // f_80399ca0
    if (use.pProc != nullptr) {
        XLinkHandles handles;
        // the proc's XLink user ([proc+0x270]+0x68), for each emission (mode 0: the effect, 1: the sound, 2: both)
        const auto emit = [&](NameBuffer& name, s32 mode) {
            const u8* pXLinkOwner = *reinterpret_cast<const u8* const*>(use.pProc + 0x270);
            if (pXLinkOwner == nullptr) return;
            void* pUser = *reinterpret_cast<void* const*>(pXLinkOwner + 0x68);
            if (pUser != nullptr) engine::CallCode<void>("vfx_contact_xlink", engine::addresses.pXLinkEmit, pUser, &name, &handles, mode);
        };
        if (m_IsGroundWater == 1) {
            emit(water, 2);
            if (FindXLinkSlot(handles.effectTable, handles.effectIndex, handles.effectId) == nullptr) emit(ground, 0);
            if (FindXLinkSlot(handles.soundTable, handles.soundIndex, handles.soundId) == nullptr) emit(ground, 1);
        } else {
            emit(ground, 2);
        }
        if (std::bit_cast<u32>(m_Ground.x) == 0x7fc00000u) m_Ground = {0.0f, 0.0f, 0.0f};
        if (u8* pEffect = FindXLinkSlot(handles.effectTable, handles.effectIndex, handles.effectId)) {
            std::memcpy(pEffect + 0xc8, &m_Ground, sizeof m_Ground);   // its position, its scale 1
            const nn::util::Float3 one = {1.0f, 1.0f, 1.0f};
            std::memcpy(pEffect + 0xd4, &one, sizeof one);
            *reinterpret_cast<u32*>(pEffect + 0x1ac) |= 0x24;
        }
        if (u8* pSound = FindXLinkSlot(handles.soundTable, handles.soundIndex, handles.soundId)) {
            std::memcpy(pSound + 0xe8, &m_Ground, sizeof m_Ground);
            *reinterpret_cast<u32*>(pSound + 0xb8) |= 0x400;
            *reinterpret_cast<u32*>(pSound + 0xbc) |= 0x400;
        }
    }
    if (use.isCounted == 1 && use.pProc != nullptr) {
        s32* pCount = reinterpret_cast<s32*>(use.pProc + 0x1b8);
        if (*pCount >= 1) __atomic_fetch_add(pCount, -1, __ATOMIC_RELAXED);
    }
}

// f_80875dc0: in the emitter's memory, else from the sets' heap
class EmissionSettingsResource final : public nn::vfx::ModuleResource {
public:
    nn::vfx::Module* CreateModule(nn::vfx::ModuleCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            pMemory = info.pAllocator->Allocate(sizeof(EmissionSettingsModule), alignof(EmissionSettingsModule));
        } else if (info.pContext != nullptr && info.pContext->GetHostSetHeap() != nullptr) {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(EmissionSettingsModule), 8);
        }
        if (pMemory == nullptr) return nullptr;
        std::memset(pMemory, 0, sizeof(EmissionSettingsModule));
        auto* pModule = std::construct_at(static_cast<EmissionSettingsModule*>(pMemory));
        return pModule->Init(*this, info) ? pModule : nullptr;
    }
    nn::vfx::AlignedSize GetModuleSize() override { return {sizeof(EmissionSettingsModule), alignof(EmissionSettingsModule)}; }
};

}  // namespace

nn::vfx::ModuleResource* CreateVfxEmissionSettingsResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(EmissionSettingsResource), alignof(EmissionSettingsResource));
    return pMemory != nullptr ? std::construct_at(static_cast<EmissionSettingsResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
