"""Run from the directory containing pw64. Set HOST_CC for the host C compiler."""
import os
import csv,subprocess,re,math,concurrent.futures
from pathlib import Path
import struct, collections
rom=Path('pw64/baserom.us.z64').read_bytes()
read=lambda p: int.from_bytes(rom[p:p+4],'big')
seq=0x618b70
bank=0x62d460
def instrument(pg,key,vel):
 inst=bank+read(bank+read(bank+4)+12+4*pg)
 for i in range(int.from_bytes(rom[inst+14:inst+16],'big')):
  sound=bank+read(inst+16+4*i)
  k=bank+read(sound+4)
  if not(rom[k]<=vel<=rom[k+1] and rom[k+2]<=key<=rom[k+3]):continue
  env=bank+read(sound)
  wave=bank+read(sound+8)
  lp=bank+read(wave+12)
  return (list(rom[inst+4:inst+12]),struct.unpack_from(">iiiBB",rom,env),rom[k+4],read(wave+4)//9*16,(read(lp),read(lp+4)) if lp!=bank else None)
def parse(song=12):
 base=seq+read(seq+4+8*song)
 div=read(base+64)
 events=[]
 def songdata(off):
  idx=base+off
  while True:
   b=rom[idx];idx+=1
   if b!=254:yield b;continue
   if rom[idx]==254:idx+=1;yield 254;continue
   start=idx-1-int.from_bytes(rom[idx:idx+2],'big')
   yield from rom[start:start+rom[idx+2]]
   idx+=3
 def vlq():
  v=0
  while True:
   b=next(g);v=(v<<7)|(b&127)
   if b<128:return v
 for ch in range(16):
  off=read(base+4*ch)
  if not off:continue
  g=songdata(off);prog=0;t=0;op=0
  for _ in range(20000):
   t+=vlq()
   x=next(g)
   if x==255:
    typ=next(g)
    if typ in [45,47]:events.append((t,ch,typ,prog,0,0,0));break
    if typ==81:events.append((t,ch,typ,prog,next(g)*65536+next(g)*256+next(g),0,0))
    elif typ==46:events.append((t,ch,typ,prog,next(g),next(g),0))
    else:raise Exception(typ)
    continue
   if x>=128:op=x>>4;x=next(g)
   y=0 if op in (12,13) else next(g)
   if op==12:prog=x
   dur=vlq() if op==9 else 0
   events.append((t,ch,op,prog,x,y,dur))
 events.sort()
 us=500000;p=0;tt=0;tm={}
 tempos={t:x for t,ch,o,p,x,y,d in events if o==81}
 for tick in sorted(set(e[0]+e[6] for e in events)|set(e[0] for e in events)):
  tt+=(tick-p)*us/div*1e-6;tm[tick]=round(tt,3);p=tick
  us=tempos.get(tick,us)
 return events,tm,div

root=Path(__file__).resolve().parents[1]
out=root/'local'/'music'
out.mkdir(exist_ok=True,parents=True)
def build():
 s=(root/'audio.h').read_text().split('static void init_audio(')[0]
 for a,b in [
  ('#include <SDL2/SDL_audio.h>',''),('static SDL_AudioDeviceID device;',''),
  ('Channel *c=channels+ch;', 'attempts++;Channel *c=channels+ch;'),
  ('keys[j]=(Note)', 'if(keys[j].wave)steals++;keys[j]=(Note)'),
  ('if(op==12){c->program=x;', 'if(op==12){progActive+=channel_voices(i);c->program=x;'),
  ('if(op==11){if(x==7)', 'if(op==14)bends++;if(op==11){if(x==10&&c->pan!=y)panActive+=channel_voices(i);if(x==91&&fabsf(c->send-y/127.f)>.00001f)fxActive+=channel_voices(i);if(x==7)'),
  ('if(type==45){','if(type==45){looped++;'),
  ('seqnotes++;break;', '''heldSamples[j]=0;
    if(k0->decay>0&&k0->peak!=k0->tail){
     if(k0->decay_mul>0&&k0->decay_mul<=1)decays++;else linear++;
    }
    seqnotes++;break;'''),
  ('if(x==64)c->sustain=y>63;', 'if(x==64){pedalEvents++;c->sustain=y>63;}'),
  ('if(k->off||(!c->sustain&&tick+i*rate>=k->end)){', '''
    if(!k->off&&c->sustain&&tick+i*rate>=k->end){
     if(!heldSamples[j]++)pedalNotes++;
     if(heldSamples[j]>longestHold)longestHold=heldSamples[j];
    }
    if(k->off||(!c->sustain&&tick+i*rate>=k->end)){
     if(!k->off&&heldSamples[j])pedalReleases++;'''),
  ('float gain=top>', 'if(top>peakRaw)peakRaw=(int)top;float gain=top>'),
]:
  assert a in s,a
  s=s.replace(a,b)
 (out/'audit_mixer.inc').write_text(s)

 gcc=os.environ.get('HOST_CC','cc')
 subprocess.run([gcc,'-O2','-std=gnu11','-I',root,'-I',out,Path(__file__).with_suffix('.c'),'-lm','-o',out/'audit.exe'],check=True)
def lookup(p,k,v):
 loc=bank+read(bank+read(bank+4)+12+4*p)
 l=1;r=int.from_bytes(rom[loc+14:loc+16],'big')
 while r>=l:
  i=(l+r)//2;sample=bank+read(loc+16+4*(i-1))
  idx=bank+read(sample+4);lo,hi,mn,mx=rom[idx:idx+4]
  if mn<=k<=mx and lo<=v<=hi:return sample
  if k<mn or v<lo and k<=mx:r=i-1
  else:l=i+1
 return None
names=re.findall(r'/\* 0x[\dA-F]{2} \*/ BGM_(\w+)',(Path('pw64/src/app/snd.h')).read_text())
def run(song):
 events,tm,div=parse(song)
 start=min([tm[t] for t,c,o,p,k,v,d in events if o==46],default=0)
 length=max(tm[t] for t,c,o,p,k,v,d in events if o in (45,47))
 loops=sum(o==45 for t,c,o,*_ in events)
 blocks=math.ceil((length+(length-start if loops else 0)+.25)*100) if loops else math.ceil((length+10)*100)
 result=subprocess.check_output([out/'audit.exe','pw64/baserom.us.z64',str(song),str(blocks)],text=True)
 data=result.strip().splitlines()[-1].split()
 values=dict(zip('triggers voices steals peak_poly bend_events loop_events pan_active fx_active program_active active end_block blocks peak clips rms_dBFS longest_quiet_cs raw_peak exponential_voices linear_voices pedal_events pedal_held pedal_released max_hold_samples trim_db'.split(),data))
 log=[]
 missing=collections.Counter()
 decay=collections.Counter()
 cc=collections.Counter()
 mapped=unmapped=disagree=modulators=pedalnotes=0
 longest=0
 pedal_commands=[(t,c,v) for t,c,o,p,k,v,d in events if o==11 and k==64]
 for t,c,o,p,k,v,d in events:
  if o==11:cc[k]+=1
  if o!=9 or not v:continue
  params=instrument(p,k,v)
  ref=lookup(p,k,v)
  if bool(ref)!=bool(params):disagree+=1
  if not params:
   log.append([song,names[song],c,t,tm[t],p,k,v,'no bank mapping','no voice','silent'])
   missing[(p,k)]+=1;unmapped+=1;continue
  mapped+=1
  osc,env,rootkey,n,lp=params
  if any(osc):modulators+=1
  if env[1]>0 and env[3]!=env[4]:
   decay[p]+=1
   longest=max(longest,(tm[t+d]-tm[t])/(env[1]*.000001))
  if pedal_commands:
   pedal=0
   for tt,ch,val in pedal_commands:
    if tt>t+d:break
    if ch==c:pedal=val
   if pedal>63:pedalnotes+=1
 first=dict(id=song,name=names[song],duration_s=round(length,3),loop_s=start if loops else '',loop_channels=loops,notes=mapped+unmapped,mapped=mapped,unmapped=unmapped,disagree=disagree,modulators=modulators,sustain_events=cc[64],notes_on_pedal=pedalnotes,decay_notes=sum(decay.values()),decay_programs=' '.join(map(str,sorted(decay))),max_decay_fraction=round(longest,4),missing=' '.join(f'{p}/{k}x{v}' for (p,k),v in missing.items()))
 first['bends_first_pass']=sum(o==14 for _,_,o,*_ in events)
 first.update(values)
 assert not int(values['linear_voices']) and int(values['exponential_voices'])>=sum(decay.values()),(song,values)
 assert int(values['pedal_events'])==cc[64]*(2 if loops else 1),(song,values)
 assert int(values['pedal_held'])==int(values['pedal_released'])==pedalnotes*(2 if loops else 1),(song,values)
 assert float(values['trim_db'])==(-1.5 if song==2 else 0),(song,values)
 assert int(values['loop_events'])==2*loops and not disagree and not int(values['steals']),(song,values)
 if not loops:
  assert int(values['voices'])==mapped and abs(int(values['end_block'])/100-length)<.02,(song,values)
 assert int(values['bend_events'])==first['bends_first_pass']*(2 if loops else 1)
 assert int(values['active'])==bool(loops) and int(values['peak'])>0 and int(values['clips'])==0,(song,values)
 return first,log
if __name__=='__main__':
 build()
 with concurrent.futures.ThreadPoolExecutor(3) as pool:rows=list(pool.map(run,range(31)))
 rows,logs=zip(*rows)
 with (out/'unmapped.csv').open('w',newline='') as file:
  log=csv.writer(file)
  log.writerow('id track channel tick seconds program key velocity bank port impact'.split())
  for events in logs:log.writerows(events)
 with (out/'tracks.csv').open('w',newline='') as f:
  writer=csv.DictWriter(f,fieldnames=rows[0].keys());writer.writeheader();writer.writerows(rows)
 for row in rows:print(row['id'],row['name'],row['duration_s'],row['blocks'],row['loop_events'],row['steals'],row['unmapped'],row['rms_dBFS'])
