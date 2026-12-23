enum {K_LEFT=1,K_RIGHT=2,K_UP=4,K_DOWN=8,K_A=16,K_B=32,K_START=64,K_VIEW=128,K_SELECT=256,
      K_OUT=512,K_IN=1024,K_PAN=2048,K_TURNL=4096,K_TURNR=8192,K_TILTU=16384,K_TILTD=32768,K_FREEZE=65536,K_ACTION=131072,K_AUTO=262144};
typedef struct {int held,pressed;float x,y,look_x,look_y;} Input;
#include <sys/ioctl.h>
#include <sys/stat.h>
static volatile sig_atomic_t stop,command;
static void request(int sig){
    if(sig==SIGUSR1 || sig==SIGUSR2)command=sig;
    else stop=1;
}
typedef struct {
    int handle,keys,pro2,gamepad,has_hat[2],hat[2],lo[4],hi[4];
    float stick[2],raw_axis[2];
#ifdef PW64_GUEST_CONTROLLER
    float diagonal;
#endif
} Pad;
static Pad pads[24];
static float stick_axis(Pad *p,int a,int v){
    int width=p->hi[a]-p->lo[a];
    if(width<=0)return 0;
    float x=2.f*(v-p->lo[a])/width-1;
    p->raw_axis[a]=x;
    return copysignf(clamp((fabsf(x)-.15f)/.85f,0,1),x);
}
static int haskey(const unsigned char *keys,int n){return (keys[n/8]>>(n%8))&1;}
// Opening some non-controller evdev nodes blocks for several milliseconds.
// Cache only successful negative classifications. Replacement nodes receive
// a new inode. A transient open or ioctl failure is retried next scan.
typedef struct {dev_t dev;ino_t ino;dev_t rdev;} IgnoredInput;
static IgnoredInput ignored[24];
static int same_node(IgnoredInput old,const struct stat *s){
    return old.ino && old.ino==s->st_ino && old.dev==s->st_dev && old.rdev==s->st_rdev;
}
static float scan_ms;
static void detect(void){
    for(int i=0;i<24;i++){
        Pad *p=pads+i;
        if(p->handle)continue;
        char path[64];snprintf(path,sizeof path,"/dev/input/event%d",i);
        if(ignored[i].ino){
            struct stat s;
            if(!stat(path,&s) && same_node(ignored[i],&s))continue;
            ignored[i]=(IgnoredInput){0};
        }
        int fd=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC);
        if(fd<0)continue;
        unsigned char keys[(KEY_MAX+8)/8]={0};
        if(ioctl(fd,EVIOCGBIT(EV_KEY,sizeof keys),keys)<0){close(fd);continue;}
        int gamepad=haskey(keys,BTN_SOUTH) || haskey(keys,BTN_START);
        if(!gamepad && !(haskey(keys,KEY_ENTER) && haskey(keys,KEY_UP))){
            struct stat s;
            if(!fstat(fd,&s))ignored[i]=(IgnoredInput){s.st_dev,s.st_ino,s.st_rdev};
            close(fd);continue;
        }
        p->handle=fd+1;
        if(!gamepad)continue;
        p->gamepad=1;
        struct input_id id={0};ioctl(fd,EVIOCGID,&id);
        p->pro2=(id.vendor==0x045e && id.product==0x02e0 && !haskey(keys,BTN_START));
        for(int j=0;j<2;j++){
            struct input_absinfo a;
            p->has_hat[j]=ioctl(fd,EVIOCGABS(ABS_HAT0X+j),&a)==0 && a.maximum>a.minimum;
            if(ioctl(fd,EVIOCGABS(j),&a)==0){
                p->lo[j]=a.minimum;p->hi[j]=a.maximum;
                p->stick[j]=stick_axis(p,j,a.value);
            }
        }
        for(int j=0;j<2;j++){
            struct input_absinfo a;
            if(ioctl(fd,EVIOCGABS(ABS_RX+j),&a)==0){p->lo[2+j]=a.minimum;p->hi[2+j]=a.maximum;}
        }
        printf("Input %s %04x:%04x %s\n",path,id.vendor,id.product,p->pro2?"Pro 2 N64 mapping":"standard");
    }
}
static int keycode(Pad *p,int code){
    if(p->pro2 && code>=304 && code<314){
        // 045e:02e0 Bluetooth HID, match the N64 mapping on this MiSTer.
        static const int map[]={K_B,K_A,K_PAN,K_VIEW,K_OUT,K_IN,K_SELECT,K_START,0,0};
        return map[code-304];
    }
    switch(code){
        case BTN_DPAD_LEFT:case KEY_LEFT:return K_LEFT;
        case BTN_DPAD_RIGHT:case KEY_RIGHT:return K_RIGHT;
        case BTN_DPAD_UP:case KEY_UP:return K_UP;
        case BTN_DPAD_DOWN:case KEY_DOWN:return K_DOWN;
        case BTN_SOUTH:case KEY_SPACE:case KEY_Z:return K_A;
        case BTN_EAST:case KEY_ESC:case KEY_BACKSPACE:return K_B;
        case BTN_NORTH:case KEY_X:return K_VIEW;
        case BTN_WEST:case KEY_Y:return K_PAN;
        case BTN_TR:case KEY_E:return K_IN;
        case BTN_TL:case KEY_Q:return K_OUT;
        case KEY_T:return K_AUTO;
        case KEY_P:case BTN_THUMBL:return K_FREEZE;
        case KEY_N:case BTN_THUMBR:return K_ACTION;
        case KEY_W:return K_TILTU;
        case KEY_S:return K_TILTD;
        case KEY_A:return K_TURNL;
        case KEY_D:return K_TURNR;
        case BTN_START:case KEY_ENTER:return K_START;
        case BTN_SELECT:case KEY_TAB:return K_SELECT;
        default:return 0;
    }
}
static int hat_button(int axis,int value){
    return value<0?(axis?K_UP:K_LEFT):value>0?(axis?K_DOWN:K_RIGHT):0;
}
static int pad_buttons(Pad *p,const unsigned char *bits){
    int result=0;
    for(int key=BTN_GAMEPAD;key<=BTN_THUMBR;key++)
        if(haskey(bits,key))result|=keycode(p,key);
    for(int key=BTN_DPAD_UP;key<=BTN_DPAD_RIGHT;key++)
        if(haskey(bits,key))result|=keycode(p,key);
    return result;
}
// On MiSTer a pad may still update its state when read() returns no events.
// Keep the event queue for short taps, but resync held controls every frame.
// Never take an exclusive grab. Leave keyboard handling event-driven.
static int poll_pad(Pad *p){
    int fd=p->handle-1;
    unsigned char bits[(KEY_MAX+8)/8]={0};
    if(ioctl(fd,EVIOCGKEY(sizeof bits),bits)>=0)p->keys=pad_buttons(p,bits);
    else if(errno==ENODEV)return 0;
    for(int a=0;a<2;a++){
        struct input_absinfo q;
        if(p->hi[a]>p->lo[a] && ioctl(fd,EVIOCGABS(ABS_X+a),&q)==0)
            p->stick[a]=stick_axis(p,a,q.value);
        if(p->has_hat[a] && ioctl(fd,EVIOCGABS(ABS_HAT0X+a),&q)==0)
            p->hat[a]=hat_button(a,q.value);
    }
    return 1;
}
// Map full travel to the N64 limits in kernel/system.c, including its
// seven-count dead zone. The flight code then applies the US response curve.
static float glider_axis(float x,int vertical){
    int limit=vertical?70:68;
    int value=(int)lroundf(clamp(fabsf(x),0,1)*limit);
    return value<=7?0:copysignf((value-7.f)/(limit-7.f),x);
}
static void left_stick(Pad *p,float *x,float *y){
#ifdef PW64_GUEST_CONTROLLER
    if(use_n64_gate()){
        n64_axes(p->raw_axis[0],p->raw_axis[1],&p->diagonal,x,y);
        return;
    }
#endif
    *x=glider_axis(p->raw_axis[0],0);
    *y=glider_axis(p->raw_axis[1],1);
}
// Treat the stick as one vector so diagonal motion stays smooth around
// centre. Pick a single pad for both axes when several devices are present.
static void look_vector(Input *in,float x,float y){
    float r=hypotf(x,y);
    if(r<=.12f)return;
    float magnitude=clamp((r-.12f)/.84f,0,1);
    if(magnitude*magnitude<=in->look_x*in->look_x+in->look_y*in->look_y)return;
    in->look_x=x*(magnitude/r);in->look_y=y*(magnitude/r);
}
static void look_stick(Pad *p,Input *in){
    float axes[2];
    for(int a=0;a<2;a++){
        int low=p->lo[2+a],high=p->hi[2+a];
        struct input_absinfo q;
        if(high<=low || ioctl(p->handle-1,EVIOCGABS(ABS_RX+a),&q)<0)return;
        axes[a]=clamp(2.f*(q.value-low)/(high-low)-1,-1,1);
    }
    look_vector(in,axes[0],axes[1]);
}
// MiSTer can grab the event queues while EVIOCGKEY and EVIOCGABS
// still expose the physical state. Drop queued input and all cached
// holds during the OSD, including missed releases on a keyboard.
static Input read_input(double t,int captured){
    static double next_scan;
    static int previous;
    scan_ms=0;
    if(!captured&&t>next_scan){
        double stamp=now();
        detect();scan_ms=1000*(now()-stamp);next_scan=t+1;
    }
    Input in={0};
    for(int j=0;j<24;j++){
        Pad *p=pads+j;if(!p->handle)continue;
        struct input_event ev;
        int fd=p->handle-1;
        ssize_t n;
        while((n=read(fd,&ev,sizeof ev))==(ssize_t)sizeof ev){
            if(captured)continue;
            if(ev.type==EV_KEY && ev.value!=2){
                int key=keycode(p,ev.code);
                if(ev.value){in.pressed|=key&~p->keys;p->keys|=key;}
                else p->keys&=~key;
            }
            if(ev.type==EV_ABS){
                if(ev.code<=ABS_Y)p->stick[ev.code]=stick_axis(p,ev.code,ev.value);
                else if(ev.code==ABS_HAT0X || ev.code==ABS_HAT0Y){
                    int a=ev.code-ABS_HAT0X;
                    int key=hat_button(a,ev.value);
                    in.pressed|=key&~p->hat[a];
                    p->hat[a]=key;
                }
            }
        }
        if(captured){
            p->keys=p->hat[0]=p->hat[1]=0;
            p->stick[0]=p->stick[1]=p->raw_axis[0]=p->raw_axis[1]=0;
            continue;
        }
        if(n==0 || (n<0 && errno==ENODEV) || (p->gamepad && !poll_pad(p))){
            close(fd);*p=(Pad){0};next_scan=0;continue;
        }
        in.held|=p->keys|p->hat[0]|p->hat[1];
        float x=p->stick[0],y=p->stick[1];
        if(p->gamepad){
            look_stick(p,&in);
            left_stick(p,&x,&y);
        }
        if(fabsf(x)>fabsf(in.x))in.x=x;
        if(fabsf(y)>fabsf(in.y))in.y=y;
    }
    if(0){
        if(in.held&(K_TURNL|K_TURNR))in.x=!!(in.held&K_TURNR)-!!(in.held&K_TURNL);
        if(in.held&(K_TILTU|K_TILTD))in.y=!!(in.held&K_TILTD)-!!(in.held&K_TILTU);
        in.pressed|=in.held&~previous;previous=in.held;
        return in;
    }
    if(in.held&(K_LEFT|K_RIGHT))in.x=!!(in.held&K_RIGHT)-!!(in.held&K_LEFT);
    if(in.held&(K_UP|K_DOWN))in.y=!!(in.held&K_DOWN)-!!(in.held&K_UP);
    if(fabsf(in.x)>.5f)in.held|=in.x<0?K_LEFT:K_RIGHT;
    if(fabsf(in.y)>.5f)in.held|=in.y<0?K_UP:K_DOWN;
    in.pressed|=in.held&~previous;previous=in.held;
    return in;
}
