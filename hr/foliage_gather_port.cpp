// The foliage gather drawer on libs (foliage_gather_port.h).
#include "foliage_gather_port.h"

#include <cstring>
#include <deque>
#include <new>

#include "foliage_port.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_JobRecord.h"

namespace hr {

namespace {

constexpr uint64_t kFoliageSystemGlobal = 0x84e42540;   // g_84e42540: the foliage system F
constexpr uint64_t kTiledCacheGlobal = 0x84e9fcb8;      // g_84e9fcb8: the tiled cache's settings
constexpr uint64_t kSsbAlignmentGet = 0x80365940;       // f_ssb_alignment_get: a storage block's alignment slot
constexpr uint32_t kMaxCopies = 256;                    // (views / entries copied up to an index)

/// Guest objects copied to zeroed host storage of their libs type's size
class Copies {
public:
    explicit Copies(GuestMemory& m) : m_(m) {}
    /// count zeroed objects of type T
    template <class T> T* make(uint32_t count) {
        auto& v = store_.emplace_back((sizeof(T) * count + 7) / 8 + 1, 0);
        return reinterpret_cast<T*>(v.data());
    }
    /// n bytes from guest g + at into host p + at; 8-byte pieces when the memory holds the range only in part
    void fill(void* p, uint64_t g, size_t at, size_t n) {
        uint8_t* d = static_cast<uint8_t*>(p) + at;
        if (const uint8_t* s = m_.at(g + at, n)) return void(std::memcpy(d, s, n));
        for (size_t k = 0; k < n; k += 8) {
            const size_t len = n - k < 8 ? n - k : 8;
            if (const uint8_t* s = m_.at(g + at + k, len)) std::memcpy(d + k, s, len);
        }
    }
    /// A zeroed T with n bytes from offset at copied from guest g (none when g is null)
    template <class T> T* object(uint64_t g, size_t at, size_t n) {
        T* p = make<T>(1);
        if (g) fill(p, g, at, n);
        return p;
    }
    uint64_t q(uint64_t g) {
        uint64_t v = 0;
        fill(&v, g, 0, 8);
        return v;
    }

private:
    GuestMemory& m_;
    std::deque<std::vector<uint64_t>> store_;
};

/// A copied pointer field's guest value
template <class T> uint64_t guest_pointer(T* const& field) {
    uint64_t g;
    std::memcpy(&g, &field, 8);
    return g;
}

class DrawRecorder final : public nn::gfx::CommandBufferBackend {
public:
    std::vector<uint64_t>* draws = nullptr;
    void DrawMeshTasksIndirect(void*, u64 address) override { draws->push_back(address); }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32*) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, u32) override {}
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    void BindUniformBuffer(void*, u32, s32, u64, usize) override {}
    void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
};

/// The foliage system (its flags +0x31, the manager +0x120 (an address only), the flags +0x2b0) and the tiled cache's
/// settings, as the drawer reads them
FoliageSingletons copy_singletons(Copies& c) {
    FoliageSingletons s;
    s.system = c.object<gsys::FoliageSystem>(c.q(kFoliageSystemGlobal), 0, sizeof(gsys::FoliageSystem));
    s.tiled = c.object<gsys::TiledCacheSettings>(c.q(kTiledCacheGlobal), 0, sizeof(gsys::TiledCacheSettings));
    return s;
}

}  // namespace

uint32_t foliage_gather_gate(GuestMemory& m, uint64_t self) {
    Copies c(m);
    auto* drawer = c.object<gsys::FoliageGatherDrawer>(self, 0, sizeof(gsys::FoliageGatherDrawer));
    auto* context = c.object<gsys::FoliageCullContext>(guest_pointer(drawer->pCullContext), 0x338, 8);
    auto* scene = c.object<gsys::FoliageScene>(guest_pointer(context->pScene), 0xc08, sizeof(gsys::FoliageGridRecord));
    drawer->pCullContext = context;
    context->pScene = scene;
    const FoliageSingletons saved = g_foliage_singletons;
    g_foliage_singletons = copy_singletons(c);
    const bool drawable = drawer->gsys::FoliageGatherDrawer::IsDrawable();
    g_foliage_singletons = saved;
    return drawable ? 1u : 0u;
}

bool foliage_gather_draw(GuestMemory& m, uint64_t self, gsys::JobDrawContext& ctx, uint8_t cascade, uint32_t view_index,
                         std::vector<uint64_t>& draws, std::string& why) {
    Copies c(m);
    auto* drawer = c.object<gsys::FoliageGatherDrawer>(self, 0, sizeof(gsys::FoliageGatherDrawer));
    // (the culling context: its view count and views +0x298.., the scene and the mesh objects +0x338..)
    const uint64_t gC = guest_pointer(drawer->pCullContext);
    auto* context = c.object<gsys::FoliageCullContext>(gC, 0x298, 0x10);
    if (gC) c.fill(context, gC, 0x338, 0x10);
    drawer->pCullContext = context;
    drawer->pSettings = c.object<gsys::FoliageMeshDrawSettings>(guest_pointer(drawer->pSettings), 0,
                                                                sizeof(gsys::FoliageMeshDrawSettings));
    // (the scene: the turf's grid record; the view the draw reads)
    context->pScene = c.object<gsys::FoliageScene>(guest_pointer(context->pScene), 0xc08, sizeof(gsys::FoliageGridRecord));
    const uint32_t view = view_index < context->viewCount ? view_index : 0u;
    if (view >= kMaxCopies) return why = "mesh_drawer_gather_a: a view index past the copied views", false;
    const uint64_t gViews = guest_pointer(context->pViews);
    auto* views = c.make<gsys::FoliageCullView>(view + 1);
    if (gViews) c.fill(&views[view], gViews + uint64_t(view) * sizeof(gsys::FoliageCullView), 0, sizeof(gsys::FoliageCullView));
    context->pViews = views;
    // (the mesh objects: SsboMeshPlacement1 and the triangle count; the list's current entry)
    auto* objects = c.object<gsys::FoliageMeshObjects>(guest_pointer(context->pMeshObjects), 0x188, 0x30);
    context->pMeshObjects = objects;
    gsys::StorageBlockList& list = objects->meshPlacement1;
    const uint32_t entry = list.currentIndex < list.blockCount ? list.currentIndex : 0u;
    if (entry >= kMaxCopies) return why = "mesh_drawer_gather_a: an entry index past the copied entries", false;
    const uint64_t gEntries = guest_pointer(list.pBlocks);
    // (an entry is an agl::ShaderStorageBlock with the default slots: its flush's barrier goes to the recorder, which
    // takes none)
    auto* entries = c.make<agl::ShaderStorageBlock>(entry + 1);
    for (uint32_t k = 0; k <= entry; k++) new (&entries[k]) agl::ShaderStorageBlock();   // (the host class's virtual table)
    if (gEntries) {
        const uint64_t gEntry = gEntries + uint64_t(entry) * sizeof(agl::ShaderStorageBlock);
        // (the fields the gather reads, by name: the flush's pool test and the current copy's GPU address)
        uint32_t size = 0;
        uint16_t elementCount = 0;
        uint8_t copies = 0;
        uint64_t baseAddress = 0;
        c.fill(&size, gEntry + 0x40, 0, 4);
        c.fill(&elementCount, gEntry + 0x48, 0, 2);
        c.fill(&copies, gEntry + 0x4a, 0, 1);
        c.fill(&baseAddress, gEntry + 0x80, 0, 8);
        agl::ShaderStorageBlock& block = entries[entry];
        block.SetSize(size);
        block.SetElementCount(elementCount);
        block.SetCopies(copies);
        block.SetBaseAddress(baseAddress);
        static const agl::detail::MemoryPool s_GpuWrittenPool;   // (stands for the guest's pool: only its presence is read)
        block.SetMemoryPool(c.q(gEntry + 0x30) != 0 ? &s_GpuWrittenPool : nullptr);
        const uint64_t slot = c.q(c.q(gEntry) + 0x28);
        if (slot != kSsbAlignmentGet)
            return why = "mesh_drawer_gather_a: an entry's vfunc +0x28 other than f_ssb_alignment_get " + std::to_string(slot), false;
    }
    list.pBlocks = entries;

    DrawRecorder recorder;
    recorder.draws = &draws;
    agl::JobHolder holder;
    holder.commandBuffer.SetBackend(&recorder);
    agl::DrawContext drawContext;
    drawContext.passByte = ctx.passByte;
    drawContext.cascadeIndex = cascade;
    drawContext.triangleCount = ctx.triangleCount;
    drawContext.pJob = &holder;
    gsys::MeshDrawRecord record;
    record.pContext = &drawContext;

    const FoliageSingletons saved = g_foliage_singletons;
    g_foliage_singletons = copy_singletons(c);
    drawer->gsys::FoliageGatherDrawer::Draw(record, view_index);
    g_foliage_singletons = saved;
    ctx.triangleCount = drawContext.triangleCount;
    return true;
}

void foliage_mesh_drawer_shape(GuestMemory& m, gsys::FoliageMeshDrawer& d, uint64_t self, uint64_t item,
                               const gsys::ShapeDrawRecord& record) {
    Copies c(m);
    // (the drawer: its flags, its culling context's draw view of the slot, its settings' shape)
    c.fill(&d.flags, self, 0xc, 1);
    const uint64_t gC = c.q(self + 0x18), gSettings = c.q(self + 0x20);
    auto* context = c.object<gsys::FoliageCullContext>(gC, 0x288, 0x10);
    const uint32_t slot = record.pContext->viewSlot;
    auto* views = c.make<gsys::FoliageDrawView>(slot + 1);
    const uint64_t gViews = guest_pointer(context->pDrawViews);
    if (gViews && context->drawViewCount > (int32_t)slot) c.fill(&views[slot], gViews + 0xcull * slot, 0, sizeof views[0]);
    context->pDrawViews = views;
    d.pCullContext = context;
    auto* settings = c.make<gsys::FoliageMeshDrawSettings>(1);
    settings->pShape = gSettings && c.q(gSettings + 0x50) == c.q(item + 0x68) ? record.pItem->pShape : nullptr;
    d.pSettings = settings;
    // (the foliage system and its culling context's scene)
    const FoliageSingletons saved = g_foliage_singletons;
    g_foliage_singletons = copy_singletons(c);
    auto* system = c.make<gsys::FoliageSystem>(1);
    std::memcpy(static_cast<void*>(system), g_foliage_singletons.system, sizeof *system);
    auto* sceneContext = c.object<gsys::FoliageCullContext>(guest_pointer(system->pCullContext), 0x338, 8);
    sceneContext->pScene = c.object<gsys::FoliageScene>(guest_pointer(sceneContext->pScene), 8, 4);
    system->pCullContext = sceneContext;
    g_foliage_singletons.system = system;
    agl::DrawContext context0;
    context0.viewSlot = record.pContext->viewSlot;
    gsys::MeshDrawRecord mesh;
    mesh.pContext = &context0;
    mesh.pItem = record.pItem;
    d.DrawShape(mesh, record.pItem->pShape);
    g_foliage_singletons = saved;
}

}  // namespace hr
