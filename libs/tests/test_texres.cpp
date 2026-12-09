// The texture manager's pure parts (agl_TextureRequest.cpp, agl_TextureData.cpp, agl_TexResMgr.cpp): name keys,
// the UnifyTex lookup, references and the cache, and which texture a failed load gets
#include <cstring>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Hash.h"
#include "test_harness.h"

namespace {

agl::TextureDataMgr g_Textures;
s32 g_Evictable[2] = {};   // MarkTextureMemoryEvictable calls: not evictable, evictable
s32 g_Evicted = 0;
s32 g_Messages = 0;

}  // namespace

agl::TextureDataMgr* const agl::s_pTextureDataMgr = &g_Textures;

// The engine calls of the tested units: no memory for a new texture, nothing loaded
namespace agl {
TextureData* AllocateTextureData(TextureDataMgr&, u64) { return nullptr; }
s32 CreateTexture(TextureDataMgr&, TextureData*&, const TexData&, const void*, const TexNameKey&, TextureListener*) { return -1; }
void DestroyTexture(TextureData&, bool) {}
void DropTextureReplace(TextureDataMgr&, TextureData&) {}
void FreeTextureMemoryLater(TextureDataMgr&, TextureData&) {}
void MarkTextureMemoryEvictable(TextureMemory&, bool evictable) { ++g_Evictable[evictable ? 1 : 0]; }
void EvictTexture(TextureDataMgr&, TextureData&) { ++g_Evicted; }
bool StartTextureReplace(TextureDataMgr&, void*, const TexNameKey&, const TexFileData&, u64) { return false; }
void* LoadResource(TextureFileHandle&, const sead::SafeString&, const TextureFileLoadArg&, s32& error) {
    error = 0xf;
    return nullptr;
}
const void* CastTextureFileResource(void*) { return nullptr; }
const void* GetResTextureFile(const void*) { return nullptr; }
void ReleaseTextureFile(TextureFileHandle&) {}
bool IsMemberCallSet(const TextureMemberCall&) { return false; }
void ResolveTextureName(const TextureNameResolverCall&, sead::BufferedSafeString&, const char**, const char**, const ResFileTex*) {}
void SendThreadMessage(void*, s32, s32) { ++g_Messages; }
}  // namespace agl

namespace {

using Node = sead::TreeMap<agl::TexNameKey, agl::TextureData*>::Node;
alignas(8) u8 g_Nodes[sizeof(Node) * 8];
agl::TextureData g_Data[4];

/// A texture in the manager: ready, its references none and in the cache
agl::TextureData& AddTexture(s32 index, const char* pName) {
    agl::TextureData& data = g_Data[index];
    data.flags = agl::TextureData::Flag_Ready;
    Node* pNode = g_Textures.textures.Insert(agl::TexNameKey::Make(pName));
    pNode->value = &data;
    g_Textures.cache.pushBack(&data);
    return data;
}

void SetUp() {
    g_Textures.textures.freeNodes.setWork(g_Nodes, sizeof(Node), 8);
    g_Textures.textures.capacity = 8;
    g_Textures.cache.offset = static_cast<s32>(NN_OFFSETOF(agl::TextureData, cacheLink));
    AddTexture(0, "Tree_Alb");
    AddTexture(1, "Error");
    AddTexture(2, "Default");
    AddTexture(3, "Fallback");
}

void TestNameKeys() {
    const agl::TexNameKey a = agl::TexNameKey::Make("Tree_Alb");
    NN_TEST_CHECK(a.hash == agl::CalcTextureNameHash("Tree_Alb"));
    NN_TEST_CHECK(std::strcmp(a.pName, "Tree_Alb") == 0);
    NN_TEST_CHECK(a == agl::TexNameKey::Make("Tree_Alb"));
    NN_TEST_CHECK(!(a == agl::TexNameKey::Make("Tree_Nrm")));
    const agl::TexNameKey b = agl::TexNameKey::Make("Tree_Nrm");
    NN_TEST_CHECK(a.Compare(b) == -b.Compare(a));
    NN_TEST_CHECK(g_Textures.Find("Tree_Alb") == &g_Data[0].texture);
    NN_TEST_CHECK(g_Textures.Find(agl::TexNameKey::Make("Missing")) == nullptr);
}

void TestUnifyTable() {
    agl::UnifyTexTable::Node before;
    agl::UnifyTexTable::Node node;
    node.hash = nn::util::CalculateMurmur3Hash32("Leaf_A", 0);
    node.pName = "Leaf_A";
    node.pTarget = "Leaf_Shared";
    before.pNext = &node;
    agl::UnifyTexTable::Node* buckets[4] = {};
    buckets[node.hash & 3] = &before;
    agl::UnifyTexTable table;
    table.bucketCount = 4;
    table.ppBuckets = buckets;
    table.hashCount = 4;
    NN_TEST_CHECK(table.Find("Leaf_A") != nullptr && std::strcmp(table.Find("Leaf_A"), "Leaf_Shared") == 0);
    NN_TEST_CHECK(table.Find("Leaf_B") == nullptr);
}

void TestReferences() {
    agl::TextureData& data = g_Data[0];
    const agl::TexNameKey key = agl::TexNameKey::Make("Tree_Alb");
    NN_TEST_CHECK(data.cacheLink.isLinked());
    NN_TEST_CHECK(g_Textures.Take(key, nullptr) == &data);
    NN_TEST_CHECK(data.references == 1 && !data.cacheLink.isLinked() && g_Evictable[0] == 1);
    NN_TEST_CHECK(g_Textures.Take(key, nullptr) == &data && data.references == 2 && g_Evictable[0] == 1);
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 1);
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 0);
    NN_TEST_CHECK(data.references == 0 && data.cacheLink.isLinked() && g_Evictable[1] == 1);
    // in the cache, and unknown: -1
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == -1);
    NN_TEST_CHECK(g_Textures.Release(agl::TexNameKey::Make("Missing"), nullptr) == -1);

    // a listener stays with its texture until its release; an alias (sharing another's memory) is evicted at 0
    agl::TextureListener listener;
    NN_TEST_CHECK(g_Textures.Take(key, &listener) == &data && data.listeners.count == 1);
    NN_TEST_CHECK(g_Textures.Release(key, &listener) == 0 && data.listeners.count == 0);
    // a release without its listener leaves the listeners left their references
    NN_TEST_CHECK(g_Textures.Take(key, &listener) == &data && data.references == 1);
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 1 && data.references == 1 && !data.cacheLink.isLinked());
    NN_TEST_CHECK(g_Textures.Release(key, &listener) == 0 && data.listeners.count == 0 && data.cacheLink.isLinked());
    sead::ListNode target{};
    NN_TEST_CHECK(g_Textures.Take(key, nullptr) == &data);
    data.shareLink.prev = &target;
    NN_TEST_CHECK(g_Textures.Release(key, nullptr) == 0 && g_Evicted == 1 && !data.cacheLink.isLinked());
    data.shareLink.prev = nullptr;
    g_Textures.cache.pushBack(&data);
}

void SetSystem(agl::SystemTexture& texture, const char* pName) {
    texture.key = agl::TexNameKey::Make(pName);
}

void TestFailedLoads() {
    static agl::TexResMgr mgr;
    SetSystem(mgr.errorTexture, "");
    SetSystem(mgr.defaultTexture, "");
    SetSystem(mgr.fallbackTexture, "");
    agl::TexRequest req;
    req.pName = "Rock_Alb";
    const agl::TexNameKey key = agl::TexNameKey::Make(req.pName);
    const agl::TextureFileRequest request{&mgr, &key, &key, &req};

    // nothing to load: nothing, whatever the manager has
    agl::TextureRequestResult result = agl::RegisterTextureFile(request, nullptr, 0xf);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == 0);
    // another failure: the error texture, when it has one
    result = agl::RegisterTextureFile(request, nullptr, 5);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == 0);
    SetSystem(mgr.errorTexture, "Error");
    result = agl::RegisterTextureFile(request, nullptr, 5);
    NN_TEST_CHECK(result.pTexture == &g_Data[1].texture && result.status == 0 && g_Data[1].references == 1);
    // a file without a description: the error texture too
    result = agl::RegisterTextureFile(request, nullptr, 1);
    NN_TEST_CHECK(result.pTexture == &g_Data[1].texture && result.status == 0 && g_Data[1].references == 2);

    // a missing file without a fallback name: nothing
    result = agl::RegisterTextureFile(request, nullptr, 7);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == 0);
    // with one: its alias, which takes memory there is none of here, so the default texture
    SetSystem(mgr.fallbackTexture, "Fallback");
    SetSystem(mgr.defaultTexture, "Default");
    result = agl::RegisterTextureFile(request, nullptr, 0xc);
    NN_TEST_CHECK(result.pTexture == &g_Data[2].texture && result.status == agl::TextureRequestResult::Status_Failed);
    NN_TEST_CHECK(g_Data[2].references == 1 && g_Messages == 0);
    // without a default texture: none
    SetSystem(mgr.defaultTexture, "");
    result = agl::RegisterTextureFile(request, nullptr, 7);
    NN_TEST_CHECK(result.pTexture == nullptr && result.status == agl::TextureRequestResult::Status_Failed);
}

}  // namespace

int main() {
    SetUp();
    TestNameKeys();
    TestUnifyTable();
    TestReferences();
    TestFailedLoads();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
