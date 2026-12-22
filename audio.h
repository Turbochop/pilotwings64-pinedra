#include <SDL2/SDL_audio.h>
#include <stdatomic.h>
enum { ROM_SIZE=8388608, RATE=48000 };
static unsigned u16(const uint8_t *p){return (p[0]<<8)|p[1];}
static unsigned u32(const uint8_t *p){return u16(p)*65536u+u16(p+2);}
static void check(int ok,const char *what){if(!ok){fprintf(stderr,"Audio: %s\n",what);exit(5);}}
#include "banks.inc"
static SDL_AudioDeviceID device;
typedef struct {
 Stream stream;
 double next;
 int status,pan,program,enabled,repeat,sustain;
 float vol,bend,send;
} Channel;
typedef struct {
 Sample *wave;
 double pos,end;
 float speed,volume,left,right,level,peak,tail,send,decay_mul;
 int age,attack,decay,release,chan,off;
} Note;
typedef struct { Sample *sample;double pos,elapsed;int enabled,program;float vol,pitch,pan,send,gain; } Voice;
// Envelope times are measured in source samples, before pitch resampling.
// The same wave can have different lifetimes on different instruments.
typedef struct { double attack,release,end;int single; } FxEnvelope;
static FxEnvelope fxenv[120];
static Channel channels[16];
static Note keys[32];
static Voice effects[16];
static Sample *fxsample[120];
static float fxvolume[120];
static int voice,allocated[16],track,active;
static float music_vol=.7f,sequence_trim=1.f;
static double tick,rate;
static unsigned division;
static int triggers,seqnotes;
enum { TEST_START_FX=15 };
// The mixer clears enabled at the end of the PCM or its finite envelope.
// Sustained effects and the separate music sequencer never gate a fade.
static int departure_effect(const Voice *v){
 return v->enabled&&v->sample&&v->vol>0&&v->gain>0&&
        (!v->sample->end||fxenv[v->program].end>0);
}
static int goose_test,impact_starts,impact_frame[16];
static int photo_test,aim_starts,shutter_starts;
static float qa_effect_peak;
static _Atomic unsigned frames_audio,audio_peak;
static int valid_prog(unsigned i){return i<100 && u32(rom+BANK+u32(rom+BANK+4)+12+4*i);}
static void audio_assets(void){
 for(int i=0;i<120;i++){
  const uint8_t *inst=instrument(FXBANK,i);
  const uint8_t *s=rom+FXBANK+u32(inst+16);
  fxsample[i]=decode_sample(1,s);fxvolume[i]=s[13]/127.f;
  const uint8_t *env=rom+FXBANK+u32(s);
  int32_t decay=(int32_t)u32(env+4);
  // A looping wave is sustained only when the sound's decay time is -1.
  // Nonlooping effects already terminate at the end of their PCM data.
  if(fxsample[i]->end&&decay>=0){
   FxEnvelope *e=fxenv+i;
   e->attack=u32(env)*.02205;
   e->release=e->attack+decay*.02205;
   e->end=e->release+u32(env+8)*.02205;
   // Bank durations are rounded to 10 ms. Never replay the initial transient
   // to fill the brief release of an effect timed for a single pass.
   e->single=fxsample[i]->begin==0 && fabs(decay*.02205-fxsample[i]->end)<220.5;
  }
 }
 for(int i=0;i<100;i++){
  if(!valid_prog(i))continue;
  const uint8_t *inst=instrument(BANK,i);
  for(int j=0;j<u16(inst+14);j++)decode_sample(0,rom+BANK+u32(inst+16+4*j));
 }
 printf("Decoded %d waves\n",nsamples);
}
static void tempo(double bpm){if(bpm>1&&bpm<800)rate=division*bpm/(60*RATE);}
static void music_start(int n){
 if(n<0||n>=31)return;
 const uint8_t *entry=rom+SEQ+4+n*8,*base=rom+SEQ+u32(entry);
 // Only BGM_SELECT_MENU gets a -1.5 dB trim. Keep game volume automation.
 sequence_trim=n==2?.84139514f:1.f;
 division=u32(base+64);tick=0;tempo(120);
 memset(keys,0,sizeof keys);active=1;
 for(int i=0;i<16;i++){
  uint32_t off=u32(base+i*4);
  Channel *c=&channels[i];
  *c=(Channel){.pan=64,.vol=1,.bend=1,.enabled=!!off};
  if(off){
   c->stream=(Stream){base+off,base+u32(entry+4),NULL,0};
   c->next=vlq(&c->stream);
  }
 }
}
static void music_off(void){active=0;memset(keys,0,sizeof keys);}
static int duration_us(const uint8_t *p){int n=(int32_t)u32(p);return n<=0?0:(int)(n*.048);}
static void note_on(int ch,int key,int vel,int duration){
 Channel *c=channels+ch;
 if(!vel||!valid_prog(c->program))return;
 const uint8_t *inst=instrument(BANK,c->program);
 for(int i=0;i<u16(inst+14);i++){
  const uint8_t *item=rom+BANK+u32(inst+16+4*i),*k=rom+BANK+u32(item+4);
  if(key<k[2]||key>k[3]||vel<k[0]||vel>k[1])continue;
  const uint8_t *env=rom+BANK+u32(item);
  int j=0;
  for(int h=0;h<32;h++){
   if(!keys[h].wave){j=h;break;}
   if(keys[h].age>keys[j].age)j=h;
  }
  float pan=clamp(c->pan+item[12]-64,0,127)*.012368475f;
  keys[j]=(Note){.wave=decode_sample(0,item),.end=c->next+duration,.chan=ch,
   .speed=exp2f(((key-k[4])+(int8_t)k[5]*.01f)/12)*22050.f/RATE,
   .volume=(vel/127.f)*(item[13]/127.f),.left=cosf(pan),.right=sinf(pan),
   .attack=fmaxf(duration_us(env),24),.decay=duration_us(env+4),.release=fmaxf(duration_us(env+8),96),
   .peak=env[12]/127.f,.tail=env[13]/127.f,.send=c->send};
  // All decaying instruments in the US music bank fall to zero. The driver
  // squares voice gain, pans it, then scales toward a minimum of one
  // over eight-sample blocks at 22050 Hz (libultra/audio/env.c).
  // Convert that fixed-point multiplier once for the 48 kHz mixer.
  Note *k0=keys+j;
  if(k0->decay>0&&!k0->tail){
   double gain=k0->volume*k0->peak*c->vol*music_vol;
   double from=fmax(1.,32767*gain*gain*fmaxf(k0->left,k0->right));
   double blocks=k0->decay*(22050./(8*RATE));
   double mult=pow(1./from,1./blocks);
   k0->decay_mul=mult<1.?pow(floor(mult*65535.)/65536.,22050./(8*RATE)):1.f;
  }
  seqnotes++;break;
 }
}
static void events(void){
 int alive=0;
 for(int i=0;i<16;i++){
  Channel *c=&channels[i];Stream *s=&c->stream;
  if(!c->enabled)continue;
  int guard=0;
  while(c->next<=tick&&c->enabled){
   if(++guard>1000){c->enabled=0;break;}
   int x=getbyte(s);
   if(x==255){
    int type=getbyte(s);c->status=0;
    if(type==47){c->enabled=0;break;}
    if(type==81){unsigned us=getbyte(s)<<16;us|=getbyte(s)<<8;us|=getbyte(s);if(us)tempo(6e7/us);}
    else if(type==46){getbyte(s);getbyte(s);}
    else if(type==45){
     if(s->left||s->p+6>s->end){c->enabled=0;break;}
     int count=s->p[0];unsigned back=u32(s->p+2);s->p+=6;
     if(count==255||c->repeat++<count){if(back&&s->p-back>=rom+SEQ)s->p-=back;}
    }else{c->enabled=0;break;}
   }else{
    if(x&128){c->status=x;x=getbyte(s);}
    int op=c->status>>4;
    if(op==12){c->program=x;if(valid_prog(x)){const uint8_t *inst=instrument(BANK,x);c->vol=inst[0]/127.f;c->pan=inst[1];}}
    else if(op!=13){
     int y=getbyte(s);
     if(op==9)note_on(i,x,y,vlq(s));
     if(op==11){if(x==7)c->vol=y/127.f;if(x==10)c->pan=y;if(x==64)c->sustain=y>63;if(x==91)c->send=y/127.f;}
     if(op==14&&valid_prog(c->program))c->bend=exp2f((x+128*y-8192)*(int16_t)u16(instrument(BANK,c->program)+12)/(8192.f*1200));
    }
   }
   if(c->enabled)c->next+=vlq(s);
  }
  if(!c->enabled)c->sustain=0;
  alive+=c->enabled;
 }
 if(!alive)active=0;
}
static void mix_audio(void *unused,uint8_t *bytes,int length){
 static Stereo delay[4096];static int tap;
 int16_t *out=(int16_t*)bytes;unsigned peak=0;
 for(int first=0;first<length/4;first+=32){
  int n=length/4-first;if(n>32)n=32;
  Stereo bus[32]={{0}},send[32]={{0}};
  if(active)events();
  for(int j=0;j<32;j++){
   Note *k=keys+j;
   if(!k->wave)continue;
   Channel *c=channels+k->chan;
   float step=k->speed*c->bend,vol=k->volume*c->vol*music_vol*.65f*sequence_trim;
   for(int i=0;i<n;i++){
    if(!k->wave->end&&k->pos>=k->wave->count){k->wave=NULL;break;}
    // Pedal down delays note-off, while the envelope and sample keep
    // advancing. Pressing it again must never re-catch a releasing note.
    if(k->off||(!c->sustain&&tick+i*rate>=k->end)){
     if(++k->off>=k->release){k->wave=NULL;break;}
     k->level*=1-1.f/(k->release+1-k->off);
    }else if(k->age<k->attack)k->level=k->peak*k->age/k->attack;
    else if(k->decay_mul){
     int elapsed=k->age-k->attack;
     if(!elapsed)k->level=k->peak;
     else if(elapsed>=k->decay)k->level=k->tail;
     else k->level*=k->decay_mul;
    }else if(k->decay>0)k->level=k->peak+(k->tail-k->peak)*fminf(1,(k->age-k->attack)/(float)k->decay);
    else k->level=k->peak;
    k->age++;
    float a=sample_value(k->wave,&k->pos,step)*k->level*vol;
    bus[i].l+=a*k->left;bus[i].r+=a*k->right;
    send[i].l+=a*k->left*k->send;send[i].r+=a*k->right*k->send;
   }
  }
  for(int j=0;j<16;j++){
   Voice *v=effects+j;if(!v->enabled||!v->sample)continue;
   float left=cosf(v->pan),right=sinf(v->pan),step=clamp(v->pitch,.02f,6.f)*22050.f/RATE;
   const FxEnvelope *e=fxenv+v->program;
   for(int i=0;i<n;i++){
    if(!v->sample->end&&v->pos>=v->sample->count){v->enabled=0;break;}
    float envelope=1;
    if(e->end){
     double t=v->elapsed;
     if(t>=e->end){v->enabled=0;break;}
     v->elapsed+=step;
     if(e->single&&v->pos>=v->sample->end)continue;
     if(t<e->attack)envelope=t/e->attack;
     else if(t>=e->release)envelope=(e->end-t)/(e->end-e->release);
    }
    float a=sample_value(v->sample,&v->pos,step)*v->vol*v->gain*1.18f*envelope;
    if(limit&&fabsf(a)>qa_effect_peak)qa_effect_peak=fabsf(a);
    bus[i].l+=a*left;bus[i].r+=a*right;
    send[i].l+=a*left*v->send;send[i].r+=a*right*v->send;
   }
  }
  for(int i=0;i<n;i++){
   float l=bus[i].l+.23f*delay[(tap+4096-2682)&4095].r,r=bus[i].r+.23f*delay[(tap+4096-3306)&4095].l;
   delay[tap]=send[i];tap=(tap+1)&4095;
   float top=fmaxf(fabsf(l),fabsf(r));
   float gain=top>26500?(26500+(top-26500)*5900/(5900+top-26500))/top:1;
   *out++=clip16(l*gain);*out++=clip16(r*gain);if(peak<top*gain)peak=top*gain;
  }
  tick+=rate*n;
 }
 frames_audio+=length/4;if(peak>audio_peak)audio_peak=peak;
}
static void init_audio(void){
 audio_assets();
 if(SDL_AudioInit("mraudio")){puts(SDL_GetError());return;}
 SDL_AudioSpec want={0};
 want.freq=RATE;want.format=AUDIO_S16SYS;want.channels=2;want.samples=512;want.callback=mix_audio;
 device=SDL_OpenAudioDevice(NULL,0,&want,NULL,0);
 if(device)printf("Stereo output %d Hz\n",RATE);else puts(SDL_GetError());
}
static void audio_cmd(uint32_t pc,uint32_t a,uint32_t b){
 if(device)SDL_LockAudioDevice(device);
 uint32_t val=0;
 Voice *v=&effects[voice];
 switch(pc){
 case V_uvaSeqNew:track=a;break;
 case V_uvaSeqPlay:music_start(track);printf("Play sequence %d at %d\n",track,frame);break;
 case V_uvaSeqStop:music_off();break;
 case V_uvaSeqSetTempo:if(active)tempo(fp.s[12]);break;
 case V_uvaSeqSetVol:music_vol=clamp(fp.s[12],0,1.2f);break;
 case V_alSeqpGetState:val=active;break;
 case V_alSndpSetSound:voice=b&15;break;
 case V_alSndpAllocate:{
  for(val=0;val<16&&allocated[val];val++){}
  if(val==16){val=~0u;break;}
  unsigned bank=W(V_gAudioSXBank);
  effects[val]=(Voice){0};
  for(int j=0;j<120;j++){
   uint32_t inst=W(bank+12+4*j);
   if(inst&&W(inst+16)==b){
    allocated[val]=1;
    effects[val]=(Voice){.sample=fxsample[j],.pitch=1,.vol=1,.pan=.785398f,.gain=fxvolume[j],.program=j};break;
   }
  }
  if(!allocated[val]){printf("Unmapped effect %08x at %d\n",b,frame);val=~0u;}
  break;}
 case V_alSndpDeallocate:allocated[b&15]=0;effects[b&15].enabled=0;break;
 case V_alSndpGetState:val=v->enabled;break;
 case V_alSndpPlay:
  v->enabled=1;v->pos=v->elapsed=0;triggers++;
  if(photo_test&&v->program==67)aim_starts++;
  if(photo_test&&v->program==58)shutter_starts++;
  if(goose_test&&v->program==48){
   impact_starts++;impact_frame[voice]=frame;
   printf("Impact %d frame %d voice %d\n",impact_starts,frame,voice);
  }
  break;
 case V_alSndpStop:v->enabled=0;break;
 case V_alSndpSetVol:v->vol=(b&32767)/32767.f;break;
 case V_alSndpSetPitch:memcpy(&v->pitch,&b,4);break;
 case V_alSndpSetPan:v->pan=(b&127)*.012368475f;break;
 case V_alSndpSetFXMix:v->send=(b&127)/127.f;break;
 default:fault(pc);
 }
 r[2]=val;
 if(device)SDL_UnlockAudioDevice(device);
}
