# ELink: which effects exist, and where

ELink2 is game code (0x80120000.., `elink_*`), not in libs. It creates the emitter sets (esets), moves them and sets their
colour and parameters. The file is romfs `ELink2/elink2.Product.110.belnk.zs`; `tools/dump/elink.py <file> <user>` prints a
user (an actor name, or `Camera`), and its head has the layout. I: inferred.

## The runtime rules

- **Call types** (`elink_container_create` 0x80460e50): 0 Switch, 1 Random, 2 Random2, 3 Blend, 4 Sequence, 5 Grid, 6 Jump,
  7 Asset (one eset).
- **Blend** (0x80460be0) creates every child. It never reads a child's condition.
- **Switch** (0x804613c0, 0x804614c0) creates the first child whose condition holds, and only that one. Compare byte +5 of a
  condition: 0 ==, 1 prop > v, 2 >=, 3 prop < v, 4 <=, 5 !=.
- **Properties:** globals are the ELink system's (天候, 雨の遷移率, 曇りの遷移率, 環境エフェクトの種類, 時間 in hours);
  locals are per user instance, from `RSDB/XLinkPropertyTable`, 0 at first. Setters: `elink_set_float_prop_by_name`
  0x83befec0, `elink_set_float_prop_by_hash` 0x8019d000 (murmur3 of the UTF-8 name, seed 0).
- **`Always`:** `elink_instance_build` 0x83bf29b0 plays the user's call of that name, so its esets live as long as the actor.

## The Camera user

`camera_env_elink_update` 0x82678f80 plays `FieldEnvEffect` (a Switch on 環境エフェクトの種類, the area) and `CloudSet` (a
Switch on 雲環境の種類) whenever they are not alive. 画面上での水面の高さレート is written every frame, −1 without water on
the screen, which chooses the dry-land branches (`Env_Fog_00..02`, dust, grass, leaves).

## An eset's matrix (`elink_asset_matrix_update` 0x8013b4f0)

M = B·Rz·Ry·Rx·Scale, translation = B3x3 · Position + B's translation, every frame while the eset is alive; angles in
radians. B is the user's base matrix (I: the actor's or the camera's world matrix). The asset param Matrix picks the base:

| Matrix | Base used |
|---|---|
| 0, 1 | B as is |
| 2 | B without its scale |
| 3, 5 | identity rotation, B's translation and scale |
| 4, 6 | identity rotation, B's translation, scale 1 |

5 and 6 also rotate the position offset by B.

## Param values (`elink_param_value_resolve` 0x80127020)

A param word's high byte: 0 an index into the direct values, 1 a string, 2 a curve. A curve is a list of (x, y) points over
one property, linear between points and constant past the ends. The result is INFINITY when the table is missing; the
getters then use the param's default.

## Open

- What plays `2DVolumeFog` (Camera) and the keys of `Obj_Sun_A_01` (Sun, WaterCorona, HideCloud, Sunrise_Loop): no exe
  string has them. Try the callers of `f_804609e0`, `f_8045db00`, `f_80460630`.
- The writers of the area and 雲環境の種類 values (candidates: `f_80e3a970`, `f_80e90180`, `f_81002c60`, `f_80e8dee0`).
