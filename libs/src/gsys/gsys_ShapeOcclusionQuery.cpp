#include <cstring>
#include <new>

#include "gsys/gsys_ModelItems.h"

namespace gsys {

namespace {

constexpr s32 BufferAlignment = 8;
constexpr s32 IndexFormatCount = 3;
/// The blocks the culled indices are read from, by index format
constexpr const char* IndexStreamNames[IndexFormatCount] = {
    "gsys_geometry_culling_index_stream8",
    "gsys_geometry_culling_index_stream16",
    "gsys_geometry_culling_index_stream32",
};
constexpr u32 RestartIndices[IndexFormatCount] = {0, 0xffff, 0xffffffff};
constexpr MaterialOptionName DepthCullingOption = {"gsys_geometry_depth_culling", 27};

template <class T>
void FreeBuffer(sead::Buffer<T>& buffer) {
    if (buffer.mBuffer == nullptr) return;
    FreeSetupMemory(buffer.mBuffer);
    buffer.setBuffer(0, nullptr);
}

}  // namespace

ShapeOcclusionQuery::~ShapeOcclusionQuery() {
    FreeBuffer(views);
    FreeBuffer(lodIndexBufferSizes);
}

void ShapeOcclusionQuery::Init(sead::Heap* pAllocator, const SetupShapeItem& item, s32 viewCount) {
    if (viewCount > 0) {
        void* pMemory = AllocSetupMemory(pAllocator, sizeof(ShapeOcclusionQueryView) * static_cast<u64>(viewCount), BufferAlignment);
        if (pMemory) {
            views.setBuffer(viewCount, static_cast<ShapeOcclusionQueryView*>(pMemory));
            for (ShapeOcclusionQueryView& view : views) new (&view) ShapeOcclusionQueryView;
        }
    }

    const nn::g3d::ResShape& shape = *item.pModel->pShapeEntries[item.shapeIndex].GetResource();
    if (shape.meshCount != 0) {
        void* pMemory = AllocSetupMemory(pAllocator, sizeof(u64) * shape.meshCount, BufferAlignment);
        if (pMemory) lodIndexBufferSizes.setBuffer(shape.meshCount, static_cast<u64*>(pMemory));
        for (s32 lod = 0; lod < shape.meshCount; ++lod) lodIndexBufferSizes.get(lod) = shape.pMeshArray[lod].pIndexBufferInfo->size;
    }

    const u32 format = static_cast<u32>(shape.pMeshArray[0].indexFormat);
    if (format < IndexFormatCount) {
        indexFormat = static_cast<s32>(format);
        restartIndex = RestartIndices[format];
    }
    GetMaterialOptionBool(item.pMaterialResource, DepthCullingOption);   // (the engine does not use the answer)
}

bool ShapeOcclusionQuery::ResolveIndexStream(const ShapeBindingEntry& entry) {
    const char* pName = IndexStreamNames[indexFormat == 1 || indexFormat == 2 ? indexFormat : 0];
    const u32 location = entry.pProgram->FindStorageBlockLocation(pName, static_cast<u32>(std::strlen(pName)));
    if (location == agl::LocationWord::kNone) return false;
    indexStreamLocation = location;
    return true;
}

}  // namespace gsys
