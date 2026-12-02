// agl::TexNameLockGuard (libs/src/agl/agl_TexNameLock.cpp, libs/src/sead/sead_TreeMap.cpp) against the engine's take
// f_8079b260 and release f_8079cbd0 (emu.py): after each step of a random sequence the tree with its colors, the two pools,
// the list of names and the mutex calls. Exact. Names share hashes and beginnings, are not ASCII, or are longer than the
// kept text (they are cut). Not tested: full pools (the engine writes through null), the replacement of an equal key
// (the key was just looked up), a lock whose name is not in the tree. 17 of 17 planted bugs fail.
// Build and run: LIBS=1 hr/port/tests/run.sh texture_name_lock [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "agl/agl_TexResMgr.h"

namespace {
constexpr int kCap = 40;
using Node = decltype(agl::TexNameLocks::locks)::Node;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
std::string g_log;
agl::TexNameLocks* g_locks;
alignas(16) char g_nodes[sizeof(Node) * kCap], g_names[sizeof(agl::TexLockName) * kCap];
char node_index(const void* p) { return (char)(((const char*)p - g_nodes) / (long)sizeof(Node)); }
char name_index(const void* p) { return (char)(((const char*)p - g_names) / (long)sizeof(agl::TexLockName)); }
void log(char k, nn::os::MutexType* m) { g_log += k, g_log += m == &g_locks->mutex ? '\xff' : node_index(m); }
void put(std::string& s, uint32_t v) { s.append((const char*)&v, 4); }
void tree(std::string& s, const sead::TreeNode* t, const sead::TreeNode* parent) {
    if (!t) { s += '\xff'; return; }
    const auto& n = *static_cast<const Node*>(t);
    if (n.GetParent() != parent) s += "parent";
    s += node_index(&n), s += (char)n.IsBlack(), s += name_index(n.value.pName), s += (char)n.value.holders;
    put(s, n.key.hash), put(s, n.value.key.hash);
    const auto& text = n.value.pName->text;
    s += (char)(n.key.pName == text.cstr()), s += (char)(n.value.key.pName == text.cstr()), s += (char)(text.getBufferSize() == 0x100);
    s += text.cstr(), s += '\0';
    tree(s, n.pLess, &n), tree(s, n.pGreater, &n);
}
std::string state() {
    std::string s;
    tree(s, g_locks->locks.pRoot, nullptr);
    for (void* p = g_locks->locks.freeNodes.mFree; p; p = *(void**)p) s += node_index(p);
    s += '\xff';
    for (void* p = g_locks->names.freeObjects.mFree; p; p = *(void**)p) s += name_index(p);
    s += '\xff';
    for (auto* n : g_locks->names) s += name_index(n);
    s += '\xff';
    put(s, (uint32_t)g_locks->locks.count), put(s, g_locks->names.count);
    return s;
}
}  // namespace

namespace nn::os {
void LockMutex(MutexType* m) { log(1, m); }
void UnlockMutex(MutexType* m) { log(2, m); }
void InitializeMutex(MutexType* m, bool recursive, s32 level) { log(recursive && level == 0 ? 3 : 9, m); }
void FinalizeMutex(MutexType* m) { log(4, m); }
}  // namespace nn::os

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, steps = 0;
    alignas(agl::TexResMgr) static char memory[sizeof(agl::TexResMgr)];
    agl::TexResMgr& mgr = *reinterpret_cast<agl::TexResMgr*>(memory);   // (its other members are not used)
    for (uint32_t c = 0; c < n; c++) {
        g_locks = new (&mgr.nameLocks) agl::TexNameLocks{};
        g_locks->locks.freeNodes.setWork(g_nodes, sizeof(Node), kCap), g_locks->locks.capacity = kCap;
        g_locks->names.init(NN_OFFSETOF(agl::TexLockName, link));
        g_locks->names.freeObjects.setWork(g_names, sizeof(agl::TexLockName), kCap), g_locks->names.capacity = kCap;
        std::vector<std::string> names(get<uint8_t>());
        std::vector<agl::TexNameKey> keys(names.size());
        for (size_t i = 0; i < names.size(); i++) {
            keys[i].hash = get<uint32_t>();
            names[i].resize(get<uint16_t>()), rd(names[i].data(), names[i].size());
            keys[i].pName = names[i].c_str();
        }
        std::vector<std::unique_ptr<agl::TexNameLockGuard>> held;
        const int count = get<uint16_t>();
        bool same = true;
        for (int s = 0; s < count; s++) {
            const bool take = get<uint8_t>();
            const uint8_t i = get<uint8_t>();
            g_log.clear();
            if (take) {
                held.push_back(std::make_unique<agl::TexNameLockGuard>(mgr, keys[i]));
            } else {
                held[i]->Release();
                held.erase(held.begin() + i);
            }
            std::string got = g_log + "\xff\xff" + state(), want(get<uint32_t>(), 0);
            put(got, !take);
            rd(want.data(), want.size());
            if (same && got != want) std::printf("case %u step %d differs\n", c, s), same = false;
            steps++;
        }
        for (auto& guard : held) guard.release();   // (leaked on purpose: the pools start anew)
        bad += !same;
    }
    std::printf("%u steps\n%u cases, %u differ\n", steps, n, bad);
    return bad != 0;
}
