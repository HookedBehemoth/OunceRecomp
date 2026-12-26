#include <algorithm>
#include <cstring>

#include "gsys/gsys_ModelUnit.h"
#include "nn/gfx/gfx_State.h"
#include "nn/gfx/gfx_StateInfo.h"

// What a shape gives the vertex stage of its programs
namespace gsys {

namespace {

constexpr s32 NoIndex = -1;

s32 FindKey(const nn::util::ResDic* pDic, const char* pKey) {
    return pDic != nullptr ? pDic->FindIndex(pKey, static_cast<u32>(std::strlen(pKey))) : nn::util::ResDic::Npos;
}

/// The shape's name for a shading model's attribute, or null
const nn::util::ResString* FindAttributeName(const MaterialShadingData& shading, const char* pName) {
    const s32 found = FindKey(shading.pInfo->pAttributeDic, pName);
    if (found == nn::util::ResDic::Npos) return nullptr;
    u32 index = static_cast<u32>(found);
    if (shading.pAttributeIndices != nullptr) {
        index = shading.pAttributeIndices[shading.firstAttribute + index];
        if (index == MaterialShadingData::NoAttribute) return nullptr;
    }
    return shading.ppAttributeNames != nullptr ? shading.ppAttributeNames[index] : nullptr;
}

/// The game's own table (f_80442720) has one entry more than nn::gfx's
u16 GetVertexFormat(nn::gfx::AttributeFormat format) {
    if (format == nn::gfx::AttributeFormat_4_4_Unorm) return 0xff;
    return static_cast<u16>(nn::gfx::FindVertexFormat(static_cast<s32>(format)));
}

}  // namespace

void ShapeVertexInput::Setup(const MaterialRenderInfos* pMaterial, const nn::g3d::ResShape* pShape,
                             const nn::g3d::ResShadingModelData* pModel, const nn::g3d::ResShaderProgram* pProgram) {
    using nn::g3d::ResShaderAttribute;
    const MaterialShadingData* pShading = pMaterial->pShadingData;
    if (pShading == nullptr) return;
    const nn::g3d::ResVertex& vertex = *pShape->pVertex;

    struct Found {
        const nn::g3d::ResVertexAttr* pAttribute;
        s8 location;
    };
    Found found[AttributeMax];
    s32 namedCount = 0;
    s32 foundCount = 0;
    for (s32 i = 0; i < pModel->attributeCount; ++i) {
        const char* pModelName = pModel->pAttributeDic != nullptr ? pModel->pAttributeDic->entries[i + 1].pKey->text : "";
        const nn::util::ResString* pName = FindAttributeName(*pShading, pModelName);
        const u8 location = pModel->pAttributes[i].location;
        if (pName == nullptr || location == ResShaderAttribute::NoLocation) continue;
        if (pProgram != nullptr && (pProgram->attributeBits >> (i & 31) & 1u) == 0) continue;
        ++namedCount;
        const s32 index = FindKey(static_cast<const nn::util::ResDic*>(vertex.pVertexAttrDic), pName->text);
        if (index != nn::util::ResDic::Npos) found[foundCount++] = {&vertex.pVertexAttrArray[index], static_cast<s8>(location)};
    }

    bufferCount = 0;
    programAttributeCount = static_cast<u8>(namedCount);
    attributeCount = static_cast<u8>(foundCount);
    s32 bufferOf[AttributeMax];
    std::ranges::fill(bufferOf, NoIndex);
    nn::gfx::VertexAttributeStateInfo attributeInfos[AttributeMax];
    nn::gfx::VertexBufferStateInfo bufferInfos[AttributeMax];
    for (s32 i = 0; i < foundCount; ++i) {
        const nn::g3d::ResVertexAttr& attribute = *found[i].pAttribute;
        const u8 index = attribute.bufferIndex;
        s32& buffer = bufferOf[index < AttributeMax ? index : 0];
        if (buffer == NoIndex) {
            buffer = bufferCount++;
            buffers[buffer] = {.pBuffer = vertex.ppVertexBufferArray[index],
                               .stride = vertex.pVertexBufferStateInfoArray[index].stride,
                               .size = vertex.pVertexBufferInfoArray[index].size,
                               .bufferIndex = index};
            bufferInfos[buffer].SetDefault();
            bufferInfos[buffer].stride = buffers[buffer].stride;
        }
        nn::gfx::VertexAttributeStateInfo& info = attributeInfos[i];
        info.SetDefault();
        info.location = found[i].location;
        info.bufferIndex = static_cast<u16>(buffer);
        info.offset = attribute.offset;
        info.format = static_cast<s32>(attribute.format);
        attributes[i] = {.format = static_cast<u16>(attribute.format),
                         .vertexFormat = GetVertexFormat(attribute.format),
                         .offset = attribute.offset,
                         .location = found[i].location,
                         .buffer = static_cast<u8>(buffer)};
    }

    const nn::gfx::VertexStateInfo info{.attributeCount = attributeCount,
                                        .bufferCount = bufferCount,
                                        .pAttributes = attributeInfos,
                                        .pBuffers = bufferInfos};
    stateSize = static_cast<u16>(info.CalcMemorySize());
    state.isMade = 0;
    // (the state's memory is there: the caller set state.pStreams to it)
    if (attributeCount != 0) nn::gfx::InitializeState(reinterpret_cast<nn::gfx::VertexState*>(&state), nullptr, info, nullptr);
}

}  // namespace gsys
