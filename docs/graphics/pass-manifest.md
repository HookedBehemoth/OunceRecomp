# Pass manifest tool

`tools/dump/pass_manifest.py` lists what each program reads and joins it with one captured frame. Other tools use its
reflection index and code keys (`program_select.py`, `ptcl.py`, `sharcb.py`). The binding conventions it checked
(uniform block at location L = c(3+L), sampler at location L = texture word c2 + 0x20 + 8L, storage buffer at
location L = the driver bank's slot L) are in the zoo's binder (`zoo/render/renderer.cpp`, `zoo/render/translate.h`).

The output is in `work/graphics/manifest/` (not in git).

## Run it

```sh
work/venv/bin/python -I tools/dump/pass_manifest.py reflect work/dump/romfs          # 40 s; work/graphics/manifest/reflect/
ounce/target/release/ounce run oot --headless --exclusive --seconds 40 --name manifest \
  --set fs.overlay=$HOME/.local/share/ounce/oot/golden/kokiri_outdoor/overlay \
  --set debug.drawlog=1500 --set debug.pstats=1500
work/venv/bin/python -I tools/dump/pass_manifest.py join work/oot/runs/manifest     # manifest.json + Markdown summary
```

- `reflect` reads every BFSHA v9 shading model (`romfs/Shader/{Model,Foliage,TerrainGround,SceneMaterial}`, the
  ApplicationPackage's four `.bfsha`, `Layout2Shader/MergeShader`) through `tools/dump/bfsha.py`
  `ShadingModel.reflection()`. Each program's location tables have one i32 per stage, in NVN stage order: (vertex,
  fragment) or (fragment, task, mesh).
- `cbuf_usage` scans each stage binary for constant-buffer reads (LDC, ULDC, the ALU RegCbuf / CbufReg forms; decoding
  after `third_party/eden/shader_recompiler/frontend/ampere`). Per bank it records the end of the constant-offset reads
  and whether any read is indexed.
- Stage keys are code keys: FNV-1a over the 0xd8 control bytes, then the code.
- `join` groups the run's commands by (list kind, list lr, pass, target), orders them by GPU time and matches programs
  by code key. `manifest.json` has `passes`, `programs` (per stage and slot: block name, declared size, member count,
  `read_end`, `indexed`, samplers, storage buffers, what the draw log bound), `slot_check` and
  `reads_past_declared_size`.

## What archive reflection does not give

- Block member names and offsets exist only for `gsys_material` (129 members), `gsys_scene_material` (40), the
  SceneMaterial model's material block, and MergeShader's `opt` and `proceduralshapeshadow`. No member types anywhere.
- Every BNSH reflection record is 0x40 zero bytes (stripped).
- The agl / gsys / Terrain-lib `.sharcb` programs and particle BNSH have no BFSHA reflection; read them with
  `tools/dump/sharcb.py`.
- Storage buffers: names only.
- Two blocks are bound larger than declared: `gsys_environment` (1,824 declared, 16,960 bound, mostly indexed) and
  `gsys_skeleton` (48 declared, the 13,440-byte palette bound, always indexed). No archive program reads past its
  declared block at a constant offset.

## Open questions

- Short bindings: the draw log prints each uniform buffer's address but not its bound size, so "bound smaller than
  read" cannot be tested. Program `cac5e39c810dd741` (688 B read, 128 B bound) is not in the Kokiri frame. Testing it
  needs the bound size in the draw log (a renderer change).
