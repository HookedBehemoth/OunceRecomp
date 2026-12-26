/* Game patch: agl's NDSR upscaler keeps its stage and the one network OoT runs; the host chooses the upscaler
   (runtime/upscale.h).

   The main model scene makes its NDSR stage (gsys::ModelSceneConfigParam's CreateNdsr: Main True, UI False;
   gsys::InitSceneStages, f_80ea3890): a graphics scene's +0x1d58 layer holds it at +0x2f8, and the game drives it with no
   check that it exists (f_80ea3470, f_80ea3380).

   agl's resource set-up builds a network from each of three packs it finds (ndsr_networks_load), into the next free
   slot: agl_ndsr.pck (kind 1, fixed ratios, "two step" upscale), agl_ndsr_vr.pck (kind 2) and agl_ndsr_vr_light.pck
   (kind 3). "vr" is a variable ratio, not a stereo view: the layer's parameters (f_80cf8cc0) name the kind 2 ratio
   "vr_upscale_ratio", "倍率 (dynamic ratio)", beside "vr_enable_dithering" and "vr_sharpening_amount". The stage takes
   the kind its request asks for (ndsr_stage_pick_network: 1 kind 2, 2 kind 3, else kind 1), and pass_smaa_output
   evaluates only that network. OoT's request is a constant: the gfx set-up (gfx_scene_ext_setup) writes request 2 and
   ratio 12/7 over the module's defaults (1, 1.5) before the first frame, whatever the mode, so the stage always runs
   the vr_light network. The other two packs are left out here (the lookup answers "not there"), and with them their
   compute programs (game.toml shaders_left_out); vr_light lands in slot 0.

   A kind 3 network takes the render size from the 3D scale at any ratio (ndsr_stage_ratio_update through
   ndsr_network_out_size), so every render scale up to 1.0 has the game's network. With the stage entry's network flag
   pass_smaa_output resolves SMAA into "ndsr::smaa_output" (RGB9E5F) at the render size, and the network
   (hrhost::guest::RunUpscaleNetworkLight) takes it to the output.

   - Whether the network runs, and the host's upscaler in its place, is libs' (gsys::SmaaRenderer, hrhost/game_post_effects.cpp).
   - Above a 3D scale of 1.0 the view renders at the output's size times the scale (the stage's ratios stop at 1.0, and
     gsys::UpdateScene cuts the scale to the output's size): the host's upscaler takes it down. The render
     targets' pool grows for the scale at boot (games/oot/patches/oot_probes.c).

   Check that it applies: one line "ndsr: network 0 (kind 3, byte 0x12): 7 ratios: ..." at boot; with a host upscaler,
   "upscale: <name>, <in> to <out>" once. */
#include "patches.h"
#include "upscale.h"
#include "image_symbols.h"
#include <string.h>

/* ndsr_networks_load's lookups of agl_ndsr.pck and agl_ndsr_vr.pck in the agl archive (its vtable +0x48, the name's
   string at x1): -1, not there, so neither network is built */
PATCH_AT(0x80f713f8, word(0xd63f0100), instead, x0, ndsr_pack_left_out, as(x1, name_ref)) {   /* blr x8 */
    const char *name = GP(G64(name_ref));
    if (strcmp(name, "agl_ndsr.pck") && strcmp(name, "agl_ndsr_vr.pck"))
        hos_fatal(NULL, "ndsr: ndsr_networks_load looks up %s where a left-out pack was", name);
    return (uint64_t)-1;
}
PATCH_AT_SITE(0x80f71460, word(0xd63f0100), instead, x0, ndsr_pack_left_out, x1);   /* blr x8 */

GUEST_FN(0x80675040, x0, ndsr_stage_ratio_update, as(x0, uint64_t, stage), as(x1, uint64_t, size), as(x2, uint64_t, a2),
         as(s0, float, sx), as(s1, float, sy));

/* f_80674e70's render size from the stage (ndsr_stage_ratio_update(stage, the full size x1, 8, the 3D scale s0, s1)):
   above 1.0 the full size times the scale. The stage's ratios are 1.0 and up, so it takes the frame no larger than the
   output by itself; the flag rows above then send the larger frame through the upscaler, which takes it down */
PATCH_AT(0x80674f60, word(0x94000038), instead, x0, ndsr_render_size, guest(0x80675040), x0, x1, x2, s0, s1) {   /* bl ndsr_stage_ratio_update */
    const uint64_t size = ndsr_stage_ratio_update(x0, x1, x2, s0, s1);
    if (s0 <= 1.0f && s1 <= 1.0f) return size;
    const uint32_t w = (uint32_t)((float)(uint32_t)x1 * s0 + 0.5f), h = (uint32_t)((float)(uint32_t)(x1 >> 32) * s1 + 0.5f);
    return (uint64_t)w | (uint64_t)h << 32;
}
