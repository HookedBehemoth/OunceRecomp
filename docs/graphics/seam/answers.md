# What game logic reads back

What game logic reads from the renderer: model queries and GPU results. libs runs the engine's code that produces them,
so game logic gets what it got before; this page keeps the game side of each read, which libs does not encode. Marks are
in the [seam overview](README.md#conventions); T marks a traced fact (as C).

| What | Producer now | Game-side reader |
|---|---|---|
| Bone world matrices, bounds, shape items, visibility | the game's world pass (`group_calc_job`, bit 3 of the scheduler) on the game's ModelUnits | actors, the player, effects ([below](#model-queries)) |
| The grass cut | libs: `cull_frame_begin` → `FoliageCullContext::BeginFrame` (`gsys_Foliage.h`, `NotifyCut`) | the items registered under the cut; the drop of cut grass ([below](#the-grass-cut)) |
| The AI occlusion query | libs: `occl_query_result_read` → `agl::VisibilityQuery::ReadResult` (`agl_OcclusionQuery.h`) | the AI node "QueryGenericIsVisibleByOcclusionQuery" ([below](#the-ai-occlusion-query)) |
| The depth picks | libs: `DepthPicks::ReadItem` (`gpu_result_block_b_read` 0x807068e0) | registered items, U ([below](#the-depth-picks)) |
| The foliage gather lists | libs (`FoliageGatherList`) | a debug listing (I); the count shifts the global random sequence |
| The save picture and captures | the game: `texdata_copy_to_buffer` 0x80bd22b0 | the save file's picture ([below](#the-save-picture-and-captures)) |

## Model queries

Direct and inlined callers of the ModelUnit slots. The inlined copies are found by the default-pointer table entry
(`re xref`), T.

| Query | Slot, default | Game-side readers (T for the sites, I for the system from callers and strings) |
|---|---|---|
| Bone world matrix | +0x78 `f_803a1360` (table 0x84ca30b0, 26 sites): `[[mu+0xf8]+0x20]` + 0x40·bone, with the cell offset mu+0x2d0..+0x2d8 added back when h`[mu+0x2fc]` bit 8 is set | `actor_update_a` → `f_80187c20` and `f_801881a0` (rigid-body targets: "target_mtx"); `actor_update_b` and `player_movement` → `f_80162aa0`; `player_movement` → `f_807ae470` (7 sites), `f_807ad650`, `f_807ad930`; `f_8011cad0` (AS property values); `f_802e4f40` (face animation: "Face_Eye_Blink"); `elink_ptcl_asset_calc` (effects); `foliage_actor_contacts_update`; `f_8018cdf0`, `f_800fb340`, `f_80930dd0`, `f_839f9590`, `f_8003d320`, `f_80120a70` |
| A bone's local matrix and scale | +0x68 `f_80923230` (C) | not listed |
| A bone's index by name, a bone's name, its parent | +0xd0 `f_835b5880`, +0xd8 `f_835b5970`, +0xa0 `f_809229f0`: read from the bfres skeleton (C) | not listed |
| Bounds | +0x2f0 `f_80ba37a0` (`model_bounds_get`, 3,444 instructions; no table entry): the union of the shapes' resource bounds, each through its bone's world matrix | virtual only: U |
| Shape items | +0x1e8 `f_80517330` (h`[mu+0xf4]`), +0x1f0 `f_80517340` (`[[mu+0x158]` + 8·k]) | ModelComponent set-up (`f_83b36330` → `f_83b0fb50` → `f_83b12650`); `actor_model_state_update` → `f_831e65d0`; `model_instance_setup`; `f_8088a160`, `f_80889e50`, `f_831f96e0`, `f_80984a00`, `f_80c55150` |
| Bone visibility | +0x98 `f_835b5860`: bit k of `[mu+0xe0]` | `f_8071bae0` (one site, an AS node) and virtual callers |
| Material visibility | +0xf0 `f_835b5a00`: a material's render-info word ≠ 0 | virtual only: U |

All of it is CPU: the animation drivers, the world pass and the resource (T for the four getters and the bounds loop).
The world pass runs in calc stage C; the readers run in actor and player updates in stage A. So stage A of frame N + 1
reads the matrices that stage C computed in frame N: one frame old (I from the frame order).
`model_unit_calculator_calc` calls game delegates inside the pass ([Models](models.md#where-a-pose-crosses-the-seam)).

## The grass cut

b is the foliage culling object `[mgr+0x338]`. T unless marked.

- **Who asks.** Pushers of the 0x3c-byte request ring b+0x20 (capacity +0x20, cells +0x28, read position +0x30). A
  request holds a corner position, a float, a unit direction, a length, a word and a kind (0x805873f0..0x80587844).
  Their code is U; the names point to the actors that swing at grass (I): "PlayerCutGrass" (`f_804caa80`), the AI
  behaviour "ExecuteBehaviorCutGrass" (vtable 0x849a1680), and the movement-action parameter "IsCutGrass"
  (`f_807a1be0`, `f_80fc6470`, `f_828c2cd0`).
- **A registered item** is an entry of one of two task lists, b+0x3f8 and b+0x490: its position at +0x10..+0x18, a
  halfword id at +0x40, a state word at +0xc, and an owner at +0x60 whose `[+0x18]` is an actor.
- **What an item gets.** `grass_cut_task_notify` 0x82c23d00: item+0xc |= 1, and when item+0x60 is set, `f_82e39e40`
  (`grass_cut_owner_tell` in `engine_CallList.h`): with A = `[[item+0x60]+0x18]` (an actor), the component
  `[[A+0x270]+0x1c0]` gets `f_803c8bb0`(component, 10, 0, 0), or, without that component, the actor is deleted
  (`f_800c6490`(A, 0)).
- **The listener.** A record that passes is queued on `[b+0x18]` (`f_82c21c30`). Its readers are `f_82f142c0` (through
  `f_82c21b10`; it names "DropParam": the item drop of cut grass, I) and `f_80c64d60` (from `foliage_ctx_scene_setup`).
  The parameter names GrassCutEffectEmitRate and GrassCutBoost sit next to EnableGrassCut (I: the cut effects).
- **When.** One request is popped a frame; the result is read two frames later. The receivers are event-driven: nothing
  waits for a reply.

## The AI occlusion query

T unless marked.

**Who asks.** The AI query "QueryGenericIsVisibleByOcclusionQuery" (`f_82a27400`; vtable 0x84aaace0). Which actors'
AI use it is data (the AI files), U. Its ports (`f_80e75580`):

| Port | Offset | Direction |
|---|---|---|
| Center (float3) | +0x30 | in |
| Radius | +0x38 | in |
| Height | +0x40 | in |
| IsVisible (bool) | +0x48 | out |

**The node (C).** `occl_query_job` 0x808251a0 is the per-frame function (slot +0x138) of a 0x50-byte logic node
(factory `occl_query_node_create` 0x80f26840, registered under the name hash 0x3396e549 by `f_81074250`). Q =
`[node+0x28]` is its query object. Each frame it writes the inputs into the query's draw component (+0x80..+0x90),
appends the query to the view's list (`[[[g_84c9e880]]+0x58]` + 0x60·b`[Q+0x21]`), and reads the result. When a result
arrived, IsVisible = (sample count ≠ 0); otherwise it keeps its last value (node+0x20, 0 after construction). It runs
per evaluation in the AI's job, stage A (I). A query posted at frame N is read at frame N + 2 (N + 1 in the short mode).

A related node, "InScreen" (ports CheckRadius, Position; `f_80c72b30`, `f_80f5aa10`), is a camera test (I: no GPU path
seen).

## The depth picks

T unless marked.

**Who asks.** Items registered through the command ring at +0x150 of the pick object (`f_80701fa0` drains it, from
`f_80701dc0` ← `f_836eadb0`). The pushers and the items' classes are U.

**The read (C).** `gpu_result_block_b_read_all` 0x80706610(x0, view), from `f_80706470` (no direct caller: U when),
walks three pick objects (`[x0+8]`, +0x10, +0x18). Each has a per-view record (0x158 bytes) with a list of registered
items (+0x120, count +0x130) and a two-copy result block (+0x80; the copy byte is +0x155). Per frame it reads the copy
that is not current and then makes it current (0x80706664, 0x80706680), so an item's result is one or two frames old
(I). For each item with byte +0x37 == 0, `gpu_result_block_b_read` 0x807068e0 takes the 0x20-byte record at slot
b`[item+0x35+copy]` and calls, by the item's flag byte +8:

| Flag bit | Call | Argument |
|---|---|---|
| 1 | vfunc +0x18 | the record's qword +0x10 |
| 0 | vfunc +0x48 | the record |
| 2 | vfunc +0x28, then vfunc +0x38 | the linear depth z = n / (1 − (1 − n / f)·d), d = the record's float +0x18; then the world position of the screen point (item+0xc, item+0x10, both 0..1) at that depth, through the view's inverse (record +0..+0x3c of the per-view record) |

An item without flag bit 0 at +0x2c is unlinked after one read; state +0x28 goes from 1 to 2. Every pending item gets
its calls each frame: there is no "no result".

## The foliage gather lists

`actor_records_read_a` 0x82c1d750 reads the lists b+0x80, b+0x1a8 and b+0x2d0, two copies each, so two frames late. It
keeps each record with probability 128 / n, drawn from the global random generator `[g_84c9df08]`; then
`cull_object_b_frame` sets byte +0x1b8 of the listener `[b+0x18]` when the first list is not empty (0x80587548). The
readers: the listener (flag +0x1b8, reader U) and `f_8324af20` (← `f_8324a1b0`, the string "Main"), which reads entry
names and distances through `f_82c1f210` and `f_82c1f310`: a debug listing (I). The count changes how many numbers the
global random generator hands out (T).

## The save picture and captures

`ui_serialize_capture` 0x80bd1820 (vtable slot 0x84bfdce0) when the game saves, through `texdata_serialize_jpg` →
`texdata_copy_to_buffer` 0x80bd22b0 (T). It is one-shot and synchronous (copy, `nvnQueueFinish`, invalidate) and gives the
pane texture's texels as JPG. The PNG and TGA serializers reach the same copy (C). The texture that fills the capture
pane is U (I: a copy of the frame buffer).

## Open questions

- Who pushes grass-cut requests; which AI uses the occlusion query; who registers depth picks, and when they are read.
- The gather listener's class and reader; the capture pane's source; callers of slots +0x2f0 and +0xf0.
- That the bone readers run in stage A of the next frame.
