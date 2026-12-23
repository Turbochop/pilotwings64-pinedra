#pragma once
#include "aspect.h"

// Widen the channel before UltraVision builds projection and culling planes.
// Keep the game's saved camera and photo bounds intact.
void aspect_frustum(void){
 if(!wide)return;
 for(int i=5;i<=6;i++){
  float x;
  memcpy(&x,&r[i],4);x*=4.f/3.f;memcpy(&r[i],&x,4);
 }
}

// Keep the commands for each instrument together, including deferred
// text emitted later by uvFontGenDlist. No changes to guest RAM.
static int8_t font_anchor[FONT_SLOTS];
void aspect_begin(void){
 if(!wide)return;
 unsigned fb=H(V_gGfxFbIndex);
 if(fb<2)memset(anchors+fb*DL_SLOTS,0,DL_SLOTS);
 memset(font_anchor,0,sizeof font_anchor);
}
void aspect_group(void (*emit)(void),int side){
 if(!wide){emit();return;}
 if(side==3){
  unsigned i=r[16];
  side=i<FONT_SLOTS?font_anchor[i]:0;
  if(i<FONT_SLOTS)font_anchor[i]=0;
 }
 unsigned first=W(V_gGfxDisplayListHead),msg=W(V_sFontMsgCount);
 emit();
 unsigned end=W(V_gGfxDisplayListHead),count=W(V_sFontMsgCount);
 if(first>=V_gGfxDisplayListBase&&end>first&&end<=V_gGfxDisplayListBase+8*sizeof anchors)
  memset(anchors+(first-V_gGfxDisplayListBase)/8,side,(end-first)/8);
 if(count>msg&&count<=FONT_SLOTS)memset(font_anchor+msg,side,count-msg);
}

// snowUpdate still simulates every flake and writes its original pixel
// list. Keep the extra visible points without wrapping a 320-wide row.
void snow_begin(void){flakes.count=0;}
void snow_project(float x,float z){
 float nx=x*(2.f/VIEW_W)*(wide?.75f:1.f);
 float ny=(120.f-VIEW_Y+z)*(2.f/VIEW_H)-1.f;
 if(fabsf(nx)<=1.f&&fabsf(ny)<=1.f&&flakes.count<MAX_FLAKES){
  flakes.pos[flakes.count][0]=nx;
  flakes.pos[flakes.count++][1]=ny;
 }
}
