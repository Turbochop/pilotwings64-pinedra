#include "aspect.h"
/* Pinedra translation of the game's Fast3D tasks. Memory stays in N64 byte order. */
#include "geometry.h"
#include "smoke_mask.h"
typedef struct {int bpp,fmt,stride,s,t,ms,mt,masks,maskt,ss,ts,width,height,base;} Tile;
typedef struct {
 uint32_t address;
 int w,h,bpp,mode,stride;
 GLuint name;
 uint32_t tint;
 uint8_t *source;
} Texture;
static Texture cache[1400];
static SmokeMask smoke_mask;
static GLuint smoke_name;
// Index sources by guest address while retaining the full data, stride
// and format comparison. Different versions of a reused tile can coexist.
static uint16_t texture_head[512],texture_next[1400];
static int count_tex,draw_count,total_tri,uploads,missed_ops;
// These are independent world tiles. Average the decoded, mirrored texels
// once on upload. Leave cutouts, HUD, masks and atlases at their native size.
static int world_mips;
static int padded_tiles;
static void mip_chain(uint8_t *pixels,int w,int h){
 int level=0;
 while(w>1||h>1){
  int nw=w>1?w/2:1,nh=h>1?h/2:1;
  int dx=w>1?4:0,dy=h>1?4*w:0;
  for(int y=0;y<nh;y++)for(int x=0;x<nw;x++){
   uint8_t *src=pixels+8*(y*w+x),*dst=pixels+4*(y*nw+x);
   for(int k=0;k<4;k++)
    dst[k]=(src[k]+src[k+dx]+src[k+dy]+src[k+dx+dy]+2)>>2;
  }
  w=nw;h=nh;
  glTexImage2D(GL_TEXTURE_2D,++level,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
 }
 // The high-resolution 60 fps path filters four texels within a single mip level.
 // Keep trilinear filtering for 480 and for the 30 fps fallback.
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,
                 high_resolution()&&!half_rate?GL_LINEAR_MIPMAP_NEAREST:GL_LINEAR_MIPMAP_LINEAR);
 world_mips++;
}

static struct {
 Tile tiles[8];Vertex vertex[VERTEX_SLOTS],batch[MAX_ELEMENTS];int count;
 SmokeRect clip;GLuint bound;
 int sp,mode,cycle,tex,tile,dxt,texsize,txw,txh,upload_h,beachsize,vp[4],skip,expanded_main,ortho,anchor;
 uint32_t beach,env,fog,factors,applied_fog;
 int fog_on,dirty,num_lights;
 float zw[8];
 int8_t look[2][3];
 struct {uint8_t color[3];int8_t dir[3];} lights[8];
 struct {uint32_t image;int size,dxt,base;} block[2];
 uint32_t image,geom,combine,comb2,prim,fill,fb;
 uint32_t shadow_list;
 unsigned shadow_ref;
 float sx,sy;
} gfx;
static GeometryBatch geometry;
static void tex_reset(void){
 for(int i=0;i<count_tex;i++){
  glDeleteTextures(1,&cache[i].name);
  free(cache[i].source);
 }
 memset(texture_head,0,sizeof texture_head);
 count_tex=world_mips=padded_tiles=0;smoke_name=0;
}
static int wrap(int v,int n,int mirror){
 if(!mirror)return v;
 return v<n?v:n*2-1-v;
}
// The cloud masks in UVTX 457-461 use vertex alpha for the second cycle.
// The sky gradient is always opaque, including where the mask is zero.
enum { CLOUD_NONE, CLOUD_WHITE, CLOUD_DARK, CLOUD_TINT, CLOUD_HAZE };
static int cloud_mode(void){
 if(gfx.combine==0xfc15fec4&&gfx.comb2==0xf0fff83c)return CLOUD_WHITE;
 if(gfx.combine==0xfc15fec4&&gfx.comb2==0xf0fffdfe)return CLOUD_DARK;
 if(gfx.combine==0xfc40fe0b&&gfx.comb2==0x34fdfd38)return CLOUD_TINT;
 if(gfx.combine==0xfc15fe04&&gfx.comb2==0x4ffe7dfe)return CLOUD_HAZE;
 return CLOUD_NONE;
}
// Detail materials load the full color image first, then a tiny intensity
// map at the end of TMEM. Their coordinates and load addresses differ.
static int detail_map(void){
 return gfx.combine==0xfc20fe04&&gfx.comb2==0xfffff9fc&&
        gfx.tiles[0].base>0&&gfx.tiles[0].fmt==4&&gfx.tiles[1].base==0&&
        gfx.tiles[1].bpp==16&&gfx.block[0].image;
}
// The oil plant flame uses IA8 with a second cycle of (1-I)*PRIM+I.
// This is linear in intensity, so apply it once before filtering. The
// original alpha passes through, independent of vertex and primitive color.
static int intensity_tint(const Tile *t){
 return t->fmt==3&&t->bpp==8&&gfx.combine==0xfc26a0c3&&gfx.comb2==0x10fc9238;
}
static int bind_tile(int id,int world){
 Tile *t=gfx.tiles+(id&7);
 int w=t->width,h=t->height,b=t->bpp;
 if(w<1||h<1||w>512||h>512||!b||!gfx.image)return 0;
 int stride=t->stride? t->stride:w;
 if(stride<w)stride=w;
 // The secondary load can start anywhere in TMEM, including the last
 // 16 bytes. A separately loaded image starts at its own byte zero.
 int bank=t->base!=0&&t->base==gfx.block[1].base;
 int paired=(gfx.combine==0xfc111404||detail_map()||
             (gfx.combine==0xfc26a001&&gfx.comb2==0x1f0493ff))&&
             gfx.block[bank].image&&gfx.block[bank].base==t->base;
 int maxbytes=paired?gfx.block[bank].size:gfx.texsize;
 if(maxbytes>0&&stride*h*b>maxbytes*8)h=maxbytes*8/stride/b;
 if(h<=0||w*h>16384)return 0;
 int mx=t->ms==1,my=t->mt==1;
 int tw=w<<mx,th=h<<my;
 // The two TMEM banks may be loaded from unrelated RAM locations.
 unsigned addr=paired?gfx.block[bank].image&0x7fffff:(gfx.image&0x7fffff)+8*t->base;
 if(addr+((stride*h*b+7)/8)+4>sizeof ram||tw*th>65536)return 0;
 int swapped=b<32&&!(paired?gfx.block[bank].dxt:gfx.dxt);
 int sky=gfx.combine==0xfc627fff && gfx.comb2==0x1ffcfc38;
 int target=gfx.combine==0xfc627fff && gfx.comb2==0x1ffcf238;
 // The ice uses the same interpolation as the flame, followed by shade.
 int ice=gfx.combine==0xfc61fe04&&gfx.comb2==0x1f10fdff;
 uint32_t tint=(ice||intensity_tint(t))?gfx.prim|255u:0;
 int cloud=cloud_mode();
 int opaque=(t->fmt==0&&b==16)||(gfx.combine==0xfc26a004&&t->fmt==4);
 int mip=use_mipmaps&&world&&!sky&&!target&&!cloud&&opaque&&
         tw>=8&&th>=8&&!(tw&(tw-1))&&!(th&(th-1));
 int mode=mip*131072+t->fmt*256+t->ms*16+t->mt*2+swapped+sky*4096+target*8192+cloud*16384;
 int bytes=(stride*h*b+7)/8;
 // An animation or a level reload can replace just one texel at the
 // same guest address. A few sampled words cannot identify the upload.
 // Odd rows with the TMEM half-word swap can read the end of the last word.
 if(swapped)bytes=(bytes+7)&~7;
 if((unsigned)bytes>sizeof ram-addr)return 0;
 gfx.txw=tw;gfx.txh=th;
 // Pinedra resamples non-power-of-two textures if either axis repeats.
 // Keep the S period intact and extend only the clamped bottom edge.
 // Derive this before cache lookup so hits use the same UVs as uploads.
 gfx.upload_h=th;
 if(!(t->ms&2)&&(t->mt&2)&&!(tw&(tw-1))&&(th&(th-1))){
  int rows=1;
  while(rows<th)rows<<=1;
  // tw divides the 65536-texel buffer, so rounding th up still fits.
  gfx.upload_h=rows;
 }
 unsigned bucket=((addr>>3)^(addr>>12))&511;
 for(int i=texture_head[bucket]-1;i>=0;i=texture_next[i]-1){
  Texture *x=cache+i;
  if(x->address==addr&&x->w==tw&&x->h==th&&x->stride==stride&&x->bpp==b&&
     x->mode==mode&&x->tint==tint&&x->source&&!memcmp(x->source,PTR(addr),bytes)){
   gfx.bound=x->name;glBindTexture(GL_TEXTURE_2D,x->name);return 1;
  }
 }
 if(count_tex>=1400)return 0;
 texture_next[count_tex]=texture_head[bucket];texture_head[bucket]=count_tex+1;
 Texture *x=cache+count_tex++;
 *x=(Texture){addr,tw,th,b,mode,stride,0,tint,malloc(bytes)};
 if(x->source)memcpy(x->source,PTR(addr),bytes);
 static uint8_t pixels[4*65536];
 for(int j=0;j<th;j++){
  int yy=wrap(j,h,my);
  for(int i=0;i<tw;i++){
   int xx=wrap(i,w,mx);
   int k=(yy*stride+xx)^((swapped&&(yy&1))?32/b:0);
   uint8_t *p=pixels+4*(j*tw+i);
   int q=B(addr+k*b/8);
   p[3]=255;
   if(b==32){memcpy(p,PTR(addr+4*k),4);}
   else if(b==16){
    uint16_t v=H(addr+k*2);
    if(t->fmt==3){p[0]=p[1]=p[2]=q;p[3]=v;}
    else{p[0]=(v>>11)*255/31;p[1]=(v>>6&31)*255/31;p[2]=(v>>1&31)*255/31;p[3]=(v&1)*255;}
   }else if(b==8){
    p[0]=p[1]=p[2]=t->fmt==3?(q>>4)*17:q;
    if(t->fmt==3)p[3]=(q&15)*17;
   }else{
    q=(k&1)?q&15:q>>4;
    p[0]=p[1]=p[2]=t->fmt==3?(q>>1)*255/7:q*17;
    if(t->fmt==3)p[3]=(q&1)*255;
   }
   if(p[3]!=255)mip=0;
   if((sky&&!high_resolution())||(cloud&&cloud!=CLOUD_HAZE)){
    p[3]=cloud==CLOUD_TINT?255-p[0]:p[0];
    p[0]=p[1]=p[2]=255;
   }
   if(target){p[0]=255;p[3]=255;}
   if(tint){
    int intensity=p[0];
    for(int k=0;k<3;k++){
     int base=(tint>>(24-8*k))&255;
     p[k]=intensity+((255-intensity)*base+127)/255;
    }
   }
  }
 }
 if(gfx.upload_h!=th){
  const uint8_t *edge=pixels+4*tw*(th-1);
  for(int j=th;j<gfx.upload_h;j++)memcpy(pixels+4*tw*j,edge,4*tw);
  padded_tiles++;
 }
 glGenTextures(1,&x->name);gfx.bound=x->name;glBindTexture(GL_TEXTURE_2D,x->name);
 if(tw==64&&th==64&&t->fmt==3&&b==8&&t->ms==2&&t->mt==2&&!mip&&
    addr==(W(V_D_802B6E30+0x138*4)&0x7fffff)){
  build_smoke_mask(&smoke_mask,pixels);
  smoke_name=x->name;
 }
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,t->ms&2?GL_CLAMP_TO_EDGE:GL_REPEAT);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,t->mt&2?GL_CLAMP_TO_EDGE:GL_REPEAT);
 // Store intensity and alpha directly when no colour transform is needed.
 // These formats keep all eight bits of each source channel.
 int format=GL_RGBA;
 if(high_resolution()&&!target&&!cloud&&!tint&&!mip&&b<32){
  if(sky||t->fmt==4)format=GL_LUMINANCE8;
  else if(t->fmt==3)format=GL_LUMINANCE8_ALPHA8;
 }
 glTexImage2D(GL_TEXTURE_2D,0,format,tw,gfx.upload_h,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
 if(mip)mip_chain(pixels,tw,th);
 uploads++;
 return 1;
}
// Only valid inside a draw_picture call. A direct state change must invalidate the cache.
static struct {unsigned seen,on;} enable_cache;
static inline void set_cap(GLenum id,unsigned bit,int b){
 unsigned val=b?bit:0;
 if((enable_cache.seen&bit)&&(enable_cache.on&bit)==val)return;
 enable_cache.seen|=bit;
 enable_cache.on=(enable_cache.on&~bit)|val;
 if(b)glEnable(id);else glDisable(id);
}
static void color(uint32_t rgba){
 glColor4f((rgba>>24)/255.f,(rgba>>16&255)/255.f,(rgba>>8&255)/255.f,(rgba&255)/255.f);
}
// The original geometry processor calculates fog per transformed vertex.
// Use the actual projection for each pass (including the distant terrain
// pass), then let GL interpolate and blend after the texture operations.
static void fog_end(void){
 if(!gfx.fog_on)return;
 glDisable(GL_FOG);glDisableClientState(GL_FOG_COORDINATE_ARRAY);
 gfx.fog_on=0;
}
static void setup_fog(int rect,int count){
 if(rect||!(gfx.geom&0x10000)||(gfx.mode&0xcccc0000u)!=0xc8000000u){fog_end();return;}
 static float coords[MAX_ELEMENTS];
 if(gfx.dirty){
  float m[16],p[16];
  glGetFloatv(GL_MODELVIEW_MATRIX,m);glGetFloatv(GL_PROJECTION_MATRIX,p);
  for(int i=0;i<4;i++)for(int j=0;j<2;j++){
   int k=j+2;
   gfx.zw[i*2+j]=p[k]*m[4*i]+p[k+4]*m[4*i+1]+p[k+8]*m[4*i+2]+p[k+12]*m[4*i+3];
  }
  gfx.dirty=0;
 }
 int scale=(int16_t)(gfx.factors>>16),bias=(int16_t)gfx.factors;
 int visible=0;
 for(int i=0;i<count;i++){
  float *q=gfx.batch[i].pos,*m=gfx.zw;
  float z=q[0]*m[0]+q[1]*m[2]+q[2]*m[4]+m[6];
  float w=q[0]*m[1]+q[1]*m[3]+q[2]*m[5]+m[7];
  float f=w>0.f?(z/w)*scale+bias:0.f;
  coords[i]=f<=0?0.f:f>=255?1.f:f*(1.f/255);
  visible|=f>0;
 }
 if(!visible){fog_end();return;}
 if(!gfx.fog_on){
  glFogi(GL_FOG_COORDINATE_SOURCE,GL_FOG_COORDINATE);
  glFogi(GL_FOG_MODE,GL_LINEAR);glFogf(GL_FOG_START,0);glFogf(GL_FOG_END,1);
  glEnableClientState(GL_FOG_COORDINATE_ARRAY);
  glFogCoordPointer(GL_FLOAT,0,coords);glEnable(GL_FOG);
 }
 if(!gfx.fog_on||gfx.fog!=gfx.applied_fog){
  float rgb[]={(gfx.fog>>24)/255.f,(gfx.fog>>16&255)/255.f,(gfx.fog>>8&255)/255.f,1};
  glFogfv(GL_FOG_COLOR,rgb);gfx.applied_fog=gfx.fog;
 }
 gfx.fog_on=1;
}
// Fast3D MoveMem loads two reflection axes, directional lights, then ambient.
static float direction(const float n[3],const int8_t d[3]){
 float len=sqrtf(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
 return len?(n[0]*d[0]+n[1]*d[1]+n[2]*d[2])/len:0.f;
}
static void shade_vertex(Vertex *p,const float m[16]){
 float n[3],rgb[3];
 for(int i=0;i<3;i++){
  n[i]=m[i]*(int8_t)p->color[0]+m[4+i]*(int8_t)p->color[1]+m[8+i]*(int8_t)p->color[2];
  rgb[i]=gfx.lights[gfx.num_lights].color[i];
 }
 float len=sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
 if(len>0)for(int i=0;i<3;i++)n[i]/=len;
 for(int i=0;i<gfx.num_lights;i++){
  float dot=direction(n,gfx.lights[i].dir);
  if(dot>0)for(int j=0;j<3;j++)rgb[j]+=dot*gfx.lights[i].color[j];
 }
 for(int j=0;j<3;j++)p->color[j]=rgb[j]>=255?255:(int)(rgb[j]+.5f);
 if(gfx.geom&0x40000)for(int i=0;i<2;i++){
  float dot=fmaxf(-1,fminf(1,direction(n,gfx.look[i])));
  p->st[i]=(gfx.geom&0x80000)?acosf(dot)*(32768.f/3.14159265f):(1+dot)*16384;
 }
}
// Interpolate between shade and the highlight color by texel intensity,
// or between shade and the texture by shade alpha on the skydiving layer.
static void mask_blend(int use_alpha,uint32_t color){
 float c[]={(color>>24)/255.f,(color>>16&255)/255.f,(color>>8&255)/255.f,1};
 glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_COMBINE);
 glTexEnvi(GL_TEXTURE_ENV,GL_COMBINE_RGB,GL_INTERPOLATE);
 glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE0_RGB,use_alpha?GL_TEXTURE:GL_CONSTANT);
 glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE1_RGB,GL_PRIMARY_COLOR);
 glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE2_RGB,use_alpha?GL_PRIMARY_COLOR:GL_TEXTURE);
 glTexEnvi(GL_TEXTURE_ENV,GL_OPERAND2_RGB,use_alpha?GL_SRC_ALPHA:GL_SRC_COLOR);
 glTexEnvfv(GL_TEXTURE_ENV,GL_TEXTURE_ENV_COLOR,c);
 glTexEnvi(GL_TEXTURE_ENV,GL_COMBINE_ALPHA,GL_REPLACE);
 glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE0_ALPHA,use_alpha?GL_PRIMARY_COLOR:GL_TEXTURE);
}
// Bind first so the second image uses its own padding, independent of
// the first image. Preserve its original tile scale and shift.
static void map_second(const Tile *q,float second[][2],int n){
 float sx=q->ss<=10?1.f/(1<<q->ss):(1<<(16-q->ss));
 float sy=q->ts<=10?1.f/(1<<q->ts):(1<<(16-q->ts));
 float h=fmaxf(1,q->height);
 if(gfx.upload_h!=gfx.txh)h*=gfx.upload_h/(float)gfx.txh;
 for(int i=0;i<n;i++){
  second[i][0]=(second[i][0]*sx/32-q->s*.25f)/fmaxf(1,q->width);
  second[i][1]=(second[i][1]*sy/32-q->t*.25f)/h;
 }
}
// Each array is prepared once per unique vertex. Reuse the same index
// stream for every pass of a material, preserving winding and draw order.
static inline void submit_batch(int n,int elements){
 if(n==elements)glDrawArrays(GL_TRIANGLES,0,n);
 else glDrawElements(GL_TRIANGLES,elements,GL_UNSIGNED_SHORT,geometry.elements);
}
static void scene_clip(int x,int y,int w,int h){
 gfx.clip=(SmokeRect){x,y,w,h};
 glScissor(x,y,w,h);
}
// UVTX 312 uses a camera-facing quad in the local XZ plane. Decline
// unfamiliar geometry, rotations, wrap modes or projections. This path
// only narrows the scissor of the existing alpha-tested smoke draw.
static int draw_smoke(void){
 const Vertex *v=gfx.batch;
 float m[16],p[16];
 glGetFloatv(GL_MODELVIEW_MATRIX,m);
 if(m[1]||m[2]||m[3]||m[8]||m[10]||m[11]||m[15]!=1||m[0]<=0||m[9]<=0)return 0;
 glGetFloatv(GL_PROJECTION_MATRIX,p);
 if(p[1]||p[3]||p[4]||p[7])return 0;
 float z=m[14],q=z*p[11]+p[15];
 if(!(q>0))return 0;
 GLint vp[4];glGetIntegerv(GL_VIEWPORT,vp);
 float dx=.5f*vp[2]/q,dy=.5f*vp[3]/q;
 float w=200*m[0]*p[0]*dx,h=200*m[9]*p[5]*dy;
 // Keep small sprites in one draw, and stay within the guard band.
 if(!(w>=128&&h>=128&&w*h>=90000&&w<8192&&h<8192))return 0;
 float x=vp[0]+vp[2]*.5f+(p[0]*m[12]+p[8]*z+p[12])*dx-w*.5f;
 float y=vp[1]+vp[3]*.5f+(p[5]*m[13]+p[9]*z+p[13])*dy;
 if(!(x>=-8192&&x+w<8192&&y>=-8192&&y+h<8192))return 0;
 int uv[4][2];
 for(int i=0;i<4;i++){
  if(v[i].pos[0]!=(i==1||i==2?100:-100)||v[i].pos[1]||v[i].pos[2]!=(i>=2?200:0))return 0;
  for(int j=0;j<2;j++){
   float a=v[i].st[j];
   uv[i][j]=a>.5f;
   if(!(fabsf(a-uv[i][j])<=1.f/1024))return 0;
  }
 }
 int axis=uv[0][0]==uv[1][0];
 for(int i=0;i<4;i++){
  if((uv[0][axis]^uv[i][axis])!=(i==1||i==2)||
     (uv[0][1-axis]^uv[i][1-axis])!=(i>=2))return 0;
 }
 SmokeRect c=gfx.clip;
 SmokeRect bounds=smoke_bounds(&smoke_mask,axis,uv[0][axis],uv[0][1-axis],x,y,w,h,c);
 if(bounds.w<=0||bounds.h<=0){
  draw_count--;total_tri-=2;
  return 1;
 }
 if(bounds.w==c.w&&bounds.h==c.h)return 0;
 glScissor(bounds.x,bounds.y,bounds.w,bounds.h);
 submit_batch(4,6);
 glScissor(c.x,c.y,c.w,c.h);
 return 1;
}
static void draw(int rect,int tile){
 int elements=gfx.count;if(!elements)return;gfx.count=0;
 int n=rect?elements:geometry.used;
 start_batch(&geometry);
 int sky=!rect&&gfx.combine==0xfc627fff&&gfx.comb2==0x1ffcfc38;
 int target=!rect&&gfx.combine==0xfc627fff&&gfx.comb2==0x1ffcf238;
 int cloud=rect?CLOUD_NONE:cloud_mode();
 int beach=!rect&&gfx.tex&&gfx.combine==0xfc15fe04&&gfx.comb2==0x2ffd79fc&&gfx.beach;
 int detail=!rect&&gfx.tex&&tile==0&&detail_map();
 int layer=!rect&&gfx.tex&&gfx.combine==0xfc26a001&&gfx.comb2==0x1f0493ff;
 int dual=detail||layer||(!rect&&gfx.tex&&gfx.combine==0xfc111404&&gfx.tiles[1].bpp);
 uint32_t water=gfx.image;
 int water_size=gfx.texsize;
 static float second[MAX_ELEMENTS][2];
 if(beach||dual){
  Tile *q=gfx.tiles;
  for(int i=0;i<n;i++){
   second[i][0]=gfx.batch[i].st[0];second[i][1]=gfx.batch[i].st[1];
  }
  if(dual){
   tile=detail||layer?1:0;
   if(!detail&&!layer&&!gfx.block[1].image){gfx.tiles[1].width=q->width;gfx.tiles[1].height=q->height;}
  }
 }
 if(beach){gfx.image=gfx.beach;gfx.texsize=gfx.beachsize;tile=1;}
 Tile *t=gfx.tiles+tile;
 int old_height=t->height;
 // A final HUD sprite strip can use only the top rows of the loaded tile.
 // Clamp to that slice so filtering cannot pick up the next sprite below it.
 if(rect&&n==6&&(t->mt&2)&&!t->t&&gfx.batch[0].st[1]==0&&t->fmt==0&&t->bpp==16){
  float rows=gfx.batch[2].st[1]/32.f;
  if(rows>=1&&rows<old_height&&rows==(int)rows)t->height=(int)rows;
 }
 int z=!rect&&(gfx.geom&1)&&(gfx.mode&0x30);
 int blend=rect||(gfx.mode&0x4000);
 int tex=(rect||gfx.tex)&&gfx.combine!=0xfcffffff&&bind_tile(tile,z&&!blend&&!beach&&!dual);
 t->height=old_height;
 int snow=tex&&!rect&&gfx.combine==0xfc26a0c4&&gfx.comb2==0x10fc9238;
 int night=tex&&!rect&&gfx.combine==0xfc626805&&gfx.comb2==0x1f1493ff;
 int stars=tex&&!rect&&gfx.combine==0xfc15ffff&&gfx.comb2==0xfffe783c;
 int skydiving=tex&&!rect&&gfx.combine==0xfc15ffff&&gfx.comb2==0x4ffe783c;
 int lit=tex&&!rect&&gfx.combine==0xfc26a003&&
         (gfx.comb2==0x1ffc93f8||gfx.comb2==0x1f0c93ff||gfx.comb2==0x1f1093ff);
 int prim=lit||rect||gfx.combine==0xfc11fe23||gfx.comb2==0xfffffc38;
 setup_fog(rect,n);
 set_cap(GL_DEPTH_TEST,1,z);glDepthMask(z&&(gfx.mode&0x20)?GL_TRUE:GL_FALSE);
 set_cap(GL_BLEND,2,blend);
 int decal=z&&((gfx.mode&0xc00)==0xc00);
 set_cap(GL_POLYGON_OFFSET_FILL,4,decal);
 if(decal)glPolygonOffset(-1,-2);
 set_cap(GL_CULL_FACE,8,!rect&&(gfx.geom&0x3000));
 if(!rect&&(gfx.geom&0x3000))glCullFace(gfx.geom&0x1000?GL_FRONT:GL_BACK);
 set_cap(GL_TEXTURE_2D,16,tex);
 set_cap(GL_ALPHA_TEST,32,tex&&!sky&&(blend||t->fmt==3||(gfx.mode&0x1000)));
 glAlphaFunc(GL_GREATER,blend?.015f:.43f);
 if(tex){
  float sx=(rect?1:gfx.sx)/(32*gfx.txw),sy=(rect?1:gfx.sy)/(32*gfx.upload_h);
  if(!rect){
   sx*=t->ss<=10?1.f/(1<<t->ss):(1<<(16-t->ss));
   sy*=t->ts<=10?1.f/(1<<t->ts):(1<<(16-t->ts));
  }
  // Radar quadrants use texels 0..34 of padded 64x64 IA8 tiles.
  // Map to texel centers so the repeat sampler never blends padding into seams.
  int radar=0;
  if(!rect&&!z&&elements==6&&t->fmt==3&&t->bpp==8&&gfx.txw==64&&gfx.txh==64){
   for(int id=0x122;id<=0x125;id++){
    if((W(V_D_802B6E30+id*4)&0x7fffff)==(gfx.image&0x7fffff)){radar=1;break;}
   }
  }
  float s0=t->s/(4.f*gfx.txw),t0=t->t/(4.f*gfx.upload_h);
  if(radar){s0-=.5f/gfx.txw;t0-=.5f/gfx.txh;}
  map_uv(gfx.batch,n,sx,sy,s0,t0);
  glEnableClientState(GL_TEXTURE_COORD_ARRAY);
  glTexCoordPointer(2,GL_FLOAT,sizeof(Vertex),gfx.batch->st);
  if(night){
   // E * (S * (1-I) + I) = lerp(S*E, E, I). Keep texture alpha.
   for(int i=0;i<n;i++)for(int k=0;k<3;k++){
    uint8_t *p=gfx.batch[i].color;
    p[k]=(p[k]*(gfx.env>>(24-8*k)&255)+127)/255;
   }
  }
  if(snow||night||skydiving)mask_blend(skydiving,night?gfx.env:0xffffffffu);
  else if(sky&&high_resolution()){
   // A luminance blend toward white equals a decal with white RGB and
   // intensity in alpha. Both preserve the incoming vertex alpha.
   const float white[4]={1,1,1,1};
   glTexEnvfv(GL_TEXTURE_ENV,GL_TEXTURE_ENV_COLOR,white);
   glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_BLEND);
  }else glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,sky?GL_DECAL:layer?GL_REPLACE:GL_MODULATE);
 }else glDisableClientState(GL_TEXTURE_COORD_ARRAY);
 if(target||(tex&&intensity_tint(t))){glDisableClientState(GL_COLOR_ARRAY);glColor4f(1,1,1,1);}
 else if(prim){
  glDisableClientState(GL_COLOR_ARRAY);color(gfx.prim);
 }else{
  glEnableClientState(GL_COLOR_ARRAY);
  glColorPointer(4,GL_UNSIGNED_BYTE,sizeof(Vertex),gfx.batch->color);
 }
 glVertexPointer(3,GL_FLOAT,sizeof(Vertex),gfx.batch->pos);
 if(stars){
  enable_cache.seen=0;
  // Add I * vertex alpha to the background gradient. Multiplication
  // loses the stars wherever the gradient is black.
  glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);
  submit_batch(n,elements);
  for(int i=0;i<n;i++)memset(gfx.batch[i].color,255,3);
  glEnable(GL_TEXTURE_2D);glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA,GL_ONE);submit_batch(n,elements);
  glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
  total_tri+=elements/3*2;draw_count+=2;return;
 }
 if(cloud&&tex){
  enable_cache.seen=0;
  // First draw shade S. Then mix toward white, black or the primitive
  // tint by I*A, with I from the texture and A from the original mesh.
  glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);
  submit_batch(n,elements);
  glEnable(GL_TEXTURE_2D);glEnable(GL_BLEND);
  if(cloud==CLOUD_HAZE){
   // S * ((I - S) * A + S). First multiply by S, then blend S*I.
   glDisable(GL_TEXTURE_2D);glBlendFunc(GL_ZERO,GL_SRC_COLOR);
   submit_batch(n,elements);
   glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glEnable(GL_TEXTURE_2D);
   glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
   // For this material the intensity belongs in RGB and alpha stays one.
  }else{
   uint32_t tint=cloud==CLOUD_TINT?gfx.prim:cloud==CLOUD_DARK?0:0xffffffff;
   for(int i=0;i<n;i++){
    uint8_t *p=gfx.batch[i].color;
    p[0]=tint>>24;p[1]=tint>>16;p[2]=tint>>8;
   }
  }
  submit_batch(n,elements);
  total_tri+=elements/3*(cloud==CLOUD_HAZE?3:2);draw_count+=cloud==CLOUD_HAZE?3:2;
  return;
 }
 if(tex&&dual){
  enable_cache.seen=0;
  glActiveTexture(GL_TEXTURE1);glClientActiveTexture(GL_TEXTURE1);
  glEnable(GL_TEXTURE_2D);bind_tile(1-tile,0);
  map_second(gfx.tiles+1-tile,second,n);
  glEnableClientState(GL_TEXTURE_COORD_ARRAY);
  glTexCoordPointer(2,GL_FLOAT,0,second);
  glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
 }
 // Rocket Belt's sea-level box uses the framebuffer for both blender
 // inputs (GFX_STATE_10000000). Preserve its depth, never its face colors.
 int depth_only=!rect&&gfx.mode==0x1d1903f0;
 if(depth_only)glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
 if(!(tex&&n==4&&elements==6&&!rect&&smoke_name&&gfx.bound==smoke_name&&
      gfx.combine==0xfc1219ff&&gfx.comb2==0xfffffe38&&gfx.mode==0x0c1849d8&&
      gfx.geom==0x205&&draw_smoke()))submit_batch(n,elements);
 if(depth_only)glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
 if(tex&&dual){
  glDisableClientState(GL_TEXTURE_COORD_ARRAY);glDisable(GL_TEXTURE_2D);
  glClientActiveTexture(GL_TEXTURE0);glActiveTexture(GL_TEXTURE0);
 }
 if(beach){
  enable_cache.seen=0;
  gfx.image=water;gfx.texsize=water_size;
  // The second image sits at TMEM offset 0x100, but has a separate RAM pointer.
  int base=gfx.tiles[0].base;gfx.tiles[0].base=0;
  if(bind_tile(0,0)){
   map_second(gfx.tiles,second,n);
   glEnable(GL_BLEND);glDepthMask(GL_FALSE);
   glTexCoordPointer(2,GL_FLOAT,0,second);submit_batch(n,elements);
  }
  gfx.tiles[0].base=base;
 }
 total_tri+=elements/3;draw_count++;
}
// A single mapping for authored screen coordinates, including both
// texture rectangles and polygonal HUDs. Keep their shared edges identical.
static int ui_left(void){
 int gutter=(screen_width()-ui_width())/2;
 return gutter*(1+(gfx.anchor==1||gfx.anchor==-1?gfx.anchor:0));
}
static int ui_x(int x2){
 return ui_left()+(int)roundf((x2*.5f-VIEW_X)*(ui_width())/VIEW_W);
}
static int ui_y(int y2){
 return screen_height()-(int)roundf(canvas_y(240-y2*.5f));
}
static void canvas_view(int x,int y,int w,int h){
 int l=ui_x(x),b=ui_y(y);
 glViewport(l,b,ui_x(x+w)-l,ui_y(y+h)-b);
}
static void apply_view(void){
 const int *p=gfx.vp;
 if(p[2]>=638&&p[3]>=478&&(!gfx.ortho||gfx.anchor==2))
  glViewport(0,0,screen_width(),screen_height());
 else canvas_view(p[0],p[1],p[2],p[3]);
}
static void rectangle(uint32_t w,uint32_t v,uint32_t st,uint32_t delta,int fill){
 float l=(v>>12&4095)*.25f,t=(v&4095)*.25f,r=(w>>12&4095)*.25f,b=(w&4095)*.25f;
 if(gfx.cycle>=2){r+=1;b+=1;}
 if((gfx.fb&0x7fffff)==0x3da800){
  glDepthMask(GL_TRUE);glClear(GL_DEPTH_BUFFER_BIT);return;
 }
 if(!fill&&delta==0x00200020&&((v>>24)&7)==1)return;
 uint32_t old=gfx.prim,cc=gfx.combine;
 if(fill){
  unsigned c=gfx.fill;
  gfx.prim=((c>>11&31)*255u/31<<24)|((c>>6&31)*255/31<<16)|((c>>1&31)*255/31<<8)|255;
  gfx.combine=0xfcffffff;
 }
 float x=(int16_t)(st>>16),y=(int16_t)st;
 float dx=(int16_t)(delta>>16)*(r-l)/(gfx.cycle==2?128.f:32.f),dy=(int16_t)delta*(b-t)/32.f;
 int backdrop=wide&&gfx.anchor==4;
 if(!backdrop&&!(fill&&l<=GAME_LEFT&&r>=GAME_RIGHT))canvas_view(0,0,640,480);
 else glViewport(0,0,screen_width(),screen_height());
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();
 if(backdrop)glOrtho(0,320,210,30,-1,1);
 else glOrtho(0,320,240,0,-1,1);
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
 for(int j=0;j<6;j++){
  int right=j==1||j==2||j==4,bottom=j==2||j==4||j==5;
  gfx.batch[j]=(Vertex){{right?r:l,bottom?b:t,0},{x+(right?dx:0),y+(bottom?dy:0)},{255,255,255,255}};
 }
 gfx.count=6;draw(1,(v>>24)&7);
 glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
 apply_view();
 gfx.prim=old;gfx.combine=cc;
}
static void overlay(float opacity,float shade);
static int fade_quad(void){
 unsigned mask=0;
 for(int i=0;i<4;i++){
  Vertex *p=&gfx.vertex[i];
  if(p->pos[2]||memcmp(p->color,gfx.vertex[0].color,4))return 0;
  if(p->color[0]!=p->color[1]||p->color[0]!=p->color[2])return 0;
  int x=p->pos[0],y=p->pos[1];
  // Menu and results dimmers use the uncropped full canvas.
  if(!(gfx.ortho&&(x==0||x==320)&&(y==0||y==240))){
   if(x!=GAME_LEFT-1&&x!=GAME_LEFT&&x!=GAME_RIGHT&&x!=GAME_RIGHT+1)return 0;
   if(y!=GAME_BOTTOM-1&&y!=GAME_BOTTOM&&y!=GAME_TOP&&y!=GAME_TOP+1)return 0;
  }
  mask|=1<<((x>160)+2*(y>120));
 }
 return mask==15;
}
static unsigned budget;
static int8_t held_anchors[sizeof anchors];
static const int8_t *scene_anchors;
static void run_list(uint32_t at,int level){
 if(level>18)fault(at);
 for(;budget;at+=8){
  budget--;
  if(wide&&!level){
   unsigned i=(at-V_gGfxDisplayListBase)/8;
   int side=i<sizeof anchors?scene_anchors[i]:0;
   if(side!=gfx.anchor){
    if(gfx.count)draw(0,gfx.tile);
    gfx.anchor=side;
    apply_view();
   }
  }
  uint32_t w=W(at),v=W(at+4),op=w>>24;
  int arg=w>>16&255;
  if(op!=4&&op!=0xbf&&op!=6&&op!=0xb8&&gfx.count)draw(0,gfx.tile);
  switch(op){
  case 0x01:{
   gfx.dirty=1;
   float m[16];
   unpack_matrix(m,v);
   if((arg&3)==3){
    gfx.ortho=m[11]==0&&m[15]==1;
    apply_view();
   }
   glMatrixMode((arg&1)?GL_PROJECTION:GL_MODELVIEW);
   if((arg&4)&&gfx.sp<28){glPushMatrix();gfx.sp++;}
   if(arg&2)glLoadMatrixf(m);else glMultMatrixf(m);
   break;}
  case 3:if(arg==0x80){
   int sx=H(v),sy=H(v+2),tx=(int16_t)H(v+8),ty=(int16_t)H(v+10);
   if(sx>0&&sy>0&&sx<=640&&sy<=480){
    gfx.vp[0]=(tx-sx)/2;gfx.vp[1]=480-(ty+sy)/2;gfx.vp[2]=sx;gfx.vp[3]=sy;
    // The retail overscan rectangle projects to x=10..629, y=6..453.
    // Only remap the main camera and full HUD, preserving inset viewports.
    int main_view=sx==MAIN_SX&&sy==MAIN_SY&&tx==MAIN_TX&&ty==MAIN_TY;
    if(main_view)gfx.expanded_main=1;
    if(main_view){gfx.vp[0]=gfx.vp[1]=0;gfx.vp[2]=640;gfx.vp[3]=480;}
    apply_view();
   }
  }else if(arg==0x82||arg==0x84){
   memcpy(gfx.look[arg==0x82],PTR(v+8),3);
  }else if(arg>=0x86&&arg<=0x94&&!(arg&1)){
   int k=(arg-0x86)/2;
   memcpy(gfx.lights[k].color,PTR(v),3);memcpy(gfx.lights[k].dir,PTR(v+8),3);
  }break;
  case 4:{
   float model[16];
   if(gfx.geom&0x20000)glGetFloatv(GL_MODELVIEW_MATRIX,model);
   int first=arg&15,number=(arg>>4)+1;
   if(first+number>16)fault(at);
   invalidate_slots(&geometry,first,number);
   load_vertices(gfx.vertex+first,v,number);
   if(gfx.geom&0x20000)for(int j=0;j<number;j++)shade_vertex(gfx.vertex+first+j,model);
   gfx.skip=0;
   // Route the exact US border and HUD fade quads through the whole output.
   if(first==0&&number==4&&fade_quad()){
    draw(0,gfx.tile);
    const uint8_t *c=gfx.vertex->color;
    overlay(c[3]/255.f,c[0]/255.f);gfx.skip=2;
    glEnable(GL_SCISSOR_TEST);apply_view();
    if(c[3]==255||!c[3])printf("Full fade %d shade %d alpha %d\n",frame,c[0],c[3]);
   }
   break;}
  case 6:{
   // uvGfxStateDrawDL draws the same column twice. The N64 writes black
   // over visible back faces with the depth buffer bound as a color image.
   // Mark those samples in stencil instead, keeping scene depth intact.
   int back=!level&&!arg&&(gfx.fb&0x7fffff)==0x3da800&&
            (gfx.geom&0x3001)==0x1001&&gfx.combine==0xfcffffff&&gfx.comb2==0xfffffc38;
   int front=!level&&!arg&&gfx.shadow_list&&v==gfx.shadow_list&&
             (gfx.geom&0x3001)==0x2001&&gfx.combine==0xfcffffff&&gfx.comb2==0xfffe7838;
   if(back||front){
    draw(0,gfx.tile);
    glEnable(GL_STENCIL_TEST);
    if(back){
     gfx.shadow_list=v;
     glStencilFunc(GL_ALWAYS,++gfx.shadow_ref,0xff);
     glStencilOp(GL_KEEP,GL_KEEP,GL_REPLACE);
     glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
    }else{
     // Only the surface between the two faces receives the model's tint.
     glStencilFunc(GL_NOTEQUAL,gfx.shadow_ref,0xff);
     glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);
    }
   }
   run_list(v,level+1);
   if(back||front){
    draw(0,gfx.tile);
    if(back)glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    else gfx.shadow_list=0;
    glDisable(GL_STENCIL_TEST);
   }
   if(arg)return;
   break;}
  case 0xb6:gfx.geom&=~v;break;
  case 0xb7:gfx.geom|=v;break;
  case 0xb8:return;
  case 0xb9:if((w&65535)==0x31d)gfx.mode=v;break;
  case 0xba:if((w&65535)==0x1402)gfx.cycle=v>>20&3;break;
  case 0xbb:gfx.tex=w&1;gfx.tile=w>>8&7;gfx.sx=(v>>16)/65535.f;gfx.sy=(v&65535)/65535.f;break;
  case 0xbd:gfx.dirty=1;glMatrixMode(GL_MODELVIEW);if(gfx.sp){glPopMatrix();gfx.sp--;}break;
  case 0xbf:
   for(;;){
    if(gfx.skip)gfx.skip--;
    else {
     if(gfx.count>=MAX_ELEMENTS)draw(0,gfx.tile);
     emit_triangle(&geometry,gfx.batch,gfx.vertex,gfx.count,v,at);
     gfx.count+=3;
    }
    // A wide top-level command may change HUD anchoring. Keep it in the dispatcher.
    if(!budget||(wide&&!level)||(W(at+8)>>24)!=0xbf)break;
    budget--;at+=8;v=W(at+4);
   }
   break;
  case 0xe4:rectangle(w,v,W(at+12),W(at+20),0);at+=16;break;
  case 0xed:{
   int x=(w>>12&4095)/2,y=(w&4095)/2,r=(v>>12&4095)/2,b=(v&4095)/2;
   if(x<=2*GAME_LEFT&&r>=2*GAME_RIGHT&&y<=2*(240-GAME_TOP)&&b>=2*(240-GAME_BOTTOM))
    scene_clip(0,0,screen_width(),screen_height());
   else if(r>x&&b>y){
    int l=ui_x(x),bottom=ui_y(480-b);
    scene_clip(l,bottom,ui_x(r)-l,ui_y(480-y)-bottom);
   }
   break;}
  case 0xf2:{
   Tile *t=gfx.tiles+(v>>24&7);
   t->s=(w>>12)&4095;t->t=w&4095;
   t->width=(((v>>12)-t->s)&4095)/4+1;t->height=((v-t->t)&4095)/4+1;
   break;}
  case 0xf3:{
   gfx.dxt=v&4095;gfx.texsize=((v>>12&4095)+1)*gfx.texsize/8;
   int offset=gfx.tiles[v>>24&7].base;
   {
    int i=offset!=0;gfx.block[i].base=offset;gfx.block[i].image=gfx.image;
    gfx.block[i].size=gfx.texsize;gfx.block[i].dxt=gfx.dxt;
   }
   break;}
  case 0xf5:{
   Tile *t=gfx.tiles+(v>>24&7);
   t->base=w&511;t->bpp=4<<((w>>19)&3);t->fmt=w>>21&7;
   t->stride=(w>>9&511)*64/t->bpp;if(t->bpp==32)t->stride*=2;
   t->ms=v>>8&3;t->mt=v>>18&3;t->masks=v>>4&15;t->maskt=v>>14&15;
   t->ss=v&15;t->ts=v>>10&15;break;}
  case 0xf6:rectangle(w,v,0,0,1);break;
  case 0xf7:gfx.fill=v;break;
  case 0xfa:gfx.prim=v;break;
  case 0xfc:gfx.beach=0;gfx.block[0].image=gfx.block[1].image=0;gfx.combine=w;gfx.comb2=v;break;
  case 0xfd:if(gfx.combine==0xfc15fe04&&(w>>19&31)==2){gfx.beach=v;gfx.beachsize=2048;}gfx.image=v;gfx.texsize=4<<((w>>19)&3);break;
  case 0xff:gfx.fb=v;break;
  case 0xbc:
   if((w&255)==8)gfx.factors=v;
   else if((w&255)==2&&v>=0x80000020u&&v<=0x80000100u)gfx.num_lights=((v&511)>>5)-1;
   break;
  case 0xf8:gfx.fog=v;break;
  case 0xfb:gfx.env=v;break;
  case 0:case 0xb4:case 0xe6:case 0xe7:case 0xe8:case 0xe9:
  case 0xf9:case 0xfe:break;
  default:if(missed_ops++<10)printf("Unhandled %08x %08x\n",w,v);
  }
 }
 fault(at);
}
static void overlay(float opacity,float shade){
 enable_cache.seen=0;
 if(opacity<=0)return;
 fog_end();
 float v[]={-1,-1,1,-1,1,1,-1,1};
 glViewport(0,0,screen_width(),screen_height());glDisable(GL_SCISSOR_TEST);
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
 glDisable(GL_CULL_FACE);glDisable(GL_TEXTURE_2D);glDisable(GL_ALPHA_TEST);glDisable(GL_DEPTH_TEST);
 glDisable(GL_POLYGON_OFFSET_FILL);
 glDisableClientState(GL_COLOR_ARRAY);glDisableClientState(GL_TEXTURE_COORD_ARRAY);
 glEnable(GL_BLEND);glColor4f(shade,shade,shade,opacity);
 glVertexPointer(2,GL_FLOAT,0,v);glDrawArrays(GL_TRIANGLE_FAN,0,4);
 glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
}
// Draw the same projected particles as the CPU callback, before its
// framebuffer clipping. Reset the scissor left by the last HUD element.
static void draw_snow(void){
 if(!flakes.count)return;
 glDisable(GL_SCISSOR_TEST);
 glViewport(0,0,screen_width(),screen_height());
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
 glDisable(GL_TEXTURE_2D);glDisable(GL_ALPHA_TEST);glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);
 glDisableClientState(GL_TEXTURE_COORD_ARRAY);glDisableClientState(GL_COLOR_ARRAY);
 glVertexPointer(2,GL_FLOAT,0,flakes.pos);glColor4f(1,1,1,1);glPointSize(screen_height()/240.f);glDrawArrays(GL_POINTS,0,flakes.count);
 glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
}
// US screen_fadeout sends just a quad. Replay the preceding scene with
// the requested opacity each frame instead of blending into an old swap.
// The first fade pass uses the opposite list, so the prior one is intact.
enum { SCENE_BYTES=V_gGfxLookTransform-V_gGeomVertexData };
static uint8_t held_scene[SCENE_BYTES],live_scene[SCENE_BYTES];
static uint32_t scene_list;
static int scene_state=-1,fade_steps;
static int hold_picture(int outgoing){
 if(!scene_list||scene_state!=outgoing)return 0;
 memcpy(held_scene,PTR(V_gGeomVertexData),SCENE_BYTES);
 if(wide)memcpy(held_anchors,anchors,sizeof anchors);
 return 1;
}
// snap.c alone uses this fixed timestep, both in flight and in the menus.
// A short list by itself says nothing about whether the last picture is needed.
static int photo_page(void){return W(V_gGfxFrameTimeFixed)==0x3727c5ac;}
static int scene_opacity(uint32_t dl,unsigned count){
 int album=photo_page();
 if(scene_state!=last||album){scene_state=last;scene_list=0;fade_steps=0;}
 if(album)return -1;
 // Options redraws the border, background and labels in only 80 commands.
 // Setup (4 and 9) sends two short clears. Never replay a previous state.
 if(count>=160||(last==7&&count>26)){scene_list=dl;fade_steps=0;return -1;}
 if(!scene_list)return -1;
 if(fade_steps&&(count==20||count==12)){fade_steps++;return 255;}
 unsigned at=17;
 if(count==26&&W(dl+17*8)!=0x04300040)at++;
 if((count!=25&&count!=26)||
    W(dl+at*8)!=0x04300040||W(dl+(at+1)*8)!=0xbf000000){
  scene_list=0;fade_steps=0;return -1;
 }
 uint32_t v=W(dl+at*8+4);
 if(B(v+12)||B(v+13)||B(v+14))return -1;
 if(!fade_steps&&!hold_picture(last))return -1;
 fade_steps++;
 return B(v+15);
}
#ifndef PW64_LIST_ONLY
#include "kun.h"
#include "menu.h"
#endif
static void draw_picture(uint32_t dl,int fade,int retain){
 enable_cache.seen=0;
 start_batch(&geometry);
 draw_count=total_tri=uploads=0;
 memset(&gfx,0,sizeof gfx);gfx.dirty=1;gfx.num_lights=1;gfx.prim=gfx.env=0xffffffff;gfx.vp[2]=640;gfx.vp[3]=480;
 glViewport(0,0,screen_width(),screen_height());
 glDisable(GL_SCISSOR_TEST);glDepthMask(GL_TRUE);
 glClearColor(0,0,0,1);glClear((retain?0:GL_COLOR_BUFFER_BIT)|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);
 if(fade==255)return;
#ifndef PW64_LIST_ONLY
 if(ctrl.ready&&control_frame==frame&&fade<0){glEnableClientState(GL_VERTEX_ARRAY);control_page();return;}
#endif
 glEnable(GL_SCISSOR_TEST);scene_clip(0,0,screen_width(),screen_height());
 glDepthFunc(GL_LEQUAL);glShadeModel(GL_SMOOTH);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
 glEnableClientState(GL_VERTEX_ARRAY);
 budget=100000;
 scene_anchors=fade>=0?held_anchors:anchors;
 if(fade>=0){
  // No guest code runs here. Restore both scratch buffers before returning.
  uint8_t *scratch=PTR(V_gGeomVertexData);
  memcpy(live_scene,scratch,SCENE_BYTES);
  memcpy(scratch,held_scene,SCENE_BYTES);
  run_list(scene_list,0);draw(0,gfx.tile);
  memcpy(scratch,live_scene,SCENE_BYTES);
 }else {run_list(dl,0);draw(0,gfx.tile);}
 glMatrixMode(GL_MODELVIEW);
 fog_end();
 while(gfx.sp>0){glPopMatrix();gfx.sp--;}
#ifndef PW64_LIST_ONLY
 kun_draw(fade);
 if(kun.on&&arrow_frame>=start_frame&&(arrow_frame==frame||(fade>=0&&frame-arrow_frame<=1+fade_steps)))mission_sticks();
#endif
 if(fade>=0)overlay(fade/255.f,0);
}
enum { FLIGHT_FADE_STEPS=15 };
static void darken_departure(int step){
 float t=step/(float)FLIGHT_FADE_STEPS;
 draw_picture(scene_list,(int)(255*t*t*(3-2*t)+.5f),0);
}
// The album is built over many guest frames. Keep its color image offscreen
// so the window's row stride never has to change to sample a previous swap.
// Depth and stencil, like the ordinary renderer's, are cleared every frame.
static GLuint album_fbo,album_color,album_depth;
static int album_fallback;
static void close_album(void){
 if(album_fbo)glDeleteFramebuffersEXT(1,&album_fbo);
 if(album_depth)glDeleteRenderbuffersEXT(1,&album_depth);
 if(album_color)glDeleteTextures(1,&album_color);
 album_fbo=album_depth=album_color=0;
 if(album_fallback){pnd_gl_preserve(0);album_fallback=0;}
}
static void open_album(void){
 int w=screen_width(),h=screen_height();
 glGenFramebuffersEXT(1,&album_fbo);
 glGenTextures(1,&album_color);
 glGenRenderbuffersEXT(1,&album_depth);
 if(album_fbo&&album_color&&album_depth){
  glBindTexture(GL_TEXTURE_2D,album_color);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
  glBindTexture(GL_TEXTURE_2D,0);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT,album_fbo);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT,GL_COLOR_ATTACHMENT0_EXT,GL_TEXTURE_2D,album_color,0);
  glBindRenderbufferEXT(GL_RENDERBUFFER_EXT,album_depth);
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT,GL_DEPTH24_STENCIL8_EXT,w,h);
  glBindRenderbufferEXT(GL_RENDERBUFFER_EXT,0);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT,GL_DEPTH_ATTACHMENT_EXT,GL_RENDERBUFFER_EXT,album_depth);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT,GL_STENCIL_ATTACHMENT_EXT,GL_RENDERBUFFER_EXT,album_depth);
  if(glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT)==GL_FRAMEBUFFER_COMPLETE_EXT){
   printf("Album page %dx%d state %d frame %d\n",w,h,last,frame);
   return;
  }
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT,0);
 }
 close_album();
 // A driver without a usable render target can still show partial pages.
 puts("Album target unavailable, using preserved window");
 pnd_gl_preserve(1);album_fallback=1;
}
static void draw_album(uint32_t dl){
 int retain=album_fbo||album_fallback;
 if(!retain)open_album();
 else if(album_fbo)glBindFramebufferEXT(GL_FRAMEBUFFER_EXT,album_fbo);
 draw_picture(dl,-1,retain);
 if(album_fbo){
  int w=screen_width(),h=screen_height();
  glDisable(GL_SCISSOR_TEST);
  glBindFramebufferEXT(GL_DRAW_FRAMEBUFFER_EXT,0);
  glBlitFramebufferEXT(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
  glBindFramebufferEXT(GL_READ_FRAMEBUFFER_EXT,0);
 }
}
static void render_frame(uint32_t dl){
 static int state=-1;
 unsigned count=W(V_gGfxElementCount);
 int fade=scene_opacity(dl,count);
 if(state!=last||count_tex>1100){tex_reset();state=last;}
 if(photo_page()){draw_album(dl);return;}
 if(album_fbo||album_fallback)close_album();
 draw_picture(dl,fade,0);
 if(fade>=0){
  if(count==12)printf("Scene fade state %d steps %d frame %d gl=%04x\n",last,fade_steps,frame,glGetError());
  return;
 }
 if(last==5 && W(0x80249230)==0x8033ff30)draw_snow();
 int age=frame-start_frame;
 // The flight continues through the assessment and the Cannonball tally.
 // resultDrawTally already dims the scene behind the text over 1.5 s.
 int ramp;
 switch(last){
 case 0:case 4:case 6:case 8:case 9:case 13:ramp=0;break;
 case 5:ramp=B(V_D_80362698+0xa4)?22:0;break; // Live starts cut directly to flight.
 default:ramp=12;break;
 }
 if(age>=0&&age<ramp){
  float x=1-age/(float)ramp;overlay(x*x*(3-2*x),0);
 }
 if(frame%180==0&&(frame||uploads))printf("Draw %d groups %d tris %d textures %d new %d mips %d gl=%04x padded %d\n",frame,draw_count,total_tri,count_tex,uploads,world_mips,glGetError(),padded_tiles);
}
