#include "gsys/gsys_BlockHolder.h"

namespace gsys {

void BlockHolder::Flush() const {
    block.FlushCurrentCopy();
}

void BlockHolderItem::FlushHolder() const {
    pHolder->Flush();
}

void BlockHolderJob::Run() const {
    pSource->pOwner->holder.Flush();
}

}  // namespace gsys
