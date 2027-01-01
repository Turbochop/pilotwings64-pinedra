// Exercise Fast3D vertex reuse without a GPU or game assets.
#include <stdio.h>
#include <stdlib.h>
#include "geometry.h"

uint8_t ram[1<<23];
_Noreturn void fault(uint32_t at){
 fprintf(stderr,"Unexpected vertex index at %08x\n",at);
 exit(2);
}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"Failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static GeometryBatch batch;
static Vertex window[VERTEX_SLOTS],packed[MAX_ELEMENTS],reference[MAX_ELEMENTS];
static uint32_t state=3;
static uint32_t next_value(void){
 state=state*1664525+1013904223;
 return state;
}

static void check_block(uint32_t v,int n){
 Vertex decoded[VERTEX_SLOTS],expect[VERTEX_SLOTS];
 for(int j=0;j<n;j++)unpack_vertex_scalar(expect+j,v+16*j);
 load_vertices(decoded,v,n);
 CHECK(!memcmp(decoded,expect,n*sizeof(Vertex)));
 // Simulate lighting and UV work on the returned copy.
 memset(decoded,0xa5,sizeof decoded);
 load_vertices(decoded,v,n);
 CHECK(!memcmp(decoded,expect,n*sizeof(Vertex)));
}
static void check_draw(int count){
 CHECK(batch.used<=count);
 for(int i=0;i<count;i++){
  int k=batch.elements[i];
  CHECK(k<batch.used);
  CHECK(!memcmp(packed+k,reference+i,sizeof(Vertex)));
  if(batch.used==count)CHECK(k==i);
 }
 // Mapping and tint happen in place at draw time.
 memset(packed,0xa5,batch.used*sizeof(Vertex));
 start_batch(&batch);
}
int main(void){
 for(unsigned j=0;j<sizeof ram;j++)ram[j]=next_value()>>24;
 const uint32_t base=0x80208000;
 for(unsigned n=1;n<=VERTEX_SLOTS;n++){
  check_block(base,n);
  for(unsigned j=0;j<n*16;j++){
   SB(base+j,B(base+j)^1);
   check_block(base&0x7fffff,n);
  }
  check_block(base+1,n);
  check_block(0x807ffff6,n);
  check_block(0x807fffff,n);
 }
 start_batch(&batch);
 load_vertices(window,base,16);
 emit_triangle(&batch,packed,window,0,0x000a14,0);
 emit_triangle(&batch,packed,window,3,0x00141e,0);
 CHECK(batch.used==4);
 // A partial reload replaces one corner, leaving the first triangle intact.
 invalidate_slots(&batch,2,1);
 load_vertices(window+2,base+256,1);
 emit_triangle(&batch,packed,window,6,0x00141e,0);
 CHECK(batch.used==5&&batch.elements[2]!=batch.elements[7]);
 CHECK(batch.elements[0]==batch.elements[6]&&batch.elements[5]==batch.elements[8]);
 start_batch(&batch);
 for(int run=0;run<128;run++){
  for(int i=0;i<MAX_ELEMENTS;i+=3){
   if(run==0||(next_value()>>30)==0){
    int first=run?next_value()%16:0;
    int n=run?1+next_value()%(16-first):16;
    uint32_t v=base+16*(next_value()%1024);
    invalidate_slots(&batch,first,n);
    load_vertices(window+first,v,n);
   }
   uint32_t tri=0;
   for(int j=0;j<3;j++){
    int k=run?(int)(next_value()>>28):j;
    reference[i+j]=window[k];
    tri=tri*256+k*10;
   }
   emit_triangle(&batch,packed,window,i,tri,0);
  }
  if(!run)CHECK(batch.used==MAX_ELEMENTS);
  check_draw(MAX_ELEMENTS);
 }
 puts("PASS geometry cache and indexed batches");
 return 0;
}
