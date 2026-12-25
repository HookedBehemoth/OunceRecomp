# Who calls NVN, and how to take it over in whole sections

**NVN** is the console's graphics API. The goal: no game function calls NVN any more, the 2D user interface included. Our
code (libs) then owns all memory the GPU uses, every upload, and every read of GPU results.

The inventory is generated: [nvn-ownership.tsv](nvn-ownership.tsv) has every game function that still names an NVN proc
(address, procs, size in instructions, callers, owner, section, the tests in which it called NVN, a short note). Read
it through `ounce nvn oot` (each section's totals: functions and instructions left, and of them those that called NVN
in a test), `ounce nvn oot --section <letter>` (a section's functions, largest first, with callers, tests and note) and
`--why <label>` (why a function is taken as libs' or not). What a function is and why it can't be cut is in its note in
`games/oot/labels.txt`; what libs has of a subsystem is on its [libs/docs](../../../libs/docs/README.md) page. Only the
coordinator recounts, at landing ([agents.md](../../agents.md#worktrees-and-landing)): `ounce nvn oot --write` rewrites
the TSV and nothing else, keeping the section and note columns (people's) by address.

**Owner** (the status column): `game`; `game, called by libs` (as the game's) or `game, hooked by libs` (its body
runs); `partly`, some known callers are libs'; `libs, not connected`, libs has code for it (the note says where) that
nothing connects; `libs (first count)`, libs' by the first count, read by hand (reached only through listeners and
tables libs answers itself, which the walk cannot follow), while no coverage run sees it call.

## The sections

A **section**: an object or class with its memory, update, upload, recording and read-back, replaced in one go.

| | Section | Covers | libs |
|---|---|---|---|
| A | submit | the frame's submits, fences, gate, list ends, command memory, the waits inside jobs | `agl_DriverQueuesSubmit.cpp`, `patches/frame_submit.c`; [gsys-frame](../../../libs/docs/gsys-frame.md) |
| B | present | the present, the window and its display buffers | `patches/frame_submit.c`, `pools.c` |
| C | resolution | dynamic resolution, the GPU time stamps and their read, the camera alpha read-back | [gsys-frame](../../../libs/docs/gsys-frame.md) |
| D | views | the per-view, environment and light blocks, the depth grid, the depth picks | [gsys-environment](../../../libs/docs/gsys-environment.md), [agl](../../../libs/docs/agl.md) |
| E | foliage | the foliage's frame, draws, load and blocks, and the GPU cull lists | [gsys-foliage](../../../libs/docs/gsys-foliage.md) |
| F | terrain | the terrain's drawer, views, frame blocks, texels and normal maps | [tera](../../../libs/docs/tera.md) |
| G | effects | Vfx3: sets, emitters, compute, draws, the nn::gfx wrappers they call | [vfx](../../../libs/docs/vfx.md), [gfx](../../../libs/docs/gfx.md) |
| H | cull | the CPU cull, the shapes' visibility words, occlusion queries and their memory | [gsys-culling](../../../libs/docs/gsys-culling.md) |
| I | models | shape, skeleton, material and instance blocks | [gsys-models](../../../libs/docs/gsys-models.md), [g3d](../../../libs/docs/g3d.md) |
| J | shape lists | command lists of shapes recorded once and called often | [gsys-models](../../../libs/docs/gsys-models.md) |
| K | mesh data | vertex and index data: terrain streams, agl's primitive shapes | [agl](../../../libs/docs/agl.md) |
| L | block helpers | uniform and storage blocks' buffers, map, flush, binds and ends | [agl](../../../libs/docs/agl.md) |
| M | pools | memory pools, heaps, the texture heap, transient targets | [agl](../../../libs/docs/agl.md), [gpu-memory](gpu-memory.md) |
| N | descriptors | the texture and sampler pools, texture views, samplers | [agl](../../../libs/docs/agl.md) |
| O | programs | shader files' memory and program creation | [agl](../../../libs/docs/agl.md) |
| P | textures | the texture heap's contents: loads, compaction, replacements, aliases, CPU-made tables | [agl](../../../libs/docs/agl.md) |
| Q | water and sky | water, fluid, fog and sky passes and blocks | [gsys-water](../../../libs/docs/gsys-water.md), [gsys-environment](../../../libs/docs/gsys-environment.md) |
| R | probes | the light probe block and the bake records | [gsys-lights](../../../libs/docs/gsys-lights.md) |
| S | shadows | local shadows | [gsys-shadows](../../../libs/docs/gsys-shadows.md) |
| T | 2d | layouts, text, HUD, the nn::gfx wrappers the pane draws call | [ui2d](../../../libs/docs/ui2d.md) |
| U | leftover draws | draws of no other section (cube filter, lines, colour copies, noise, stars, debug and sead primitives) and shared helpers; most go with their last caller | labels' notes |
| V | upscaler | the NDSR network objects and their pools; `patches/ndsr.c` replaces the network run | [gsys-post](../../../libs/docs/gsys-post.md) |
| W | movie | the movie's renderers; the decoder is libs' (`libs/src/codec/codec_VideoDecoder.cpp`) | `game_MovieRenderer.cpp` |
| X | captures | the save picture and the serializers' texture copies | [agl](../../../libs/docs/agl.md) |
| Y | boot | the device, queues, events, the proc table; last, once no game function holds an NVN object | [gfx](../../../libs/docs/gfx.md) |

**Order.** D before H (the cull reads views); H before I's per-frame part; J falls with H. L, M, N, O (bottom functions)
before P, K and R; their state goes last. E, F, G, T, W, X depend on no other section. U shrinks by itself. Y is last.

## How it is counted

`ounce nvn` (`ounce/builder/src/nvn.rs`) reads the tools/re export (`work/re/oot/export`):

1. **The procs.** The loaders look every NVN function up by its name's address and store the result to a fixed slot.
2. **Who calls one.** Each function's instructions in address order, with the values ADRP, ADR, ADD, MOV, LDR and LDP
   give a register: a load from a slot (directly or through the GOT) is a call of that proc, as is a BL to an NVN stub.
3. **What is libs'.** A replace row of the inventory (`work/oot/boundary.tsv`), a `PATCH_FUNC` without `orig`, a cut ([nvn-cuts.tsv](nvn-cuts.tsv):
   libs keeps it from running where no replace row says so). What may run is what is reached from the roots (what libs
   calls or hooks, functions nothing names, tables no code names) by calls, addresses taken and named tables.
4. **What ran.** A coverage build counts each proc call's guest return address (`libs/src/ounce/ounce_Coverage.cpp`; libs' carry none).
   A call from a function taken as libs' is printed (`ran, though libs'`: a wrong cut or replace).

## What it cannot see

| Cannot see | Effect |
|---|---|
| Calls through pointers (virtuals, callbacks, jobs) | a function reached by a pointer the walk cannot follow stays the game's |
| Writes with no NVN call (mapped memory that needs no flush, Vfx3's streams, GPU-computed data) | missing; [gpu-memory.md](gpu-memory.md) finds some |
| Wrappers | a section behind wrappers looks small: G and T above all |
| Proc pointers kept in a register across blocks | only the runs find such callers (procs marked `(run)`), in the scenes the tests play; a BLR through a wrapper names its caller |
| Whether a function the tests do not reach runs | saves, movies, other maps and menus the tests do not open: count runs before porting |
| The inlined NVN writer (the functions that test the word at 0x84ca2dd8) | off while the word is 0; the game stops at start if it is not ([frame-spine](frame-spine.md#how-translated-code-calls-nvn-and-the-game)) |
| The video decoder, system applets, the album, other system libraries | the runtime's, not in the image's code |
