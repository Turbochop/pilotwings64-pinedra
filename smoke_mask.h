#pragma once
#include <stdint.h>
#include <math.h>

// Conservative intervals for a clamped 64 x 64 smoke texture, in either
// orientation. Bounds are half-open. Nonzero alpha includes the faintest
// texel, independent of the current vertex alpha and alpha-test threshold.
enum { SMOKE_BANDS=16 };
typedef struct {int lo,hi;} SmokeSpan;
typedef struct {SmokeSpan spans[2][SMOKE_BANDS];} SmokeMask;

static void build_smoke_mask(SmokeMask *mask,const uint8_t *rgba){
 for(int axis=0;axis<2;axis++){
  for(int k=0;k<SMOKE_BANDS;k++){
   int lo=64,hi=0;
   // Include the neighboring rows for either linear filter, plus a
   // second row for subpixel rounding of the band edges and authored UVs.
   for(int y=k*4-2;y<k*4+6;y++){
    if(y<0||y>=64)continue;
    for(int x=0;x<64;x++){
     int i=axis?x*64+y:y*64+x;
     if(!rgba[4*i+3])continue;
     if(x<lo)lo=x;
     if(x>=hi)hi=x+1;
    }
   }
   if(lo>0)lo--;
   if(hi<64)hi++;
   mask->spans[axis][k]=(SmokeSpan){lo,hi};
  }
 }
}

typedef struct {int x,y,w,h;} SmokeRect;
// Pinedra evaluates attributes from the clipped triangle's top-left
// corner. Keep that origin fixed to avoid changing interpolation rounding.
// Compute the rightmost and bottommost possible contribution within the
// current scissor. OpenGL's Y origin is at the bottom.
static SmokeRect smoke_bounds(const SmokeMask *mask,int axis,int flip_x,int flip_y,
                              float x,float y,float w,float h,SmokeRect c){
 int right=c.x,bottom=c.y+c.h;
 for(int k=0;k<SMOKE_BANDS;k++){
  SmokeSpan span=mask->spans[axis][flip_y?SMOKE_BANDS-1-k:k];
  if(span.lo>=span.hi)continue;
  float lo=y+h*k/SMOKE_BANDS-1,hi=y+h*(k+1)/SMOKE_BANDS+1;
  if(hi<=c.y||lo>=c.y+c.h)continue;
  float l=x+w*(flip_x?64-span.hi:span.lo)/64-1;
  float r=x+w*(flip_x?64-span.lo:span.hi)/64+1;
  if(l>=c.x+c.w||r<=c.x)continue;
  if(lo<bottom)bottom=(int)floorf(lo);
  if(r>right)right=(int)ceilf(r);
 }
 if(bottom<c.y)bottom=c.y;
 if(right>c.x+c.w)right=c.x+c.w;
 return (SmokeRect){c.x,bottom,right-c.x,c.y+c.h-bottom};
}
