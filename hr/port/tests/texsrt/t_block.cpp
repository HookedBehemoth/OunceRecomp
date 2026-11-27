#include "port/material_param_set.h"
#include "port/param_convert.h"
#include <cstdio>
#include <cstring>
namespace hr::port {
static uint8_t g_mem[0x400];
uint8_t* hook_nvn_buffer_map(uint64_t) { return g_mem; }
void hook_nvn_buffer_flush_mapped_range(uint64_t, uint64_t, uint64_t) {}
uint32_t hook_param_convert_unknown(uint64_t, uint8_t*, const uint8_t*, const void*, uint64_t) { return 0; }
int32_t hook_mu_material_count(const MatModelUnit&) { return 1; }
int32_t hook_mu_material_param_index(const MatModelUnit&, int32_t, uint64_t) { return 1; }
void hook_mu_material_param_set_call(uint64_t, float, MatModelUnit&, int32_t, int32_t) {}
}
using namespace hr::port;
int main(){
  // two params: 0 ns_tex_mtx1 (texsrt, store 0x300 → block 0x20), 1 p_world_wind_affect_ratio (float, store 0x160 → 0x35c)
  MatParamRecord recs[2]; recs[0].q00_convert=kConvertTexSrt; recs[0].h10_src=0x300; recs[0].b12_type=30;
  recs[1].h10_src=0x160; recs[1].b12_type=12;
  MatParamTable tab; tab.q20_records=recs; tab.h4a_count=2; const MatParamTable* tp=&tab;
  int32_t dst[2]={0x20,0x35c}; uint32_t shading_mask[1]={0};
  MatShading sh; sh.q10=&tp; sh.q60_dst=dst; sh.q80_mask=shading_mask;
  static uint8_t store[0x390]={0}; float v[5]={14.8f,14.8f,4.572762489318848f,0,0}; memcpy(store+0x304,v,20);
  uint32_t shared[1]={1}; uint32_t copies[2]={0,0}; MatBuffer bufs[2];
  Material mat; mat.q00=&sh; mat.s10.q00_shared=shared; mat.s10.q08_copies=copies; mat.s10.w10_copies=2; mat.s10.w14_words=1; mat.s10.w18=1; mat.s10.b1c_flags=1;
  mat.q40_buffers=bufs; mat.q48_values=store; mat.q60=0x390;
  MatModelUnit mu; mu.h14=2<<2; mu.q108_materials=&mat;
  model_unit_material_param_set_by_name(mu, 1.0f, 0);
  ubo_material_copy_write(mat, 1);
  extern uint8_t* hook_nvn_buffer_map(uint64_t);
  uint8_t* m=hr::port::hook_nvn_buffer_map(0); uint32_t w[6]; memcpy(w,m+0x20,24); for(auto x:w) printf("%08x ",x);
  uint32_t r; memcpy(&r,m+0x35c,4); printf("| +0x35c %08x | copies %x %x dirty %x h14 %x\n",r,copies[0],copies[1],mat.s10.b1d_copy_dirty,mu.h14);
}
