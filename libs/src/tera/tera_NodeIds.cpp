#include "nn/util/util_Memory.h"
#include "tera/tera_Height.h"

namespace tera {

// ---- Node IDs ----

void NodeLevels(Node* node, u32* maxLevel, u32 path) {
    for (;;) {
        u32 level = 0;
        if (node->parent != nullptr) level = (node->parent->bits + 1u) & 0xfu;
        u32 b = (node->bits & 0xfffffff0u) | level;
        node->bits = static_cast<u8>(b);
        if (*maxLevel < level) {
            *maxLevel = level;
            b = node->bits;
        }
        const u32 p = path | ((b >> 4) & 3u);
        path = p << 2;
        node->path = p;
        if (node->children[0] != nullptr) NodeLevels(node->children[0], maxLevel, path);
        if (node->children[1] != nullptr) NodeLevels(node->children[1], maxLevel, path);
        if (node->children[2] != nullptr) NodeLevels(node->children[2], maxLevel, path);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

void NodeIdsAtLevel(Node* node, u32 level, u32* counter) {
    for (;;) {
        if (level == (node->bits & 0xfu)) {
            node->id = static_cast<u16>(*counter);
            *counter = *counter + 1u;
            return;
        }
        if (node->children[0] != nullptr) NodeIdsAtLevel(node->children[0], level, counter);
        if (node->children[1] != nullptr) NodeIdsAtLevel(node->children[1], level, counter);
        if (node->children[2] != nullptr) NodeIdsAtLevel(node->children[2], level, counter);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

void NodeTableFill(Scene* scene, Node* node) {
    for (;;) {
        const u64 id = node->id;
        const u32 count = static_cast<u32>(scene->node_table.size());
        scene->node_table[count > id ? static_cast<s32>(id) : 0] = node;
        if (node->children[0] != nullptr) NodeTableFill(scene, node->children[0]);
        if (node->children[1] != nullptr) NodeTableFill(scene, node->children[1]);
        if (node->children[2] != nullptr) NodeTableFill(scene, node->children[2]);
        node = node->children[3];
        if (node == nullptr) return;
    }
}

s32 NodeSerialCompare(const Node* a, const Node* b) {
    const u32 x = a->serial & 0x3fffffffu;
    const u32 y = b->serial & 0x3fffffffu;
    const s32 gt = x > y ? 1 : 0;
    return x >= y ? gt : -1;
}

void NodeHeapSort(s32 count, Node** entries, s32 (*compare)(const Node*, const Node*)) {
    const s32 n = count;
    if (n < 2) return;
    Node** const a = entries - 1;
    auto at = [&](s64 i) -> Node*& { return a[i]; };
    const auto neg = [](s32 r) { return static_cast<u32>(r) >> 31; };

    s64 i = static_cast<u32>(n) >> 1;
    s32 hole;
    for (;;) {
        Node* v = at(i);
        s32 c = static_cast<s32>(static_cast<u32>(i) << 1);
        if (c > n) {
            hole = static_cast<s32>(i);
        } else {
            s32 h = static_cast<s32>(i);
            for (;;) {
                s32 pick;
                if (c >= n) {
                    pick = c;
                } else {
                    Node** p = entries + static_cast<u32>(c);
                    pick = static_cast<s32>(static_cast<u32>(c) | neg(compare(p[-1], p[0])));
                }
                if ((compare(v, at(pick)) & 0x80000000u) == 0) {
                    hole = h;
                    break;
                }
                at(h) = at(pick);
                c = static_cast<s32>(static_cast<u32>(pick) << 1);
                h = pick;
                if (!(c <= n)) {
                    hole = pick;
                    break;
                }
            }
        }
        i = i - 1;
        at(hole) = v;
        if (!(i > 0)) break;
    }

    s64 m = static_cast<u32>(n);
    Node* v = at(m);
    at(m) = entries[0];
    if (n == 2) {
        entries[0] = v;
        return;
    }
    for (;;) {
        const s64 size = m;
        m = m - 1;
        s32 h = 1;
        s32 c = 2;
        s32 pick;
        for (;;) {
            s64 ci = c;
            if (m <= static_cast<s64>(c)) {
                pick = c;
            } else {
                Node** p = entries + ci;
                pick = static_cast<s32>(static_cast<u32>(c) | neg(compare(p[-1], p[0])));
                ci = pick;
            }
            if ((compare(v, a[ci]) & 0x80000000u) == 0) {
                pick = h;
                break;
            }
            Node* moved = a[ci];
            c = static_cast<s32>(static_cast<u32>(pick) << 1);
            at(h) = moved;
            h = pick;
            if (!(size > static_cast<s64>(c))) break;
        }
        at(pick) = v;
        v = at(m);
        at(m) = entries[0];
        if (static_cast<u64>(m) <= 2) break;
    }
    entries[0] = v;
}

void SceneNodeIds(Scene* scene) {
    u32 topLevel = 0;
    if (scene->root == nullptr) {
        nn::util::FillMemory(scene->level_ends, 0, sizeof(scene->level_ends));
    } else {
        u32 maxLevel = 0;
        u32 counter = 0;
        u16 ends[16] = {};
        Node* top;
        Node* x = scene->root;
        do {
            top = x;
            x = x->parent;
        } while (x != nullptr);
        NodeLevels(top, &maxLevel, 0);
        topLevel = maxLevel;
        u32 l = 0;
        do {
            NodeIdsAtLevel(top, l, &counter);
            ends[static_cast<s32>(l)] = static_cast<u16>(counter);
            l++;
        } while (l <= topLevel);
        if (topLevel <= 0xf) {
            for (u32 k = topLevel; k < 16; k++) ends[k] = static_cast<u16>(counter);
        }
        for (u32 k = 0; k < 16; k++) scene->level_ends[k] = ends[k];
    }

    scene->max_level = static_cast<u8>(topLevel);
    for (s32 k = 0; k < scene->node_table.size(); k++) {
        scene->node_table[k] = nullptr;
    }
    if (scene->root != nullptr) NodeTableFill(scene, scene->root);

    scene->list.clear();
    u32 l = scene->max_level;
    if (scene->level_ends[l] != 0) {
        u64 k = 0;
        do {
            if (!scene->list.isFull()) {
                const s32 idx = k < static_cast<u32>(scene->node_table.size()) ? static_cast<s32>(k) : 0;
                scene->list.pushBack(scene->node_table[idx]);
                l = scene->max_level;
            }
            k++;
        } while (k < scene->level_ends[l]);
    }

    NodeHeapSort(scene->list.size(), scene->list.data(), NodeSerialCompare);
    if (scene->RequestLevels(scene->request_levels, true)) {
        scene->StreamRefresh(false, true);
    }

    SceneView* const* views = scene->view_slots;
    if (views == nullptr) return;
    const auto has = [](const SceneView* v) { return v != nullptr && v->active != nullptr; };
    if (!has(views[0]) && !has(views[1]) && !has(views[2])) return;
    const u32 n = static_cast<u32>(scene->views.size());
    for (u32 i = 0; i != n; i++) scene->ViewRefresh(i, true);
}

}  // namespace tera
