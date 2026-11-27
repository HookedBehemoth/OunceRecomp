// Verified against 0x80296c30 .. 0x80297a58 by line on 2026-11-27: 0 deviations fixed
//
// ubo_object_bind 0x80296c30 (render/ubo_object_bind.h). No float operation. Exactness: the integer widths and
// signedness are the code's (the 32-bit madd of the element sum, sign-extended by sxtw before the 64-bit madd; the
// sign-extended slot bytes; the size zero-extended into x4/x5); the vtable's bind slot is re-read for every stage, the
// member size [obj+0x40] read twice (before the alignment, and once after the kNone test for the binds); every call in
// the code's order.
#include "port/render/ubo_object_bind.h"

namespace hr::port::render {

namespace {

// The image values of the compared globals (C, image.bin), the same functions as the adr constants
static_assert(kUboAlignmentGet == 0x8002a580 && kSsbAlignmentGet == 0x80365940);
static_assert(kUniformBlockBind == 0x8353e5d0 && kStorageBlockBind == 0x834bc160);

/// One stage's bind (each stage block, e.g. 0x80296dcc..0x80296e10 with its out-of-line blocks 0x80296ef4,
/// 0x802973d0, 0x80297438): [[obj]+0x50] re-read; equal to [UboBindGlobal::kUniformBlockBindSlot]:
/// nvnCommandBufferBindUniformBuffer (cmd+0x10 = 1 stored first; the inline method words when w[[g_84ca2dd8]] != 0
/// and 0x14 bytes are free, for every stage but compute and stage 8: the hook's business); equal to kStorageBlockBind
/// (the adrp + add constant, or [kStorageBlockBindSlot] in the mesh block's stage 6, 0x80297834):
/// nvnCommandBufferBindStorageBuffer through its pfn slot (no store); else the virtual bind
/// (obj, cmd, stage, slot, address, size).
void bind_stage(const UniformObject& obj, uint64_t cmd, ShaderStage stage, int32_t slot, uint64_t address,
                uint64_t size) {
    const uint64_t function = obj.vtable->bind;                           // ldr [x22]; ldr [x8, #0x50]
    if (function == kUniformBlockBind) command_bind_uniform_buffer(cmd, stage, slot, address, size);
    else if (function == kStorageBlockBind) command_bind_storage_buffer(cmd, stage, slot, address, size);
    else uniform_object_bind(function, &obj, cmd, stage, slot, address, size);   // blr x8 (x0 = obj, x1 = cmd)
}

}  // namespace

bool ubo_object_bind_member(const UniformObject& obj, const JobHolder& job, uint32_t location, int32_t element) {
    // ---- 0x80296c30..0x80296cb8 (0x80296ee8..0x80296ef0, 0x80297064..0x802970b0): the aligned member size ----
    const uint8_t copies = obj.copies;                                    // ldrb w20, [x0, #0x4a]
    const uint64_t base = obj.base_address;                               // ldr x19, [x0, #0x80]
    const uint16_t elements = obj.element_count;                          // ldrh w21, [x0, #0x48]
    const uint32_t size = obj.size;                                       // ldr w23, [x0, #0x40]
    uint64_t function = obj.vtable->alignment;                            // ldr x9, [x9, #0x28]
    uint32_t padded;                                                      // w23
    uint32_t alignment;                                                   // w0
    if (function == kUboAlignmentGet) {                                   // [kUboAlignmentGetSlot] (0x80296c7c)
        padded = size + (kUboAlignment - 1);                              // add w23, w23, #0xff
        alignment = kUboAlignment;                                        // mov w0, #0x100
    } else {
        uint32_t first;
        if (function == kSsbAlignmentGet) {                               // adr 0x80365940 (0x80296c8c)
            first = obj.storage_alignment;                                // ldr w0, [x22, #0x88]
            function = kSsbAlignmentGet;                                  // ldr x9, [kSsbAlignmentGetSlot]
        } else {
            first = uniform_object_alignment(function, &obj);             // blr x9 (0x80297074)
            function = obj.vtable->alignment;                             // re-read (0x80297078)
        }
        padded = size + first - 1u;                                       // add; sub w23, w10, #1
        if (function == kUboAlignmentGet) alignment = kUboAlignment;      // cmp x9, x24 ([kUboAlignmentGetSlot])
        else if (function == kSsbAlignmentGet) alignment = obj.storage_alignment;   // cmp x9, x25 (adr); re-read
        else alignment = uniform_object_alignment(function, &obj);        // blr x9 (0x802970a0)
    }

    // ---- 0x80296cbc..0x80296cd8: no bind at all (the word re-joined from its bytes: the same word) ----
    if (location == LocationWord::kNone) return false;                    // cmn w24, #1; cset ne at 0x80296da8

    // ---- 0x80296cdc..0x80296d14: the address, the size (re-read), the command buffer, the slots ----
    const uint32_t member = padded & (0u - alignment);                    // neg w11; and w11, w23, w11
    const uint32_t index32 = (uint32_t)elements * (uint32_t)(copies >> UniformObject::kCurrentCopyShift) +
                             (uint32_t)element;                           // madd w9, w21, w9, w3
    const int64_t index = (int64_t)(int32_t)index32;                      // sxtw x9, w9
    const uint64_t address = (uint64_t)member * (uint64_t)index + base;   // madd x21, x11, x9, x19
    const uint64_t bound_size = obj.size;                                 // ldr w20, [x22, #0x40] (zero-extended)
    const uint64_t cmd = job.command_buffer;                              // ldr x19, [x1, #0xd8]
    const int32_t slot0 = (int8_t)(uint8_t)location;                      // sxtb w2, w8
    const int32_t slot2 = (int8_t)(uint8_t)(location >> LocationWord::kSlot2Shift);   // sxtb w23, w10
    const int32_t slot1 = (int8_t)(uint8_t)(location >> LocationWord::kSlot1Shift);   // sxtb w3, w25 (per block)
    const bool b0_set = (location & LocationWord::kNoSlot) != LocationWord::kNoSlot;   // bics wzr, #0xff, w8
    const bool b1_set = ((location >> LocationWord::kSlot1Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    // the fragment test: W >> 25 >= 0x7f (b3 is 0xfe or 0xff; b.lo) and b2 << 24 != 0xff000000 (b2 != 0xff)
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const LocationMode mode = (LocationMode)(location >> LocationWord::kModeShift);   // lsr x9, x26, #0x18

    // ---- 0x80296dc4..0x80296ee4: kGraphics: b0 vertex, b2 fragment, b1 geometry ----
    if (mode == LocationMode::kGraphics) {                                // cmp w9, #0xff (0x80296d10)
        if (b0_set) bind_stage(obj, cmd, ShaderStage::kVertex, slot0, address, bound_size);      // 0x80296dc4
        if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);  // 0x80296e14
        if (b1_set) bind_stage(obj, cmd, ShaderStage::kGeometry, slot1, address, bound_size);  // 0x80296e80
        return true;
    }
    // ---- 0x80296f34..0x80297060: kMesh: b2 fragment, b0 task, b1 mesh ----
    if (mode == LocationMode::kMesh) {                                    // cmp w9, #0xfe (0x80296d18)
        if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);  // 0x80296f34
        if (b0_set) bind_stage(obj, cmd, ShaderStage::kTask, slot0, address, bound_size);        // 0x80296fb0
        if (b1_set) bind_stage(obj, cmd, ShaderStage::kMesh, slot1, address, bound_size);      // 0x8029700c
        return true;
    }
    // ---- 0x802970b4..0x802972c8: kAllStages: b0 at vertex, fragment, geometry, compute, task, mesh ----
    // (the slot kept at sp+0xc, [kUniformBlockBindSlot] loaded once into x23 at 0x802970d0)
    if (mode == LocationMode::kAllStages) {                               // cmp w9, #0xfb (0x80296d20)
        if (!b0_set) return true;                                         // 0x802970b8
        bind_stage(obj, cmd, ShaderStage::kVertex, slot0, address, bound_size);     // 0x802970c0
        bind_stage(obj, cmd, ShaderStage::kFragment, slot0, address, bound_size);   // 0x80297128
        bind_stage(obj, cmd, ShaderStage::kGeometry, slot0, address, bound_size);   // 0x80297184
        bind_stage(obj, cmd, ShaderStage::kCompute, slot0, address, bound_size);    // 0x802971e0
        bind_stage(obj, cmd, ShaderStage::kTask, slot0, address, bound_size);       // 0x8029721c
        bind_stage(obj, cmd, ShaderStage::kMesh, slot0, address, bound_size);       // 0x80297278
        return true;
    }
    // ---- 0x80296d28..0x80296d98, 0x802972cc..0x80297318: the other modes: the fragment test (never true: b3 is
    // neither 0xfe nor 0xff here), then kCompute: b0 compute; kStage8: b0 stage 8; any other mode binds nothing ----
    if (fragment) bind_stage(obj, cmd, ShaderStage::kFragment, slot2, address, bound_size);      // 0x80297350
    if (mode == LocationMode::kCompute) {                                 // cmp w9, #0xfd (0x80296d40)
        if (b0_set) bind_stage(obj, cmd, ShaderStage::kCompute, slot0, address, bound_size);     // 0x80296d48
    } else if (mode == LocationMode::kStage8) {                           // cmp w9, #0xfc (0x802972cc)
        if (b0_set) bind_stage(obj, cmd, ShaderStage::kStage8, slot0, address, bound_size);      // 0x802972d4
    }
    return true;
}

void ubo_object_bind(uint64_t object, const JobHolder* job, uint32_t location, uint32_t element) {
    (void)ubo_object_bind_member(*uniform_object_from_handle(object), *job, location, (int32_t)element);
}

}  // namespace hr::port::render
