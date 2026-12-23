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
 return count_tex||glGetError()?6:0;
}
