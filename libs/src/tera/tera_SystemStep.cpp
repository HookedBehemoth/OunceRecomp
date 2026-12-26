#include "agl/agl_Layer.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "ounce/ounce_WorldFreeze.h"
#include "sead/sead_Heap.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_System.h"

namespace tera {

void DelayedBuffers::Buffer::Release() {
    block.Release();
    fields40[0] = fields40[2] = fields40[3] = fields40[4] = 0;
    if (items != nullptr) {
        sead::FreeOnHeap(items, nullptr);
        items = nullptr;
        item_count = 0;
    }
    fields78[0] = fields78[1] = 0;
}

void System::Step(bool isStopped, f32 step) {
    if ((flags & SystemFlag::Draw) != SystemFlag::Draw) return;
    nn::os::LockMutex(&mutex_a48);
    if (NN_UTIL_HAS_ANY(flags, SystemFlag::Runs)) {
        flags = flags & ~(SystemFlag::TimeStands | SystemFlag::LayersDrawn);
        if (isStopped) flags = flags | SystemFlag::TimeStands;
        if (NN_UTIL_HAS_ANY(agl::lyr::s_pLayerRenderer->flags, agl::lyr::LayerRendererFlag::Draw)) flags = flags | SystemFlag::LayersDrawn;
        if (NN_UTIL_HAS_ANY(flags, SystemFlag::FilesRenamed)) {
            UnloadAll();
            flags = flags & ~SystemFlag::FilesRenamed;
        }
        if (NN_UTIL_HAS_ANY(flags, SystemFlag::CountsFrames)) cascade_time += 1.0;
        if (!NN_UTIL_HAS_ANY(flags, SystemFlag::TimeStands) && !ounce::GetWorldFreeze().HoldsClocks()) time += f64{step};   // DEVIATION(world-freeze)

        if (streams != nullptr) {
            streams->PostDelayedLoads();
            if (streams->UpdateCompaction()) nn::os::AtomicRef<u32>(streams->failed_allocations).exchange(0);
            ++streams->clock;
        }
        graphics->CalcShownScenes();
        if (delayed_buffers->frames_left != 0 && --delayed_buffers->frames_left == 0) {
            for (DelayedBuffers::Buffer& buffer : delayed_buffers->buffers) buffer.Release();
        }
    }
    nn::os::UnlockMutex(&mutex_a48);
}

}  // namespace tera
