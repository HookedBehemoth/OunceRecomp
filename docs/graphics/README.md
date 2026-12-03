# Graphics docs

Engine code that is not in libs yet, captures and open questions. The rebuilt engine code is in the
[libs reference](../../libs/docs/README.md).

Rules: the game's shaders stay, and are recompiled from the console's to SPIR-V. Commands are recorded once, in the
game's order. Anything not implemented stops the game (`hos_fatal`); nothing is skipped in silence.

- **The new renderer:** [the renderer library and the zoo](zoo.md), [the module in the game's process](hr-in-process.md),
  [the seam with the game](seam/README.md), [who owns what](responsibility.md)
- **Memory and files:** [GPU memory](memory.md), [texture fallback](texture-fallback.md), [shader archives](sharcb.md), [the UI](ui.md)
- **Open work:** [visible differences](open-work.md), [run requests](run-requests.md), [stand-in values](zoo-inputs.md)
- **Not in libs, by topic:** [shadows](shadows.md), [the post chain](post-chain.md), [frame passes](frame-passes.md),
  [pre-actor placements](pre-actor.md); the rest are beside this file
