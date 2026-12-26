#include <algorithm>
#include <charconv>
#include <iterator>
#include <new>
#include <string_view>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_ModelShaderSet.h"
#include "nn/gfx/gfx_StateInfo.h"

// The programs of a shape: one for each pass slot, chosen by the options its material and geometry give
namespace gsys {

namespace {

constexpr s32 Alignment = 8;
constexpr s32 AttributeLimit = ShapeVertexInput::AttributeMax;

constexpr ShapeOptionText Text(std::string_view text) { return {text.data(), text.size()}; }

constexpr ShapeOptionText AssignTypeOption = Text("gsys_assign_type");
constexpr ShapeOptionText WeightOption = Text("gsys_weight");
constexpr ShapeOptionText IndexStreamFormatOption = Text("gsys_index_stream_format");
constexpr ShapeOptionText MeshletProcessOption = Text("gsys_meshlet_process_type");
constexpr ShapeOptionText MeshletPassthrough = Text("gsys_meshlet_process_type_passthrough");
constexpr ShapeOptionText MeshletUsePrepass = Text("gsys_meshlet_process_type_use_prepass");
constexpr ShapeOptionText MeshletAttributeOptions[] = {
    Text("gsys_meshlet_vertex_attribute_bitmask_0"),
    Text("gsys_meshlet_vertex_attribute_bitmask_1"),
    Text("gsys_meshlet_vertex_attribute_bitmask_2"),
};
/// By MaterialPassShading::assignType
constexpr ShapeOptionText AssignTypes[] = {
    Text("gsys_assign_material"),
    Text("gsys_assign_zonly"),
    Text("gsys_assign_zprepass"),
    Text("gsys_assign_gbuffer"),
    Text("gsys_assign_depth_silhouette"),
    Text("gsys_assign_dilate"),
    Text("gsys_assign_reflection"),
    Text("gsys_assign_cubemap"),
    Text("gsys_assign_depthshadow"),
    Text("gsys_assign_xlu_zprepass"),
    Text("gsys_assign_visualize"),
    Text("gsys_assign_user0"),
    Text("gsys_assign_user1"),
    Text("gsys_assign_user2"),
    Text("gsys_assign_user3"),
    Text("gsys_assign_dynamic0"),
    Text("gsys_assign_dynamic1"),
    Text("gsys_assign_dynamic2"),
    Text("gsys_assign_dynamic3"),
    Text("gsys_assign_dynamic4"),
    Text("gsys_assign_dynamic5"),
    Text("gsys_assign_dynamic6"),
    Text("gsys_assign_dynamic7"),
};

/// A byte as a choice's text
struct NumberText {
    char text[3];
    u8 length;

    explicit NumberText(u8 number) { length = static_cast<u8>(std::to_chars(text, std::end(text), number).ptr - text); }
    operator ShapeOptionText() const { return {text, length}; }
};

s32 FindIndex(const nn::util::ResDic* pDic, const ShapeOptionText& name) {
    return pDic != nullptr ? pDic->FindIndex(name.pText, static_cast<u32>(name.length)) : nn::util::ResDic::Npos;
}

/// The choice in the selector's key, when the shading model has the option and the option the choice
void WriteOption(nn::g3d::ShaderSelector& selector, const ShapeOptionText& name, const ShapeOptionText& choice) {
    const nn::g3d::ResShadingModelData& model = *selector.pModelObj->pModel;
    const s32 option = FindIndex(model.pDynamicOptionDic, name);
    if (option == nn::util::ResDic::Npos) return;
    const s32 index = FindIndex(model.pDynamicOptions[option].pChoices, choice);
    if (index != nn::util::ResDic::Npos) selector.WriteDynamicKey(option, index);
}

/// The set's program for the options: the observer's, then what the shape and the pass say
nn::g3d::ResShaderProgram* ChooseProgram(ModelShaderSet& set, const ShapeOptionList& options, const ShapeResource& shape, s8 assignType) {
    const nn::g3d::ResShape& file = *shape.pFile;
    nn::g3d::ShaderSelector& selector = set.selector;
    selector.ResetDynamicKey();
    for (s32 i = 0; i < options.count; ++i) WriteOption(selector, options.names[i], options.choices[i]);
    WriteOption(selector, WeightOption, NumberText(file.vertexSkinCount));
    WriteOption(selector, AssignTypeOption, AssignTypes[assignType]);
    if (set.meshletProcess == MeshletProcess::None) {
        const nn::gfx::IndexFormat format = file.pMeshArray->indexFormat;
        WriteOption(selector, IndexStreamFormatOption, NumberText(static_cast<u8>(format <= nn::gfx::IndexFormat_Uint32 ? format + 1 : 0)));
    } else if (set.meshletProcess == MeshletProcess::Passthrough) {
        WriteOption(selector, MeshletProcessOption, MeshletPassthrough);
    } else if (set.meshletProcess == MeshletProcess::UsePrepass) {
        WriteOption(selector, MeshletProcessOption, MeshletUsePrepass);
    }
    if (set.meshletProcess >= MeshletProcess::Passthrough && set.meshletProcess <= MeshletProcess::UsePrepass) {
        for (usize i = 0; i < std::size(MeshletAttributeOptions); ++i) {
            WriteOption(selector, MeshletAttributeOptions[i], NumberText(shape.meshletAttributeBits[i]));
        }
    }

    auto* pTable = static_cast<DrawProgramTable*>(selector.pModelObj->pModel->pUserPtr);
    const auto* pDevice = static_cast<const nn::gfx::Device*>(agl::s_pRenderManager->pDevice);
    if (pTable != nullptr) nn::os::LockMutex(&pTable->mutex);
    selector.UpdateProgram(pDevice);
    if (pTable != nullptr) nn::os::UnlockMutex(&pTable->mutex);
    return selector.pProgram;
}

/// The program as it is drawn: the shading model's, else one made on the scratch's heap (null without that heap)
DrawProgram* GetDrawProgram(const nn::g3d::ResShaderProgram& program) {
    const nn::g3d::ResShadingModelData& model = *program.pModel;
    auto* pTable = static_cast<DrawProgramTable*>(model.pUserPtr);
    DrawProgram* pDraw = pTable != nullptr ? pTable->ppPrograms[&program - model.pPrograms] : nullptr;
    if (pDraw == nullptr) {
        auto* pHeap = static_cast<sead::Heap*>(agl::s_pScratchHeap->pDebugHeap);
        if (pHeap == nullptr) return nullptr;
        pDraw = new (agl::detail::AllocHeapMemory(pHeap, sizeof(DrawProgram), Alignment)) DrawProgram;
        const SetupAllocContext context = {.pVtable = engine::pSetupAllocContextVtable,
                                           .pAllocator = pHeap,
                                           .pGpuHeap = pHeap,
                                           .pDebugHeap = agl::s_pScratchHeap->pDebugHeap};
        pDraw->SetupLocations(program, nullptr, 0, context);
    }
    if (pTable != nullptr) nn::os::LockMutex(&pTable->mutex);
    pDraw->SetProgram(program);
    if (pTable != nullptr) nn::os::UnlockMutex(&pTable->mutex);
    return pDraw;
}

void EmptyVertexInputs(ShapeResource& shape) {
    for (s32 i = 0; i < shape.vertexInputCount; ++i) {
        ShapeVertexInput& input = *shape.ppVertexInputs[i];
        input.programAttributeCount = 0;
        input.attributeCount = 0;
        input.state.isMade = 0;
    }
    shape.vertexInputCount = 0;
}

/// The shape's vertex inputs, in one allocation with the memory of their states behind them
void SetupVertexInputs(ShapeResource& shape, const MaterialResource& material, sead::Heap* pHeap) {
    constexpr s32 Max = 32;
    const s32 count = std::max<s32>(material.vertexInputCount, 1);
    const nn::g3d::ResShadingModelData* models[Max] = {};
    ShapeVertexInput empty;
    u64 size = static_cast<u64>(count) * sizeof(ShapeVertexInput);
    u32 set = 0;
    for (s32 i = 0; i < count; ++i) {
        if (set < material.shadingModelCount) {
            while (material.ppShadingModels[set]->index != i) ++set;
            models[i] = material.ppShadingModels[set++]->buffers.pShadingModel;
        }
        empty.Construct(models[i] != nullptr ? models[i]->attributeCount : AttributeLimit);
        size += nn::util::AlignUp<u64>(empty.stateSize, Alignment);
    }
    if (size > shape.vertexInputMemorySize) {
        if (shape.pVertexInputMemory != nullptr) {
            engine::heap_delete(shape.pVertexInputMemory, 1);   // (the size that the game gives: a byte array's)
            shape.listFlags = shape.listFlags | ShapeListFlag::VertexInputsMoved;
        }
        shape.pVertexInputMemory = agl::detail::AllocHeapMemory(pHeap, size, Alignment);
        shape.vertexInputMemorySize = static_cast<u16>(size);
    }

    auto* pInputs = static_cast<ShapeVertexInput*>(shape.pVertexInputMemory);
    auto state = reinterpret_cast<uintptr_t>(pInputs + count);
    for (s32 i = 0; i < count; ++i) {
        ShapeVertexInput& input = pInputs[i];
        input.state = {};
        input.Construct(models[i] != nullptr ? models[i]->attributeCount : AttributeLimit);
        const u16 stateSize = input.stateSize;
        if (stateSize != 0) {
            state = nn::util::AlignUp<uintptr_t>(state, Alignment);
            input.state.pStreams = reinterpret_cast<const nn::gfx::VertexStreamState*>(state);
            input.state.memorySize = stateSize;
            input.stateSizeLimit = stateSize;
        }
        if (models[i] != nullptr) input.Setup(material.pRenderInfos, shape.pFile, models[i], nullptr);
        if (shape.vertexInputCount < shape.vertexInputLimit) shape.ppVertexInputs[shape.vertexInputCount++] = &input;
        state += stateSize;
    }
}

/// The material's textures that the slot's program reads: an earlier slot's when they are the same
void SetupTextures(ShapeResource& shape, s32 slot, const MaterialResource& material, const nn::g3d::ResShaderProgram& program, sead::Heap* pHeap) {
    ShapeProgramSlot& programSlot = shape.slots[slot];
    ProgramTextures textures;
    textures.Setup(material.pRenderInfos, program.pModel, &program);
    if (slot != ShapeResource::NoVertexListSlot) {
        shape.passTextures |= static_cast<const DrawProgram*>(programSlot.pProgramObject)->pTextures->mask;
    }
    const bool isOwner = NN_UTIL_HAS_ANY(programSlot.flags, ShapeSlotFlag::OwnsTextures);
    if (!isOwner) {
        for (s32 other = 0; other < slot; ++other) {
            const auto* pOther = static_cast<const ProgramTextures*>(shape.slots[other].pTextures);
            if (pOther == nullptr || !textures.IsSame(*pOther)) continue;
            programSlot.pTextures = pOther;
            return;
        }
        programSlot.pTextures = new (agl::detail::AllocHeapMemory(pHeap, sizeof(ProgramTextures), Alignment)) ProgramTextures;
        programSlot.flags = programSlot.flags | ShapeSlotFlag::OwnsTextures;
    }
    *static_cast<ProgramTextures*>(const_cast<void*>(programSlot.pTextures)) = textures;
}

/// Takes the entry of the first earlier slot with the program; false: none has it
bool TryShareEntry(ShapeResource& shape, s32 slot, const DrawProgram* pDraw) {
    ShapeProgramSlot& programSlot = shape.slots[slot];
    for (s32 other = 0; other < slot; ++other) {
        const ShapeProgramSlot& otherSlot = shape.slots[other];
        if (otherSlot.pProgramObject != pDraw) continue;
        programSlot.pProgram = otherSlot.pProgram;
        programSlot.pProgramObject = otherSlot.pProgramObject;
        programSlot.owner = otherSlot.owner;
        programSlot.cacheListSize = otherSlot.cacheListSize;
        if (!NN_UTIL_HAS_ANY(programSlot.flags, ShapeSlotFlag::OwnsTextures)) programSlot.pTextures = otherSlot.pTextures;
        return true;
    }
    return false;
}

}  // namespace

void ShapeVertexInput::Construct(s32 attributeCountLimit) {
    nn::gfx::VertexAttributeStateInfo attributeInfos[AttributeMax];
    nn::gfx::VertexBufferStateInfo bufferInfos[AttributeMax];
    for (s32 i = 0; i < attributeCountLimit; ++i) {
        attributeInfos[i].SetDefault();
        bufferInfos[i].SetDefault();
    }
    const nn::gfx::VertexStateInfo info{.attributeCount = static_cast<u16>(attributeCountLimit),
                                        .bufferCount = static_cast<u16>(attributeCountLimit),
                                        .pAttributes = attributeInfos,
                                        .pBuffers = bufferInfos};
    for (Buffer& buffer : buffers) {
        buffer.pBuffer = nullptr;
        buffer.stride = 0;
        buffer.size = 0;
    }
    bufferCount = 0;
    attributeLimit = static_cast<u8>(attributeCountLimit);
    stateSizeLimit = 0;
    programAttributeCount = 0;
    attributeCount = 0;
    stateSize = static_cast<u16>(info.CalcMemorySize());
}

void ShapeResource::SetupPrograms(ModelResourceModel* pModel, ShapeListFlag flags, const ShapeSetupArg& arg) {
    const bool isWithoutLists = NN_UTIL_HAS_ANY(flags | listFlags, ShapeListFlag::NoLodLists);
    const u8 copies = pModel->pResource->cacheCount;
    const MaterialResource& material = pModel->pMaterials[pFile->materialIndex];
    passTextures = 0;
    std::ranges::fill(slotEntries, SetupShapeItem::NoEntry);
    EmptyVertexInputs(*this);
    SetupVertexInputs(*this, material, arg.pHeap);

    u8 entries = 0;
    u32 commandSize = 0;
    u64 controlSize = 0;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        ShapeProgramSlot& programSlot = slots[slot];
        programSlot.pProgram = nullptr;
        programSlot.pProgramObject = nullptr;
        programSlot.owner = static_cast<u8>(slot);
        programSlot.shaderSet = ShapeProgramSlot::NoShaderSet;
        programSlot.cacheListSize = 0;
        programSlot.vertexInput = 0;

        ShapeOptionList options = {.pVirtuals = engine::pShapeOptionListVirtuals};
        if (ModelResourceObserver* pObserver = pModel->pResource->pObserver) {
            ShapeOptionArg optionArg = {.pOptions = &options, .pModel = pModel, .pMaterial = &material, .pShape = this, .slot = slot, .reserved24 = 1};
            pObserver->OnSlotOptions(optionArg);
        }

        const MaterialPassShading& pass = material.passes[slot];
        const nn::g3d::ResShaderProgram* pChosen = nullptr;
        u32 set = static_cast<u32>(static_cast<s32>(pass.firstSet));   // (none: past the sets)
        for (; set < material.shadingModelCount && pChosen == nullptr; ++set) {
            pChosen = ChooseProgram(*material.ppShadingModels[set], options, *this, pass.assignType);
        }
        if (pChosen == nullptr) continue;
        --set;

        const DrawProgram* pDraw = GetDrawProgram(*pChosen);
        programSlot.pShaderBuffers = &material.ppShadingModels[set]->buffers;
        programSlot.shaderSet = static_cast<s8>(set);
        programSlot.vertexInput = material.ppShadingModels[set]->index;
        if (!isWithoutLists) {
            if (TryShareEntry(*this, slot, pDraw)) continue;
            if (slot != NoVertexListSlot) debugName.terminate();
        }
        programSlot.pProgram = pChosen;
        programSlot.pProgramObject = pDraw;
        SetupTextures(*this, slot, material, *pChosen, arg.pHeap);
        if (!isWithoutLists) {
            const BindingCacheSize size = CalcBindingCacheSize(slot);
            programSlot.cacheListSize = static_cast<u16>(size.commandSize);
            programSlot.cacheListOffset = commandSize;
            commandSize += static_cast<u32>(size.commandSize) * copies;
            controlSize = std::max(controlSize, size.controlSize) & 0xffffu;
        }
        ++entries;
    }

    s8 entry = 0;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        if (slots[slot].pProgram == nullptr) continue;
        const u8 owner = slots[slot].owner;
        slotEntries[slot] = owner == slot ? entry++ : slotEntries[owner];
    }
    cacheCommandSize = commandSize;
    cacheControlSize = static_cast<u16>(controlSize);
    entryCount = entries;
    cacheCount = copies;
    PreparePrograms();
}

}  // namespace gsys
