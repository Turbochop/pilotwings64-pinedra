#pragma once
#include <stdlib.h>

// The game continues to author menus, sprites and inset views at 320x240.
// Display shape and raster size are independent. Both 16:9 modes
// share the world frustum, culling planes and HUD anchor logic.
static int wide,anamorphic,half_rate,xga;
static int use_mipmaps=1,msaa_override=-1;
float pw64_lod_scale=1.f;
static void aspect_init(void){
 const char *ratio=getenv("PW64_ASPECT");
 anamorphic=ratio&&!strcmp(ratio,"anamorphic");
 wide=anamorphic||(ratio&&!strcmp(ratio,"16:9"));
 // Select the raster independently of the 4:3 camera and projection.
 const char *height=getenv("PW64_4X3_HEIGHT");
 xga=!wide&&(!height||!strcmp(height,"768"));
 const char *rate=getenv("PW64_RENDER_HZ"),*lod=getenv("PW64_LOD");
 half_rate=rate&&!strcmp(rate,"30");
 const char *mips=getenv("PW64_MIPMAPS"),*msaa=getenv("PW64_MSAA");
 use_mipmaps=!mips||strcmp(mips,"0")!=0;
 msaa_override=msaa&&!strcmp(msaa,"1")?1:msaa&&!strcmp(msaa,"0")?0:-1;
 // Standard 4:3 keeps higher detail longer. Explicit 100 is the comparison path.
 pw64_lod_scale=(lod?!strcmp(lod,"125"):!wide)?1.25f:1.f;
}
static int high_resolution(void){return xga||(wide&&!anamorphic);}
static int screen_width(void){return xga?1024:wide&&!anamorphic?1280:640;}
static int screen_height(void){return xga?768:wide&&!anamorphic?720:480;}

// The original UI occupies three quarters of a widescreen picture.
// On a 640x480 anamorphic raster this is 480x480 before HDMI scaling.
static int ui_width(void){return wide?screen_width()*3/4:screen_width();}

enum { DL_SLOTS=4200, FONT_SLOTS=30 };
static int8_t anchors[2*DL_SLOTS];

// uvGfxClipRect pads the 300x214 game area by five source pixels
// on every side. Keep that guard band for both output formats.
enum { GAME_LEFT=10, GAME_RIGHT=310, GAME_BOTTOM=18, GAME_TOP=232, GAME_PAD=5,
       VIEW_W=GAME_RIGHT-GAME_LEFT+2*GAME_PAD, VIEW_H=GAME_TOP-GAME_BOTTOM+2*GAME_PAD,
       VIEW_X=GAME_LEFT-GAME_PAD, VIEW_Y=GAME_BOTTOM-GAME_PAD, VIEW_T=240-GAME_TOP-GAME_PAD,
       MAIN_SX=2*VIEW_W, MAIN_SY=2*VIEW_H,
       MAIN_TX=2*(GAME_LEFT+GAME_RIGHT), MAIN_TY=2*(480-GAME_TOP-GAME_BOTTOM) };
static float canvas_y(float top_down){
 return (top_down-VIEW_T)*screen_height()/VIEW_H;
}
enum { MAX_FLAKES=800 };
static struct {
 unsigned count;
 float pos[MAX_FLAKES][2];
} flakes;
