'use strict';
// Storage-level verification for fixed CI donors. Recreate the 8-bit coverage
// transform and compositing in integer arithmetic, then compare every prior
// byte before imposing a stricter clean mask. No new lettering or fonts.
const fs=require('node:fs'),crypto=require('node:crypto'),assert=require('node:assert/strict'),path=require('node:path');
const magick=(a,b)=>require('node:child_process').execFileSync('magick',a,{input:b,maxBuffer:24<<20});
const src=fs.readFileSync('inputs/source.dds'),old=fs.readFileSync('inputs/prior.dds');
const W=2048,H=1024,ofs=(x,y)=>128+4*((H-y-1)*W+x),sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const params=[
 ['Q193_ec75be38118e36d5_source_k.png',60,267,2058,162,787,62,225,546],
 ['Q193_57b3061165d4d6b1_source_k.png',37,268,2036,181,697,62,226,706],
];
function weights(n,m){
 const rows=[];
 const s=n/m,h=Math.max(1,s),radius=3*h,L=1<<22;
 const sinc=x=>x===0?1:Math.sin(Math.PI*x)/(Math.PI*x);
 for(let i=0;i<m;i++){
  const c=(i+.5)*s,l=Math.max(0,Math.floor(c-radius+.5)),r=Math.min(n,Math.floor(c+radius+.5));
  const a=[];let sum=0;
  for(let j=l;j<r;j++){const t=(j-c+.5)/h,w=t>=-3&&t<3?sinc(t)*sinc(t/3):0;sum+=w;a.push(w);}
  rows.push([l,a.map(w=>Math.round(w*L/sum))]);
 }
 return rows;
}
const d255=n=>((n+128)+((n+128)>>8))>>8;
function exact(file,l,t,w,h,n,m){
 const a=magick(['PNG:-','-depth','8','rgba:-'],fs.readFileSync('inputs/'+file));
 assert.equal(a.length,2172*724*4);
 const b=Buffer.alloc(w*h*4),mid=Buffer.alloc(n*h*4),end=Buffer.alloc(n*m*4);
 for(let j=0;j<724;j++)for(let i=0;i<2172;i++){
  const q=4*(j*2172+i),alpha=a[q+3];if(alpha<16)continue;
  assert(i>=l&&j>=t&&i<l+w&&j<t+h);
  const p=4*((j-t)*w+i-l);b[p+3]=alpha;
  for(let k=0;k<3;k++)b[p+k]=d255(a[q+k]*alpha);
 }
 const wx=weights(w,n),wy=weights(h,m),clip=v=>Math.min(255,Math.max(0,Math.floor(v/4194304)));
 for(let j=0;j<h;j++)for(let i=0;i<n;i++){
  const [x,c]=wx[i];
  for(let k=0;k<4;k++){
   let val=1<<21;for(let u=0;u<c.length;u++)val+=b[(j*w+x+u)*4+k]*c[u];mid[4*(j*n+i)+k]=clip(val);
  }
 }
 for(let j=0;j<m;j++)for(let i=0;i<n;i++){
  const [y,c]=wy[j],p=4*(j*n+i);
  for(let k=0;k<4;k++){
   let val=1<<21;for(let u=0;u<c.length;u++)val+=mid[((y+u)*n+i)*4+k]*c[u];end[p+k]=clip(val);
  }
  const a=end[p+3];
  if(a&&a!==255)for(let k=0;k<3;k++)end[p+k]=Math.min(255,Math.floor(end[p+k]*255/a));
  if(a===0)end.writeUInt32LE(0,p);
 }
 return end;
}
function over(K,k,B,b){
 const a=K[k+3],overlay=B[b+3];if(!a)return B.subarray(b,b+4);
 const z=Buffer.alloc(4),sum=a*255+overlay*(255-a),w=Math.floor(a*255*255*128/sum),v=255*128-w;
 for(let j=0;j<3;j++){
  const t=K[k+j]*w+B[b+j]*v+(128<<7);
  z[j]=((t+(t>>8))>>8)>>7;
 }
 z[3]=d255(sum);return z;
}

const root=process.argv[2]||'candidate';
const refs=[
 {
  "name": "A206_CLEAN_PLATE_FLIPY.png",
  "path": "localization/graphics/role_A/20261009-A206-Q193-RANK-HELP-SOURCE-GHOST-REMOVAL/A206_CLEAN_PLATE_FLIPY.png",
  "length": 61310,
  "sha256": "be61cd8a61d750a1ea5e4b131c8e31c5b8725c0cb6308b717757c7d716ae5089",
  "blob": "54de6f1d39f19115fe115ba4975dd924ba6d6cd0"
 },
 {
  "name": "A206_Q193_RANK_HELP_TRIAL_REPORT.json",
  "path": "localization/graphics/role_A/20261009-A206-Q193-RANK-HELP-SOURCE-GHOST-REMOVAL/A206_Q193_RANK_HELP_TRIAL_REPORT.json",
  "length": 4295,
  "sha256": "6b44cde905a9dcf99213c6adb0b6fb847c523bd3b92350470baa53da6d3218fa",
  "blob": "2e3f84fe17fb937bab280093f033d2644f033a7a"
 },
 {
  "name": "A247_ONLINE_RANKING_HELP_CLEAN_NATIVE.png",
  "path": "localization/graphics/role_A/20261012-A247-Q193-THREE-SOURCE-CLEAN-RECONSTRUCTION/A247_ONLINE_RANKING_HELP_CLEAN_NATIVE.png",
  "length": 369,
  "sha256": "812bd9c2833275411eb1ea1d15da836ced7de1c56349f62bd617f1308445292a",
  "blob": "9ea2370999d7057fedeb120b5df3f7ed1643d88f"
 },
 {
  "name": "A247_ONLINE_RANKING_HELP_EXTRACTED_SAVED_LETTERING_NATIVE.png",
  "path": "localization/graphics/role_A/20261012-A247-Q193-THREE-SOURCE-CLEAN-RECONSTRUCTION/A247_ONLINE_RANKING_HELP_EXTRACTED_SAVED_LETTERING_NATIVE.png",
  "length": 9091,
  "sha256": "d02bfe43c8b5cd09d3b8826433f6019e7bb6ac24e953a1735f426abcfc52273e",
  "blob": "922b7199614ab4d306fa11a93df1343e934802ce"
 },
 {
  "name": "A247_ONLINE_RANKING_HELP_SOURCE_NATIVE.png",
  "path": "localization/graphics/role_A/20261012-A247-Q193-THREE-SOURCE-CLEAN-RECONSTRUCTION/A247_ONLINE_RANKING_HELP_SOURCE_NATIVE.png",
  "length": 14474,
  "sha256": "db202c2d1faec4948d06d81621beb5a7be2944b79f58282a62fde1d3f5deab54",
  "blob": "f485554c5ea73514b392013ec90ca7c39f08bf0a"
 },
 {
  "name": "A247_SOURCE_CLEAN_MACHINE_AND_HANDOFF.json",
  "path": "localization/graphics/role_A/20261012-A247-Q193-THREE-SOURCE-CLEAN-RECONSTRUCTION/A247_SOURCE_CLEAN_MACHINE_AND_HANDOFF.json",
  "length": 11124,
  "sha256": "adf809f1982ef221ed3685b9a5d58cfbc691a1ef657de7fbf7b21b15c8c46da2",
  "blob": "75147b89e9e52c9fef5223917118f9bc5cce3dfe"
 },
 {
  "name": "C2_Q193_RANK_2_FIRST_INDEPENDENT_MACHINE.json",
  "path": "localization/graphics/role_C/20261012-C2-Q193-TWO-UNREVIEWED-RANK-HELP/C2_Q193_RANK_2_FIRST_INDEPENDENT_MACHINE.json",
  "length": 4700,
  "sha256": "7688b225d80419d65f81d852ecca1c045ef9daea3bc2b59fac39fe4683374575",
  "blob": "075a0b36ca9a2fa707f5f3fb64f92486ac25852e"
 },
 {
  "name": "Q193_57b3061165d4d6b1_source_k.png",
  "path": "localization/automation_inputs/candidate_outputs/A/Q193_57b3061165d4d6b1_source_k.png",
  "length": 337367,
  "sha256": "03b6d0dd47e430f827b746ef6c258a0ac238220bb66d389a8b9469fceab3e301",
  "blob": "b24b0de0b7ae23b81a73a9003428d1244b4dd9dc"
 },
 {
  "name": "Q193_e519d8702c5dc77d_k.png",
  "path": "localization/automation_inputs/candidate_outputs/B/Q193_e519d8702c5dc77d_k.png",
  "length": 548764,
  "sha256": "4063532ced769b82d900a804dbf4bc5d046e068af844ec2e3a11ba14c9ab05ca",
  "blob": "f768718590455f42900c67ef8a0f718cbfda14d5"
 },
 {
  "name": "Q193_ec75be38118e36d5_source_k.png",
  "path": "localization/automation_inputs/candidate_outputs/A/Q193_ec75be38118e36d5_source_k.png",
  "length": 359096,
  "sha256": "8dd9a766110ba6d0315c276918f939f16ffe6122459beec1f2c646b3393928b5",
  "blob": "d8696651804e73a6afbf08158ffb2fa637855e4f"
 },
 {
  "name": "source.dds",
  "path": "localization/graphics/hd_source/OR2-HD-GUI-v0.25.10a/textures/load/spr_sprani_sumo_fe_cvt_Exst/97E863AD_512x256.dds",
  "length": 8388736,
  "sha256": "d308bf0558ed46ab531c869c65260e37a02f125ceaf7efd0f12524c3d0266451",
  "blob": "71c9961992b6718cd3da0222c83a88bd9cd22d7f"
 }
];
function input(n){return fs.readFileSync('inputs/'+n);}
for(const x of refs){
 const bytes=input(x.name);assert.equal(bytes.length,x.length);assert.equal(sha(bytes),x.sha256);
 assert.equal(crypto.createHash('sha1').update('blob '+bytes.length+'\0').update(bytes).digest('hex'),x.blob);
}
function put(name,b){
 const f=path.join(root,name);
 fs.mkdirSync(path.dirname(f),{recursive:true});
 if(fs.existsSync(f))assert(fs.readFileSync(f).equals(b),'conflicting output '+name);else fs.writeFileSync(f,b,{flag:'wx'});
 return fs.readFileSync(f);
}
const png=n=>magick(['PNG:-','-depth','8','rgba:-'],input(n));
const j=n=>JSON.parse(input(n));
const t=j('task.json'),a206=j('A206_Q193_RANK_HELP_TRIAL_REPORT.json'),a247=j('A247_SOURCE_CLEAN_MACHINE_AND_HANDOFF.json'),c2=j('C2_Q193_RANK_2_FIRST_INDEPENDENT_MACHINE.json');
assert.equal(sha(input('task.json')),'f9442e587c0ade9c54b541f099e30c1a8301b82a1287a9184934c8342a26ff3c');
assert.equal(t.target,'textures/load/spr_sprani_sumo_fe_cvt_Exst/97E863AD_512x256.dds');
assert.equal(t.orientation,'FLIPY');assert.equal(t.painted_count,10);assert.equal(t.hold_count,4);
assert.equal(sha(src),t.source_dds_sha256);assert.equal(sha(old),t.candidate_dds_sha256);
assert(src.subarray(0,128).equals(old.subarray(0,128)));assert.equal(src.length,old.length);assert.equal(src.length,128+W*H*4);
assert.deepEqual([12,16,20,28,80,88,92,96,100,104].map(k=>old.readUInt32LE(k)),[1024,2048,8192,1,65,32,255,65280,16711680,4278190080]);
for(const d of [a206,a247,c2])assert.equal(d.source_sha256,sha(src));
const rows=a206.rows,plate=png('A206_CLEAN_PLATE_FLIPY.png');
assert.equal(sha(input('A206_CLEAN_PLATE_FLIPY.png')),c2.clean_png_sha256);assert.equal(plate.length,W*H*4);
const trial=a247.regions.find(z=>z.id==='ONLINE_RANKING_HELP'),p0=t.holds.find(z=>z.roi_id==='Q193_e519d8702c5dc77d');
assert.equal(p0.korean,'온라인 멀티플레이 랭킹 보기');assert.equal(p0.english,trial.source_english);
assert.deepEqual(p0.bbox_xyxy,trial.source_bbox_readable);assert.deepEqual(p0.bbox_xyxy,rows[0].source_glyph_bbox);
assert.equal(trial.existing_korean,'온라인 멀티플레이어 랭킹 보기!');
const [blank,donor,raw0]=['CLEAN','EXTRACTED_SAVED_LETTERING','SOURCE'].map(k=>{
 const ev=trial.evidence[k],n=path.basename(ev.path);assert.equal(sha(input(n)),ev.sha256);return png(n);
});
assert.equal(donor.length,1130*66*4);assert(!blank.some(Boolean));assert.equal(raw0.length,donor.length);
const guard=Buffer.alloc(W*H),clean=Buffer.from(old),final=Buffer.from(old),brush=Buffer.alloc(W*H*4),ledger=[];
const oldInk=['ab1589d1dfea6f00dbdbbbca5759d3388aa77dd31b39941c0d002c01de8d4f41','469fc6d110da553f778d8c38319f0d90cc268313c04c277be1ff5d6a18152667'];
// Full native words from the same source/row. Preserve all antialias pixels;
// omit the two separated components '어' and '!' not in the current string.
// No role transfer: the B row is still B. The metallic slanted B PNG is a
// reference only; the donor is the previously saved A247 upright glyph layer.
for(let y=0;y<66;y++)for(let x=0;x<1130;x++){
 const k=(y*1130+x)*4;
 assert.equal(src.readUInt32LE(ofs(7+x,384+y)),raw0.readUInt32LE(k));
 if((x>=472&&x<481)||(x>=531&&x<554)||(x>=791&&x<802)||x>=817)assert.equal(donor[k+3],0);
 if(!donor[k+3]||x>=791||(x>=472&&x<554))continue;
 const i=4*((384+y)*W+223+x-(x>=554?59:0));assert.equal(brush[i+3],0);donor.copy(brush,i,k,k+4);
}

for(const [num,row] of rows.entries()){
 const [l,top,r,b]=row.source_glyph_bbox,[L,T,R,B]=row.cell;
 const original=[26618,25334,26312][num],hold=num?t.painted.find(z=>z.english===row.source):p0;
 let replay=null;
 if(num){
  assert.deepEqual(c2.regions[num-1].original_bbox,row.source_glyph_bbox);
  const p=params[num-1],[file,,,,,ww,hh,xx,yy]=p;
  assert.equal(hold.candidate_sha256,sha(input(file)));
  assert.deepEqual(hold.translated_native_lines,[[xx,yy,xx+ww,yy+hh]]);
  replay=exact(...p.slice(0,7));assert.equal(sha(replay),oldInk[num-1]);
  for(let j=0;j<hh;j++)replay.copy(brush,((yy+j)*W+xx)*4,ww*4*j,ww*4*(j+1));
 }
 let n=0,ink=0,pureOld=0,interference=0,opaqueChange=0,valid=0,dx=0,dy=0,left=W,right=0,ymin=H,ymax=0;
 for(let y=T;y<B;y++)for(let x=L;x<R;x++){
  const i=x+W*y,k=4*i,o=ofs(x,y),a=src[o+3],z=brush[k+3];
  if(x<l||x>=r||y<top||y>=b){assert.equal(a,0);assert.equal(old[o+3],0);assert.equal(z,0);continue;}
  assert.equal(plate.readUInt32LE(k),0);
  const before=src.readUInt32LE(o),prior=old.readUInt32LE(o),word=brush.readUInt32LE(k);
  if(!a)assert.equal(before,0);
  if(!num)assert.equal(before,prior);
  else{
   const [x0,y0,x1,y1]=hold.roi,masked=x>=x0&&x<x1&&y>=y0&&y<y1&&a>=16;
   const expected=masked?word:over(brush,k,src,o).readUInt32LE(0);
   assert.equal(expected,prior,'prior replay mismatch at '+x+','+y);
   valid++;
   if(a&&prior===before){assert.equal(z,0);pureOld++;}
   if(z&&word!==prior){
    assert(!masked&&a>0&&a<16&&z<255);interference++;
   }
   if(z===255&&word!==prior)opaqueChange++;
  }
  if(a)n++;
  if(z){ink++;left=Math.min(left,x);right=Math.max(right,x+1);ymin=Math.min(ymin,y);ymax=Math.max(ymax,y+1);}
  if(!a&&!z){assert.equal(prior,0);continue;}
  assert.equal(guard[i],0);guard[i]=num+1;
  clean.writeUInt32LE(plate.readUInt32LE(k),o);
  final.writeUInt32LE(word,o);
  if(prior!==word)dx++;if(old[o+3]!==z)dy++;
 }
 assert.equal(n,original);assert.equal(opaqueChange,0);
 assert.equal(pureOld,[0,3688,2005][num]);assert.equal(interference,[0,37,82][num]);
 const margins=[left-l,ymin-top,r-right,b-ymax];assert(Math.min(...margins)>=2);
 ledger.push({row:row.key,roi_id:hold.roi_id,owner:num?'A':'B',english:hold.english,korean:hold.korean,
 source_box:row.source_glyph_bbox,source_alpha:n,saved_ink:ink,saved_bbox:[left,ymin,right,ymax],raw:[left,H-ymax,right,H-ymin],margins,
 replayed_prior_pixels:valid,prior_source_only_removed:pureOld,prior_mixed_edge_restored:interference,
 changed_opaque_korean:opaqueChange,changed_from_prior:dx,changed_alpha:dy});
}
const readable=b=>{const q=Buffer.alloc(W*H*4);for(let j=0;j<H;j++)b.copy(q,j*4*W,ofs(0,j),ofs(0,j)+4*W);return q;};
function verify(bytes){
 assert.equal(bytes.length,src.length);assert(bytes.subarray(0,128).equals(src.subarray(0,128)));
 let outside=0,changes=0,alphas=0,old_preserved=0;
 for(let y=0;y<H;y++)for(let x=0;x<W;x++){
  const i=y*W+x,o=ofs(x,y),k=4*i;
  const a=src.readUInt32LE(o),b=old.readUInt32LE(o),f=bytes.readUInt32LE(o),c=clean.readUInt32LE(o),v=brush.readUInt32LE(k);
  if(!guard[i]){
   assert.equal(f,b);assert.equal(c,b);assert.equal(v,0);outside++;
   if(a!==b)old_preserved++;
  }else{
   assert.equal(c,0);assert.equal(f,v);
   if(guard[i]>1&&a!==b&&f!==b)assert(src[o+3]>0&&src[o+3]<16&&brush[k+3]<255);
  }
  if(f!==b)changes++;if(bytes[o+3]!==old[o+3])alphas++;
 }
 return {outside_source_and_letter_union_unchanged:outside,changed_rgba:changes,changed_alpha:alphas,unrelated_prior_edits_unchanged:old_preserved,outside_changed:0,source_in_clean:0};
}
const qa=verify(final);

assert.equal(sha(final),'f1c2b73ae7a7ac5d4bf23c78d1f50d5a1eb260996fc4db60e2e472ac28290400');
assert.equal(qa.changed_rgba,40067);
const saved=put(t.target,final);assert.deepEqual(verify(saved),qa);
const proof={SOURCE:readable(src),PRIOR:readable(old),CLEAN:readable(clean),READABLE:readable(saved),RAW:saved.subarray(128),LETTERING:brush};
for(const [key,data] of Object.entries(proof)){
 const encoded=magick(['-size','2048x1024','-depth','8','rgba:-','-strip','PNG32:-'],data);
 assert(magick(['PNG:-','-depth','8','rgba:-'],put('qa/'+key+'.png',encoded)).equals(data));
}
const panels=['SOURCE','PRIOR','CLEAN','READABLE'].map(k=>path.join(root,'qa',k+'.png'));
const backgrounds={white:'white',gray:'#888888',black:'black'};
for(const [bg,color] of Object.entries(backgrounds)){
 for(const pct of [100,75,50]){
  const bands=[];
  for(const panel of panels)for(const y of [369,529,689])bands.push('(',panel,'-crop','1160x96+0+'+y,'+repage',')');
  const data=magick([...bands,'-append','-background',color,'-alpha','remove','-alpha','off','-resize',pct+'%','-strip','PNG24:-']);
  put('qa/'+bg+'_'+pct+'.png',data);
 }
 const bands=[];
 for(const panel of panels)for(const y of [529,689])bands.push('(',panel,'-crop','274x96+0+'+y,'+repage',')');
 const data=magick([...bands,'-append','-background',color,'-alpha','remove','-alpha','off','-filter','Point','-resize','200%','-strip','PNG24:-']);
 put('qa/'+bg+'_ghost_2x.png',data);
}
const receipt={
 scope:'Q193_COMMON_PC_RANKING_HELP_ONLY',base:'70d506253a4dfdad09e794e6e1dd11f5d61af74a',
 original_run_commit:'c03151f87e25946f5d666214bd27a28c3acc8619',run:45530926148,repair_artifact:14986748708,vision_artifact:14985979823,
 manifest_sha256:'73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977',task:t.task_id,target:t.target,
 source_sha256:sha(src),prior_sha256:sha(old),sha256:sha(saved),source_refs:refs,script_sha256:sha(fs.readFileSync(__filename)),
 format:'2048x1024 RGBA32 FLIPY mip1 exact header',ledger,qa,
 ownership:'B online ranking help uses existing A247 native word fragments aligned to current registered Korean B phrase. Current B chrome italic PNG inspected, not rendered; no new lettering, no ownership transfer. The two previous A Korean brush positions and all opaque pixels are preserved.',
 layout:'100/75/50% and 2x left-edge proofs are SOURCE / PRIOR / CLEAN / FINAL from top to bottom. Three help lines per section, two on the 2x proof.',
 accounting:'1 held full physical line addressed and 2 previous placements corrected; nested ONLINE and MULTIPLAYER records not counted, not altered in queue. Separate MULTIPLAYER heading and OUTRUN SHOWROOM remain out of scope. Existing IGR-003/019/033 not closed. No other file changed by this build.',
 status:'PRODUCER_TEST_ONLY_PENDING_INDEPENDENT_C1',runtime_validation:'UNTESTED',c3:'NOT_RUN',release_approved:false,lease_changed:false,deployment:false
};
put('receipt.json',Buffer.from(JSON.stringify(receipt,null,2)+'\n'));
console.log(receipt.sha256,receipt.script_sha256,qa);

