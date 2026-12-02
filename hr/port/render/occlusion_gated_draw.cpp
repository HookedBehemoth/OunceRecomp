// Verified against 0x800955a0 .. 0x80099440 by line on 2026-11-27: 0 deviations fixed
//
// The instance's uniform bind draw_occlusion_gated_b inlines (the rest of the function: libs gsys::DrawOcclusionGated).
// Kept for the terrain and foliage ports, which inline the same bind.
#include "port/render/occlusion_gated_draw.h"

namespace hr::port::render {

namespace {

uint32_t add_w(uint32_t a, uint32_t b) { return a + b; }

/// One stage's bind of the object's range: the uniform block's bind and the storage block's bind are inlined as the
/// NVN calls, any other bind is called. The bind slot is re-read for each stage (e.g. 0x800960ac).
void bind_stage(const UniformObject& obj, uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address,
                uint64_t size) {
    const uint64_t function = obj.vtable->bind;
    if (function == kUniformBlockBind) command_bind_uniform_buffer(cmd, stage, slot, address, size);
    else if (function == kStorageBlockBind) command_bind_storage_buffer(cmd, stage, slot, address, size);
    else uniform_object_bind(function, &obj, cmd, stage, slot, address, size);
}

}  // namespace

/// The member `element` of the object's current copy, at base + aligned size · (elements · copy + element), bound at
/// the stages the location word names. The aligned size is (size + a − 1) & −b with a and b two calls of the
/// alignment slot (inlined for the uniform and the storage block; after an unknown first call the slot is re-read).
/// The alignment runs before the word is tested; no bind at all for LocationWord::kNone. The mode byte picks the
/// stages (LocationMode); the test of b2 for the fragment stage also runs, never true, in the modes other than
/// kGraphics, kMesh and kAllStages (0x80097a88, 0x80097b40). The three copies: 0x80095738..0x80095860 (queried
/// loop), 0x80095b34..0x80095cac (gated loop), 0x80095ff0..0x80096124 (plain loop), each with its out-of-line blocks
/// 0x800962bc.. / 0x80096d20..
void uniform_object_bind_location(const UniformObject& obj, uint64_t cmd, uint32_t element, uint32_t location) {
    // 0x80095ff4..0x80096020, 0x80096d20..0x80096d60, 0x80098b04..: the aligned size
    const uint32_t copies = obj.copies;
    const uint64_t base = obj.base_address;
    const uint32_t elements = obj.element_count;
    const uint32_t size = obj.size;
    uint64_t function = obj.vtable->alignment;
    uint32_t padded;
    uint32_t alignment;
    if (function == kUboAlignmentGet) {
        padded = add_w(size, kUboAlignment - 1);                          // add w, #0xff
        alignment = kUboAlignment;
    } else {
        uint32_t first;
        if (function == kSsbAlignmentGet) {
            first = obj.storage_alignment;                                // (function stays: g_84cb4fa8 holds it)
        } else {
            first = uniform_object_alignment(function, &obj);
            function = obj.vtable->alignment;                             // re-read after the call
        }
        padded = add_w(size, first) - 1u;
        if (function == kUboAlignmentGet) alignment = kUboAlignment;
        else if (function == kSsbAlignmentGet) alignment = obj.storage_alignment;
        else alignment = uniform_object_alignment(function, &obj);
    }
    // 0x8009602c..0x80096054: no location at all
    if (location == LocationWord::kNone) return;                          // cmn w, #1 (the four bytes re-joined)
    // 0x80096058..0x80096098: the address, the size (re-read), the slots
    const uint64_t index = (uint64_t)elements * (uint64_t)(copies >> UniformObject::kCurrentCopyShift) + element;
    const uint32_t member = padded & (0u - alignment);                    // neg; and
    const uint64_t address = (uint64_t)(uint32_t)index * (uint64_t)member + base;   // umaddl (the low 32 bits)
    const uint64_t bound_size = obj.size;
    const uint32_t mode = location >> LocationWord::kModeShift;
    const uint32_t b0 = location & 0xff;
    const int32_t slot0 = (int8_t)(uint8_t)location;                      // sxtb
    const int32_t slot1 = (int8_t)(uint8_t)(location >> LocationWord::kSlot1Shift);
    const int32_t slot2 = (int8_t)(uint8_t)(location >> LocationWord::kSlot2Shift);   // sbfx #16, #8
    const bool b1_set = ((location >> LocationWord::kSlot1Shift) & 0xff) != LocationWord::kNoSlot;   // bics
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & 0xff) <= 0xfe;   // b.lo; b.ls / b.hi
    switch ((LocationMode)mode) {
    case LocationMode::kGraphics:                                         // 0x8009609c..0x80096124
        if (b0 != LocationWord::kNoSlot) bind_stage(obj, cmd, ShaderStage::kVertex, slot0, address, bound_size);
        if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);
        if (b1_set) bind_stage(obj, cmd, ShaderStage::kGeometry, slot1, address, bound_size);
        return;
    case LocationMode::kMesh:                                             // 0x80096538..0x800965b8
        if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);
        if (b0 != LocationWord::kNoSlot) bind_stage(obj, cmd, ShaderStage::kTask, slot0, address, bound_size);
        if (b1_set) bind_stage(obj, cmd, ShaderStage::kMesh, slot1, address, bound_size);
        return;
    case LocationMode::kAllStages:                                        // 0x80097c04..
        if (b0 == LocationWord::kNoSlot) return;
        bind_stage(obj, cmd, ShaderStage::kVertex, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kFragment, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kGeometry, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kCompute, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kTask, slot0, address, bound_size);
        bind_stage(obj, cmd, ShaderStage::kMesh, slot0, address, bound_size);
        return;
    default:
        break;
    }
    // the other modes: the fragment test (never true here), then kCompute / kStage8
    if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);
    if ((LocationMode)mode == LocationMode::kCompute) {
        if (b0 != LocationWord::kNoSlot) bind_stage(obj, cmd, ShaderStage::kCompute, slot0, address, bound_size);
    } else if ((LocationMode)mode == LocationMode::kStage8 && b0 != LocationWord::kNoSlot) {
        bind_stage(obj, cmd, ShaderStage::kStage8, slot0, address, bound_size);
    }
}

}  // namespace hr::port::render
