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
#define pnd_gl_preserve(x) ((void)0)
static PFNGLFOGCOORDPOINTERPROC glFogCoordPointer;
#include "renderer.h"
#include "cache.h"
int main(int argc,char **argv){
 aspect_init();
 int width=screen_width(),height=screen_height();
 DWORD bytes=width*height*3;
 unsigned char *pixels=argc>1?malloc(bytes):NULL;
 if(argc>1&&!pixels)return 11;
 HWND win=CreateWindowA("STATIC","PW64 display-list QA",WS_POPUP,0,0,width,height,NULL,NULL,GetModuleHandle(NULL),NULL);
 HDC dc=GetDC(win);
 PIXELFORMATDESCRIPTOR p={0};p.nSize=sizeof p;p.nVersion=1;p.dwFlags=PFD_SUPPORT_OPENGL|PFD_DRAW_TO_WINDOW|PFD_DOUBLEBUFFER;
 p.cColorBits=32;p.cDepthBits=24;
 SetPixelFormat(dc,ChoosePixelFormat(dc,&p),&p);
 HGLRC gl=wglCreateContext(dc);if(!wglMakeCurrent(dc,gl))return 3;
 glActiveTexture=(void*)wglGetProcAddress("glActiveTexture");glClientActiveTexture=(void*)wglGetProcAddress("glClientActiveTexture");
 glFogCoordPointer=(void*)wglGetProcAddress("glFogCoordPointer");
 printf("Renderer %s\n",glGetString(GL_RENDERER));

 int result=check_texture_reuse();printf("Cache test %d\n",result);if(result)return result;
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
