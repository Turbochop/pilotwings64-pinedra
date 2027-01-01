
#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
FPU fp;
uint32_t r[32],lo,hi,fmode,fcc,history[64],cursor;
uint8_t ram[1<<23],rom[1<<23];
_Noreturn void fault(uint32_t x){exit(42);}
// Keep the translated countdown and ascent; no image, object or sound updates.
void pw_8021711c(void){}
void pw_80334ccc(void){}
void pw_80335700(void){}
void pw_80335130(void){}
#include "shuttle_step.inc"
static float val(uint32_t addr){uint32_t i=W(addr);float z;memcpy(&z,&i,4);return z;}
int main(){
 int rate[]={10,15,20,24,25,30,60};
 puts("hz,ticks,countdown_s,scale,ramp_down_s,ascent_s,cleanup_ticks");
 for(int i=0;i<7;i++){
  int n=0,fall=0,climb=0,cleanup=0;
  memset(ram,0,sizeof ram);r[29]=0x807fff00;
  float dt=1.f/rate[i];uint32_t word;memcpy(&word,&dt,4);
  SW(V_D_8034F854,word);SW(V_sShuttleState,1);
  while(W(V_sShuttleState)==1&&n<800){pw_803358d4();n++;}
  float mx=val(V_D_803504A0);
  while(W(V_sShuttleState)==2&&climb<2000){
    if(val(V_D_803504A0)<0)return 3;
    if(val(V_D_803504A0)>0)fall++;
    pw_803358d4();climb++;
  }
  while(W(V_sShuttleState)==3&&cleanup<100){pw_803358d4();cleanup++;}
  if(W(V_sShuttleState)!=4 || fabsf(mx-100.0f*n*dt)>0.01f || val(V_D_803504A0)!=0.f || !climb)return 2;
  if(abs(fall-n)>1)return 4;
  printf("%d,%d,%.7f,%.4f,%.7f,%.7f,%d\n",rate[i],n,n*(double)dt,mx,fall*(double)dt,climb*(double)dt,cleanup);
 }
}
