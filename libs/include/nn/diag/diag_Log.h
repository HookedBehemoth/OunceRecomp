#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The game's own log lines and aborts
namespace nn::diag {

struct LogMetaData;

GUEST_ANSWER_SDK(0, "no addresses: lifted code does not keep what the SDK would read them from") int GetBacktrace(u64* pOutAddresses, int capacity);

namespace detail {

GUEST_REPLACE_SDK() void PutImpl(const LogMetaData& metaData, const char* pText, u64 length);
GUEST_REPLACE_SDK() void AbortImpl();

}  // namespace detail

}  // namespace nn::diag

namespace nn::detail {

/// A switch reached a case that the SDK says cannot happen
GUEST_REPLACE_SDK() void UnexpectedDefaultImpl();

}  // namespace nn::detail
