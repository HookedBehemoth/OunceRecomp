#include "agl/agl_RecordTexture.h"

#include <algorithm>

#include "engine/engine_Calls.h"

namespace agl::record {

namespace {

constexpr s32 kNone = -1;
constexpr u16 kImageDimension1dArray = 3;
constexpr u32 kDirtyTexture = 1u << 2;    // of a target's view
constexpr u32 kDirtySampler = 1u << 0;
constexpr usize kVirtual_TextureChanged = 0x10 / 8;

/// What a texture sampler has after its texture (its first part)
struct SamplerHead {
    ShownTexture texture;
    u8 reservedc0[0x2c] = {};
    u32 dirty = 0;   // +0xec
};
static_assert(NN_OFFSETOF(SamplerHead, dirty) == 0xec);

/// What a new registration is made from
struct ViewDescriptor {
    u64 offset = 0;
    u32 poolSerial = 0;
    u32 unk0c = 0;
    const detail::MemoryPool* pPool = nullptr;
    const GPUMemBlockBase* pBlock = nullptr;
};
static_assert(sizeof(ViewDescriptor) == 0x20);

/// The target's table of virtual functions comes before its texture
struct TargetHead {
    void* pVirtuals = nullptr;
    ShownTexture texture;   // +0x08
};
static_assert(NN_OFFSETOF(TargetHead, texture) == 0x08);

void* GetAllocator() { return *static_cast<void**>(engine::GetAddresses().pDynamicTextures); }

void Release(RenderManager& manager, s32 id) {
    RegisteredTexture& texture = manager.GetTexture(id);
    if (__atomic_fetch_sub(&texture.references, 1, __ATOMIC_ACQ_REL) != 1) return;
    __atomic_fetch_sub(&manager.registeredCount, 1, __ATOMIC_ACQ_REL);
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&manager.textureMutex);
    manager.releasedTextures[manager.releasedList < 2 ? manager.releasedList : 0].Add(&texture);
    calls.unlock_mutex(&manager.textureMutex);
}

void Reference(RenderManager& manager, ShownTexture& shown) {
    if (shown.textureId == kNone) return;
    RegisteredTexture& texture = manager.GetTexture(shown.textureId);
    if (__atomic_fetch_add(&texture.references, 1, __ATOMIC_ACQ_REL) != 0) return;
    // (no one had a reference any more: it is registered again)
    __atomic_store_n(&texture.references, 0, __ATOMIC_RELEASE);
    ViewDescriptor descriptor;
    descriptor.offset = shown.registeredMemory.offset;
    descriptor.poolSerial = shown.registeredMemory.poolSerial;
    descriptor.pPool = shown.registeredMemory.pPool;
    descriptor.pBlock = shown.registeredMemory.pBlock;
    shown.textureId = static_cast<s32>(
        engine::GetCalls().desc_register_view(&manager, &descriptor, &shown.registeredShape, nullptr, "countup", 0));
}

}  // namespace

u32 ShownTexture::GetWidth() const { return std::max<u32>(shape.width, 1); }

u32 ShownTexture::GetHeight() const {
    const u32 least = shape.type == kImageDimension1dArray ? shape.height : 1;
    return std::max<u32>(shape.height, least);
}

ShownTexture& GetShown(RenderTarget& target) { return reinterpret_cast<TargetHead&>(target).texture; }

void SetShown(ShownTexture& shown, const ShownTexture& texture) {
    RenderManager& manager = GetRenderManager();
    shown.memory = texture.memory;
    shown.secondMemory = texture.secondMemory;
    shown.shape = texture.shape;
    if (shown.textureId != kNone) Release(manager, shown.textureId);
    shown.textureId = texture.textureId;
    shown.registeredMemory = texture.registeredMemory;
    shown.registeredShape = texture.registeredShape;
    Reference(manager, shown);
    shown.format = texture.format;
    shown.maxLevels = texture.maxLevels;
    shown.state = texture.state;
}

void SetSamplerTexture(void* pSampler, const ShownTexture& texture) {
    SetShown(GetShown(pSampler), texture);
    static_cast<SamplerHead*>(pSampler)->dirty |= kDirtySampler;
}

void SetTargetTexture(RenderTarget& target, const ShownTexture& texture) {
    SetShown(GetShown(target), texture);
    target.GetViewUpdate() |= kDirtyTexture;
    engine::GetCalls().render_target_update(engine::GetVirtual(&target, kVirtual_TextureChanged), &target);
}

DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc) {
    const u64 caller = reinterpret_cast<u64>(desc.pName);
    return *static_cast<DynamicTexture*>(
        engine::GetCalls().dta_alloc(caller, GetAllocator(), &holder, const_cast<DynamicTextureDesc*>(&desc), 1));
}

void FreeTexture(void*& pTexture) {
    if (pTexture != nullptr) engine::GetCalls().dta_free(GetAllocator(), pTexture);
    pTexture = nullptr;
}

}  // namespace agl::record
