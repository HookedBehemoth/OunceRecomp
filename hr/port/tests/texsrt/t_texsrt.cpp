#include "port/block/param_convert.h"
#include <cstdio>
#include <cstring>
#include <cmath>
namespace hr::port::block { uint32_t call_unknown_param_converter(uint64_t, uint8_t*, const uint8_t*, const void*, uint64_t) { return 0; } }
using namespace hr::port::block;
static uint32_t b(float f){uint32_t u;memcpy(&u,&f,4);return u;}
// hr/model.cpp srt_matrix, copied for the comparison
static void hr_srt(float sx,float sy,float rot,float tx,float ty,float o[6]){
    const float s = std::sin(rot), c = std::cos(rot);
    const float sin_part = 0.5f * s - 0.5f, cos_part = -0.5f * c;
    o[0]=sx*c; o[1]=-sy*s; o[2]=sx*s; o[3]=sy*c; o[4]=sx*(cos_part - sin_part - tx); o[5]=sy*(sin_part + cos_part + ty) + 1.0f;}
int main(){
  float sc[]={14.8f,8.0f};
  for(float s:sc){
    uint8_t src[24]={0}; float v[5]={s,s,4.572762489318848f,0,0}; memcpy(src+4,v,20);
    float o[6],h[6]; ubo_param_texsrt_mode0(o,src); hr_srt(v[0],v[1],v[2],v[3],v[4],h);
    printf("scale %g\n game-port:",s); for(int i=0;i<6;i++) printf(" %08x(%g)",b(o[i]),o[i]);
    printf("\n hr       :"); for(int i=0;i<6;i++) printf(" %08x(%g)",b(h[i]),h[i]); printf("\n");
  }
}
