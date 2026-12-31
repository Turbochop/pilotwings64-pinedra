#include <sys/wait.h>
static int sweep,child_id=-1,retry_test,visits,finished_cues;
// Attract mode index 2 plays Goose's Gyrocopter recording from the US ROM.
static void check_goose(int state){
 static int in_flight,wraps,longest,finished;
 static double previous[16];
 if(frame==0)SW(V_D_8034EA40,2);
 if(state==5&&H(V_D_80362698+12)==1&&H(V_D_80362698+14)==2)in_flight=1;
 for(int i=0;i<16;i++){
  Voice *v=effects+i;
  if(!v->enabled||v->program!=48){previous[i]=0;continue;}
  int age=frame-impact_frame[i]+1;
  if(age>longest)longest=age;
  if(age>1&&v->pos<previous[i]){
   if(!wraps)printf("Repeated impact at %d, age %d, pitch %.4f\n",frame,age,v->pitch);
   wraps++;
  }
  previous[i]=v->pos;
 }
 if(in_flight&&state==0&&!finished){
  finished=1;
  printf("Goose demo impacts %d wraps %d longest %d frames\n",impact_starts,wraps,longest);
  exit(impact_starts==3&&wraps==0&&longest>=144&&longest<=146?0:10);
 }
 if(frame+1==limit){puts("Goose demo incomplete");exit(11);}
}
// Count voices still sounding after their scheduled note-off while CC64
// is down. Birdman has one brief hold and a four-note crash chord.
static void check_pedal(void){
 int16_t pcm[960];
 for(int song=25;song<=27;song+=2){
  music_start(song);
  int channel=song==25?4:6,expect=song==25?1:4;
  int at=song==25?1895:150,after=song==25?1900:313;
  for(int block=1;block<=after;block++){
   mix_audio(NULL,(uint8_t*)pcm,sizeof pcm);
   if(block!=at&&block!=after)continue;
   int held=0;
   for(int j=0;j<32;j++){
    Note *k=keys+j;
    if(k->wave&&k->chan==channel&&k->end<tick&&!k->off&&k->level>0)held++;
   }
   printf("Song %d %.2f s pedal %d held %d\n",song,block*.01,channels[channel].sustain,held);
   check(channels[channel].sustain==(block==at)&&held==(block==at?expect:0),"Birdman sustain and release");
  }
 }
 for(int n=0;n<31;n++){
  music_start(n);
  check(fabsf(sequence_trim-(n==2?.84139514f:1.f))<.00001f,"main menu trim");
  for(int ch=0;ch<16;ch++)check(!channels[ch].sustain,"stale sustain");
 }
 puts("Sustain, release, channel reset and menu volume passed");
}
// Run through the final octave in Gyrocopter and across the loop point.
static void check_gyro_music(void){
 int16_t pcm[960];
 music_start(12);
 for(int block=1;block<=10720;block++){
  mix_audio(NULL,(uint8_t*)pcm,sizeof pcm);
  if(block!=9670&&block!=9770&&block!=9970&&block!=10280&&block!=10290)continue;
  int count=0;
  for(int j=0;j<32;j++){
   Note *k=keys+j;
   if(!k->wave||k->chan!=1)continue;
   count++;
   printf("Gyro %.2f s voice %d age %.3f level %.4f\n",block*.01,j,k->age/(double)RATE,k->level);
   check(k->decay==22*RATE&&k->release==960&&channels[1].program==71,"Gyrocopter instrument");
   if(block==9670)check(k->level>.97f,"Gyrocopter attack");
   if(block==10280)check(k->level>.05f&&k->level<.16f,"Gyrocopter sustained decay");
  }
  check(count==(block<10290?2:0),"Gyrocopter octave or release");
 }
 check(active&&seqnotes>1657,"Gyrocopter loop");
 puts("Gyrocopter envelope and loop passed");
}
// Run the real mixer in 1 ms blocks, including independent uses of one wave.
static void check_room(void){
 // Stress the entire feedback network with broadband input, then silence.
 room_init();
 uint32_t noise=1;
 int first=0,last=0;
 for(int i=0;i<FX_RATE*16;i++){
  noise=1664525u*noise+1013904223u;
  int sample=room_tick(i<FX_RATE?(int)(noise>>17)-16384:0);
  if(i<FX_RATE&&abs(sample)>first)first=abs(sample);
  if(i>=FX_RATE*15&&abs(sample)>last)last=abs(sample);
 }
 printf("Custom reverb impulse train peak %d, final second peak %d\n",first,last);
 check(first>1000&&last<=2,"custom reverb return and decay");
 room_init();
}
static void check_fx(void){
 check_room();
 static const struct {int id,ms;float pitch;} tests[]={
  {69,1180,1},{70,1180,1},{70,590,2},{69,2360,.5f},{TEST_START_FX,809,1},{18,5020,1},{80,8000,1},{67,250,1},{48,2420,1},{48,1210,2},
  {48,4840,.5f},{19,0,1},{30,0,1}
 };
 int16_t buf[96];limit=1;
 for(unsigned j=0;j<sizeof tests/sizeof tests[0];j++){
  int id=tests[j].id,ms=tests[j].ms;
  Voice *v=&effects[0];
  *v=(Voice){.sample=fxsample[id],.program=id,.pitch=tests[j].pitch,.vol=1,.gain=fxvolume[id]};
  qa_effect_peak=0;
  audio_cmd(V_alSndpPlay,0,0);
  check(departure_effect(v)==!!ms,"finite effect classification");
  int t=0;
  for(;t<(ms?ms+50:9000)&&v->enabled;t++)mix_audio(NULL,(uint8_t*)buf,sizeof buf);
  printf("FX %d pitch %.1f active %d ms stopped %d peak %.1f\n",id,v->pitch,t,!v->enabled,qa_effect_peak);
  check(qa_effect_peak>0,"silent effect");
  if(ms)check(!v->enabled&&abs(t-ms)<=1,"effect lifetime");
  else check(v->enabled,"sustained effect ended");
  audio_cmd(V_alSndpStop,0,0);
  check(!v->enabled,"effect stop");
 }
 puts("Effect lifetime checks passed");
}
// Hold the reticle well past the cue's lifetime, then release for a photo.
static void check_photo(int state){
 int age=frame-start_frame;
 static int held,active_frames;
 if(state==4&&!age){
  SH(V_D_80362698+12,0);SH(V_D_80362698+14,0);
  SH(V_D_80362698+16,0);SH(V_D_80362698+18,0);
 }
 if(state==5){
  buttons=((age>=80&&age<200)||(age>=260&&age<380))?0x2000:0;
  for(int i=0;i<16;i++)if(effects[i].enabled&&effects[i].program==67){
   active_frames++;
   if((age>=140&&age<200)||(age>=320&&age<380))held++;
  }
  if(age==430){
   printf("Viewfinder cues %d active frames %d still sounding %d shutters %d\n",aim_starts,active_frames,held,shutter_starts);
   exit(aim_starts==2&&active_frames>=28&&active_frames<=32&&!held&&shutter_starts==2?0:12);
  }
 }
 if(frame+1==limit)exit(13);
}
static int hint_test;
static void check_demo_files(void){
 uint32_t saved[32];memcpy(saved,r,sizeof r);
 const int order[6]={0,2,4,1,3,5};
 for(int pilot=0;pilot<6;pilot++)for(int vehicle=-1;vehicle<=2;vehicle++){
  r[4]=pilot;r[5]=vehicle;indirect(V_demoGetUserFileIdx);
  check(r[2]==0x55+6*(vehicle+1)+order[pilot],"demo index");
 }
 memcpy(r,saved,sizeof r);
 puts("24 pilot and vehicle demo indices passed");
}
static void check_hint(int state){
 int age=frame-start_frame;
 static int playing;
 if(state==2){
  if(playing){
   if(age>=24){puts("Hint > View Demo > flight > briefing passed");exit(0);}
   buttons=0;return;
  }
  if(!age)check_demo_files();
  stick_x=(age==60||age==80)?76:age==145?-76:0;
  buttons=(age==110||age==175)?0x8000:0;
 }
 if(state==5){
  if(!age)check(B(V_D_80362698+0xa4)!=0,"expected demo flight");
  playing=1;buttons=age==180?0x4000:0;
 }
 if(frame+1==limit)exit(14);
}
// Start over flat terrain in Birdman 1. Let collision handling settle the
// pilot on their feet before sending A edges from the same standing pose.
static int launch_test;
static void test_launch(int state){
 static int settled,start=-1,rate,off=-1,at_cap=-1;
 static float z0;
 int age=frame-start_frame;
 if(state==4&&age==0){
  SH(V_D_80362698+12,0);SH(V_D_80362698+14,6);
  SH(V_D_80362698+16,0);SH(V_D_80362698+18,0);
 }
 if(state!=5){if(frame+1==limit)exit(22);return;}
 uint32_t bm=W(V_D_80367704);
 buttons=0;
 if(age==5){
  const float pos[]={110.f,388.f,37.f};
  for(int i=0;i<3;i++){
   uint32_t v;memcpy(&v,pos+i,4);SW(bm+0x40+4*i,v);SW(bm+0x400+4*i,v);
   SW(bm+0x218+4*i,0);SW(bm+0x200+4*i,0);
  }
 }
 float z=guest_float(bm+0x48),power=guest_float(bm+0x2d0);
 if(frame+1==limit)exit(22);
 if(start<0){
  if(age%60==0)printf("Ground %d z %.2f AGL %.2f standing %d state %d speed %.2f\n",age,z,guest_float(bm+0x16c),B(bm+0x105),B(bm+0x104),guest_float(bm+0x224));
  settled=B(bm+0x105)&&guest_float(bm+0x224)<.05f?settled+1:0;
  if(settled<60)return;
  z0=z;start=age;
  const int rates[]={3,4,5,6,8};
  for(int i=0;i<5;i++){
   pid_t child=fork();
   if(child<0)exit(22);
   if(!child){rate=rates[i];break;}
   int status=0;if(waitpid(child,&status,0)!=child||status)exit(23);
  }
  if(!rate)exit(0);
 }
 int t=age-start;
 if(off<0&&!B(bm+0x105))off=t;
 if(at_cap<0&&power>=3.799f)at_cap=t;
 int duration=rate==6?420:180;
 buttons=t<duration&&t*rate%60<rate?0x8000:0;
 if(t==120||t==180||t==240||t==360||t==420){
  printf("From standing %d/s time %.1f lift %.3f cap_frame %d height %.2f vz %.2f power %.3f\n",rate,t/60.,off/60.,at_cap,z-z0,guest_float(bm+0x220),power);
 }
 if(t==120){
  // First airborne frame for 3, 4, 5, 6 and 8 Hz before launch tuning.
  int expected=rate==3?101:rate==4?61:rate==5?49:rate==6?41:31;
  check(off==expected,"Birdman standing takeoff timing");
  if(rate==5)check(z-z0>7.f&&z-z0<8.f,"Birdman initial climb");
 }
 if(t==180)check(z-z0>5.f&&power<=3.8f,"Birdman sustained climb");
 if(rate==6&&t==420){
  float climb=guest_float(bm+0x220);
  check(climb>21.f&&climb<23.f&&at_cap>0,"Birdman full-power climb");
 }
 if(t==duration+60)exit(B(bm+0x105)?22:0);
}
// Compare an airborne start at two simulation rates. Tap every 200 ms
// for three seconds, then hold A for one second without re-pressing.
static int bird_hz;
static void check_bird(int state){
 int age=frame-start_frame;
 if(state==4&&age==0){
  SH(V_D_80362698+12,0);SH(V_D_80362698+14,6);
  SH(V_D_80362698+16,0);SH(V_D_80362698+18,2);
  SW(V_gGfxFrameTimeFixed,bird_hz==20?0x3d4ccccdu:0x3c888889u);
 }
 if(state!=5){if(frame+1==limit)exit(21);return;}
 uint32_t bm=W(V_D_80367704);
 int step=bird_hz/5, t=age-bird_hz;
 static float peak,prior;
 static int taps;
 float power=guest_float(bm+0x2d0);
 if(t>=0){
  if(power>peak)peak=power;
  if(power>prior+.11f)taps++;
  if(t%bird_hz==0||t==1||t==2||t==step*5+1){
   printf("Bird %d Hz t=%.3f dt=%.5f power=%.5f max=%.5f taps=%d altitude=%.3f grounded=%d\n",
          bird_hz,t/(double)bird_hz,guest_float(V_D_8034F854),power,peak,taps,guest_float(bm+0x48),B(bm+0x105));
  }
 }
 prior=power;
 buttons=t>=0&&(t<3*bird_hz?t%step==0:1)?0x8000:0;
 if(t==1)check(fabsf(power-.55f)<.0001f,"Birdman single tap");
 if(t==3*bird_hz){
  check(taps==15&&fabsf(power-3.523f)<.01f&&peak==3.8f,"Birdman repeated taps");
  uint32_t obj=V_D_80263780+W(V_D_80350470)*0x40;
  check(H(obj)==0x13d&&H(obj+2)<300,"Birdman shadow volume");
  uint32_t m=V_D_80265080+H(obj+2)*64;
  float sx=guest_float(m+16),sy=guest_float(m+20);
  float fx=guest_float(bm+32),fy=guest_float(bm+36);
  float match=(sx*fx+sy*fy)/(hypotf(sx,sy)*hypotf(fx,fy));
  printf("Birdman shadow heading dot %.5f\n",match);
  check(match>.98f,"Birdman shadow heading");
 }
 if(t==4*bird_hz){
  check(taps==16&&power<2.4f&&power>2.3f,"Birdman held button");
  exit(0);
 }
 if(frame+1==limit)exit(21);
}
// Feed only the Class A mountain recording's stick packets back through
// a simulated round pad. The game owns the pilot pose, terrain and rings.
// No PPOS data is applied, and no playback/demo flag is set.
static uint32_t qa_word(const uint8_t *p){
 uint32_t u;memcpy(&u,p,4);return __builtin_bswap32(u);
}
static float qa_float(const uint8_t *p){
 uint32_t u=qa_word(p);float x;memcpy(&x,&u,4);return x;
}
static void test_mountain(int state,int lark){
 enum { BEGIN=0x3ae7e4 };
 static const uint8_t *next,*end;
 static float x,y,diagonal;
 static int bank,pull;
 int age=frame-start_frame;
 if(frame+1==limit)exit(29);
 if(state==4&&!age){
  const uint8_t *data=rom+BEGIN;
  if(memcmp(data+8,"PDAT",4)||qa_word(data+4)!=0x6c20||qa_word(data+32)!=1||qa_word(data+36)!=2)exit(29);
  next=data+12;end=data+8+qa_word(data+4);
  SH(V_D_80362698+12,lark?0:2);SH(V_D_80362698+14,0);
  SH(V_D_80362698+16,1);SH(V_D_80362698+18,1);
 }
 if(state!=5)return;
 uint32_t hg=W(V_D_803676F0);
 if(!live_glider()||!next||B(hg+0x8c)>1){printf("Descent interrupted at %d\n",age);exit(29);}
 // The old terrain sample displaced the flat shadow by 45 m at this ridge.
 // Check both sides of the drop and the return before the turn to the coast.
 if(!lark&&(age==1066||age==1067||age==1078||age==1079)){
  uint32_t slot=W(V_D_80350470);
  check(slot<100,"downhill shadow slot");
  uint32_t obj=V_D_80263780+slot*64;
  check(H(obj)==0x112&&H(obj+2)<300,"downhill shadow volume");
  uint32_t pos=V_D_80265080+H(obj+2)*64+48;
  check(W(pos)==W(hg+0x40)&&W(pos+4)==W(hg+0x44),"downhill shadow origin");
 }
 float time=age/60.f;
 if(guest_float(0x80368304)==0&&!pull)pull=age;
 if(guest_float(0x80368308)==1&&!bank)bank=age;
 if(!(age%60)||age==1110||age==1170){
  int cleared=0;
  for(int i=0;i<13;i++)cleared+=!!B(V_gRings+460*i+0x1b4);
  printf("Downhill %.2f controls %.3f %.3f xyz %.1f %.1f %.1f speed %.2f vz %.2f rings %d bank %d pull %d\n",
   time,guest_float(hg+0x60),guest_float(hg+0x64),guest_float(hg+0x40),guest_float(hg+0x44),guest_float(hg+0x48),
   guest_float(hg+0x1b0),guest_float(hg+0x1ac),cleared,bank,pull);
  if(age==(lark?1440:1320))exit(bank>960&&pull>960&&cleared>=(lark?13:10)&&guest_float(hg+0x40)>500&&guest_float(hg+0x48)>30?0:29);
 }
 if(lark){
  // Separate round-pad trace for Lark. Each step is an exclusive frame
  // limit and a pair of physical axes in [-127,127], positive Y up.
  static const int steps[][3]={
   {60,0,0},{123,78,52},{450,0,90},{510,-82,91},{600,0,90},
   {894,0,58},{975,0,-63},{1107,0,-26},{1188,-89,-89},
   {1284,79,-40},{1441,0,0}
  };
  for(unsigned i=0;i<sizeof steps/sizeof steps[0];i++){
   if(age>=steps[i][0])continue;
   Input in={0};
   n64_axes(steps[i][1]/127.f,-steps[i][2]/127.f,&diagonal,&in.x,&in.y);
   map_input(in);return;
  }
  exit(29);
 }
 while(end-next>=8){
  unsigned len=qa_word(next+4);
  if(len>(unsigned)(end-next-8))exit(29);
  if(!memcmp(next,"RPKT",4)&&len==16){
   if(qa_float(next+8)>time)break;
   x=qa_float(next+12);y=qa_float(next+16);
   if(qa_word(next+20))exit(29);
  }
  next+=8+len;
 }
 // Undo the cartridge's recorded controller normalization. Convert to
 // normalized pad travel, clamping radius at the physical stick's rim.
 float a=x==0?0:x*61+copysignf(7,x), b=y==0?0:y*63+copysignf(7,y);
 float radius=fmaxf(hypotf(a,b),97.580736f*127/125);
 Input in={0};
 n64_axes(a/radius,-b/radius,&diagonal,&in.x,&in.y);map_input(in);
}
// Route simulated pad motion through the same mode selection as evdev.
// Check the signed counts and the values the US game reads after its dead zone.
static void test_gate(int state){
 static int event=-1;
 static Pad pad;
 if(frame+1==limit)exit(30);
 if(state==4&&event<0){
  if(use_n64_gate())exit(30);
  for(int v=0;v<7;v++){
   pid_t p=fork();if(p<0)exit(30);
   if(!p){
    event=v;
    SH(V_D_80362698+12,0);SH(V_D_80362698+14,v);
    SH(V_D_80362698+16,0);SH(V_D_80362698+18,0);return;
   }
   int status=0;
   if(waitpid(p,&status,0)!=p||status){printf("Gate error vehicle %d status %d\n",v,status);exit(30);}
  }
  puts("All seven live event stick checks passed");exit(0);
 }
 if(state!=5||event<0)return;
 int age=frame-start_frame;
 if(!use_n64_gate()||H(V_D_80362698+14)!=event)exit(30);
 if(age==0){
  uint32_t dt=W(V_gGfxFrameTimeFixed);
  SW(V_gGfxFrameTimeFixed,0x358637bdu);if(use_n64_gate())exit(30);
  SW(V_gGfxFrameTimeFixed,0x3727c5acu);if(use_n64_gate())exit(30);
  SW(V_gGfxFrameTimeFixed,dt);
  SB(V_D_80362698+0xa4,1);if(use_n64_gate())exit(30);SB(V_D_80362698+0xa4,0);
 }
 // Each sample lasts four frames. Repeat under the canopy in Sky Diving.
 static const int test[][4]={
  {0,0,0,0},{2,-2,0,0},{64,0,50,0},{127,0,85,0},{0,127,0,85},
  {89,89,69,69},{-89,89,-69,69},{-89,-89,-69,-69},{89,-89,69,-69},
  {-127,0,-85,0},{0,-127,0,-85},{0,0,0,0}
 };
 int span=4*(sizeof test/sizeof test[0]);
 if(age>0&&age%4==0){
  const int *prev=test[((age-1)%span)/4];
  int a=prev[2],b=prev[3];
  float x=a==0?0:copysignf(fminf(abs(a)-7,61)/61.f,a);
  float y=b==0?0:copysignf(fminf(abs(b)-7,63)/63.f,b);
  if(stick_x!=a||stick_y!=b||fabsf(guest_float(V_gControllerInfo+4)-x)>.0001f||
     fabsf(guest_float(V_gControllerInfo+8)-y)>.0001f){
   printf("Gate mismatch %d at %d counts %d %d guest %.4f %.4f\n",event,age,stick_x,stick_y,guest_float(V_gControllerInfo+4),guest_float(V_gControllerInfo+8));exit(30);
  }
 }
 if(age==span*(event==4?2:1)){
  if(event==4&&B(W(V_D_80367700)+0x70)!=1)exit(30);
  printf("Stick event %d passed %d samples\n",event,age/4);exit(0);
 }
 const int *a=test[(age%span)/4];
 pad.raw_axis[0]=a[0]/127.f;pad.raw_axis[1]=-a[1]/127.f;
 Input in={0};
 left_stick(&pad,&in.x,&in.y);
 if(event==4&&age==span-8)SW(W(V_D_80367700)+0x48,0xbf800000);
 if(event==4&&age==span-4)in.held=K_B;
 map_input(in);
}
// Exercise each aircraft in a separate process from the same setup.
static int control_test,control_vehicle=-1,control_hz;
static void test_control(int state){
 if(control_test==4){test_gate(state);return;}
 if(control_test>=2){test_mountain(state,control_test==3);return;}
 if(frame+1==limit)exit(28);
 if(state==4&&control_vehicle<0){
  for(int v=0;v<=2;v+=2)for(int hz=20;hz<=60;hz+=40){
   pid_t p=fork();if(p<0)exit(28);
   if(!p){
    control_vehicle=v;control_hz=hz;
    SH(V_D_80362698+12,0);SH(V_D_80362698+14,v);
    SH(V_D_80362698+16,0);SH(V_D_80362698+18,0);
    float dt=1.f/hz;uint32_t bits;memcpy(&bits,&dt,4);SW(V_gGfxFrameTimeFixed,bits);
    return;
   }
   int status=0;
   if(waitpid(p,&status,0)!=p||status){printf("Control error %d at %d: %d\n",v,hz,status);exit(28);}
  }
  puts("Completed control audit");exit(0);
 }
 if(state!=5||control_vehicle<0)return;
 int age=frame-start_frame,hz=control_hz,v=control_vehicle;
 uint32_t d=W(v?V_D_803676F4:V_D_803676F0),axis=d+(v?0x9c:0x60);
 if(v&&age<13*hz){
  // Take off under power before applying the test sequence.
  map_input((Input){.held=K_A,.y=age>=8*hz&&age<11*hz?.7f:0});return;
 }
 if(v)age-=13*hz;
 float time=age/(float)hz;
 float yaw=atan2f(guest_float(d+0x20),guest_float(d+0x24))*57.29578f;
 float bank=atan2f(guest_float(d+0x18),guest_float(d+0x38))*57.29578f;
 float pitch=asinf(clamp(guest_float(d+0x28),-1,1))*57.29578f;
 if(!(age%hz)){
  printf("Pad %d %d %.3f dt %.5f raw %d %d guest %.5f %.5f ctrl %.5f %.5f angles %.3f %.3f %.3f z %.2f speed %.2f mode %d\n",
   v,hz,time,guest_float(V_D_8034F854),stick_x,stick_y,guest_float(V_gControllerInfo+4),guest_float(V_gControllerInfo+8),guest_float(axis),guest_float(axis+4),
   yaw,bank,pitch,guest_float(d+0x48),guest_float(d+(v?0x194:0x1b0)),B(d+0xc0));
 }
 if(age>0&&fabsf(guest_float(V_D_8034F854)*hz-1.f)>.0001f)exit(28);
 if(age==hz*3&&(stick_x!=50||stick_y!=50||fabsf(guest_float(V_gControllerInfo+4)-43.f/61.f)>.0001f||
    fabsf(guest_float(V_gControllerInfo+8)-43.f/63.f)>.0001f))exit(28);
 if(age==hz*4&&(stick_x!=85||guest_float(V_gControllerInfo+4)!=1.f||guest_float(axis)<.96f))exit(28);
 // Compare the actual game HUD anchor in the chase and cockpit cameras.
 if(v&&(age==hz*6||age==hz*7)){
  uint32_t cam=W(d+0x58);
  int view=age==hz*7;
  float y=115-(int)guest_float(d+0x64),out=roundf(canvas_y(y));
  printf("Gyro HUD %d Hz view %d source %.0f output %.0f\n",hz,B(cam+1),y,out);
  check(B(d+0x5e)&&B(cam+1)==view&&y==140&&out==(screen_height()==768?470:screen_height()==720?440:294),"Gyrocopter camera HUD");
 }
 if(age==hz*7)exit(fabsf(guest_float(axis))<.025f&&guest_float(d+0x48)>30?0:28);
 float x=time<1?0:time<2?.25f:time<3?.5f:time<4?1.f:time<5?0:time<6?-.5f:0;
 float y=time<1?0:time<2?-.25f:time<3?-.5f:time<4?0:time<5?.25f:0;
 static float diagonal;
 Input in={.held=v?K_A:0};
 if(v&&age>=hz*5)in.held|=K_OUT;
 if(v&&age==hz*6)in.held|=K_IN;
 n64_axes(x,y,&diagonal,&in.x,&in.y);
 map_input(in);
}
// Enter each event from the same level setup. Compare the neutral and
// moving-stick runs with identical view toggles and parachute release.
static int view_test,view_vehicle,view_moving;
static void test_views(int state){
 static const uint32_t vehicle_slot[]={0,V_D_803676F8,V_D_803676F4,V_D_803676FC,V_D_80367700,V_D_80367708,V_D_80367704};
 static const int camera_at[]={0,0x50,0x58,0xb0,0x50,0x18,0xd4};
 static const int angles_at[]={0,0x88,0xb8,0xcc,0x68,0x3c,0xec};
 static unsigned path=2166136261u,view=2166136261u;
 static int result_fd;
 if(frame+1==limit)exit(24);
 if(state==4&&!view_vehicle){
  for(int v=1;v<=6;v++){
   unsigned results[2][2];
   for(int m=0;m<=1;m++){
    int f[2];if(pipe(f))exit(24);
    pid_t p=fork();if(p<0)exit(24);
    if(!p){
     close(f[0]);result_fd=f[1];view_vehicle=v;view_moving=m;
     SH(V_D_80362698+12,0);SH(V_D_80362698+14,v);
     SH(V_D_80362698+16,0);SH(V_D_80362698+18,0);return;
    }
    close(f[1]);
    int status=0;
    if(waitpid(p,&status,0)!=p||status||read(f[0],results[m],sizeof results[m])!=sizeof results[m]){
     printf("View error vehicle %d motion %d status %d\n",v,m,status);exit(25);
    }
    close(f[0]);
   }
   printf("View %d path %08x %08x camera %08x %08x\n",v,results[0][0],results[1][0],results[0][1],results[1][1]);
   check(results[0][0]==results[1][0],"look changed player path");
   check(results[0][1]!=results[1][1],"camera did not turn");
  }
  puts("Completed view suite");exit(0);
 }
 if(state!=5||!view_vehicle)return;
 int age=frame-start_frame,v=view_vehicle;
 uint32_t data=W(vehicle_slot[v]),cam=W(data+camera_at[v]),pose=data+(v==5?0xf4:v==3?0x44:0x40);
 float x=guest_float(data+angles_at[v]),y=guest_float(data+angles_at[v]+4);
 for(int i=0;i<12;i++)path=(path^B(pose+i))*16777619u;
 for(int i=0;i<64;i++)view=(view^B(cam+0x108+i))*16777619u;
 // Cross the freefall boundary, then use the original B-button release.
 if(v==4&&age==14)SW(data+0x48,0xbf800000);
 if(view_moving&&(age==14||age==70||age==130||age==190||age==250)){
  float range=v==1?2.f:1.5707963f;
  check(x==guest_float(cam+0x78)&&y==guest_float(cam+0x7c),"view angle transfer");
  if(age==14&&v==4)check(!x&&!y&&!B(data+0x70),"freefall camera lock");
  if(age==70)check(fabsf(x+.5f*range)<.001f&&!y,"half travel");
  if(age==130){
   if(v==3)check(!x&&!y&&B(V_D_8034E9F4),"cannon sight");
   else{
    float yy=v==1?0.f:v==4?.55536f:1.11072f;
    check(fabsf(x-.707107f*range)<.001f&&fabsf(y-yy)<.001f,"view diagonal");
   }
  }
  if(age==190)check(!x&&!y,"view recenter");
  if(age==250)check(x<-.095f&&x>-.105f&&!y,"Gyrocopter sight range");
  printf("Check %d frame %d %.4f %.4f camera %.4f %.4f mode %u %u\n",v,age,x,y,guest_float(cam+0x78),guest_float(cam+0x7c),B(cam+1),v==4?B(data+0x70):0);
 }
 if(age==(v==2?250:190)){
  unsigned result[]={path,view};exit(write(result_fd,result,sizeof result)==sizeof result?0:26);
 }
 Input in={0};
 if(view_moving){
  if(age<10)look_vector(&in,.08f,0);
  else if(age<70)look_vector(&in,.54f,0);
  else if(age<130)look_vector(&in,-1,-1);
 }
 if(age==70)in.held=K_IN;
 if(v==4&&age==18)in.held=K_B;
 if(v==2&&age>=190){
  in.held=K_OUT;
  if(view_moving)look_vector(&in,.6f,0);
 }
 map_input(in);
}
static int look_test,clock_samples,clock_prior;
void check_display_clock(uint32_t text){
 if(!look_test||last!=5||frame-start_frame<5)return;
 uint32_t hg=W(V_D_803676F0);
 int ms=(int)(1000.f*guest_float(hg+8)),cs=ms/10;
 char expected[32];
 snprintf(expected,sizeof expected,"%02d'%02d\"%02d",cs/6000,(cs/100)%60,cs%100);
 if(memcmp(PTR(text),expected,8)){
  printf("Clock frame %d got %.8s expected %s\n",frame,PTR(text),expected);exit(16);
 }
 if(clock_samples)check(cs-clock_prior==1||cs-clock_prior==2,"stopwatch repeated or skipped");
 clock_samples++;clock_prior=cs;
}
static void check_look(int state){
 static unsigned path=2166136261u;
 if(state!=5){if(frame+1==limit)exit(17);return;}
 int age=frame-start_frame;
 uint32_t hg=W(V_D_803676F0),cam=W(hg+0x50);
 float yaw=guest_float(hg+0x68),pitch=guest_float(hg+0x6c);
 for(int j=0;j<64;j++)path=(path^B(hg+16+j))*16777619u;
 if(age==10||age==11||age==70||age==130||age==190){
  printf("Look %d yaw %.5f pitch %.5f camera %.5f %.5f\n",age,yaw,pitch,guest_float(cam+0x78),guest_float(cam+0x7c));
  check(W(hg+0x68)==W(cam+0x78)&&W(hg+0x6c)==W(cam+0x7c),"camera angles");
  if(age==10||age==190||look_test==2)check(!yaw&&!pitch,"stick center");
  else if(age==11)check(yaw<0&&yaw>-.1f&&!pitch,"look interpolation");
  else if(age==70)check(fabsf(yaw+.5f)<.001f&&!pitch,"half travel");
  else if(age==130)check(fabsf(yaw-.707107f)<.001f&&fabsf(pitch-.707107f)<.001f,"diagonal");
 }
 if(age==190){
  printf("Path %08x, %d successive stopwatch strings verified\n",path,clock_samples);
  exit(clock_samples==186?0:18);
 }
 Input in={0};
 if(look_test==1){
  if(age<10)look_vector(&in,.08f,0);
  else if(age<70)look_vector(&in,.54f,0);
  else if(age<130)look_vector(&in,-1,-1);
 }
 if(age==70)in.held=K_IN;
 map_input(in);
}
static void replay_report(void){
 float lo=1e6f,hi=0;
 int n=0;
 for(int i=0;i<200;i++){
  float t=guest_float(V_D_8035C238+76*i);
  if(t>=1e6f)continue;
  if(lo>t)lo=t;
  if(hi<t)hi=t;
  n++;
 }
 printf("Recorder %d samples %.3f..%.3f span %.3f\n",n,lo,hi,hi-lo);
}
// Exercise the results menus and a second level load without storing any score.
static void check_run_assets(void){
 static uint32_t first;
 uint32_t h=2166136261u;int n=0;
 for(int i=0;i<500;i++){
  uint32_t p=W(V_D_802B6E30+i*4);
  if(!p)continue;
  n++;
  for(int j=0;j<64;j++)h=(h^B(p+j))*16777619u;
 }
 uint32_t bank=W(V_gAudioSXBank);
 for(int i=0;i<120;i++){
  uint32_t inst=W(bank+12+4*i);
  if(inst<0x80000400u||inst>=0x800417dcu)fault(inst);
  h=(h^W(inst+16))*16777619u;
 }
 printf("Checked %d texture prefixes, 120 instruments hash %08x end %08x\n",n,h,W(V_D_802B892C));
 if(first&&h!=first)exit(9);
 first=h;
}
static int briefing_fades,quit_fades,starts_with_cue,retries_with_cue;
static void check_scene_fade(int state,uint32_t dl,unsigned count){
 int alpha=scene_opacity(dl,count);
 if((state==2||state==5)&&count==25&&W(dl+17*8)==0x04300040)
  check(alpha>=0,"fade missing its last picture");
 if(alpha<0)return;
 check(scene_list&&scene_state==state&&fade_steps<=15,"invalid fade picture");
 if(fade_steps==1)check(alpha==0&&scene_list!=dl,"first fade picture");
 if(count==12){
  check(alpha==255&&fade_steps==15,"incomplete fade to black");
  if(state==2)briefing_fades++;
  if(state==5)quit_fades++;
  printf("Verified %d fade steps for state %d at %d\n",fade_steps,state,frame);
 }
}
static void retry_input(int state,uint32_t dl){
 int age=frame-start_frame;
 static int done,playing,previous;
 if(state==4&&age==0){
  SH(V_D_80362698+12,0);SH(V_D_80362698+14,2);
  SH(V_D_80362698+16,0);SH(V_D_80362698+18,0);
 }
 if(state==5){
  buttons=0;
  if(age==0){
   visits++;
   check(finished_cues==visits,"missing pre-fade start sound");
   for(int i=0;i<16;i++)check(!(effects[i].enabled&&effects[i].program==TEST_START_FX),"start sound leaked into flight");
  }
  if(age==65){
   printf("Run %d shadow %u map %d\n",visits,W(V_D_8035046C),H(V_D_80362698+4));
   check_run_assets();
   if(limit){
    char name[70];snprintf(name,sizeof name,"/tmp/gyro-%d.dl",visits);
    FILE *f=fopen(name,"w");if(f){trace_list(f,dl,0);fclose(f);}
   }
  }
  if(age==(visits==1?1380:271))SB(V_D_80362698+12+0x7c,5);
  if(visits>=3){
   // Pause, move up once to Quit and return through the briefing screens.
   if(age==91)buttons=0x1000;
   if(age==136)stick_y=76;
   if(age==141)stick_y=0;
   if(age==200)buttons=0x8000;
  }
 }
 if(visits==3&&state==2){
  // Start again from the map after Quit. Hold the button through the cue.
  buttons=age>=65?0x1000:0;
 }
 if(visits>=4&&state!=5&&state!=6){
  static int fx;
  if(!age){fx=triggers;audio_peak=0;qa_effect_peak=0;}
  buttons=age%90==64?0x4000:0;
  if(age==63)printf("Post-retry menu %d peak %u effects %d\n",state,audio_peak,triggers);
  if(state==11&&age>=90){
   check(starts_with_cue==2&&retries_with_cue==2,"two Starts and two Retries must fade with the cue");
   check(briefing_fades==1&&quit_fades==2,"expected original Back and Quit fades only");
   printf("Retry completed, effects %d -> %d mix peak %u effect peak %.1f\n",fx,triggers,audio_peak,qa_effect_peak);
   exit(audio_peak&&triggers>fx&&qa_effect_peak>0?0:7);
  }
  if(state==11){buttons=0;stick_x=age>=62&&age<66?-68:age>=73&&age<77?68:0;}
 }
 if(state==6){
  int mode=B(V_D_8035AF64);
  if(!age){replay_report();done=0;playing=-1;previous=0;}
  buttons=0;
  if(mode!=previous){
   printf("Replay state %d age %d t %.3f\n",mode,age,guest_float(V_D_8035AF68));
   if(mode==3)playing=age;
   if(mode==4&&playing>=0){printf("Playback %d frames\n",age-playing);done=age;playing=-1;}
   previous=mode;
  }
  if(!done&&age==365)buttons=0x8000;
  if(done){
   if(age==done+75)stick_y=-76;
   if(age==done+79)stick_y=0;
   if(age>=done+100&&(age-done-100)%90==0)buttons=0x8000;
  }
  if(age%180==0)printf("Menu cursor %d age %d\n",W(0x8036be10),age);
 }
}
static void suite(void){
 int n=0,fail=0;
 for(int i=0;i<8*5*7;i++){
  int task=B(0x803798e0+12*i+8),pilot=task%6;
  if(task==255)continue;
  if(task>60)fault(0x803798e0);
  int cls=i/35,test=i/7%5,event=i%7;
  n++;
  printf("Testing %d class %d vehicle %d test %d pilot %d\n",task,cls,event,test,pilot);
  pid_t p=fork();
  if(p<0)exit(2);
  if(!p){
   alarm(6);child_id=task;
   SH(V_D_80362698+12,pilot);SH(V_D_80362698+14,event);
   SH(V_D_80362698+16,cls);SH(V_D_80362698+18,test);
   limit=frame+100;
   return;
  }
  int status=0;if(waitpid(p,&status,0)!=p||status!=0){fail++;printf("FAILED %d status %d\n",task,status);}
 }
 printf("Suite ran %d indexed missions, %d failures\n",n,fail);exit(!n||fail?1:0);
}
