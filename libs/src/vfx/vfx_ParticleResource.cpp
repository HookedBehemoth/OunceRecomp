#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>

#include "engine/engine_Virtual.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_RendererResources.h"

namespace nn::vfx {
namespace {

// The kinds of a shader's resources
constexpr s32 SlotKind_Sampler = 2;
constexpr s32 SlotKind_ConstantBuffer = 3;
constexpr s32 SlotKind_StorageBuffer = 4;

// No buffer of this name in the shader
constexpr BufferKind BufferKind_None = static_cast<BufferKind>(9);

// Every texture's name starts with it. The sampler's settings have the rest of the name.
constexpr std::string_view SamplerPrefix = "NnVfx3Sampler";

u64 ParseNumber(const char* pText) { return std::strtoull(pText, nullptr, 10); }

// An effect file's numbers for the states
nn::gfx::CompareFunction ToCompareFunction(u32 type) {
    using nn::gfx::CompareFunction;
    switch (type) {
    case 1: return CompareFunction::Always;
    case 2: return CompareFunction::Equal;
    case 3: return CompareFunction::NotEqual;
    case 4: return CompareFunction::Less;
    case 5: return CompareFunction::LessEqual;
    case 6: return CompareFunction::Greater;
    case 7: return CompareFunction::GreaterEqual;
    default: return CompareFunction::Never;
    }
}

nn::gfx::CullMode ToCullMode(s32 displaySurfaceType) {
    switch (displaySurfaceType) {
    case 1: return nn::gfx::CullMode::Back;
    case 2: return nn::gfx::CullMode::Front;
    default: return nn::gfx::CullMode::None;
    }
}

void SetBlendType(nn::gfx::BlendTargetStateInfo* pInfo, u32 type) {
    using nn::gfx::BlendFactor;
    using nn::gfx::BlendFunction;
    struct BlendType {
        BlendFactor sourceColor;
        BlendFactor destination;
        BlendFunction function;
        BlendFactor sourceAlpha;
    };
    constexpr BlendType BlendTypes[] = {
        {BlendFactor::SourceAlpha, BlendFactor::OneMinusSourceAlpha, BlendFunction::Add, BlendFactor::One},
        {BlendFactor::SourceAlpha, BlendFactor::One, BlendFunction::Add, BlendFactor::One},
        {BlendFactor::SourceAlpha, BlendFactor::One, BlendFunction::ReverseSubtract, BlendFactor::One},
        {BlendFactor::Zero, BlendFactor::SourceColor, BlendFunction::Add, BlendFactor::Zero},
        {BlendFactor::OneMinusDestinationColor, BlendFactor::One, BlendFunction::Add,
         BlendFactor::OneMinusDestinationColor},
        {BlendFactor::One, BlendFactor::OneMinusSourceAlpha, BlendFunction::Add, BlendFactor::One},
    };
    if (type >= std::size(BlendTypes)) return;
    const BlendType& blend = BlendTypes[type];
    pInfo->sourceColor = blend.sourceColor;
    pInfo->destinationColor = blend.destination;
    pInfo->colorFunction = blend.function;
    pInfo->sourceAlpha = blend.sourceAlpha;
    pInfo->destinationAlpha = blend.destination;
    pInfo->alphaFunction = blend.function;
}

u8 ToAddressMode(u32 wrapType) {
    constexpr u8 AddressModes[] = {1, 0, 2, 3};
    return wrapType < std::size(AddressModes) ? AddressModes[wrapType] : 0;
}

u16 ToFilterMode(s32 filterType) {
    switch (filterType) {
    case 0: return 0x2a;   // linear
    case 1: return 0x15;   // nearest
    default: return 0;
    }
}

void FindSlots(s8* pVertex, s8* pPixel, const nn::gfx::Shader* pShader, s32 kind, std::string_view name) {
    *pVertex = FindShaderSlot(pShader, nn::gfx::ShaderStage_Vertex, kind, name);
    *pPixel = FindShaderSlot(pShader, nn::gfx::ShaderStage_Pixel, kind, name);
}
void FindSlots(s8 (&slots)[2], const nn::gfx::Shader* pShader, s32 kind, std::string_view name) {
    FindSlots(&slots[0], &slots[1], pShader, kind, name);
}
void FindSlots(SlotPair* pSlots, const nn::gfx::Shader* pShader, s32 kind, std::string_view name) {
    FindSlots(&pSlots->vertex, &pSlots->pixel, pShader, kind, name);
}

// The names end with a number
void FindNumberedSlots(SlotPair* pSlots, s32 count, const nn::gfx::Shader* pShader, s32 kind, const char* pPrefix) {
    for (s32 i = 0; i < count; ++i) {
        char name[0x40];
        std::snprintf(name, sizeof(name), "%s%d", pPrefix, i);
        FindSlots(&pSlots[i], pShader, kind, name);
    }
}

// A buffer of both shaders: constant or storage
void FindBufferSlots(BufferSlots* pSlots, const nn::gfx::Shader* pShader, std::string_view name) {
    for (const s32 kind : {SlotKind_ConstantBuffer, SlotKind_StorageBuffer}) {
        FindSlots(&pSlots->vertexSlot, &pSlots->fragmentSlot, pShader, kind, name);
        if (pSlots->vertexSlot < 0 && pSlots->fragmentSlot < 0) continue;
        pSlots->kind = static_cast<BufferKind>(kind);
        return;
    }
}

// A buffer of the vertex shader
void FindVertexBufferSlot(VertexBufferSlot* pSlot, const nn::gfx::Shader* pShader, std::string_view name) {
    for (const s32 kind : {SlotKind_ConstantBuffer, SlotKind_StorageBuffer}) {
        pSlot->vertexSlot = FindShaderSlot(pShader, nn::gfx::ShaderStage_Vertex, kind, name);
        if (pSlot->vertexSlot < 0) continue;
        pSlot->kind = static_cast<BufferKind>(kind);
        return;
    }
}

// The set's and the emitter's buffers (f_801a28b0)
void FindEmitterBufferSlots(VariationRecord* pVariation) {
    const nn::gfx::Shader* pShader = pVariation->pShader;
    FindBufferSlots(&pVariation->esetOwnerBlock, pShader, "NnVfx3EmitterSetResourceChannel");
    FindBufferSlots(&pVariation->esetBlock, pShader, "NnVfx3EmitterSetInstanceChannel");
    FindBufferSlots(&pVariation->emitterOwnerBlock, pShader, "NnVfx3EmitterResourceChannel");
    FindBufferSlots(&pVariation->emitterBlock, pShader, "NnVfx3EmitterInstanceChannel");
    FindBufferSlots(&pVariation->emitterBlock4f0, pShader, "NnVfx3EmitterInstanceNativeChannel");
}

void FindShaderSlots(VariationRecord* pVariation) {
    FindEmitterBufferSlots(pVariation);
    FindSlots(pVariation->viewSlots, pVariation->pShader, SlotKind_ConstantBuffer, "NnVfx3ViewParam");
}

void FindCustomShaderSlots(VariationRecord* pVariation) {
    const nn::gfx::Shader* pShader = pVariation->pShader;
    FindNumberedSlots(pVariation->customTextureSlots, VariationRecord::CustomTextureCount, pShader, SlotKind_Sampler,
                      "NnVfx3SamplerCustomShaderTexture");
    FindNumberedSlots(pVariation->customConstantBufferSlots, VariationRecord::CustomBufferCount, pShader,
                      SlotKind_ConstantBuffer, "NnVfx3CustomShaderConstantBuffer");
    FindNumberedSlots(pVariation->customStorageBufferSlots, VariationRecord::CustomBufferCount, pShader,
                      SlotKind_StorageBuffer, "NnVfx3CustomShaderUnorderedAccessBuffer");
}

void ClearBlocks(VariationRecord* pVariation) {
    for (BufferSlots* pSlots : {&pVariation->esetOwnerBlock, &pVariation->esetBlock, &pVariation->emitterOwnerBlock,
                                &pVariation->emitterBlock, &pVariation->emitterBlock4f0, &pVariation->emitterBlock288}) {
        pSlots->kind = BufferKind_None;
    }
}

// f_8087fec0's modules: one for each of the renderer's names that is a draw module. The data and the owner must be set
bool InitDrawModules(RendererResource& resource, ResourceArray<DrawModuleResource*>* pModules, const RendererData& data,
                     const RendererResourceInitInfo& info) {
    s32 moduleCount = 0;
    for (s32 i = 0; i < data.modules.count; ++i) moduleCount += info.pFactory->IsDrawModule(data.modules[i]);
    if (!InitArray(pModules, *info.pContext->GetHostHeap(), moduleCount, alignof(DrawModuleResource*))) return false;

    const DrawModuleInitInfo moduleInfo{info.pContext, info.pGpuInfo, info.pOwner, &resource, info.unk20};
    s32 moduleIndex = 0;
    for (s32 i = 0; i < data.modules.count; ++i) {
        const char* pName = data.modules[i];
        if (!info.pFactory->IsDrawModule(pName)) continue;
        DrawModuleResource* pModule =
            info.pFactory->CreateDrawModule(info.pContext, pName, info.pGpuInfo, "RendererModuleResourceBase");
        pModules->pItems[moduleIndex] = pModule;
        if (pModule == nullptr || !pModule->Init(pName, moduleInfo)) return false;
        ++moduleIndex;
    }
    return true;
}

// f_8087fa20's modules
void FinalizeDrawModules(RendererResource& resource, ResourceArray<DrawModuleResource*>* pModules,
                         const RendererFinalizeInfo& info) {
    Heap& heap = *info.pContext->GetHostHeap();
    if (pModules->isSetUp != 1) return;
    const DrawModuleFinalizeInfo moduleInfo{info.pContext, &resource, info.userData};
    for (s32 i = 0; i < pModules->count; ++i) {
        DrawModuleResource* pModule = pModules->pItems[i];
        if (pModule == nullptr) continue;
        pModule->Finalize(moduleInfo);
        heap.Free(pModule);
    }
    if (pModules->pItems != nullptr) heap.Free(pModules->pItems);
    *pModules = {};
}

// The variations' indexes by the number in their names
void InitVariationIndexes(s8 (&indexes)[ShaderResourceBase::MaxVariations], const RendererData& data) {
    std::fill(std::begin(indexes), std::end(indexes), static_cast<s8>(-1));
    for (s32 i = 0; i < data.variations.count; ++i) {
        const char* pNumber = data.variations.ppNames[i] + 1;   // after the "_"
        indexes[std::strtoul(pNumber, nullptr, 10)] = static_cast<s8>(i);
    }
}

bool InitBlendState(RendererResource& resource, RenderStates* pStates, const RendererResourceInitInfo& info) {
    constexpr u64 BlendStateAlignment = 0x10;
    const u8* pIsBlendEnabled = nullptr;
    const s32* pBlendType = nullptr;
    const FindResult blendEnabled = resource.FindBool(&pIsBlendEnabled, "RenderSettings/IsBlendEnabled");
    const FindResult blendType = resource.FindInt(&pBlendType, "RenderSettings/BlendType");
    if (blendEnabled != FindResult::Found || blendType != FindResult::Found) return false;

    nn::gfx::BlendTargetStateInfo targetInfo;
    if (*pIsBlendEnabled) {
        targetInfo.flags |= nn::gfx::BlendTargetStateInfo::Flag_Blend;
        SetBlendType(&targetInfo, static_cast<u32>(*pBlendType));
    }
    nn::gfx::BlendStateInfo blendInfo;
    blendInfo.targetCount = 1;
    blendInfo.pTargets = &targetInfo;
    const u64 memorySize = blendInfo.CalcMemorySize();
    pStates->pBlendStateMemory = info.pContext->GetHostHeap()->Allocate(memorySize, BlendStateAlignment);
    pStates->blendState.SetMemory(pStates->pBlendStateMemory, memorySize);
    nn::gfx::InitializeState(&pStates->blendState, info.pContext->pDevice, blendInfo);
    return true;
}

// The depth, blend and rasterizer states from the renderer's values. False: a value is missing
bool InitRenderStates(RendererResource& resource, RenderStates* pStates, const RendererResourceInitInfo& info) {
    const nn::gfx::Device* pDevice = info.pContext->pDevice;
    const u8* pIsTestEnabled = nullptr;
    const s32* pTestType = nullptr;
    const u8* pIsWriteEnabled = nullptr;
    const FindResult testEnabled = resource.FindBool(&pIsTestEnabled, "RenderSettings/IsZBufferTestEnabled");
    const FindResult testType = resource.FindInt(&pTestType, "RenderSettings/ZBufferTestPassType");
    const FindResult writeEnabled = resource.FindBool(&pIsWriteEnabled, "RenderSettings/IsZBufferWriteEnabled");
    if (testEnabled != FindResult::Found || testType != FindResult::Found || writeEnabled != FindResult::Found) {
        return false;
    }
    nn::gfx::DepthStencilStateInfo depthInfo;
    if (*pIsTestEnabled) depthInfo.flags |= nn::gfx::DepthStencilStateInfo::Flag_DepthTest;
    if (*pIsWriteEnabled) depthInfo.flags |= nn::gfx::DepthStencilStateInfo::Flag_DepthWrite;
    depthInfo.compareFunction = ToCompareFunction(static_cast<u32>(*pTestType));
    nn::gfx::InitializeState(&pStates->depthStencilState, pDevice, depthInfo);

    if (!InitBlendState(resource, pStates, info)) return false;

    const s32* pDisplaySurfaceType = nullptr;
    if (resource.FindInt(&pDisplaySurfaceType, "DisplaySurfaceType/DisplaySurfaceType") != FindResult::Found) {
        return false;
    }
    nn::gfx::RasterizerStateInfo rasterizerInfo;
    rasterizerInfo.cullMode = ToCullMode(*pDisplaySurfaceType);
    rasterizerInfo.flags |= nn::gfx::RasterizerStateInfo::Flag_Scissor;
    nn::gfx::InitializeState(&pStates->rasterizerState, pDevice, rasterizerInfo);
    return true;
}

// What the mesh's vertices look like for the variation's shader
bool InitVertexInput(VariationRecord& variation, Primitive& primitive, const RendererResourceInitInfo& info) {
    constexpr u64 VertexBufferInfoAlignment = 4;
    constexpr u64 VertexStateAlignment = 8;
    Allocator& allocator = *info.pContext->GetHostHeap();
    const s32 bufferCount = primitive.GetVertexBufferCount();
    if (!InitArray(&variation.vertexBuffers, allocator, bufferCount, VertexBufferInfoAlignment)) return false;
    const s32 attributeCount = primitive.GetVertexAttributeCount(variation.pShader);
    if (!InitArray(&variation.vertexAttributes, allocator, attributeCount,
                   alignof(nn::gfx::VertexAttributeStateInfo))) {
        return false;
    }
    primitive.GetVertexInput(variation.vertexAttributes.pItems, variation.vertexAttributes.count,
                             variation.vertexBuffers.pItems, variation.vertexBuffers.count, variation.pShader);

    nn::gfx::VertexStateInfo stateInfo;
    stateInfo.attributeCount = static_cast<u16>(variation.vertexAttributes.count);
    stateInfo.bufferCount = static_cast<u16>(variation.vertexBuffers.count);
    stateInfo.pAttributes = variation.vertexAttributes.pItems;
    stateInfo.pBuffers = variation.vertexBuffers.pItems;
    const u64 memorySize = stateInfo.CalcMemorySize();
    if (memorySize != 0) {
        void* pMemory = allocator.Allocate(memorySize, VertexStateAlignment);
        variation.pVertexStateMemory = pMemory;
        variation.vertexStateMemorySize = memorySize;
        variation.vertexState.SetMemory(pMemory, memorySize);
    }
    nn::gfx::InitializeState(&variation.vertexState, info.pContext->pDevice, stateInfo, nullptr);
    return true;
}

// The first mesh of the renderer's file: its number, then the owner's set's file's mesh of it. Null: none
Primitive* FindFirstMesh(const RendererData& data, const EmitterOwner& owner) {
    if (data.meshes.count <= 0) return nullptr;
    const s32 meshIndex = data.meshes.Find(data.meshes.ppNames[0]);
    const u64 meshId = ParseNumber(data.meshes.GetValue<const char*>(meshIndex));
    return FindPrimitive(owner, meshId);
}

template <typename T>
void FreeArray(Heap& heap, ResourceArray<T>* pArray) {
    if (pArray->isSetUp != 1) return;
    if (pArray->pItems != nullptr) heap.Free(pArray->pItems);
    *pArray = {};
}

}  // namespace

s32 NameTable::Find(std::string_view name) const {
    const u64 hash = CalcNameHash(name);
    const u64* pEnd = pHashes + std::max(count, 0);
    const u64* pFound = std::find(pHashes, pEnd, hash);
    if (pFound == pEnd) return -1;
    const s32 index = static_cast<s32>(pFound - pHashes);
    return name == ppNames[index] ? index : -1;
}

bool ParticleResource::Init(const RendererData& data, const RendererResourceInitInfo& info) {
    InitBase(data, info);
    if (!InitStates(&states, info)) return false;
    if (data.variations.count > 0 && !InitVariations(data, info)) return false;
    if (!ShareTextures(data, info)) return false;
    FindValues();
    initialRotationId = CalcChannelId(info, "ParticleRotation/ParticleInitialRotation");
    scaleId = CalcChannelId(info, "ParticleScale/ParticleScale");

    const u8* pIsRenderingEnabled = nullptr;
    if (FindBool(&pIsRenderingEnabled, "ParticleRenderingEnabled/IsParticleRenderingEnabled") != FindResult::Found) {
        return false;
    }
    isEnabledKnown = 1;
    isDisabled = *pIsRenderingEnabled ^ 1;
    return true;
}

void ShaderResourceBase::InitBase(const RendererData& data, const RendererResourceInitInfo& info) {
    constexpr s32 DefaultDrawPass = -1;
    InitModules(data, info);   // the engine does not look at the result

    const s32* pDrawPass = nullptr;
    if (FindInt(&pDrawPass, "DrawPass/DrawPass") != FindResult::Found) return;
    drawPass = pDrawPass != nullptr ? *pDrawPass : DefaultDrawPass;

    const s32* pDisplaySurfaceType = nullptr;
    if (FindInt(&pDisplaySurfaceType, "DisplaySurfaceType/DisplaySurfaceType") != FindResult::Found) return;
    if (pDisplaySurfaceType != nullptr) displaySurfaceType = *pDisplaySurfaceType;
}

bool ShaderResourceBase::InitModules(const RendererData& data, const RendererResourceInitInfo& info) {
    InitVariationIndexes(variationIndex, data);
    pData = &data;
    pOwner = info.pOwner;
    return InitDrawModules(*this, &modules, data, info);
}

bool ShaderResourceBase::InitStates(RenderStates* pStates, const RendererResourceInitInfo& info) {
    return InitRenderStates(*this, pStates, info);
}

bool ShaderResourceBase::InitBlendState(RenderStates* pStates, const RendererResourceInitInfo& info) {
    return nn::vfx::InitBlendState(*this, pStates, info);
}

bool ShaderResourceBase::InitVariationArray(const RendererData& data, const RendererResourceInitInfo& info) {
    const s32 count = data.variations.count;
    if (!InitArray(&variations, *info.pContext->GetHostHeap(), count, alignof(VariationRecord))) return false;
    for (s32 i = 0; i < count; ++i) ClearBlocks(&variations.pItems[i]);
    return true;
}

bool ShaderResourceBase::InitVariation(s32 index, const RendererData& data, const RendererResourceInitInfo& info,
                                       u64* pViewBlockAlignment) {
    VariationRecord& variation = variations.pItems[index];
    const EmitterOwner* pShaderOwner = GetOwner();
    const s32 keyIndex = data.variations.Find(data.variations.ppNames[index]);
    variation.pShader = keyIndex >= 0 ? FindDrawShader(*pShaderOwner, data.variations.GetValue<u64>(keyIndex)) : nullptr;
    if (variation.pShader == nullptr) return true;

    FindSlots(variation.frameBufferSlots, variation.pShader, SlotKind_Sampler, "NnVfx3SamplerFrameBufferTexture");
    FindSlots(variation.depthBufferSlots, variation.pShader, SlotKind_Sampler, "NnVfx3SamplerDepthBufferTexture");
    FindSlots(variation.curlNoiseSlots, variation.pShader, SlotKind_Sampler, "NnVfx3SamplerCurlNoiseTexture");
    if (!InitTextures(variation, data, info)) return false;
    FindShaderSlots(&variation);
    *pViewBlockAlignment = GetGpuBufferAlignment(info.pContext->pDevice, OwnerBufferUsage);   // f_812bd030
    FindCustomShaderSlots(&variation);
    return true;
}

bool ParticleResource::InitVariations(const RendererData& data, const RendererResourceInitInfo& info) {
    Allocator& allocator = *info.pContext->GetHostHeap();
    const s32 count = data.variations.count;
    if (!InitVariationArray(data, info)) return false;
    if (!InitArray(&particleBlocks, allocator, count, alignof(VertexBufferSlot))) return false;
    for (s32 i = 0; i < count; ++i) particleBlocks.pItems[i].kind = BufferKind_None;

    for (s32 i = 0; i < count; ++i) {
        VariationRecord& variation = variations.pItems[i];
        if (!InitVariation(i, data, info, &viewBlockAlignment)) return false;
        if (variation.pShader == nullptr) continue;
        FindBufferSlots(&variation.emitterBlock288, variation.pShader, "NnVfx3ParticleChannel");
        FindVertexBufferSlot(&particleBlocks.pItems[i], variation.pShader, "NnVfx3ParticleContext");

        if (data.meshes.count <= 0) continue;
        pPrimitive = FindFirstMesh(data, *GetOwner());
        if (pPrimitive != nullptr && !InitVertexInput(variation, info)) return false;
    }
    return true;
}

bool ShaderResourceBase::InitTextures(VariationRecord& variation, const RendererData& data,
                                    const RendererResourceInitInfo& info) {
    Allocator& allocator = *info.pContext->GetHostHeap();
    const NameTable& table = data.textures;
    if (!InitArray(&variation.textures, allocator, table.count, alignof(TextureListEntry))) return false;
    if (!InitArray(&variation.textureSlots, allocator, table.count, alignof(SlotPair))) return false;

    for (s32 i = 0; i < table.count; ++i) {
        const std::string_view name = table.ppNames[i];
        TextureListEntry& entry = variation.textures.pItems[i];
        const u64 textureId = ParseNumber(table.GetValue<const char*>(table.Find(name)));
        entry.pTexture = FindTexture(*GetOwner(), textureId);
        FindSlots(&variation.textureSlots.pItems[i], variation.pShader, SlotKind_Sampler, name);

        // The sampler's settings
        const char* pShortName = table.ppNames[i] + SamplerPrefix.size();
        const auto findSetting = [&](const s32** ppOut, const char* pFormat) {
            char path[0x100] = {};
            std::snprintf(path, sizeof(path), pFormat, pShortName);
            return FindInt(ppOut, path) == FindResult::Found;
        };
        nn::gfx::SamplerInfo& sampler = entry.samplerInfo;
        sampler.SetDefault();
        const s32* pSetting = nullptr;
        if (!findSetting(&pSetting, "%s/WrapTypeU")) return false;
        sampler.addressU = ToAddressMode(static_cast<u32>(*pSetting));
        if (!findSetting(&pSetting, "%s/WrapTypeV")) return false;
        sampler.addressV = ToAddressMode(static_cast<u32>(*pSetting));
        if (!findSetting(&pSetting, "%s/WrapTypeW")) return false;
        sampler.addressW = ToAddressMode(static_cast<u32>(*pSetting));
        if (!findSetting(&pSetting, "%s/FilterType")) return false;
        sampler.filterMode = ToFilterMode(*pSetting);
    }
    return true;
}

bool ParticleResource::InitVertexInput(VariationRecord& variation, const RendererResourceInitInfo& info) {
    return nn::vfx::InitVertexInput(variation, *pPrimitive, info);
}

// Looks elsewhere for the textures that the file does not have, and gives the first variation's textures to the others
bool ShaderResourceBase::ShareTextures(const RendererData& data, const RendererResourceInitInfo& info) {
    if (variations.isSetUp != 1 || variations.count == 0) return true;
    const VariationRecord& first = variations.pItems[0];
    if (first.textures.isSetUp != 1) return true;
    const NameTable& table = data.textures;

    for (s32 i = 0; i < table.count; ++i) {
        TextureListEntry& entry = first.textures.pItems[i];
        const u64 textureId = ParseNumber(table.GetValue<const char*>(table.Find(table.ppNames[i])));
        if (entry.pTexture == nullptr) {
            if (const TextureFallbackFunction pFallback = info.pContext->pTextureFallback) {
                const TextureResource* pTexture = nullptr;
                engine::CallCode<void>("vfx_texture_fallback", pFallback, &pTexture, textureId, info.unk20);
                entry.pTexture = pTexture;
                if (pTexture != nullptr) entry.isFallback = 1;
            }
            if (entry.pTexture == nullptr) return false;
        }
        for (s32 other = 1; other < data.variations.count; ++other) {
            VariationRecord& variation = variations.pItems[other];
            if (variation.textures.isSetUp != 1) continue;
            variation.textures.pItems[i].pTexture = entry.pTexture;
            variation.textures.pItems[i].isFallback = entry.isFallback;
        }
    }
    return true;
}

void ShaderResourceBase::RegisterVariationTextureViews() {
    for (s32 v = 0; v < variations.count; ++v) {
        ResourceArray<TextureListEntry>& textures = variations.pItems[v].textures;
        for (s32 i = 0; i < textures.count; ++i) {
            TextureListEntry& entry = textures.pItems[i];
            if (entry.pTexture != nullptr) entry.texture = TextureSlotRef(*const_cast<TextureResource*>(entry.pTexture));
        }
    }
}

void ShaderResourceBase::RegisterVariationSamplers(const void* pRegister, u64 userData) {
    for (s32 v = 0; v < variations.count; ++v) {
        ResourceArray<TextureListEntry>& textures = variations.pItems[v].textures;
        for (s32 i = 0; i < textures.count; ++i) {
            TextureListEntry& entry = textures.pItems[i];
            engine::CallCode<void>("vfx_sampler_register", pRegister, &entry.sampler, &entry.samplerInfo, userData);
        }
    }
}

void ParticleResource::FindValues() {
    // Leaves the pointer as it is when the value has another type
    const auto find = [this](auto** ppOut, auto finder, std::string_view name) {
        std::remove_reference_t<decltype(*ppOut)> pValue = nullptr;
        const FindResult result = (this->*finder)(&pValue, name);
        if (result == FindResult::Found) *ppOut = pValue;
        if (result == FindResult::NotFound) *ppOut = nullptr;
    };
    find(&pShapeType, &ValueSource::FindInt, "ParticleSettings/ParticleShapeType");
    find(&pRepeatCount, &ValueSource::FindInt, "LoopInRange/RepeatCount");
    find(&pSortType, &ValueSource::FindInt, "ParticleSortType/ParticleSortType");
    find(&pIsEnabled, &ValueSource::FindBool, "ParticleRenderingEnabled/IsParticleRenderingEnabled");
    find(&pInitialRotation, &ValueSource::FindFloat3, "ParticleRotation/ParticleInitialRotation");
    find(&pScale, &ValueSource::FindFloat3, "ParticleScaleBasic/ParticleScaleBaseValue");
    find(&pScaleRandomness, &ValueSource::FindFloat3, "ParticleScaleBasic/ParticleScaleRandomness");
}

// f_81297a40's common part and f_8087fa20
void ShaderResourceBase::FinalizeBase(RenderStates* pStates, const RendererFinalizeInfo& info) {
    Heap& heap = *info.pContext->GetHostHeap();
    // The textures from elsewhere go back (the first variation's: the others have the same)
    if (variations.isSetUp == 1 && variations.count != 0 && pData != nullptr) {
        const VariationRecord& first = variations.pItems[0];
        const NameTable& table = pData->textures;
        if (first.textures.isSetUp == 1) {
            for (s32 i = 0; i < table.count; ++i) {
                if (first.textures.pItems[i].isFallback != 1) continue;
                const TextureReleaseFunction pRelease = info.pContext->pTextureRelease;
                if (pRelease == nullptr) continue;
                const u64 textureId = ParseNumber(table.GetValue<const char*>(table.Find(table.ppNames[i])));
                engine::CallCode<void>("vfx_texture_release", pRelease, textureId, info.userData);
            }
        }
    }
    if (pStates->pBlendStateMemory != nullptr) {
        heap.Free(pStates->pBlendStateMemory);
        pStates->pBlendStateMemory = nullptr;
    }
    if (variations.isSetUp == 1) {
        for (s32 i = 0; i < variations.count; ++i) {
            VariationRecord& variation = variations.pItems[i];
            for (auto* pArray : {reinterpret_cast<ResourceArray<u8>*>(&variation.textures),
                                 reinterpret_cast<ResourceArray<u8>*>(&variation.textureSlots)}) {
                if (pArray->isSetUp != 1) continue;
                if (pArray->pItems != nullptr) heap.Free(pArray->pItems);
                *pArray = {};
            }
            if (variation.vertexStateMemorySize != 0) {
                heap.Free(variation.pVertexStateMemory);
                variation.pVertexStateMemory = nullptr;
                variation.vertexStateMemorySize = 0;
                variation.vertexState.SetMemory(nullptr, 0);
            }
            variation.pShader = nullptr;
        }
        if (variations.pItems != nullptr) heap.Free(variations.pItems);
        variations = {};
    }
    FinalizeModules(info);
}

void ShaderResourceBase::FinalizeModules(const RendererFinalizeInfo& info) {
    FinalizeDrawModules(*this, &modules, info);
    pData = nullptr;
    pOwner = nullptr;
}

bool MeshResource::InitMesh(const RendererData& data, const RendererResourceInitInfo& info) {
    // The base's (f_8087fec0): the engine does not look at its result
    InitVariationIndexes(variationIndex, data);
    pData = &data;
    pOwner = info.pOwner;
    InitDrawModules(*this, &modules, data, info);
    if (!InitRenderStates(*this, &states, info)) return false;

    Allocator& allocator = *info.pContext->GetHostHeap();
    const s32 count = data.variations.count;
    if (count > 0) {
        if (!InitArray(&variations, allocator, count, alignof(VariationRecord))) return false;
        for (s32 i = 0; i < count; ++i) ClearBlocks(&variations.pItems[i]);
        if (!InitArray(&particleBlocks, allocator, count, alignof(VertexBufferSlot))) return false;
        for (s32 i = 0; i < count; ++i) particleBlocks.pItems[i].kind = BufferKind_None;
    }
    for (s32 i = 0; i < count; ++i) {
        // f_808814e0: the shader of the variation's key; no textures and no view block
        VariationRecord& variation = variations.pItems[i];
        const s32 keyIndex = data.variations.Find(data.variations.ppNames[i]);
        variation.pShader = keyIndex >= 0 ? FindDrawShader(*pOwner, data.variations.GetValue<u64>(keyIndex)) : nullptr;
        if (variation.pShader == nullptr) continue;
        FindEmitterBufferSlots(&variation);
        FindCustomShaderSlots(&variation);
        FindBufferSlots(&variation.emitterBlock288, variation.pShader, "NnVfx3ParticleChannel");
        FindVertexBufferSlot(&particleBlocks.pItems[i], variation.pShader, "NnVfx3ParticleContext");
        if (data.meshes.count <= 0) continue;
        pPrimitive = FindFirstMesh(data, *pOwner);
        if (pPrimitive != nullptr && !InitVertexInput(variation, *pPrimitive, info)) return false;
    }
    FindInt(&pDrawPass, "DrawPass/DrawPass");
    SetSetUp(true);
    return true;
}

void MeshResource::FinalizeMesh(const RendererFinalizeInfo& info) {
    SetSetUp(false);
    Heap& heap = *info.pContext->GetHostHeap();
    if (states.pBlendStateMemory != nullptr) {
        heap.Free(states.pBlendStateMemory);
        states.pBlendStateMemory = nullptr;
    }
    if (variations.isSetUp == 1) {
        for (s32 i = 0; i < variations.count; ++i) {
            VariationRecord& variation = variations.pItems[i];
            FreeArray(heap, &variation.textures);
            FreeArray(heap, &variation.textureSlots);
            if (variation.vertexStateMemorySize != 0) {
                heap.Free(variation.pVertexStateMemory);
                variation.pVertexStateMemory = nullptr;
                variation.vertexStateMemorySize = 0;
                variation.vertexState.SetMemory(nullptr, 0);
            }
            FreeArray(heap, &variation.vertexBuffers);
            FreeArray(heap, &variation.vertexAttributes);
            variation.pShader = nullptr;
        }
        FreeArray(heap, &variations);
    }
    FreeArray(heap, &particleBlocks);
    FinalizeDrawModules(*this, &modules, info);
    pData = nullptr;
    pOwner = nullptr;
}

// Of "emitter/renderer/channel"
u64 ShaderResourceBase::CalcChannelId(const RendererResourceInitInfo& info, std::string_view channel) const {
    std::string path(info.pOwner->pName, info.pOwner->nameLength);
    path.append("/").append(GetName()).append("/").append(channel);
    return CalcNameHash(path);
}

}  // namespace nn::vfx
