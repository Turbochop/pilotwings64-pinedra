/* Pinedra translation of the game's Fast3D tasks. Memory stays in N64 byte order. */
typedef struct {float pos[3],st[2];uint8_t color[4];} Vertex;
typedef struct {int bpp,fmt,stride,s,t,ms,mt,masks,maskt,ss,ts,width,height,base;} Tile;
typedef struct {uint32_t address,hash;int w,h,bpp,mode;GLuint name;uint32_t tint;} Texture;
static Texture cache[1400];
static int count_tex,draw_count,total_tri,uploads,missed_ops;
// These are independent world tiles. Average the decoded, mirrored texels
// once on upload. Leave cutouts, HUD, masks and atlases at their native size.
static int world_mips;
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
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
 world_mips++;
}

static struct {
 Tile tiles[8];Vertex vertex[16],batch[3072];int count;
 int sp,mode,cycle,tex,tile,dxt,texsize,txw,txh,beachsize,vp[4],skip,expanded_main;
 uint32_t beach;
 struct {uint32_t image;int size,dxt;} block[2];
 uint32_t image,geom,combine,comb2,prim,fill,fb;
 float sx,sy;
} gfx;
static void tex_reset(void){
 for(int i=0;i<count_tex;i++)glDeleteTextures(1,&cache[i].name);
 count_tex=world_mips=0;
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
// map at the end of TMEM. Sample the full-size artwork on tile 1.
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
 if(w<1||h<1||w>512||h>256||!b||!gfx.image)return 0;
 int stride=t->stride? t->stride:w;
 if(stride<w)stride=w;
 int bank=t->base==256;
 int paired=(gfx.combine==0xfc111404&&gfx.block[0].image&&gfx.block[1].image)||
            (id==1&&detail_map());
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
 uint32_t tint=intensity_tint(t)?gfx.prim&0xffffff00u:0;
 int cloud=cloud_mode();
 int opaque=(t->fmt==0&&b==16)||(gfx.combine==0xfc26a004&&t->fmt==4);
 int mip=world&&!sky&&!target&&!cloud&&opaque&&
         tw>=8&&th>=8&&!(tw&(tw-1))&&!(th&(th-1));
 int mode=mip*131072+t->fmt*256+t->ms*16+t->mt*2+swapped+sky*4096+target*8192+cloud*16384;
 int bytes=(stride*h*b+7)/8;
 uint32_t hash=0;
 for(int i=0;i<bytes;i+=bytes/6+1)hash=hash*65599u+W(addr+i);
 hash=hash*65599u+W(addr+bytes-4);
 gfx.txw=tw;gfx.txh=th;
 for(int i=count_tex-1;i>=0;i--){
  Texture *x=cache+i;
  if(x->address==addr&&x->hash==hash&&x->w==tw&&x->h==th&&x->bpp==b&&x->mode==mode&&x->tint==tint){
   glBindTexture(GL_TEXTURE_2D,x->name);return 1;
  }
 }
 if(count_tex>=1400)return 0;
 Texture *x=cache+count_tex++;
 *x=(Texture){addr,hash,tw,th,b,mode,0,tint};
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
   if(sky||(cloud&&cloud!=CLOUD_HAZE)){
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
 glGenTextures(1,&x->name);glBindTexture(GL_TEXTURE_2D,x->name);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,t->ms&2?GL_CLAMP_TO_EDGE:GL_REPEAT);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,t->mt&2?GL_CLAMP_TO_EDGE:GL_REPEAT);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,tw,th,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
 if(mip)mip_chain(pixels,tw,th);
 uploads++;
 return 1;
}
static void toggle(GLenum id,int b){if(b)glEnable(id);else glDisable(id);}
static void color(uint32_t rgba){
 glColor4f((rgba>>24)/255.f,(rgba>>16&255)/255.f,(rgba>>8&255)/255.f,(rgba&255)/255.f);
}
static void draw(int rect,int tile){
 int n=gfx.count;if(!n)return;gfx.count=0;
 int sky=!rect&&gfx.combine==0xfc627fff&&gfx.comb2==0x1ffcfc38;
 int target=!rect&&gfx.combine==0xfc627fff&&gfx.comb2==0x1ffcf238;
 int cloud=rect?CLOUD_NONE:cloud_mode();
 int beach=!rect&&gfx.tex&&gfx.combine==0xfc15fe04&&gfx.comb2==0x2ffd79fc&&gfx.beach;
 int dual=!rect&&gfx.tex&&gfx.combine==0xfc111404&&gfx.tiles[1].bpp;
 uint32_t water=gfx.image;
 int water_size=gfx.texsize;
 static float second[3072][2];
 if(beach||dual){
  Tile *q=gfx.tiles;
  for(int i=0;i<n;i++){
   second[i][0]=gfx.batch[i].st[0];second[i][1]=gfx.batch[i].st[1];
  }
  if(dual){
   tile=0;
   if(!gfx.block[1].image){gfx.tiles[1].width=q->width;gfx.tiles[1].height=q->height;}
  }
 }
 if(beach){gfx.image=gfx.beach;gfx.texsize=gfx.beachsize;tile=1;}
 if(!rect&&gfx.tex&&tile==0&&detail_map())tile=1;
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
 int prim=rect||gfx.combine==0xfc11fe23||gfx.comb2==0xfffffc38;
 toggle(GL_DEPTH_TEST,z);glDepthMask(z&&(gfx.mode&0x20)?GL_TRUE:GL_FALSE);
 toggle(GL_BLEND,blend);
 int decal=z&&((gfx.mode&0xc00)==0xc00);
 toggle(GL_POLYGON_OFFSET_FILL,decal);
 if(decal)glPolygonOffset(-1,-2);
 toggle(GL_CULL_FACE,!rect&&(gfx.geom&0x3000));
 if(!rect&&(gfx.geom&0x3000))glCullFace(gfx.geom&0x1000?GL_FRONT:GL_BACK);
 toggle(GL_TEXTURE_2D,tex);
 toggle(GL_ALPHA_TEST,tex&&!sky&&(blend||t->fmt==3||(gfx.mode&0x1000)));
 glAlphaFunc(GL_GREATER,blend?.015f:.43f);
 if(tex){
  float sx=(rect?1:gfx.sx)/(32*gfx.txw),sy=(rect?1:gfx.sy)/(32*gfx.txh);
  if(!rect){
   sx*=t->ss<=10?1.f/(1<<t->ss):(1<<(16-t->ss));
   sy*=t->ts<=10?1.f/(1<<t->ts):(1<<(16-t->ts));
  }
  // Radar quadrants use texels 0..34 of padded 64x64 IA8 tiles.
  // Map to texel centers so the repeat sampler never blends padding into seams.
  int radar=0;
  if(!rect&&!z&&n==6&&t->fmt==3&&t->bpp==8&&gfx.txw==64&&gfx.txh==64){
   for(int id=0x122;id<=0x125;id++){
    if((W(V_D_802B6E30+id*4)&0x7fffff)==(gfx.image&0x7fffff)){radar=1;break;}
   }
  }
  float s0=t->s/(4.f*gfx.txw),t0=t->t/(4.f*gfx.txh);
  if(radar){s0-=.5f/gfx.txw;t0-=.5f/gfx.txh;}
  for(int i=0;i<n;i++){
   Vertex *v=gfx.batch+i;
   v->st[0]=v->st[0]*sx-s0;
   v->st[1]=v->st[1]*sy-t0;
  }
  glEnableClientState(GL_TEXTURE_COORD_ARRAY);
  glTexCoordPointer(2,GL_FLOAT,sizeof(Vertex),gfx.batch->st);
  glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,sky?GL_DECAL:GL_MODULATE);
 }else glDisableClientState(GL_TEXTURE_COORD_ARRAY);
 if(target||(tex&&intensity_tint(t))){glDisableClientState(GL_COLOR_ARRAY);glColor4f(1,1,1,1);}
 else if(prim){
  glDisableClientState(GL_COLOR_ARRAY);color(gfx.prim);
 }else{
  glEnableClientState(GL_COLOR_ARRAY);
  glColorPointer(4,GL_UNSIGNED_BYTE,sizeof(Vertex),gfx.batch->color);
 }
 glVertexPointer(3,GL_FLOAT,sizeof(Vertex),gfx.batch->pos);
 if(cloud&&tex){
  // First draw shade S. Then mix toward white, black or the primitive
  // tint by I*A, with I from the texture and A from the original mesh.
  glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);
  glDrawArrays(GL_TRIANGLES,0,n);
  glEnable(GL_TEXTURE_2D);glEnable(GL_BLEND);
  if(cloud==CLOUD_HAZE){
   // S * ((I - S) * A + S). First multiply by S, then blend S*I.
   glDisable(GL_TEXTURE_2D);glBlendFunc(GL_ZERO,GL_SRC_COLOR);
   glDrawArrays(GL_TRIANGLES,0,n);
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
  glDrawArrays(GL_TRIANGLES,0,n);
  total_tri+=n/3*(cloud==CLOUD_HAZE?3:2);draw_count+=cloud==CLOUD_HAZE?3:2;
  return;
 }
 if(dual||beach){
  Tile *q=gfx.tiles+(dual?1:0);
  float sx=q->ss<=10?1.f/(1<<q->ss):(1<<(16-q->ss));
  float sy=q->ts<=10?1.f/(1<<q->ts):(1<<(16-q->ts));
  for(int i=0;i<n;i++){
   second[i][0]=(second[i][0]*sx/32-q->s*.25f)/fmaxf(1,q->width);
   second[i][1]=(second[i][1]*sy/32-q->t*.25f)/fmaxf(1,q->height);
  }
 }
 if(tex&&dual){
  glActiveTexture(GL_TEXTURE1);glClientActiveTexture(GL_TEXTURE1);
  glEnable(GL_TEXTURE_2D);bind_tile(1,0);
  glEnableClientState(GL_TEXTURE_COORD_ARRAY);
  glTexCoordPointer(2,GL_FLOAT,0,second);
  glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
 }
 // Rocket Belt's sea-level box uses the framebuffer for both blender
 // inputs (GFX_STATE_10000000). Preserve its depth, never its face colors.
 int depth_only=!rect&&gfx.mode==0x1d1903f0;
 if(depth_only)glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
 glDrawArrays(GL_TRIANGLES,0,n);
 if(depth_only)glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
 if(tex&&dual){
  glDisableClientState(GL_TEXTURE_COORD_ARRAY);glDisable(GL_TEXTURE_2D);
  glClientActiveTexture(GL_TEXTURE0);glActiveTexture(GL_TEXTURE0);
 }
 if(beach){
  gfx.image=water;gfx.texsize=water_size;
  // The second image sits at TMEM offset 0x100, but has a separate RAM pointer.
  int base=gfx.tiles[0].base;gfx.tiles[0].base=0;
  if(bind_tile(0,0)){
   glEnable(GL_BLEND);glDepthMask(GL_FALSE);
   glTexCoordPointer(2,GL_FLOAT,0,second);glDrawArrays(GL_TRIANGLES,0,n);
  }
  gfx.tiles[0].base=base;
 }
 total_tri+=n/3;draw_count++;
}
// Fast3D viewport scale and translation in quarter-pixel units.
enum { MAIN_SX=620, MAIN_SY=448, MAIN_TX=640, MAIN_TY=460 };
static float gyro_hud_shift(float center_y){
 // The sprite uses top-down 320x240 coordinates. The main camera's center
 // is row 115 there, with a half-height of 112. Map its anchor into the
 // expanded camera, keeping the sprite size and sampling grid unchanged.
 float row=240.f+(4.f*center_y-MAIN_TY)*240.f/MAIN_SY;
 return .5f*roundf(row)-center_y;
}
static void rectangle(uint32_t w,uint32_t v,uint32_t st,uint32_t delta,int fill){
 float l=(v>>12&4095)*.25f,t=(v&4095)*.25f,r=(w>>12&4095)*.25f,b=(w&4095)*.25f;
 if(gfx.cycle>=2){r+=1;b+=1;}
 if((gfx.fb&0x7fffff)==0x3da800){
  glDepthMask(GL_TRUE);glClear(GL_DEPTH_BUFFER_BIT);return;
 }
 if(!fill&&delta==0x00200020&&((v>>24)&7)==1)return;
 // Only the Gyrocopter's camera-relative sprite 8 (UVTX 317). Cannonball
 // shares the texture, and ordinary HUD elements use the full screen.
 if(!fill&&gfx.expanded_main&&gfx.prim==0xffff00ff&&H(V_D_80362698+14)==2&&
    (gfx.image&0x7fffff)==(W(V_D_802B6E30+0x13d*4)&0x7fffff)){
  float shift=gyro_hud_shift((t+b)*.5f);
  t+=shift;b+=shift;
 }
 // hudDrawAltimeter uses red font 1 at 1.5x through 50 m, then 1x.
 // Lift only the glyphs in its three columns. The small label needs an
 // odd number of 480i lines, so keep the half source pixel here.
 if(!fill&&gfx.prim==0xc80000ff&&gfx.combine==0xfc11fe23&&l>=244&&r<=271){
  float lift=(r-l==9&&b-t==14)?2.f:(r-l==6&&b-t==9)?1.5f:0.f;
  t-=lift;b-=lift;
 }
 uint32_t old=gfx.prim,cc=gfx.combine;
 if(fill){
  unsigned c=gfx.fill;
  gfx.prim=((c>>11&31)*255u/31<<24)|((c>>6&31)*255/31<<16)|((c>>1&31)*255/31<<8)|255;
  gfx.combine=0xfcffffff;
 }
 float x=(int16_t)(st>>16),y=(int16_t)st;
 float dx=(int16_t)(delta>>16)*(r-l)/(gfx.cycle==2?128.f:32.f),dy=(int16_t)delta*(b-t)/32.f;
 glViewport(0,0,640,480);
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glOrtho(0,320,240,0,-1,1);
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
 for(int j=0;j<6;j++){
  int right=j==1||j==2||j==4,bottom=j==2||j==4||j==5;
  gfx.batch[j]=(Vertex){{right?r:l,bottom?b:t,0},{x+(right?dx:0),y+(bottom?dy:0)},{255,255,255,255}};
 }
 gfx.count=6;draw(1,(v>>24)&7);
 glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
 glViewport(gfx.vp[0],gfx.vp[1],gfx.vp[2],gfx.vp[3]);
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
  if(x!=9&&x!=10&&x!=310&&x!=311)return 0;
  if(y!=17&&y!=18&&y!=232&&y!=233)return 0;
  mask|=1<<((x>160)+2*(y>120));
 }
 return mask==15;
}
static unsigned budget;
static void run_list(uint32_t at,int level){
 if(level>18)fault(at);
 for(;budget;at+=8){
  budget--;
  uint32_t w=W(at),v=W(at+4),op=w>>24;
  int arg=w>>16&255;
  if(op!=4&&op!=0xbf&&op!=6&&op!=0xb8&&gfx.count)draw(0,gfx.tile);
  switch(op){
  case 0x01:{
   float m[16];
   for(int k=0;k<16;k++)m[k]=(int16_t)H(v+2*k)+H(v+32+2*k)/65536.f;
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
    if(main_view||(sx>=638&&sy>=478)){gfx.vp[0]=gfx.vp[1]=0;gfx.vp[2]=640;gfx.vp[3]=480;}
    glViewport(gfx.vp[0],gfx.vp[1],gfx.vp[2],gfx.vp[3]);
   }
  }break;
  case 4:{
   int first=arg&15,number=(arg>>4)+1;
   if(first+number>16)fault(at);
   for(int j=0;j<number;j++,v+=16){
    Vertex *p=gfx.vertex+first+j;
    for(int k=0;k<3;k++)p->pos[k]=(int16_t)H(v+2*k);
    p->st[0]=(int16_t)H(v+8);p->st[1]=(int16_t)H(v+10);
    memcpy(p->color,PTR(v+12),4);
    if(gfx.geom&0x20000)p->color[0]=p->color[1]=p->color[2]=230;
   }
   gfx.skip=0;
   // Route the exact US border and HUD fade quads through the whole output.
   if(first==0&&number==4&&fade_quad()){
    draw(0,gfx.tile);
    const uint8_t *c=gfx.vertex->color;
    overlay(c[3]/255.f,c[0]/255.f);gfx.skip=2;
    glEnable(GL_SCISSOR_TEST);glViewport(gfx.vp[0],gfx.vp[1],gfx.vp[2],gfx.vp[3]);
    if(c[3]==255||!c[3])printf("Full fade %d shade %d alpha %d\n",frame,c[0],c[3]);
   }
   break;}
  case 6:run_list(v,level+1);if(arg)return;break;
  case 0xb6:gfx.geom&=~v;break;
  case 0xb7:gfx.geom|=v;break;
  case 0xb8:return;
  case 0xb9:if((w&65535)==0x31d)gfx.mode=v;break;
  case 0xba:if((w&65535)==0x1402)gfx.cycle=v>>20&3;break;
  case 0xbb:gfx.tex=w&1;gfx.tile=w>>8&7;gfx.sx=(v>>16)/65535.f;gfx.sy=(v&65535)/65535.f;break;
  case 0xbd:glMatrixMode(GL_MODELVIEW);if(gfx.sp){glPopMatrix();gfx.sp--;}break;
  case 0xbf:
   if(gfx.skip){gfx.skip--;break;}
   if(gfx.count>=3072)draw(0,gfx.tile);
   for(int k=16;k>=0;k-=8){int i=(v>>k&255)/10;if(i>=16)fault(at);gfx.batch[gfx.count++]=gfx.vertex[i];}
   break;
  case 0xe4:rectangle(w,v,W(at+12),W(at+20),0);at+=16;break;
  case 0xed:{
   int x=(w>>12&4095)/2,y=(w&4095)/2,r=(v>>12&4095)/2,b=(v&4095)/2;
   if(x==20&&y==16&&r==620&&b==444)glScissor(0,0,640,480);
   else if(r>x&&b>y)glScissor(x,480-b,r-x,b-y);
   break;}
  case 0xf2:{
   Tile *t=gfx.tiles+(v>>24&7);
   t->s=(w>>12)&4095;t->t=w&4095;
   t->width=(((v>>12)-t->s)&4095)/4+1;t->height=((v-t->t)&4095)/4+1;
   break;}
  case 0xf3:{
   gfx.dxt=v&4095;gfx.texsize=((v>>12&4095)+1)*gfx.texsize/8;
   int offset=gfx.tiles[v>>24&7].base;
   if(offset==0||offset==256){
    int i=offset/256;gfx.block[i].image=gfx.image;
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
  case 0:case 0xbc:case 0xb4:case 0xe6:case 0xe7:case 0xe8:case 0xe9:
  case 0xf8:case 0xf9:case 0xfe:break;
  default:if(missed_ops++<10)printf("Unhandled %08x %08x\n",w,v);
  }
 }
 fault(at);
}
static void overlay(float opacity,float shade){
 if(opacity<=0)return;
 float v[]={-1,-1,1,-1,1,1,-1,1};
 glViewport(0,0,640,480);glDisable(GL_SCISSOR_TEST);
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
 glDisable(GL_CULL_FACE);glDisable(GL_TEXTURE_2D);glDisable(GL_ALPHA_TEST);glDisable(GL_DEPTH_TEST);
 glDisable(GL_POLYGON_OFFSET_FILL);
 glDisableClientState(GL_COLOR_ARRAY);glDisableClientState(GL_TEXTURE_COORD_ARRAY);
 glEnable(GL_BLEND);glColor4f(shade,shade,shade,opacity);
 glVertexPointer(2,GL_FLOAT,0,v);glDrawArrays(GL_TRIANGLE_FAN,0,4);
 glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
}
// The retail snow callback writes a list of pixels directly to the previous framebuffer.
// Submit the same list in 480i without stalling the driver for a full GPU readback.
static void draw_snow(void){
 uint32_t snow=W(0x80373ef0u);
 if(!snow||W(snow)!=snow)return;
 uint32_t pos=snow+0x28a4,end=W(snow+0x3528);
 if(end<=pos||end-pos>3200)return;
 static float points[800*2];
 int n=0;
 for(;pos<end;pos+=4){
  unsigned k=W(pos);if(k>=320*240)continue;
  points[n++]=(k%320+.5f)/160-1;points[n++]=1-(k/320+.5f)/120;
 }
 glViewport(0,0,640,480);
 glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();
 glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
 glDisable(GL_TEXTURE_2D);glDisable(GL_ALPHA_TEST);glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);
 glDisableClientState(GL_TEXTURE_COORD_ARRAY);glDisableClientState(GL_COLOR_ARRAY);
 glVertexPointer(2,GL_FLOAT,0,points);glColor4f(1,1,1,1);glPointSize(2);glDrawArrays(GL_POINTS,0,n/2);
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
 return 1;
}
static int scene_opacity(uint32_t dl,unsigned count){
 if(scene_state!=last){scene_state=last;scene_list=0;fade_steps=0;}
 if(last!=2&&last!=5&&last!=6&&last!=13)return -1;
 if(count>=160){scene_list=dl;fade_steps=0;return -1;}
 if(!scene_list)return -1;
 if(fade_steps&&(count==20||count==12)){fade_steps++;return 255;}
 if(count!=25||W(dl+17*8)!=0x04300040||W(dl+18*8)!=0xbf000000){
  scene_list=0;fade_steps=0;return -1;
 }
 uint32_t v=W(dl+17*8+4);
 if(B(v+12)||B(v+13)||B(v+14))return -1;
 if(!fade_steps&&!hold_picture(last))return -1;
 fade_steps++;
 return B(v+15);
}
static void draw_picture(uint32_t dl,int fade,int retain){
 draw_count=total_tri=uploads=0;
 memset(&gfx,0,sizeof gfx);gfx.prim=0xffffffff;gfx.vp[2]=640;gfx.vp[3]=480;
 glViewport(0,0,640,480);
 glDisable(GL_SCISSOR_TEST);glDepthMask(GL_TRUE);
 glClearColor(0,0,0,1);glClear((retain?0:GL_COLOR_BUFFER_BIT)|GL_DEPTH_BUFFER_BIT);
 if(fade==255)return;
 glEnable(GL_SCISSOR_TEST);glScissor(0,0,640,480);
 glDepthFunc(GL_LEQUAL);glShadeModel(GL_SMOOTH);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
 glEnableClientState(GL_VERTEX_ARRAY);
 budget=100000;
 if(fade>=0){
  // No guest code runs here. Restore both scratch buffers before returning.
  uint8_t *scratch=PTR(V_gGeomVertexData);
  memcpy(live_scene,scratch,SCENE_BYTES);
  memcpy(scratch,held_scene,SCENE_BYTES);
  run_list(scene_list,0);draw(0,gfx.tile);
  memcpy(scratch,live_scene,SCENE_BYTES);
 }else {run_list(dl,0);draw(0,gfx.tile);}
 glMatrixMode(GL_MODELVIEW);
 while(gfx.sp>0){glPopMatrix();gfx.sp--;}
 if(fade>=0)overlay(fade/255.f,0);
}
enum { FLIGHT_FADE_STEPS=15 };
static void darken_departure(int step){
 float t=step/(float)FLIGHT_FADE_STEPS;
 draw_picture(scene_list,(int)(255*t*t*(3-2*t)+.5f),0);
}
static void render_frame(uint32_t dl){
 static int state=-1,keep=-1;
 unsigned count=W(V_gGfxElementCount);
 int fade=scene_opacity(dl,count);
 int album=W(V_gGfxFrameTimeFixed)==0x3727c5ac;
 // Full flight scenes and their fades own all pixels, including both
 // setup clears. Keep the previous buffer only for incremental screens.
 int want=album||(last!=2&&last!=4&&last!=5&&last!=6&&last!=13);
 if(keep!=want){pnd_gl_preserve(want);keep=want;}
 if(state!=last||count_tex>1100){tex_reset();state=last;}
 draw_picture(dl,fade,fade<0&&want&&(count<160||album));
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
 if(frame%180==0&&(frame||uploads))printf("Draw %d groups %d tris %d textures %d new %d mips %d gl=%04x\n",frame,draw_count,total_tri,count_tex,uploads,world_mips,glGetError());
}
