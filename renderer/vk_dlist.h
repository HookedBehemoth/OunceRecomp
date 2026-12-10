// debug.dlist=<present>[+<frames>] (docs/dlist.md): every NVN command of those frames, as the game and libs recorded them,
// written as a tree to dlist/<present>.txt (read with ounce dlist show|find|diff). A list begun in the capture's window
// (l->dl) keeps each command as a record (vk_packet.h's, the packets' format; vk_cmd_api.cpp) besides running it, with
// who issued it (hos_issuer_get: the patches' labels of libs' functions, or the game's return addresses). Without the
// setting a command costs one more test of l->dl, and nothing here runs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hsd {

struct List;
struct DlCap;

/// debug.dlist is given
bool dlist_enabled();
/// (gpu_list_begin) l, begun in the capture's window, keeps its commands
void dlist_begin(List* l);
/// (vk_cmd_api.cpp) a command of a captured list: its record (kind, payload, extra bytes after it)
void dlist_put(List* l, uint32_t kind, const void* rec, size_t n, const void* extra, size_t extra_n);
/// (gpu_list_call) a packet expanded into the captured l, and a list l calls
void dlist_packet(List* l, const List* packet);
void dlist_call(List* l, const List* callee);
/// (list_unref) l is freed
void dlist_free(List* l);
/// (gpu_submit) lists submitted on a queue
void dlist_submit(uint64_t queue, const std::vector<List*>& lists);
/// (present) present n asked: the frames before it are written
void dlist_present(uint64_t n);

}  // namespace hsd
