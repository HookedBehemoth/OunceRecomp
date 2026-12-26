# gsys: lights, probes and environment cubes

- **Which light is which.** The directional lights of `agl/EnvObjMgrParam/Main` are used by position in the list, not by
  name: 0 `dir_main`, 1 `dir_chara`, 2 `dir_chara_sub`, 3 `dir_chara_field_obj`, 4 `cloud_proj`, 5 `dir_chara_item`,
  6 `dir_chara_item_sub`, 7 `dir_static_shadow`, 8 `dir_add_spec` (names I). So the order does not depend on the scene.
- **Intensities come from the palette:** for lights 1 to 3 and 8 the palette value replaces the file's.
- **An unbaked shape** holds 0x02000000 in both bake words (c4 +0x84 and +0x88). A model shader then gets no ambient light
  at all from the probes or the diffuse cube: that is right, not a missing bake.
- **A bake word** is 0x80000000 | (the model's first record + the record base). The base is 1 + R·slot + R·S·i for data
  element i (0 AO and shadow, 1 irradiance). Kokiri: R = 0x1600, S = 16, two elements.
- **Which bake file wins.** An entry takes the first file, lowest level of detail first, that has the model's Guid. A fine
  file that arrives later takes the entry over. So the slot number does not matter.
- **Bake slots are history:** a leaving file frees its slot and the next file takes the lowest.
- **Cluster results are not repeatable** ([agl](agl.md)).
- **The probe cube** converges slowly: the copy blends two faces a frame with weight 0.2, about 20 blends to a value. A capture
  of the surroundings draws several frames of faces, then filters for one. The mips are copied, not filtered, by the copy.
- **The cube's eye** is the camera's look-at point (I). Near and far are 0.1 and 10000 for drawing, but 0.1 and 45 (100 in a
  dungeon mode) for culling.
- **Bake lights** are a third kind of light: `Bake/Light/<map>.bklight.zs`, drawn as small spheres into the cube faces, and
  into the scene where its flag is set.
