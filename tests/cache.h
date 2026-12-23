/* A repeated S axis must keep its period through the padded upload.
   Read back level zero to catch interpolation, lost alpha and row errors. */
static int check_edge_padding(void){
 memset(&gfx,0,sizeof gfx);
 gfx.image=4096;gfx.dxt=1;
 Tile *q=gfx.tiles;
 *q=(Tile){.width=4,.height=3,.bpp=32,.stride=4,.mt=2,.t=4};
 for(int i=0;i<48;i++)SB(4096+i,5*i);
 for(int mirror=0;mirror<2;mirror++){
  q->ms=mirror;
  int w=4<<mirror;
  if(!bind_tile(0,1)||gfx.txw!=w||gfx.txh!=3||gfx.upload_h!=4)return 10;
  GLint width,height,s,t;
  glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);
  glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);
  glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,&s);
  glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,&t);
  if(width!=w||height!=4||s!=GL_REPEAT||t!=GL_CLAMP_TO_EDGE)return 11;
  uint8_t out[8*4*4];
  glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,out);
  for(int y=0;y<4;y++)for(int x=0;x<w;x++){
   int src=(y<3?y:2)*4+(x<4?x:7-x);
   if(memcmp(out+4*(y*w+x),PTR(4096+4*src),4))return 12;
  }
  gfx.upload_h=0;
  if(!bind_tile(0,1)||gfx.upload_h!=4||padded_tiles!=mirror+1)return 13;
  float uv[][2]={{32,80}};
  map_second(q,uv,1);
  if(uv[0][0]!=.25f||uv[0][1]!=.375f)return 14;
 }
 q->mt=0;
 if(!bind_tile(0,1)||gfx.upload_h!=3)return 15;
 q->mt=2;q->ms=2;
 if(!bind_tile(0,1)||gfx.upload_h!=3)return 16;
 q->ms=0;q->width=3;
 if(!bind_tile(0,1)||gfx.upload_h!=3||padded_tiles!=2)return 17;
 tex_reset();
 return glGetError()?18:0;
}
/* Run with an active compatibility GL context and an empty scratch guest. */
static int check_texture_reuse(void){
 memset(&gfx,0,sizeof gfx);
 gfx.image=4096;gfx.dxt=1;
 gfx.tiles[0]=(Tile){.width=16,.height=16,.bpp=16,.stride=16};
 if(!bind_tile(0,0)||count_tex!=1)return 1;
 if(!bind_tile(0,0)||count_tex!=1)return 2;
 /* Word 5 falls between the 0 and 84 byte probes in the old key. */
 SH(4096+20,0xf801);
 if(!bind_tile(0,0)||count_tex!=2)return 3;
 gfx.tiles[0].stride=17;
 if(!bind_tile(0,0)||count_tex!=3)return 4;
 gfx.tiles[0].stride=16;SH(4096+20,0);
 if(!bind_tile(0,0)||count_tex!=3)return 5;
 tex_reset();
 return count_tex||glGetError()?6:check_edge_padding();
}
