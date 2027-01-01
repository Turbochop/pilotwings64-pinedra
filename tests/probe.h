/* Separate test instrument. Only the EEPROM test can write fixture.eep. */
#include <sys/resource.h>
static unsigned high_water,level_peak,level_calls,resets;
static int flight,profile_all;
static double entered,submitted,swapping;
static unsigned char omitted[1900];

static long resident(void){
 struct rusage usage;
 return getrusage(RUSAGE_SELF,&usage)?-1:usage.ru_maxrss;
}
static void arena(uint32_t end,int reset){
 unsigned used=end-0x80400000u;
 if(used>0x400000u)fault(end);
 if(reset){
  printf("Arena %d %u %u %u %u %u %ld\n",frame,++resets,level_calls,used,level_peak,high_water,resident());
  level_calls=level_peak=0;
 }else{
  level_calls++;
  if(used>level_peak)level_peak=used;
  if(used>high_water)high_water=used;
 }
}

#if COUNT_EXCHANGE
static int guest_span(uint32_t,uint32_t);
#endif
static int unit(void){
#if COUNT_EXCHANGE
 if(!guest_span(0x807fffff,1)||!guest_span(0xa0000400,8)||guest_span(0x807fffff,2)||
    guest_span(0x80800000,1)||guest_span(0x90000400,1)||guest_span(0x80000400,0xffffffff))return 10;
 for(int i=0;i<32;i++)r[i]=i*33;
 r[4]=0x10203040u;
 uint32_t before[32];memcpy(before,r,sizeof before);
 ticks=0xffffff80u;
 indirect(0x80231a10u);
 if(r[2]!=72u||ticks!=UINT64_C(0x110203040))return 11;
 before[2]=72;
 if(memcmp(before,r,sizeof before))return 12;
 r[4]=0;indirect(0x80231a10u);
 if(r[2]!=0x10203108u||ticks!=UINT64_C(0x100000000))return 13;
 bridge(V_osGetCount);
 if(r[2]!=200)return 14;
 puts("Count exchange, wrap, delay slot, preserved registers and OS read passed");
#endif
 return 0;
}

typedef struct {
 double end,start,draw,swap;
 int state,tri,uploads;
 unsigned audio,peak;
} Metric;
static Metric metrics[1900];
// Compare the exact guest flight path separately from presentation time.
// Buffer observations until the measured run is over.
static struct {uint32_t x,y,z,far_x,far_z;} path_samples[1900];
static void capture(double begin,double end,int state){
 if(frame>=1900)exit(78);
 metrics[frame]=(Metric){end,begin,submitted,swapping,state,total_tri,uploads,frames_audio,high_water};
}
static unsigned list_counts[1900];
static void sample_path(int state){
 if(frame>=1900)exit(78);
 list_counts[frame]=W(V_gGfxElementCount);
 if(state==5&&H(V_D_80362698+14)==0){
  uint32_t hg=W(V_D_803676F0);
  path_samples[frame].x=W(hg+0x40);path_samples[frame].y=W(hg+0x44);path_samples[frame].z=W(hg+0x48);
  path_samples[frame].far_x=W(V_D_80261730+0x208);path_samples[frame].far_z=W(V_D_80261730+0x210);
 }
}
static void finish_profile(void){
 if(device)SDL_CloseAudioDevice(device);
 unsigned err=glGetError();
 pnd_gl_close();
 printf("Profile %d %ld %d %x\n",frame,resident(),missed_ops,err);
 for(int i=1;i<=frame;i++){
  Metric *a=metrics+i;
  if(!a->end||!a[-1].end)continue;
  printf("P %d %d %.4f %.4f %.4f %.4f %.4f %d %d %u %u\n",i,a->state,
         (a->end-a[-1].end)*1e3,(a->start-a[-1].end)*1e3,(a->draw-a->start)*1e3,
         (a->swap-a->draw)*1e3,(a->end-a->swap)*1e3,a->tri,a->uploads,a->audio,a->peak);
 }
 for(int i=0;i<=frame;i++){
  Metric *m=metrics+i;
  if(omitted[i])printf("Omitted %d\n",i);
  printf("Render %d %d %.7f %u %d %.5f %.5f\n",i,m->state,m->end,list_counts[i],m->tri,
         (m->swap-m->draw)*1e3,(m->end-m->swap)*1e3);
 }
 for(int i=1;i<=frame;i++)if(path_samples[i].far_x)
  printf("Path %d %08x %08x %08x %08x %08x\n",i,path_samples[i].x,path_samples[i].y,
         path_samples[i].z,path_samples[i].far_x,path_samples[i].far_z);
 exit(err||missed_ops?79:0);
}

static void fixture_init(const char *option){
 fixture_mode=!strcmp(option,"writefixture")?1:!strcmp(option,"readfixture")?2:
              !strcmp(option,"copied")?3:!strcmp(option,"cursor")?4:0;
#if __has_include("aspect.h")
 if(!strcmp(option,"layout"))fixture_mode=5;
#ifdef PW64_DEMO_FADE_TEST
 if(!strcmp(option,"demofade"))fixture_mode=6;
 if(!strcmp(option,"viewfade"))fixture_mode=7;
#endif
#endif
 if(fixture_mode==1&&access("fixture.eep",F_OK)==0)exit(40);
 if(fixture_mode==2||fixture_mode==3){
  FILE *f=fopen("fixture.eep","rb");
  if(!f||fread(save,1,sizeof save,f)!=sizeof save||fgetc(f)!=EOF)exit(41);
  fclose(f);
 }
}
static void fixture(int state,int age){
 if(frame+1==limit)exit(42);
#if __has_include("aspect.h")
#ifdef PW64_DEMO_FADE_TEST
 if(fixture_mode==6||fixture_mode==7){
  static unsigned seen;
  static int playing,steps;
  int view=fixture_mode==7;
  if(!view)buttons=0;
  if(playing&&state!=5){
   check(state==(view?2:0)&&steps==15,"demo exit or fade length");
   printf("Demo exit verified mask %02x, destination %d, steps %d\n",seen,state,steps);
   if(view||seen==63)exit(0);
   playing=steps=0;
  }
  if(view&&state==2){
   stick_x=(age==60||age==80)?76:age==145?-76:0;
   buttons=(age==110||age==175)?0x8000:0;
  }
  if(state==5){
   if(!playing){
    unsigned pilot=H(V_D_80362698+12);
    check(pilot<6&&B(V_D_80362698+0xa4),"expected demo");
    seen|=1u<<pilot;
    playing=1;
   }
   unsigned dl=V_gGfxDisplayListBase+H(V_gGfxFbIndex)*4200*8;
   int opacity=scene_opacity(dl,W(V_gGfxElementCount));
   if(opacity>=0){
    check(steps<15&&opacity==(steps<12?17*steps:255),"demo fade opacity");
    steps++;
   }else check(!steps,"interrupted demo fade");
  }
  return;
 }
#endif
 if(fixture_mode==5){
  // Task 6, Gyrocopter in the snow. Measure the guest's culling plane
  // and actual projected particles without touching a display or save.
  if(state==4){
   SH(V_D_80362698+12,0);SH(V_D_80362698+14,2);
   SH(V_D_80362698+16,3);SH(V_D_80362698+18,0);
   SW(V_gGfxFrameTimeFixed,0x3c888889);
  }
  if(state!=5)return;
  static unsigned bottom,sides,seen;
  if(age==310){
   unsigned cam=V_D_80261730;
   float x=guest_float(cam+0x208),z=guest_float(cam+0x210);
   float ratio=(float)(GAME_RIGHT-GAME_LEFT)/(GAME_TOP-GAME_BOTTOM)*(wide?4.f/3.f:1.f);
   if(fabsf(x+ratio*z)>.02f||fabsf(z+875.f)>.01f||W(0x80249230)!=0x8033ff30)exit(47);
   printf("Layout %d far corner %.3f %.3f\n",screen_height(),x,z);
   char path[48];snprintf(path,sizeof path,"snow-%s%d.ram",anamorphic?"wide-":"",screen_height());
   FILE *f=fopen(path,"wb");
   if(!f||fwrite(ram,1,sizeof ram,f)!=sizeof ram||
      (wide&&fwrite(anchors,1,sizeof anchors,f)!=sizeof anchors)||
      fwrite(&flakes,1,sizeof flakes,f)!=sizeof flakes||fclose(f))exit(48);
  }
  for(unsigned j=0;j<flakes.count;j++){
   float x=flakes.pos[j][0],y=flakes.pos[j][1];
   if(!(fabsf(x)<=1&&fabsf(y)<=1))exit(49);
   if(y< -1.f+2.f/screen_height())bottom++;
   if(fabsf(x)>.98f)sides++;
   seen++;
  }
  if(age==540){
   printf("Snow %u bottom %u sides %u\n",seen,bottom,sides);
   exit(bottom&&sides?0:50);
  }
  return;
 }
#endif
 if(fixture_mode==4){
  if(state!=2)return;
  buttons=0;stick_x=age==95||age==145?76:0;stick_y=age==195?-76:0;
  if(age==80||age==130||age==180||age==230){
   char path[50];snprintf(path,sizeof path,"cursor%d.ram",age);
   FILE *f=fopen(path,"wb");if(!f||fwrite(ram,1,sizeof ram,f)!=sizeof ram||fclose(f))exit(43);
   if(age==230)exit(0);
  }
  return;
 }
 if(state!=5||age!=20)return;
 uint32_t score=V_D_80364210+0x40+0x2c;
 if(fixture_mode==1){
  /* Synthetic score plus a single identifiable album record. Use the
   * game's own bit-packing, checksums, EEPROM and album serializers. */
  SH(score,87);SW(V_D_80350528,1);
  memset(PTR(V_D_80373060),0,0x70);
  SW(V_D_80373060,0x42f60000);SB(V_D_80373060+0x42,1);SB(V_D_80373060+0x43,4);
  r[4]=0;indirect(V_saveFileWrite);
  printf("Fixture written %u %u %02x%02x\n",H(score),W(V_D_80350528),save[0],save[1]);
  exit(save[0]=='P'&&save[1]=='W'?0:44);
 }
 r[4]=0;indirect(V_saveFileLoad);
 printf("Reloaded file %u score %u photos %u marker %u x %.2f\n",
        r[2],H(score),W(V_D_80350528),B(V_D_80373060+0x43),guest_float(V_D_80373060));
 if(fixture_mode==3)exit(r[2]?0:45);
 exit(r[2]&&H(score)==87&&W(V_D_80350528)==1&&B(V_D_80373060+0x43)==4&&
      guest_float(V_D_80373060)==123.f?0:46);
}
static void observe(int state){
 static int vehicle=-1,hz,pilot;
 int age=frame-start_frame;
 if(!limit){
  sample_path(state);
  if((state==5&&age==899)||frame==1899)finish_profile();
  return;
 }
 if(retry_test&&state==5&&age==65)
  printf("Reload %d %u %u %ld\n",visits,level_calls,high_water,resident());
 if(fixture_mode){fixture(state,age);return;}
 if(!flight)return;
 if(state==4&&vehicle<0){
  for(int v=0;v<7;v++)for(int rate=30;rate<=60;rate+=30){
   pid_t p=fork();if(p<0)exit(71);
   if(!p){
    alarm(90);vehicle=v;hz=rate;pilot=0;
    SH(V_D_80362698+12,pilot);SH(V_D_80362698+14,v);
    SH(V_D_80362698+16,0);SH(V_D_80362698+18,v==6?2:0);
    SW(V_gGfxFrameTimeFixed,hz==60?0x3c888889:0x3d088889);
    return;
   }
   int status;
   if(waitpid(p,&status,0)!=p||status){printf("Trace failed %d %d %d\n",v,rate,status);exit(72);}
  }
  puts("Trace sweep complete");exit(0);
 }
 if(vehicle<0)return;
 if(state==6){printf("Early results %d %d %d\n",vehicle,hz,frame);exit(0);}
 if(state!=5)return;
 static const unsigned slot[]={0,2,1,3,4,6,5},offset[]={16,16,16,20,16,116,16};
 uint32_t data=W(V_D_803676F0+4*slot[vehicle]),m=data+offset[vehicle];
 if(data<0x80000400u||data>0x807ffe00u)fault(data);
 printf("T %d %d %d %d %d %d %d %d %08x %08x %08x %08x %u %u",
    vehicle,hz,age,pilot,H(V_D_80362698+4),buttons,stick_x,stick_y,
    W(0x8024b2c0),W(V_D_8034F854),W(V_D_8035AF68),vehicle==2?W(data+0xd8):0,
    B(V_D_8035AF64),W(V_sLocalWindCount));
 for(int i=0;i<16;i++)printf(" %08x",W(m+i*4));
 printf(" %08x %08x %08x %08x\n",W(V_D_8035FD98),W(V_D_8035C230),W(V_gControllerInfo+4),W(V_gControllerInfo+8));
 if(age==hz*5){replay_report();exit(0);}
 int tick=age*60/hz;
 Input in={0};
 if(vehicle==6){if(tick%12==0)in.held=K_A;}
 else if(vehicle==1||vehicle==2||((vehicle==3||vehicle==5)&&tick<30))in.held=K_A;
 if(tick>=60&&tick<120){in.x=.5f;in.y=-.5f;}
 if(tick>=120&&tick<180){in.x=-.5f;in.y=.5f;}
 if(vehicle==4&&tick==180)in.held=K_B;
 map_input(in);
}

/* Exercise the translated US routines, including wrap, forced final
 * sample, button transitions, playback and recorder reuse. */
static void recorder_step(void){
 r[4]=0x80081000;r[5]=r[4]+64;r[6]=r[4]+68;r[7]=r[4]+72;
 SW(r[29]+16,r[4]+76);
 indirect(V_fdr_802E65AC);
}
static int rings(void){
 for(int v=0;v<=6;v++)for(int hz=30;hz<=60;hz+=30){
  int size=(v==0||v==1||v==4||v==5)?100:200;
  SH(V_D_80362698+14,v);
  fp.s[12]=size*.005f;indirect(V_fdrSetBlen);
  SW(V_D_8034F854,hz==60?0x3c888889:0x3d088889);
  for(int run=0;run<2;run++){
   int duration=run?4:60;
   r[4]=1;indirect(V_fdr_802E68B0);
   for(int i=0;i<16;i++)SW(0x80081000+4*i,i%5?0:0x3f800000);
   SH(0x80081040,1);
   for(int i=0;i<hz*duration;i++){
    SW(0x8008104c,i%hz<hz/2?0:0x8000);
    float pos=i/(float)hz;uint32_t u;memcpy(&u,&pos,4);SW(0x80081030,u);
    if(i+1==hz*duration)indirect(V_fdr_802E66DC);
    recorder_step();
   }
   float lo=1e6f,hi=0;int count=0;
   for(int i=0;i<200;i++){
    float t=guest_float(V_D_8035C238+76*i);
    if(t>=1e6f)continue;
    if(i>=size||t!=guest_float(V_D_8035B5B0+i*16))return 31;
    lo=fminf(lo,t);hi=fmaxf(hi,t);count++;
   }
   if((!run&&count!=size)||fabsf(hi-duration)>.005f||count<2)return 32;
   r[4]=3;indirect(V_fdr_802E68B0);
   int steps=0,edges=0,last_button=-1;
   while(B(V_D_8035AF64)==3&&steps<=hz*duration){
    recorder_step();steps++;
    int key=W(0x8008104c);
    if(key!=last_button){edges++;last_button=key;}
   }
   printf("Ring %d %d %d %d %.6f %.6f %.6f %d %d\n",v,hz,duration,count,lo,hi,hi-lo,steps,edges);
   if(B(V_D_8035AF64)!=4||fabsf(steps/(float)hz-(hi-lo))>1.1f/hz||edges<4)return 33;
  }
 }
 return 0;
}
