# Graphics docs

Engine code that is not in libs yet, captures and open questions. The rebuilt engine code is in the
[libs reference](../../libs/docs/README.md).

Rules: the game's shaders stay, and are recompiled from the console's to SPIR-V. Commands are recorded once, in the
game's order. Anything not implemented stops the game (`hos_fatal`); nothing is skipped in silence.

- **The new renderer:** [the module in the game's process](hr-in-process.md),
  [the seam with the game](seam/README.md), [who owns what](responsibility.md)
- **The old renderer:** hr and the zoo are deleted (last commit `526ab61ce`). Where a page says "the old renderer" or
  "hr" did something, that is how it filled a gap: the game's own code for it was not read or not ported then
- **Memory and files:** [GPU memory](memory.md), [who holds a command list](list-lifetimes.md), [queues, fences, events and the window](submission.md), [fixed state, samplers, descriptors, programs](state-and-programs.md), [texture fallback](texture-fallback.md), [shader archives](sharcb.md), [the UI](ui.md)
- **Open work:** [open checks](open-work.md), [run requests](run-requests.md), [stand-in values](stand-in-values.md)
- **Not in libs, by topic:** [shadows](shadows.md), [the post chain](post-chain.md), [frame passes](frame-passes.md),
  [pre-actor placements](pre-actor.md); the rest are beside this file
