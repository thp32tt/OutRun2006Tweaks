'use strict';
// TEST_ONLY. Never install; write to a fresh folder. Original and donor must match these pins.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const sha = x => crypto.createHash('sha256').update(x).digest('hex');
const args = process.argv.slice(2);
assert.ok(args.length === 2 || args.length === 3, 'node restore_q054.cjs ORIGINAL.dds CI_DONOR.dds [EMPTY_NEW_FOLDER]');
const s = fs.readFileSync(args[0]), d = fs.readFileSync(args[1]);
assert.equal(sha(s),'61c82072fcc44e9e5f4c6f127d2a29b17abecf5cdb536a5609512246d1ab8d15');
assert.equal(sha(d),'fbd31c135d05a46de4e5b6bda46e6a7dca96fb0889a5a5b033144eb70b07af02');
const target = 'textures/load/Keyboard/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds';
const W=4096,H=2048, read=(p)=>s.readUInt32LE(p);
assert.equal(s.subarray(0,4).toString(),'DDS ');
assert.deepEqual([12,16,28,88,92,96,100,104].map(read),[H,W,1,32,255,65280,16711680,4278190080]);
assert.equal(s.length,128+4*W*H); assert.equal(d.length,s.length);
assert(s.subarray(0,128).equals(d.subarray(0,128)));
const offset = (x,y) => 128+4*((H-1-y)*W+x); // READABLE to stored RAW
const hit=[914,42,1363,118], keep=[918,122,1363,211], sound=[3398,127,3978,205];
const damage=[952,115,1356,118], band=[911,118,1370,122], glyphK=[929,133,1351,192], glyphS=[3448,129,3927,203];
const inside = (x,y,[l,t,r,b]) => l<=x && x<r && t<=y && y<b;
function scan(rect,fn) {
 const [l,t,r,b]=rect;
 for(let y=t;y<b;y++) for(let x=l;x<r;x++) fn(x,y,offset(x,y));
}
function region(buf,rect) {
 const [l,t,r,b]=rect;
 return Buffer.concat(Array.from({length:b-t},(_,dy)=>buf.subarray(offset(l,t+dy),offset(r,t+dy))));
}
function components(rect) { // require a clear one-pixel perimeter, not a clipped flood fill
 const [l,t,r,b]=rect,w=r-l,h=b-t,q=[],seen=new Uint8Array(w*h),out=[];
 scan([l-1,t-1,r+1,b+1],(x,y,p)=>{if(!inside(x,y,rect)) assert.equal(s[p+3],0);});
 scan(rect,(x,y,p)=>{
  const id=(y-t)*w+x-l;
  if(seen[id] || !s[p+3]) return;
  seen[id]=1; q.push(id);
  let left=x,top=y,right=x,bottom=y,pixels=0,diff=0;
  while(q.length) {
   const j=q.pop(),xx=l+j%w,yy=t+Math.floor(j/w),at=offset(xx,yy);
   left=Math.min(left,xx);right=Math.max(right,xx);top=Math.min(top,yy);bottom=Math.max(bottom,yy);
   pixels++;if(read(at)!==d.readUInt32LE(at))diff++;
   for(let dy=-1;dy<=1;dy++) for(let dx=-1;dx<=1;dx++){
    const k=j+dy*w+dx;
    if(!inside(xx+dx,yy+dy,rect)||seen[k]||!s[offset(xx+dx,yy+dy)+3])continue;
    q.push(k); seen[k]=1;
   }
  }
  out.push({xyxy:[left,top,right+1,bottom+1],pixels,prior_changed:diff});
 });
 return out;
}
const protected8=components(hit),owned8=components(keep),second8=components(sound);
assert.deepEqual(protected8.map(x=>[x.pixels,x.prior_changed]),[[7246,107],[7197,159],[13461,333]]);
assert.deepEqual(owned8.map(x=>x.pixels),[11440,15923]);
assert.deepEqual(second8.map(x=>x.pixels),[12935,1,7230,14230]);
scan(band,(_,__,p)=>{assert.equal(s[p+3],0);assert.equal(read(p),d.readUInt32LE(p));});
// Source is authoritative. Clear source-positive samples ONLY inside the two isolated physical
// text masks. The derived native CLEAN is evidence for this reconstruction, not an archived plate.
const clean=Buffer.from(s);
for(const cell of [keep,sound]) scan(cell,(_,__,p)=>{if(s[p+3])clean.writeUInt32LE(0,p);});
const final=Buffer.from(clean);
let restored=0,opaque=0,keepRemnant=0,keepChanges=0,soundChanges=0;
for(let y=0;y<H;y++) for(let x=0,p=offset(0,y);x<W;x++,p+=4){
 const a=read(p),v=d.readUInt32LE(p);
 const first=inside(x,y,keep),second=inside(x,y,sound);
 if(first||second){
  // Exact existing A/B baked glyphs and unchanged edge samples; no new glyph, resample or blending.
  if(v!==a && d[p+3])assert(inside(x,y,first?glyphK:glyphS));
  if(v!==a && !d[p+3])assert(s[p+3]>=16);
  if(v!==a){if(first)keepChanges++;else soundChanges++;}
  if(first && v===a && s[p+3]){assert(s[p+3]<=15);keepRemnant++;}
  if(v!==a || s[p+3]) final.writeUInt32LE(v,p);
 }else if(v!==a){
  assert(inside(x,y,damage) && inside(x,y,hit));
  assert.equal(v,0); assert(s[p+3]>=16);
  restored++;if(s[p+3]===255)opaque++;
 }
}
assert.deepEqual([restored,opaque,keepChanges,soundChanges,keepRemnant],[599,14,28800,40383,116]);
assert(region(final,hit).equals(region(s,hit)));
for(const c of [keep,sound])assert(region(final,c).equals(region(d,c)));
const report={schema:'q054-keyboard-boundary-v1',test_only:true,release_approved:false,runtime:'UNTESTED',
 target,owner:'B',task:'HDAT-7153fa31b865ab6ccaafc147',repair_roi:'Q054_370836955f7d7c71',
 source_commit:'c03151f87e25946f5d666214bd27a28c3acc8619',source_dds_sha256:sha(s),
 CI_run:45530926148,CI_artifact:14986748708,prior_dds_sha256:sha(d),final_dds_sha256:sha(final),
 native:[W,H],orientation:'FLIPY',format:'RGBA32',mip_count:1,header_sha256:sha(s.subarray(0,128)),
 bytes:s.length,protected8,owned8,second8,restored,opaque,damage_readable:damage,damage_raw:[952,1930,1356,1933],
 transparent_separator_readable:band,hit_rgba_sha256:sha(region(final,hit)),keep_rgba_sha256:sha(region(final,keep)),
 sound_rgba_sha256:sha(region(final,sound)),clean_raw_rgba_sha256:sha(clean.subarray(128)),clean_is_reconstructed:true,
 keepChanges,soundChanges,keepRemnant_alpha_le_15:keepRemnant,
 preserved_translations:2,registered_holds_unchanged:6,new_translations:0,queue_sent:false};
assert.equal(sha(final),'e9c368a6c844bbfa47bf0aff30c32a1d01125f0d4081eb96dd7aa14592fe2afe');
if(args[2]){
 const root=args[2],dest=path.join(root,target);
 fs.mkdirSync(root);fs.mkdirSync(path.dirname(dest),{recursive:true});
 fs.writeFileSync(dest,final,{flag:'wx'});assert(fs.readFileSync(dest).equals(final));
 fs.writeFileSync(path.join(root,'clean.raw.rgba'),clean.subarray(128),{flag:'wx'});
 fs.writeFileSync(path.join(root,'report.json'),JSON.stringify(report,null,2)+'\n',{flag:'wx'});
}
console.log(JSON.stringify(report));

