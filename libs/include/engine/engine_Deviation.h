#pragma once

#include "engine/engine_System.h"
#include "nn/os/os_Atomic.h"

// A deviation: a place where libs differs from what the game does. Each has a row in games/oot/deviations.tsv (its id,
// kind, the game's function, what differs and why) and is tagged where it is, so that `grep DEVIATION` lists them and
// ounce lint (ounce/builder/src/lint/deviations.rs) keeps the tags and the rows in step:
//   // DEVIATION(<id>)     a comment on the line, or within two lines of it
//   OUNCE_DEVIATION(<id>);  in code, on the path that deviates: the log says "deviation: <id>" the first time it runs
// An id is lowercase words joined by '-'.
#define OUNCE_DEVIATION(id)                                                       \
    do {                                                                          \
        static nn::os::Atomic<bool> s_deviationRan{false};                        \
        if (!s_deviationRan.load(nn::os::MemoryOrder_Relaxed) &&                  \
            !s_deviationRan.exchange(true, nn::os::MemoryOrder_Relaxed))          \
            ::engine::DeviationRan(#id);                                          \
    } while (false)
