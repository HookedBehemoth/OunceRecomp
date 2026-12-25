#include "nn/diag/diag_Log.h"

#include <algorithm>

#include "host/host_Log.h"

namespace nn::diag {

namespace detail {

void PutImpl(const LogMetaData&, const char* pText, u64 length) {
    constexpr u64 kLongest = 4000;
    length = std::min(length, kLongest);
    while (length != 0 && (pText[length - 1] == '\n' || pText[length - 1] == '\r')) --length;
    host::Log("game: %.*s", static_cast<int>(length), pText);
}

void AbortImpl() { host::Fatal("the game aborted (nn::diag::detail::AbortImpl)"); }

}  // namespace detail

}  // namespace nn::diag

namespace nn::detail {

void UnexpectedDefaultImpl() { host::Fatal("nn::detail::UnexpectedDefaultImpl"); }

}  // namespace nn::detail
