#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "smoke_mask.h"

static uint8_t pixels[64*64*4];

int main(void){
 SmokeMask m;
 const SmokeRect c={13,27,1280,720};
 build_smoke_mask(&m,pixels);
 SmokeRect empty=smoke_bounds(&m,0,0,0,40,50,1024,700,c);
 assert(empty.w==0&&empty.h==0);
 memset(pixels,255,sizeof pixels);
 build_smoke_mask(&m,pixels);
 SmokeRect full=smoke_bounds(&m,1,1,1,-80,-20,2000,2000,c);
 assert(full.x==c.x&&full.y==c.y&&full.w==c.w&&full.h==c.h);
 memset(pixels,0,sizeof pixels);
 // Move a single minimally nonzero texel through the texture. Under each
 // rotation/reflection, the complete projected linear-filter footprint
 // inside the original scissor must remain inside the tightened one.
 const float boxes[][4]={
  {34.125f,42.75f,920,510},{-713.875f,-224.125f,2438,1169},
  {1027.25f,633.5f,4096,3900},{-291,-113,347,321},
  {-2085,53,1780,1080},{0,0,128,780}
 };
 int hits=0,misses=0;
 for(int t=0;t<4096;t++){
  pixels[t*4+3]=1;
  build_smoke_mask(&m,pixels);
  pixels[t*4+3]=0;
  for(int j=0;j<8;j++){
   int axis=j&1,fx=(j>>1)&1,fy=j>>2;
   int u=axis?t/64:t%64,v=axis?t%64:t/64;
   if(fx)u=63-u;
   if(fy)v=63-v;
   for(unsigned i=0;i<sizeof boxes/sizeof *boxes;i++){
    const float *b=boxes[i];
    float x=b[0],y=b[1],w=b[2],h=b[3];
    SmokeRect a=smoke_bounds(&m,axis,fx,fy,x,y,w,h,c);
    assert(a.x==c.x&&a.y+a.h==c.y+c.h);
    assert(a.w>=0&&a.w<=c.w&&a.h>=0&&a.h<=c.h);
    float l=fmaxf(c.x,x+w*fmaxf(0,u-.57f)/64);
    float r=fminf(c.x+c.w,x+w*fminf(64,u+1.57f)/64);
    float d=fmaxf(c.y,y+h*fmaxf(0,v-.57f)/64);
    float top=fminf(c.y+c.h,y+h*fminf(64,v+1.57f)/64);
    if(l<r&&d<top){
     assert(a.w>0&&a.h>0&&a.x+a.w>=r&&a.y<=d);
     hits++;
    }else if(!a.w||!a.h)misses++;
   }
  }
 }
 assert(hits&&misses);
 printf("Smoke bounds OK, %d visible footprints and %d empty skips\n",hits,misses);
 return 0;
}
