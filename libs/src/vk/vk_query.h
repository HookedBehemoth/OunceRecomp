// Reports and render conditions on the GPU (docs/direct/architecture.md, "Reports and render conditions").
//
// NVN's counters are running GPU counters: ResetCounter zeroes one, ReportCounter writes {value, timestamp} to guest
// memory. Samples passed becomes Vulkan occlusion queries: from a reset the counter counts while the list renders, one
// query per stretch inside one rendering (a query cannot outlive the rendering it was begun in), and a report's value
// is the sum of the stretches since the reset. Every report also writes a timestamp query where it is recorded. The
// values reach guest memory at the end of the rendering they were recorded in (a job's: its caller's rendering), in
// the list's order: the queries' results are copied into the slot's buffer and one compute step writes each report's
// 16 bytes (report_resolve.comp) into the slot's out records, copied into guest memory once the submission completes
// (vk_readback.h), and into its pool's region when the address has one (render conditions read it). Query pools and
// the record buffer belong to the thread's command slot (vk_cmd.h) and are reset with it, on the host.
//
// SetRenderEnableConditional(mode, addr) renders when the counters at addr and addr + 16 are equal (0) or differ (1).
// The second word is written by the CPU only, and is 0 in every case seen (debug.condcheck counts the others), so
// the condition is conditional rendering on the low word of the first counter: non-zero renders (mode 1), or the
// inverse (mode 0). A condition is begun inside the rendering before a gated draw or clear and ended at the rendering's
// end, at a job's execution (RADV has no inherited conditional rendering) and at the next condition or render enable.
#pragma once

#include <cstdint>
#include <vector>

#include "vk_lists.h"
#include "vk_readback.h"

namespace hsd {

struct QSlot;   // (a command slot's queries and report records)
using CmdOf = VkCommandBuffer (*)(List*);

/// The device's extensions and features this needs (conditional rendering, calibrated timestamps)
void query_device_extensions(const std::vector<VkExtensionProperties>& exts, std::vector<const char*>& want, void**& tail);
/// After the device: functions, the resolve program, the clock calibration
void query_device_created();
/// The usage the pools' regions add (conditional rendering reads guest memory)
VkBufferUsageFlags query_window_usage();
/// A command slot reset (its GPU work done): its queries reset on the host, its records free
void query_slot_reset(QSlot* q);

/// Direct typed counter & conditional rendering calls of a list that records
void query_reset_counter(List* l, uint64_t type);
void query_report_counter(List* l, uint64_t type, uint64_t addr, bool rendering, CmdOf cmd);
void query_set_render_enable_conditional(List* l, int mode, uint64_t addr);
void query_set_render_enable(List* l);
/// Before a draw or a clear inside the list's rendering (or a job's secondary): the counter's query and the condition begun
void query_draw(List* l, VkCommandBuffer cb);
/// The same without the counter: before a draw that carries out a clear, whose samples NVN's counter does not count
void query_condition(List* l, VkCommandBuffer cb);
/// A clear is under a condition now (it cannot be a load op)
bool query_cond_wanted(const List* l);
/// Before the rendering ends (or a job's secondary ends): its query and condition ended
void query_suspend(List* l, VkCommandBuffer cb);
/// Outside a rendering: the reports recorded so far (and the executed jobs') written to guest memory
void query_flush(List* l, CmdOf cmd);
/// Before / after a job's secondary is executed in the list's rendering
void query_execute(List* l, VkCommandBuffer cb, const List* job);
void query_executed(List* l, const List* job);
void query_list_free(List* l);
/// The reports a submission of l writes (its callees' too): their 16 bytes for guest memory once it completes
void query_readbacks(const List* l, std::vector<ReadbackItem>& out);
void query_stats(char* out, size_t cap, double frames);

}  // namespace hsd
