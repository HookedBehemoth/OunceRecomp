#include "gsys/gsys_Env.h"
#include "gsys/gsys_RmRootArg.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_GameState.h"
#include "gsys/gsys_SystemTask.h"
#include "nn/os/os_Atomic.h"
#include "ounce/ounce_WorldFreeze.h"
#include "sead/sead_Thread.h"

namespace gsys {

void RmRootArg::SetPicture() {
    if (const ounce::PixelSize size = ounce::GetWidePicture(); size.width != 0) picture = size;
    if (const ounce::PixelSize size = ounce::GetWideScene(); size.width != 0) scene = size;
}

void RmRoot::Step(const StepArg& arg) {
    constexpr s64 kMessageAsked = 0x4a8;

    s_pSystemTask->step = ounce::GetWorldFreeze().StopsClocks() ? 0.0f : arg.step;   // DEVIATION(world-freeze)
    s_FrameTime60 = s_pFrameTimer->frameTime * 60.0f;

    if (s_pConsoleMode->mode != consoleMode) {
        consoleMode = s_pConsoleMode->mode;
        for (const Record& record : GetRecords()) {
            const u32 index = static_cast<u32>(consoleMode);
            const u32 value = modeValues[index < 2 ? index : 0];
            if (record.pOwner != nullptr) TellConsoleMode(record.pOwner, record.pPipeline, &value, consoleMode);
        }
    }

    pLayers->ApplyRequests();
    for (Record& record : GetRecords()) {
        nn::os::AtomicRef<RecordFlag> flags(record.flags);
        if ((flags.load() & RecordFlag::AsksForLayer) == RecordFlag{} || (flags.load() & RecordFlag::HasLayer) != RecordFlag{}) continue;
        pLayers->AttachPipeline(record.pPipeline, record.layerName);
        flags.fetch_or(RecordFlag::HasLayer);
    }
    if (askedCount != handledCount) pThread->SendMessage(kMessageAsked, sead::MessageQueue::BlockType::NoBlock);
}

}  // namespace gsys
