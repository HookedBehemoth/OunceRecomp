#include "guest/guest_Context.h"

#include "guest/guest_Memory.h"
#include "guest_Image.h"
#include "guest_Lifted.h"

namespace guest {

namespace {

struct FrameRecord {
    uint64_t next;
    uint64_t returnAddress;
};

}  // namespace

CallFrames GetCallFrames(const Context& context) { return {context.x[30], context.x[29]}; }

int CallFrames::Copy(uint64_t* pOut, int capacity) const {
    if (capacity < 1) return 0;
    int count = 0;
    pOut[count++] = returnAddress;
    uint64_t at = framePointer;
    while (count < capacity && at != 0 && (at & 15) == 0 && GetMemory().Contains(at, sizeof(FrameRecord))) {
        const FrameRecord record = At<FrameRecord>(at);
        pOut[count++] = record.returnAddress;
        if (record.next <= at) break;
        at = record.next;
    }
    return count;
}

}  // namespace guest
