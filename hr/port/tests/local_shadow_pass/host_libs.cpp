// The libs/ test of the local shadow pass's light loop: gsys::LocalShadowManager::DrawLight with
// MakeLocalShadowBlendState, SelectLocalShadowResolveProgram and FillLocalShadowBlock
// (libs/src/gsys/gsys_LocalShadowPass.cpp), run through DrawShadows (gsys_LocalShadow.cpp) and DrawPassByKey
// (gsys_PassKeyDraw.cpp), against emu.py's engine runs of pass_local_shadow with lights that draw: the step log
// (exactly; the key's manager and queue words by what they point at), the lights' and views' bytes after the pass
// (exactly), and the resolve blocks (each word within libs_compare's tolerance). Set apart: the inverse words of a
// block whose box in the camera's view is ill-conditioned (|det| under 1e-3 of its rows' lengths' product; the
// engine's cofactor expansion and libs' adjugate differ there, and a zero determinant leaves the engine's partial
// rows). The inverse's translation words compare within 1e-4 of the magnitude of their terms (they cancel).
// Build and run: LIBS=1 hr/port/tests/run.sh local_shadow_pass [seed]
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_LocalShadow.h"
#include "port/tests/libs_compare.h"
#include "port/tests/rounding.h"

namespace {

using Entry = std::vector<uint64_t>;
std::vector<Entry> g_log;
void record(Entry e) { g_log.push_back(std::move(e)); }

constexpr uint32_t kMaxViews = 3, kMaxLights = 4, kMaxRecords = 4, kMaxJobs = 8, kMaxBlocks = 8, kMaxVariations = 64;
constexpr size_t kLightBytes = 0x870, kViewBytes = 0x5f0, kManagerBytes = 0xc70;
constexpr size_t kProjectionVtable = 0x198;   // the light projection's virtual table pointer (the host's)
constexpr uint64_t kEngineManager = 0x1000000, kEngineQueues = 0x1800000, kEngineQueueStride = 0x100;

gsys::LocalShadowManager g_manager;
agl::JobHolder g_holder;
gsys::RmViewRecord g_views[kMaxViews];
gsys::RmViewRecord g_passView;
gsys::LightPassListEntry g_passList[kMaxViews];
gsys::RenderQueue g_queues[kMaxViews];
gsys::PassKeyRecord g_records[kMaxViews][kMaxRecords];
gsys::PassKeyJob g_jobs[kMaxViews][kMaxJobs];
gsys::PassKeyJob* g_jobList[kMaxViews][kMaxJobs];
gsys::LocalShadowLightSlot g_slots[kMaxLights];
gsys::LocalShadowLightSlot* g_activeLights[kMaxLights];
gsys::LocalShadowLight g_lights[kMaxLights];
uint8_t g_marks[kMaxLights][0x10];
uint64_t g_handles[kMaxLights];
gsys::LocalShadowResolveProgram g_program0, g_variations[kMaxVariations];
gsys::LocalShadowProgramOption g_options[8];
gsys::LocalShadowResolveProgramSet g_programSet;
gsys::LocalShadowResolveProgramHolder g_programHolder;
gsys::LocalShadowMainCamera g_camera;
gsys::LocalShadowBlock g_blocks[kMaxBlocks];
uint32_t g_blockCount;
const gsys::LocalShadowLight* g_textureLight;
const gsys::LocalShadowLight* g_blockLight[kMaxBlocks];

/// The box in the camera's view R = view x box is ill-conditioned: |det| under 1e-3 of its rows' lengths' product
bool ill_conditioned(const gsys::LocalShadowLight& light) {
    double r[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            r[i][j] = 0;
            for (int k = 0; k < 3; k++) r[i][j] += double(g_camera.view.m[i][k]) * light.boxMatrix.m[k][j];
        }
    const double det = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) +
                       r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
    double norms = 1;
    for (auto& row : r) norms *= std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
    return !(std::fabs(det) > 1e-3 * norms);
}
gsys::LocalShadowTargetWords g_target;
gsys::LocalShadowTargets* g_pTargets;
s32 g_rotation;
uint32_t g_gflags;
bool g_pending;
uint8_t g_observer[kMaxViews];
bool g_observerOn;

/// A light's casters' records as emu.py installed them when the light's key was built
struct Plan {
    uint8_t key[0x70];
    uint32_t recordCount, present, capacity, out, decoyCrc;
    uint8_t flip;
    std::vector<uint8_t> records;   // 0 match, 1 checksum only, 2 decoy
    struct Job { int32_t order; uint8_t flags; uint64_t handle; };
    std::vector<Job> jobs;
};
std::vector<Plan> g_plans;
std::vector<gsys::ResolveTargetSize> g_maskSizes;   // the engine's, in order (its 'b' steps)
uint32_t g_planIndex;

void check_targets(gsys::LocalShadowTargets* p) {
    if (g_pTargets == nullptr) g_pTargets = p;
    if (p != g_pTargets) std::abort();
}
uint64_t holder_ok(const void* p) { return p == &g_holder; }
void check_cmd(const nn::gfx::CommandBuffer& cb) { if (&cb != &g_holder.commandBuffer) std::abort(); }
uint64_t native_cmd() { return reinterpret_cast<uint64_t>(g_holder.commandBuffer.GetNativeCommandBuffer()); }
uint64_t light_index(const gsys::LocalShadowLight* p) { return uint64_t(p - g_lights); }
uint64_t program_id(const gsys::LocalShadowResolveProgram* p) {
    if (p == &g_program0) return 0;
    if (p >= g_variations && p < g_variations + kMaxVariations) return uint64_t(p - g_variations) + 1;
    return 0xffffffff;
}

/// The engine's words of the casters key's draw delegate (its class, the bias function) and name, and the libs key's
uint64_t g_engineDelegate, g_engineBias, g_engineName;
uint64_t g_libsDelegate, g_libsBias;
void find_libs_delegate() {
    gsys::RenderPassKey k;
    k.perShapeDraw.bind(&g_manager, &gsys::LocalShadowManager::DrawBiasPerShape);
    uint64_t w[4];
    std::memcpy(w, static_cast<const void*>(&k.perShapeDraw), sizeof w);
    g_libsDelegate = w[0], g_libsBias = w[2];
}

/// The key's words as compared: the manager and the queue by what they are; the libs key's delegate and name as the
/// engine's (libs: true)
void normalise_key(uint64_t* words, uint64_t manager, uint64_t queues, uint64_t stride, bool libs = false) {
    if (libs) {
        if (words[0x50 / 8] == g_libsDelegate && words[0x60 / 8] == g_libsBias)
            words[0x50 / 8] = g_engineDelegate, words[0x60 / 8] = g_engineBias;
        if (std::strcmp(reinterpret_cast<const char*>(words[0x70 / 8]), "LocalDepthShadow::drawDepth") == 0)
            words[0x70 / 8] = g_engineName;
    }
    if (words[0x58 / 8] == manager) words[0x58 / 8] = 0x4d;
    if (words[0xc0 / 8] >= queues && words[0xc0 / 8] < queues + stride * kMaxViews &&
        (words[0xc0 / 8] - queues) % stride == 0)
        words[0xc0 / 8] = (words[0xc0 / 8] - queues) / stride;
}

void install_records(const Plan& plan) {
    uint8_t key[0x70];
    std::memcpy(key, plan.key, sizeof key);
    uint64_t managerWord;
    std::memcpy(&managerWord, key + 0x58, 8);
    if (managerWord == kEngineManager) managerWord = reinterpret_cast<uint64_t>(&g_manager);
    std::memcpy(key + 0x58, &managerWord, 8);
    uint64_t delegateWords[3];
    std::memcpy(delegateWords, key + 0x50, sizeof delegateWords);
    if (delegateWords[0] == g_engineDelegate && delegateWords[2] == g_engineBias)
        delegateWords[0] = g_libsDelegate, delegateWords[2] = g_libsBias;
    std::memcpy(key + 0x50, delegateWords, sizeof delegateWords);
    gsys::PassCallKey call;
    std::memcpy(static_cast<void*>(&call), key, sizeof key);
    const u32 crc = gsys::CalcPassKeyChecksum(call);
    for (uint32_t q = 0; q < kMaxViews; q++) {
        gsys::RenderQueue& queue = g_queues[q];
        queue.recordCount = s32(plan.recordCount);
        queue.presentMask = plan.present;
        queue.keyRecordCapacity = plan.capacity;
        queue.pKeyRecords = g_records[q];
        queue.keyRecordCount = s32(plan.records.size());
        for (size_t r = 0; r < plan.records.size(); r++) {
            gsys::PassKeyRecord& rec = g_records[q][r];
            rec = {};
            std::memcpy(rec.key, key, sizeof key);
            if (plan.records[r] != 0) rec.key[plan.flip] ^= 0x40;
            rec.checksum = plan.records[r] == 2 ? plan.decoyCrc : crc;
            if (plan.records[r] == 0) {
                rec.jobCount = s32(plan.jobs.size());
                rec.ppJobs = g_jobList[q];
                rec.outValue = plan.out;
                for (size_t j = 0; j < plan.jobs.size(); j++) {
                    g_jobs[q][j] = {};
                    g_jobs[q][j].order = plan.jobs[j].order;
                    g_jobs[q][j].flags = plan.jobs[j].flags;
                    g_jobs[q][j].commandList = plan.jobs[j].handle;
                    g_jobList[q][j] = &g_jobs[q][j];
                }
            }
        }
    }
}

template <class T> T rd(FILE* f) { T v{}; if (std::fread(&v, sizeof v, 1, f) != 1) { std::puts("short read"); std::exit(2); } return v; }
void rdn(FILE* f, void* p, size_t n) { if (std::fread(p, 1, n, f) != n) { std::puts("short read"); std::exit(2); } }

}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { record({'M', uint64_t(reinterpret_cast<uint8_t*>(p) - reinterpret_cast<uint8_t*>(&g_manager))}); }
void UnlockMutex(MutexType* p) { record({'U', uint64_t(reinterpret_cast<uint8_t*>(p) - reinterpret_cast<uint8_t*>(&g_manager))}); }
}  // namespace nn::os

namespace nn::gfx {
void CommandBuffer::Barrier(u32 bits) {
    if (this != &g_holder.commandBuffer) std::abort();
    record({'Z', native_cmd(), bits});
}
void CommandBuffer::CallCommands(s32 count, const u64* pHandles) {
    if (this != &g_holder.commandBuffer) std::abort();
    Entry e = {'K', native_cmd(), uint64_t(count)};
    for (s32 i = 0; i < count; i++) e.push_back(pHandles[i]);
    record(e);
}
}  // namespace nn::gfx

void* operator new(std::size_t, sead::Heap*, s32) { std::abort(); }

namespace gsys {
void LocalShadowManager::DrawBiasPerShape(const PassShapeDraw&) { std::abort(); }
// the entry's
void WritePassSystemTextureTable(RmViewRecord* pView, u32 mode) { record({'T', uint64_t(pView - g_views), mode}); }
LocalShadowTargetWords SetupLocalShadowTargets(LocalShadowTargets* p, const LocalShadowEntryInputs&) {
    check_targets(p);
    record({'S'});
    return g_target;
}
void SetupLocalShadowFrameBuffer(LocalShadowTargets* p, const LocalShadowEntryInputs&, const LocalShadowFrameRect& rect) {
    check_targets(p);
    record({'F', std::bit_cast<uint32_t>(rect.virtualWidth), std::bit_cast<uint32_t>(rect.virtualHeight)});
}
void PushLocalShadowFrameBuffer(LocalShadowTargets* p, agl::JobHolder* h) { check_targets(p), record({'P'}), (void)h; }
void SetLocalShadowRenderTargets(LocalShadowTargets* p, agl::JobHolder* h) { check_targets(p), record({'G'}), (void)h; }
bool IsLocalShadowVfxPending() { return g_pending; }
void DrawLocalShadowVfx(LocalShadowTargets* p, agl::JobHolder*, const LocalShadowEntryInputs&, const LocalShadowFrameRect&) {
    check_targets(p), record({'X'});
}
void PopLocalShadowFrameBuffer(LocalShadowTargets* p, agl::JobHolder* h) { check_targets(p), record({'O', holder_ok(h)}); }
void DrawLocalShadowPostPass(LocalShadowManager&, agl::JobHolder*, LocalShadowTargets* p, const LocalShadowEntryInputs&) {
    check_targets(p), record({'Q'});
}
void ReleaseLocalShadowTargets(LocalShadowTargets* p) { check_targets(p); }
void ShadowCommandBufferSetScissor(nn::gfx::CommandBuffer& cmd, s32 x, s32 y, u32 w, u32 h) { check_cmd(cmd), record({'C', uint32_t(x), uint32_t(y), w, h}); }
void ShadowCommandBufferSetViewport(nn::gfx::CommandBuffer& cmd, s32 x, s32 y, u32 w, u32 h) { check_cmd(cmd), record({'V', uint32_t(x), uint32_t(y), w, h}); }
void ShadowCommandBufferSetDepthRange(nn::gfx::CommandBuffer& cmd, f32 n, f32 f) {
    check_cmd(cmd), record({'R', std::bit_cast<uint32_t>(n), std::bit_cast<uint32_t>(f)});
}
u32 GetGraphicsSystemFlags() { return g_gflags; }
s32 GetDeviceRotation() { return g_rotation; }
void CalcCameraFrustumBounds(sead::BoundBox3f*, const LocalShadowCameraRecord&, f32, f32, f32, f32) { std::abort(); }

// the light's
void BeginLocalShadowMap(LocalShadowLight* pLight, agl::JobHolder* pHolder, s32 mode) {
    record({'D', light_index(pLight), 0x100, holder_ok(pHolder), uint64_t(uint32_t(mode))});
    if (g_planIndex >= g_plans.size()) std::abort();
    install_records(g_plans[g_planIndex++]);
}
void PopLocalShadowMapTarget(LocalShadowDepthTarget* pTarget, agl::JobHolder*) {
    record({'p', uint64_t((reinterpret_cast<uint8_t*>(pTarget) - reinterpret_cast<uint8_t*>(g_lights)) / sizeof(LocalShadowLight))});
}
void PublishLocalShadowMapHandle(LocalShadowLight* pLight) { record({'h', light_index(pLight)}); }
ResolveTargetSize BeginLocalShadowResolve(LocalShadowTargets* p, agl::JobHolder*) {
    check_targets(p);
    if (g_maskSizes.empty()) std::abort();
    const ResolveTargetSize size = g_maskSizes.front();
    g_maskSizes.erase(g_maskSizes.begin());
    record({'b', size.width, size.height, size.kind});
    return size;
}
void SetLocalShadowBlendState(const ResolveBlendState& state, agl::JobHolder* pHolder, f32 aoScale) {
    uint8_t bytes[0x74];
    std::memcpy(bytes, &state, sizeof bytes);
    bytes[0x6f] = 0;
    Entry e = {'s', holder_ok(pHolder), std::bit_cast<uint32_t>(aoScale)};
    for (int i = 0; i < 29; i++) { uint32_t w; std::memcpy(&w, bytes + 4 * i, 4); e.push_back(w); }
    record(e);
}
void BindLocalShadowResolveProgram(const LocalShadowResolveProgram* p, agl::JobHolder*) { record({'g', program_id(p)}); }
void BindLocalShadowResolveTextures(const LocalShadowResolveProgram* p, LocalShadowLight* pLight, agl::JobHolder*) {
    record({'t', program_id(p), light_index(pLight)});
    g_textureLight = pLight;
}
LocalShadowBlock* AllocLocalShadowBlock() {
    if (g_blockCount >= kMaxBlocks) return nullptr;
    g_blockLight[g_blockCount] = g_textureLight;
    return &g_blocks[g_blockCount++];
}
void DrawLocalShadowResolve(const LocalShadowResolveProgram* p, LocalShadowBlock*, agl::JobHolder*) { record({'r', program_id(p)}); }
void EndLocalShadowResolve(LocalShadowTargets* p, agl::JobHolder*) { check_targets(p), record({'e'}); }

// the casters' draw
bool PassDrawObserver::IsEnabled() {
    const size_t view = (reinterpret_cast<uint8_t*>(this) - reinterpret_cast<uint8_t*>(g_views)) / sizeof(RmViewRecord);
    return g_observer[view] && g_observerOn;
}
void PassDrawObserver::Notify(const PassDrawEvent& e) {
    record({'N', holder_ok(e.pHolder), uint64_t(uint32_t(e.kind)), uint64_t(uint32_t(e.passKind)), e.reserved10, e.reserved18,
            uint64_t(static_cast<const RmViewRecord*>(e.pOwner) - g_views), uint64_t(static_cast<const RmViewRecord*>(e.pOwner2) - g_views)});
}
void DrawPassInline(RenderQueue*, agl::JobHolder* pHolder, const PassCallKey* pKey, RmViewRecord* pPass, const u64* pRange,
                    s32 arg5, u32* pOut, PassInlineArg* inlineArg) {
    Entry e = {'I', holder_ok(pHolder), uint64_t(pPass - g_views), *pRange, uint64_t(uint32_t(arg5)),
               reinterpret_cast<uint64_t>(pOut), reinterpret_cast<uint64_t>(inlineArg)};
    uint64_t words[28];
    std::memcpy(words, static_cast<const void*>(pKey), sizeof words);
    normalise_key(words, reinterpret_cast<uint64_t>(&g_manager), reinterpret_cast<uint64_t>(g_queues), sizeof(RenderQueue),
                  true);
    e.insert(e.end(), words, words + 28);
    record(e);
}
}  // namespace gsys

/// The block's computed floats: the tangents and the matrices (+0x38..+0x47, +0x50..+0x10f) and the light's direction in
/// view space (+0x160..+0x16b); the rest is copied
bool is_float(size_t w) {
    const size_t o = 4 * w;
    return (o >= 0x38 && o < 0x48) || (o >= 0x50 && o < 0x110) || (o >= 0x160 && o < 0x16c);
}

int main(int, char** argv) {
    find_libs_delegate();
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    uint32_t bad = 0, badLog = 0, badObjects = 0, badBlocks = 0, inexact = 0, apart = 0, derived = 0, blocks = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t views = rd<uint32_t>(f), lights = rd<uint32_t>(f);
        g_holder = {};
        g_holder.commandBuffer.SetNativeCommandBuffer(reinterpret_cast<void*>(rd<uint64_t>(f)));
        gsys::LocalShadowEntryInputs in;
        in.rendererPresent = true;
        in.rendererState = 1;
        in.callFlags = rd<uint32_t>(f);
        g_target = {};
        g_target.width = rd<uint16_t>(f);
        g_target.height = rd<uint16_t>(f);
        g_target.kind = rd<uint16_t>(f);
        g_rotation = rd<int32_t>(f);
        g_gflags = rd<uint32_t>(f);
        g_pending = rd<uint8_t>(f) != 0;
        g_observerOn = rd<uint64_t>(f) != 0;
        in.passKey.viewportVtable = rd<uint64_t>(f) + 0x10;
        g_engineDelegate = rd<uint64_t>(f);
        g_engineBias = rd<uint64_t>(f);
        g_engineName = rd<uint64_t>(f);
        g_passView = {};
        g_passView.pTextures[25] = reinterpret_cast<const void*>(rd<uint64_t>(f));
        float cam[44];
        rdn(f, cam, sizeof cam);
        std::memcpy(&g_camera.invView, cam, 48);
        std::memcpy(&g_camera.view, cam + 12, 48);
        std::memcpy(&g_camera.projection, cam + 24, 64);
        g_camera.nearZ = cam[40], g_camera.farZ = cam[41], g_camera.fovy = cam[42], g_camera.aspect = cam[43];
        in.pCamera = &g_camera;
        const uint32_t nvar = rd<uint32_t>(f), nopt = rd<uint32_t>(f);
        if (views > kMaxViews || lights > kMaxLights || nvar > kMaxVariations || nopt > 8) return 2;
        for (uint32_t i = 0; i < (nopt > 0 ? nopt : 1); i++) { g_options[i] = {}; g_options[i].stride = rd<uint16_t>(f); }
        g_programSet = {};
        g_programSet.pProgram0 = &g_program0;
        g_programSet.variationCount = nvar;
        g_programSet.pVariations = g_variations;
        g_programSet.optionCount = nopt;
        g_programSet.pOptions = g_options;
        g_programHolder.pSet = &g_programSet;

        std::vector<uint8_t> mb(kManagerBytes);
        rdn(f, mb.data(), mb.size());
        std::memcpy(static_cast<void*>(&g_manager), mb.data(), kManagerBytes);
        g_manager.pResolvePrograms = &g_programHolder;
        std::vector<std::vector<uint8_t>> lightsBefore(lights, std::vector<uint8_t>(kLightBytes));
        for (uint32_t i = 0; i < lights; i++) {
            rdn(f, lightsBefore[i].data(), kLightBytes);
            uint8_t* p = reinterpret_cast<uint8_t*>(&g_lights[i]);
            std::memcpy(p, lightsBefore[i].data(), kProjectionVtable);
            std::memcpy(p + kProjectionVtable + 8, lightsBefore[i].data() + kProjectionVtable + 8, kLightBytes - kProjectionVtable - 8);
            g_lights[i].pDrawMarks = g_marks[i];
            g_lights[i].pTextureHandle = g_lights[i].pTextureHandle != nullptr ? &g_handles[i] : nullptr;
        }
        for (uint32_t i = 0; i < views; i++) {
            rdn(f, static_cast<void*>(&g_views[i]), kViewBytes);
            g_passList[i].pView = &g_views[i];
            g_passList[i].pQueue = &g_queues[i];
            g_queues[i] = {};
        }
        rdn(f, g_marks, 0x10 * lights);
        rdn(f, g_observer, views);
        for (uint32_t i = 0; i < lights; i++) {
            g_slots[i] = {};
            g_slots[i].lightIndex = rd<int32_t>(f);
            g_slots[i].pLight = &g_lights[i];
            g_activeLights[i] = &g_slots[i];
        }
        g_manager.passListCount = views;
        g_manager.pPassList = g_passList;
        g_manager.activeLightCount = s32(lights);
        g_manager.ppActiveLights = g_activeLights;
        in.pView = &g_passView;

        g_plans.assign(rd<uint32_t>(f), Plan{});
        for (Plan& p : g_plans) {
            rdn(f, p.key, sizeof p.key);
            p.recordCount = rd<uint32_t>(f), p.present = rd<uint32_t>(f), p.capacity = rd<uint32_t>(f);
            p.flip = rd<uint8_t>(f);
            p.out = rd<uint32_t>(f), p.decoyCrc = rd<uint32_t>(f);
            p.records.resize(rd<uint32_t>(f));
            if (p.records.size() > kMaxRecords) return 2;
            rdn(f, p.records.data(), p.records.size());
            p.jobs.resize(rd<uint32_t>(f));
            if (p.jobs.size() > kMaxJobs) return 2;
            for (Plan::Job& j : p.jobs) j.order = rd<int32_t>(f), j.flags = rd<uint8_t>(f), j.handle = rd<uint64_t>(f);
        }
        std::vector<std::vector<uint8_t>> lightsAfter(lights, std::vector<uint8_t>(kLightBytes));
        for (auto& l : lightsAfter) rdn(f, l.data(), kLightBytes);
        std::vector<std::vector<uint8_t>> viewsAfter(views, std::vector<uint8_t>(kViewBytes));
        for (auto& v : viewsAfter) rdn(f, v.data(), kViewBytes);
        uint8_t marksAfter[kMaxLights][0x10];
        rdn(f, marksAfter, 0x10 * lights);
        const uint32_t nb = rd<uint32_t>(f);
        if (nb > kMaxBlocks) return 2;
        std::vector<std::vector<uint32_t>> wantBlocks(nb, std::vector<uint32_t>(0x60));
        for (auto& b : wantBlocks) rdn(f, b.data(), 0x180);
        std::vector<Entry> want(rd<uint32_t>(f));
        for (Entry& e : want) {
            e.resize(rd<uint32_t>(f));
            for (uint64_t& v : e) v = rd<uint64_t>(f);
            if (e[0] == 'I') normalise_key(e.data() + 7, kEngineManager, kEngineQueues, kEngineQueueStride);
        }
        g_maskSizes.clear();
        for (const Entry& e : want)
            if (e[0] == 'b' && e.size() == 4) g_maskSizes.push_back({uint16_t(e[1]), uint16_t(e[2]), uint16_t(e[3])});

        g_log.clear();
        g_pTargets = nullptr;
        g_planIndex = 0;
        g_blockCount = 0;
        for (auto& b : g_blocks) b = {};
        g_manager.DrawShadows(&g_holder, in);

        bool ok = true;
        if (g_log != want) {
            ok = false;
            if (badLog++ < 3) {
                std::printf("case %u: the log differs\n  engine:", c);
                for (const Entry& e : want) { std::printf(" %c", char(e[0])); for (size_t k = 1; k < e.size() && k < 8; k++) std::printf(",%llx", (unsigned long long)e[k]); }
                std::printf("\n  libs:  ");
                for (const Entry& e : g_log) { std::printf(" %c", char(e[0])); for (size_t k = 1; k < e.size() && k < 8; k++) std::printf(",%llx", (unsigned long long)e[k]); }
                std::printf("\n");
            }
        }
        for (uint32_t i = 0; i < lights; i++) {
            const uint8_t* got = reinterpret_cast<const uint8_t*>(&g_lights[i]);
            for (size_t off = 0; off < kLightBytes; off++) {
                if (off >= kProjectionVtable && off < kProjectionVtable + 8) continue;
                if ((off >= 0x5e0 && off < 0x5e8) || (off >= 0x6d0 && off < 0x6d8)) continue;   // the host's pointers
                if (off >= 0x5d4 && off < 0x5d8) continue;   // handleBusy: the texture handle's publish (engine)
                if (got[off] != lightsAfter[i][off]) {
                    if (ok && badObjects < 4) std::printf("case %u: light %u +0x%zx engine %02x libs %02x\n", c, i, off, lightsAfter[i][off], got[off]);
                    ok = false, badObjects++;
                    break;
                }
            }
            if (std::memcmp(g_marks[i], marksAfter[i], 0x10) != 0) {
                if (ok && badObjects < 4) std::printf("case %u: light %u marks\n", c, i);
                ok = false, badObjects++;
            }
        }
        for (uint32_t i = 0; i < views; i++) {
            if (std::memcmp(&g_views[i], viewsAfter[i].data(), kViewBytes) != 0) {
                size_t off = 0;
                while (reinterpret_cast<const uint8_t*>(&g_views[i])[off] == viewsAfter[i][off]) off++;
                if (ok && badObjects < 4) std::printf("case %u: view %u +0x%zx\n", c, i, off);
                ok = false, badObjects++;
            }
        }
        if (nb != g_blockCount) {
            if (ok) std::printf("case %u: %u blocks, libs %u\n", c, nb, g_blockCount);
            ok = false;
        } else {
            for (uint32_t b = 0; b < nb; b++) {
                blocks++;
                std::vector<uint32_t> got(0x60);
                std::memcpy(got.data(), &g_blocks[b], 0x180);
                if (ill_conditioned(*g_blockLight[b])) {   // set apart: R's inverse (its words not compared)
                    apart++;
                    for (int k = 0x90 / 4; k < 0xd0 / 4; k++) got[k] = wantBlocks[b][k];
                } else {
                    // The inverse's translation -(inv x t) cancels: within 1e-4 of its terms' magnitude
                    const auto& inv = g_blocks[b].boxInverse.m;
                    for (int i = 0; i < 3; i++) {
                        double scale = 0, t[3];
                        for (int k = 0; k < 3; k++) {
                            t[k] = 0;
                            for (int j = 0; j < 3; j++) t[k] += double(g_camera.view.m[k][j]) * g_blockLight[b]->boxMatrix.m[j][3];
                            t[k] += g_camera.view.m[k][3];
                            scale += std::fabs(inv[i][k] * t[k]);
                        }
                        const size_t w = (0x90 + 0x10 * i + 0xc) / 4;
                        const float x = std::bit_cast<float>(got[w]), y = std::bit_cast<float>(wantBlocks[b][w]);
                        if (std::isfinite(x) && std::isfinite(y) && std::fabs(double(x) - y) <= 1e-4 * scale && got[w] != wantBlocks[b][w])
                            got[w] = wantBlocks[b][w], inexact++;
                    }
                }
                // The inverse's other words: within the rounding error derived for this view and box on both sides
                // (rounding.h), itself under 1% of the inverse's largest word
                {
                    rounding::Rounded box[3][4], inv[3][4];
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 4; j++) {
                            for (int k = 0; k < 3; k++)
                                box[i][j] = box[i][j] + rounding::Rounded(g_camera.view.m[i][k]) * rounding::Rounded(g_blockLight[b]->boxMatrix.m[k][j]);
                            if (j == 3) box[i][j] = box[i][j] + rounding::Rounded(g_camera.view.m[i][3]);
                        }
                    rounding::Inverse(inv, box);
                    double largest[2] = {};   // (the 3x3 part, the translation)
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 4; j++) largest[j == 3] = std::fmax(largest[j == 3], std::fabs(inv[i][j].value));
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 4; j++) {
                            const size_t w = 0x90 / 4 + 4 * i + j;
                            const uint32_t engine = wantBlocks[b][w];
                            if (got[w] == engine || libs_compare::near(got[w], engine)) continue;
                            const auto& x = inv[i][j];
                            if (x.error <= 1e-2 * largest[j == 3] && x.Holds(std::bit_cast<float>(got[w])) && x.Holds(std::bit_cast<float>(engine)))
                                got[w] = engine, derived++;
                        }
                }
                const int r = libs_compare::compare(got, wantBlocks[b], is_float);
                if (r == 2) {
                    size_t w = 0;
                    while (got[w] == wantBlocks[b][w] || (is_float(w) && libs_compare::near(got[w], wantBlocks[b][w]))) w++;
                    if (ok && badBlocks < 6)
                        std::printf("case %u: block %u +0x%zx engine %08x libs %08x\n", c, b, w * 4, wantBlocks[b][w], got[w]);
                    ok = false, badBlocks++;
                }
                inexact += r == 1;
            }
        }
        bad += !ok;
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("within the derived rounding error: %u words of the inverses\n", derived);
    std::printf("log %u / objects %u / blocks %u (of %u) differ; set apart %u\n", badLog, badObjects, badBlocks, blocks, apart);
    return bad != 0;
}
