#pragma once

#include "agl/agl_DrawContext.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace gsys {

/// An object that holds a uniform block at +0x10 whose current copy follows a counter's (f_8036af00 picks the copy
/// and keeps its address in the block); its class is not known
struct BlockHolder {
    u8 reserved00[0x10];
    agl::UniformBlock block;             // +0x10

    /// The block's current copy flushed
    GUEST_REPLACE(block_holder_flush) void Flush() const;
};
static_assert(NN_OFFSETOF(BlockHolder, block) == 0x10);

/// An object of 0xd0 bytes, made by f_80d66fc0, that names a holder
struct BlockHolderItem {
    u8 reserved00[0xc0];
    const BlockHolder* pHolder;          // +0xc0

    /// Its virtual function +0x30: the holder's block flushed
    GUEST_REPLACE(block_holder_item_flush) void FlushHolder() const;
};
static_assert(NN_OFFSETOF(BlockHolderItem, pHolder) == 0xc0);

/// The object whose holder a job flushes (f_839f4dc0 writes the holder's block)
struct BlockHolderOwner {
    u8 reserved000[0x1b8];
    BlockHolder holder;                  // +0x1b8
};
static_assert(NN_OFFSETOF(BlockHolderOwner, holder) == 0x1b8);

/// A job queued by f_80377500 with two others (the second's runs write the holder's block, f_839f4dc0)
struct BlockHolderJob {
    struct Source {
        u8 reserved00[0x20];
        BlockHolderOwner* pOwner;        // +0x20
    };

    const void* pVirtuals;
    const Source* pSource;               // +0x08

    /// Its virtual function +0x0, its run: the owner's holder flushed
    GUEST_REPLACE(block_holder_job_run) void Run() const;
};
static_assert(NN_OFFSETOF(BlockHolderJob::Source, pOwner) == 0x20);
static_assert(NN_OFFSETOF(BlockHolderJob, pSource) == 0x08);

}  // namespace gsys
