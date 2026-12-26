# The movie player

The title's and the intro's movies are AV1 in WebM, video only; the sound is a separate stream. The game reads the file and
chooses the frames; the host decodes (`libs/src/codec/codec_VideoDecoder.cpp`, dav1d in
[FFmpeg](../builder-plan.md#ffmpeg)). Labels: `movie_`, `ndve_`.

- **The decoder sets the pace of reading.** A thread fills the SDK's cache (5 MB high, 2.5 MB low) every 100 ms, another gives
  samples to the decoder and waits when it is full. So the host's decoder must refuse input at the hardware's queue length:
  if it took everything, the cache would run dry between two refills and the first seconds would jump.
- **The clock is the game's frame time,** not the sound and not the wall clock. Each update shows
  `floor(accumulated time / step)` frames on and drops the ones between. Nothing waits when the decoder is early.
- **The movies are drawn as decoded.** NDVE, the game's enhancement network, never runs: `game::PlayMovie`
  (`libs/include/game/game_Movie.h`) passes no resource for it, and its programs are not in the shader pack.
