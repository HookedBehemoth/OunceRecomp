// debug.dlist=<present>[+<frames>] (docs/dlist.md): every command of those frames, as libs recorded them,
// written as a tree to dlist/<present>.txt (read with ounce dlist show|find|diff). A list begun in the capture's window
// (l->dl) keeps each command as a record (vk_packet.h's, the packets' format; vk_Commands.cpp) besides running it, with
// who issued it (guest::CopyIssuers: the patches' labels of libs' functions, or the game's return addresses). Without the
// setting a command costs one more test of l->dl, and nothing here runs. The viewer (vk_dlview.h) captures its frame the
// same way and walks the records below. What the renderer then did not run (a draw it skipped, a dispatch with no
// variant, a job it did not execute) is noted beside its record (dlist_skip), so show, find and diff name it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nn/gfx/gfx_Enum.h"
#include "vk_Texture.h"
#include "vk_Queue.h"

namespace hsd {

using List = nn::gfx::NativeCommandList;
struct DlCap;

// (the capture's own records, after the commands' CmdKinds)
enum : uint32_t { DL_ISSUER = 64, DL_PACKET, DL_END, DL_CALL, DL_TEX };
struct DlPacket { uint32_t serial, kind, load_kind, pad; };
struct DlTex { uint32_t slot, pad; vk::Texture t; };   // (a texture object the next command names, as it was then)

/// What a program's stage reads of the state bound for it (the file's program table: ounce dlist compares only those
/// slots). Slots by kind as the commands bind them; the texture masks cover 128 slots
struct DlStageUse {
    int32_t stage = -1;   // (NVN's: 0 vertex, 1 fragment, 2 geometry, 3 and 4 tessellation, 5 compute)
    uint32_t flags = 0;   // (DLU_*)
    uint32_t tex[4]{}, samp[4]{};
    uint32_t img = 0, img_written = 0;
    uint16_t ubo = 0, ssbo = 0, ssbo_written = 0;
    uint16_t attrs = 0;        // (a vertex stage: the vertex attributes it loads)
    uint32_t ubo_used[16]{};   // (the bytes of each uniform slot it reads)
    uint32_t push_used = 0;    // (the bytes of its pushed constants it reads)
    uint32_t pad2 = 0;
};
static_assert(sizeof(DlStageUse) == 128, "ounce dlist reads DlStageUse as 128 bytes");
enum : uint32_t {
    DLU_KNOWN = 1,          // (translated: the rest holds)
    DLU_TEX_ANY = 2,        // (a texture handle from a bank word no slot has: any slot of the stage may be read)
    DLU_IMG_ANY = 4,        // (an image handle so: any image slot, written)
    DLU_GLOBAL_READ = 8,    // (memory by a pointer from a game buffer: anywhere)
    DLU_GLOBAL_WRITE = 16,  // (written so: anywhere)
    DLU_TEX_BUF = 32,       // (a texture handle from a game uniform block or a storage buffer: its bytes name it, no slot)
};

/// Memory a captured frame's draws and dispatches read besides the uniform blocks: indices, vertices, storage buffers,
/// indirect arguments
struct DlMemory {
    /// Why a range has no bytes
    enum class Missing : uint32_t {
        None = 0,
        GpuOnly = 1,       // graphics memory the CPU has no address of
        Unreadable = 2,    // in no memory pool
        FrameLimit = 3,    // past what is kept of a frame
    };
    uint64_t addr = 0, size = 0;
    uint32_t blob = UINT32_MAX;   // (DlFrame::blobs)
    Missing missing = Missing::None;
};

/// A captured frame: its submissions in order (each list held by a reference), and per submission its uniform blocks'
/// hashes at the submission, in record order
struct DlFrame {
    uint64_t present = 0;
    std::vector<std::pair<vk::NativeQueue*, std::vector<List*>>> subs;
    std::vector<std::vector<uint32_t>> ubo_hashes;
    // (per submission, the uniform blocks' bytes in record order: an index in blobs, UINT32_MAX unreadable; each block
    // kept once a frame)
    std::vector<std::vector<uint32_t>> ubo_blobs;
    std::vector<std::vector<uint8_t>> blobs;
    std::unordered_map<uint64_t, uint32_t> blob_ids;   // (by the bytes' hash)
    // (per submission, the handles of its deferred handle binds as the game's arrays held them then, in record order)
    std::vector<std::vector<uint64_t>> handles;
    std::vector<DlMemory> memory;   // (by address, no two overlap)
};

/// debug.dlist is given, or the viewer asked for a frame
bool dlist_enabled();
/// (vk::BeginList) l, begun in the capture's window, keeps its commands
void dlist_begin(List* l);
/// (vk_Commands.cpp) a command of a captured list: its record (kind, payload, extra bytes after it)
void dlist_put(List* l, uint32_t kind, const void* rec, size_t n, const void* extra, size_t extra_n);
/// (vk::CallLists) a packet expanded into the captured l, and a list l calls
void dlist_packet(List* l, const List* packet);
void dlist_call(List* l, const List* callee);
/// (cmd_replay_packet) a captured list runs the k-th record of the packet dlist_packet expanded into it last
void dlist_replay_at(List* l, size_t k);
/// (vk_draw.cpp, vk_compute.cpp, vk_pass.cpp) the renderer did not run the command of a captured list being run now (a
/// call: the callee), for this reason (a static string): written as a `!` line after it
void dlist_skip(List* l, const char* why);
/// (list_unref) l is freed
void dlist_free(List* l);
/// (vk::Submit) lists submitted on a queue
void dlist_submit(vk::NativeQueue* queue, const std::vector<List*>& lists);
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
    std::vector<std::string> labels;   // (innermost first)
    std::vector<uint64_t> frames;      // (the guest's return addresses)
    std::vector<uint64_t> host;        // (the host's, from the executable's start)
};
bool dlist_issuer(uint32_t id, DlIssuer& out);

}  // namespace hsd
