#pragma once

// Empty and recording stand-ins: hr answers some of libs' engine functions with nothing (or with a note), because its own
// drawing does not need them. Code of the translated frame (hr.spine, docs/graphics/seam/frame-spine.md) runs on the game's
// objects, where doing nothing would be wrong without a sign: there a stand-in logs an error and ends the process.

namespace hr {

inline thread_local int t_translated_frame = 0;   // how deep this thread is inside the translated frame

/// Around each entry from the game into the translated frame
struct TranslatedFrame {
    TranslatedFrame() { t_translated_frame++; }
    ~TranslatedFrame() { t_translated_frame--; }
    TranslatedFrame(const TranslatedFrame&) = delete;
    TranslatedFrame& operator=(const TranslatedFrame&) = delete;
};

[[noreturn]] void stand_in_reached(const char* function);

}  // namespace hr

#define HR_STAND_IN()                                                            \
    do {                                                                         \
        if (hr::t_translated_frame) hr::stand_in_reached(__PRETTY_FUNCTION__);   \
    } while (0)
