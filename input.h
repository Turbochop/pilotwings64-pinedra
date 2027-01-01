static float clamp(float x,float a,float b){return fminf(fmaxf(x,a),b);}
static int live_gameplay(void){
 return W(V_D_80362698)==5&&!B(V_D_80362698+0xa4);
}
static int live_glider(void){
 return live_gameplay()&&H(V_D_80362698+14)==0;
}
static int use_n64_gate(void){
 // Pause and photo menus can run inside state 5. They freeze the game
 // clock at 1 or 10 microseconds while polling the menu controls.
 uint32_t step=W(V_gGfxFrameTimeFixed);
 return live_gameplay()&&step!=0x358637bdu&&step!=0x3727c5acu;
}
// The native evdev path bypasses Main_MiSTer's N64 stick gate. Project
// onto the octagon through (85,0) and (69,69) before uvReadController
// performs its single 7-count correction. Start with a circular pad at
// its advertised range so center sensitivity is stable from the first
// frame. Learn larger diagonals independently for square/octagonal pads.
static void n64_axes(float x,float y,float *diagonal,float *out_x,float *out_y){
 float a=nearbyintf(127.f*clamp(x,-1,1)),b=nearbyintf(127.f*clamp(y,-1,1));
 float major=fmaxf(fabsf(a),fabsf(b)),minor=fminf(fabsf(a),fabsf(b));
 if(major<=2){*out_x=*out_y=0;return;}
 if(minor>=.85f*major)*diagonal=fmaxf(*diagonal,hypotf(a,b));
 float gain=fmaxf(85.f/125.f,97.580736f/(fmaxf(*diagonal,127.f)-2.f));
 gain=fminf(gain,85.f/(major+minor*(16.f/69.f)));
 // map_input converts these fractions back to signed controller counts.
 *out_x=nearbyintf(a*gain)/68.f;
 *out_y=nearbyintf(b*gain)/70.f;
}
#define PW64_GUEST_CONTROLLER
#include "input.inc"
#undef PW64_GUEST_CONTROLLER
static int analogue_camera=1;
static float look_x,look_y;
static void map_input(Input in){
 int k=in.held|in.pressed;
 look_x=in.look_x;look_y=in.look_y;
 if(k&(K_TURNL|K_TURNR))look_x=!!(k&K_TURNR)-!!(k&K_TURNL);
 if(k&(K_VIEW|K_TILTU|K_PAN|K_TILTD))look_y=!!(k&(K_PAN|K_TILTD))-!!(k&(K_VIEW|K_TILTU));
 buttons=(k&K_A?0x8000:0)|(k&K_B?0x4000:0)|(k&K_OUT?0x2000:0)|(k&K_START?0x1000:0)|
  (k&K_UP?0x800:0)|(k&K_DOWN?0x400:0)|(k&K_LEFT?0x200:0)|(k&K_RIGHT?0x100:0)|
  (k&K_SELECT?0x20:0)|(k&K_IN?0x10:0)|
  (in.look_y<-.35f||k&(K_VIEW|K_TILTU)?8:0)|(in.look_y>.35f||k&(K_PAN|K_TILTD)?4:0)|
  (in.look_x<-.35f||k&K_TURNL?2:0)|(in.look_x>.35f||k&K_TURNR?1:0);
 stick_x=lroundf(in.x*68);stick_y=lroundf(-in.y*70);
}
// With log_file_entry=1 MiSTer writes a single ASCII digit for each
// OSD transition. Preserve the previous value during a short rewrite.
static int osd_visible(void){
 static int visible;
 int fd=open("/tmp/OSD_VISIBLE",O_RDONLY|O_NONBLOCK|O_CLOEXEC);
 if(fd>=0){
  char c;
  if(read(fd,&c,1)==1&&(c=='0'||c=='1'))visible=c=='1';
  close(fd);
 }
 return visible;
}
enum { PAD_LIVE, PAD_OSD, PAD_RELEASE };
static int pad_focus;
static void input_frame(void){
 int visible=osd_visible();
 // Flush once more on the closing edge. Poll held controls on the
 // next sample, so a menu confirmation cannot also start a flight.
 int flush=visible||pad_focus==PAD_OSD;
 Input in=read_input(now(),flush);
 if(visible){
  if(pad_focus!=PAD_OSD)puts("Input captured by MiSTer OSD");
  pad_focus=PAD_OSD;
 }else if(flush){
  pad_focus=PAD_RELEASE;
 }else if(pad_focus==PAD_RELEASE&&!in.held&&!in.pressed&&
          fabsf(in.x)<.15f&&fabsf(in.y)<.15f&&
          fabsf(in.look_x)<.12f&&fabsf(in.look_y)<.12f){
  pad_focus=PAD_LIVE;
  puts("Input returned to Pilotwings");
  in=(Input){0};
 }
 map_input(pad_focus==PAD_LIVE?in:(Input){0});
}

// Leave the recorded C-button path and specialized views intact.
static uint32_t looking;
static float old_yaw,old_pitch;
static float guest_float(uint32_t a){
 uint32_t w=W(a);float x;memcpy(&x,&w,4);return x;
}
// At 60 Hz a per-update yaw impulse would apply about three times
// as often as in the cartridge recording of Class A's downhill run.
// The six Beginner recordings average 16.7 Hz. Use 20 Hz for the
// mountain descent, where most recorded updates are about 50 ms apart.
static float glider_reference_step(void){
 return H(V_D_80362698+16)==1&&H(V_D_80362698+18)==1?.05f:.06f;
}
float glider_yaw_impulse(float amount){
 float dt=guest_float(V_D_8034F854);
 if(!live_glider()||dt!=1.f/60.f)return amount;
 return amount*(dt/glider_reference_step());
}
// Match the remaining fraction of stick deflection after a reference
// interval, leaving the original target, pitch and bank limits intact.
float glider_input_rate(void){
 if(!live_glider()||guest_float(V_D_8034F854)!=1.f/60.f)return 3.f;
 // 60 * (1 - (1 - 3*step) ** (1 / (60*step)))
 return glider_reference_step()==.05f?3.1639058f:3.2180041f;
}
// A or B adds 9 * dt on the edge only. Use the same estimated 20 Hz
// reference as the Birdman recorder. One original update included both
// the impulse and a reprieve from decay. Keep sampling input at 60 Hz.
static uint32_t flap_owner;
static float flap_start;
float bird_press(uint32_t bm){
 float dt=guest_float(V_D_8034F854);
 flap_owner=0;
 if(!live_gameplay()||dt>=.05f)return dt;
 flap_owner=bm;flap_start=guest_float(bm+8);
 // The takeoff timer also eases gravity near the ground. Reduce only
 // follow-up impulses by up to 25%, fading back to full over 2.5 s.
 float assist=B(bm+0x105)?0.f:clamp(guest_float(bm+0x164)/2.5f,0.f,1.f);
 return .05f-.0125f*assist;
}
// At sustained high flap power, ease off lift without changing the
// threshold for taking off, the wing animation, or the forward force.
float bird_lift(uint32_t bm,float lift){
 if(!live_gameplay()||guest_float(V_D_8034F854)>=.05f)return lift;
 float x=clamp((guest_float(bm+0x2d0)-2.4f)/1.2f,0.f,1.f);
 // The stock speed limiter starts at 20. Ease in earlier when ascending.
 float rise=clamp((guest_float(bm+0x208)-15.f)/8.f,0.f,1.f);
 return lift*(1.f-(.20f+.30f*rise)*x*x*(3.f-2.f*x));
}
int bird_coasting(uint32_t bm){
 if(flap_owner!=bm)return 1;
 float age=guest_float(bm+8)-flap_start;
 if(age>0&&age<.0495f&&live_gameplay())return 0;
 flap_owner=0;
 return 1;
}
static float smooth_look(float current,float target,float factor){
 float x=current+(target-current)*factor;
 return fabsf(x-target)<.0001f?target:x;
}
static float look_factor(void){return 1.f-expf(-11.f*guest_float(V_D_8034F854));}
float live_look(uint32_t data,int vehicle,int pitch,float previous,float original){
 if(!analogue_camera||!live_gameplay())return original;
 float range=1.5707963f;
 switch(vehicle){
 case 1: // Only left/right. Up/down and R still choose discrete angles.
  if(pitch||B(data+0x90)==2||B(data+0x90)==3)return original;
  range=2.f;break;
 case 2: // The sight has its own input path.
  if(B(data+0xc0)==2||B(data+0xc0)==3)return original;
  break;
 case 3:
  if(B(V_D_8034E9F4)||B(data+0xd4)>=2)return original;
  break;
 case 4: // Only under the open canopy.
  if(B(data+0x70)!=1)return original;
  if(pitch)range*=.5f;
  break;
 case 5:if(B(data+0x4c)>=4)return original;break;
 case 6:if(B(data+0x104)||B(V_D_803593E4))return original;break;
 default:return original;
 }
 return smooth_look(previous,-(pitch?look_y:look_x)*range,look_factor());
}
static void look_axis(uint32_t at,float current,float target,float factor){
 float x=smooth_look(current,target,factor);
 uint32_t bits;memcpy(&bits,&x,4);SW(at,bits);
}
void glider_look_begin(uint32_t hg,uint32_t state){
 looking=0;
 if(!analogue_camera||state!=5||B(V_D_80362698+0xa4))return;
 looking=hg;old_yaw=guest_float(hg+0x68);old_pitch=guest_float(hg+0x6c);
}
void glider_look_apply(uint32_t hg){
 if(!looking||looking!=hg)return;
 looking=0;
 if(B(hg+0x8c)>=2)return;
 float factor=look_factor();
 look_axis(hg+0x68,old_yaw,-look_x,factor);
 look_axis(hg+0x6c,old_pitch,-look_y,factor);
}

#include "map_zoom.h"
