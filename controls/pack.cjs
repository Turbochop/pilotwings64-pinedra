// Optional authoring tool. The normal build reads the checked-in custom
// artwork. Use the matched US image only to calculate donor coordinates
// for the background cutouts and the dimensions of the caption boxes.
const fs=require('node:fs'),assert=require('node:assert/strict'),z=require('node:zlib')
const {createCanvas,loadImage}=require('@napi-rs/canvas')
const rom=fs.readFileSync(process.argv[2])
assert.equal(require('node:crypto').createHash('sha256').update(rom).digest('hex'),
 '32e3056e854bda2e1d79ce5d050548ffcdef51003aacb0a0fd0328c70eff31b2')
process.chdir(__dirname)
function mio(raw) {
 assert.equal(raw.toString('ascii',0,4),'MIO0')
 let src=raw.readUInt32BE(8),lit=raw.readUInt32BE(12), out=Buffer.alloc(raw.readUInt32BE(4)),i=0
 for(let j=0;i<out.length;j++){
  if(raw[16+(j>>3)]&(128>>(j&7)))out[i++]=raw[lit++]
  else{let p=raw.readUInt16BE(src);src+=2;let d=(p&4095)+1;for(let k=0;k<3+(p>>12);k++){out[i]=out[i-d];i++}}
 }
 return out
}

function donorsFor(data){
 const offsets=[]
 const w=320,h=239
 const clean=Buffer.from(data),mask=new Uint8Array(w*h),illegal=new Uint8Array(w*h)

 const blue=new Set()
 for(let y=0;y<h;y++)for(let x=0;x<w;x++)if(y<=17||y>181||x<24||x>290)blue.add(data.readUInt32BE((y*w+x)*4))
 const mark=(x,y,r)=>{for(let j=y-r;j<=y+r;j++)for(let k=x-r;k<=x+r;k++)mask[j*w+k]=1}
 for(let y=18;y<182;y++)for(let x=25;x<290;x++){
  const i=4*(y*w+x)
  if(!blue.has(data.readUInt32BE(i)) || (x>=94&&x<=217&&y>=62&&y<179&&data[i+2]<40))mark(x,y,2)
 }
 // Blank any interiors surrounded by masked controller pixels.
 for(let y=62;y<179;y++){
  let a=95,b=217;while(a<b&&!mask[y*w+a])a++;while(b>a&&!mask[y*w+b])b--
  if(b-a>7)mask.fill(1,y*w+a,y*w+b+1)
 }
 const D=8, overlap=3
 for(let y=0;y<h;y++)for(let x=0;x<w;x++)if(mask[y*w+x])
  for(let dy=-D-overlap;dy<=overlap;dy++)illegal.fill(1,(y+dy)*w+x-D-overlap,(y+dy)*w+x+overlap+1)
 const donors=[]
 for(let y=overlap;y<h-D-overlap;y++)for(let x=overlap;x<w-D-overlap;x++)if(!illegal[y*w+x])donors.push(y*w+x)
 let seed=7805
 function rand(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed}
 for(let y=11;y<185;y+=D)for(let x=20;x<292;x+=D){
  const dest=y*w+x,holes=[],border=[]
  for(let dy=-overlap;dy<D+overlap;dy++)for(let dx=-overlap;dx<D+overlap;dx++){
   const j=dy*w+dx
   if(!mask[dest+j])border.push(j)
   else if(dy>=0&&dy<D&&dx>=0&&dx<D)holes.push(j)
  }
  if(!holes.length)continue
  let best=Infinity,pick=0
  for(let it=0;it<1550;it++){
   const source=donors[rand()%donors.length]
   let cost=0
   for(const j of border){const ds=clean[4*(dest+j)+2]-data[4*(source+j)+2];cost+=ds*ds;if(cost>=best)break}
   if(cost<best){best=cost;pick=source}
  }
  offsets.push([dest,pick])
  for(const j of holes){data.copy(clean,(dest+j)*4,(pick+j)*4,(pick+j)*4+4);mask[dest+j]=0}
 }
 assert(!mask.includes(1))

 return offsets
}

async function pack(){
 const tex=mio(rom.subarray(0x47fbec)),data=Buffer.alloc(320*239*4)
 for(let i=0;i<320*239;i++){
  const a=tex.readUInt16BE(14+((2*i)^((Math.floor(i/320)&1)*4)))
  for(let c=0;c<3;c++){let u=a>>(11-5*c)&31;data[4*i+c]=(u<<3)|(u>>2)}
  data[4*i+3]=a&1?255:0
 }
 const tiles=donorsFor(data)
 const im={brand:await loadImage('brand.png')},labels={current:[]}
 // The 25 captions are consecutive UVBT entries, each with a PAD chunk.
 let offset=0x4b0e58
 for(let id=77;id<=101;id++){
  const raw=mio(rom.subarray(offset+52))
  im[id]={width:raw.readUInt16BE(4),height:raw.readUInt16BE(8)}
  offset+=rom.readUInt32BE(offset+4)+8
 }
 const draw=require('./display.js')(im,createCanvas,(key,x,y)=>{
  const id=({pause:1,view:2,camera:3})[key]||key
  labels.current.push([id,x,y])
 })
 const target=createCanvas(640,480),g=target.getContext('2d')
 const layers=[],positions=[]
 function picture(i,pose,ear){
  labels.current=[]
  draw(target,i,pose,ear)
  return Buffer.from(g.getImageData(0,0,640,480).data)
 }
 // Store only visible runs of the custom art, indexed in the 640 x 480 page.
 for(let i=0;i<7;i++){
  let b=picture(i),out=[]
  positions.push(labels.current)
  for(let p=0;p<640*480;){
   if(!b[p*4+3]){p++;continue}
   let a=p
   while(p<640*480&&b[p*4+3])p++
   let h=Buffer.alloc(8);h.writeUInt32LE(a);h.writeUInt32LE(p-a,4)
   out.push(h,b.subarray(4*a,4*p))
  }
  layers.push(Buffer.concat(out))
 }
 // Retain guard texels for linear filtering on both moving parts.
 let eye=[],ears=Buffer.alloc(128*128*4)
 for(let j=0;j<6;j++)for(let phase of ['look','lead','lift','half','shut']){
  const b=picture(0,j+'/'+phase)
  for(let y=136;y<168;y++)eye.push(b.subarray(4*(y*640+240),4*(y*640+376)))
 }
 for(const [slot,offset] of [1,2,3,-1].entries()){
  const b=picture(0,'0/look',offset)
  for(let y=0;y<64;y++){
   const j=((y+44)*640+324)*4,d=((y+(slot>>1)*64)*128+(slot&1)*64)*4
   b.copy(ears,d,j,j+256)
  }
 }
 const meta={tiles,positions,sizes:layers.map(a=>a.length)}
 fs.writeFileSync('panels.z',z.deflateSync(Buffer.concat([
    Buffer.from(JSON.stringify(meta)+'\n'),...layers,...eye,ears]),{level:9}))
 console.log(tiles.length,'copy locations,',positions.map(p=>p.length),'captions, no cartridge pixels')
}
pack().catch(e=>{console.error(e);process.exitCode=1})
