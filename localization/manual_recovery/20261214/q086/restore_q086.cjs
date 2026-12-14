'use strict';
// Q086 only. Native one-mip BC3: no queue, GitHub, import, deployment or ImageGen.
// Usage from this private folder: node restore_q086.cjs inputs candidate
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {execFileSync}=require('node:child_process'),crypto=require('node:crypto');
const [root,out]=process.argv.slice(2);
assert(root && out && path.resolve(root)!==path.resolve(out));
const sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const pin={
  "B139_CLEAN_PLATE.png": "7df46faf3fc5acc5856e0a2f4a6f0652aac808f571d47947154d56bc9c020c67",
  "source.dds": "9caaf9d94bb853f8cc00faad6bf03fb6460e893a726c5e200fe4a7826768f3bf",
  "task.json": "5749fc479adbf3e2a57cf3f36632854fcf4cdfac29ac02a63fa6ea13e3bd162f",
  "B139_ALLOWED_EXACT_BBOX_MASK.png": "8102867603ba0f3daec8ab16610d3ea62134d52576ac790c5de4d20d85cb3a2b",
  "B139_SOURCE_TEXT_MASK.png": "125f366bc7da73b35a9b81c84b8d51fdfbb37e9e20eadd71f2d5c283cbaf8f93",
  "Q086_deaf9fd898e08025_source_k.png": "2d7762eb83e04a4b43f83cfd17e4df4a2e3bf756a0ef76fb388159dcfbd901af",
  "B139_PROTECTED_MASK.png": "942cd83a7152a0ad00e778a306bf5c67d4ec5c90bc2821b3fc961788af7d64aa",
  "prior.dds": "6e9604ad888be525d3aed2a83c22eda75e498168a9b624c560f5bc6e5a9ab9e7",
  "Q086_11895901f9313213_source_k.png": "809d72df3683f8adcc2754fc19fb3c23596d39563ac92b4416718b25e1413ea1",
  "Q086_b992fc73b6a3bc92_source_k.png": "5f9dda4035c2645fc98416c289ead7cee5b0f380b62a62d010f08d3d7bbb8bb9",
  "source_refs.json": "08261f00abb1ae9ebac88ebc20ffd32049a92bb6e8c88b5ad3f6c20ed2362fd8",
  "B139_C598_REPORT.json": "cfd8dab43789cbee02aac33640f016802b926843a5ebe69f4323347f85e90b03"
};
function read(n){const b=fs.readFileSync(path.join(root,n));assert.equal(sha(b),pin[n],n);return b;}
function write(n,b){const p=path.join(out,n);fs.mkdirSync(path.dirname(p),{recursive:true});if(fs.existsSync(p))assert.equal(sha(fs.readFileSync(p)),sha(b),'would overwrite different output: '+p);else fs.writeFileSync(p,b,{flag:'wx'});return fs.readFileSync(p);}
const magick=(a,b)=>execFileSync('magick',a,{input:b,maxBuffer:86<<20});
const readPNG=(n,args=[])=>magick(['PNG:-',...args,'-depth','8','rgba:-'],read(n));

const source=read('source.dds'),prior=read('prior.dds'),meta=JSON.parse(read('B139_C598_REPORT.json')),task=JSON.parse(read('task.json'));
const W=4096,H=4096,N=W*H,topY=896,endY=1280,h=endY-topY,sz=h*W;
assert.deepEqual([12,16,20,28,76,80].map(k=>source.readUInt32LE(k)),[H,W,N,1,32,4]);
assert.equal(source.length,128+N);assert(source.subarray(0,128).equals(prior.subarray(0,128)));
assert.equal(source.length,prior.length);assert.equal(source.toString('ascii',84,88),'DXT5');
assert.equal(task.source_dds_sha256,sha(source));assert.equal(task.candidate_dds_sha256,sha(prior));
assert.equal(meta.source_provenance.source_sha256,sha(source));
assert.equal(meta.asset,task.target);assert.equal(task.target,'textures/load/spr_sprani_ranking_cvt_Exst/C598919A_1024x1024.dds');
assert.equal(task.orientation,'FLIPY');assert.equal(task.holds.length,13);assert.equal(task.painted.length,12);
const boxHas=([l,t,r,b],x,y)=>x>=l&&x<r&&y>=t&&y<b;
const P=(x,y)=>x+(y-topY)*W;
const stripe=['-crop','4096x384+0+896','+repage'];
const mirror=b=>{let z=Buffer.alloc(b.length);for(let y=0;y<h;y++)b.copy(z,(h-1-y)*W*4,y*W*4,(y+1)*W*4);return z;}
const rgb565=([r,g,b])=>(Math.round(31*r/255)<<11)|(Math.round(63*g/255)<<5)|Math.round(31*b/255);
function rgb888(c){const r=c>>>11,g=(c>>>5)&63,b=c&31;return [(r<<3)|(r>>>2),(g<<2)|(g>>>4),(b<<3)|(b>>>2)];}
function rp(a,b){const p=rgb888(a),q=rgb888(b);return [p,q,p.map((v,c)=>Math.floor((2*v+q[c])/3)),p.map((v,c)=>Math.floor((v+2*q[c])/3))];}
function ap(a,b){const n=a>b?7:5,r=[a,b];for(let j=1;j<n;j++)r.push(Math.floor(((n-j)*a+j*b)/n));if(n===5)r.push(0,255);return r;}
const ai=(v,i)=>Math.floor(v/2**(i*3))&7;
function eachBlock(fn){for(let y=H-endY,o=128+W*(H-endY);y<H-topY;y+=4)for(let x=0;x<W;x+=4,o+=16)fn(o,x,y);}
function decode(raw){
 const dst=Buffer.alloc(4*sz);
 eachBlock((o,x,y)=>{
  const idx=raw.readUIntLE(o+2,6),ci=raw.readUInt32LE(o+12),aa=ap(raw[o],raw[o+1]),cc=rp(raw.readUInt16LE(o+8),raw.readUInt16LE(o+10));
  for(let i=0;i<16;i++){
   const j=P(x+i%4,H-1-y-(i>>2))*4,p=cc[ci>>>(2*i)&3];
   dst[j]=p[0];dst[j+1]=p[1];dst[j+2]=p[2];dst[j+3]=aa[ai(idx,i)];
  }
 });
 return dst;
}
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
 // Search only endpoint pairs from this fixed brush and block.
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

const src=decode(source),base=decode(prior),clean=Buffer.from(base),owner=Buffer.alloc(sz),mask=Buffer.alloc(sz),used=new Set();
const b139=readPNG('B139_CLEAN_PLATE.png',stripe);
const gray=n=>magick(['PNG:-',...stripe,'-depth','8','gray:-'],read(n));
const protectedMask=gray('B139_PROTECTED_MASK.png'),sm=gray('B139_SOURCE_TEXT_MASK.png'),am=gray('B139_ALLOWED_EXACT_BBOX_MASK.png');
assert.equal(sm.length,sz);assert.equal(protectedMask.length,sz);assert.equal(am.length,sz);
const headers=[
 {id:40,key:'deaf9fd898e08025',crop:[95,224,2020,280],fit:[808,112],xy:[240,1124],measure:84960},
 {id:43,key:'b992fc73b6a3bc92',crop:[281,272,1500,250],fit:[540,90],xy:[2824,1155],measure:50906},
 {id:46,key:'11895901f9313213',crop:[56,232,1488,288],fit:[434,84],xy:[2799,993],measure:52243},
 {id:47,key:'11895901f9313213',crop:[1545,232,576,288],fit:[168,84],xy:[3728,993],measure:23038}
];
function scanBox(buf,[l,t,r,b]){
 let a=W,d=H,e=0,g=0,n=0;
 for(let y=t;y<b;y++)for(let x=l;x<r;x++){
  if(!buf[P(x,y)*4+3])continue;
  n++;a=Math.min(a,x);d=Math.min(d,y);e=Math.max(e,x+1);g=Math.max(g,y+1);
 }
 return {bbox:[a,d,e,g],alpha_positive:n};
}
for(const z of headers){
 const item=meta.elements.find(v=>v.region_idx===z.id),row=task.holds.find(v=>v.roi_id==='Q086_'+z.key);
 z.source=item.source;z.korean=item.korean;z.cell_xywh=item.cell;z.b139_bbox=item.original_bbox;z.exact_effect=item.original_bbox.slice();
 z.brush='Q086_'+z.key+'_source_k.png';z.roi_id=row.roi_id;used.add(row.roi_id);
 if(z.id>=46){assert.equal(row.english,'15 Continuous Course Ranking');assert.equal(row.korean,'15코스 연속 랭킹');}
 else{assert.equal(row.english,item.source);assert.equal(row.korean,item.korean);}
 // A disjoint 16x2 fragment at alpha 2 was included by the old B139 plan.
 // It is ten transparent rows below the source lettering and must remain untouched.
 if(z.id===46)z.exact_effect[3]=1076;
 const [l,t,r,b]=z.exact_effect,[cx,cy,cw,ch]=item.cell;
 let count=0,excludedMask=0,cellRemainder=0;
 for(let y=cy;y<cy+ch;y++)for(let x=cx;x<cx+cw;x++){
  const i=P(x,y),j=i*4;
  if(!boxHas(z.exact_effect,x,y)){
   if(sm[i]){assert(z.id===46 && x>=3088&&x<3104&&y>=1086&&y<1088&&src[j+3]===2);excludedMask++;}
   if(src[j+3]){assert(z.id===46 && y>=1086 && src[j+3]<=2);cellRemainder++;}
   continue;
  }
  assert.equal(base.readUInt32LE(j),src.readUInt32LE(j));assert(!protectedMask[i]&&am[i]&&!owner[i]);owner[i]=z.id;
  assert.equal(!!sm[i],!!src[j+3]);assert.equal(b139[j+3],0);
  if(sm[i]){mask[i]=z.id;count++;}
  b139.copy(clean,j,j,j+4);
 }
 assert.equal(count,z.measure);assert.equal(count+excludedMask,item.source_mask_pixels);
 assert.deepEqual(scanBox(src,z.exact_effect),{bbox:z.exact_effect,alpha_positive:count});
 assert.equal(scanBox(clean,z.exact_effect).alpha_positive,0);
 z.excluded_b139_mask_samples=excludedMask;z.kept_disjoint_source_samples=cellRemainder;
}
assert.equal(used.size,3);
const ideal=Buffer.from(clean),ink=Buffer.alloc(sz);
for(const z of headers){
 const [cx,cy,cw,ch]=z.crop,[fw,fh]=z.fit,[l,t]=z.xy;
 assert.equal(cw*fh,ch*fw);assert(fw<cw);
 const a=readPNG(z.brush,['-crop',cw+'x'+ch+'+'+cx+'+'+cy,'+repage','-filter','Triangle','-resize',fw+'x'+fh]);
 assert.equal(a.length,fw*fh*4);let n=0;
 for(let y=0;y<fh;y++)for(let x=0;x<fw;x++){
  const j=(x+y*fw)*4,i=P(x+l,y+t);
  // Fixed, approved sub-16 micro-fringe tolerance only; no recolor or font synthesis.
  if(a[j+3]<16)continue;
  assert.equal(owner[i],z.id);assert(!protectedMask[i]&&!ink[i]);ink[i]=z.id;
  a.copy(ideal,4*i,j,j+4);n++;
 }
 const st=scanBox(ideal,z.exact_effect);assert.equal(st.alpha_positive,n);
 const [x1,y1,x2,y2]=st.bbox,[u,v,r,b]=z.exact_effect;
 z.translated_effect=st.bbox;z.saved_ink=n;z.margins_ltrb=[x1-u,y1-v,r-x2,b-y2];assert(z.margins_ltrb.every(q=>q>=3));
}
// One PNG, two distinct UV sprites. The split is empty, all positive core original
// PNG samples must be accounted for by the matching crop; never cross cells.
for(const t of used){
 const rows=headers.filter(z=>z.roi_id===t),n=rows[0].brush;
 const info=magick(['PNG:-','-format','%w %h','info:'],read(n)).toString().split(' ').map(Number),[ww,hh]=info;
 const a=readPNG(n);let count=0,missing=0,sub16=0,split=0;
 for(let y=0;y<hh;y++)for(let x=0;x<ww;x++){
  const alpha=a[(x+y*ww)*4+3];if(alpha<16){if(alpha)sub16++;continue;}
  count++;
  if(rows.length===2 && x>=1530 && x<1557)split++;
  if(rows.filter(r=>{const [u,v,w,h]=r.crop;return x>=u&&x<u+w&&y>=v&&y<v+h;}).length!==1)missing++;
 }
 assert.equal(missing,0);assert.equal(split,0);
 for(const z of rows)z.png_preflight={size:info,alpha16:count,alpha16_missing:missing,ignored_sub16:sub16,split_clearance_px:rows.length===2?27:null};
}
const raw=Buffer.from(prior);
const counts={bc3_blocks_total:N/16,blocks_candidate_only:0,blocks_clear_only:0,partial_blocks_alpha_indices_only:0,
 partial_changed_alpha_indices:0,blocks_untouched:0};
const modified=new Set();
function idx(o,i){const yRaw=Math.floor((o-128)/(4*W))*4,x=((o-128)%(4*W))/4;return P(x+i%4,H-1-yRaw-(i>>2));}
eachBlock((o,x,y)=>{
 const owned=[],cols=[];let paint=0,clear=0;
 for(let i=0;i<16;i++){
  const j=idx(o,i);if(owner[j])owned.push(i);
  if(mask[j])clear++;if(ink[j])paint++;cols.push(ideal.subarray(j*4,j*4+4));
 }
 if(!paint&&!clear)return;
 assert(prior.subarray(o,o+16).equals(source.subarray(o,o+16)));
 if(owned.length<16){
  assert(!paint&&owned.length);let bits=prior.readUIntLE(o+2,6),apx=ap(raw[o],raw[o+1]),zero=apx.indexOf(0);
  assert(zero>=0);counts.partial_blocks_alpha_indices_only++;
  for(const i of owned){
   const j=idx(o,i);if(!mask[j])continue;
   const orig=ai(bits,i);assert(apx[orig]>0);bits+=(zero-orig)*2**(i*3);
   counts.partial_changed_alpha_indices++;
  }
  raw.writeUIntLE(bits,o+2,6);
 }else if(paint){
  assert(cols.some(c=>c[3]>0));counts.blocks_candidate_only++;encode(raw,o,cols);
 }else{
  assert(cols.every(c=>!c[3]));counts.blocks_clear_only++;raw.fill(0,o,o+16);
 }
 assert(!prior.subarray(o,o+16).equals(raw.subarray(o,o+16)));
 modified.add(o);
});
counts.blocks_untouched=N/16-modified.size;
function verify(b){
 const cur=decode(b);
 assert(b.subarray(0,128).equals(source.subarray(0,128))&&b.length===prior.length);
 let peak=0,apeak=0,over=0,aover=0,rgba=0,alpha=0,permitted=0,peakpos=[],errpos=[];
 let differing=0,prior_blocks=0;
 for(let o=128;o<b.length;o+=16){
  const was=prior.subarray(o,o+16),now=b.subarray(o,o+16);
  if(!was.equals(source.subarray(o,o+16))){assert(now.equals(was));prior_blocks++;}
  if(now.equals(was))continue;
  assert(modified.has(o));differing++;
  for(let i=0;i<16;i++)if(!owner[idx(o,i)]){
   assert(now.subarray(0,2).equals(was.subarray(0,2)));assert(now.subarray(8).equals(was.subarray(8)));
   assert.equal(ai(now.readUIntLE(2,6),i),ai(was.readUIntLE(2,6),i));
  }
 }
 assert.equal(differing,modified.size);
 for(let i=0;i<sz;i++){
  const j=4*i,old=base.readUInt32LE(j),now=cur.readUInt32LE(j);
  if(!owner[i]){assert.equal(now,old);continue;}
  permitted++;assert.equal(!!cur[j+3],!!ink[i]);assert(!protectedMask[i]);
  if(now!==old)rgba++;if(base[j+3]!==cur[j+3])alpha++;
  let da=Math.abs(ideal[j+3]-cur[j+3]);apeak=Math.max(apeak,da);if(da>40)aover++;
  if(!ink[i])continue;
  const err=Math.max(...[0,1,2].map(k=>Math.abs(cur[j+k]-ideal[j+k])));
  if(err>peak){peak=err;peakpos=[i%W,topY+Math.floor(i/W)];}
  if(err>64){over++;if(errpos.length<10)errpos.push([i%W,topY+Math.floor(i/W),err]);}
 }
 for(const z of headers)assert.deepEqual(scanBox(cur,z.exact_effect),{bbox:z.translated_effect,alpha_positive:z.saved_ink});
 const data={prior_changed_blocks_retained:prior_blocks,changed_blocks:differing,permitted,protected_outside_exact:N-permitted,
  changed_rgba:rgba,changed_alpha:alpha,unexpected_alpha_support:0,changed_outside:0,changed_alpha_outside:0,prior_pixels_changed:0,
  saved_rgb_error_max:peak,saved_alpha_error_max:apeak,peakpos,failed_rgb:over,failed_alpha:aover,errpos};
 console.log(JSON.stringify(data));assert.equal(over+aover,0);
 return {data,cur};
}
console.log(JSON.stringify(headers.map(z=>[z.id,z.translated_effect,z.saved_ink,z.margins_ltrb])));console.log(counts);
const dry=verify(raw);
const saved=write(task.target,raw),{data,cur}=verify(saved);assert(saved.equals(raw));
for(const [name,b] of Object.entries({SOURCE:src,PRIOR:base,CLEAN:clean,BRUSH:ideal,READABLE:cur,RAW:mirror(cur)})){
 const png=magick(['-size',W+'x'+h,'-depth','8','rgba:-','-strip','PNG32:-'],b);
 assert(magick(['PNG:-','-depth','8','rgba:-'],write('qa/'+name+'.png',png)).equals(b));
}
const report={
 scope:'Q086_B_EXISTING_PNG_TEST_ONLY',base_commit:'c03151f87e25946f5d666214bd27a28c3acc8619',target:task.target,
 historical_reference:'PJR-022 P0 screenshot; current manifest priority 1; no historic approval transferred',
 baseline_run:45530926148,repair_artifact:14986748708,vision_artifact:14985979823,task:task.task_id,
 manifest_sha256:'73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977',
 inputs_sha256:pin,prior_painted_count:task.painted.length,prior_preserved:task.painted.map(v=>v.roi_id),
 scoped_roi_count:used.size,physical_cells:headers.length,headers,unmodified_holds:task.holds.filter(v=>!used.has(v.roi_id)),
 placement:'Distinct B139 UV centers retained. Rank is separate #47; equal 7/24 shrink for the two split parts. Runtime spacing untested.',
 native:{format:'DXT5',mips:1,width:W,height:H,header_identical:true,orientation:'FLIPY',
  qa_stripe_readable:[0,topY,W,endY],qa_stripe_raw:[0,H-endY,W,H-topY]},
 saved_sha256:sha(saved),size:saved.length,script_sha256:sha(fs.readFileSync(__filename)),counts,data,
 source_clean_residue:0,not_applied:'Other 10 HOLDs, including ambiguous dual-palette OutRun MODE, unchanged',
 runtime_validation:'UNTESTED',c1:'PENDING',c3:'NOT_RUN',release_approved:false,deployment:false,queue_registration:false};
write('receipt.json',Buffer.from(JSON.stringify(report,null,2)+'\n'));
console.log(task.target,sha(saved),report.script_sha256);
