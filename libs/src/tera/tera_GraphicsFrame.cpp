#include "gsys/gsys_ModelViews.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_System.h"

namespace tera {
namespace {

// The members of a view's cascade block
namespace CascadeMember {
constexpr s32 ScreenSize = 0;
constexpr s32 Depth = 1;
constexpr s32 MatrixA = 2;
constexpr s32 MatrixB = 3;
constexpr s32 Override = 4;
constexpr s32 MatrixC = 5;
constexpr s32 MatrixD = 6;
constexpr s32 Unk7 = 7;
constexpr s32 Time = 8;
constexpr s32 Seconds = 9;
}  // namespace CascadeMember

// The members of the frame block
namespace FrameMember {
constexpr s32 Polish = 0;
constexpr s32 Channels = 1;
constexpr s32 Switch5 = 2;
constexpr s32 Switch6 = 3;
constexpr s32 Switch7 = 4;
constexpr s32 Switch4 = 5;
}  // namespace FrameMember

void WriteWord(const agl::UniformBlock& block, s32 member, u32 value) {
    nn::util::CopyMemory(block.GetMemberData(member), &value, sizeof(value));
}

void WriteFloat(const agl::UniformBlock& block, s32 member, f32 value) {
    nn::util::CopyMemory(block.GetMemberData(member), &value, sizeof(value));
}

// A matrix's rows into an array member (the rows lie unaligned in the values)
void WriteRows(const agl::UniformBlock& block, s32 member, const f32 (*pRows)[4], s32 count) {
    u8* pData = block.GetMemberData(member);
    for (s32 i = 0; i < count; i++) {
        nn::util::CopyMemory(pData, pRows[i], sizeof(pRows[i]));
        pData += block.GetMemberStride(member) * sizeof(u32);
    }
}

f32 Bit(u32 word, u32 bit) { return (word & bit) != 0 ? 1.0f : 0.0f; }

}  // namespace

void GraphicsConfig::WriteFrameBlocks(const CascadeSystem* pCascades, const gsys::ModelView* pViews, u32 viewCount) {
    if (cascades != pCascades) return;
    const System& system = System::GetInstance();
    if (!NN_UTIL_HAS_ALL(system.flags, SystemFlag::Draw)) return;

    // The frame's copy of every cascade block
    block_copy = static_cast<u8>(1 - block_copy);
    const u32 blockCount = cascade_block_count;
    for (u32 i = 0; i != blockCount; i++) {
        cascade_blocks[i < cascade_block_count ? i : 0].block->SetCurrentCopy(block_copy);
    }

    nn::os::AcquireReadLock(&scenes_lock);
    for (Scene* scene : scenes) scene->BeginFrame();
    nn::os::ReleaseReadLock(&scenes_lock);

    for (u32 i = 0; i != viewCount; i++) {
        const gsys::ModelView& view = pViews[i];
        const u32 index = view.viewIndex < cascade_block_count ? view.viewIndex : 0;
        const CascadeBlockValues& values = cascade_blocks[index];
        const agl::UniformBlock& block = *values.block;
        const gsys::ViewCamera* camera = view.ppCameras[camera_choice->camera];

        // (the engine's fixed screen: 1280 x 720)
        block.WriteMember(CascadeMember::ScreenSize, {1280.0f, 720.0f, 1.0f / 1280.0f, 1.0f / 720.0f});
        block.WriteMember(CascadeMember::Depth, {camera->nearZ, camera->farZ, 1.0f - camera->nearZ / camera->farZ, 0.0f});
        WriteRows(block, CascadeMember::MatrixA, values.matrix_a, 4);
        WriteRows(block, CascadeMember::MatrixB, values.matrix_b, 3);
        const DrawOverride* pOverride = system.draw_override;
        if (pOverride == nullptr) {
            block.WriteMember(CascadeMember::Override, {0.0f, 1.0f, 0.0f, 0.0f});
        } else {
            block.WriteMember(CascadeMember::Override,
                              {pOverride->cascade_values[0], pOverride->cascade_values[1], pOverride->cascade_values[2], 0.0f});
        }
        WriteRows(block, CascadeMember::MatrixC, values.matrix_c, 4);
        WriteRows(block, CascadeMember::MatrixD, values.matrix_d, 3);
        WriteFloat(block, CascadeMember::Unk7, values.unk_100);
        WriteFloat(block, CascadeMember::Time, static_cast<f32>(system.unk_920));
        WriteWord(block, CascadeMember::Seconds, static_cast<u32>(static_cast<s32>(system.unk_920)));
        block.FlushCurrentCopy();
    }

    WriteFrameBlock(system);

    for (u32 i = 0; i != viewCount; i++) {
        const u16 viewIndex = pViews[i].viewIndex;
        const ViewSlotEntry& slot = view_slots[viewIndex < view_slot_count ? viewIndex : 0];
        if (!NN_UTIL_HAS_ANY(slot.flags, ViewSlotFlag::WritesViewFrame) || slot.view == -1) continue;
        nn::os::AcquireReadLock(&scenes_lock);
        for (Scene* scene : scenes) scene->WriteViewFrame(static_cast<u32>(static_cast<s32>(slot.view)));
        nn::os::ReleaseReadLock(&scenes_lock);
    }
}

void GraphicsConfig::WriteFrameBlock(const System& system) {
    // Written each frame while the system updates its views or the override asks, else once when the config asks
    const DrawOverride* pOverride = system.draw_override;
    const bool isUpdating = NN_UTIL_HAS_ALL(system.flags, SystemFlag::UpdateViews);
    const bool isAsked = pOverride != nullptr && (pOverride->mode & DrawOverride::Mode_WriteFrameBlock) != 0;
    if (!isUpdating && !isAsked && !NN_UTIL_HAS_ANY(flags, GraphicsConfigFlag::WriteFrameBlock)) return;

    const agl::UniformBlock& block = frame_block;
    if (pOverride == nullptr) {
        block.WriteMember(FrameMember::Polish, {0.0f, 0.0f, 0.0f, 0.0f});
        block.WriteMember(FrameMember::Channels, {1.0f, 1.0f, 1.0f, 0.0f});
        WriteWord(block, FrameMember::Switch5, 1);
        WriteWord(block, FrameMember::Switch6, 1);
        WriteWord(block, FrameMember::Switch7, 1);
        WriteWord(block, FrameMember::Switch4, 1);
    } else {
        constexpr SystemFlag kPolishFlags = SystemFlag::UpdateViews | static_cast<SystemFlag>(1u << 10);   // (the views updated and bit 10: all three)
        f32 polish = 0.0f;
        if ((pOverride->unk_14 & 1) != 0) polish = NN_UTIL_HAS_ALL(system.flags, kPolishFlags) ? 1.0f : 0.0f;
        const u32 mode = pOverride->mode;
        block.WriteMember(FrameMember::Polish, {polish, 0.0f, 0.0f, 0.0f});
        block.WriteMember(FrameMember::Channels, {Bit(mode, 1u << 1), Bit(mode, 1u << 2), Bit(mode, 1u << 3), 0.0f});
        WriteWord(block, FrameMember::Switch5, (pOverride->mode >> 5) & 1);
        WriteWord(block, FrameMember::Switch6, (pOverride->mode >> 6) & 1);
        WriteWord(block, FrameMember::Switch7, (pOverride->mode >> 7) & 1);
        WriteWord(block, FrameMember::Switch4, (pOverride->mode >> 4) & 1);
    }
    block.FlushElement(0);
    flags = flags & ~GraphicsConfigFlag::WriteFrameBlock;
}

}  // namespace tera
