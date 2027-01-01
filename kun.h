// MiSTerkun demo HUD. Animate the same sticks and buttons as the stock layout.
// Only active when the guest requests hudDemoController. Never synthesize inputs.
#include <time.h>
#include "local/control_art.h"
static struct {
 unsigned char body[77][80][4],cap[10][10][4],eyes[30][8][40],tracks[8][4096][2];
} ka;
static struct {
 int on,tick,index,track,remaining,pose,x,y,rx,ry;
 int ear,wait,step;
 uint32_t idle_seed;
 unsigned bits,draws,updates;
 GLuint texture;
} kun;
// Count only visible 60 Hz guest ticks. This animation never consumes
// game randomness or changes the gaze and blink tracks.
static void ear_rest(void){
 kun.idle_seed=1664525u*kun.idle_seed+1013904223u;
 kun.wait=60*10+(int)((kun.idle_seed>>8)%(60*26));
 kun.step=kun.ear=0;
}
static void ear_tick(void){
 // 200 ms. Hold the anticipation, peak and rebound for two ticks
 // so either 30 fps frame phase still catches each of them.
 static const unsigned char motion[]={4,4, 1,3,3, 2,2,1,1,0, 4,4};
 if(kun.step&&kun.tick!=frame-1)ear_rest();
 if(kun.wait>0){--kun.wait;return;}
 if(kun.step==(int)sizeof motion){ear_rest();return;}
 kun.ear=motion[kun.step++];
}
static void kun_init(void){
 if(getenv("PW64_KUN_N64"))return;
 _Static_assert(sizeof ka==sizeof hud_sprite,"HUD sprite layout");
 memcpy(&ka,hud_sprite,sizeof ka);
 kun.on=1;kun.tick=-1;
 kun.track=((unsigned)time(0)&7);
 kun.idle_seed=(uint32_t)time(0)^0xb842f5d3u;
 ear_rest();
 printf("MiSTerkun HUD loaded, idle track %d\n",kun.track);
}
static void kun_idle(void){
 if(kun.tick!=frame){
  ear_tick();
  kun.remaining-=100;
  if(kun.remaining<=0){
   if(kun.index>=4096||!ka.tracks[kun.track][kun.index][1])kun.index=0;
   unsigned char *p=ka.tracks[kun.track][kun.index++];
   kun.pose=p[0]<30?p[0]:0;
   kun.remaining+=p[1]*60;
  }
 }
 kun.tick=frame;
}
int kun_controller(void){
 if(!kun.on)return 0;
 // Ask the same playback accessors as the original guest code.
 uint32_t reg[32];FPU saved=fp;memcpy(reg,r,sizeof reg);
 r[4]=0;pw_80323164();unsigned bits=r[2]&65535;
 r[4]=0;r[5]=0;pw_803230b0();float ax=fp.s[0];
 r[4]=0;r[5]=1;pw_803230b0();float ay=fp.s[0];
 memcpy(r,reg,sizeof reg);fp=saved;
 kun_idle();
 kun.bits=bits;
 kun.x=(int)lroundf(fminf(1,fmaxf(-1,ax))*4);
 kun.y=(int)lroundf(fminf(1,fmaxf(-1,-ay))*4);
 kun.rx=4*(!!(bits&1)-!!(bits&2));kun.ry=4*(!!(bits&4)-!!(bits&8));
 return 1;
}
static unsigned char kun_pixels[128][128][4];
static void kun_cap(int left,int top){
 for(int y=0;y<10;y++)for(int x=0;x<10;x++)
  if(ka.cap[y][x][3])memcpy(kun_pixels[y+top][x+left],ka.cap[y][x],4);
}
static void kun_key(int x,int y,int w,int h,int round){
 for(int j=0;j<h;j++)for(int i=0;i<w;i++){
  if(round&&((i-3)*(i-3)+(j-3)*(j-3)>10))continue;
  unsigned char *p=kun_pixels[y+j][x+i];if(!p[3])continue;
  if(p[0]>230&&round){p[0]=p[1]=p[2]=25;continue;}
  int lum=p[0];p[0]=255;p[1]=150+lum/3;p[2]=35+lum/5;
 }
}
// The game submits centered messages in a bottom-up font coordinate system.
// Note the actual draw, not a timer or a particular localization's string ID.
// In 4:3 the message at 140 occupies rows 82..94. The right ear reaches
// to x=59 in that band. A retained fade uses the last controller tick.
enum { KUN_LEFT=27, KUN_TOP=86 };
static int kun_fold_tick=-1;
void kun_message(int x,int y){
 if(!kun.on||wide||y!=140)return;
 if(x<KUN_LEFT+59)kun_fold_tick=frame;
}
static void kun_fold_ear(void){
 // The rear of the folded ear is a grey triangle with the original
 // stepped outline reflected below the brow. Keep hidden edge RGB black.
 for(int y=4;y<=13;y++)memset(kun_pixels[y][47],0,15*4);
 static const char *rows[]={
  "##################",
  "###################",
  "   ###........###",
  "    ###......###",
  "     ###....###",
  "     ###....###",
  "      ###..###",
  "       ##..##",
  "       ######",
  "        ####",
  "         ##"
 };
 for(int i=0;i<11;i++)for(int j=0;rows[i][j];j++){
  int v=rows[i][j]=='#'?0:rows[i][j]=='.'?214:239;
  unsigned char *p=kun_pixels[i+14][44+j];
  p[0]=p[1]=p[2]=v;p[3]=255;
 }
}
static void kun_flick_ear(int ear){
 // Four pixel poses hinged at row 13. Match the edge and inner-ear
 // colours of the original sprite, including its transparent outline.
 static const char *const poses[4][9]={
  {"        ##","       ####","      ######","      ##..##","     ###..###",
   "    ###....###","   ####.##.##","  ###..####.##"," ###..#pp#.###"},
  {"         ##","        ####","       ######","      ###..##","     ###...###",
   "    ###.....##","   ###..##..##","  ###..####.##"," ###..#pp#.###"},
  {"","          ##","        #####","       ######","      ###..##",
   "    ####...###","   ###...##.##","  ###..####.##"," ###..#pp#.###"},
  {"      ##","     ####","    ######","    ##..##","   ###..###",
   "   ##....###","   ##.##.####","  ##.####..###"," ###..#pp#.###"}
 };
 for(int y=0;y<9;y++){
  unsigned char *row=kun_pixels[4+y][46];
  memset(row,0,16*4);
  const char *s=poses[ear-1][y];
  for(int x=0;s[x];x++)if(s[x]!=' '){
   const unsigned char *color=s[x]=='#'?ka.body[4][53]:s[x]=='p'?ka.body[12][53]:ka.body[7][53];
   memcpy(row+4*x,color,4);
  }
 }
}
static void kun_upload(void){
 static int prev=-1;static unsigned mask;
 int folded=!wide&&kun.tick==kun_fold_tick&&kun.tick>=0;
 int ear=folded?0:kun.ear;
 int key=(ear<<14)|(folded<<13)|kun.pose|((kun.x+4)<<5)|((kun.y+4)<<9);
 if(prev==key&&mask==kun.bits)return;
 prev=key;mask=kun.bits;kun.updates++;
 for(int y=0;y<77;y++)memcpy(kun_pixels[y],ka.body[y],320);
 if(folded)kun_fold_ear();
 else if(ear)kun_flick_ear(ear);
 for(int y=0;y<8;y++)for(int x=0;x<40;x++){
  int p=ka.eyes[kun.pose][y][x];
  if(p)memset(kun_pixels[30+y][20+x],p==1?0:p,3);
 }
 // Match the standard MiSTer south/east buttons and the two bumpers.
 if(mask&0x8000)kun_key(60,56,7,7,1);
 if(mask&0x4000)kun_key(67,50,7,7,1);
 if(mask&0x2000)kun_key(11,37,14,4,0);
 if(mask&0x0010)kun_key(55,37,14,4,0);
 if(mask&0x0020)kun_key(29,54,7,4,0);
 if(mask&0x1000)kun_key(44,54,6,5,0);
 if(mask&0x0800)kun_key(14,47,5,4,0);
 if(mask&0x0400)kun_key(14,57,5,4,0);
 if(mask&0x0200)kun_key(10,52,4,5,0);
 if(mask&0x0100)kun_key(20,52,4,5,0);
 kun_cap(22+kun.x,59+kun.y);
 kun_cap(48+kun.rx,59+kun.ry);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,128,128,0,GL_RGBA,GL_UNSIGNED_BYTE,kun_pixels);
}
static void kun_draw(int fade){
 if(!kun.on||last!=5||(fade<0?kun.tick!=frame:kun.tick<start_frame||frame-kun.tick>24))return;
 enable_cache.seen=0;
 // Use the same left anchor as TIME, including anamorphic widescreen.
 int anchor=gfx.anchor;gfx.anchor=-1;canvas_view(0,0,640,480);gfx.anchor=anchor;
 glDisable(GL_SCISSOR_TEST);glDisable(GL_DEPTH_TEST);glDisable(GL_ALPHA_TEST);
 glDisable(GL_CULL_FACE);glDisable(GL_STENCIL_TEST);glDisable(GL_POLYGON_OFFSET_FILL);
 glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
 glDisableClientState(GL_COLOR_ARRAY);glColor4f(1,1,1,1);
 glEnable(GL_TEXTURE_2D);glEnableClientState(GL_TEXTURE_COORD_ARRAY);
 glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
 if(!kun.texture){
  glGenTextures(1,&kun.texture);glBindTexture(GL_TEXTURE_2D,kun.texture);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 }else glBindTexture(GL_TEXTURE_2D,kun.texture);
 gfx.bound=kun.texture;kun_upload();
 static const float uv[]={0,0,80.f/128,0,80.f/128,77.f/128,0,77.f/128};
 // Widescreen retains its full-size lowered position.
 // Both modes use the same source pixels and full-size controls.
 const float left=wide?26:KUN_LEFT, top=wide?72:KUN_TOP;
 const float right=left+80, bottom=top+77;
 const float xy[]={left,top,right,top,right,bottom,left,bottom};
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glOrtho(0,320,240,0,-1,1);
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
 glVertexPointer(2,GL_FLOAT,0,xy);glTexCoordPointer(2,GL_FLOAT,0,uv);
 glDrawArrays(GL_TRIANGLE_FAN,0,4);
 glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
 glDisableClientState(GL_TEXTURE_COORD_ARRAY);glDisable(GL_TEXTURE_2D);
 #ifdef PW64_UI_TRACE
 if(kun.draws++%120==0)printf("KUN frame %d drawn %u pose %d L %d,%d R %d,%d buttons %04x updates %u GL=%04x\n",frame,kun.draws,kun.pose,kun.x,kun.y,kun.rx,kun.ry,kun.bits,kun.updates,glGetError());
 #endif
}
