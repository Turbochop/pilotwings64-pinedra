"""Local static translation of the matched US program. No data, assets, or ROM in output."""
from pathlib import Path
import control_art
import os, struct, hashlib, subprocess, re, collections
root=Path(__file__).resolve().parent
local=root/'local'
local.mkdir(exist_ok=True)
pw=Path(os.environ['PW64_DECOMP'])
rom=(pw/'baserom.us.z64').read_bytes()
assert hashlib.sha256(rom).hexdigest()=='32e3056e854bda2e1d79ce5d050548ffcdef51003aacb0a0fd0328c70eff31b2'
assert rom==(pw/'build/pilotwings64.us.z64').read_bytes()
names=subprocess.check_output([os.environ['PW64_NM'],'-Sn',pw/'build/pilotwings64.us.elf']).decode()
(local/'symbols').write_text(names)
sym={int(t[0],16):t[3] for line in names.splitlines() if len(t:=line.split())==4 and re.fullmatch(r'[a-zA-Z_]\w*',t[3])}
rev={n:k for k,n in sym.items()}
def put(name,txt):
 p=local/name
 if not p.exists() or p.read_text()!=txt:p.write_text(txt)
put('names.h',''.join(f'#define V_{n} 0x{a:x}u\n' for n,a in rev.items()))
# Only the application, UltraVision and its used math, font, sprite and audio helpers.
ranges=[(0x802000a0,0x802344a0),(0x80234810,0x80234850),(0x802362e0,0x80236590),(0x80238150,0x8023a830),(0x802ca900,0x8034e710)]
def word(a):
 return struct.unpack_from('>I',rom,a-(0x802000a0-0x1050 if a<0x802ca900 else 0x802ca900-0x51e30))[0]
def active(a):return any(s<=a<e for s,e in ranges)
hooks=set('_uvMemAlloc uvMemRead _uvMediaCopy uvContMesgInit uvSc_8022C3C0 _uvDebugPrintf amCreateAudioMgr uvaSeqNew uvaSeqPlay uvaSeqStop uvaSeqSetTempo uvaSeqSetVol'.split())
start={a for a,n in sym.items() if active(a)}
start.update(a for a,b in ranges)
ptrs={w for start_rom,end_rom in [(0x49bd0,0x51e30),(0xd5c40,0xde720)] for w, in struct.iter_unpack('>I',rom[start_rom:end_rom]) if w%4==0 and active(w)}
for s,e in ranges:
 for a in range(s,e,4):
  w=word(a)
  if w>>26==3:
   addr=0x80000000|(w&0x3ffffff)*4
   if active(addr):start.add(addr)
# Remaining private callbacks follow a return or NOP padding.
# Address-taken callbacks materialised in the text via lui/addiu.
for s,e in ranges:
 for a in range(s,e-24,4):
  w=word(a)
  if w>>26!=15 or w&65535 not in (0x8020,0x8021,0x8022,0x8023,0x8024,0x802d,0x802e,0x802f,0x8030,0x8031,0x8032,0x8033,0x8034,0x8035):continue
  for b in range(a+4,a+28,4):
   q=word(b)
   if q>>26==9 and q>>21&31==w>>16&31:
    t=((w&65535)<<16)+(q&65535)-(65536 if q&32768 else 0)
    if active(t) and not t%4 and word(t-8)==0x03e00008:start.add(t)
for s,e in ranges:
 for a in range(s+8,e,4):
  if word(a-8)==0x03e00008 and word(a)>>16==0x27bd and word(a)&0x8000:start.add(a)
# A jump table often contains a series of return instructions. An address
# immediately after a return can still be a case inside the same routine.
# A direct conditional branch spanning that address proves it is not a new
# callback. Keep symbol and call targets, and only filter guessed entries.
import bisect
candidates=sorted(a for a in ptrs-start if word(a-8)==0x03e00008 or (word(a-4)==0 and word(a-8)==0))
interior=set()
for s,e in ranges:
 for a in range(s,e,4):
  w=word(a);op=w>>26
  if op not in (1,4,5,6,7,20,21,22,23) and not (op==17 and (w>>21)&31==8):continue
  disp=(w&0xffff)-(0x10000 if w&0x8000 else 0)
  left,right=sorted((a,a+4+4*disp))
  interior.update(candidates[bisect.bisect_right(candidates,left):bisect.bisect_left(candidates,right)])
start.update(set(candidates)-interior)
print('Kept',len(interior),'switch labels inside their routines')
units=sorted((a,min(b for b in list(start)+[z for _,z in ranges] if b>a)) for a in start)
unsupported=collections.Counter()
def num(i):return f'0x{i:x}u'
# Keep paired sprite, polygon and deferred font passes on a common anchor.
hud_sides={'hudDrawTimer':-1,'hudDrawThrottle':-1,'hudDrawSpeed':-1,
           'hudDrawAltimeter':1,'hudSeaLevel':1,'hudDrawRadar':1,'hudDrawCamera':2}
def fn(a):return f'pw_{a:x}'
def dest(a):return f'L{a:x}'
# These calls smooth C-button look angles in the US executable. The
# second float argument is the previous angle. The game still runs its
# own camera code, including the separate Gyrocopter Z aiming calls.
look_calls={}
for routine,vehicle,yaw,pitch in [
 ('rocketBeltMovementFrame',1,0x80325574,None),
 ('rocketBeltMovementFrame',1,0x803257fc,None),
 ('gyrocopterMovementFrame',2,0x802f671c,0x802f67d4),
 ('cannonMovementFrame',3,0x802d6204,0x802d6264),
 ('func_8032FEAC',4,0x80330178,0x803301c0),
 ('jumbleHopperMovementFrame',5,0x802fa4b8,0x802fa500),
 ('birdMovementFrame',6,0x802ccd24,0x802ccd70)]:
 for axis,site in enumerate((yaw,pitch)):
  if site:look_calls[site]=(routine,vehicle,axis)
look_seen=set()
# Only the five discrete selectors that compare both signs against 0.75.
# Keep each selector's own latch, including the shared one for pause and
# results. No change to uvControllerGetStick, map panning or live axes.
# tuple: routine entry -> (held flag address, access width)
menu_selectors={
 0x802dd8e8:(0x80359d6a,'B'), # pilot
 0x8030ea54:(0x8036a8ca,'B'), # vehicle/class
 0x80312908:(0x8036be1c,'W'), # menuUtilCheckInputs
 0x80316634:(0x8036c124,'W'), # sound option
 0x8034926c:(0x8037dc70,'W'), # testMenuHandler
}
menu_seen=set()
# demoGetInputs reads sDemoMode here. Playback keeps the recorded thresholds.
assert word(rev['demoGetInputs'])==0x3c0e8035 and word(rev['demoGetInputs']+4)==0x8dcefad0
def menu_limit(low,w):
 latch,read=menu_selectors[low]
 sign=-1 if w&0x8000 else 1
 def bits(v):return num(struct.unpack('>I',struct.pack('>f',sign*v))[0])
 # Corrected guest deflections, about 52% travel to move and 35% to rearm.
 return (f'r[1]=W(0x8034fad0u)==2?{bits(.75)}:'
         f'({read}({num(latch)})?{bits(.20)}:{bits(.40)});')

def inst(a,w,delay=False):
 op=w>>26;i=w>>21&31;j=w>>16&31;k=w>>11&31;l=w>>6&31;q=w&63
 u=w&65535;d=u-65536 if u>=32768 else u
 x,y,z=[f'r[{t}]' if t else '0u' for t in [i,j,k]]
 sx='(int32_t)'+x;sy='(int32_t)'+y
 addr=f'({x}+({d}))'
 def setr(reg,v):return f'{reg}={v};' if reg!='0u' else ''
 def slot():
  if delay:raise ValueError(hex(a))
  return inst(a+4,word(a+4),True)
 def call(p):
  if p in start:return f'{fn(p)}();'
  if active(p):raise ValueError(f'unresolved internal jump {a:08x} -> {p:08x}')
  return f'bridge({num(p)});'
 def branch(target):
  if low<=target<high:
   labels.add(target);return f'goto {dest(target)};'
  return call(target)+'return;'
 if w==0:return ''
 if low in menu_selectors and w in (0x3c013f40,0x3c01bf40):
  menu_seen.add((low,a,w))
  return menu_limit(low,w)
 if op in (2,3):
  target=0x80000000|(w&0x3ffffff)*4
  # Convert the bottom-up font baseline to an inclusive pixel row in
  # spMove. All fonts use the same origin as the 0..239 UI viewport.
  if a==0x80219e0c:
   assert low==0x80219da4 and op==3 and target==0x8023a770 and word(a+4)==0x8e050000
   return f'r[31]={num(a+8)};'+slot()+'r[6]--;'+call(target)
  # Only widen new application frusta. The kernel copies already widened
  # bounds for its depth passes. The photo album replays a 4:3 inset.
  if op==3 and target==0x80204c94 and a>=0x802ca900 and a!=0x8033a4f4:
   assert sym[target]=='uvChan_80204C94'
   return f'r[31]={num(a+8)};'+slot()+'{extern void aspect_frustum(void);aspect_frustum();}'+call(target)
  if op==3 and (sym.get(target) in hud_sides or a in (0x80219f54,0x802dd434)):
   if a==0x80219f54:
    assert sym[low]=='uvFontGenDlist' and target==0x80219da4
    side=3 # s0 holds the deferred message index
   elif a==0x802dd434:
    assert low==0x802dd42c and sym[target]=='uvSprtDraw' and word(a+4)==0x00002025
    side=4 # opaque sky behind the pilot picker
   else:side=hud_sides[sym[target]]
   return (f'r[31]={num(a+8)};'+slot()+
           f'{{extern void aspect_group(void (*)(void),int);aspect_group({fn(target)},{side});}}')
  if sym.get(low)=='gameUpdateStateTestDetails' and a==low+0x1d4:
   # Start fades during the cue. Back and View Demo retain their own fades.
   assert op==3 and sym[target]=='func_8032D51C' and word(a+4)==0x00002025
   return (f'r[31]={num(a+8)};'+slot()+
           f'extern int briefing_faded(void);if(!briefing_faded()){fn(target)}();')
  if sym.get(low)=='testMenuMainRender' and a==low+0x9c:
   # Latch an accepted Start while the original draw loop still owns the map.
   assert op==3 and sym[target]=='testMenuHandler' and word(a+8)==0x1222fff5
   return (f'r[31]={num(a+8)};'+slot()+
           f'extern void briefing_input(void (*)(void));briefing_input({fn(target)});')
  if a in (0x802ef768,0x802ef77c,0x802ef78c,0x802ef7a0):
   # Only the two active and two centered weight-shift filters.
   assert op==3 and sym[low]=='hangGliderMovementFrame' and sym[target]=='func_80313AF4'
   return (f'r[31]={num(a+8)};'+slot()+
           '{extern float glider_input_rate(void);float rate=glider_input_rate();memcpy(&r[6],&rate,4);}'+call(target))
  if a in look_calls:
   routine,veh,axis=look_calls[a]
   assert op==3 and sym[low]==routine and sym[target]==('func_80313BAC' if veh==2 else 'func_80313AF4')
   look_seen.add(a)
   return (f'r[31]={num(a+8)};'+slot()+
           '{extern float live_look(uint32_t,int,int,float,float);float prev=fp.s[14];'+call(target)+
           f'fp.s[0]=live_look(r[16],{veh},{axis},prev,fp.s[0]);'+'}')
  if op==3:return f'r[31]={num(a+8)};'+slot()+call(target)
  return slot()+branch(target)
 if op in (4,5,6,7,20,21,22,23,1) or op==17 and i==8:
  if op==1:check=sx+('>=0' if j&1 else '<0');likely=j&2
  elif op==17:check='fcc' if j&1 else '!fcc';likely=j&2
  else:check=[x+'=='+y,x+'!='+y,sx+'<=0',sx+'>0'][op&3];likely=op>=20
  target=a+4+4*d
  body=branch(target)
  if likely:return f'if({check})'+'{'+slot()+body+'}'
  return f'cond=({check});'+slot()+'if(cond){'+body+'}'
 if op==0:
  if q==8:
   if i==31:return slot()+'return;'
   cases=''.join(f'case {num(t)}:goto {dest(t)};' for t in sorted(ptrs) if low<=t<high)
   labels.update(t for t in ptrs if low<=t<high)
   return f'jmp={x};'+slot()+'switch(jmp){'+cases+'default:indirect(jmp);return;}'
  if q==9:return f'jmp={x};r[31]={num(a+8)};'+slot()+'indirect(jmp);'
  if q in (0,2,3,4,6,7):
   return setr(z,(sy if q&3==3 else y)+('>>' if q&2 else '<<')+(f'({x}&31)' if q&4 else str(l)))
  if q in [16,18]:return setr(z,'hi' if q==16 else 'lo')
  if q in [24,25]:return f'mul32({x},{y},{q==24:d});'
  if q in [26,27]:return f'div32({x},{y},{q==26:d});'
  if q in [32,33,34,35,36,37,38,39,42,43]:
   return setr(z,{32:x+'+'+y,33:x+'+'+y,34:x+'-'+y,35:x+'-'+y,36:x+'&'+y,37:x+'|'+y,38:x+'^'+y,39:f'~({x}|{y})',42:sx+'<'+sy,43:x+'<'+y}[q])
  if q==13:return f'fault({num(a)});'
 if op in range(8,16):
  return setr(y,[f'{x}+({d})',f'{x}+({d})',f'{sx}<{d}',f'{x}<(uint32_t)({d})',f'{x}&{u}u',f'{x}|{u}u',f'{x}^{u}u',num(u<<16)][op-8])
 if op in [32,33,34,35,36,37,38]:
  return setr(y,['(int8_t)B('+addr+')','(int16_t)H('+addr+')',f'lwl({addr},{y})',f'W({addr})',f'B({addr})',f'H({addr})',f'lwr({addr},{y})'][op-32])
 if op in [40,41,42,43,46]:
  return {40:'SB',41:'SH',42:'swl',43:'SW',46:'swr'}[op]+f'({addr},{y});'
 if op in [49,53,57,61]:
  if op==49:return f'fp.u[{j}]=W({addr});'
  if op==57:return f'SW({addr},fp.u[{j}]);'
  if op==53:return f'fp.u[{j+1}]=W({addr});fp.u[{j}]=W({addr}+4);'
  if op==61:return f'SW({addr},fp.u[{j+1}]);SW({addr}+4,fp.u[{j}]);'
 if op==17:
  if i==0:return setr(y,f'fp.u[{k}]')
  if i==4:return f'fp.u[{k}]={y};'
  if i==2:return setr(y,'fmode')
  if i==6:return f'fmode={y};'
  def f(v,t=i):return f'fp.d[{v//2}]' if t==17 else f'fp.i[{v}]' if t==20 else f'fp.s[{v}]'
  m,n,h=f(k),f(j),f(l)
  if q<4:return h+'='+m+'+-*/'[q]+n+';'
  if q in [4,5,6,7]:return h+'='+['sqrtf('+m+')','fabsf('+m+')',m,'-'+m][q-4]+';'
  if q in [13,36]:return f'fp.i[{l}]=toint({m});'
  if q in [32,33]:return f(l,16+q-32)+'='+m+';'
  if q in [50,60,62]:return 'fcc='+m+{50:'==',60:'<',62:'<='}[q]+n+';'
 # CP0 Count exchange. The write is in the return delay slot.
 if op==16 and low==0x80231a10:
  if a==low and w==0x40024800:return 'extern uint32_t read_count(void);r[2]=read_count();'
  if a==low+8 and w==0x40844800:return 'extern void write_count(uint32_t);write_count(r[4]);'
 unsupported[(op,q if op in (0,17) else '')]+=1
 return f'fault({num(a)});'
def control(w):
 return w>>26 in (1,2,3,4,5,6,7,20,21,22,23) or w>>26==0 and w&63 in (8,9) or w>>21==17*32+8
control_art.generate(root/'controls',local/'control_art.h')
put('procs.h',''.join('void '+fn(a)+'(void);\n' for a,b in units))
groups=['']*24
addresses={}
for idx,(low,high) in enumerate(units):
 code='void '+fn(low)+'(void){\n'
 code+=f'TRACE({num(low)});\n'
 if sym.get(low)=='hudDemoController':
  code+='{extern int kun_controller(void);if(kun_controller())return;}\n'
 if sym.get(low)=='map3dHandler':
  code+='extern float map_zoom_strength(int,unsigned);float zoom;\n'
 if sym.get(low)=='snowUpdate':
  code+='{extern void snow_begin(void);snow_begin();}\n'
 if sym.get(low)=='uvGfxBegin':
  code+='{extern void aspect_begin(void);aspect_begin();}\n'
 if sym.get(low)=='hangGliderMovementFrame':
  code+='extern void glider_look_begin(uint32_t,uint32_t);glider_look_begin(r[4],r[5]);\n'
 if sym.get(low)=='func_802EE640':
  code+='extern void glider_look_apply(uint32_t);glider_look_apply(r[4]);\n'
 if sym.get(low)=='uvMemClearRegions':
  code+='extern void level_reset(void);level_reset();\n'
 if sym.get(low)=='fdr_802E65AC':
  code+='extern void replay_cadence(void);replay_cadence();\n'
 if sym.get(low) in hooks:code+=f'bridge({num(low)});\n'
 else:
  labels=set()
  body={}
  for a in range(low,high,4):
   w=word(a)
   # Both model selectors reject objects beyond the last radius using
   # c.le.s before these c.lt.s comparisons. Extend only tier changes.
   if a in (0x80217b00,0x8022c80c,0x8022c840,0x8022c85c,0x8022c87c,0x8022c89c):
    assert sym[low] in ('uvSobjGetLODIndex','uvDobjGetLODIndex') and (w&0xffff07ff)==0x460c003c
    assert word(0x80217ad0 if low==0x80217ab4 else 0x8022c7d0)==0x460c203e
    src=(w>>11)&31
    body[a]='{extern float pw64_lod_scale;'+f'fcc=fp.s[{src}]*pw64_lod_scale<fp.s[12];'+'}'
   elif a==0x802dd120:
    assert sym[low]=='contInfoDraw' and w==0x0c08c375
    body[a]='{extern void control_screen(int);control_screen(H(r[25]+2));}'+inst(a,w)
   elif a==0x8031dcf0:
    # Fold the ear only when the game submits overlapping centered text.
    assert sym[low]=='hudDrawStartText' and w==0x0c08661d
    body[a]='{extern void kun_message(int,int);kun_message((int)r[4],(int)r[5]);}'+inst(a,w)
   elif a==0x80349f7c:
    # Leave both original C arrows intact in N64 mode.
    assert sym[low]=='testMenuDraw' and w==0x0c088e3b
    labels.add(0x8034a198)
    body[a]='{extern int mission_arrows(void);if(mission_arrows()){r[1]=0x3fe00000u;goto L8034a198;}}'+inst(a,w)
   elif a==0x80342098:
    assert sym[low]=='textLoadBlock' and w==0x27280001
    body[a]='{extern void stock_prompt(unsigned,unsigned,unsigned);stock_prompt(r[25],W(r[18]+4*r[25]),W(r[29]+96));}'+inst(a,w)
   elif a in (0x80311908,0x80311978):
    assert sym[low]=='map3dHandler' and w in (0x10400016,0x10400014)
    direction=-1 if a==0x80311908 else 1
    branch=inst(a,w)
    assert branch.startswith('cond=(r[2]==0u);')
    body[a]=f'zoom=map_zoom_strength({direction},r[2]);'+branch.replace('r[2]==0u','zoom==0.f')
   elif a in (0x80311930,0x80311998):
    reg=8 if a==0x80311930 else 6
    assert sym[low]=='map3dHandler' and word(a-4)==0x3c0144fa and w==(0x44810000|reg<<11)
    body[a]=inst(a,w)+f'fp.s[{reg}]*=zoom;'
   elif a in (0x80335940,0x803359ec):
    # The shuttle adds or subtracts five units of smoke per update.
    # Use a 20 Hz reference for the ramp only. Keep the actual countdown,
    # ascent, emitter count, lifetime and random sequence under game control.
    assert low==0x803358d4 and w==0x3c0140a0
    body[a]=('{uint32_t raw=W(V_D_8034F854);float dt;memcpy(&dt,&raw,4);'
             'float step=dt*5.f*20.f;memcpy(r+1,&step,4);}')
   elif a==0x80335960:
    assert low==0x803358d4 and w==0x460a0201
    body[a]=inst(a,w)+'if(fp.s[8]<0.0005f)fp.s[8]=0.f;'
   elif a==0x802edae0:
    # A demo that lands or crashes can finish before the recording expires.
    # Fade the last flight list while state 5 still owns it, then return
    # Results (6) for the game's usual demo cleanup. Timeout and skip already
    # fade and return Title (0) or Test Details (2). Live flights stay intact.
    assert sym[low]=='gameUpdateStateTestUpdate' and w==0x8fbf0034
    body[a]=('if(r[2]==6u&&B(V_D_80362698+0xa4)){r[4]=0;'+
             fn(rev['func_8032D51C'])+'();r[2]=6u;}'+inst(a,w))
   elif a==0x80340420:
    # Capture the game's projected flake before the 300x214 scissor and
    # 320-wide integer framebuffer address discard the outer pixels.
    assert sym[low]=='snowUpdate' and word(a-4)==0x46003282 and w==0xe7ae0034
    body[a]=inst(a,w)+'{extern void snow_project(float,float);snow_project(fp.s[14],fp.s[10]);}'
   elif a==0x802f2f7c:
    # hangGlider_802F2804 subtracts signed lateral velocity squared
    # from the yaw rate once per update. Only scale that subtraction.
    assert low==0x802f2804 and w==0x46043281 and word(a+4)==0xe4ea01d8
    body[a]='extern float glider_yaw_impulse(float);fp.s[10]=fp.s[6]-glider_yaw_impulse(fp.s[4]);'
   elif sym.get(low)=='bird_802CFAC8' and a==low+0x358:
    # Only the flap contribution to local lift, before adding air flow
    # and the normal altitude limiter. Forward thrust stays in f16.
    assert w==0x460c9480 and word(a-4)==0xc4e20048
    body[a]='extern float bird_lift(uint32_t,float);fp.s[18]+=bird_lift(r[7],fp.s[12]);'
   elif sym.get(low)=='birdMovementFrame' and a==low+0x308:
    # This dt is multiplied by 9 once per press, not every update.
    assert w==0xc432f854 and word(a+8)==0x46124282
    body[a]='extern float bird_press(uint32_t);fp.s[18]=bird_press(r[16]);'
   elif sym.get(low)=='birdMovementFrame' and a==low+0x338:
    # Skip only power decay for the rest of that tap's reference interval.
    # The independent pitch damping still runs every frame.
    assert w==0x44806000 and word(a+16)==0x44806000 and word(a+24)==0xe60002d0
    labels.add(a+16)
    body[a]='extern int bird_coasting(uint32_t);if(!bird_coasting(r[16])){fp.u[0]=W(r[16]+720);goto '+dest(a+16)+';}'+inst(a,w)
   elif sym.get(low)=='hudDrawTimer' and a==low+0x20:
    # Keep the original time conversion, TIME sprite and font. Pass through
    # the current seconds and disable the hold and extra 1..4 hundredths.
    assert w==0x45010011 and word(a+4)==0x240a0007 and word(low+0x68)==0x3c01447a
    labels.add(low+0x68)
    body[a]='r[10]=7;SW(r[29]+68,0);goto '+dest(low+0x68)+';'
   elif sym.get(low)=='hudDrawTimer' and a==low+0x210:
    # Headless tests inspect the finished string immediately after uvSprintf.
    assert word(a-8)==0x0c08b6a7
    body[a]='extern void check_display_clock(uint32_t);check_display_clock(r[29]+56);'+inst(a,w)
   else:
    body[a]=inst(a,w)
  for a,line in body.items():
   # Branches already emit their delay slot inline. Some slots also have
   # incoming jumps. Only those direct jumps should run the labelled copy.
   slot_entry=a!=low and control(word(a-4))
   if slot_entry:
    if a not in labels:continue
    code+=f'goto after_slot_{a:x};\n'
   if a in labels:code+=dest(a)+':;\n'
   if line:code+=line+'\n'
   if slot_entry:code+=f'after_slot_{a:x}:;\n'
  if high in start:code+=fn(high)+'();\n'
 code+='}\n'
 groups[min(idx*len(groups)//len(units),len(groups)-1)]+=code
 addresses[low]=sym.get(low,fn(low))
assert look_seen==look_calls.keys()
assert len(menu_seen)==2*len(menu_selectors)
for entry,(flag,access) in menu_selectors.items():
 assert {w for fn_addr,_,w in menu_seen if fn_addr==entry}=={0x3c013f40,0x3c01bf40}
 assert any(word(a)==(0x24420000|(flag&0xffff)) for a in range(entry,entry+0x240,4))
for i,s in enumerate(groups):
 put('part%02d.c'%i,'#include "cpu.h"\n'+s)
put('dispatch.c','#include "cpu.h"\nvoid indirect(uint32_t a){switch(a){\n'+''.join(f'case {num(a)}:{fn(a)}();return;\n' for a in addresses)+'default:bridge(a);}}\n')
put('functions.txt',''.join(f'{k:08x} {v}\n' for k,v in addresses.items()))
print(len(units),'routines;',sum(a>=0x802ca900 for a in start),'application entries; unhandled',unsupported)
