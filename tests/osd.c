// Isolated evdev fixture. Never opens a real keyboard or controller.
#define _GNU_SOURCE
#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <assert.h>
uint8_t ram[1<<23];
_Noreturn void fault(uint32_t x){abort();}
static int buttons,stick_x,stick_y,marker,held,axes[ABS_MAX+1],polls;
static double now(void){return 0;} // no detection scan
static int mock_open(const char *name,int flags){
 assert(!strcmp(name,"/tmp/OSD_VISIBLE"));
 int f[2];assert(!pipe(f));
 if(marker>=0){char c='0'+marker;assert(write(f[1],&c,1)==1);}
 close(f[1]);return f[0];
}
static int mock_ioctl(int fd,unsigned long request,void *buf){
 polls++;
 if(_IOC_NR(request)==_IOC_NR(EVIOCGKEY(1))){
  if(held)((unsigned char*)buf)[BTN_SOUTH/8]|=1<<(BTN_SOUTH%8);
  return 0;
 }
 int axis=_IOC_NR(request)-_IOC_NR(EVIOCGABS(0));
 assert(axis>=0&&axis<=ABS_MAX);
 ((struct input_absinfo *)buf)->value=axes[axis];
 return 0;
}
#define open mock_open
#define ioctl mock_ioctl
#include "input.h"
#undef open
#undef ioctl
static void event(int fd,int code,int down){
 struct input_event ev={.type=EV_KEY,.code=code,.value=down};
 assert(write(fd,&ev,sizeof ev)==sizeof ev);
}
static void neutral(void){
 input_frame();
 assert(!buttons&&!stick_x&&!stick_y&&look_x==0&&look_y==0);
}
int main(void){
 int f[2],k[2];assert(!pipe2(f,O_NONBLOCK));assert(!pipe2(k,O_NONBLOCK));
 Pad *p=pads;p->handle=f[0]+1;p->gamepad=1;pads[1].handle=k[0]+1;
 for(int i=0;i<4;i++){p->lo[i]=-100;p->hi[i]=100;}
 p->has_hat[0]=p->has_hat[1]=1;
 held=1;axes[ABS_X]=90;axes[ABS_RY]=-80;axes[ABS_HAT0Y]=-1;
 event(k[1],KEY_ENTER,1);input_frame();
 assert((buttons&0x9000)==0x9000&&stick_x>0&&stick_y>0&&look_y<0);
 marker=1;polls=0;neutral();
 event(k[1],KEY_Z,1);event(k[1],KEY_Z,0);
 event(f[1],BTN_EAST,1);event(f[1],BTN_EAST,0);
 marker=-1;neutral();assert(!polls); // partially rewritten visibility file
 marker=0;neutral();neutral();assert(pad_focus==PAD_RELEASE);
 held=0;neutral();axes[ABS_HAT0Y]=0;neutral();axes[ABS_X]=0;neutral();
 assert(pad_focus==PAD_RELEASE);
 axes[ABS_RY]=0;neutral();assert(pad_focus==PAD_LIVE);
 event(k[1],KEY_Z,1);event(k[1],KEY_Z,0);input_frame();assert(buttons==0x8000);
 neutral();held=1;input_frame();assert(buttons==0x8000);
 puts("OSD capture, queued taps, button, hat, sticks and release passed");
 return 0;
}
