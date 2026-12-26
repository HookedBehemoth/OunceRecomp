/* The points where a game's patches take part in the runtime's own work. The game's patches (games/<game>/patches)
   define each. The runtime holds no game address or
   game behaviour: what a game needs at these points is in games/<game>/patches. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the frame and the window ---- */
int game_textures_settled(void);                              /* 1: the game streams no textures now (a benchmark's ready test) */
/* debug.rand=actor (libs/src/game/game_ActorRandom.cpp): the actors' random streams count from the frame after the next,
   in the game's update that reaches the anchor of a run's shots; or from the next, in the first one counted for an early freeze */
void game_streams_from_here(void);
void game_streams_from_next_frame(void);

/* ---- input ---- */
/* the mouse turning the game's camera itself: 1 captured, 0 not; -1: no such camera now (the mouse is the right stick) */
int game_mouse_camera(void);
/* 1 while the game loads a map (an input recording's reads in a load do not count: a load's length varies from run to
   run); 0 in play or not known */
int game_loading(void);
/* a line of the game's state that input the game was given decides (an input recording's check that a replay keeps to
   the recorded session: the player camera's angles and position); 0 when not known */
int game_state_text(char *out, size_t cap);
#ifdef __cplusplus
}
#endif
