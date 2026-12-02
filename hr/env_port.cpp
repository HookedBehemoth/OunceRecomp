// The environment update's hand-over on hr (see env_port.h).
#include "env_port.h"

#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

#include "../hrhost/engine_blocks.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"

namespace hr {

/// (scene_inputs.cpp: the handover the update runs on, set around the call)
extern EnvHandover* g_env_handover;

namespace {

// What the update reads of the local shadows and the water volumes (their structs are longer)
constexpr size_t kLocalShadowBytes = 0xc30;
constexpr size_t kShadingAnalyzerBytes = 0x3a8;
// (the parts of these that model_mirror.c mirror_env_* sends)
constexpr size_t kBa0Bytes = 0x1c8d0, kViewBlocksBytes = 0x48, kWaterSurfaceBytes = 0x1d0, kCameraHolderBytes = 0x1f8;
constexpr size_t kWaterVolumesBytes = 0x2a0;

/// The block's regions as host buffers, by guest address: a guest pointer becomes the address of the same byte in
/// its region's buffer. A region whose span is large and whose bytes are a part of it (a table of which the guest sent
/// the entries the update's probe reads, the release ring's next slot) holds only those bytes: its host address is
/// that of guest base, the buffer starting at lo (the update reads no other byte of it: the guest probed as it does)
class Regions {
public:
    struct Region {
        uint64_t base, end;
        uintptr_t host;    // (the host address of guest base)
        uint64_t lo, hi;   // (the guest bytes sent: [lo, hi))
    };
    std::vector<Region> regions;   // (sorted by base, disjoint)
    std::string missing;

    /// The host copy of count T at the guest address p (null: p null); a non-null p outside the regions, or whose
    /// count T run past its region, is named in missing and gives null
    template <class T>
    T* at(const T* p, const char* what, size_t count = 1) {
        return at_bytes(p, what, sizeof(T) * count);
    }
    /// The same for an object of which the game sends the first bytes
    template <class T>
    T* at_bytes(const T* p, const char* what, size_t bytes) {
        T* const h = find(p, bytes);
        if (p && !h) {
            // (named with the guest address, the bytes wanted and the region holding the address, if any)
            const uint64_t g = reinterpret_cast<uintptr_t>(p);
            char t[160];
            const Region* r = containing(g);
            if (r)
                std::snprintf(t, sizeof t, " [%s: %#llx, %zu bytes; region %#llx..%#llx]", what, (unsigned long long)g,
                              bytes, (unsigned long long)r->base, (unsigned long long)r->end);
            else
                std::snprintf(t, sizeof t, " [%s: %#llx, %zu bytes; no region]", what, (unsigned long long)g, bytes);
            missing += t;
        }
        return h;
    }
    /// An object whose libs type is larger than the part handed over (what the update reads of it): zeros after that part
    template <class T>
    T* at_start(const T* p, const char* what, size_t bytes, EnvHandover& h) {
        if (bytes >= sizeof(T)) return at(p, what);
        const T* given = at_bytes(p, what, bytes);
        if (!given) return nullptr;
        std::shared_ptr<uint8_t> whole(new uint8_t[sizeof(T)](), std::default_delete<uint8_t[]>());
        std::memcpy(whole.get(), static_cast<const void*>(given), bytes);
        h.storage.push_back(whole);
        return reinterpret_cast<T*>(whole.get());
    }
    /// The same for an object the update reads only when the guest's probe found it there: not named when absent
    template <class T>
    T* at_if_given(const T* p, size_t count = 1) {
        return find(p, sizeof(T) * count);
    }

    /// Whether the n bytes at the guest address g were sent (an entry of a table sent in part)
    bool sent(uint64_t g, size_t n) const {
        const Region* r = containing(g);
        return r && g >= r->lo && g + n <= r->hi;
    }

private:
    const Region* containing(uint64_t g) const {
        auto it = std::upper_bound(regions.begin(), regions.end(), g, [](uint64_t a, const Region& r) { return a < r.base; });
        if (it == regions.begin()) return nullptr;
        --it;
        return g < it->end ? &*it : nullptr;
    }
    template <class T>
    T* find(const T* p, size_t bytes) {
        const uint64_t g = reinterpret_cast<uintptr_t>(p);
        if (!g) return nullptr;
        const Region* r = containing(g);
        if (!r || g + bytes > r->end) return nullptr;
        return reinterpret_cast<T*>(r->host + (g - r->base));
    }
};

/// The relocation of the update's objects: each object's pointer fields once (an object reached twice, as a list's
/// entries or a shared $parent link, is fixed at its first visit)
class Fixer {
public:
    explicit Fixer(Regions& rg) : rg(rg) {}

    /// A WaterFogParam and its $parent chain
    const gsys::WaterFogParam* WaterFog(const gsys::WaterFogParam* p) {
        gsys::WaterFogParam* const fog = rg.at(p, "a WaterFogParam");
        Chain(fog, [](gsys::WaterFogParam&) {});
        return fog;
    }
    /// A WaterFogParam list: each group's objects, the groups after it
    void WaterFogs(gsys::ParamObjGroup<gsys::WaterFogParam>& first) {
        for (gsys::ParamObjGroup<gsys::WaterFogParam>* g = &first; g && once(g);) {
            auto** list = const_cast<const gsys::WaterFogParam**>(rg.at(g->ppObjs, "a WaterFogParam list", g->count));
            if (list && once(list))
                for (uint32_t i = 0; i < g->count; i++) list[i] = WaterFog(list[i]);
            g->ppObjs = list;
            g->pNext = rg.at(g->pNext, "a WaterFogParam group");
            g = const_cast<gsys::ParamObjGroup<gsys::WaterFogParam>*>(g->pNext);
        }
    }
    /// The env parameter (ModelSceneEnvParam) and its chain: its water fog and its list
    void EnvParam(gsys::ModelSceneEnvParam* p) {
        Chain(p, [this](gsys::ModelSceneEnvParam& o) {
            o.pWaterFog = WaterFog(o.pWaterFog);
            WaterFogs(o.waterFogs);
        });
    }
    /// The stage's GameBancParam and its chain: its list (phase 0 follows nothing else of it: the height map parameter
    /// goes to CalcHeightMapParams, which reads its result from the hand-over)
    void StageParam(gsys::GameBancParam* p) {
        Chain(p, [this](gsys::GameBancParam& o) {
            WaterFogs(o.waterFogs);
            o.pHeightMapParam = nullptr;
            o.pSceneShadowSetting = nullptr;
            o.shadowBoxGroups.ppItems = nullptr;
            o.shadowBoxGroups.pNext = nullptr;
        });
    }

private:
    Regions& rg;
    std::set<const void*> fixed;
    bool once(const void* p) { return fixed.insert(p).second; }

    /// An object of a parameter class with its $parent chain: the object's fields (fields), its link and its parent
    /// (agl::utl::GetParentObject follows the link only when hasParent is set)
    template <class T, class F>
    void Chain(T* p, F&& fields) {
        while (p && once(p)) {
            fields(*p);
            if (!p->hasParent) {
                p->pParentLink = nullptr;
                return;
            }
            auto* link = const_cast<agl::utl::ParameterNodeLink*>(rg.at(p->pParentLink, "a $parent link"));
            p->pParentLink = link;
            if (!link || !once(link)) return;
            T* const parent = rg.at(static_cast<const T*>(link->pObject), "a $parent");
            link->pObject = parent;
            p = parent;
        }
    }
};

template <class T>
T rd(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

}  // namespace

std::shared_ptr<EnvHandover> env_handover_from_block(const uint8_t* b, size_t n, long long present, std::string& why) {
    eu_header hd;
    if (n < sizeof hd) return why = "the block is short", nullptr;
    std::memcpy(&hd, b, sizeof hd);
    if (hd.version != EU_VERSION) return why = "version " + std::to_string(hd.version), nullptr;
    if (hd.calls > EU_MAX_CALLS || hd.regions > EU_MAX_REGIONS) return why = "too many calls or regions", nullptr;
    size_t o = sizeof hd;
    if (o + hd.calls * sizeof(eu_call) > n) return why = "the calls are short", nullptr;
    std::vector<eu_call> calls(hd.calls);
    std::memcpy(calls.data(), b + o, hd.calls * sizeof(eu_call));
    o += hd.calls * sizeof(eu_call);

    auto h = std::make_shared<EnvHandover>();
    h->present = present;
    Regions rg;
    for (uint32_t i = 0; i < hd.regions; i++) {
        eu_region r;
        if (o + sizeof r > n) return why = "the regions are short", nullptr;
        std::memcpy(&r, b + o, sizeof r);
        o += sizeof r;
        const size_t bytes = r.hi - r.lo, pad = (bytes + 7) & ~size_t{7};
        if (r.lo > r.hi || r.hi > r.end || o + pad > n) return why = "a region is short", nullptr;
        // (a span up to kWhole: a zeroed buffer of the whole span; larger: the bytes sent only)
        constexpr uint32_t kWhole = 0x40000;
        const uint32_t from = r.end <= kWhole ? 0 : r.lo, size = r.end <= kWhole ? r.end : std::max<uint32_t>(bytes, 1);
        std::shared_ptr<uint8_t> buf(new uint8_t[size](), std::default_delete<uint8_t[]>());
        std::memcpy(buf.get() + (r.lo - from), b + o, bytes);
        o += pad;
        h->storage.push_back(buf);
        rg.regions.push_back({r.base, r.base + r.end, reinterpret_cast<uintptr_t>(buf.get()) - from, r.base + r.lo, r.base + r.hi});
    }
    std::sort(rg.regions.begin(), rg.regions.end(), [](const Regions::Region& a, const Regions::Region& c) { return a.base < c.base; });
    for (size_t i = 1; i < rg.regions.size(); i++)
        if (rg.regions[i].base < rg.regions[i - 1].end) return why = "regions overlap", nullptr;
    Fixer fx(rg);

    // The scene (gsys::RmScene): the objects phase 0 follows; the others cleared
    gsys::RmScene* const S = rg.at(reinterpret_cast<const gsys::RmScene*>(hd.scene), "the scene");
    gsys::RmModelScene* const M = rg.at(reinterpret_cast<const gsys::RmModelScene*>(hd.model_scene), "the model scene");
    gsys::EnvView* const V = rg.at(reinterpret_cast<const gsys::EnvView*>(hd.view), "the view");
    if (!S || !M || !V) return why = "no scene, model scene or view:" + rg.missing, nullptr;
    S->pGate968 = nullptr;
    S->pParams978 = nullptr;
    S->pParams980 = nullptr;
    S->pItems = rg.at(S->pItems, "scene pItems");   // (the main view's: item 0 only)
    if (gsys::RmItem* item = S->pItems) {
        item->pLightAnchor = rg.at(item->pLightAnchor, "item pLightAnchor");
        item->pUnk10 = nullptr;
    }
    S->lights.pMain = rg.at(S->lights.pMain, "scene pLightState");
    S->pB00 = nullptr;
    S->pCubeFar = nullptr;
    S->pCascades = rg.at(S->pCascades, "scene pCascades");
    if (gsys::RmCascadeOwner* c = S->pCascades) c->pRecords = rg.at(c->pRecords, "cascade records");   // (record 0)
    S->pQuality = rg.at(S->pQuality, "scene pQuality");
    if (gsys::RmShadowQuality* q = S->pQuality) q->pViews = rg.at(q->pViews, "sun view records");   // (record 0)
    S->pShadowBoxes = nullptr;
    S->pFluid = rg.at(S->pFluid, "scene pFluid");
    S->pB78 = rg.at(S->pB78, "scene pB78");
    if (auto* b78 = const_cast<gsys::EnvB78*>(S->pB78)) b78->pRecords = rg.at(b78->pRecords, "b78 records");   // (record 0)
    S->pB88 = nullptr;
    S->pB90 = rg.at(S->pB90, "scene pB90");
    S->pBa0 = rg.at_start(S->pBa0, "scene pBa0", kBa0Bytes, *h);
    S->pLocalShadow = rg.at_start(S->pLocalShadow, "scene pLocalShadow", kLocalShadowBytes, *h);
    S->pCubeProbe = nullptr;
    S->pShadingAnalyzer = rg.at_start(S->pShadingAnalyzer, "scene pShadingAnalyzer", kShadingAnalyzerBytes, *h);
    S->pScreenSpaceShadow = nullptr;
    S->pC10 = rg.at(S->pC10, "scene pC10");
    S->pViewBlocks = rg.at_start(S->pViewBlocks, "scene pViewBlocks", kViewBlocksBytes, *h);
    if (gsys::EnvViewBlocks* vb = S->pViewBlocks) {
        // (not handed over: the blocks go only to ubo_view_small_block_write, which hr does not run; with no blocks the
        // update makes no such call)
        vb->blockCount = 0;
        vb->ppBlocks = nullptr;
    }
    S->pSsao = nullptr;
    S->pVolumeFog = rg.at(S->pVolumeFog, "scene pVolumeFog");
    if (gsys::EnvVolumeFog* vf = S->pVolumeFog) vf->pContext = rg.at(vf->pContext, "volume fog pContext");
    S->pWaterSurface = rg.at_start(S->pWaterSurface, "scene pWaterSurface", kWaterSurfaceBytes, *h);
    S->pWaterVolumes = rg.at_bytes(S->pWaterVolumes, "scene pWaterVolumes", kWaterVolumesBytes);
    S->pSkySource = rg.at(S->pSkySource, "scene pSkySource");
    S->pSky = rg.at(S->pSky, "scene pSky");
    for (gsys::RmSkyGround* sky : {S->pSkySource, S->pSky})
        if (sky && sky != S->pSkySource) sky->pFogSettings = rg.at(sky->pFogSettings, "sky pFogSettings");
    if (S->pSkySource) S->pSkySource->pFogSettings = rg.at(S->pSkySource->pFogSettings, "sky source pFogSettings");
    S->pCa8 = rg.at(S->pCa8, "scene pCa8");
    if (gsys::EnvCa8* ca8 = S->pCa8) ca8->pRecords = rg.at(ca8->pRecords, "ca8 records");   // (record 0)
    S->pEnvParamResource = rg.at(S->pEnvParamResource, "scene pEnvParamResource");
    if (auto* res = const_cast<gsys::ParamResource<gsys::ModelSceneEnvParam>*>(S->pEnvParamResource)) {
        res->pParam = rg.at(res->pParam, "the env parameter");
        fx.EnvParam(const_cast<gsys::ModelSceneEnvParam*>(res->pParam));
    }
    S->pLodParamResource = nullptr;
    S->pEf8 = nullptr;

    // The model scene (gsys::RmModelScene)
    M->pViewRecords = rg.at(M->pViewRecords, "view records");   // (record 0)
    if (gsys::RmViewRecord* rec = M->pViewRecords) {
        rec->pCameraHolder = rg.at_start(rec->pCameraHolder, "the caster record", kCameraHolderBytes, *h);
        if (auto* cr = const_cast<gsys::ViewCameraHolder*>(rec->pCameraHolder)) {
            cr->pCamera = rg.at(cr->pCamera, "the camera");
            cr->pProjection = nullptr;
            cr->pAttachment = nullptr;
        }
        rec->pShadowHolder = nullptr;
    }
    M->pShadowParams = nullptr;
    M->pCf8 = rg.at(M->pCf8, "model scene pCf8");
    M->pD60Records = rg.at(M->pD60Records, "d60 records");   // (record 0)
    if (gsys::SunShadow* d60 = M->pD60Records)   // (the update reads three margins)
        d60->pMargins = reinterpret_cast<float*>(rg.at(reinterpret_cast<nn::util::Float3*>(d60->pMargins), "d60 margins"));
    M->pObj19c0 = nullptr;
    M->pA58 = rg.at(M->pA58, "model scene pA58");
    M->pObj1a70 = rg.at(M->pObj1a70, "model scene pObj1a70");
    if (gsys::RmL1a70* l = M->pObj1a70) l->pRecords = rg.at(l->pRecords, "1a70 records");   // (record 0)
    M->pB28 = rg.at(M->pB28, "model scene pB28");
    M->pFrameViewRecords = nullptr;
    M->pObj2ed8 = nullptr;
    M->pCubeCull = rg.at(M->pCubeCull, "model scene pCubeCull");
    M->pRecords3280 = nullptr;

    // The view: its camera records 0..cameraIndex
    V->pCameras = rg.at(V->pCameras, "the view's cameras", (size_t)V->cameraIndex + 1);
    V->pState = nullptr;

    // The globals
    gsys::EnvUpdateGlobals& g = h->globals;
    g.pPlayer = rg.at(reinterpret_cast<const gsys::EnvPlayer*>(hd.player), "the player");
    g.pE898 = rg.at(reinterpret_cast<const gsys::EnvE898*>(hd.e898), "*[g_84c9e898]");
    auto* owner = rg.at(reinterpret_cast<const gsys::StageParamOwner*>(hd.stage_owner), "the stage owner");
    if (owner) {
        owner->pResource = rg.at(owner->pResource, "the stage resource");
        if (gsys::GameBancParamResource* res = owner->pResource) {
            res->pName = rg.at(res->pName, "the stage resource's name", res->nameBufferSize > 0 ? (size_t)res->nameBufferSize : 1);
            res->pParam = rg.at(res->pParam, "the stage's GameBancParam");
            fx.StageParam(const_cast<gsys::GameBancParam*>(res->pParam));
        }
    }
    g.pStageOwner = owner;
    auto* table = rg.at(reinterpret_cast<const gsys::NamedFlagTable*>(hd.flag_table), "the named flag table");
    if (table) {
        table->pSlots = rg.at(table->pSlots, "the flag slots", table->slotCount);
        table->pObjectSlots = rg.at(table->pObjectSlots, "the flag object slots", table->objectSlotCount);
        // (of the value and object arrays only the entry the stage mode's key finds is handed over: the guest probed)
        table->pValues = rg.at_if_given(table->pValues, table->valueCount ? table->valueCount : 1);
        const uint64_t objectsGuest = reinterpret_cast<uintptr_t>(table->pObjects);
        auto* objects = rg.at_if_given(const_cast<gsys::NamedFlagObject*>(table->pObjects), table->objectCount ? table->objectCount : 1);
        if (objects)   // (the object the probe found: the only one sent)
            for (uint32_t i = 0; i < table->objectCount; i++)
                if (rg.sent(objectsGuest + sizeof(gsys::NamedFlagObject) * i, sizeof(gsys::NamedFlagObject)))
                    objects[i].pValue = rg.at_if_given(objects[i].pValue);
        table->pObjects = objects;
    }
    g.pFlagTable = table;
    auto* queue = rg.at(reinterpret_cast<const gsys::ResourceReleaseQueue*>(hd.release_queue), "the release queue");
    if (queue) {
        queue->pFilter = rg.at(queue->pFilter, "the release filter");
        queue->pRing = rg.at(queue->pRing, "the release ring", queue->capacity > 0 ? (size_t)queue->capacity : 1);
    }
    g.pReleaseQueue = queue;
    // (phase 1's: not handed over)
    g.pEvent = nullptr;
    g.pVfxGsys = nullptr;
    g.pCasterFallback = nullptr;
    g.pViewSetupA = nullptr;
    g.pViewSetupB = nullptr;
    g.pOcarinaEventName = nullptr;

    if (!rg.missing.empty()) return why = "objects not handed over:" + rg.missing, nullptr;
    // (the objects phase 0 reads without a null check)
    if (!S->pItems || !S->pVolumeFog || !S->pFluid || !S->pWaterSurface || !S->pSkySource || !S->pEnvParamResource ||
        !S->pEnvParamResource->pParam || !S->pB90 || !S->pWaterVolumes || !S->pLocalShadow || !S->pQuality || !S->pQuality->pViews ||
        !S->lights.pMain || !S->pB78 || !S->pB78->pRecords || !S->pCascades || !S->pCascades->pRecords || !S->pShadingAnalyzer ||
        !S->pViewBlocks || !S->pBa0 || !M->pD60Records || !M->pD60Records->pMargins || !M->pA58 || !M->pViewRecords ||
        !M->pViewRecords->pCameraHolder || !M->pCubeCull || !V->pCameras || !g.pPlayer || !g.pStageOwner)
        return why = "an object phase 0 reads is null", nullptr;
    h->scene = S;
    h->arg.pModelScene = M;
    h->arg.pView = V;
    h->arg.phase = 0;

    // The calls' results
    for (const eu_call& c : calls) {
        const void* const key = reinterpret_cast<const void*>(c.key);
        switch (c.kind) {
        case EU_CALL_CAST_ENV:
        case EU_CALL_CAST_STAGE:
        case EU_CALL_CAST_CASTER: {
            // (a cast returns its object: keyed by the object, answering it)
            const agl::utl::ParameterTypeId* type = c.kind == EU_CALL_CAST_ENV     ? &gsys::EnvParamTypeId
                                                  : c.kind == EU_CALL_CAST_STAGE ? &gsys::GameBancParamTypeId
                                                                                  : &gsys::ShadowCasterTypeId;
            if (const uint8_t* obj = rg.at_if_given(static_cast<const uint8_t*>(key))) h->casts[{obj, type}] = obj;
            break;
        }
        case EU_CALL_HASH_SEED:
            if (const auto* p = rg.at_if_given(static_cast<const gsys::GameBancParam*>(key))) h->hash_seeds[p] = c.value;
            break;
        case EU_CALL_READY:
            if (const auto* p = rg.at_if_given(static_cast<const gsys::NamedFlagObject*>(key))) h->table2_ready[p] = (int32_t)c.value;
            break;
        case EU_CALL_RELEASE_FILTER:
            if (const auto* p = rg.at_if_given(static_cast<const gsys::GameBancParamResource*>(key))) h->release_filter[p] = (c.value & 1) != 0;
            break;
        case EU_CALL_MURMUR:
            h->murmur64a[{std::string(c.name, strnlen(c.name, sizeof c.name)), c.seed}] = c.value;
            break;
        default:
            break;
        }
    }

    // The feeds (as the update's callees leave them)
    h->have_fluid = h->have_water = h->have_height_map = h->have_volume_fog = true;
    std::memcpy(h->fluid_2860, hd.fluid_2860, sizeof h->fluid_2860);
    std::memcpy(h->water_1c0, hd.water_1c0, sizeof h->water_1c0);
    std::memcpy(&h->height_map_param0, hd.item_1a0, sizeof h->height_map_param0);
    std::memcpy(&h->height_map_param1, hd.item_1a0 + 0x10, sizeof h->height_map_param1);
    // (the volume fog's words the update reads, at their offsets from +0x1160)
    const uint8_t* const vf = hd.volume_fog_1160;
    h->volume_fog.unk1168 = rd<float>(vf + 0x08);
    h->volume_fog.unk116c = rd<float>(vf + 0x0c);
    h->volume_fog.unk1170 = rd<float>(vf + 0x10);
    h->volume_fog.unk11a8 = rd<float>(vf + 0x48);
    h->volume_fog.unk1258 = rd<float>(vf + 0xf8);
    h->volume_fog.unk125c = rd<float>(vf + 0xfc);
    h->volume_fog.clearUnk49c = vf[0x114];
    h->volume_fog.clearSkyFogCopy10 = vf[0x115];
    h->volume_fog.unk1276 = vf[0x116];
    return h;
}

}  // namespace hr

// The engine functions of the update whose results the hand-over holds besides those in scene_inputs.cpp: the volume
// fog's words volume_fog_update leaves, the height map words scene_env_height_map_params writes into the item. Unset
// (the zoo's hand path), they write nothing (STOPGAP(env-hook-words)).
namespace gsys {
void EnvVolumeFog::Update(RmModelScene*, EnvView*) {
    const hr::EnvHandover* h = hr::g_env_handover;
    if (!h || !h->have_volume_fog) return;
    unk1168 = h->volume_fog.unk1168;
    unk116c = h->volume_fog.unk116c;
    unk1170 = h->volume_fog.unk1170;
    unk11a8 = h->volume_fog.unk11a8;
    unk1258 = h->volume_fog.unk1258;
    unk125c = h->volume_fog.unk125c;
    clearUnk49c = h->volume_fog.clearUnk49c;
    clearSkyFogCopy10 = h->volume_fog.clearSkyFogCopy10;
    unk1276 = h->volume_fog.unk1276;
}
void CalcHeightMapParams(f32, nn::util::Float4* pParam0, nn::util::Float4* pParam1, const void*, u32) {
    const hr::EnvHandover* h = hr::g_env_handover;
    if (!h || !h->have_height_map) return;
    *pParam0 = h->height_map_param0;
    *pParam1 = h->height_map_param1;
}
}  // namespace gsys
