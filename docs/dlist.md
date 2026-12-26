# Display lists: debug.dlist and ounce dlist

`debug.dlist=<present>[+<frames>]` records every NVN command of those frames as the game and libs recorded them, with who
issued it and what it reads, into `dlist/<present>.bin` in the run folder. `ounce dlist show|find|diff` reads the files (its options:
`ounce dlist`). `@<k>[+<frames>]` counts from the shots' anchor or the first present in play instead, so that two runs whose
loads took different times capture the same time after it.

```sh
ounce run oot --headless --seconds 32 --name hf --set fs.overlay=<field overlay> --set debug.dlist=1000+2
ounce dlist show oot/hf --depth 3          # frame 1000: submissions, lists, passes
ounce dlist find oot/hf@1001 --tex Water   # the commands that sample a texture named *Water*
ounce dlist show oot/hf 665                # command #665 whole: state, uniform blocks, storage buffers, vertices
ounce dlist diff oot/hf --ignore ubo,pc    # 1000 against 1001: what is drawn differently
ounce dlist diff work/oot/runs/a work/oot/runs/b   # two runs' first frames
```

## Find a wrong draw

1. `find --region x,y` (or `--tex`, `--rt`, `--issuer`) names the candidates; `find --skipped` those the renderer did not run, with
   its reason.
2. `show <frame> <n>` gives one command from the file alone. `--matrix 0:3@0:3,0:0@0x30` applies the model's matrix, then the
   view's projection, to each vertex: it is that product and nothing more, whatever the vertex stage does. In a gsys view
   block (13568 bytes) the projection is at 0x30.
3. In the [viewer](#the-viewer), step to it, mute or highlight it, or ask for a pixel's last writer.
4. What a fragment stage computes is not in the file: `debug.spvdump=<folder>` writes its values as `<key>.ir`, and
   `debug.fsprobe=<key>:<N>=<opcode>` makes it write up to three of them to colour target 0 (`show` gives the key:
   `prog = ... 1:<key>`). An input that is wrong where the vertices are right is the rasterizer's.

## What the capture holds

- An issuer is the labels of the boundary entries on the thread, the guest's return addresses and the host's. Most commands
  read as "libs ... in gsys::DrawShapeItem<...", even where libs called libs.
- Uniform blocks, vertices, indices and storage buffers (the first 64 KB of each) are copied at the present after the
  frame, as the GPU reads them after the game's later steps. What the GPU writes in the frame is there as it is after it,
  not as each command read it. Memory only the GPU reaches has a note and no bytes.
- `! <why>` after a command: the renderer did not run it.
- `texh=ubo`: the shader reads texture handles from a uniform block or a storage buffer (gsys' passes index the view's texture
  table so): the block's bytes name the texture, no slot does.

### The file

Binary: `HSDLIST\0`, a version, then the records (`Writer` in `libs/src/vk/vk_dlist.cpp`, read by
`ounce/builder/src/dlist_bin.rs`). `ounce dlist text <frame>` prints it, a line an item: `s` a submission, `l`/`k` ... `e` a list or
packet, `@` the issuer of the records after it, then state and work; the tables of issuers (`i`), texture objects (`x`), pool
textures (`t`), programs (`p`) and what their stages read (`pu`) follow.

## diff

- **Order.** Each frame is first put in an order that does not depend on how the job workers took the items: within a
  segment (cut at barriers, submissions, clears and changes of targets), commands that touch no common resource are
  sorted by content. Opaque depth-tested colour draws keep their order, since draws at equal depth decide the picture by
  order; `--loose` lets them commute. `ounce dlist order <frame> --at N` says why a command waits for another.
- Only the state a program reads is compared. State another list left is not (`--leaked`).
- `-` only in A, `+` only in B, `~` changed. A state difference is named at the first command it reaches only.
- `--ignore ubo,pc` leaves out the uniform bytes, which change every frame for animated things.
- Issuers align commands. A change that moves calls (a tail call, inlining) shows as many commands only in one frame as in
  the other and none changed: `--no-issuers`.
- Past 2048 edits it gives up and prints the first differing command: compare smaller parts with `find`.

### From frame to frame

These differ in the game itself: the environment cube (one face a frame, a cycle of 8), particles, `DrawEndViewImages`' point
(0 to 2 a frame), occlusion while the camera turns, the water simulation's steps, and the views' and models' uniforms.

### From run to run

Two ordinary runs do not compare equal: the global `sead::Random` is shared by all workers without a lock, and the camera
and Navi follow the load's length. `debug.seed` alone changes little of it. Compare frozen runs with `ounce check`, or the game's
code and libs' ports within one run ([below](#game-code-and-ports-in-one-run)).

## ounce check

`ounce check oot [--scenes S] [--ref <commit>]` freezes the world early (the scenario's `freeze early`, `debug.seed`,
`debug.rand=actor`), captures 4 frames and compares them with the stored capture of a reference build, by default the
branch's merge base with renderer-rewrite. The reference is built once in the main checkout's `work/statecmp/<commit>/` and
kept for every worktree.

Each difference gets a verdict: `known <name>` (`KNOWN` in `ounce/builder/src/check.rs`, today only `DrawEndViewImages`' point) or
`NEW`, with the command, the issuer and the block's offsets. The report is `work/oot/check/check.txt`; it ends with
`CHECK: PASS` or `CHECK: FAIL`.

- A difference that comes back is the change's, or one of our own faults: look for its cause, rather than run the
  check again until it passes.
- **A change of what is allocated** moves whole material groups, since the engine orders them by address. Rule `order`
  accepts that, but cannot see two opaque draws at one depth on one pixel: run the picture tests beside a check that names it.
- The frames depend on how many frozen frames went before, so the check counts them (`wait_until frozen`).
- `kokiri_outdoor` is not a default scene: two runs of one build still differ there. Open: the light clusters' depth range
  (the camera block's +0x950..+0x968, an atomic min and max over lights several threads add), the foliage's 1792
  +0x2b0/+0x330, `agl::OcclusionQuerySet::Draw`'s boxes.

### Ignore rules

`diff --rules` lets named rules explain words that differ between two frames of one frozen world; the diff ends with the
words each explained. A rule is for a difference the game itself makes, which no hold at its source can take out without
changing what the game draws. A renaming rule's values must stay one bijection over the frame: a port that writes 0 for
all is a difference.

| rule | explains |
|---|---|
| `frames` | a frame counter larger in B by one amount at every command: the counters start with the load's length |
| `address` | a host address at the same offset of the guest's memory |
| `turf-stack` | stack bytes the game's turf block uploads unwritten, where libs writes 0 |
| `serial`, `rowid`, `volume` (renamings) | numbers given in the order the loading threads made or registered things: models, placed instances, water volumes |
| `bindless` (a renaming) | the GPU addresses in the foliage's bindless block |
| `swap`, `order` (commands) | commuting draws that only traded places; both assume that no two opaque draws share a depth on a pixel |

## Game code and ports in one run

In a twin build (`ounce build oot --twin`), `debug.orig=<label>[,...]` (a trailing `*` a prefix, a leading `-` an exception)
names the replaced functions whose game body runs in the frames between the scenario's `code game` and `code ports`:

    wait_until settled 60
    freeze
    wait 30
    anchor
    wait 24
    code game
    wait 24
    code ports

With `debug.dlist=@0+72`, frames +0..+23 are libs' ports, +25..+47 the game's bodies, +49.. ports again: diff across the switch
and within one side. `debug.orig=*` does not run (libs' vfx keeps its own heaps): name the labels, or except `vfx_*`.

## The viewer

F9 in a window, or `debug.dlist_view=<present>[+<k>][x<n>]`, captures one frame and holds it: the game stands still while the
frame is recorded again each present, under a panel with the tree, the selection's state, a filter, and a view of any
texture as it is at the step. Keys: Left/Right a draw back or on (Shift: 10), Home the whole frame, H highlight, M mute, a
double click steps, F9 closes. A click in the view asks for the pixel's last writer.

For headless runs every control is a setting (`debug.dlist_*`, described in `--list-settings`). Numbers differ between runs, so
they also take `?<text>[+k]`, the first draw whose row or state holds the text:

```sh
ounce run oot --headless --seconds 32 --shots 60 --name dv --set fs.overlay=<overlay> \
  --set debug.dlist_view=1200+120 --set debug.dlist_step=?teeth_child+40     # shots from 1320 on: the pass up to #n
  --set debug.dlist_hl=?teeth_child-1                                        # one draw in magenta
  --set debug.dlist_mute=^?teeth_child                                       # the list holding the draw left out
  --set debug.dlist_follow=1 --set debug.dlist_diff=1                        # what #n changed in its target
  --set debug.dlist_follow=1 --set debug.dlist_pixel=960,540                 # who last changed that pixel
```

- What a frame carries over (exposure, a fluid step) is put back before each replay, but not memory only the GPU
  reaches: a replay can still drift through it, and a pixel's history can then be wrong.
- The pixel history finds a change of the value: a draw that wrote the same bytes is passed over.
- Not shown: multisampled and 3D images. Mesh draws are not highlighted.
