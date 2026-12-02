# Terrain ports: what moved

The terrain is in libs ([tera](../../../libs/docs/tera.md)): the resource slots, the normal map, the height bounds, the
LOD ranges, the texture formats and the node tree are all there, with their tests. Notes that only labels cite:

- `tera_area_file_resource` 0x808fa230 is the loader's callback (vtable 0x84c77808 +0): the resource of area file record
  i, kind rotl8(byte 1, 3).
- `tera_residency_update` 0x80a3b500: libs `Residency::Update`.
- The descriptor of a type record: +2 texels (256), +4 border (2), +5 format, +6 flag word, +10.. the dependencies,
  +0x38 the type object. `f_802320b0` names the kinds 1 and custom from the component's +0x48 string, the bakes from its
  +0x50 (I: the file variant, as ".child").
- The stream manager `[g_84eb0cf8]`+0x80 owns a resource's state (+8, +0x14, +0x18); who writes the atomic words is not
  traced.
