# Port tests

Differential tests of hr/port/ against the engine's own code. They prove a port bit-exact on random and edge-case
inputs, and they are the safety net for the later readability pass that changes generated code (un-inlining, a
shared math header), where object-code identity no longer proves neutrality.

Each test runs the engine's instructions, transplanted from the game image, under `qemu-aarch64-static`, and runs
the port on the host with the same inputs. It then compares hashes or per-case outputs. The game image is not in
the tree: the generators read `work/re/oot/export/image.bin` (made by `tools/re/re --game games/oot export`). Run
the commands from the repository root unless a step says otherwise.

These tests still use the literal port names (hr/port/*.h at the top level). When the old headers are retired, they
move to the new names.

| Directory | What it checks | Status |
|---|---|---|
| a64/ | hr/port/a64.h's `frecpe_f32` and `fcvtzs_w` (float and double) against the A64 instructions, over all 2^32 float inputs plus 2·10^8 random doubles. `arm.c` runs the instructions under qemu, `host.cpp` runs the port. The two print the same hashes. | passes |
| rsqrte/ | `frsqrte` / `frsqrts` / `frecps` helpers against the A64 instructions, including NaN, the overflow single rounding (shape_billboard_matrix) and edge values. Freestanding programs: `test*.c` run under qemu; `t.c` is the host side. | passes |
| occluder_box/ | The occluder box test of cull_cpu_shapes against `ccs_submesh_occluded` (both inline copies, from 0x800a0980 and 0x800a0a7c, through 0x800a7f00): 400000 cases, both rectangle modes, the pyramid, the depth cells, NaN / inf / denormal inputs. With `gen_leaf.py`, also the leaves cull_frustum_aabb 0x80029240, cull_submesh_next_visible 0x800a8120 and cascade_box_test 0x836225e0 (300000 cases). | passes |
| crc32cx/ | hr/port/draw/shape_draw_state.cpp's `crc32cx` against the A64 CRC32CX instruction: 5·10^7 random / edge (crc, value) pairs plus fixed cases. `arm.c` (build with `-march=armv8-a+crc`) runs under qemu; `host.cpp` with `-Ihr` and shape_draw_state.cpp. Same output. | passes |
| logf/ | hr/port/math/logf.cpp's `math_logf` against the engine's logf 0x85750910 (with its table g_85c7e6a0), over all 2^32 float bit patterns plus fixed cases. `gen_asm.py <out.s>` writes the engine words in sections linked at their image addresses (`-Wl,--section-start=.eng_text=0x85750910 -Wl,--section-start=.eng_data=0x85c7e6a0`), `arm.c` runs them under qemu, `host.cpp` with `-Ihr` and math/logf.cpp. Same output. | passes |
| sincosf/ | hr/port/math/sincosf.cpp's `math_sincosf` against the engine's sincosf 0x857513e0..0x85751760 (with round() 0x85754d40 through its PLT stub 0x8581d6f0 / GOT slot 0x85e41260, the tables g_85c7f930..0x85c7fa70 and g_85b57d60), both outputs bitwise over all 2^32 float bit patterns plus fixed cases. `gen_asm.py <out.s>` writes the engine words in sections linked at their image addresses (`-Wl,--section-start=` for .eng_text=0x857513e0, .eng_round=0x85754d40, .eng_plt=0x8581d6f0, .eng_got=0x85e41260, .eng_tab=0x85c7f930, .eng_pi=0x85b57d60). `arm.cpp` runs them under qemu and compares in the same process against the port built for aarch64 (`clang++ --target=aarch64-linux-gnu -ffreestanding -nostdinc++ -isystem hr/port/tests/sincosf/a64inc -ffp-contract=off`; a64inc/ holds freestanding <bit> / <cmath> / <cstdint>), printing the deviation count; `host.cpp` with `-Ihr` and math/sincosf.cpp prints the same hashes. Run with `nice -n 19` (qemu side about 22 min). | passes |
| instance_draws/ | hr/port/render/instance_draws.cpp's 61 per-instance draws (keys 3..63, 0x836a9000..0x836b7fe0, 0x80523890) against the engine's functions emulated with unicorn (`emu.py`, NVN calls routed through their pfn slots, scenario grid `scen.py`: 29064 cases) and `port.cpp` with recording hooks; the two event logs are identical. `map.py` rebuilds the key → function map from the table 0x84c304a0; `norm.py` / `cmp.py` / `bits.py` group the normalized bodies (res.pkl in the current directory). Needs capstone and unicorn (work/venv). Run from the repository root. | passes |
| light_camera/ | hr/port/shadow/light_camera.cpp's `light_local_shadow_box` and `light_local_shadow_camera` against the engine's 0x8049def4..0x8049dfdc and 0x8049e160..0x8049ef60 emulated with unicorn (`emu.py <cases.bin> [n_box] [n_camera] [seed]`: the image's own code, the default camera / ortho / rotation classes, getNear / getFar stubs for a non-default class, all depth and rotation modes, kept and singular V, NaN / inf / ±0 / denormal inputs). `host.cpp` (`-Ihr` with shadow/light_camera.cpp) compares every byte of the light: floats NaN-class equal (host NaN payloads and the default NaN sign are not A64's), the rest bitwise. Needs unicorn (work/venv). 20000 + 20000 cases, seeds 1..3 and 7. | passes |
| local_shadow_sources/ | hr/port/shadow/local_shadow_sources.cpp's `light_local_shadow_sources` and `light_caster_bounds_add`, and local_shadow_entry.cpp's `local_shadow_frame_rect` / `local_shadow_end_viewport`, against the engine emulated with unicorn (`emu.py <cases.bin> [n_sources] [n_bounds] [n_rect] [n_end] [seed]`): light_local_shadow_update's camera terms 0x8049dde0..0x8049de7c then 0x8049df48..0x8049e174 with every out-of-line block (the three config getters stubbed to return the case's words, f_8002b0a0 from the image), light_caster_list_bounds 0x831e67d0 / 0x831e6804..0x831e68cc, pass_local_shadow 0x80256044..0x80256144 and 0x80258f0c..0x8025905c (all rotations). Random flags, types, modes, NaN / inf / ±0 / denormal inputs. `host.cpp` (`-Ihr` with shadow/local_shadow_sources.cpp and shadow/local_shadow_entry.cpp) compares every byte of the light (floats NaN-class equal), the rect words and the scissor arguments bitwise. Needs unicorn (work/venv). 20000 / 20000 / 5000 / 20000 cases, seeds 1..3 and 7. | passes |
| terrain_view_mask/ | hr/port/terrain/view_mask.cpp's `tera_view_mask_camera_planes`, `cull_occluder_rect_test`, `cull_occluder_box_test` and `tera_view_mask_build` against the engine's 0x8043e080, 0x834bcd60, 0x834bcf00 (with cull_occluder_rect_points 0x800a7f00) and 0x8043d720 emulated with unicorn (`emu.py <cases.bin> [n_planes] [n_rect] [n_box] [n_build] [seed]`: the image's code with pacibsp / retab patched to nop / ret, libc_memset and the deformable list's mutex calls done in Python; orthographic and perspective cameras with and without the far plane, the cascade gates and both cascade plane paths, the deformable walk, the occluder's inline and box paths, pyramid levels and depth cells, NaN / inf / ±0 / denormal inputs; a coverage count of the paths goes to stderr). `host.cpp` (`-Ihr` with terrain/view_mask.cpp and cull_occluder_rect_points.cpp) maps the data region at the emulator's address so the case pointers stay valid, converts the occluder to hr::port::Occluder, and compares the volume (floats NaN-class equal), the results and the mask bitwise. Needs unicorn (work/venv). 20000 cases of each kind, seeds 1..3 and 7. | passes |
| texsrt/ | The texture SRT converter `param_texsrt_mode0` against hr/model.cpp's srt_matrix, which explains a texture-matrix difference. `t_block.cpp` checks the material block write. Host-only, no engine code. | diagnostic |

## Building the qemu side

The flags come from the runs that verified the ports:

```
clang --target=aarch64-linux-gnu -ffreestanding -nostdlib -static -fuse-ld=lld -O2 -fno-builtin -fno-stack-protector \
      test.c -o test && qemu-aarch64-static ./test
```

For occluder_box:

1. Generate the engine code, which is game code and stays out of the tree:
   `python3 -I hr/port/tests/occluder_box/gen_asm.py <scratch>/eng.s` (and `gen_leaf.py <scratch>/leaf.s`).
2. Assemble `eng.s` and the hand-written exit stubs `tramp.s`:
   `clang --target=aarch64-linux-gnu -c`.
3. Link the objects with `arm.c` / `mem.c` (`arm2.c` for the leaves) using the flags above.
4. Build the host side, `host.cpp` / `host2.cpp`, with the hr_port flags and `-Ihr`.
5. `paste` the two outputs and look for differing lines.
