#pragma once
#include "cpu.h"
typedef struct {float pos[3],st[2];uint8_t color[4];} Vertex;
static inline void unpack_matrix_scalar(float m[16],uint32_t v){
 for(int k=0;k<16;k++)m[k]=(int16_t)H(v+2*k)+H(v+32+2*k)/65536.f;
}
static inline void unpack_vertex_scalar(Vertex *p,uint32_t v){
 for(int k=0;k<3;k++)p->pos[k]=(int16_t)H(v+2*k);
 p->st[0]=(int16_t)H(v+8);p->st[1]=(int16_t)H(v+10);
 for(int k=0;k<4;k++)p->color[k]=B(v+12+k);
}
static inline void map_uv_scalar(Vertex *p,int n,float sx,float sy,float s0,float t0){
 for(int i=0;i<n;i++){
  p[i].st[0]=p[i].st[0]*sx-s0;
  p[i].st[1]=p[i].st[1]*sy-t0;
 }
}
// Fast3D stores each 16.16 matrix as two big-endian arrays of halfwords.
// Joining the halves before conversion preserves the exact power-of-two scale.
#if defined(__ARM_NEON) && !defined(PW64_SCALAR)
#include <arm_neon.h>
static inline void unpack_matrix(float m[16],uint32_t v){
 const uint8_t *a=PTR(v&~1u);
 if((v&0x7ffffe)<=0x800000-64){
  for(int k=0;k<32;k+=16){
   uint16x8_t hi=vreinterpretq_u16_u8(vrev16q_u8(vld1q_u8(a+k)));
   uint16x8_t lo=vreinterpretq_u16_u8(vrev16q_u8(vld1q_u8(a+k+32)));
   uint16x8x2_t pairs=vzipq_u16(lo,hi);
   vst1q_f32(m+k/2,vcvtq_n_f32_s32(vreinterpretq_s32_u16(pairs.val[0]),16));
   vst1q_f32(m+k/2+4,vcvtq_n_f32_s32(vreinterpretq_s32_u16(pairs.val[1]),16));
  }
  return;
 }
 unpack_matrix_scalar(m,v);
}
static inline void unpack_vertex(Vertex *p,uint32_t v){
 if((v&0x7fffff)>0x800000-16||(v&1)){unpack_vertex_scalar(p,v);return;}
 uint8x16_t raw=vld1q_u8(PTR(v));
 int16x8_t fields=vreinterpretq_s16_u8(vrev16q_u8(raw));
 float32x4_t xyz=vcvtq_f32_s32(vmovl_s16(vget_low_s16(fields)));
 float32x2_t st=vcvt_f32_s32(vget_low_s32(vmovl_s16(vget_high_s16(fields))));
 // The fourth halfword is padding. Replace its slot with S in the next store.
 vst1q_u8((uint8_t*)p,vreinterpretq_u8_f32(xyz));
 vst1_f32(p->st,st);
 memcpy(p->color,PTR(v+12),4);
}
static inline void map_uv(Vertex *p,int n,float sx,float sy,float s0,float t0){
 float32x2_t scale={sx,sy},offset={s0,t0};
 for(int i=0;i<n;i++){
  float32x2_t st=vld1_f32(p[i].st);
  vst1_f32(p[i].st,vsub_f32(vmul_f32(st,scale),offset));
 }
}
#else
#define unpack_matrix unpack_matrix_scalar
#define unpack_vertex unpack_vertex_scalar
#define map_uv map_uv_scalar
#endif
