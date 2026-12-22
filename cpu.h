#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "local/names.h"
#include "local/procs.h"
typedef union { uint32_t u[32]; int32_t i[32]; float s[32]; double d[16]; } FPU;
extern FPU fp;
extern uint32_t r[32],lo,hi,fmode,fcc;
extern uint8_t ram[1<<23],rom[1<<23];
extern uint32_t history[64],cursor;
#define TRACE(a) uint32_t cond __attribute__((unused)),jmp __attribute__((unused)); history[cursor++&63]=(a)
_Noreturn void fault(uint32_t);
void bridge(uint32_t);
void indirect(uint32_t);
#define PTR(a) (ram+((a)&0x7fffff))
static inline uint8_t B(uint32_t a){return *PTR(a);}
static inline uint16_t H(uint32_t a){uint16_t x;memcpy(&x,PTR(a&0x7ffffe),2);return __builtin_bswap16(x);}
static inline uint32_t W(uint32_t a){uint32_t x;memcpy(&x,PTR(a&0x7ffffc),4);return __builtin_bswap32(x);}
static inline void SB(uint32_t a,uint8_t x){if((a&0x7ffffc)==0x318)fault(x);*PTR(a)=x;}
static inline void SH(uint32_t a,uint16_t x){if(((a&0x7ffffc)==0x318))fault(x);x=__builtin_bswap16(x);memcpy(PTR(a&0x7ffffe),&x,2);}
static inline void SW(uint32_t a,uint32_t x){if((a&0x7ffffc)==0x318&&x!=0x400000)fault(x);x=__builtin_bswap32(x);memcpy(PTR(a&0x7ffffc),&x,4);}
static inline uint32_t lwl(uint32_t a,uint32_t v){int n=8*(a&3);return (W(a)<<n)|(v&~(~0u<<n));}
static inline uint32_t lwr(uint32_t a,uint32_t v){int n=8*(3-(a&3));return (W(a)>>n)|(v&~(~0u>>n));}
static inline void swl(uint32_t a,uint32_t v){int n=8*(a&3);SW(a,(v>>n)|(W(a)&~(~0u>>n)));}
static inline void swr(uint32_t a,uint32_t v){int n=8*(3-(a&3));SW(a,(v<<n)|(W(a)&~(~0u<<n)));}
static inline void mul32(uint32_t x,uint32_t y,int sign){
 uint64_t a=sign?(uint64_t)((int64_t)(int32_t)x*(int32_t)y):(uint64_t)x*y;hi=a>>32;lo=a;
}
static inline void div32(uint32_t x,uint32_t y,int sign){
 if(!y){hi=x;lo=~0u;}
 else if(sign){lo=(int64_t)(int32_t)x/(int32_t)y;hi=(int64_t)(int32_t)x%(int32_t)y;}
 else{hi=x%y;lo=x/y;}
}
static inline int32_t toint(double x){return x>=-2147483648.&&x<2147483648.?(int32_t)x:INT32_MIN;}
