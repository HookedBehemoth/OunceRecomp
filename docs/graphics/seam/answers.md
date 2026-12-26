# What game logic reads back

The game side of each read from the renderer. Marks: [overview](README.md#conventions).

| What | Producer | Game-side reader |
|---|---|---|
| Bone matrices, bounds, shape items, visibility | the game's world pass (`group_calc_job`, bit 3 of the scheduler), stage C | actors, the player, effects: in stage A, so one frame old (I) |
| The grass cut | libs, `FoliageCullContext::BeginFrame` | the items registered under the cut |
| The AI occlusion query | libs, `agl::VisibilityQuery::ReadResult` | the AI node "QueryGenericIsVisibleByOcclusionQuery" |
| The depth picks | libs, `DepthPicks::ReadItem` | registered items, U |
| The foliage gather lists | libs, `FoliageGatherList` | a debug listing (I) |
| The save picture | `ui_serialize_capture` → `texdata_serialize_jpg` | the save file: copied, waited for, encoded as JPG |

- **The grass cut.** One request is popped a frame from the ring b+0x20 (b = `[mgr+0x338]`); the result is read two frames
  later, and nothing waits for it. An item under the cut tells its actor's component `[[A+0x270]+0x1c0]`; an actor without
  it is deleted (`grass_cut_task_notify`). `f_82f142c0` reads the listener's queue and drops the item ("DropParam", I).
- **The AI query** (`occl_query_job`): posted at frame N, read at N + 2 (N + 1 in the short mode). Without a result the
  node keeps its last value.
- **The depth picks** (`gpu_result_block_b_read_all`): every pending item gets its calls each frame; there is no "no
  result".
- **The gather lists** keep each record with probability 128 / n from the global random generator `[g_84c9df08]`. So the
  GPU's count changes how many numbers the game's logic gets from it (C): two runs whose counts differ go apart.

Open: who pushes grass-cut requests, who registers depth picks, and what fills the capture pane's texture.
