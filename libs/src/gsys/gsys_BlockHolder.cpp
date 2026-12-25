#include "gsys/gsys_BlockHolder.h"

namespace gsys {

// (each flushes the CPU's cache of the holder's block; the CPU and the GPU have one copy)
void BlockHolder::Flush() const {}             // (f_80366930)
void BlockHolderItem::FlushHolder() const {}   // (f_803636c0)
void BlockHolderJob::Run() const {}            // (f_839f4b50)

}  // namespace gsys
