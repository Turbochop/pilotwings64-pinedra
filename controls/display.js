// Rasterize the custom controller on transparent layers. No game images here.
// Coordinates use the 320 x 240 logical canvas.
function controllerHelp(im,canvas,labelAt){
 const shell=canvas(320,308), sc=shell.getContext('2d')
 const ox=90,oy=22,K=1.6
 const events=[
  {z:[79,'Snap photo'],both:[77,'Flare for landing']},
  {z:[86,'Air brake / hover'],a:[85,'Strong jet'],b:[84,'Weak jet']},
  {z:[83,'Fire missiles'],a:[82,'Increase throttle'],b:[81,'Decrease throttle']},
  {a:[87,'Fire'],move:'Aim the cannon'},
  {a:[89,'Flare'],b:[90,'Open chute'],move:'Turn / tilt'},
  {a:[97,'Jump altitude'],move:'Direction / jump angle'},
  {z:[79,'Snap photo'],a:[100,'Flap wings'],b:[101,'Brake / hover']}
 ]
 const dark='#0a1138',white='#e1e5f9',gold='#ffce57'
 // Independent high-resolution Control renderer. Coordinates follow the
 // approved 80-column design, with paths rasterized at four times that grid.
 function sprite(high,swap,pose,flick){
  const g=sc,black='#060609',white='#efefef',ink='#15141a',dark='#222329'
  const [id,phase]=pose.split('/'),dx=[0,-3,-1,0,1,3][+id]
  const lit=key=>key===high,hot='#ffb540'
  g.setTransform(4,0,0,4,0,0);g.clearRect(0,0,80,77);g.lineJoin='round';g.lineCap='round'
  function paint(fill,stroke,weight){
   if(fill){g.fillStyle=fill;g.fill()}
   if(stroke){g.lineWidth=weight;g.strokeStyle=stroke;g.stroke()}
  }
  function path(p,fill,stroke,width){
   g.beginPath()
   for(let c of p){
    if(c.length===0)g.closePath()
    else if(c.length===1)continue
    else if(c.length===2)g.lineTo(...c)
    else if(c.length===4)g.quadraticCurveTo(...c)
    else g.bezierCurveTo(...c)
   }
   paint(fill,stroke,width)
  }
  function dot(x,y,r,fill,stroke,width){
   g.beginPath();g.arc(x,y,r,0,Math.PI*2);paint(fill,stroke,width)
  }
  function grade(a,b,...colors){
   let grad=g.createLinearGradient(0,a,0,b)
   colors.forEach((c,i)=>grad.addColorStop(i/(colors.length-1),c));return grad
  }
  // Hold the ear roots in place while the tip bends out and rebounds.
  const drop=flick===3?1.25:flick===2?.5:0
  path([[11,42],[10,35,15.5,32],[15.5,20],[15.5,16,20,14.2],
    [25,6.4],[26,4.9,27.2,6.4],[32.4,13.6],[47.6,13.6],[52.8+flick,6.4+drop],
    [54+flick,4.9+drop,55+flick,6.4+drop],[60,14.2],[64.5,16,64.5,20],[64.5,32],[70,35,69,42],[]],white,black,2.85)
  for(let sign of [-1,1]){
   g.save();g.translate(40,0);g.scale(sign,1)
   const tip=sign===1?flick:0
   path([[10.7,14.4],[13.9+tip*.55,9.9+(sign===1?drop*.55:0)],[16.4,14.4],[]],'#d68baa',black,1.16)
   g.restore()
  }
  path([[37,26.3],[37.8,30,42.2,30,43,26.3]],null,black,2.15)
  path([[35,30],[45,30],[45,40],[35,40],[]],'#888',black,1.45)
  for(let mid of [29,51]){
   let a=mid-10,b=mid+10
   const aperture=[[a,29],[b,29],[b,35.25,mid+5.1,38.9,mid,38.9],[mid-5.3,38.9,a,35,a,29],[]]
   path(aperture,'#fff');g.save();g.clip()
   const lower=id!='0'
   const lid=phase==='half'||(lower&&phase!='lead')
   let y=lower?33.35:29.9
   // The straight lid ends at 34. Leave one sprite row of pupil below
   // it on half-blinks, as on the demo HUD. Only shut hides both eyes.
   if(phase==='half')y=32
   dot(mid+dx,y,3.12,black)
   if(phase==='shut'||lid){
    let edge=phase==='lift'?32.1:33
    g.fillStyle='#8c8c8e';g.fillRect(a,29,20,phase==='shut'?11:edge-29)
    if(phase!=='shut'){g.fillStyle=black;g.fillRect(a,edge-1,20,2)}
   }
   g.restore();path(aperture,null,black,2.2)
  }
  path([[31,42.7],[33,40,35,35.7,40,35.4],[45,35.7,47,40,49,42.7],[]],'#aaa',black,1.35)
  path([[36,41.9],[38,41.4,40,40.2],[42,41.4,44,41.9]],null,black,1.55)
  path([[37,35.2],[38.7,34.3,41.3,34.3,43,35.2],[42.1,36.8,41.4,37.6,40,37.6],[38.6,37.6,37.9,36.8,37,35.2],[]],'#d488a9',black,1.25)
  // Thin charcoal silhouette around the casing and shoulders only.
  for(let s of [-1,1]){
   g.save();g.translate(40,0);g.scale(s,1)
   path([[12.6,42.3],[14.2,37.9,16.1,35.95,18.6,35.95],[25.9,35.95],
     [29,36,30,38.4,31.3,42.4],[]],lit(s<0?'z':'view')?hot:grade(36,42,'#bdbdc1','#fafaff','#bbbcc3','#8d8e95'),ink,.66)
   g.restore()
  }
  g.lineJoin='miter';g.lineCap='square'
  path([[17.7,37.4],[17.7,40.5],[19.9,40.5]],null,dark,.78)
  path([[60.5,40.5],[60.5,37.3],[62,37.3],[63.8,37.4,63.6,39.1,62,39.1],[60.5,39.1]],null,dark,.76)
  path([[62,39.25],[63.3,40.5]],null,dark,.78)
  g.lineJoin='round';g.lineCap='round'
  const surface=g.createRadialGradient(40,49,3,40,51,41)
  ;['#f4f4f4','#e0e0e0','#c6c6c7','#b0b0b1','#929294'].forEach((c,i)=>surface.addColorStop(i/4,c))
  const shellPath=[[11.8,41.7],[68.2,41.7],[75,42,79,47.8,79,54.2],
   [79.2,62.4,73.3,68.4,65.5,68.4],[58.9,68.4],[55.5,72.2,50,71.9,47.4,68.8],
   [46,67,45.4,66.4,43.6,66.4],[36.4,66.4],[34.6,66.4,34,67,32.6,68.8],
   [30,71.9,24.5,72.2,21.1,68.4],[14.5,68.4],[6.7,68.4,.8,62.4,1,54.2],[1,47.8,5,42,11.8,41.7],[]]
  path(shellPath,surface,ink,.67)
  g.save();g.clip()
  path([[.75,55],[5,69,16,65.7,24,65.5],[34,64.3,46,64.3,56,65.5],[64,65.7,75,69,79.25,55],[80,74],[0,74],[]],grade(61,69,'#b5b5b5','#838387'))
  path([[5,46],[7.3,42.8,11.8,42.5],[68.2,42.5],[73,42.8,75,46]],null,'#fafafa',.54)
  g.restore();path(shellPath,null,ink,.65)
  // The two whiskers on each cheek cross the upper seam. No chin.
  for(let s of [-1,1]){
   g.save();g.translate(40,0);g.scale(s,1)
   path([[6.4,38],[10.3,39.7,10.7,43.35]],null,black,.73)
   path([[5.5,39.5],[8.2,40.5,8.4,43.15]],null,black,.67)
   g.restore()
  }
  // Use the full supplied mark with transparent cutouts, not the HUD alphabet.
  g.save();g.globalAlpha=.86;g.imageSmoothingEnabled=true;g.imageSmoothingQuality='high'
  g.drawImage(im.brand,27.95,44.1,24.1,24.1*376/1024);g.restore()
  const dpad=grade(44,62,'#89898c','#b9b9bc','#f2f2f2')
  dot(16.5,53.5,9.05,dpad)
  dot(16.5,53.5,8.3,'#a9aaae')
  g.save();g.translate(16.5,53.5)
  let cross=[[-2.62,-7.03],[2.62,-7.03],[2.62,-2.62],[7.03,-2.62],[7.03,2.62],[2.62,2.62],[2.62,7.03],[-2.62,7.03],[-2.62,2.62],[-7.03,2.62],[-7.03,-2.62],[-2.62,-2.62],[]]
  path(cross,grade(-7,7,'#adadb0','#79797b','#69696b'),dark,1.03)
  for(let i=0;i<4;i++){path([[-1.4,-3.8],[0,-5.85],[1.4,-3.8],[]],'#323234');g.rotate(Math.PI*.5)}
  dot(0,0,1.6,'#737375');g.restore()
  // Retain the positions and the clean crossing on the approved X.
  for(const [key,x,y] of [['X',63.5,47.5],['Y',56.5,53.5],['A',70.5,53.5],['B',63.5,59.5]]){
   let highlight=(key==='A'&&(lit('both')||lit(swap?'a':'b')))||(key==='B'&&(lit('both')||lit(swap?'b':'a')))
   dot(x,y+.2,4.34,'#8c8c91')
   dot(x,y,4.03,highlight?hot:grade(y-4,y+4,'#787883','#444450','#252531','#18181c'),ink,.58)
   g.save();g.translate(x,y);g.lineJoin='round';g.lineCap='butt'
   const p=(...a)=>path(a,null,highlight?ink:'#fff',1.09)
   if(key==='X'){p([-1.9,-2.4],[1.9,2.4]);p([1.9,-2.4],[-1.9,2.4])}
   if(key==='Y'){p([-2,-2.42],[0,.05],[2,-2.42]);p([0,0],[0,2.45])}
   if(key==='A'){p([-2.05,2.42],[-.46,-2.02],[.46,-2.02],[2.05,2.42]);p([-1.4,.87],[1.4,.87])}
   if(key==='B'){p([-1.52,2.07],[-1.52,-2.07],[.34,-2.07],[2.3,-2.07,2.2,-.08,.4,-.08],[-1.49,-.08]);p([.3,-.08],[2.55,-.08,2.42,2.07,.38,2.07],[-1.86,2.07])}
   g.restore()
  }
  let mid=grade(54.2,57.8,'#d7d7da','#8e8e94','#67676e')
  g.beginPath();g.roundRect(29.35,54.55,6.18,2.94,1.37);paint(mid,dark,.73)
  dot(40,56,1.72,mid,dark,.7)
  path([[44.8,54.15],[49.65,56],[44.8,57.95],[]],lit('start')?hot:mid,dark,.78)
  for(let x of [27,53]){
   const hi=lit(x===27?'move':'camera')
   dot(x,64,6.65,grade(57,71,'#fbfbfd','#c3c3c8','#79797f'), '#8a8a90',.34)
   dot(x,64,5.62,grade(58,70,'#28282c','#4f4f59','#8f8f96'))
   dot(x,64,4.82,grade(59,69,'#606067','#1a1a1d','#111114'),hi?hot:'#111114',hi?1.05:.54)
   dot(x,63.8,3.93,grade(60,68,'#28282b','#38383c','#48484d'),'#0f0f12',.39)
  }
 }
 function draw(target,i,pose='0/look',flick=0){
  const g=target.getContext('2d'),ev=events[i],swap=false,high=''
  g.save();g.setTransform(target.width/320,0,0,target.height/240,0,0)
  g.imageSmoothingEnabled=false
  g.clearRect(0,0,320,240)
  function label(id,x,y){labelAt(id,x,y)}
  sprite(high,swap,pose,flick)
  g.imageSmoothingEnabled=true
  g.drawImage(shell,ox,oy,80*K,77*K)
  g.imageSmoothingEnabled=false
  const routes=[]
  function line(id,...pts){routes.push({id,pts})}
  label('view',198,36);line('view',[196,79],[196,45],[197,45])
  label('pause',111,145);line('start',[164,116],[159,121],[159,143])
  label('camera',218,180);line('camera',[182,131],[205,145],[205,166],[249,166],[249,178])
  if(ev.z){
   const w=im[ev.z[0]].width,h=im[ev.z[0]].height
   label(ev.z[0],28,Math.round(51-h/2))
   line('z',[112,79],[112,51],[33+w,51])
  }
  const east=swap?'a':'b',south=swap?'b':'a'
  if(ev.both){
   label(ev.both[0],227,91)
   line('both',[211,108],[220,108],[220,118],[199,118])
   line('both',[220,113],[224,113])
  }else{
   if(ev[east]){
    const id=ev[east][0],y=ev[south]?92:107
    label(id,230,y-Math.floor(im[id].height/2));line(east,[211,108],[219,108],[219,y],[226,y])
   }
   if(ev[south]){
    const id=ev[south][0],y=ev[east]?139:118
    label(id,228,y-Math.floor(im[id].height/2))
    line(south,[199,118],[218,118],[218,y],[224,y])
   }
  }
  const mx=i===4?43:i===5?39:64,my=i===4||i===5?166:i===3?169:158
  line('move',[123,125],[mx,125],[mx,my-5])
  if(i===3)label(88,26,169)
  else if(i===4){
   label(94,29,168);label(93,58,166);label(95,37,187);label(92,58,186);label(96,37,207);label(91,58,206)
  }else if(i===5){
   label(94,25,173);label(98,54,170);label(95,33,191);label(96,33,204);label(99,54,196)
  }else label(80,29,158)
  for(const {id,pts} of routes){
   const lit=id===high
   for(const offset of [0.85,0]){
    g.beginPath()
    pts.forEach(([x,y],n)=>g[n?'lineTo':'moveTo'](x+.5+offset,y+.5+offset))
    g.lineWidth=lit?1.6:0.8;g.lineJoin='round';g.lineCap='round'
    g.strokeStyle=offset?dark:lit?gold:white;g.stroke()
   }
   if(lit){g.beginPath();g.arc(pts[0][0]+.5,pts[0][1]+.5,1.85,0,Math.PI*2);g.fillStyle=gold;g.fill()}
  }
  g.restore()
 }
 return draw
}

module.exports=controllerHelp
