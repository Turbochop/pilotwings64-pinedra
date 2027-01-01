// Standalone test. No OpenGL context, game code or save needed.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <assert.h>
#include "cpu.h"
#include "local/control_art.h"
#include "control_page.h"
static int analogue_camera=1;
static float look_y;
static float clamp(float x,float a,float b){return fminf(fmaxf(x,a),b);}
#include "map_zoom.h"

uint8_t rom[1<<23],ram[1<<23];
_Noreturn void fault(uint32_t code){(void)code;abort();}

int main(int argc,char **argv){
 assert(argc==2);
 FILE *f=fopen(argv[1],"rb");
 assert(f&&!fseek(f,8+0x8200,SEEK_SET));
 assert(fread(rom+0xd5c40,1,sizeof rom-0xd5c40,f)==sizeof rom-0xd5c40);
 assert(fgetc(f)==EOF);
 fclose(f);
 uint32_t *pixels=calloc(1024*512,4);
 assert(pixels);
 static const uint32_t reference[7]={
  0x35901b73,0x2d6e7642,0x78a47808,0x9d0d8989,0xbb2b0bbd,0xbabef055,0xb4de6b85
 };
 for(int i=0;i<7;i++){
  assert(compose_page(pixels,i));
  uint32_t hash=2166136261u;
  for(int y=0;y<480;y++){
   assert(pixels[y*1024+640]==pixels[y*1024+639]);
   for(int x=0;x<640;x++){
    uint32_t v=pixels[y*1024+x];
    assert((v>>24)==255);
    hash=(hash^v)*16777619u;
   }
  }
  assert(!memcmp(pixels+479*1024,pixels+480*1024,4096));
  printf("Control %d %08x\n",i,hash);
  assert(hash==reference[i]);
 }
 assert(!compose_page(pixels,7));
 rom[0x47fbec]=0;
 assert(!compose_page(pixels,0));
 free(pixels);
 look_y=-.375f;
 assert(map_zoom_strength(-1,0)==.375f&&map_zoom_strength(1,0)==0.f);
 look_y=.875f;
 assert(map_zoom_strength(1,0)==.875f&&map_zoom_strength(-1,0)==0.f);
 analogue_camera=0;
 assert(map_zoom_strength(1,0)==0.f&&map_zoom_strength(-1,1)==1.f);
 analogue_camera=1;
 SW(0x8034fad0,2);
 assert(map_zoom_strength(1,0)==0.f&&map_zoom_strength(-1,1)==1.f);
 puts("Control pages, malformed data fallback, map zoom and recorded input passed");
}
