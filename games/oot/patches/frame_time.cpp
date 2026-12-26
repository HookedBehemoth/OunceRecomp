// Where the game counts time or frames: the frame's own time in place of the engine's whole steps (ounce_FrameTime.h), and the rounds
// that a loader works in
#include "guest/hos_guest.h"
#include "hos.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_FrameWhole.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce/ounce_WorldFreeze.h"
#include "patches.h"

// (module_calc's divide, whose module has the game's clock; the engine's other step is libs': agl::DisplayFrame::RunFrame. Both or neither
// take the frame's time, or the game's two clocks run apart)
PATCH_AT(0x80706cc4, word(0x1e201828), after, s8, frame_step, as(s1, base), as(s8, quotient), as(x19, module)) {
    ounce::SetGameClock(&At<const double>(module + 0xd58));
    return ounce::GetWorldFreeze().Step(base, quotient);
}

// (movie_player_update: its count after the add of one)
PATCH_AT(0x83b7c7c8, word(0x11000508), after, w8, movie_count, as(w8, count), as(x20, player)) {
    return count - 1 + ounce::TakeMovieFrames(player);
}

// (the rupees shown, which go to the wallet's count by a part of the step cut to whole ones: above 60 fps that was always 0)
PATCH_AT(0x80a88300, word(0x1e38000c), instead, w12, rupee_count, as(add(x19, 864), counter), as(s0, amount)) {
    return ounce::WholeFrames(reinterpret_cast<const void*>(counter), amount);
}

// (ui_text_letter_anim: the time that moves the letters' clock and the pauses' timer, not that of the page's end)
PATCH_AT(0x80b1e1bc, word(0x37201528), before, s0, text_time, as(s0, time)) {
    constexpr float kSpeeds[] = {1, 2, 4, 1e6f};   // (text_speed's choices; the last: the page at once, as the game's own skip does)
    return time * kSpeeds[host::GetSettings().Get(ounce::setting::TEXT_SPEED)];
}

// OptimizeChangeBanc's loop f_8002f7a0 walks the area's placed objects in rounds: the next at once, or after 16 ms when nothing was left to
// do, so how many a frame saw followed the PC. A test run gets a fixed count a frame (ounce_LoadHold.h, DEVIATION(load-hold))
extern "C" void hos_load_round(void);
extern "C" int hos_load_rounds_end(void);
PATCH_AT(0x8002f8d8, word(0xb9402e68), after, none, banc_round) { hos_load_round(); }
PATCH_AT(0x80032f24, word(0x94f0bfaf), instead, none, banc_sleep, as(x0, ns), as(k(0x80032f28), lr)) {
    if (!hos_load_rounds_end()) hos_sleep_logged(static_cast<int64_t>(ns), lr);
}
