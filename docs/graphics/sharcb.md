# agl shader archives (`.sharcb`, BAHS v11): where they are and open questions

Most programs of a frame that are not in a BFSHA (post effects, sky, lighting passes, compute) come from agl's shader
archives. The format is read by `tools/dump/sharcb.py` (programs, the option values of
each variation, each stage's binary and its reflection names); the layout is in its comments.

## Where the archives are

Unpack the SARCs with `tools/dump/sarc.py` (run from `tools/dump/`, so that it finds `zs.py`):

| SARC | Archives |
|---|---|
| `Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs` | `agl_common`, `agl_technique`, `agl_technique_pfx` (post effects), `_lght`, `_lght_lpp`, `_proc`, `_shdw`; also `agl_ndsr*.pck` (NDSR networks, not BAHS) |
| `Lib/gsys/gsys_resource...sarc.zs` | `common.sharcb` |
| `Lib/Terrain/tera_resource...sarc.zs` | `tera_common`, `tera_develop`, `tera_debug` |
| `Shader/ApplicationPackage...sarc.zs` | `AglShader.sharcb` (the game's own post programs: `hdr_compose`, local exposure, fog...), `FoliageShader.sharcb`, plus the four BFSHAs |

```
work/venv/bin/python -I tools/dump/sharcb.py AglShader.sharcb                                      # programs and options
work/venv/bin/python -I tools/dump/sharcb.py AglShader.sharcb --key 73320e720a317817 --dump out/   # one stage
work/venv/bin/python -I tools/dump/sharcb.py <folder> --index > index.tsv                          # every stage
work/venv/bin/python -I tools/dump/sharcb.py AglShader.sharcb --blocks --program volume_fog        # each block's members
work/venv/bin/python -I tools/dump/sharcb.py <folder> --blocks --block UboCtx                        # one block, all programs
```

On the Kokiri manifest frame, 80 of the 120 non-BFSHA programs have every stage in a BAHS archive. Most of the other
40 are compute programs (the SMAA chain, the async-compute list, Vfx3) in `agl_ndsr*.pck` or the particle sets
(`tools/shadercensus/seed.py` walks those).

## Open questions

- The reflection lists: their headers are read (`Sharcb.lists`), but a uniform's block is not recorded; `--blocks`
  assigns the uniforms to the blocks by order and offset, which a block whose first used member comes after the
  previous block's last could get wrong. The listing without `--blocks` still finds names by checking each word against
  the string pool, a heuristic that can show a stray short name.
- The vfx shaders (the effect files' BNSHs) are not here: their nn::gfx reflection names blocks and samplers only, so
  a vfx block's members (gsys::VfxViewBlock, the custom slot NnVfx3CustomShaderConstantBuffer3) have no names in the
  game's files.
- The fourth word of an option entry.
- The three `{8, 0}` pairs after the options (empty in the programs seen).
