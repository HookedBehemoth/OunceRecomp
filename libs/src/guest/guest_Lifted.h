#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// The lifted code's side of the guest: the context's layout and the functions it calls by name, which are C's
extern "C" {
#include "a64.h"
}
