// Build the Control page from the player's verified data pack when the
// event changes. Only custom controller art, routes and coordinates ship.
static uint8_t ear_atlas[128*128*4];

static unsigned page16(const uint8_t *p){return p[0]*256+p[1];}
static unsigned page32(const uint8_t *p){return page16(p)*65536u+page16(p+2);}

// MIO0 streams in UVBT/COMM chunks. Bound the command, copy and literal
// streams separately, including overlapping copies in the output.
static int page_unpack(unsigned offset,unsigned size,uint8_t *dst,unsigned capacity){
 if(offset>sizeof rom||size>sizeof rom-offset||size<16)return 0;
 const uint8_t *src=rom+offset;
 unsigned n=page32(src+4),pairs=page32(src+8),lit=page32(src+12);
 if(memcmp(src,"MIO0",4)||!n||n>capacity||pairs<16||lit<pairs||lit>size)return 0;
 const unsigned bits_end=pairs,pairs_end=lit;
 for(unsigned j=0,i=0;i<n;j++){
  if(16+j/8>=bits_end)return 0;
  if(src[16+j/8]&(128>>(j%8))){
   if(lit>=size)return 0;
   dst[i++]=src[lit++];
  }else{
   if(pairs+2>pairs_end)return 0;
   unsigned cmd=page16(src+pairs),dist=1+(cmd&4095),len=3+(cmd>>12);
   if(dist>i||len>n-i)return 0;
   pairs+=2;
   while(len--){dst[i]=dst[i-dist];i++;}
  }
 }
 return n;
}

static void panel_blend(uint8_t *dst,const uint8_t *src){
 unsigned a=src[3];
 for(int c=0;c<3;c++)dst[c]=(src[c]*a+dst[c]*(255-a)+127)/255;
 dst[3]=255;
}

static void page_label_pixel(uint32_t *pixels,int x,int y,unsigned v,unsigned a){
 uint8_t src[4]={v,v,v,a};
 for(int j=0;j<2;j++)for(int k=0;k<2;k++)
  panel_blend((uint8_t*)(pixels+(2*y+j)*1024+2*x+k),src);
}

static int page_caption(uint32_t *pixels,unsigned id,unsigned x,unsigned y){
 // IA8 captions on consecutive UVBTs, with an eight-byte aligned stride.
 static const unsigned start[]={
  0x4b0e8c,0x4b13b0,0x4b1464,0x4b16a8,0x4b1a0c,0x4b1e90,0x4b22ec,0x4b2518,
  0x4b2724,0x4b2968,0x4b2c8c,0x4b2d88,0x4b34cc,0x4b38d8,0x4b3b0c,0x4b3d80,
  0x4b3f94,0x4b4210,0x4b42ac,0x4b4328,0x4b43a4,0x4b4868,0x4b4d74,0x4b51e8,
  0x4b550c,0x4b57b0
 };
 if(id<77||id>101||x>=320||y>=240)return 0;
 unsigned off=start[id-77];
 uint8_t tex[6144];
 int n=page_unpack(off,start[id-76]-off-52,tex,sizeof tex);
 if(n<14||page16(tex)!=3||page16(tex+2)!=8)return 0;
 unsigned w=page16(tex+4),pitch=page16(tex+6),h=page16(tex+8);
 if(w>pitch||pitch%8||pitch*h>(unsigned)n-14||w+x>320||h+y>240)return 0;
 for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++){
  unsigned v=tex[14+j*pitch+(i^((j&1)*4))];
  page_label_pixel(pixels,x+i,y+j,(v>>4)*17,(v&15)*17);
 }
 return 1;
}

enum { BG_W=320,BG_H=239,BG_N=BG_W*BG_H };
typedef struct {
 uint8_t tex[BG_N*2+16],blue[65536],mask[BG_N];
 uint16_t src[BG_N];
 uint32_t rgba[BG_N];
} PageScratch;
static unsigned expand5(unsigned v){v&=31;return v*8+v/4;}
static int page_background(PageScratch *p){
 // Restore only the lettering and controller cutouts. Leave the rest of
 // the 320x239 field in place. No repeating strips or captured pixels.
 if(page_unpack(0x47fbec,76008,p->tex,sizeof p->tex)!=sizeof p->tex)return 0;
 for(int i=0;i<BG_N;i++){
  int x=i%320,y=i/320;
  unsigned v=p->src[i]=page16(p->tex+14+2*(i^((y&1)*2)));
  p->rgba[i]=expand5(v>>11)|(expand5(v>>6)<<8)|(expand5(v>>1)<<16)|0xff000000u;
  if(y<=17||y>181||x<24||x>290)p->blue[v]=1;
 }
 for(int y=18;y<182;y++)for(int x=25;x<290;x++){
  int i=y*320+x;
  if(!p->blue[p->src[i]]||(x>=94&&x<=217&&y>=62&&y<179&&expand5(p->src[i]>>1)<40))
   for(int d=-2;d<=2;d++)memset(p->mask+i+320*d-2,1,5);
 }
 for(int y=62;y<179;y++){
  int a=y*320+95,b=y*320+217;
  while(a<b&&!p->mask[a])a++;
  while(b>a&&!p->mask[b])b--;
  if(b-a>7)memset(p->mask+a,1,b-a+1);
 }
 for(unsigned k=0;k<sizeof bg_tiles/sizeof *bg_tiles;k++){
  unsigned dst=bg_tiles[k][0],src=bg_tiles[k][1];
  for(int y=0;y<8;y++)for(int x=0;x<8;x++){
   unsigned i=y*320+x;
   if(p->mask[dst+i])p->rgba[dst+i]=p->rgba[src+i];
  }
 }
 return 1;
}

static int compose_page(uint32_t *pixels,int vehicle){
 if((unsigned)vehicle>=7)return 0;
 PageScratch *p=calloc(1,sizeof *p);
 if(!p)return 0;
 if(!page_background(p)){free(p);return 0;}
 for(int y=0;y<480;y++)for(int x=0;x<640;x++)
  pixels[y*1024+x]=p->rgba[(y>=478?238:y/2)*320+x/2];
 // Fill the transparent part of each ear patch from the same background.
 for(int s=0;s<4;s++)for(int y=0;y<64;y++)for(int x=0;x<64;x++){
  unsigned offset=4*((y+(s/2)*64)*128+x+(s%2)*64);
  memcpy(ear_atlas+offset,pixels+(y+44)*1024+324+x,4);
  panel_blend(ear_atlas+offset,ear_rgba+offset);
 }
 static const int source[][4]={{0},{29,44,89,18},{122,20,100,19},{205,42,82,31}};
 for(unsigned i=0;i<sizeof captions/sizeof *captions;i++){
  const unsigned *c=captions[i];
  if(c[0]!=(unsigned)vehicle)continue;
  if(c[1]>3){
   if(!page_caption(pixels,c[1],c[2],c[3])){free(p);return 0;}
  }else{
   // Three captions were baked into the original blue field.
   const int *r=source[c[1]];
   for(int y=0;y<r[3];y++)for(int x=0;x<r[2];x++){
    unsigned v=p->src[(r[1]+y)*320+r[0]+x];
    if(p->blue[v])continue;
    float alpha=(expand5(v>>11)-.48f*expand5(v>>1)+33.f)*(255.f/165.f);
    page_label_pixel(pixels,c[2]+x,c[3]+y,255,(unsigned)(fmaxf(0,fminf(255,alpha))+.5f));
   }
  }
 }
 free(p);
 for(unsigned i=panel_first[vehicle];i<panel_first[vehicle+1];i++){
  const unsigned *run=panel_runs[i];
  for(unsigned j=0;j<run[1];j++){
   unsigned at=run[0]+j;
   panel_blend((uint8_t*)(pixels+(at/640)*1024+at%640),panel_rgba+run[2]+4*j);
  }
 }
 for(int y=0;y<480;y++)pixels[y*1024+640]=pixels[y*1024+639];
 memcpy(pixels+480*1024,pixels+479*1024,4*1024);
 return 1;
}
