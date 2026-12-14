'use strict';
// Q119 only. Native one-mip BC3: no queue, GitHub, import, deployment or ImageGen.
// Usage from this private folder: node restore_q119.cjs inputs candidate
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {execFileSync}=require('node:child_process'),crypto=require('node:crypto');
const [root,out]=process.argv.slice(2);
assert(root && out && path.resolve(root)!==path.resolve(out));
const sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const pin={
  'source.dds':'2336da3c2d08d1bfb99e3a8612a3fe7d39f9c852d7da433204c8d4a19b49c552',
  'A192R_SOURCE_READABLE.png':'dac3d5673d99451f2984f071033d7766774d5ec384cbd51e85035f1dcadb3e1c',
  'A192R_CLEAN_PLATE.png':'a51c74d129d8cb6fe92046926e93686a9be20c3b8b040c36c03fed685b4e509e',
  'A192R_SOURCE_TEXT_MASK.png':'d41e9ad783605bc4e9a287ac426796d16ae694d209112391c42b572c7e146fb3',
  'Q119_e9d31b675f66d275_source_k.png':'24cc6910824e5589fe72669bf3f0a605fc6316bf8f482c0071c9a57ceb92008b',
  'task.json':'60670db3893fbae08ae49b3ae88ff4d201f44ffa7a59912c313185f019755bb6'
};
function read(n){const b=fs.readFileSync(path.join(root,n));assert.equal(sha(b),pin[n],n);return b;}
function write(n,b){const p=path.join(out,n);fs.mkdirSync(path.dirname(p),{recursive:true});if(fs.existsSync(p))assert.equal(sha(fs.readFileSync(p)),sha(b),'would overwrite different output: '+p);else fs.writeFileSync(p,b,{flag:'wx'});return fs.readFileSync(p);}
const magick=(a,b)=>execFileSync('magick',a,{input:b,maxBuffer:18<<20});
const readPNG=(n,args=[])=>magick(['PNG:-',...args,'-depth','8','rgba:-'],read(n));
const source=read('source.dds'), task=JSON.parse(read('task.json'));
const W=2048,H=256,N=W*H;
assert.deepEqual([12,16,20,28,76,80].map(k=>source.readUInt32LE(k)),[H,W,N,1,32,4]);
assert.equal(source.length,128+N);assert.equal(source.toString('ascii',84,88),'DXT5');
assert.equal(task.source_dds_sha256,sha(source));assert.equal(task.candidate_dds_sha256,sha(source));
assert(task.source_unchanged && task.retained_baseline && !task.painted.length);
assert.equal(task.target,'textures/load/spr_sprani_selector_cvt_Exst/F6811E94_512x64.dds');
assert.equal(task.orientation,'FLIPY');assert.equal(task.holds.length,2);
for(const h of task.holds){assert.equal(h.english,'Time Attack Mode');assert.equal(h.korean,'타임 어택 모드');}
const roi=[390,54,1632,200]; // sampled source glyph+effects, readable, half-open
const rawROI=[390,56,1632,202], inside=(x,y)=>x>=390 && x<1632 && y>=54 && y<200;
const P=(x,y)=>x+y*W;
const mirror=b=>{let z=Buffer.alloc(b.length);for(let y=0;y<H;y++)b.copy(z,(H-1-y)*W*4,y*W*4,(y+1)*W*4);return z;}
const rgb565=([r,g,b])=>(Math.round(31*r/255)<<11)|(Math.round(63*g/255)<<5)|Math.round(31*b/255);
function rgb888(c){const r=c>>>11,g=(c>>>5)&63,b=c&31;return [(r<<3)|(r>>>2),(g<<2)|(g>>>4),(b<<3)|(b>>>2)];}
function rp(a,b){const p=rgb888(a),q=rgb888(b);return [p,q,p.map((v,c)=>Math.floor((2*v+q[c])/3)),p.map((v,c)=>Math.floor((v+2*q[c])/3))];}
function ap(a,b){const n=a>b?7:5,r=[a,b];for(let j=1;j<n;j++)r.push(Math.floor(((n-j)*a+j*b)/n));if(n===5)r.push(0,255);return r;}
const ai=(v,i)=>Math.floor(v/2**(i*3))&7;
function eachBlock(fn){for(let y=0,o=128;y<H;y+=4)for(let x=0;x<W;x+=4,o+=16)fn(o,x,y);}
function decode(raw){
 const dst=Buffer.alloc(4*N);
 eachBlock((o,x,y)=>{
  const idx=raw.readUIntLE(o+2,6),ci=raw.readUInt32LE(o+12),aa=ap(raw[o],raw[o+1]),cc=rp(raw.readUInt16LE(o+8),raw.readUInt16LE(o+10));
  for(let i=0;i<16;i++){
   const j=P(x+i%4,H-1-y-(i>>2))*4,p=cc[ci>>>(2*i)&3];
   dst[j]=p[0];dst[j+1]=p[1];dst[j+2]=p[2];dst[j+3]=aa[ai(idx,i)];
  }
 });
 return dst;
}
const src=decode(source),plate=readPNG('A192R_CLEAN_PLATE.png'),sm=readPNG('A192R_SOURCE_TEXT_MASK.png');
assert(src.equals(readPNG('A192R_SOURCE_READABLE.png')),'full DDS decode must independently match archived native source');
let owned=0,protectedCount=0;
for(let i=0;i<N;i++){
 const claimed=inside(i%W,Math.floor(i/W));assert.equal(!!sm[4*i],!!src[4*i+3]);assert.equal(plate[4*i+3],0);
 if(src[4*i+3]){owned++;assert(claimed);}
 if(claimed)assert.equal(plate.readUInt32LE(i*4),0);
 else{protectedCount++;assert.equal(plate.readUInt32LE(i*4),src.readUInt32LE(i*4));}
}
assert.equal(owned,152215);
// Read measured vertical radiance of the English T from matching columns.
// Distance 0 is the dark contour; outer white alpha is sampled, not a fresh typeface.
const alpha=Array.from({length:15},(_,d)=>src[P(460,67-d)*4+3]);
assert.deepEqual(alpha,[250,236,223,204,181,157,123,100,72,48,32,17,8,2,0]);
let columns=0;for(let x=418;x<499;x++)if(alpha.every((a,d)=>a===src[4*P(x,67-d)+3]))columns++;
assert(columns>=20);
const bname='Q119_e9d31b675f66d275_source_k.png';
const brush=readPNG(bname,['-crop','2112x384+36+156','+repage','-filter','Triangle','-resize','770x140']);
assert.equal(brush.length,770*140*4);assert.equal(2112*140,384*770);
const ideal=Buffer.from(plate),ink=Buffer.alloc(N),dist=new Uint16Array(N);dist.fill(65535);
let nInk=0,nGlow=0;
for(let y=0;y<140;y++)for(let x=0;x<770;x++){
 const j=(y*770+x)*4, i=P(626+x,57+y);
 if(brush[j+3]<=127||brush[j+2]>=165)continue;
 ink[i]=1;nInk++;brush.copy(ideal,i*4,j,j+4);
}
assert(nInk>=68000 && nInk<69000);
// Only the 3 occupied letter clusters can seed white keyline/halo. The rejected
// white slab around older A lettering and Q119_470c... background are never used.
const ds=[];for(let y=-13;y<=13;y++)for(let x=-13;x<=13;x++){const d=x*x+y*y;if(d<196)ds.push([x+y*W,d]);}
for(let i=0;i<N;i++)if(ink[i]&&!(ink[i-1]&&ink[i+1]&&ink[i-W]&&ink[i+W])){
 for(const [off,d] of ds)if(!ink[i+off]&&dist[i+off]>d)dist[i+off]=d;
}
for(let i=0;i<N;i++)if(!ink[i]&&dist[i]<196){
 const d=Math.sqrt(dist[i]),k=Math.floor(d),a=Math.round(alpha[k]+(d-k)*(alpha[k+1]-alpha[k]));if(!a)continue;
 const x=i%W,y=Math.floor(i/W),j=((y-57)*770+x-626)*4;
 // Preserve the PNG's antialiased rim colors up to two texels from its navy border.
 if(d<2&&x>=626&&x<1396&&y>=57&&y<197&&brush[j+3]>127)brush.copy(ideal,i*4,j,j+3);
 else ideal.fill(255,4*i,4*i+3);
 ideal[4*i+3]=a;nGlow++;
}
function stats(b,cut=1){
 let l=W,t=H,r=0,bt=0,n=0,bright=0;
 for(let i=0;i<N;i++){
  let k=i*4,x=i%W,y=Math.floor(i/W);
  if(b[k+3]>=16&&Math.min(b[k],b[k+1],b[k+2])>=215)bright++;
  if(b[k+3]<cut)continue;
  n++;l=Math.min(l,x);r=Math.max(r,x+1);t=Math.min(t,y);bt=Math.max(bt,y+1);
 }
 return {bbox:[l,t,r,bt],n,bright};
}
assert.deepEqual(stats(src),{bbox:roi,n:152215,bright:38689});
function blockAlpha(cols){
 const vals=[...new Set(cols.map(c=>c[3]))].sort((a,b)=>a-b);
 if(vals.length===1)return [vals[0],vals[0],0];
 let lo=vals[0],hi=vals.at(-1),minPos=lo||vals[1],maxMid=hi===255?vals.at(-2):hi;
 const candidates=[[hi,lo],[minPos,hi],[minPos,maxMid],[lo,hi],[0,hi],[hi,0],[maxMid,minPos]];
 let bestScore=Infinity,best;
 for(const [a,b] of candidates){
  let ix=0,total=0,peak=0,pal=ap(a,b);
  for(let i=0;i<16;i++){
   const t=cols[i][3];let sel=-1,e=256;
   for(let j=0;j<8;j++)if((t===0)===(pal[j]===0)){
    const v=Math.abs(t-pal[j]);if(v<e){e=v;sel=j;}
   }
   if(sel<0){peak=Infinity;break;}
   ix+=sel*2**(3*i);total+=e*e;peak=Math.max(peak,e);
  }
  const score=peak*2000000+total;
  if(score<bestScore){bestScore=score;best=[a,b,ix];}
 }
 assert(best);return best;
}
function blockRGB(cols){
 const codes=[...new Set(cols.filter(c=>c[3]>0).map(rgb565))].sort((a,b)=>a-b);
 if(codes.length<=1)return [codes[0]||0,codes[0]||0,0];
 let best,score=Infinity;
 // A native 4x4 core consists of either white→navy or navy→orange, never
 // a new swatch. Search only endpoint pairs from this specific block.
 for(let i=0;i<codes.length;i++)for(let j=0;j<i;j++){
  const pal=rp(codes[i],codes[j]);let bits=0,peak=0,total=0;
  for(let k=0;k<16;k++){
   const c=cols[k];if(!c[3])continue;
   let sel=-1,e=Infinity,top=0;
   for(let m=0;m<4;m++){
    const p=pal[m],r=Math.abs(c[0]-p[0]),g=Math.abs(c[1]-p[1]),b=Math.abs(c[2]-p[2]);
    const ma=Math.max(r,g,b),sse=r*r+g*g+b*b,v=ma*ma*2+sse;
    if(v<e){e=v;sel=m;top=ma;}
   }
   if(c[3]>=16)peak=Math.max(peak,top);
   total+=e;bits+=sel*2**(2*k);
  }
  const cost=(Math.max(0,peak-48)**2)*1000000+peak**2*4+total;
  if(cost<score){score=cost;best=[codes[i],codes[j],bits];}
 }
 return best;
}
function encode(raw,o,cols){
 if(cols.every(c=>!c[3])){raw.fill(0,o,o+16);return;}
 const [a,b,idx]=blockAlpha(cols),[p,q,ci]=blockRGB(cols);
 raw[o]=a;raw[o+1]=b;raw.writeUIntLE(idx,o+2,6);
 raw.writeUInt16LE(p,o+8);raw.writeUInt16LE(q,o+10);raw.writeUInt32LE(ci,o+12);
}
const raw=Buffer.from(source),counts={full:0,partial:0,outside:0,changed_partial:0,cleared_boundary_texels:0};
eachBlock((o,x,y)=>{
 const allowed=[],cols=[];
 for(let i=0;i<16;i++){
  const xx=x+i%4,yy=H-1-y-(i>>2),j=4*P(xx,yy);
  if(inside(xx,yy))allowed.push(i);
  cols.push(ideal.subarray(j,j+4));
 }
 if(!allowed.length){counts.outside++;return;}
 if(allowed.length===16){counts.full++;encode(raw,o,cols);return;}
 counts.partial++;assert(cols.every(c=>!c[3]));
 const before=source.readUIntLE(o+2,6),pal=ap(raw[o],raw[o+1]),zero=pal.indexOf(0);
 let bits=before;
 for(const i of allowed){
  const was=ai(before,i);if(pal[was]===0)continue;
  assert(zero>=0);bits+=(zero-was)*2**(i*3);counts.cleared_boundary_texels++;
 }
 if(bits!==before){counts.changed_partial++;raw.writeUIntLE(bits,o+2,6);}
});
assert.deepEqual([counts.full,counts.partial,counts.outside],[11160,347,21261]);
function verify(b){
 assert.equal(b.length,source.length);assert(b.subarray(0,128).equals(source.subarray(0,128)));
 const actual=decode(b);
 let peak=0,aPeak=0,n=0,na=0,over64=0,over40=0,peakPos=[],overPos=[];
 eachBlock((o,x,y)=>{
  let n=0;for(let i=0;i<16;i++)if(inside(x+i%4,H-1-y-(i>>2)))n++;
  if(!n)assert(b.subarray(o,o+16).equals(source.subarray(o,o+16)));
  else if(n<16){
   assert(b.subarray(o,o+2).equals(source.subarray(o,o+2)));
   assert(b.subarray(o+8,o+16).equals(source.subarray(o+8,o+16)));
   for(let i=0;i<16;i++)if(!inside(x+i%4,H-1-y-(i>>2)))assert.equal(ai(b.readUIntLE(o+2,6),i),ai(source.readUIntLE(o+2,6),i));
  }
 });
 for(let j=0;j<N*4;j+=4){
  const x=j/4%W,y=Math.floor(j/(4*W)),old=src.readUInt32LE(j),now=actual.readUInt32LE(j);
  if(!inside(x,y)){assert.equal(now,old);continue;}
  if(old!==now)n++;if(src[j+3]!==actual[j+3])na++;
  assert.equal(!!actual[j+3],!!ideal[j+3]);
  const da=Math.abs(ideal[j+3]-actual[j+3]);aPeak=Math.max(aPeak,da);if(da>40)over40++;
  if(ideal[j+3]<16)continue;
  const q=Math.max(...[0,1,2].map(k=>Math.abs(ideal[j+k]-actual[j+k])));
  if(q>peak){peak=q;peakPos=[x,y];}
  if(q>64){over64++;if(overPos.length<4)overPos.push([x,y]);}
 }
 const s=stats(actual),[l,t,r,bt]=s.bbox,margins=[l-390,t-54,1632-r,200-bt];
 const data={...s,alpha16:stats(actual,16),margins,n,na,peak,aPeak,peakPos,over64,over40,overPos};
 console.log({counts,columns,nInk,nGlow,data});
 assert(margins.every(v=>v>=3));assert.equal(over64+over40,0);
 assert(s.bright>0);
 return {actual,data};
}
const initial=verify(raw);
const actualFile=write(task.target,raw),{actual,data}=verify(actualFile);
assert.equal(sha(actualFile),sha(raw));
for(const [n,b] of Object.entries({SOURCE:src,CLEAN:plate,BRUSH:ideal,READABLE:actual,RAW:mirror(actual)})){
 const enc=magick(['-size','2048x256','-depth','8','rgba:-','-strip','PNG32:-'],b);
 const saved=write('qa/'+n+'.png',enc);
 assert(magick(['PNG:-','-depth','8','rgba:-'],saved).equals(b));
}
const receipt={
 scope:'OFFLINE_TEST_ONLY',base_commit:'c03151f87e25946f5d666214bd27a28c3acc8619',
 prior:{run:45530926148,repair_artifact:14986748708,vision_artifact:14985979823,task:task.task_id,
  manifest_sha256:'73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977',
  retained_unmodified_source:true,prior_sha256:sha(source),prior_holds:task.holds},
 controller:'A',owner_and_lease_changed:false,target:task.target,
 translation:{source:'Time Attack Mode',korean:'타임 어택 모드',physical_labels:1,duplicate_hold_records:2,
  transcription:'localization/graphics/transcriptions.jsonl : index 119 / transcribed_reviewed'},
 source_layout:{format:'DXT5',mips:1,width:W,height:H,header_identical:true,orientation:'FLIPY',
  readable_effect:roi,raw_effect:rawROI,owned_alpha_positive:owned,protected_outside:protectedCount},
 reconstruction:{inputs_sha256:pin,source_mask_matches_all_alpha:true,retained_clean_plate:true,
  contain_input_crop:[36,156,2148,540],contain_pixels:[770,140],readable_xy:[626,57],
  scale:'35/96 isotropic',glyphs:'Q119_e9d31b675f66d275_source_k.png only; 3 word groups, no glyph redraw',
  words_ink:nInk,halo_ink:nGlow,halo_source:'native readable T x=460; y=67 down to 53; matched column count '+columns,
  measured_alpha:alpha,brush_rgba_sha256:sha(ideal),legacy_font_and_old_DDS_reused:false},
 native_dds:{sha256:sha(actualFile),size:actualFile.length,block_partition:counts,decoded:data,
  decoded_vs_ideal_alpha_support_difference:0,source_clean_residue:0,alpha_changes_outside:0,
  rgba_changes_outside:0,partial_rgb_or_endpoints_changed:0,outside_indices_changed:0},
 runtime_validation:'UNTESTED',c1:'PENDING',c3:'NOT_RUN',release_approved:false,
 deployment:false,queue_registration:false,script_sha256:sha(fs.readFileSync(__filename))
};
write('receipt.json',Buffer.from(JSON.stringify(receipt,null,2)+'\n'));
console.log(task.target,sha(actualFile),receipt.script_sha256);
