#define _GNU_SOURCE
#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <pinedra.h>
#define GL_GLEXT_PROTOTYPES 1
#include <SDL2/SDL_opengl.h>
FPU fp;
uint32_t r[32],lo,hi,fmode,fcc,history[64],cursor;
uint8_t ram[1<<23],rom[1<<23];
static uint8_t save[520];
static int frame,limit,last=-1,start_frame,auto_keys,buttons,stick_x,stick_y;
static uint64_t ticks;
uint32_t read_count(void){ticks+=200;return (uint32_t)ticks;}
void write_count(uint32_t value){ticks=(ticks&~UINT64_C(0xffffffff))|value;}
static double start;
static double now(void){struct timespec s;clock_gettime(CLOCK_MONOTONIC,&s);return s.tv_sec+s.tv_nsec*1e-9;}
_Noreturn void fault(uint32_t code){
 fprintf(stderr,"Fault %08x at frame %d ra %08x sp %08x args %08x %08x %08x %08x\n",code,frame,r[31],r[29],r[4],r[5],r[6],r[7]);
 for(int i=0;i<64;i++)fprintf(stderr,"%08x%c",history[(cursor+i)&63],i%8==7?'\n':' ');
 exit(3);
}
static void save_game(void){
 if(limit)return;
 FILE *f=fopen("pilot-full.eep.new","wb");
 if(!f){perror("EEPROM");return;}
 int ok=fwrite(save,1,sizeof save,f)==sizeof save && !fflush(f) && !fsync(fileno(f));
 if(fclose(f)||!ok||rename("pilot-full.eep.new","pilot-full.eep"))perror("EEPROM write");
}
#include "aspect_guest.h"
#include "renderer.h"
#include "flight_clock.h"
#include "input.h"
static void trace_list(FILE*,uint32_t,int);
#include "audio.h"
#include "qa.h"
static void trace_list(FILE *f,uint32_t a,int lvl){
 if(lvl>12)fault(a);
 for(int k=0;k<30000;k++,a+=8){
  uint32_t w=W(a),v=W(a+4),op=w>>24;
  fprintf(f,"%08x %08x %08x\n",a,w,v);
  if(op==0xb8)return;
  if(op==6){trace_list(f,v,lvl+1);if(w&0x10000)return;}
 }
 fault(a);
}
// PDAT input recordings in the US cartridge average 16.7, 20 and 21.8
// updates/sec respectively. The original recorder normally saves every other
// update. Its timestamps, interpolation, button edges and final forced sample
// still run in the retail routines. Keep the gate closed until the next sample.
void replay_cadence(void){
 static double due;
 if(B(V_D_8035AF64)!=1)return;
 int veh=H(V_D_80362698+14);
 // No matching PDAT runs for the three bonus events. Use the same
 // provisional 100 ms spacing as Birdman. Keep the original 100/200
 // entry rings, forced samples and separately timestamped button edges.
 if(veh>6)return;
 double step=veh==0?.12:veh==2?1./10.9:.1;
 double t=guest_float(V_D_8035AF68)+guest_float(V_D_8034F854);
 unsigned phase=W(V_D_8035AF60);
 if(phase>=2){due=t+step;return;}
 if(phase==1){due=t+step;return;} // vehicle requested a sample
 if(t>=due-1e-5){SW(V_D_8035AF60,1);due+=step;}
 else SW(V_D_8035AF60,UINT32_MAX); // increment to zero in the retail code
}
// The briefing can keep rendering until the sound ends. Retry has already
// torn down the results menu, so it waits on the same mixer without advancing
// the game. The music sequencer and sustained effects never gate a fade.
typedef struct {
 unsigned begin,progress,tail;
 int pending,cue,echo,draining,shade,midpoint;
 double last_mix;
} MenuAudio;
static int menu_audio_busy(MenuAudio *m){
 if(!device&&!limit)return 0;
 if(device)SDL_LockAudioDevice(device);
 int remaining=0;
 float progress=1;
 for(int i=0;i<16;i++){
  const Voice *v=effects+i;
  if(!departure_effect(v))continue;
  remaining++;
  if(v->program==TEST_START_FX&&v->sample->count){
   m->cue=1;
   progress=clamp(v->pos/v->sample->count,0,1);
  }
  m->echo|=v->send>0;
 }
 unsigned mixed=frames_audio;
 if(device)SDL_UnlockAudioDevice(device);
 // Use the playback cursor so the fade follows the actual cue, including
 // a pitch change or a slow rendering frame. Extra audio tails stay black.
 if(m->cue){
  int shade=(int)(255*progress*progress*(3-2*progress)+.5f);
  if(retry_test){
   check(shade>=m->shade,"fade reversed");
   if(!m->pending)check(shade==0,"fade did not start with the cue");
   if(progress>=.48f&&progress<=.52f){
    check(shade>=119&&shade<=136,"cue midpoint opacity");
    m->midpoint=1;
   }
  }
  m->shade=shade;
 }
 if(!m->pending){
  if(!remaining)return 0;
  m->begin=m->progress=mixed;m->last_mix=now();
 }
 if(remaining)m->pending=remaining;
 else{
  // Allow two output blocks and one full effects delay line to play out.
  if(!m->draining){m->tail=mixed;m->draining=1;}
  if(mixed-m->tail>=1024u+(m->echo?FX_LENGTH*RATE/FX_RATE:0u)){
   if(retry_test&&m->cue){
    check(m->midpoint&&m->shade==255,"fade not synchronized to cue");
    finished_cues++;
   }
   printf("Menu audio complete frame %d state %d effects %d start cue %d mixed %.3f s\n",
          frame,last,m->pending,m->cue,(mixed-m->begin)/(double)RATE);
   return 0;
  }
 }
 if(!limit){
  if(stop||pnd_gl_core_gone())return 0;
  if(mixed!=m->progress){m->progress=mixed;m->last_mix=now();}
  if(now()-m->last_mix>.5){puts("Menu audio device stalled");return 0;}
 }
 return 1;
}
// Start on the actual menu transition, not on the sound ID. Rings and
// Sky Diving can also play TEST_START_FX without leaving gameplay.
static void fade_departing_song(void){
 if(device)SDL_LockAudioDevice(device);
 music_departure=DEPARTURE_SAMPLES;
 if(device)SDL_UnlockAudioDevice(device);
}
static void finish_departing_song(void){
 if(device)SDL_LockAudioDevice(device);
 if(music_departure>=0){
  music_departure=0;
  // The audible cue and its tail have drained. Do not freeze a fragment
  // of the shared reverb in the SDL pause and resume it after black.
  room_init();
 }
 if(device)SDL_UnlockAudioDevice(device);
}
static int briefing_shade;
int briefing_faded(void){
 int done=briefing_shade==255;
 if(retry_test&&done)starts_with_cue++;
 briefing_shade=0;
 return done;
}
// testMenuHandler returns 6 to redraw, 0..5 for a selected task, and
// 0xfe/0xff for demo/back. Lock in that one selection and let uvGfxEnd
// dispatch the sound on the next redraw, before map3dDeinit runs.
void briefing_input(void (*handler)(void)){
 static int selected=-1,accepted;
 static MenuAudio sound;
 if(selected<0){
  handler();
  if(r[2]>=6||(!device&&!limit))return;
  selected=r[2];accepted=frame;sound=(MenuAudio){0};
  fade_departing_song();
 }else if(menu_audio_busy(&sound)){
  briefing_shade=sound.shade;
 }else{
  printf("Briefing task %d faded during %d redraws, final opacity %d\n",selected,frame-accepted,briefing_shade);
  if(retry_test)check(frame-accepted>=49&&frame-accepted<=55&&sound.cue&&briefing_shade==255,"briefing redraws during cue");
  r[2]=selected;selected=-1;return;
 }
 r[2]=6;
}
static int finish_menu_audio(int outgoing){
 MenuAudio sound={0};
 int retry=outgoing==6||outgoing==13,swaps=0;
 if(retry)fade_departing_song();
 while(menu_audio_busy(&sound)){
  if(limit){
   int16_t buf[800*2];mix_audio(NULL,(uint8_t*)buf,sizeof buf);
  }else if(retry&&sound.cue){
   draw_picture(scene_list,sound.shade,0);pnd_gl_swap();swaps++;
  }else usleep(3000);
 }
 if(retry_test&&retry&&sound.shade==255)retries_with_cue++;
 if(retry&&sound.cue)printf("Retry faded with cue, swaps %d final opacity %d\n",swaps,sound.shade);
 return retry&&sound.shade==255;
}
// Extra video swaps only. Never run a guest update, poll a controller,
// record a sample or start the flight sequence during the black hold.
static double black_since;
static void flight_buffer(int outgoing,int faded){
 double begin=now();
 // Without an audio device or cue, retain the short results fade.
 if(!faded&&(outgoing==6||outgoing==13)){
  for(int i=1;i<=FLIGHT_FADE_STEPS;i++){
   if(stop||pnd_gl_core_gone())return;
   darken_departure(i);pnd_gl_swap();
  }
 }
 glDisable(GL_SCISSOR_TEST);
 glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);pnd_gl_swap();
 black_since=now();
 if(device)SDL_PauseAudioDevice(device,1);
 // Keep the display queue paced while the game and audio are stopped.
 // Sleeping here caused a burst of short swaps and then a 50 ms hitch.
 while(!stop&&!pnd_gl_core_gone()&&now()-black_since<1.25){
  glClear(GL_COLOR_BUFFER_BIT);pnd_gl_swap();
 }
 if(device)SDL_PauseAudioDevice(device,0);
 printf("Flight transition frame %d from %d fade %.3f black %.3f gl=%04x\n",
        frame,outgoing,black_since-begin,now()-black_since,glGetError());
}
// The N64 guest, controller and recorder still advance on every tick.
// A non-rendered tick costs CPU time too. Use a monotonic deadline so
// missed time can be recovered without speeding through a load or hold.
static double next_tick;
static void pace_tick(void){
 const double step=1./60.;
 double t=now();
 if(t-next_tick>step*2)next_tick=t;
 next_tick+=step;
 if(next_tick>t)usleep((useconds_t)((next_tick-t)*1000000.));
}
// The explicit 30 fps preset retains its alternating presentation schedule.
// In 60 fps flight, catch up on overdue updates before drawing the latest
// scene. Both paths track skipped lists for subsequent framebuffer fades.
static FlightClock flight_clock;
static int present_flight(uint32_t dl,unsigned count,int hold){
 if(half_rate||!flight_can_pace(last,count,W(V_gGfxFrameTimeFixed),hold)){
  flight_clock=(FlightClock){0};
  return 0;
 }
 if(flight_skip(&flight_clock,now()))scene_opacity(dl,count);
 else{render_frame(dl);pnd_gl_swap();}
 double wait=flight_advance(&flight_clock,now());
 if(wait>0)usleep((useconds_t)(wait*1000000.));
 return 1;
}
static void present(void){
 int previous=last;
 uint32_t state=W(V_D_80362698),n=W(V_gGfxElementCount),dl=V_gGfxDisplayListBase+H(V_gGfxFbIndex)*4200*8;
 if(last!=state){last=state;start_frame=frame;printf("Frame %d state %u pilot %d vehicle %d class %d test %d\n",frame,state,H(V_D_80362698+12),H(V_D_80362698+14),H(V_D_80362698+16),H(V_D_80362698+18));}
 if(frame%300==0||frame<4)printf("%d dl=%08x length=%d elapsed=%.3f\n",frame,dl,n,now()-start);
 if(n>4200||state>15)fault(dl);
 if(W(0x318)!=0x400000){printf("Bad memory size %08x\n",W(0x318));fault(0x80000318);}
 // Retry is flushed just after the first setup clear. Keep the old
 // picture through that clear, then fade it in time with the cue.
 static int departure_from=-1;
 int keep_menu=state==4&&previous!=4&&!B(V_D_80362698+0xa4)&&!B(V_D_80362698+0xa2);
 if(keep_menu){
  departure_from=previous;
  // Capture before the second setup clear overwrites the results list.
  if((!limit||retry_test)&&(previous==6||previous==13)&&!hold_picture(previous)){
   if(retry_test)check(0,"missing results picture for retry");
   puts("No results picture available for fade");departure_from=0;
  }
 }else if(departure_from>=0){
  if(state==4){
   int faded=finish_menu_audio(departure_from);
   finish_departing_song();
   if(!limit)flight_buffer(departure_from,faded);
  }
  departure_from=-1;
 }
 if(!limit){
  if(stop||pnd_gl_core_gone()){int gone=pnd_gl_core_gone();if(device)SDL_CloseAudioDevice(device);pnd_gl_close();exit(gone?75:0);}
  if(!frame){
   // Prime the actual scene under black until the driver's queued swaps are paced.
   double boot=now(),prev=boot,slow=0;
   int paced=0,tries=0;
   do{
    render_frame(dl);overlay(1,0);pnd_gl_swap();
    double t=now(),span=t-prev;
    if(span>slow)slow=span;
    paced=span>.011&&span<.023?paced+1:0;
    prev=t;tries++;
   // Waiting for a few good swaps alone misses a mode change ~1 s later.
   }while(!stop&&!pnd_gl_core_gone()&&(slow<.20||paced<7)&&prev-boot<3.2&&tries<500);
   printf("Driver ready %d swaps time %.3f max %.3f\n",tries,prev-boot,slow);
   start=now();next_tick=start;if(device)SDL_PauseAudioDevice(device,0);
  }
  if(frame<1020&&(frame<12||frame%60==0||frame==279||frame==579||frame==879)){
   printf("Sync frame %d elapsed %.4f music %.4f\n",frame,now()-start,frames_audio/48000.);
  }
  if(frame%300==0)printf("Audio frames %u peak %u effects %d\n",frames_audio,atomic_exchange(&audio_peak,0),triggers);
  // Keep every incremental update in the album and partial menu lists.
  // Track the unrendered lists too, so a fade retains the right buffer.
  if(half_rate&&!keep_menu&&((frame-start_frame)&1)&&!black_since&&
     !photo_page()&&
     (n>=160||state==2||state==5||state==6||state==13)){
   scene_opacity(dl,n);
   keep_menu=1;
  }
  int flight=present_flight(dl,n,keep_menu||black_since!=0||briefing_shade);
  if(!keep_menu&&!flight){
   render_frame(dl);
   if(briefing_shade&&state==2)overlay(briefing_shade/255.f,0);
   pnd_gl_swap();
  }
  if(black_since&&state!=4){
   printf("Flight cut frame %d state %u black total %.3f gl=%04x\n",frame,state,now()-black_since,glGetError());
   black_since=0;
   next_tick=now();
  }
  if(half_rate)pace_tick();
 }else if(!sweep&&(frame==3||frame==180||frame==600||frame==1500)){
   char path[60];snprintf(path,sizeof path,"/tmp/pw-%d.dl",frame);
   FILE *f=fopen(path,"w");if(f){trace_list(f,dl,0);fclose(f);}
 }
 if(sweep&&state==4&&child_id<0)suite();
 if(limit){int16_t out[1600];mix_audio(NULL,(uint8_t*)out,sizeof out);}
 if(auto_keys)buttons=(frame-start_frame)%120==85 && state!=5?0x8000:0;
 if(retry_test){
  if(limit&&!keep_menu)check_scene_fade(state,dl,n);
  retry_input(state,dl);
 }
 if(goose_test)check_goose(state);
 if(photo_test)check_photo(state);
 if(hint_test)check_hint(state);
 if(look_test)check_look(state);
 if(view_test)test_views(state);
 if(control_test)test_control(state);
 if(bird_hz)check_bird(state);
 if(launch_test)test_launch(state);
 if(++frame==limit){if(retry_test)exit(8);if(child_id>=0){printf("Task %d state %d map %d length %d\n",child_id,state,H(V_D_80362698+4),n);exit(state==5?0:4);}printf("Completed %d frames in %.3fs\n",frame,now()-start);exit(0);}
 ticks+=762532;
}

// The console allocator can recycle texture storage and eventually return
// NULL. A display list written there aliases the guest's OS and audio heap.
// Keep each level in its own contiguous arena in the unused high half of RAM.
enum { LEVEL_BASE=0x80400000u,LEVEL_END=0x80800000u };
static uint32_t level_next=LEVEL_BASE;
void level_reset(void){
 memset(PTR(LEVEL_BASE),0,level_next-LEVEL_BASE);
 level_next=LEVEL_BASE;
 SW(V_D_802B892C,level_next);SW(V_D_802B8930,LEVEL_END);
}
static uint32_t level_alloc(uint32_t size,uint32_t align){
 if(!align||(align&(align-1))||align>4096)fault(V__uvMemAlloc);
 uint32_t p=(level_next+align-1)&~(align-1);
 if(p>=LEVEL_END||size>LEVEL_END-p)fault(V__uvMemAlloc);
 level_next=p+size;SW(V_D_802B892C,level_next);
 return p;
}
// Check the full guest address before PTR masks off the segment. An
// out-of-range pointer must never wrap onto the boot or audio data.
static int guest_span(uint32_t addr,uint32_t n){
 uint32_t offset=addr&0x1fffffffu;
 return (addr>>30)==2&&offset<sizeof ram&&n<=sizeof ram-offset;
}
void bridge(uint32_t pc){
 uint32_t a=r[4],b=r[5],c=r[6],d=r[7];
 uint64_t v=0;
 uint32_t val=0;
 switch(pc){
 case V__uvDebugPrintf:break;
 case V_uvSc_8022C3C0:case V_amCreateAudioMgr:case V_osViSetSpecialFeatures:case V_osViBlack:
 case V_osWritebackDCache:case V_osWritebackDCacheAll:case V_osRecvMesg:case V_osContStartReadData:break;
 case V_spSetAttribute:SH(a+20,H(a+20)|b);break;
 case V_spClearAttribute:SH(a+20,H(a+20)&~b);break;
 case V_ldiv:if(!c)fault(pc);SW(a,(int32_t)b/(int32_t)c);SW(a+4,(int32_t)b%(int32_t)c);val=a;break;
 case V_osGetCount:val=read_count();break;
 case V_osVirtualToPhysical:val=a&0x1fffffff;break;
 case V_uvContMesgInit:SB(V_gSiContPattern,1);val=1;break;
 case V_osContGetReadData:{
  static int polled=-1;
  static double at;
  if(!limit&&!retry_test&&(polled!=frame||now()-at>.004)){input_frame();at=now();polled=frame;}
  if(stop&&!limit){if(device)SDL_CloseAudioDevice(device);pnd_gl_close();exit(0);}
  SH(a,buttons);SB(a+2,stick_x);SB(a+3,stick_y);SB(a+4,0);
  // Pause waits for an A release by polling again within the same frame.
  if(limit&&retry_test&&last==5&&visits>=3)buttons=0;
  break;}
 case V_osEepromProbe:val=1;break;
 case V_osEepromLongRead:case V_osEepromLongWrite:
  if(b>=65||d>sizeof save-8*b||!guest_span(c,d))fault(pc);
  if(pc==V_osEepromLongRead)memcpy(PTR(c),save+8*b,d);
  else {memcpy(save+8*b,PTR(c),d);save_game();}break;
 case V__uvMemAlloc:val=level_alloc(a,b);break;
 case V_uvMemRead:
  if(b>8||((a&0x80000000)?!guest_span(a,b):(a>=sizeof rom||b>sizeof rom-a)))fault(pc);
  for(int i=0;i<b;i++)v=v*256+(a&0x80000000?B(a+i):rom[a+i]);
  r[3]=v;val=v>>32;break;
 case V__uvMediaCopy:
  if(!c)break;
  if(!guest_span(a,c)||(a&0x1fffffff)<0x400)fault(pc);
  if(b&0x80000000){
   if(!guest_span(b,c))fault(pc);
   memmove(PTR(a),PTR(b),c);
  }else{
   if(b>=sizeof rom||c>sizeof rom-b)fault(pc);
   memcpy(PTR(a),rom+b,c);
  }
  break;
 case V_osSendMesg:if(b && b==W(V_gGfxTaskPtr))present();break;
 case V___ll_lshift:case V___ull_rshift:
  v=((uint64_t)a<<32)|b;v=pc==V___ll_lshift?v<<(d&63):v>>(d&63);r[3]=v;val=v>>32;break;
 case V_alSndpNew:SW(a+0x48,16);break;
 case V_alCSPNew:case V_alSeqpSetBank:break;
 default:audio_cmd(pc,a,b);return;
 }
 r[2]=val;
}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IOLBF,0);
 if(argc<3)return 2;
 // Only the two initialized data regions and the asset files are loaded.
 // The boot block, N64 program text and RSP programs stay on the cartridge.
 FILE *f=fopen(argv[1],"rb");
 char magic[8];
 if(!f||fread(magic,1,8,f)!=8||memcmp(magic,"PW64US01",8)||
    fread(rom+0x49c30,1,0x51e30-0x49c30,f)!=0x51e30-0x49c30||
    fread(rom+0xd5c40,1,sizeof rom-0xd5c40,f)!=sizeof rom-0xd5c40||fgetc(f)!=EOF){
  fprintf(stderr,"Expected the US data extracted by prepare.py\n");return 2;
 }
 fclose(f);
 aspect_init();kun_init();control_init();
 const char *camera=getenv("PW64_ANALOG_CAMERA");
 analogue_camera=!camera||strcmp(camera,"0")!=0;
 limit=atoi(argv[2]);auto_keys=argc>3;
 goose_test=limit>0&&argc>3&&!strcmp(argv[3],"goose");
 if(goose_test)auto_keys=0;
 photo_test=limit>0&&argc>3&&!strcmp(argv[3],"photo");
 hint_test=limit>0&&argc>3&&!strcmp(argv[3],"hint");
 if(limit>0&&argc>3)control_test=!strcmp(argv[3],"controls")?1:!strcmp(argv[3],"mountain")?2:!strcmp(argv[3],"lark")?3:!strcmp(argv[3],"gate")?4:0;
 view_test=limit>0&&argc>3&&!strcmp(argv[3],"views");
 launch_test=limit>0&&argc>3&&!strcmp(argv[3],"takeoff");
 if(limit>0&&argc>3)bird_hz=!strcmp(argv[3],"bird20")?20:!strcmp(argv[3],"bird60")?60:0;
 if(limit>0&&argc>3)look_test=!strcmp(argv[3],"look")?1:!strcmp(argv[3],"center")?2:0;
 retry_test=argc>3&&!strcmp(argv[3],"retry");
 sweep=argc>3&&!strcmp(argv[3],"sweep");
 if(!strcmp(argv[2],"play")){
  if(argc!=3)return 2;
  // Pinedra allocates the multisampled surface at context creation.
  int msaa=msaa_override<0?!high_resolution():msaa_override;
  if((msaa_override>=0||high_resolution())&&setenv("PND_MSAA",msaa?"1":"0",1))return 2;
  if(!pnd_gl_open(screen_width(),screen_height()))return 2;
  if(!msaa)glDisable(GL_MULTISAMPLE);
  else if(msaa_override==1)glEnable(GL_MULTISAMPLE);
  pnd_gl_swap_interval(1);
  GLint samples=0;
  glGetIntegerv(GL_SAMPLES,&samples);
  printf("Display %dx%d %s, %d fps, 60 Hz guest, LOD %.2fx, MSAA %d samples, mips %d, analogue camera %d\n",
         screen_width(),screen_height(),wide?"16:9":"4:3",half_rate?30:60,pw64_lod_scale,
         glIsEnabled(GL_MULTISAMPLE)?samples:0,use_mipmaps,analogue_camera);
  glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);pnd_gl_swap();
  signal(SIGINT,request);signal(SIGTERM,request);
  f=fopen("pilot-full.eep","rb");
  if(f){if(fread(save,1,sizeof save,f)!=sizeof save){fclose(f);return 3;}fclose(f);}
  init_audio();

  puts(anamorphic?"Full US ARM 640x480 anamorphic 16:9 | startup black":
       wide?"Full US ARM 1280x720 16:9 | startup black":
       xga?"Full US ARM 1024x768 4:3 | startup black":"Full US ARM 480i | startup black");
 }else if(!strcmp(argv[2],"fx")){
   audio_assets();check_fx();return 0;
 }else if(!strcmp(argv[2],"pedal")){
   audio_assets();check_pedal();return 0;
 }else if(!strcmp(argv[2],"gyroenv")){
   audio_assets();check_gyro_music();return 0;
 }else if(!strcmp(argv[2],"sound")){
   audio_assets();
   for(int i=0;i<31;i++){
    music_start(i);seqnotes=0;audio_peak=0;
    int16_t buf[1024];
    for(int j=0;j<320&&active;j++)mix_audio(NULL,(uint8_t*)buf,sizeof buf);
    printf("Song %d peak %u notes %d\n",i,audio_peak,seqnotes);
   }
   return 0;
 }else if(limit<=0)return 2;
 else audio_assets();
 memcpy(PTR(0x802000a0),rom+0x1050,0x50de0);
 memcpy(PTR(0x802ca900),rom+0x51e30,0x8c8f0);
 SW(0x80000300,1);SW(0x80000318,0x400000);
 r[29]=V_gAppThreadStack+0x4000-32;
 SW(V_gGfxFrameTimeFixed,0x3c888889);
 start=now();
 indirect(V_appEntrypoint);
 puts("Returned from application");
 return 1;
}
