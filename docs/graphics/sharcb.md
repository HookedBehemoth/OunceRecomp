# agl shader archives (`.sharcb`, BAHS v11)

The 120 programs of a frame that are not in a BFSHA (post effects, sky, lighting passes, compute) come mostly from agl's
shader archives. `tools/dump/sharcb.py` reads them: their programs, the option values of each variation, each stage's
binary (control section + code, the seed's `.bin` format), and the names in each stage's reflection.

## Where the archives are

Unpack the SARCs with `tools/dump/sarc.py` (run from `tools/dump/`, so that it finds `zs.py`):

| SARC | Archives |
|---|---|
| `Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs` | `agl_common`, `agl_technique`, `agl_technique_pfx` (post effects), `_lght`, `_lght_lpp`, `_proc`, `_shdw`; also `agl_ndsr*.pck` (NDSR networks, not BAHS) |
| `Lib/gsys/gsys_resource...sarc.zs` | `common.sharcb` |
| `Lib/Terrain/tera_resource...sarc.zs` | `tera_common`, `tera_develop`, `tera_debug` |
| `Shader/ApplicationPackage...sarc.zs` | **`AglShader.sharcb`** (the game's own post programs: `hdr_compose`, local exposure, fog...), `FoliageShader.sharcb`, plus the four BFSHAs |

## Layout

| Where | Contents |
|---|---|
| `+0x00` | `"BAHS"` |
| `+0x04` | u32 11 (the version) |
| `+0x08` | u32 file size |
| `+0x14` | u32 the data start D (0x2000) |
| `+0x18` | u32 code blob size |
| `+0x1c` | u32 code blob start B |
| `+0x150` | the **string pool**: NUL-terminated names (attributes, uniforms, blocks, samplers, the archive's name). Reflection refers to names by their offset from `+0x150` |
| `D+0x150` | u32 the program table's offset (from `D+0x150`), u32 the stage count |
| `D+0x158` | the stage records, back to back |

Each stage record:

| Field | Contents |
|---|---|
| u32 | record bytes |
| u32 | kind: 0 vertex, 1 fragment, 3 compute, 4 task, 5 mesh |
| u32, u32 | |
| u64 | code offset in the blob |
| u32 | control bytes (0xd8) |
| s32 | the control section, from record+0x10 |
| then | the reflection lists; an embedded 0xd8 control section follows when it is not shared |

The program table is `{u32 bytes, u32 count}`, then each program:

- `{u32 bytes, u32 name bytes, u32 kinds (one bit per stage kind), u32 first stage}`;
- the name;
- the options block: `{u32 bytes, u32 count}`, then each option `{u32 bytes, u32 name bytes, u32 value count, u32 ?}`,
  its name and its values (NUL-terminated strings);
- three `{8, 0}` pairs, empty in the programs seen.

**Variations.** A program's stages run from its first stage to the next program's first. Each variation is one stage
per kind bit. Variation *v* selects the option values in mixed radix with the **last option varying fastest**. This
was checked on `hdr_compose`: the frame's tonemap fragment stage is variation 1920, which decodes to BLOOM_COMPOSE 2,
TONEMAPPING 1 and every other option 0. That matches its code: bloom added, the ACES curve, no gamma, no local
exposure. The first-fastest order gave contradictions.

**Reflection.** The record lists hold `{name offset, u32, u32}` triples. In the records checked:

| Entry | Second word | Third word |
|---|---|---|
| uniform block | 0 | its location (→ c(3+L)) |
| uniform | its block index | its byte offset in the block |
| sampler | 0 | its location (→ c2 + 0x20 + 8L) |
| attribute / varying | | its location |

The counts sit before each list. `sharcb.py` finds the triples by checking each word against the string pool (a
heuristic that can show a stray short name). Example, `hdr_compose` FS `73320e720a317817`:

```
HdrComposeParam        block, location 0 (c3)
cColorTransformRow0    block 0, +0x00
cColorTransformRow1    block 0, +0x10
cColorTransformRow2    block 0, +0x20
cBaseParam             block 0, +0x30      (.y = bloom exponent p, .z = scale k: blocks-sky-exposure.md)
cHDRImage              sampler location 0
cBloom                 sampler location 1
```

## From the manifest to the archives

A stage's key is the renderer's code key (FNV-1a over the 0xd8 control bytes, then the code area up to the control's
+0x44), the same key as the manifest's `codes` and the seed's.

`sharcb.py <folder> --index` writes one TSV line per stage: key, archive, program, variation, kind. 20,331 stages over
the 13 archives; 5 s.

On the Kokiri manifest frame:

- **80 of the 120 non-BFSHA programs** have every stage in a BAHS archive.
- **The other 40:** most are compute programs, such as the SMAA chain (`26fe0c70…`, `685adb41…`, `e7a39928…`), the
  async-compute list and Vfx3. They are in `agl_ndsr*.pck` networks or the particle sets (`tools/shadercensus/seed.py`
  walks those), not in BAHS.

The two programs that matter first:

| Program | Archive | Archive program | Variation | Stages |
|---|---|---|---|---|
| `e3e07e0e75b0b6ca` (tonemap) | `AglShader.sharcb` | `hdr_compose` | 1920 | VS stage 21 (variation 0; the VS is shared by 2,304 variations), FS stage 3862 |
| `3a53763824305ec8` (present copy) | | `agl_common`'s generic copy | | VS `xlu_snap` / `texture` variation 0, FS `texture` |

Commands:

```
work/venv/bin/python -I tools/dump/sharcb.py AglShader.sharcb                                      # programs and options
work/venv/bin/python -I tools/dump/sharcb.py AglShader.sharcb --key 73320e720a317817 --dump out/   # one stage
work/venv/bin/python -I tools/dump/sharcb.py <folder> --index > index.tsv                          # every stage
```

## Gaps

- The reflection lists' exact headers: the counts, and the meaning of each list's second and third word for
  attributes. The heuristic reads names well enough for the tonemap.
- The fourth word of an option entry.
- The three `{8, 0}` pairs after the options.
