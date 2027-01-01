#pragma once
#include "unpack.h"

// Fast3D uses a 16-slot vertex window. Commands may reload just part of it.
// Keep raw data as well as decoded vertices: a RAM address can be reused by
// moving objects, the next map or a restored scene during a fade.
enum { VERTEX_SLOTS=16, MAX_ELEMENTS=3072, GEOMETRY_CACHE_SIZE=512 };
typedef struct {
 uint32_t address;
 unsigned count;
 uint8_t bytes[16*VERTEX_SLOTS];
 Vertex decoded[VERTEX_SLOTS];
} GeometryBlock;
static GeometryBlock geometry_cache[GEOMETRY_CACHE_SIZE];

// Cache before lighting and tile mapping. Neither depends on the original
// slot number, but both depend on render state which can change every draw.
static inline void load_vertices(Vertex *dst,uint32_t v,unsigned n){
 uint32_t addr=v&0x7fffff;
 if((addr&1)||addr>sizeof ram-16*n){
  for(unsigned j=0;j<n;j++)unpack_vertex(dst+j,v+16*j);
  return;
 }
 unsigned index=((addr>>4)^(addr>>13))&(GEOMETRY_CACHE_SIZE-1);
 GeometryBlock *b=geometry_cache+index;
 if(b->address==addr&&b->count==n&&!memcmp(b->bytes,PTR(addr),16*n)){
  memcpy(dst,b->decoded,n*sizeof *dst);
  return;
 }
 b->address=addr;b->count=n;
 memcpy(b->bytes,PTR(addr),16*n);
 for(unsigned j=0;j<n;j++)unpack_vertex(dst+j,v+16*j);
 memcpy(b->decoded,dst,n*sizeof *dst);
}

// Map a live RSP slot to its first occurrence in this draw. Zero means that
// it hasn't been used since the last reload or batch boundary.
typedef struct {
 uint16_t slot[VERTEX_SLOTS],elements[MAX_ELEMENTS];
 int used;
} GeometryBatch;
static inline void start_batch(GeometryBatch *b){
 memset(b->slot,0,sizeof b->slot);
 b->used=0;
}
static inline void invalidate_slots(GeometryBatch *b,int first,int n){
 memset(b->slot+first,0,n*sizeof b->slot[0]);
}
static inline void emit_triangle(GeometryBatch *b,Vertex *dst,const Vertex *src,int offset,uint32_t v,uint32_t at){
 for(int k=16;k>=0;k-=8){
  unsigned i=((v>>k)&255)/10;
  if(i>=VERTEX_SLOTS)fault(at);
  unsigned slot=b->slot[i];
  if(!slot){
   dst[b->used]=src[i];
   b->slot[i]=slot=++b->used;
  }
  b->elements[offset++]=slot-1;
 }
}
