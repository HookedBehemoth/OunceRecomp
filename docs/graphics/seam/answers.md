# What hr must answer

This page lists what game logic reads from the renderer once the engine's frame is off, and how hr answers each. The
readbacks are hr's: hr does not reproduce the engine's GPU result blocks, their formats or their latencies (exposure,
the depth analysis and shadow focus, the cull counts, light visibility, the env cube's SH, the gather lists and the
occlusion grid are renderer internals). hr owes only the value game logic consumes. T marks a traced fact (as C); see
the [seam overview](README.md#conventions).

## Priority

The rows are ordered by what breaks gameplay first when its answer is missing.

| # | What | Breaks when missing | hr's cost |
|---|---|---|---|
| 1 | Bone world matrices, bounds, shape items, visibility | held items, attachments, effects and physics targets at the origin or stale, from the first frame | none while bit 3 (`job_calc_runner`) keeps running on the engine's ModelUnits ([Retiring](retiring-the-engine-frame.md#how-to-stop-the-work)). Owed only if hr replaces the ModelUnit |
| 2 | The grass cut | cutting grass does nothing: the items and actors registered under it never get their event (T), and no drop follows (I) | a CPU test of each cut request against the registered items, then two calls |
| 3 | The AI occlusion query | AI that asks "is the target visible" gets a stale answer forever (T for the stale read) | a visibility test of a cylinder against hr's depth, written into one byte |
| 4 | The depth picks | each registered item gets a stale record every frame (T); who registers is U | hr's depth at a screen point, per item |
| 5 | The foliage gather lists | no gameplay reader found; the count shifts the global random sequence (T) | none until a reader is found: leave the counts at 0 |
| 6 | The save picture and captures | the save file's picture is stale or black (I) | none if the capture copies the frame buffer after hr's copy (U) |

No reader found stalls when no answer arrives. The serializer's `nvnQueueFinish` waits for the queue, which keeps
running for the UI (I). The risk is stale data: three readers re-read a GPU-written slot that nothing rewrites (rows
3, 4 and, for its count, 2).

## Model queries

**Who asks.** Direct and inlined callers of the ModelUnit slots. The inlined copies are found by the default-pointer
table entry (`re xref`), T.

| Query | Slot, default | Game-side readers (T for the sites, I for the system from callers and strings) |
|---|---|---|
| Bone world matrix | +0x78 `f_803a1360` (table 0x84ca30b0, 26 sites): `[[mu+0xf8]+0x20]` + 0x40·bone, with the cell offset added back when h`[mu+0x2fc]` bit 8 is set | `actor_update_a` → `f_80187c20` and `f_801881a0` (rigid-body targets: "target_mtx"); `actor_update_b` and `player_movement` → `f_80162aa0`; `player_movement` → `f_807ae470` (7 sites), `f_807ad650`, `f_807ad930`; `f_8011cad0` (AS property values); `f_802e4f40` (face animation: "Face_Eye_Blink"); `elink_ptcl_asset_calc` (effects); `foliage_actor_contacts_update`; `f_8018cdf0`, `f_800fb340`, `f_80930dd0`, `f_839f9590`, `f_8003d320`, `f_80120a70`. Engine-internal: `job_calc_runner`, `model_group_frame_update` |
| A bone's local matrix and scale | +0x68 `f_80923230` (C) | not listed |
| A bone's index by name, a bone's name, its parent | +0xd0 `f_835b5880`, +0xd8 `f_835b5970`, +0xa0 `f_809229f0`: read from the bfres skeleton (C) | not listed |
| Bounds | +0x2f0 `f_80ba37a0` (3,444 instructions; no table entry) | virtual only: U |
| Shape items | +0x1e8 `f_80517330` (h`[mu+0xf4]`), +0x1f0 `f_80517340` (`[[mu+0x158]` + 8·k]) | ModelComponent set-up (`f_83b36330` → `f_83b0fb50` → `f_83b12650`); `actor_model_state_update` → `f_831e65d0`; `model_instance_setup`; `f_8088a160`, `f_80889e50`, `f_831f96e0`, `f_80984a00`, `f_80c55150`. The rest are engine draw and cull code |
| Bone visibility | +0x98 `f_835b5860`: bit k of `[mu+0xe0]` | `f_8071bae0` (one site, an AS node) and virtual callers |
| Material visibility | +0xf0 `f_835b5a00`: a material's render-info word ≠ 0 | virtual only: U |
| On-screen and occluded state | no ModelUnit slot found for it among the slots read; game logic uses the [AI occlusion query](#the-ai-occlusion-query) | U |

**When.** The world pass runs in calc stage C (bit 3: `group_calc_job` from `job_calc_runner` and from
`model_group_frame_update` ← `cull_population_worker`, T). The readers above run in actor and player updates in stage
A. So stage A of frame N + 1 reads the matrices that stage C computed in frame N: **one frame old** (I from the frame
order). `model_unit_calculator_calc` also calls game delegates inside the pass
([Models](models.md#where-a-pose-crosses-the-seam)), and those need the matrices in the same pass.

**What form** (T):

- **World matrix:** 0x40 bytes a bone at `[[mu+0xf8]+0x20]`, columns, in world space less the cell offset
  mu+0x2d0..+0x2d8. The slot adds the offset back when h`[mu+0x2fc]` bit 8 is set.
- **Bounds:** a min / max box, float3 each. Initialised to ±FLT_MAX, then the union over the shape items of each
  shape's resource bounds, transformed by its bone's world matrix (`[SK+0x20]` + 0x40·bone, 0x80ba38c8). With
  argument bit 0 set, it skips shapes whose resource word +4 has bit 4 clear.
- **Shape items:** resource data, fixed after set-up.
- **Visibility:** bits that game code set itself (+0x90 for bones; the material word).

**What the engine computes it from.** All of it is CPU: the animation drivers, the world pass and the resource. No row
depends on a GPU result (T for the four getters and the bounds loop).

**hr's cheapest correct answer.** Keep the engine's ModelUnits and bit 3; then there is nothing to answer. If hr
replaces the ModelUnit, it owes all of them, from its own skeleton evaluation:

- The world matrices must be ready before stage A reads them.
- The fields of [the frozen layout](models.md#the-interface-hr-implements) must stay, or hr installs its own vtable so
  that every inlined guard falls back to the slot.

## The grass cut

T unless marked. b is the foliage culling object `[mgr+0x338]`; `cull_object_b_frame` 0x80586fd0 is its frame step,
run once a frame from `cull_frame_begin`.

**Who asks.** Pushers of the 0x3c-byte request ring b+0x20 (capacity +0x20, cells +0x28, read position +0x30). A
request holds a corner position, a float, a unit direction, a length, a word and a kind (0x805873f0..0x80587844).
Their code is U; the names point to the actors that swing at grass (I): "PlayerCutGrass" (`f_804caa80`), the AI
behaviour "ExecuteBehaviorCutGrass" (vtable 0x849a1680), and the movement-action parameter "IsCutGrass"
(`f_807a1be0`, `f_80fc6470`, `f_828c2cd0`).

**When.** `cull_object_b_frame` pops one request a frame. The receivers are event-driven: nothing waits for a reply,
so a same-frame answer is acceptable (I).

**A registered item** is an entry of one of two task lists, b+0x3f8 and b+0x490: its position at +0x10..+0x18, a
halfword id at +0x40, a state word at +0xc, and an owner at +0x60 whose `[+0x18]` is an actor.

**The engine's own path (C), for reference.** The ring at b+0x78 has b+0x64 copies (0x90-byte block objects); b+0x68
is the current one. One block carries both directions: the CPU writes the cut request into it and the GPU writes the
result into it.

| Step, each frame | Code |
|---|---|
| Flip b+0x68 (when b+0x64 > 1) | 0x80587180 |
| Read the count n (the block member at offset `[layout+0x34]`). When n != 0, write 0 back and flush | 0x805871d4..0x80587224 |
| For i < min(n, 0x80): the 0x20-byte record at member `[layout+0x64]` + 0x20·i | 0x805872c4..0x805873ac |
| Pop one request from the queue b+0x20 and write it into the same block | 0x805873f0..0x80587844 |

So the CPU reads an answer **two frames later** with the two copies (I for "the dispatch binds the current copy"). The
GPU writer is `cull_grass_cut_dispatch` 0x80582be0, a test of the cut shape against the placed grass. Each record: +0
a position (3 floats), +0xc a word, +0x10 flags, to +0x1f.

- **Flags bit 0 set: a registered item.** `grass_cut_task_match` 0x82c248a0 looks the record up in the task list
  b+0x3f8 when flags bit 1 is set, else b+0x490: an item matches when its position (+0x10..+0x18) equals the record's
  exactly and its halfword +0x40 equals the record's +0xc. Each match gets `grass_cut_task_notify` 0x82c23d00 (its one
  caller): item+0xc |= 1, and when item+0x60 is set, `f_82e39e40`: with A = `[[item+0x60]+0x18]` (an actor), the
  component `[[A+0x270]+0x1c0]` gets `f_803c8bb0`(component, 10, 0, 0), or, without that component, the actor is
  deleted (`f_800c6490`(A, 0)). The record is passed on only when a matched item's +0xc bit 0 was clear before.
- **Every record that passes** is copied into a free node of the listener `[b+0x18]` (0x20-byte nodes at +0xa8, free
  list +0xb0) and pushed on its queue +0x80 (`f_82c21c30`). Its readers are `f_82f142c0` (through `f_82c21b10`; it
  names "DropParam": the item drop of cut grass, I) and `f_80c64d60` (from `foliage_ctx_scene_setup`). The parameter
  names GrassCutEffectEmitRate and GrassCutBoost sit next to EnableGrassCut (I: the cut effects).

**hr's cheapest correct answer.** Pop the request yourself, at the same site, and test the cut shape on the CPU against
the two registered lists. For each item hit whose +0xc bit 0 is clear, before the game's next frame reads the item's
bit 0:

1. Call `grass_cut_task_notify` 0x82c23d00. This sets the bit and sends event 10, or deletes the actor.
2. Queue the record (position +0, id word +0xc, flags +0x10) on the listener `[b+0x18]` with `f_82c21c30`.

The grass hit by a cut but not registered is hr's own: its visual cut is render state.

**If missing.** The CPU reads the count n only when it is non-zero and writes 0 back. With the GPU stopped, n stays 0,
so nothing fires and nothing repeats. No item is ever cut. A feeder of the engine's block instead would have to write
n and the records into the copy that will be current two frames after the request, and leave n = 0 otherwise.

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

**The node (C).** `occl_query_job` 0x808251a0 is the per-frame function (vtable 0x84aaace0, slot +0x138) of a 0x50-byte
logic node (factory `occl_query_node_create` 0x80f26840, registered under the name hash 0x3396e549 by `f_81074250`).
Q = `[node+0x28]` is its query object. Each frame:

1. It writes the inputs into the query's draw component (+0x80..+0x90) and appends the query to the view's list
   (`[[[g_84c9e880]]+0x58]` + 0x60·b`[Q+0x21]`, the array at +0x58 of its +8 object). It marks the next ring slot (of
   b`[R+0xe]`, R = `[Q+8]`) as state 1.
2. `occl_query_result_read` 0x80825460 advances the three slot states (Q+0x22..+0x24): 1 → 2 → 3, or 1 → 3 when Q+0x20
   bit 2 is set (the list's byte +0x71 == 1). A slot at 3 is read: one u64 sample count at `[R+0x30]` +
   slot·h`[R+0xc]`·0x20 of the pool `[R+0x40]`. Then Q+0x20 bit 0 = 1 (a result arrived) and bit 1 = (count != 0).
3. When a result arrived, the node's bool is bit 1; otherwise it keeps its last value (node+0x20, 0 after
   construction).

**When.** `occl_query_job` runs per evaluation in the AI's job, stage A (I). The result of the query posted at frame N
is read at frame N + 2 (N + 1 in the short mode). AI logic of this kind tolerates the lag (I).

**What form.** IsVisible = (the query's sample count ≠ 0).

**hr's cheapest correct answer.** Test the cylinder (Center, Radius, Height) against hr's depth of the current or the
previous frame: one sample count or a CPU test against hr's occlusion data. Write the answer where
`occl_query_result_read` reads it, as Q+0x20 bit 0 (arrived) and bit 1 (visible), or replace that read.

**If missing.** The read keeps advancing its slots and reads the pool's last contents, so the answer freezes. A count
of 0 means "not visible".

A related node, "InScreen" (ports CheckRadius, Position; `f_80c72b30`, `f_80f5aa10`), is a camera test (I: no GPU path
seen). It needs nothing from hr unless it reads the engine's view, which is not traced.

## The depth picks

T unless marked.

**Who asks.** Items registered through the command ring at +0x150 of the pick object (`f_80701fa0` drains it, from
`f_80701dc0` ← `f_836eadb0`). The pushers and the items' classes are U.

**The engine's read (C).** `gpu_result_block_b_read_all` 0x80706610(x0, view), from `f_80706470` (no direct caller: U
when), walks three pick objects (`[x0+8]`, +0x10, +0x18). Each has a per-view record (0x158 bytes) with a list of
registered items (+0x120, count +0x130) and a two-copy result block (+0x80; the copy byte is +0x155). Per frame it
reads the copy that is not current and then makes it current (0x80706664, 0x80706680), so an item's result is **one or
two frames old** (I: the GPU side writes the current copy). For each item with byte +0x37 == 0,
`gpu_result_block_b_read` 0x807068e0 takes the 0x20-byte record at slot b`[item+0x35+copy]` and calls, by the item's
flag byte +8:

| Flag bit | Call | Argument |
|---|---|---|
| 1 | vfunc +0x18 | the record's qword +0x10 |
| 0 | vfunc +0x48 | the record |
| 2 | vfunc +0x28, then vfunc +0x38 | the linear depth z = n / (1 − (1 − n / f)·d), d = the record's float +0x18; then the world position of the screen point (item+0xc, item+0x10, both 0..1) at that depth, through the view's inverse (record +0..+0x3c of the per-view record) |

An item without flag bit 0 at +0x2c is unlinked after one read; state +0x28 goes from 1 to 2.

**hr's cheapest correct answer.** Call the same vfuncs with hr's linear depth and world position at the point. The
previous frame's depth is enough (I).

**If missing.** Stale records are delivered every frame: an old depth, or the near plane for zeroed memory (d = 0 gives
z = n). An item is never told "no result": every pending item gets its calls each frame. A one-shot item still gets
its single, wrong answer.

## The foliage gather lists

T unless marked.

**Who asks.** The listener `[b+0x18]` (flag +0x1b8, reader U) and `f_8324af20` (← `f_8324a1b0`, which uses the string
"Main"), which reads the entries through `f_82c1f210` and `f_82c1f310`. The latter reads entry names and distances, so
it is a debug listing (I).

**The engine's read (C).** `actor_records_read_a` 0x82c1d750 runs for the three lists b+0x80, b+0x1a8 and b+0x2d0
(GatherLeaf, GatherUndergrowth, GatherTurf). Each list has a two-copy flip (list+0x14 copies, list+0x18 current), so
the latency is **two frames**.

1. It reads eleven count words into list+0x30..+0x64 and writes 0 back to the block.
2. Only when the list's byte +0 is 1: n = the count at member `[layout+0x10]`, capped at 0x400. Each 0x40-byte record
   (member `[layout+0xa0]`) is kept with probability 128 / n (always when n ≤ 128), drawn from the global random
   generator `[g_84c9df08]` (xorshift, 0x82c1db84..0x82c1dba8). A kept record becomes a 0x44-byte entry of the
   double-buffered array list+0xc8 (count at list+0xbc..): a kind (0, 1 or 2), two flag bits, a position, two sizes
   scaled by the Res list tables `[[g_84c9f2c8]+0x120]`+0xbe8 / +0xbf8, and the rest of the record.
3. `cull_object_b_frame` then sets byte +0x1b8 of the listener `[b+0x18]` when the first list's array is not empty
   (0x80587548..0x80587564).

**hr's cheapest correct answer.** Nothing: with no records there are no entries, the listener's flag stays clear, and
there are no random draws. The count changes how many numbers the global random generator hands out, so matching the
game's random sequence matters only for comparing runs with the game, not for gameplay (I). Re-check once the
listener's reader is known.

## The save picture and captures

**Who asks.** `ui_serialize_capture` 0x80bd1820 (vtable slot 0x84bfdce0) when the game saves, through
`texdata_serialize_jpg` → `texdata_copy_to_buffer` 0x80bd22b0 (T). It is one-shot and synchronous (copy,
`nvnQueueFinish`, invalidate). The PNG and TGA serializers reach the same copy (C).

**What form.** The pane texture's texels, encoded as JPG (T).

**Source.** The texture that fills the capture pane is U (I: a copy of the frame buffer).

**hr's cheapest correct answer.** None, if that copy reads the frame buffer after hr's copy at step 9
([Presenting](presenting.md#the-replacement-point)). Otherwise hand the pane hr's picture.

## Open questions

- The grass-cut pushers.
- Which AI uses the occlusion query, and how often.
- Who registers depth picks, what the vfuncs do, and when the read runs.
- The gather listener's class and the reader of its entries and flag.
- The capture pane's texture source.
- The callers of the bounds slot (+0x2f0) and of the material-visibility slot.
- That the bone readers run in stage A of the next frame.
