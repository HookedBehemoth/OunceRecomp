# tools/dump

Readers and patchers for the game's own file formats. They read the dump in place and write only where you point them;
what they write is made from game files and stays on this PC. Run them with `work/venv/bin/python -I`; each script's
first lines say how. `.zs` files are decompressed with the game's dictionaries in `work/zsdic` (`ZSDIC=<folder>` for another).

| For | Script |
|---|---|
| A boot straight into a map (an `fs.overlay` folder; [testing](../../docs/testing.md#start-in-a-scene)) | `make_chisel_overlay.py` |
| The resource size table: raise a file's entry after you make it larger | `rstb.py` |
| Events, AI graphs | `evfl.py`, `ainb.py`; `ainb_patch.py` changes parameters and plugs |
| BYML (`byml_be.py` for both endiannesses), SARC, `.zs` | `byml.py`, `byml_write.py`, `sarc.py`, `zs.py` |
| Textures, models, shader archives | `bntx.py`, `bfres.py`, `bfsha.py` |
| Effects | `ptcl.py`, `elink.py` |
| Foliage placement, terrain, collision tiles | `flnt.py`, `tera.py`, `terrain_mesh.py`, `phive.py` |
| A run's block dump (`debug.blockdump`) | `blockdump.py`, read by `terrain_mesh.py` and `terrain_select.py` |
