// MiSTer Control pages and mission prompts. The retail state machine owns all input.
#include <stdatomic.h>
static _Atomic unsigned mission_phase;
static int control_frame=-1,control_event,arrow_frame=-1;
#ifdef PW64_UI_TRACE
static int arrow_draws;
#endif
static int prompt_edits;
void control_screen(int event){
 if(kun.on&&(unsigned)event<7){
  control_frame=frame;control_event=event;kun_idle();
 }
}
int mission_arrows(void){
 if(!kun.on)return 0;
 arrow_frame=frame;return 1;
}
#include "prompts.h"
static void panel_texture(GLuint *id,int filter){
 int first=!*id;
 if(first)glGenTextures(1,id);
 glBindTexture(GL_TEXTURE_2D,*id);gfx.bound=*id;
 if(first){
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 }
}
static void panel_start(int page){
 enable_cache.seen=0;
 if(page)glViewport((screen_width()-ui_width())/2,0,ui_width(),screen_height());
 else{int a=gfx.anchor;gfx.anchor=0;canvas_view(0,0,640,480);gfx.anchor=a;}
 glDisable(GL_SCISSOR_TEST);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
 glDisable(GL_ALPHA_TEST);glDisable(GL_STENCIL_TEST);glDisable(GL_POLYGON_OFFSET_FILL);
 glDisableClientState(GL_COLOR_ARRAY);glColor4f(1,1,1,1);
 glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
 glEnable(GL_TEXTURE_2D);glEnableClientState(GL_TEXTURE_COORD_ARRAY);
 glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glOrtho(0,320,240,0,-1,1);
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
}
static void panel_end(void){
 glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
 glDisableClientState(GL_TEXTURE_COORD_ARRAY);glDisable(GL_TEXTURE_2D);
}
static void panel_quad(float x,float y,float w,float h,float s,float t,float u,float v){
 const float xy[]={x,y,x+w,y,x+w,y+h,x,y+h},uv[]={s,t,u,t,u,v,s,v};
 glVertexPointer(2,GL_FLOAT,0,xy);glTexCoordPointer(2,GL_FLOAT,0,uv);
 glDrawArrays(GL_TRIANGLE_FAN,0,4);
}
#include "control_page.h"
static struct {GLuint plate,eyes,stick,ears;int ready,vehicle,pose;} ctrl;
static void control_init(void){
 ctrl.ready=kun.on;
 ctrl.vehicle=ctrl.pose=-1;
}
static int plate_upload(int vehicle){
 uint32_t *pixels=calloc(1024*512,4);
 if(!pixels)return 0;
 if(!compose_page(pixels,vehicle)){free(pixels);return 0;}
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1024,512,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
 free(pixels);ctrl.vehicle=vehicle;return 1;
}
static void control_page(void){
 panel_start(1);panel_texture(&ctrl.plate,GL_LINEAR);
 if(ctrl.vehicle!=control_event){
  if(!plate_upload(control_event)){panel_end();ctrl.ready=kun.on=0;return;}
  #ifdef PW64_UI_TRACE
  printf("Control page %d frame %d gl=%04x\n",control_event,frame,glGetError());
  #endif
 }
 panel_quad(0,0,320,240,0,0,640.f/1024,480.f/512);
 panel_texture(&ctrl.eyes,GL_LINEAR);
 if(ctrl.pose!=kun.pose){
  uint32_t patch[32][256]={0};
  const unsigned char *src=eye_rgba+kun.pose*136*32*4;
  for(int y=0;y<32;y++)memcpy(patch[y],src+y*136*4,136*4);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,256,32,0,GL_RGBA,GL_UNSIGNED_BYTE,patch);
  ctrl.pose=kun.pose;
 }
 // Inset by two source texels for identical filtering on all four edges.
 panel_quad(121,69,66,14,2.f/256,2.f/32,134.f/256,30.f/32);
 if(kun.ear){
  int first=!ctrl.ears,slot=kun.ear-1;
  panel_texture(&ctrl.ears,GL_LINEAR);
  if(first)glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,128,128,0,GL_RGBA,GL_UNSIGNED_BYTE,ear_atlas);
  int x=2+(slot&1)*64,y=2+(slot>>1)*64;
  panel_quad(163,23,30,30,x/128.f,y/128.f,(x+60)/128.f,(y+60)/128.f);
 }
 panel_end();
}
// One 15-texel thumb cap, upright on both sides. Only its position moves.
// The socket stays on the center of each original 0x11b quad.
// A round, recessed well under a raised graphite thumb cap. Rasterize the
// atlas once at double density so the R can have a thin stroke at 480.
static void make_stick(void){
 unsigned char atlas[32][64][4]={0};
 for(int row=0;row<32;row++)for(int col=0;col<32;col++){
  float x=col-15.5f,y=row-15.5f;
  float d=sqrtf(x*x+y*y);
  unsigned char *base=atlas[row][col],*cap=atlas[row][col+32];
  if(d<14.9f){
   int v=d>13.75f?16:d>11.25f?142+4*y:d>9.75f?50:23;
   base[0]=v;base[1]=v+1;base[2]=v+9;base[3]=255;
  }
  // Slight depth at the bottom edge and a top-left rim highlight.
  float t=y+1.5f;
  float r=sqrtf(x*x+t*t);
  if(d<12.65f||r<12.65f){
   float k=r>12.5f?13:r>11.1f?19:r>9.25f?107-3.1f*t-2.3f*x:r>8.25f?26:50+t;
   int v=(int)k;
   cap[0]=v;cap[1]=v+1;cap[2]=v+6;cap[3]=255;
   // 9 by 12 physical pixels, two-pixel stems, open counter and diagonal leg.
   float u=x+.5f;
   int stem=u>=-4&&u< -2&&t>=-6&&t<6;
   int bowl=(u>=-2&&u<=2&&((t>=-6&&t< -4)||(t>=-1&&t<1)))||
            (u>2&&u<=4&&t>=-5&&t<0);
   int leg=t>=0&&t<6&&fabsf(u-(t*.78f-.4f))<=1.15f;
   if(stem||bowl||leg)memset(cap,247,3);
  }
 }
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,64,32,0,GL_RGBA,GL_UNSIGNED_BYTE,atlas);
}
static int arrow_distance(void){
 // Phase is measured in audio samples since/to the nearest quarter note.
 // Four display intervals outward to the beat, a brief hold, then return.
 unsigned b=atomic_load_explicit(&mission_phase,memory_order_relaxed);
 // With the sequencer stopped, keep both directions legible at the
 // measured 130 BPM. The 60 Hz guest advances even at 30 fps.
 if(!b){
  double beat=(frame-start_frame)*130./3600.;
  b=(unsigned)(48000+(beat-floor(beat+.5))*2880000./130.);
 }
 int samples=(int)b-48000,step=half_rate?1600:800;
 int dist=4-(samples<=0?(-samples+step/2)/step:(samples+step/2)/step-2);
 return dist<0?0:dist>4?4:dist;
}
static void mission_sticks(void){
 panel_start(0);
 int init=!ctrl.stick;panel_texture(&ctrl.stick,GL_LINEAR);if(init)make_stick();
 int delta=arrow_distance();
 for(int sign=-1;sign<=1;sign+=2){
  float x=sign<0?31:273;
  panel_quad(x,98,15,15,1.f/64,1.f/32,31.f/64,31.f/32);
  panel_quad(x+sign*delta,98,15,15,33.f/64,1.f/32,63.f/64,31.f/32);
 }
 panel_end();
 #ifdef PW64_UI_TRACE
 if(arrow_draws++%240==0)printf("Mission sticks frame %d delta %d edits %d gl=%04x\n",frame,delta,prompt_edits,glGetError());
 #endif
}
