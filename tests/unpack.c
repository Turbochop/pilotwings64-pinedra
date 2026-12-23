#include <time.h>
#include <stdio.h>
#include "cpu.h"
uint8_t ram[1<<23];
#include "unpack.h"
static uint32_t seed=1;
static uint32_t rand32(void){return seed=1664525*seed+1013904223u;}
static double stamp(void){
 struct timespec t;clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);
 return t.tv_sec+t.tv_nsec*1e-9;
}
enum { COUNT=256, REP=1800 };
static Vertex verts[COUNT], work[COUNT];
static float mats[COUNT][16];
#define LOOP(name,body) __attribute__((noinline,noclone)) static void name(void){body}
LOOP(mx,for(int i=0;i<COUNT;i++)unpack_matrix(mats[i],64*i);)
LOOP(mxs,for(int i=0;i<COUNT;i++)unpack_matrix_scalar(mats[i],64*i);)
LOOP(vx,for(int i=0;i<COUNT;i++)unpack_vertex(verts+i,16*i);)
LOOP(vxs,for(int i=0;i<COUNT;i++)unpack_vertex_scalar(verts+i,16*i);)
static float a=.999975f,b=.999575f,c=.0001f,d=.001f;
LOOP(uv,map_uv(verts,COUNT,a,b,c,d);)
LOOP(uvs,map_uv_scalar(verts,COUNT,a,b,c,d);)
static double measure(void (*fn)(void)){
 double start=stamp();
 for(int i=0;i<REP;i++)fn();
 return (stamp()-start)*1e9/(COUNT*REP);
}
int main(void){
 for(int i=0;i<sizeof ram;i++)ram[i]=rand32()>>24;
 for(int i=0;i<131072;i++){
  uint32_t v=(i<65536?i*64:rand32())&0x7fffff;
  if(i<65536){ram[v]=i>>8;ram[v+1]=i;ram[v+2]=i;ram[v+3]=i>>8;}
  else if(i>131040)v=0x800000-2*(131072-i);
  float ref[16],m[16];
  unpack_matrix_scalar(ref,v);unpack_matrix(m,v);
  if(memcmp(ref,m,64)){printf("matrix %u\n",v);return 4;}
  {
   unpack_vertex_scalar(work,v);unpack_vertex(verts,v);
   if(memcmp(work,verts,sizeof(Vertex))){printf("vertex %u\n",v);return 5;}
   float x=(rand32()&65535)/65535.f,y=(rand32()&65535)/65535.f;
   map_uv_scalar(work,1,x,y,x/3,y/5);map_uv(verts,1,x,y,x/3,y/5);
   if(memcmp(work,verts,sizeof(Vertex)))return 6;
  }
 }
 puts("PASS 131072 cases");
 void (*fns[])(void)={mxs,mx,vxs,vx,uvs,uv};
 for(int pass=0;pass<6;pass++){
  double ns[6];
  for(int j=0;j<6;j++){
   int i=j^(pass&1);ns[i]=measure(fns[i]);
  }
  printf("ns scalar/neon matrices %.1f %.1f verts %.1f %.1f uv %.1f %.1f\n",ns[0],ns[1],ns[2],ns[3],ns[4],ns[5]);
 }
 return 0;
}
