// debug.dlist=<present>[+<frames>] (docs/dlist.md): every NVN command of those frames, as the game and libs recorded them,
// written as a tree to dlist/<present>.txt (read with ounce dlist show|find|diff). A list begun in the capture's window
// (l->dl) keeps each command as a record (vk_packet.h's, the packets' format; vk_cmd_api.cpp) besides running it, with
// who issued it (hos_issuer_get: the patches' labels of libs' functions, or the game's return addresses). Without the
// setting a command costs one more test of l->dl, and nothing here runs. The viewer (vk_dlview.h) captures its frame the
// same way and walks the records below. What the renderer then did not run (a draw it skipped, a dispatch with no
// variant, a job it did not execute) is noted beside its record (dlist_skip), so show, find and diff name it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "rx_nvn.h"

namespace hsd {

struct List;
struct DlCap;

// (the capture's own records, after the commands' CmdKinds)
enum : uint32_t { DL_ISSUER = 64, DL_PACKET, DL_END, DL_CALL, DL_TEX };
struct DlPacket { uint32_t serial, kind, load_kind, pad; uint64_t lr; };
struct DlTex { uint32_t slot, pad; nvn_tex t; };   // (a texture object the next command names, as it was then)

/// A captured frame: its submissions in order (each list held by a reference), and per submission its uniform blocks'
/// hashes at the submission, in record order
struct DlFrame {
    uint64_t present = 0;
    std::vector<std::pair<uint64_t, std::vector<List*>>> subs;
    std::vector<std::vector<uint32_t>> ubo_hashes;
};

/// debug.dlist is given, or the viewer asked for a frame
bool dlist_enabled();
/// (gpu_list_begin) l, begun in the capture's window, keeps its commands
void dlist_begin(List* l);
/// (vk_cmd_api.cpp) a command of a captured list: its record (kind, payload, extra bytes after it)
void dlist_put(List* l, uint32_t kind, const void* rec, size_t n, const void* extra, size_t extra_n);
/// (gpu_list_call) a packet expanded into the captured l, and a list l calls
void dlist_packet(List* l, const List* packet);
void dlist_call(List* l, const List* callee);
/// (cmd_replay_packet) a captured list runs the k-th record of the packet dlist_packet expanded into it last
void dlist_replay_at(List* l, size_t k);
/// (vk_draw.cpp, vk_compute.cpp, vk_pass.cpp) the renderer did not run the command of a captured list being run now (a
/// call: the callee), for this reason (a static string): written as a `!` line after it
void dlist_skip(List* l, const char* why);
/// (list_unref) l is freed
void dlist_free(List* l);
/// (gpu_submit) lists submitted on a queue
void dlist_submit(uint64_t queue, const std::vector<List*>& lists);
/// (present) present n asked: the frames before it are written
void dlist_present(uint64_t n);

/// (the viewer) frame `present` is captured as the setting's frames are, written as they are, and handed to
/// dlview_frame at the present after it
void dlist_capture(int64_t present);
/// A captured list's records (nullptr: not captured)
const std::vector<uint8_t>* dlist_records(const List* l);
/// The uniform blocks' hashes of a frame's submission now, as dlist_submit took them (the viewer: what changed since)
void dlist_ubo_hashes(const std::vector<List*>& lists, std::vector<uint32_t>& out);
/// An issuer as the run's table holds it (false: no such id)
struct DlIssuer {
    bool libs = false;
    std::vector<std::string> labels;   // (innermost first)
    std::vector<uint64_t> frames;      // (the guest's return addresses)
    std::vector<uint64_t> host;        // (the host's, from the executable's start)
};
bool dlist_issuer(uint32_t id, DlIssuer& out);

}  // namespace hsd
