// Compares gsys::WorldEnv's parts (libs/src/gsys/gsys_WorldEnv.cpp) with the sections of the engine's
// scene_env_wm_apply from emu.py, in place: every word exactly but the floats of name_floats.
// Coverage 4683 / 5150 (unreached: the types' first use, vectors too long to measure, and paths an earlier test rules
// out). 202 planted bugs noticed; 4 more changed no result (code that was not needed: removed).
// Limits: the palette's getters, the override settings, the named cameras and the calls that change other objects are
// stand-ins; three padding bytes of the fog record that the engine takes from its stack are not compared; one thread.
// -fno-devirtualize: the case's objects get this program's vtables.
// Build and run: LIBS=1 hr/port/tests/run.sh world_env_apply [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_WorldEnv.h"

using namespace arena;

enum Tag : uint32_t { T_KELVIN = 1, T_EXPOSURE, T_CHARA, T_CHARA_OVERRIDE, T_DIFFUSE, T_SPECULAR, T_FILL, T_CAMERA, T_DEPTH_SHADOW, T_VIEWS, T_LOCK, T_UNLOCK, T_SETTINGS,
    T_ACQUIRE, T_RELEASE, T_MODEL, T_PARTS, T_TRANSFORM, T_FIND, T_SET };

static uint64_t g_color, g_override, g_has, g_more, g_world, g_fog;
static uint64_t index_of(int index, uint32_t kind) { return kind * 0x90 + static_cast<uint32_t>(index); }
static nn::util::Float4 float4(uint64_t a) { return {at<float>(a), at<float>(a + 4), at<float>(a + 8), at<float>(a + 12)}; }

struct Source final : gsys::EnvValueSource {
    void unkSlot10() override {}
    void unkSlot18() override {}
    void unkSlot20() override {}
    void unkSlot28() override {}
    bool GetFlag(int index, unsigned kind) const override { return at<uint32_t>(at<uint64_t>(u(this) + 8) + 4 * index_of(index, kind)) & 1; }
    float GetValue(int index, unsigned kind) const override { return at<float>(at<uint64_t>(u(this) + 16) + 4 * index_of(index, kind)); }
    nn::util::Float3 GetVector(int, unsigned) const override { return {}; }
    nn::util::Float4 GetColor(int, unsigned) const override { return {}; }
};

namespace sead {
void Projection::DoUpdateDeviceMatrix(nn::util::MatrixRowMajor4x4f*, const nn::util::MatrixRowMajor4x4f&, s32) const {}
}  // namespace sead

struct Projection final : sead::Projection {
    float GetNear() const override { return 0; }
    float GetFar() const override { return at<float>(u(this) + 0x40); }
    float GetFovy() const override { return 0; }
    float GetAspect() const override { return 0; }
    nn::util::Float2 GetOffset() const override { return {}; }
    void DoUpdateMatrix(nn::util::MatrixRowMajor4x4f*, int) const override {}
};

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId&) { return at<const void*>(u(pObject) + 8); }
}  // namespace agl::utl

namespace nn::os {
void LockMutex(MutexType* p) { if (u(p) == g_world + 8) next(T_LOCK, {u(p)}); }
void UnlockMutex(MutexType* p) { if (u(p) == g_world + 8) next(T_UNLOCK, {u(p)}); }
}  // namespace nn::os

namespace gsys {
const NamedCamera* FindNamedCamera(const CameraManager& manager, const char* pName) {
    const bool isMain = std::strcmp(pName, "Main") == 0;
    next(T_CAMERA, {isMain ? u(&manager) : 0});
    return at<const NamedCamera*>(g_more + 40);
}
const WmGlobalParam& GetStaticWmGlobalParam() { return *at<const WmGlobalParam*>(g_more + 24); }
const void* FindDefaultParam(const char* const& typeName) {
    if (std::strcmp(typeName, "game__wm__WmGlobalParam") != 0) fail("a parameter's name");
    return at<const void*>(g_more + 32);
}
SkyObject* CastToSkyObject(void* pObject) { return at<SkyObject*>(u(pObject) + 8); }
nn::util::Float4 SceneEnvValues::GetColor(s32 index, u32 kind) { return float4(g_color + 16 * index_of(index, kind)); }
bool SceneEnvValues::GetFlag(s32 index, u32 kind) {
    if (pBase == nullptr) return false;
    return (pNext != nullptr ? pNext : pBase)->GetFlag(index, kind);
}
bool EnvSettings::HasFlag(s32 index) const {
    return at<uint32_t>(g_has + 4 * index) >> (u(this) == g_world + 0x448 ? 0 : 1) & 1;
}
f32 EnvValues448::Get(s32 index, u32) const { return at<float>(g_override + 16 * index); }
nn::util::Float4 EnvValues448::GetColor(s32 index) const { return float4(g_override + 16 * index); }
nn::util::Float3 EnvValues448::GetVector(s32 index) const {
    const nn::util::Float4 v = float4(g_override + 16 * index);
    return {v.x, v.y, v.z};
}
nn::util::Float4 CalcColorTemperature(f32 kelvin, f32 tint) {
    const uint64_t* e = next(T_KELVIN, {fb(kelvin), fb(tint)});
    return {bf(e[2]), bf(e[3]), bf(e[4]), bf(e[5])};
}
void SetSceneExposure(RmScene& scene, f32 ev, f32 scale, f32 baseScale, bool isForced) {
    next(T_EXPOSURE, {u(&scene), fb(ev), fb(scale), fb(baseScale), isForced});
}
void CharaLightUpdater::Apply(const EnvPlayer&) { next(T_CHARA, {u(this)}); }
void CharaLightUpdater::ApplyOverride(const EnvPlayer&) { next(T_CHARA_OVERRIDE, {u(this)}); }
void FillVolumeFogSet(EnvFogRecord* pSet, EnvWorldParams& world, u32 kind) {
    const uint64_t* e = next(T_FILL, {u(&world), kind, at<uint32_t>(u(pSet))});
    for (int i = 0; i < 27; i++) at<uint32_t>(u(pSet) + 8 + 4 * i) = static_cast<uint32_t>(e[3 + i]);
}
s32 GetEnvInt(const EnvValues448& values, s32 index) {
    if (u(&values) != g_world + 0x448) fail("values");
    return at<s32>(g_override + 16 * index);
}
void SetDepthShadowWords(RmScene& scene, f32 off, f32 scale) { next(T_DEPTH_SHADOW, {u(&scene), fb(off), fb(scale)}, 6); }
s32 RmModelScene::GetViewCount() const { return static_cast<s32>(next(T_VIEWS, {u(this)})[1]); }
nn::util::Float3 SceneEnvValues::GetVector(s32 index, u32 kind) {
    const nn::util::Float4 v = float4(g_color + 16 * index_of(index, kind));
    return {v.x, v.y, v.z};
}
nn::util::Float2 GetEnvVector2(const EnvValues448& values, s32 index) {
    if (u(&values) != g_world + 0x448) fail("values");
    return {at<float>(g_override + 16 * index), at<float>(g_override + 16 * index + 4)};
}
void CloudShadowSet::SetSettings(const CloudShadowSettings& settings, u32 slot, s32 viewIndex) {
    const uint64_t* e = next(T_SETTINGS, {u(this), slot, static_cast<uint32_t>(viewIndex)});
    for (int i = 0; i < 14; i++) if (at<uint32_t>(u(&settings) + 4 * i) != e[3 + i]) fail("settings");
}
WorldActorRef AcquireWorldActor(void* pLink) { return {reinterpret_cast<void*>(next(T_ACQUIRE, {u(pLink)})[1]), 1}; }
void ReleaseWorldActor(WorldActorRef& actor) { next(T_RELEASE, {u(actor.pActor)}); }
void* GetActorModel(void* pActor) { return reinterpret_cast<void*>(next(T_MODEL, {u(pActor)})[1]); }
static uint64_t pool(const ModelPartHandle& h) { return static_cast<uint8_t>(h.pool); }
static uint64_t index(const ModelPartHandle& h) { return static_cast<uint16_t>(h.index); }
void FindModelParts(void* pModel, const void* pKey, ModelPartHandle p[2], s32 kind) {
    next(T_PARTS, {u(pModel), u(pKey), static_cast<uint32_t>(kind), pool(p[0]), index(p[0]), p[0].generation, pool(p[1]), index(p[1]), p[1].generation});
    p[0] = {1, 2, 3}, p[1] = {4, 5, 6};
}
void SetModelPartTransform(const ModelPartHandle p[2], const void* pTransform) {
    next(T_TRANSFORM, {u(pTransform), pool(p[0]), index(p[0]), p[0].generation, pool(p[1]), index(p[1]), p[1].generation});
}
s32 RmParamSet::FindParam(s32 context, const char* pName) const {
    return static_cast<s32>(next(T_FIND, {u(this), static_cast<uint32_t>(context), std::strcmp(pName, "p_dynamic_cloud_ratio") == 0})[3]);
}
void RmParamSet::SetParam(s32 context, s32 index, f32 value) {
    next(T_SET, {u(this), static_cast<uint32_t>(context), static_cast<uint32_t>(index), fb(value)}, 8);
}
void RmMutex::Lock() { next(T_LOCK, {u(this)}); }
void RmMutex::Unlock() { next(T_UNLOCK, {u(this)}); }
void SetDiffuseAmbientIntensity(RmScene& scene, f32 intensity) { next(T_DIFFUSE, {u(&scene), fb(intensity)}, 2); }
void SetSpecularAmbientIntensity(RmScene& scene, f32 intensity) { next(T_SPECULAR, {u(&scene), fb(intensity)}, 2); }
}  // namespace gsys

/// The floats the parts compute (begin, end), by the scene's member that points to their object; every other word is exact
struct Field { uint32_t member, begin, end; };
constexpr Field kFields[] = {
    {0x9a8, 0x128, 0x138}, {0x9a8, 0x178, 0x17c}, {0x9e8, 0x178, 0x17c}, {0x9f0, 0x118, 0x11c}, {0x9f0, 0x138, 0x13c},
    {0x9f0, 0x178, 0x188}, {0xba8, 0xac8, 0xad4}, {0xba8, 0xb7c, 0xb80}, {0xba8, 0xc34, 0xc3c}, {0xc50, 0xd00, 0xd04},
    {0xc50, 0x1270, 0x1274}, {0xc50, 0x1288, 0x129c}, {0xc68, 0xc0, 0xc8}, {0xc98, 0x678, 0x67c}, {0xc98, 0x698, 0x69c},
    {0xc98, 0x6b8, 0x6bc}, {0xc98, 0x6c0, 0x6cc}, {0xc98, 0x880, 0x884}, {0xc98, 0x8a0, 0x8a4}, {0xc98, 0x8c0, 0x8c4},
    {0xc98, 0x8e0, 0x8e4}, {0xc98, 0x900, 0x904}, {0xc98, 0x920, 0x924}, {0xc98, 0x940, 0x944}, {0xc98, 0x960, 0x964},
    {0xc98, 0x980, 0x984}, {0xc98, 0x9c0, 0x9d0}, {0xca8, 0x208, 0x20c}, {0xca8, 0x248, 0x24c}};
constexpr uint32_t kSceneFields[][2] = {{0xd58, 0xd78}, {0xdbc, 0xdc0}, {0xdc4, 0xdc8}, {0xdcc, 0xdd4}, {0xddc, 0xdec}, {0xe74, 0xe80}, {0xeb0, 0xeb4}};
constexpr uint32_t kWorldFields[][2] = {{0xc9c, 0xca4}, {0xcac, 0xcb0}, {0xcb8, 0xcbc}, {0xcc0, 0xcc8}};
static void name_floats(const gsys::WorldEnvGlobals& globals) {
    const auto range = [](uint64_t a, uint32_t begin, uint32_t end) {
        if (in(a + begin) && in(a + end - 1)) floats(reinterpret_cast<const void*>(a + begin), (end - begin) / 4);
    };
    for (const auto& f : kWorldFields) range(g_world, f[0], f[1]);
    if (const uint64_t scene = u(globals.pPlayer->pScene)) {
        for (const auto& f : kSceneFields) range(scene, f[0], f[1]);
        for (const Field& f : kFields)
            if (const uint64_t object = at<uint64_t>(scene + f.member); in(object)) range(object, f.begin, f.end);
    }
    if (const uint64_t sky = at<uint64_t>(g_more + 64); in(sky)) {   // (the sky object: its color, its transform's position)
        range(sky, 0x6ec, 0x6f8);
        if (const uint64_t transform = at<uint64_t>(sky + 0x118); in(transform)) range(transform, 0x118, 0x124);
    }
    if (const gsys::RmModelScene* pMain = *globals.pRoot->ppMainScene; pMain != nullptr && pMain->pPost1a48 != nullptr) {
        for (const uint32_t f : {0x48u, 0x88u, 0x560u, 0x5a0u}) range(u(pMain->pPost1a48), f, f + 4);
    }
}

// a word whose last byte the engine does not set
static void exact3(const void* p) {
    uint32_t want;
    std::memcpy(&want, &g_want[u(p) - kData], 4);
    if ((want ^ at<uint32_t>(u(p))) & 0xffffff) fail("bytes");
}

int main(int argc, char** argv) {
    return run(argc, argv, [](const Case& k) {
        auto& world = at<gsys::WorldEnv>(k.a[0]);
        g_fog = 0, g_world = k.a[0], g_color = k.a[5], g_override = g_color + 16 * 0x90 * 4, g_has = g_override + 16 * 0x90;
        g_more = k.a[7];
        gsys::WmParamSet::s_pInstance = at<const gsys::WmParamSet*>(g_more + 16);
        auto& override = at<gsys::WorldEnvOverride>(k.a[6]);
        const gsys::WorldEnvGlobals globals{&at<gsys::EnvPlayer>(at<uint64_t>(g_more + 72)), &at<gsys::RmRoot>(k.a[2]),
                                            &at<gsys::WorldManager>(k.a[3]), &at<float>(k.a[4]),
                                            at<gsys::WorldGsys*>(g_more), at<const gsys::CameraManager*>(g_more + 8), 5};
        static const Source source;
        for (const auto* p : {world.values.pBase, world.values.pNext, world.values.pPrevious}) {
            if (p != nullptr) put_vtable(u(p), &source);
        }
        gsys::RmScene* const pScene = globals.pPlayer->pScene;
        static const Projection projection;
        const auto* pCamera = at<const gsys::NamedCamera*>(g_more + 40);
        if (pCamera != nullptr) put_vtable(u(pCamera->pProjection), &projection);
        switch (k.kind) {
        case 0:
            world.ApplyExposure(globals);
            world.ApplyLights(globals);
            break;
        case 1:
            world.ApplySkyFog(globals);
            break;
        case 2:
            world.ApplyVolumeFog(globals);
            g_fog = u(pScene->pVolumeFog);
            exact3(&pScene->pVolumeFog->sceneRecord.usesNoise);
            for (auto& set : pScene->pVolumeFog->sceneRecord.sets) exact3(&set.unk04);
            break;
        case 3:
            world.ApplySky(globals, override);
            break;
        case 4:
            world.ApplyPost(globals);
            world.ApplySkyObject(globals);
            break;
        case 5:
            world.ApplyShadows(globals, override);
            world.ApplyViews(globals, override);
            break;
        case 6:
            world.ApplyStars(globals);
            world.ApplyCloudShadows(globals);
            break;
        case 7:
            world.ApplyWeather(globals);
            break;
        case 8:
            world.Apply(globals, at<gsys::WorldEnvOverride>(k.a[6]));
            if (pScene) g_fog = u(pScene->pVolumeFog);
            break;
        }
        name_floats(globals);
    }, [](const Case& k, uint32_t off) {
        // (three bytes the engine copies from its stack, checked without them by exact3)
        const uint64_t record = g_fog + offsetof(gsys::EnvVolumeFog, sceneRecord), a = kData + off;
        return (k.kind == 2 || k.kind == 8) && (a == record + 0x70 || a == record + 0xb8 + 4 || a == record + 0x12c + 4);
    });
}
