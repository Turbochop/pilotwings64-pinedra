#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include "cpu.h"
static PFNGLACTIVETEXTUREPROC glActiveTexture;
static PFNGLCLIENTACTIVETEXTUREPROC glClientActiveTexture;
static int frame=180,last=6,start_frame;
uint8_t ram[1<<23];
_Noreturn void fault(uint32_t x){printf("fault %x\n",x);exit(2);}
// Windows exports only GL 1.1 directly. Resolve the album render target calls
// after the test context has been made current.
#define ALBUM_GL(F) \
 F(PFNGLGENFRAMEBUFFERSEXTPROC,glGenFramebuffersEXT) \
 F(PFNGLGENRENDERBUFFERSEXTPROC,glGenRenderbuffersEXT) \
 F(PFNGLBINDFRAMEBUFFEREXTPROC,glBindFramebufferEXT) \
 F(PFNGLFRAMEBUFFERTEXTURE2DEXTPROC,glFramebufferTexture2DEXT) \
 F(PFNGLBINDRENDERBUFFEREXTPROC,glBindRenderbufferEXT) \
 F(PFNGLRENDERBUFFERSTORAGEEXTPROC,glRenderbufferStorageEXT) \
 F(PFNGLFRAMEBUFFERRENDERBUFFEREXTPROC,glFramebufferRenderbufferEXT) \
 F(PFNGLCHECKFRAMEBUFFERSTATUSEXTPROC,glCheckFramebufferStatusEXT) \
 F(PFNGLDELETEFRAMEBUFFERSEXTPROC,glDeleteFramebuffersEXT) \
 F(PFNGLDELETERENDERBUFFERSEXTPROC,glDeleteRenderbuffersEXT) \
 F(PFNGLBLITFRAMEBUFFEREXTPROC,glBlitFramebufferEXT)
#define DECLARE_GL(type,name) static type name;
ALBUM_GL(DECLARE_GL)
#undef DECLARE_GL
static int load_album_gl(void){
 #define LOAD_GL(type,name) name=(type)wglGetProcAddress(#name);if(!name)return 0;
 ALBUM_GL(LOAD_GL)
 #undef LOAD_GL
 return 1;
}
#undef ALBUM_GL
static int preserved;
#define pnd_gl_preserve(x) (preserved=(x))
static PFNGLFOGCOORDPOINTERPROC glFogCoordPointer;
#include "renderer.h"
#include "cache.h"

// Two faces of an artificial column at depth .375 and .625. A receiver
// should darken only between them. Test occlusion and stale stencil, too.
static int check_shadow(void){
 const uint32_t dl=0x1000,faces=0x1200,verts=0x1300;
 uint32_t at=dl;
 #define CMD(a,b) do{SW(at,a);SW(at+4,b);at+=8;}while(0)
 CMD(0xb7000000,0x1005);
 CMD(0xb900031d,0x0c184a50);
 CMD(0xfcffffff,0xfffffc38);
 CMD(0xff10013f,0x3da800);
 CMD(0x06000000,faces);
 CMD(0xff10013f,0xda800);
 CMD(0xfcffffff,0xfffe7838);
 CMD(0xb6000000,0x1000);
 CMD(0xb7000000,0x2000);
 CMD(0x06000000,faces);
 CMD(0xb8000000,0);
 at=faces;
 CMD(0x04500060,verts);
 CMD(0xbf000000,0x000a14);
 CMD(0xbf000000,0x1e3228);
 CMD(0xb8000000,0);
 #undef CMD
 for(int i=0;i<6;i++){
  uint32_t v=verts+i*16;
  SH(v,(i%3-1)*2);SH(v+2,i%3==1?2:-2);SH(v+4,i<3?-1:1);
  SW(v+12,0x00000099);
 }
 glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(-2,2,-2,2,-4,4);
 glMatrixMode(GL_MODELVIEW);glLoadIdentity();
 const double depth[]={.25,.75,.5};
 for(int i=0;i<3;i++){
  glDisable(GL_SCISSOR_TEST);
  glClearColor(1,1,1,1);glClear(GL_COLOR_BUFFER_BIT);glClearDepth(depth[i]);
  draw_picture(dl,-1,1);
  uint8_t pixel[4];float z;
  int x=screen_width()/2,y=screen_height()/2;
  glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
  glReadPixels(x,y,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&z);
  if(glGetError()||glIsEnabled(GL_STENCIL_TEST)||gfx.shadow_list||gfx.shadow_ref!=1||
     fabs(z-depth[i])>1e-5||abs((int)pixel[0]-(i==2?102:255))>1)return 12+i;
 }
 glClearDepth(1);
 glMatrixMode(GL_PROJECTION);glLoadIdentity();glMatrixMode(GL_MODELVIEW);
 return 0;
}
// Exercise the driver's preservation requests across a return to the menus.
// An empty full list isolates the framebuffer policy from game assets.
static int check_fade_layout(void){
 const int states[]={5,2,6,14,11,3,12,0,10,7,8,15,1,13};
 uint32_t scene=V_gGfxDisplayListBase,fade=scene+4200*8,verts=V_gGeomVertexData;
 SW(scene,0xb8000000);SW(fade,0xb8000000);
 for(unsigned i=0;i<sizeof states/sizeof *states;i++){
  last=states[i];
  SW(V_gGfxElementCount,last==7?80:160);
  render_frame(scene);
  if(preserved||scene_list!=scene||scene_state!=last)return 20;
  // A medal takes Next from results (6) through Congratulations (14)
  // to vehicle selection (11). Its fade-in is on full frames.
  if(last==14)continue;
  // Vehicle selection has an extra command on its first fade frame.
  for(int step=1;step<=15;step++){
   int extra=last==11&&step==1;
   unsigned at=fade+8*(17+extra);
   SW(fade+17*8,0);SW(at,0x04300040);SW(at+4,verts);SW(at+8,0xbf000000);
   SB(verts+15,step>=13?255:17*(step-1));
   SW(V_gGfxElementCount,step==15?12:step==14?20:25+extra);
   render_frame(fade);
   if(preserved||fade_steps!=step||scene_list!=scene||glGetError())return 21;
  }
 }
 // Setup and demo setup send short clears, never a partial picture.
 for(int s=4;s<=9;s+=5){
  last=s;
  for(int n=17;n>=16;n--){
   SW(V_gGfxElementCount,n);render_frame(scene);
   if(preserved||scene_list||glGetError())return 22;
  }
 }
 // Photo pages come from the briefing, pause, results and Options. Poison
 // the window after the first update and verify that a new swap restores
 // the whole page, including a marker outside the final scissor rectangle.
 const int photos[]={2,5,6,7};
 for(unsigned i=0;i<sizeof photos/sizeof *photos;i++){
  last=photos[i];
  SW(V_gGfxFrameTimeFixed,0x3727c5ac);SW(V_gGfxElementCount,539);
  render_frame(scene);
  if(preserved||!album_fbo||scene_list)return 23;
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT,album_fbo);
  glEnable(GL_SCISSOR_TEST);glScissor(8,8,4,4);
  glClearColor(0,1,0,1);glClear(GL_COLOR_BUFFER_BIT);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT,0);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(1,0,1,1);glClear(GL_COLOR_BUFFER_BIT);
  SW(V_gGfxElementCount,16);render_frame(scene);
  uint8_t marker[4],edge[4];
  glReadPixels(9,9,1,1,GL_RGBA,GL_UNSIGNED_BYTE,marker);
  glReadPixels(1,1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,edge);
  if(glGetError()||preserved||marker[0]||marker[1]!=255||marker[2]||
     edge[0]||edge[1]||edge[2])return 24;
  SW(V_gGfxFrameTimeFixed,0);SW(V_gGfxElementCount,160);
  render_frame(scene);
  if(album_fbo||album_color||album_depth||preserved||glGetError())return 25;
 }
 return 0;
}
int main(int argc,char **argv){
 aspect_init();
 int width=screen_width(),height=screen_height();
 DWORD bytes=width*height*3;
 unsigned char *pixels=argc>1?malloc(bytes):NULL;
 if(argc>1&&!pixels)return 11;
 HWND win=CreateWindowA("STATIC","PW64 display-list QA",WS_POPUP,0,0,width,height,NULL,NULL,GetModuleHandle(NULL),NULL);
 HDC dc=GetDC(win);
 PIXELFORMATDESCRIPTOR p={0};p.nSize=sizeof p;p.nVersion=1;p.dwFlags=PFD_SUPPORT_OPENGL|PFD_DRAW_TO_WINDOW|PFD_DOUBLEBUFFER;
 p.cColorBits=32;p.cDepthBits=24;p.cStencilBits=8;
 SetPixelFormat(dc,ChoosePixelFormat(dc,&p),&p);
 HGLRC gl=wglCreateContext(dc);if(!wglMakeCurrent(dc,gl)||!load_album_gl())return 3;
 glActiveTexture=(void*)wglGetProcAddress("glActiveTexture");glClientActiveTexture=(void*)wglGetProcAddress("glClientActiveTexture");
 glFogCoordPointer=(void*)wglGetProcAddress("glFogCoordPointer");
 printf("Renderer %s\n",glGetString(GL_RENDERER));

 int result=check_texture_reuse();printf("Cache test %d\n",result);if(result)return result;
 result=check_shadow();printf("Shadow test %d\n",result);if(result)return result;
 result=check_fade_layout();printf("Fade layout test %d\n",result);if(result)return result;
 FILE *logf2=fopen("raster.csv","w");
 if(!logf2)return 6;
 fprintf(logf2,"frame,state,map,pilot,vehicle,cls,test,len,draws,tris,uploads,gl,other,view\n");
 int failures=0;
 char line[500];char *fname;
 while(fgets(line,500,stdin)){
  line[strcspn(line,"\r\n")]=0;
  fname=strrchr(line,'/');fname=fname?fname+1:line;
  FILE *f=fopen(line,"rb");if(!f||fread(ram,1,sizeof ram,f)!=sizeof ram)return 4;
  if(wide&&fread(anchors,1,sizeof anchors,f)!=sizeof anchors)return 9;
  flakes.count=0;
  if(fgetc(f)!=EOF){
   if(fseek(f,-1,SEEK_CUR)||fread(&flakes,1,sizeof flakes,f)!=sizeof flakes||flakes.count>MAX_FLAKES)return 10;
  }
  fclose(f);
  last=W(V_D_80362698);


  tex_reset();
  draw_picture(V_gGfxDisplayListBase+H(V_gGfxFbIndex)*4200*8,-1,0);
  if(last==5&&W(0x80249230)==0x8033ff30)draw_snow();
  unsigned glerr=glGetError();
  if(glerr||missed_ops)failures++;

  uint32_t p=V_D_80362698;
  fprintf(logf2,"%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%x,%d,%d\n",fname,last,H(p+4),H(p+12),H(p+14),H(p+16),H(p+18),W(V_gGfxElementCount),draw_count,total_tri,uploads,glerr,missed_ops,gfx.expanded_main);
  fflush(logf2);
  if(argc>1){
   glReadPixels(0,0,width,height,GL_BGR,GL_UNSIGNED_BYTE,pixels);
   BITMAPFILEHEADER head={19778,54+bytes,0,0,54};BITMAPINFOHEADER ih={40,width,height,1,24,BI_RGB,bytes};
   char path[1024];if(snprintf(path,sizeof path,"%s/%s.bmp",argv[1],fname)>=(int)sizeof path)return 7;
   f=fopen(path,"wb");if(!f)return 5;
   fwrite(&head,1,14,f);fwrite(&ih,1,40,f);fwrite(pixels,1,bytes,f);fclose(f);
  }
 }
 free(pixels);tex_reset();fclose(logf2);
 return failures?8:0;
}
