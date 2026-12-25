/* The host's side of the engine's window (ounce_Presents.cpp), which nn::gfx::Window calls: the frames' pace, and what the host does
   at each present. C and C++ */
#ifndef HOS_WINDOW_H
#define HOS_WINDOW_H
#ifdef __cplusplus
extern "C" {
#endif

/* Before a frame is drawn into a window texture, one of `active` by turns: waits until the display frees it. (Here, not
   in the present: the game presents with locks held) */
void hos_window_acquire(int active);
/* The vsyncs a frame is to be shown for */
void hos_window_interval(int vsyncs);
/* After each present, on its thread */
void hos_window_presented(void);

#ifdef __cplusplus
}
#endif
#endif
