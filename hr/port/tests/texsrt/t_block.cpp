#include "port/block/param_convert.h"
#include "port/model/material_param_by_name.h"
#include "port/model/types.h"
#include <cstdio>
#include <cstring>
static uint8_t g_mem[0x400];
// (render/cull_cpu_shapes.h's declarations, repeated: that header brings model/unit_draw.h, whose model::Material
// conflicts with model/types.h's using block::Material)
namespace hr::port::render {
void ubo_material_copy_write(block::Material& mat, uint32_t copy);
uint8_t* nvn_buffer_map(uint64_t nvn_buffer);
}  // namespace hr::port::render
namespace hr::port {
namespace render {
uint8_t* nvn_buffer_map(uint64_t) { return g_mem; }
void nvn_buffer_flush_mapped_range(uint64_t, uint64_t, uint64_t) {}
}  // namespace render
namespace block {
uint32_t call_unknown_param_converter(uint64_t, uint8_t*, const uint8_t*, const void*, uint64_t) { return 0; }
}  // namespace block
namespace model {
int32_t unit_material_count(const ModelUnit&) { return 1; }
int32_t unit_material_param_index(const ModelUnit&, int32_t, uint64_t) { return 1; }
void call_unit_material_param_set(uint64_t, float, ModelUnit&, int32_t, int32_t) {}
}  // namespace model
}  // namespace hr::port
using namespace hr::port;
using namespace hr::port::block;
int main(){
  // two params: 0 ns_tex_mtx1 (texsrt, store 0x300 → block 0x20), 1 p_world_wind_affect_ratio (float, store 0x160 → 0x35c)
  ParamRecord recs[2]; recs[0].converter=ConverterAddress::kTexSrt; recs[0].value_offset=0x300; recs[0].type=30;
  recs[1].value_offset=0x160; recs[1].type=12;
  ParamTable tab; tab.records=recs; tab.count=2; const ParamTable* tp=&tab;
  int32_t dst[2]={0x20,0x35c}; uint32_t shading_mask[1]={0};
  MaterialShading sh; sh.table=&tp; sh.block_offsets=dst; sh.shared_mask=shading_mask;
  static uint8_t store[0x390]={0}; float v[5]={14.8f,14.8f,4.572762489318848f,0,0}; memcpy(store+0x304,v,20);
  uint32_t shared[1]={1}; uint32_t copies[2]={0,0}; GfxBuffer bufs[2];
  Material mat; mat.shading=&sh; mat.dirty.shared=shared; mat.dirty.copies=copies; mat.dirty.copy_count=2; mat.dirty.words=1; mat.dirty.unk_18=1; mat.dirty.flags=1;
  mat.buffers=bufs; mat.values=store; mat.block_size=0x390;
  model::ModelUnit mu; mu.ring=2<<2; mu.materials=&mat;
  model::model_unit_material_param_set_by_name(mu, 1.0f, 0);
  render::ubo_material_copy_write(mat, 1);
  uint8_t* m=render::nvn_buffer_map(0); uint32_t w[6]; memcpy(w,m+0x20,24); for(auto x:w) printf("%08x ",x);
  uint32_t r; memcpy(&r,m+0x35c,4); printf("| +0x35c %08x | copies %x %x dirty %x ring %x\n",r,copies[0],copies[1],mat.dirty.copy_dirty,mu.ring);
}
