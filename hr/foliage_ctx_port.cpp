#include "engine/engine_Calls.h"
// The foliage UboCtx through libs (foliage_ctx_port.h).
#include "foliage_ctx_port.h"
#include "stand_in.h"

#include <cstring>
#include <map>
#include <memory>
#include <type_traits>

#include "../hrhost/engine_blocks.h"
#include "agl/agl_GPUMemBlock.h"
#include "foliage_port.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"

namespace hr {
namespace {

template <class T>
T at(const uint8_t* p, size_t off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}

constexpr uint64_t kUboDefaultAlignment = 0x8002a580;   // (agl::UniformBlock's alignment vfunc +0x28: 0x100)
constexpr uint32_t kFlagClearHash = 0xcea220d3u, kGlobalParam14Hash = 0xebaec07fu;

/// A uniform block's copies in host memory: the block's memory block maps a pool at its bytes
struct HostCopies {
    agl::detail::MemoryPool pool;
    agl::GPUMemBlockBase memBlock;
    std::vector<uint8_t> bytes;
};

/// The objects UpdateCtxBlocks reads, at the engine's layouts
struct World {
    gsys::FoliageSystem system;
    gsys::FoliageCullContext context;
    gsys::FoliageCullView view;
    gsys::FoliageCtxArg args;
    nn::util::MatrixRowMajor4x3f viewMatrix;
    nn::util::MatrixRowMajor4x4f projection;
    std::vector<agl::UniformBlockMember> members[17];
    agl::UniformBlockLayout layouts[17];
    agl::UniformBlock copies[16];
    HostCopies copyMemory[17];
    gsys::FoliageScene scene;
    agl::ShaderStorageBlock unitHeaders[2][2], unitListBlocks[2][2], drawListBlocks[2], gridBlocks[6];
    gsys::StorageBlockList unitLists[2][2];
    gsys::FoliageStage stage;
    gsys::FoliageStageParam stageParam;
    gsys::FoliageLodSetting lodSettings[2];
    gsys::FoliageStageParam parentParams[FCI_PARENTS];
    gsys::FoliageLodSetting parentLods[FCI_PARENTS];
    agl::utl::ParameterNodeLink links[3 + FCI_PARENTS];
    std::map<const void*, int> castable;   // (the objects a cast succeeds on: their kind, 0 stage parameter, 1 LodSetting)
    std::vector<gsys::FoliagePointLight> pointLights[2];
    std::vector<gsys::FoliageLineLight> lineLights[2];
    // (the singletons)
    gsys::NamedFlagValue flagValues[2];
    gsys::NamedFlagSlot flagSlots[8];
    gsys::NamedFlagTable flagTable;
    gsys::FoliageLodSwitch lodSwitch;
    gsys::FoliageLodBands bands;
    gsys::FoliageRenderScene renderScene;
    gsys::FoliageGameScene gameScene;
    gsys::FoliageWindSource windSource;
    gsys::FoliageWindManager windManager;
    f32 envValue = 1.0f;
    gsys::FoliageEnvValueObject envObject;
    gsys::FoliageEnvValueEntry envEntry;
    const gsys::FoliageEnvValueEntry* envEntries[1] = {};
    gsys::FoliageEnvValues envValues;
};
thread_local const World* g_world = nullptr;

/// agl::utl::CastParameterObject during the run: an object of the kind asked (castable)
const void* cast(const void* pObject, const agl::utl::ParameterTypeId& type) {
    const int want = type.pId == &gsys::FoliageStageParamTypeId ? 0 : type.pId == &gsys::FoliageLodSettingTypeId ? 1 : -1;
    const auto it = g_world->castable.find(pObject);
    return it != g_world->castable.end() && it->second == want ? pObject : nullptr;
}

/// A one-block ring (the bindless addresses' sources: hr does not read them)
void one_block(gsys::StorageBlockList& list, agl::ShaderStorageBlock& block) {
    block.SetAlignment(0x100);
    list.bufferCount = 1, list.currentIndex = 0, list.blockCount = 1, list.pBlocks = &block;
}

/// The block's layout, size and copies from its handed 0x88 bytes and member table; its memory host bytes large enough
/// for the copy the swap makes current
template <class K>
void block_from(const uint8_t* b, const K& k, agl::UniformBlock& block, std::vector<agl::UniformBlockMember>& members,
                agl::UniformBlockLayout& layout, HostCopies& memory) {
    members.resize(16);
    for (int m = 0; m < 16; m++) members[m].offset = k.offset[m], members[m].type = k.type[m];
    layout.pMembers = members.data();
    block.SetLayout(&layout);
    block.SetSize(at<uint32_t>(b, 0x40));
    block.SetElementCount(at<uint16_t>(b, 0x48));
    block.SetCopies(b[0x4a]);
    block.SetLayoutFlags(b[0x4b]);
    block.SetBaseAddress(at<uint64_t>(b, 0x80));
    const uint32_t aligned = (block.GetSize() + 0xffu) & ~0xffu;
    const uint32_t next = (1u - (uint32_t)(block.GetCopies() >> agl::UniformBlock::kCurrentCopyShift)) & 0xfu;
    memory.bytes.assign((size_t)aligned * (next * block.GetElementCount() + 1u), 0);
    memory.pool.InitializeMapped(memory.bytes.data(), 0);
    memory.memBlock.SetUp(memory.bytes.data(), &memory.pool, memory.bytes.size());
    block.SetMemBlock(&memory.memBlock);
}

void stage_param_from(const uint8_t* n, gsys::FoliageStageParam& p) {
    p.frostEmissionRate = at<f32>(n, 0x50), p.gridSize = at<f32>(n, 0x54), p.impostorTransRate = at<f32>(n, 0x58);
    p.impostorTransRateNoShdw = at<f32>(n, 0x5c), p.leafShadowMargin = at<f32>(n, 0x60), p.leafShadowMarginEx = at<f32>(n, 0x64);
    p.turfDensity = at<f32>(n, 0x68), p.turfFarPow = at<f32>(n, 0x6c), p.turfMinBlades = at<s32>(n, 0x70);
    p.turfRoughness = at<f32>(n, 0x74), p.turfShadowAlpha = at<f32>(n, 0x78), p.turfStart = at<f32>(n, 0x7c);
    p.undergrowth8DistCoef = at<f32>(n, 0x80), p.disableVfocImpostor = n[0x87], p.mossBoost = n[0x92], p.stoneBoost = n[0x93];
    p.ownTurfDensity = n[0x9c], p.ownTurfMinBlades = n[0x9d], p.ownTurfRoughness = n[0x9e], p.ownTurfShadowAlpha = n[0x9f];
    p.ownFrostEmissionRate = n[0xa0], p.ownImpostorTransRate = n[0xa1], p.ownImpostorTransRateNoShdw = n[0xa2];
    p.ownGridSize = n[0xa3], p.ownDisableVfocImpostor = n[0xaa], p.ownMossBoost = n[0xab], p.ownStoneBoost = n[0xac];
    p.ownUndergrowth8DistCoef = n[0xad], p.ownLeafShadowMargin = n[0xae], p.ownLeafShadowMarginEx = n[0xaf];
    p.ownTurfStart = n[0xb0], p.ownTurfFarPow = n[0xb1], p.ownLodSetting = n[0xb2], p.ownLodSettingHandheld = n[0xb3];
}

void lod_setting_from(const uint8_t* n, gsys::FoliageLodSetting& l) {
    l.distLowTree = at<f32>(n, 0x38), l.distLowTreeShadow = at<f32>(n, 0x3c), l.distLowTreeShootLeaf = at<f32>(n, 0x40);
    l.distOrnament = at<f32>(n, 0x44), l.distUndergrowth0 = at<f32>(n, 0x48), l.distUndergrowth1 = at<f32>(n, 0x4c);
    l.rangeLowTree01 = at<f32>(n, 0x50), l.rangeLowTree12 = at<f32>(n, 0x54), l.turf1PolyLen = at<f32>(n, 0x58);
    l.ownDistUndergrowth0 = n[0x5c], l.ownDistUndergrowth1 = n[0x5d], l.ownDistOrnament = n[0x5e];
    l.ownDistLowTreeShootLeaf = n[0x5f], l.ownDistLowTreeShadow = n[0x60], l.ownDistLowTree = n[0x61];
    l.ownRangeLowTree01 = n[0x62], l.ownRangeLowTree12 = n[0x63], l.ownTurf1PolyLen = n[0x64];
}

/// Whether a node's $parent link is live (generation and object as taken) while one of the own bytes [from, to] the
/// update reads is clear: the value is the parent's, which the block does not hold
bool inherits(const uint8_t* n, uint64_t linkObject, uint32_t linkGeneration, size_t from, size_t to) {
    if (!at<uint64_t>(n, 0x10) || !at<uint64_t>(n, 0x18) || !linkObject || linkGeneration != at<uint32_t>(n, 0x20)) return false;
    for (size_t o = from; o <= to; o++)
        if (!(n[o] & agl::utl::kOwnParameterValue)) return true;
    return false;
}

/// A named-flag value at its open-addressing slot (hash % count, then the next free one)
void add_flag(World& w, int index, uint32_t hash, uint8_t value) {
    w.flagValues[index].value = value;
    uint32_t slot = hash % 8u;
    while (w.flagSlots[slot].key != 0) slot = (slot + 1u) % 8u;
    w.flagSlots[slot].key = hash, w.flagSlots[slot].index = (uint32_t)index;
}

}  // namespace

bool foliage_ctx_port_run(const std::vector<uint8_t>& block, FoliageCtxPort& out, std::string& why) {
    out = {};
    if (block.size() < sizeof(fol_ctx_in)) return why = "the block is shorter than its header", false;
    const fol_ctx_in& h = *reinterpret_cast<const fol_ctx_in*>(block.data());
    const uint32_t nc = h.copies;
    size_t o = (sizeof(fol_ctx_in) + 7) & ~size_t(7);
    const size_t need = o + 0x38 + 0x498 + 0x70 + 0x88 * nc + 0x2ab0 + 0x48 + 0x300 + 0x100 * (size_t)h.parent_count;
    if (nc == 0 || nc > 16 || h.parent_count > FCI_PARENTS || block.size() < need || h.size != need) return why = "the block's size is not its layout's", false;
    const uint8_t* d = block.data();
    const uint8_t* ab = d + o;
    const uint8_t* vb = ab + 0x38;
    const uint8_t* cb = vb + 0x498 + 0x70;
    const uint8_t* C = cb + 0x88 * nc;
    const uint8_t* o48 = C + 0x2ab0;
    const uint8_t* nodes = o48 + 0x48;
    const auto miss = [&](const char* what) {
        for (const std::string& s : out.incomplete)
            if (s == what) return;
        out.incomplete.push_back(what);
    };

    auto world = std::make_unique<World>();
    World& w = *world;
    // (the arguments, the view and its matrices: plain data at the engine's layouts; the view's pointers relocated)
    static_assert(std::is_trivially_copyable_v<gsys::FoliageCtxArg> && std::is_trivially_copyable_v<gsys::FoliageCullView>);
    std::memcpy(&w.args, ab, sizeof w.args < 0x32 ? sizeof w.args : 0x32);
    std::memcpy(&w.view, vb, sizeof w.view);
    std::memcpy(&w.viewMatrix, vb + 0x498, sizeof w.viewMatrix);
    std::memcpy(&w.projection, vb + 0x498 + 0x30, sizeof w.projection);
    w.view.pViewMatrix = &w.viewMatrix;
    w.view.pProjectionMatrix = &w.projection;
    for (uint32_t k = 0; k < nc; k++) {
        if (h.blk[k].align_slot != kUboDefaultAlignment) miss("a copy's alignment vfunc (not the default)");
        block_from(cb + 0x88 * k, h.blk[k], w.copies[k], w.members[k], w.layouts[k], w.copyMemory[k]);
    }
    w.view.ctxBlockCount = (s32)nc;
    w.view.pCtxBlocks = w.copies;

    // (the context's state words, UboBindless, the lights; no update list: its objects' updates are the engine's)
    gsys::FoliageCullContext& c = w.context;
    c.ctxFlags = at<uint32_t>(C, 0x118), c.unk011c = at<f32>(C, 0x11c), c.flags = at<uint32_t>(C, 0x138);
    nn::util::Float3* const vectors[7] = {&c.unk0348, &c.unk0354, &c.unk0360, &c.unk036c, &c.unk0378, &c.unk0384, &c.unk0390};
    for (int k = 0; k < 7; k++) *vectors[k] = at<nn::util::Float3>(C, 0x348 + 0xc * k);
    c.unk039c = at<f32>(C, 0x39c);
    c.stepRate = at<f32>(C, 0x2a3c), c.frameCount = at<uint32_t>(C, 0x2a40);
    static_assert(std::is_trivially_copyable_v<gsys::FoliageTurfState>);
    std::memcpy(&c.turfState, o48, sizeof c.turfState);
    block_from(C + 0x2a8, h.blk[16], c.bindlessBlock, w.members[16], w.layouts[16], w.copyMemory[16]);
    if (c.bindlessBlock.GetSize() < sizeof(gsys::FoliageBindlessData)) {
        c.bindlessBlock.SetSize(sizeof(gsys::FoliageBindlessData));
        const uint32_t next = (1u - (uint32_t)(c.bindlessBlock.GetCopies() >> agl::UniformBlock::kCurrentCopyShift)) & 0xfu;
        HostCopies& m = w.copyMemory[16];
        m.bytes.assign(0x200u * (next * c.bindlessBlock.GetElementCount() + 1u), 0);
        m.pool.InitializeMapped(m.bytes.data(), 0);
        m.memBlock.SetUp(m.bytes.data(), &m.pool, m.bytes.size());
    }
    c.pointLightListIndex = at<uint32_t>(C, 0x3c8), c.lineLightListIndex = at<uint32_t>(C, 0x13f0);
    for (int k = 0; k < 2; k++) {
        w.pointLights[k].resize(h.point_count[k] < 64 ? h.point_count[k] : 64);
        sead::ListNode* prev = &c.pointLights[k].head;
        for (size_t i = 0; i < w.pointLights[k].size(); i++) {
            gsys::FoliagePointLight& L = w.pointLights[k][i];
            const uint8_t* p = h.points[k][i];
            L.position = at<nn::util::Float3>(p, 0), L.radius = at<f32>(p, 0xc), L.distanceSq = at<f32>(p, 0x10);
            L.flag0 = p[0x14], L.flag1 = p[0x15], L.flag2 = p[0x16];
            L.node.prev = prev, prev->next = &L.node, prev = &L.node;
        }
        prev->next = &c.pointLights[k].head, c.pointLights[k].head.prev = prev;
        c.pointLights[k].count = (u32)w.pointLights[k].size();
        w.lineLights[k].resize(h.line_count[k] < 64 ? h.line_count[k] : 64);
        prev = &c.lineLights[k].head;
        for (size_t i = 0; i < w.lineLights[k].size(); i++) {
            gsys::FoliageLineLight& L = w.lineLights[k][i];
            const uint8_t* p = h.lines[k][i];
            L.start = at<nn::util::Float3>(p, 0), L.end = at<nn::util::Float3>(p, 0xc), L.radius = at<f32>(p, 0x18);
            L.distanceSq = at<f32>(p, 0x1c), L.negateLength = p[0x20], L.maskBit = p[0x21];
            L.node.prev = prev, prev->next = &L.node, prev = &L.node;
        }
        prev->next = &c.lineLights[k].head, c.lineLights[k].head.prev = prev;
        c.lineLights[k].count = (u32)w.lineLights[k].size();
    }

    // (the stage parameters A, its LodSetting / LodSetting_hh children and the objects their `$parent` chains reach (the
    // block's parent objects): each built from its bytes, its parent link pointing at the host object of the link's guest
    // object, a stage parameter's LodSettings at theirs; the casts the walks make answered by kind and class)
    struct Node {
        const uint8_t* bytes;
        uint64_t guest, linkObject;
        uint32_t linkGeneration;
        int kind;   // (0 stage parameter, 1 LodSetting)
        agl::utl::ParameterObjHeader* host;
    };
    std::vector<Node> objs;
    const auto host_of = [&](uint64_t guest) -> agl::utl::ParameterObjHeader* {
        for (const Node& x : objs)
            if (guest && x.guest == guest) return x.host;
        return nullptr;
    };
    if (h.has_stage_node) {
        objs.push_back({nodes, h.node_addr[0], h.link_object[0], h.link_gen[0], 0, &w.stageParam});
        for (int k = 0; k < 2; k++)
            if (at<uint64_t>(nodes, 0x40 + 8 * k)) objs.push_back({nodes + 0x100 * (k + 1), h.node_addr[k + 1], h.link_object[k + 1], h.link_gen[k + 1], 1, &w.lodSettings[k]});
        const uint8_t* const parents = nodes + 0x300;
        for (uint32_t i = 0; i < h.parent_count && i < FCI_PARENTS; i++) {
            agl::utl::ParameterObjHeader* const host = h.parent_kind[i] == 0 ? static_cast<agl::utl::ParameterObjHeader*>(&w.parentParams[i])
                                                                             : static_cast<agl::utl::ParameterObjHeader*>(&w.parentLods[i]);
            objs.push_back({parents + 0x100 * i, h.parent_addr[i], h.parent_link_object[i], h.parent_link_gen[i], h.parent_kind[i] ? 1 : 0, host});
        }
        // (a cast succeeds on an object of the kind asked whose class (its guest vtable) is the first node's of that kind:
        // the engine's virtual cast of the same class)
        uint64_t classOf[2] = {at<uint64_t>(nodes, 0), 0};
        for (const Node& x : objs)
            if (x.kind == 1 && !classOf[1]) classOf[1] = at<uint64_t>(x.bytes, 0);
        for (size_t i = 0; i < objs.size(); i++) {
            const Node& x = objs[i];
            if (x.kind == 0) stage_param_from(x.bytes, *static_cast<gsys::FoliageStageParam*>(x.host));
            else lod_setting_from(x.bytes, *static_cast<gsys::FoliageLodSetting*>(x.host));
            x.host->hasParent = at<uint64_t>(x.bytes, 0x10);
            x.host->linkGeneration = at<uint32_t>(x.bytes, 0x20);
            if (at<uint64_t>(x.bytes, 0x18)) {
                w.links[i].pObject = host_of(x.linkObject);
                w.links[i].generation = x.linkGeneration;
                x.host->pParentLink = &w.links[i];
            }
            if (at<uint64_t>(x.bytes, 0) == classOf[x.kind]) w.castable[x.host] = x.kind;
        }
        for (const Node& x : objs) {
            if (x.kind == 0) {
                gsys::FoliageStageParam& p = *static_cast<gsys::FoliageStageParam*>(x.host);
                p.pLodSetting = static_cast<const gsys::FoliageLodSetting*>(host_of(at<uint64_t>(x.bytes, 0x40)));
                p.pLodSettingHandheld = static_cast<const gsys::FoliageLodSetting*>(host_of(at<uint64_t>(x.bytes, 0x48)));
                if ((at<uint64_t>(x.bytes, 0x40) && !p.pLodSetting) || (at<uint64_t>(x.bytes, 0x48) && !p.pLodSettingHandheld))
                    miss("a stage parameter's LodSetting (past the block's parent objects)");
            }
            // (a value the update reads that the object inherits: its parent must be in the block and cast)
            const bool inherited = x.kind == 0 ? inherits(x.bytes, x.linkObject, x.linkGeneration, 0x9c, 0xb3)
                                               : inherits(x.bytes, x.linkObject, x.linkGeneration, 0x5c, 0x64);
            if (!inherited) continue;
            const agl::utl::ParameterObjHeader* const parent = host_of(x.linkObject);
            if (!parent)
                miss(x.kind == 0 ? "a stage parameter's $parent (past the block's parent objects)" : "a LodSetting's $parent (past the block's parent objects)");
            else if (!w.castable.count(parent) || w.castable[parent] != x.kind)
                miss(x.kind == 0 ? "a stage parameter's $parent of another class (its cast not known)" : "a LodSetting's $parent of another class (its cast not known)");
        }
        if (h.parents_cut) miss("the $parent chains past the block's parent objects");
        w.stage.pParam = &w.stageParam;
        c.pStage = &w.stage;
    }

    // (the scene: the unit records' and grids' words the update reads; their blocks one each (UboBindless's sources))
    gsys::FoliageScene& scn = w.scene;
    for (int k = 0; k < 4; k++) {
        gsys::FoliageUnitRecord& r = scn.units[k >> 1][k & 1];
        r.flags = h.unit_flags[k], r.unitCount = h.unit_count[k];
        r.headerCount = 1, r.pHeaders = &w.unitHeaders[k >> 1][k & 1];
        one_block(w.unitLists[k >> 1][k & 1], w.unitListBlocks[k >> 1][k & 1]);
        r.listCount = 1, r.pLists = &w.unitLists[k >> 1][k & 1];
    }
    one_block(scn.drawListLowTree.blocks, w.drawListBlocks[0]);
    one_block(scn.drawListOrnament.blocks, w.drawListBlocks[1]);
    for (int u = 0; u < 6; u++) {
        scn.grids[u].loaded = h.grid_loaded[u], scn.grids[u].cellCount = h.grid_cells[u];
        one_block(scn.grids[u].drawList.blocks, w.gridBlocks[u]);
    }
    f32 c20[6];
    std::memcpy(c20, h.scn_c20, sizeof c20);
    scn.grids[3].unk18 = c20[0], scn.grids[3].unk1c = c20[1], scn.grids[3].unk20 = c20[2];
    scn.grids[3].unk24 = c20[3], scn.grids[3].unk28 = c20[4], scn.grids[3].unk2c = c20[5];
    std::memcpy(&scn.grids[4].unk18, &h.scn_d50[0], 4), std::memcpy(&scn.grids[4].unk1c, &h.scn_d50[1], 4);
    std::memcpy(&scn.grids[5].unk20, &h.scn_e88[0], 4), std::memcpy(&scn.grids[5].unk24, &h.scn_e88[1], 4);
    std::memcpy(&scn.grids[5].unk28, &h.scn_e88[2], 4), std::memcpy(&scn.grids[5].unk2c, &h.scn_e88[3], 4);
    c.pScene = &scn;

    // (the singletons: the system's flags, the LOD switch, the bands, the scene's +0xef4, the wind source's results, the
    // flag table's two values and the environment value as the probes took them)
    w.system.flags = (u32)h.flags_2b0;
    w.system.lodFlags = h.flags_2b8;
    w.lodSwitch.useLodSetting = h.w_2e00_20;
    gsys::FoliageLodBand* const bands[3] = {&w.bands.band0, &w.bands.band1, &w.bands.band2};
    for (int k = 0; k < 3; k++)
        bands[k]->start = at<f32>(h.bands, 0xc * k), bands[k]->end = at<f32>(h.bands, 0xc * k + 4), bands[k]->enabled = h.bands[0xc * k + 8];
    w.renderScene.unkEf4 = h.ef4;
    w.gameScene.pRenderScene = &w.renderScene;
    if (h.has_wind) {
        for (int k = 0; k < 2; k++) {
            if (!(h.seen >> k & 1)) miss("the wind vfunc's words");
            else std::memcpy(&w.windSource.wind[k], h.wind_call[k], 16);
        }
        w.windManager.pSource = &w.windSource;
    } else
        miss("the wind registers without a wind source (U)");
    w.flagTable.valueCount = 2, w.flagTable.pValues = w.flagValues;
    w.flagTable.slotCount = 8, w.flagTable.pSlots = w.flagSlots;
    if (!(h.probe_seen & 1)) miss("the gamedata probes' results and the environment value");
    else {
        f32 s12, env;
        std::memcpy(&s12, &h.s12, 4), std::memcpy(&env, &h.env_108, 4);
        add_flag(w, 0, kFlagClearHash, (h.flags_e8 & 0x20000u) ? 0 : 1);   // (bit 17 clear: the flag cleared it)
        add_flag(w, 1, kGlobalParam14Hash, s12 == 1.0f ? 1 : 0);
        w.envValue = env;
    }
    w.envObject.pValue = &w.envValue;
    w.envEntry.key = gsys::FoliageEnvValueKey, w.envEntry.pObject = &w.envObject;
    w.envEntries[0] = &w.envEntry;
    w.envValues.pOwner = &w.envObject, w.envValues.entryCount = 1, w.envValues.ppEntries = w.envEntries;

    const FoliageSingletons saved = g_foliage_singletons;
    g_foliage_singletons.system = &w.system;
    const World* const savedWorld = g_world;
    g_world = &w;
    const auto savedCast = g_foliage_ctx_cast;
    g_foliage_ctx_cast = cast;
    // (the LodSetting the update picks (the system's flag or the switch: LodSetting, else LodSetting_hh), as inherited)
    if (h.has_stage_node) {
        const bool useLodSetting = (h.flags_2b0 & gsys::FoliageSystemFlag_LodSetting) != 0 || h.w_2e00_20 != 0;
        const gsys::FoliageLodSetting* const* const picked =
            useLodSetting ? &agl::utl::GetInheritedValue(&w.stageParam, &gsys::FoliageStageParam::pLodSetting, &gsys::FoliageStageParam::ownLodSetting,
                                                         gsys::FoliageStageParamTypeId)
                          : &agl::utl::GetInheritedValue(&w.stageParam, &gsys::FoliageStageParam::pLodSettingHandheld,
                                                         &gsys::FoliageStageParam::ownLodSettingHandheld, gsys::FoliageStageParamTypeId);
        if (!*picked) {
            miss("the stage's LodSetting (absent)");
            w.stageParam.pLodSetting = w.stageParam.pLodSettingHandheld = &w.lodSettings[0];
            w.stageParam.ownLodSetting = w.stageParam.ownLodSettingHandheld = agl::utl::kOwnParameterValue;
        }
    }
    c.UpdateCtxBlocks(w.view, w.args);
    g_foliage_ctx_cast = savedCast;
    g_world = savedWorld;
    g_foliage_singletons = saved;

    for (uint32_t k = 0; k < nc; k++) {
        const agl::UniformBlock& b = w.copies[k];
        const uint8_t* p = b.GetCpuAddress();
        out.copies.push_back(p ? std::vector<uint8_t>(p, p + b.GetSize()) : std::vector<uint8_t>());
    }
    return true;
}

}  // namespace hr

// The engine's singletons UpdateCtxBlocks reads: the world of the run in progress
const gsys::NamedFlagTable& gsys::GetNamedFlagTable() {
    if (hr::t_translated_frame) return **static_cast<const gsys::NamedFlagTable* const*>(engine::GetAddresses().pNamedFlagTable);
    return hr::g_world->flagTable;
}
const gsys::FoliageLodSwitch& gsys::GetFoliageLodSwitch() {
    if (hr::t_translated_frame) return **static_cast<const gsys::FoliageLodSwitch* const*>(engine::GetAddresses().pFoliageLodSwitch);
    return hr::g_world->lodSwitch;
}
const gsys::FoliageLodBands& gsys::GetFoliageLodBands() {
    if (hr::t_translated_frame) return *static_cast<const gsys::FoliageLodBands*>(engine::GetAddresses().pFoliageLodBands);
    return hr::g_world->bands;
}
const gsys::FoliageGameScene& gsys::GetFoliageGameScene() {
    if (hr::t_translated_frame) return **static_cast<const gsys::FoliageGameScene* const*>(engine::GetAddresses().pWorld);
    return hr::g_world->gameScene;
}
const gsys::FoliageWindManager* gsys::GetFoliageWindManager() {
    if (hr::t_translated_frame) return *static_cast<const gsys::FoliageWindManager* const*>(engine::GetAddresses().pWindManager);
    return &hr::g_world->windManager;
}
const gsys::FoliageEnvValues* gsys::GetFoliageEnvValues() {
    if (hr::t_translated_frame) return *static_cast<const gsys::FoliageEnvValues* const*>(engine::GetAddresses().pEnvValues);
    return &hr::g_world->envValues;
}
