// A recorded NVN list as the direct back end keeps it (counts, and the ops the frame level needs, in order).
#pragma once

#include <atomic>
#include <cstdint>
#include <unordered_set>
#include <vector>

#include "vk_barrier.h"
#include "vk_list_api.h"
#include "vk_internal.h"
#include "vk_program.h"
#include "nn/gfx/gfx_CommandList.h"
#include "rx_nvn.h"

namespace hsd {

struct List;
struct DlCap;

/// Internal command kind IDs (1:1 with renderer/api/gpu_cmd_api.h + Call, used for per-list stats and load-time packet replay)
enum CmdKind : uint8_t {
    CMD_CALL = 0,
    CMD_SIGNAL_EVENT, CMD_WAIT_EVENT, CMD_BARRIER,
    CMD_REPORT_COUNTER, CMD_RESET_COUNTER, CMD_SET_RENDER_ENABLE, CMD_SET_RENDER_ENABLE_CONDITIONAL,
    CMD_COPY_BUFFER_TO_BUFFER, CMD_CLEAR_BUFFER, CMD_UPDATE_UNIFORM_BUFFER, CMD_SET_COPY_ROW_STRIDE,
    CMD_COPY_BUFFER_TO_TEXTURE, CMD_COPY_TEXTURE_TO_BUFFER, CMD_COPY_TEXTURE_TO_TEXTURE,
    CMD_CLEAR_COLOR, CMD_CLEAR_DEPTH_STENCIL, CMD_CLEAR_TEXTURE,
    CMD_SET_RENDER_TARGETS, CMD_SET_VIEWPORTS, CMD_SET_SCISSOR, CMD_SET_DEPTH_RANGE,
    CMD_BIND_PROGRAM, CMD_BIND_BLEND_STATE, CMD_BIND_COLOR_STATE, CMD_BIND_CHANNEL_MASK_STATE,
    CMD_BIND_MULTISAMPLE_STATE, CMD_BIND_POLYGON_STATE, CMD_BIND_DEPTH_STENCIL_STATE,
    CMD_SET_BLEND_COLOR, CMD_SET_STENCIL, CMD_SET_POLYGON_OFFSET_CLAMP,
    CMD_SET_DEPTH_CLAMP, CMD_SET_RASTERIZER_DISCARD, CMD_SET_PRIMITIVE_RESTART,
    CMD_BIND_VERTEX_ATTRIBS, CMD_BIND_VERTEX_STREAMS, CMD_BIND_VERTEX_BUFFERS,
    CMD_BIND_UNIFORM_BUFFER, CMD_BIND_STORAGE_BUFFER, CMD_BIND_BUFFERS_DEFERRED,
    CMD_BIND_TEXTURES, CMD_BIND_SAMPLERS, CMD_BIND_IMAGES,
    CMD_PUSH_CONSTANTS = 46,   // (44 and 45 are of older capture files)
    CMD_DRAW_ARRAYS, CMD_DRAW_ELEMENTS, CMD_DRAW_INDIRECT, CMD_DRAW_MESH,
    CMD_DISPATCH_COMPUTE, CMD_DISPATCH_COMPUTE_INDIRECT,
    CMD_COUNT_
};

enum class FrameOpKind : uint8_t { Call, SignalEvent, WaitEvent };

/// One op the frame level needs: SignalEvent / WaitEvent (event, value), Call (callee)
struct FrameOp {
    FrameOpKind kind = FrameOpKind::Call;
    uint32_t value = 0;
    uint32_t seg = 0;   // (its list's segments before it: where it is among the list's commands)
    gpu_event* event = nullptr;
    List* callee = nullptr;
};
struct Image;
struct CmdSlot;
struct DumpItem;
struct TexdumpUse {   // (debug.texdump: a texture a draw sampled: its handle, where the handle was, the program)
    uint32_t handle = 0;
    uint8_t bank = 0, stage = 0;
    uint16_t offset = 0;
    uint64_t prog = 0;
    VkFormat format = VK_FORMAT_UNDEFINED;   // (the pass's first colour target and size)
    uint32_t w = 0, h = 0;
};
/// hr.compare (vk_fence.h): a draw's record in the comparison's window, as the drawlog and blockdump key and hold it
struct FenceBinding {
    uint8_t stage = 0, kind = 0;   // (the NVN stage; 0 a uniform block, 1 a storage buffer)
    uint16_t slot = 0;             // (the bank index (c3..c18), or the storage slot)
    uint32_t size = 0;
    uint64_t address = 0;
    std::vector<uint8_t> bytes;   // (a uniform block's bytes as the program reads them at the draw; a storage buffer's: none)
    bool deferred = false;        // (bytes sized, read at the list's submission: fence_claim)
};
struct FenceDraw {
    uint32_t ls = 0, dn = 0;
    uint64_t keys[2]{};   // (the vertex (or mesh) and fragment code keys)
    uint32_t count = 0, instances = 0;
    std::vector<FenceBinding> bindings;
};
struct FenceUse {   // (an image a consumer draw sampled at one of vk_fence.cpp's slots)
    int rule = 0;
    uint32_t texture = 0;   // (the texture id the handle names)
};
struct FenceInput {   // (a texture a draw sampled: where its handle was, the texture id)
    uint8_t stage = 0, bank = 0;
    uint16_t offset = 0;
    uint32_t texture = 0;
};
struct ListDraw;   // (vk_draw.cpp: its state and draw caches)
struct ListComp;   // (vk_compute.cpp: its compute state)
struct ListQuery;  // (vk_query.cpp: its counter and condition)
/// A pass's attachment (vk_pass.cpp)
struct Target {
    Image* im = nullptr;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;   // (UNDEFINED: no attachment there)
    VkImageAspectFlags aspect = 0;
    uint32_t level = 0, layer = 0, w = 0, h = 0;
};
/// A pass's formats, what a job's rendering secondary inherits (vk_pass.cpp's format table keeps them by pass key)
struct PassFormats {
    uint32_t n = 0;
    VkFormat color[8]{};
    VkFormat depth = VK_FORMAT_UNDEFINED, stencil = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags depth_aspect = 0;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    uint32_t w = 0, h = 0;   // (the size the job's draws assume: not part of the match)
    bool same(const PassFormats& o) const;
};
/// A list's recording state (vk_pass.cpp): the targets SetRenderTargets noted, whether the rendering is begun, the
/// clears waiting to be its load ops, and the NVN state clears and copies read
struct PassRec {
    bool noted = false, begun = false, rendered = false;
    int n = 0;
    Target color[8], depth;
    uint32_t w = 0, h = 0;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    bool inherited = false;   // (a job's secondary: the rendering is its caller's)
    uint32_t load = 0;   // (bits 0-7 colour, 8 depth, 9 stencil: cleared by the load op at the begin)
    VkClearValue clear[10]{};
    int32_t scissor[4]{};
    float viewport[4]{};   // (viewport 0, kept as the scissor is: a pass with no target is drawn over its area)
    bool bare = false;     // (SetRenderTargets set no target: a rendering with no attachments, the viewport's area, as NVN draws it)
    bool render_enabled = true;
    int64_t copy_stride = 0;
    uint64_t set_rt_at = 0;   // (its SET_RT's number in the list, for the dump's names)
    uint32_t drawn_at = 0;    // (passtime: the list's draws when its rendering began; the jobs executed in it, their draws, the first one's key)
    uint32_t jobs = 0, job_draws = 0;
    uint64_t job_key = 0;
    uint64_t last_prog = 0;   // (the program of its rendering's last draw, a job's executed in it included: the dump's
                              // pass identity; 0 after each rendering's end)
};
/// A list's commands in call order: its own command buffers and the callees (that have commands) between them
struct Seg {
    VkCommandBuffer cb = VK_NULL_HANDLE;
    const List* callee = nullptr;
};
struct List {
    std::atomic<int32_t> refs{1};   // (each holder of it, each caller that calls it, each submission not run yet)
    gpu_list_info info{};
    int32_t site = 0;   // (its kind's entry in the table of the 600-present line)
    uint32_t serial = 0;   // (its number among the run's lists: the verify capture's join of drawlog, blockdump and dump)
    mutable uint32_t logged = 0;   // (its draws and dispatches so far, drawn or skipped: the capture's draw number "dn")
    bool ended = false;
    uint32_t counts[CMD_COUNT_]{};   // (records by command kind; the recording thread's alone until it is ended)
    std::vector<FrameOp> ops;
    // (real command buffers; the recording thread's alone until it is ended)
    std::vector<Seg> segs;
    bool has_cmds = false;   // (it or a callee has a command buffer)
    bool draws = false;      // (it or a callee draws: a call of it begins its caller's rendering, as a draw does)
    CmdSlot* slot = nullptr;
    VkCommandBuffer cur = VK_NULL_HANDLE;
    uint64_t thread = 0;   // (the thread its command buffers come from)
    PassRec pass;
    uint64_t set_rts = 0;
    uint32_t last_op = 0, last_op2 = 0;   // (the ops before the one being handled, for logs)
    std::vector<DumpItem*> dumps;   // (debug.dump= its passes' copies, in order)
    std::vector<TexdumpUse> texdump;   // (debug.texdump= textures its rendering's draws sampled, copied as it ends)
    std::vector<FenceDraw> fence_draws;   // (hr.compare: its rendering's draws so far, a job's executed in it included)
    std::vector<FenceUse> fence_uses;     // (hr.compare: the consumer slots its rendering's draws sampled)
    std::vector<FenceInput> fence_inputs; // (hr.compare with input requests: every texture its rendering's draws sampled)
    ListDraw* dctx = nullptr;   // (made at its first state op)
    bool rec = false;         // (it records Vulkan commands: layer, gate, compute, head lists, and jobs with their pass's formats)
    bool secondary = false;   // (a job: one rendering secondary, cur, executed by its caller inside the caller's rendering)
    PassFormats fmt;          // (a secondary's: what it was begun with)
    VkCommandBuffer sec = VK_NULL_HANDLE;   // (a secondary, ended)
    bool packet = false;      // (load-time and unclassified lists: a packet, expanded into each caller at its call)
    DlCap* dl = nullptr;      // (debug.dlist: its commands as records, vk_dlist.cpp; begun in the capture's window)
    std::vector<uint8_t> pkt; // (the packet: per op {op, size} then the payload, 8-byte aligned; callees in place)
    uint32_t pkt_ops = 0;
    std::vector<ProgramRef> programs;   // (what its packet or its capture's records name)
    void hold(vk::Program* p) {
        if (p && (programs.empty() || programs.back().get() != p)) programs.emplace_back(p);
    }
    std::atomic<List*> submitted{nullptr};   // (a packet the game submits itself: the immediate list of its ops, list_for_submit)
    bool cap_drawn = false;   // (debug.capture= it renders into a 543x306 target)
    uint64_t counted = 0;     // (its bytes as counted to MO_M_LISTS)
    std::vector<const List*> executed;   // (secondaries executed in its renderings: their slots go with its submissions)
    // (vk_memory.cpp: the pools' regions its commands use, each held until the list is freed, which comes after the
    // last submission of it was sent: a region's memory outlives every list that recorded it)
    std::unordered_set<void*> mem_refs;
    void* mem_last = nullptr;
    uint32_t sec_draws = 0;   // (a secondary's draw ops so far: its first is timed apart)
    uint64_t last_prog = 0;   // (its last drawn program, a job's: its caller's pass takes it at the call)
    uint32_t n_drawn = 0, n_mesh = 0, n_step_a = 0;   // (its draws drawn, skipped as mesh draws, skipped by step A: per pass in the log)
    Dep wait;                       // (barriers and transfers' dependencies waiting for the list's next command)
    bool after_dispatch = false;    // (kAfterDispatch waiting for the list's next command that is not a dispatch)
    enum : uint8_t { DIRTY_GFX = 1, DIRTY_COMPUTE = 2, DIRTY_XFER = 4, DIRTY_ALL = 7 };
    uint8_t dirty = DIRTY_ALL;      // (engines with unflushed writes since the last barrier; starts full for prior lists)
    bool on_compute = false;        // (GPU_LIST_COMPUTE recorded on dev.compute_family for async compute)
    ListComp* cctx = nullptr;   // (made at its first compute state op)
    ListQuery* qctx = nullptr;  // (made at its first counter or condition op)
    // (a job's task step, two plain secondaries of its slot holding the compute work of its task+mesh draws: the
    // headers' reset and the indirect draws' header making (task_pre), then the task dispatches (task_cb). Its caller executes
    // them before the job, outside its rendering, a barrier after each. Open until the list ends; the times it was executed)
    VkCommandBuffer task_pre = VK_NULL_HANDLE, task_cb = VK_NULL_HANDLE;
    bool task_open = false;
    mutable std::atomic<int32_t> task_runs{0};
    std::atomic<bool> called{false};   // (a job: some list called it (lists_present's check))
    uint64_t made_at = 0;              // (a job: the present count when it ended)
};
/// The renderer's end of the engine's name of a list (libs/include/nn/gfx/gfx_CommandList.h)
inline List* open_list(nn::gfx::NativeCommandList* p) { return reinterpret_cast<List*>(p); }

void list_ref(List* l);
void list_unref(List* l);   // (any thread; the last one frees it and lets go of its callees)
/// The frame-level ops a submission of l runs, its callees' in place (l ended)
void list_flatten(const List* l, std::vector<const FrameOp*>& out);
/// The command buffers a submission of l runs, its callees' in place (l ended)
void list_buffers(const List* l, std::vector<VkCommandBuffer>& out, std::vector<CmdSlot*>& slots, std::vector<DumpItem*>* dumps);
/// A submission's work in its order: each item a command buffer or a frame-level op
struct SubItem {
    const FrameOp* op = nullptr;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    bool on_compute = false;   // (cb was allocated from dev.compute_family)
};
/// The command buffers and frame-level ops a submission of l runs, in their order, its callees' in place (l ended)
void list_items(const List* l, std::vector<SubItem>& out, std::vector<CmdSlot*>& slots, std::vector<DumpItem*>* dumps);
/// l handed to gpu_queue_submit (counted by its return address)
void list_submitted(const List* l);
/// The list a submission of l runs. A packet submitted by itself runs where it is submitted, as NVN runs a submitted
/// command list: its ops recorded into an immediate list at its first submission, kept with it for the next ones
List* list_for_submit(List* l);

/// Replay a pre-recorded load-time packet's typed command stream into a recording list (vk_cmd_api.cpp)
void cmd_replay_packet(List* l, const uint8_t* data, size_t size);
/// Shared lightweight sampled timing & bad-op counter for vk_cmd_api.cpp (vk_lists.cpp)
bool list_cmd_timed();
void list_cmd_ticks(uint32_t kind, uint64_t ticks);
void list_bad_op();

}  // namespace hsd
