'use strict';
// Storage-level verification for fixed CI donors. Recreate the 8-bit coverage
// transform and compositing in integer arithmetic, then compare every prior
// byte before imposing a stricter clean mask. No new lettering or fonts.
const fs=require('node:fs'),crypto=require('node:crypto'),assert=require('node:assert/strict'),path=require('node:path');
const magick=(a,b)=>require('node:child_process').execFileSync('magick',a,{input:b,maxBuffer:24<<20});
const src=fs.readFileSync('inputs/source.dds'),old=fs.readFileSync('inputs/prior.dds');
const W=2048,H=1024,ofs=(x,y)=>128+4*((H-y-1)*W+x),sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const params=[
 ['Q140_e11e13b1aa29c7c7_source_k.png', 735, 171, 717, 386, 167, 90, 246, 434],
 ['Q140_f84092b4aa9efe2c_source_k.png', 389, 186, 1396, 336, 386, 93, 218, 591],
 ['Q140_7f614ff9fa5eeacb_source_k.png', 184, 217, 1827, 331, 513, 93, 146, 751],
 ['Q140_2f00d0ed421bafcc_source_k.png', 79, 188, 1997, 347, 535, 93, 156, 907],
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
 const a=magick(['inputs/'+file,'-depth','8','rgba:-']);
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

// All geometry is READABLE, [left,top,right,bottom), HD only.
const input=f=>fs.readFileSync('inputs/'+f),json=f=>JSON.parse(input(f));
const blob=b=>crypto.createHash('sha1').update('blob '+b.length+'\0').update(b).digest('hex');
const ref=json('references.json'),titleRefs=json('titles.json'),task=json('task.json');
assert.equal(sha(input('references.json')),'5400afd10cd8e0f0694f4365a9a4d6446db968f2649e3d9230919111c3e18b8d');
assert.equal(sha(input('titles.json')),'4bf38f5a38249e4c3fcb8423e28c4b6ce1cb336884435723b01421f02543d3e9');
const refs=[...ref.refs,...titleRefs];
for(const r of refs){const b=input(r.name);assert.equal(b.length,r.bytes);assert.equal(blob(b),r.blob);assert.equal(sha(b),r.sha256);}
assert.equal(ref.base,'36004e5b4fd66b12c04d5459b63a267b91101afb');assert.equal(ref.run,45530926148);
assert.equal(ref.manifest_sha256,'73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977');
assert.equal(sha(input('task.json')),ref.task_sha256);
assert.equal(task.target,'textures/load/spr_sprani_sumo_fe_cvt_Exst/31C58963_512x256.dds');
assert.equal(task.orientation,'FLIPY');assert.deepEqual(task.native_size,[W,H]);
assert.equal(task.priority,0);assert.equal(task.holds.length,1);assert.equal(task.painted.length,4);
const hold=task.holds[0];assert.equal(hold.roi_id,'Q140_629b3efe8d2c5d78');
assert.deepEqual(hold.bbox_xyxy,[150,312,595,388]);assert.equal(hold.korean,'누르세요 [엔터 키 아이콘] 키');
const legacy=input('legacy.dds'),C=json('C140_31C_MACHINE_QA.json'),B=json('B224_31C58963_REPORT.json'),gate=json('C267_Q140_MACHINE_QA.json');
assert.equal(sha(src),task.source_dds_sha256);assert.equal(sha(src),C.source_sha256);assert.equal(sha(src),B.source_sha256);
assert.equal(sha(old),task.candidate_dds_sha256);assert.equal(sha(old),ref.prior_sha256);
assert.equal(sha(legacy),B.candidate_sha256);assert.equal(sha(legacy),gate.candidate_sha256);
assert.equal(B.before_sha256,C.candidate_sha256);assert.equal(B.preserved.press_word,'누르세요');
assert.equal(B.rows.at(-1).korean,'키');assert.equal(gate.machine_result,'PASS');
assert.equal(src.subarray(0,4).toString(),'DDS ');assert.deepEqual([12,16,20,24,28,80,84,88,92,96,100,104].map(k=>src.readUInt32LE(k)),[1024,2048,8192,1,1,65,0,32,255,65280,16711680,4278190080]);
for(const a of [src,legacy,old]){assert.equal(a.length,128+W*H*4);assert(src.subarray(0,128).equals(a.subarray(0,128)));}
const decode=a=>{let z=Buffer.alloc(W*H*4);for(let y=0;y<H;y++)a.copy(z,4*y*W,ofs(0,y),ofs(0,y)+W*4);return z;};
const png=(name,fmt='rgba')=>magick(['inputs/'+name+'.png','-depth','8',fmt+':-']);
const S=decode(src),L=decode(legacy),P=decode(old),CLEAN=png('C140_EXACT_CLEAN_PLATE');
const textMask=png('C140_SOURCE_TEXT_MASK','gray'),iconMask=png('C140_ENTER_ICON_MASK','gray'),fringe=png('C140_B58_RESIDUE_MASK','gray');
assert.equal(CLEAN.length,S.length);for(const a of [textMask,iconMask,fringe])assert.equal(a.length,W*H);
const rows=[],bounds=(x,y,[l,t,r,b])=>x>=l&&x<r&&y>=t&&y<b;
const each=([x,y,r,b],f)=>{for(let j=y;j<b;j++)for(let i=x;i<r;i++)f(i,j,j*W+i,4*(j*W+i));};
const bbox=(field,rect,pred)=>{let a=W,b=H,c=0,d=0;each(rect,(x,y,i,k)=>{if(pred(field,i,k)){a=Math.min(a,x);b=Math.min(b,y);c=Math.max(c,x+1);d=Math.max(d,y+1);}});return [a,b,c,d];};
const ink=(field,i,k)=>field[k+3]>0;
const groups=C.compound_source_groups;
assert.deepEqual(groups,{press_bbox:[162,318,365,382],enter_icon_bbox:[376,318,443,382],key_bbox:[457,319,583,381],press_pixels:11830,enter_icon_pixels:3661,key_pixels:6940});
const I=groups.enter_icon_bbox;
assert.deepEqual(bbox(S,I,ink),I);
const N=W*H,T=Buffer.alloc(4*N),predictedPrior=Buffer.from(S),allowed=Buffer.alloc(N),rowID=Buffer.alloc(N);
let iconCount=0,fringeCount=0,sourceCount=0;
for(let i=0;i<N;i++){
 const x=i%W,y=Math.floor(i/W),k=i*4,s=S.readUInt32LE(k),p=P.readUInt32LE(k),c=CLEAN.readUInt32LE(k),l=L.readUInt32LE(k);
 const icon=Boolean(S[k+3]&&bounds(x,y,I)),text=Boolean(S[k+3]&&!icon),defect=Boolean(text&&bounds(x,y,[457,319,462,381]));
 assert.equal(iconMask[i],icon?255:0);assert.equal(textMask[i],text?255:0);assert.equal(fringe[i],defect?255:0);
 assert.equal(c,text?0:s);
 if(icon){assert.equal(l,s);assert.equal(p,s);iconCount++;}
 if(defect)fringeCount++;
 if(text)sourceCount++;
 if(y<417)assert.equal(s,p);
 if(y>=417&&S[k+3]>=16)predictedPrior.writeUInt32LE(0,k);
}
assert.deepEqual([iconCount,fringeCount,sourceCount],[3661,298,170177]);
const prompt=[
 {ko:'누르세요',en:'PRESS',original:groups.press_bbox,placed:C.rows.at(-2).localized_bbox},
 {ko:'키',en:'KEY',original:groups.key_bbox,placed:B.rows.at(-1).localized_bbox},
];
for(const [n,item] of prompt.entries()){
 const {ko,en,original,placed}=item;
 assert.deepEqual(bbox(S,original,ink),original);assert.deepEqual(bbox(L,original,ink),placed);
 let ci=0,ti=0,both=0;
 each(original,(x,y,i,k)=>{
  assert.equal(rowID[i],0);rowID[i]=n+1;assert.equal(CLEAN.readUInt32LE(k),0);
  if(S[k+3])ci++;
  if(L[k+3]){ti++;T.writeUInt32LE(L.readUInt32LE(k),k);if(S[k+3])both++;}
  if(S[k+3]||L[k+3])allowed[i]=1;
 });
 rows.push({...item,role:'B',donor:'B224 same-size DDS; PRESS inherited from C140/B58. Icon is not a donor.',source_ink:ci,final_ink:ti,source_korean_overlap:both});
}
const expectedLetterSha=[
 '12b8db3db0b77ec644b11b74c648cea37ed4fd61eaf98521dc03193533ef8fd4',
 'a0c8a6fd0cb33f24f25a002ee929520f3653d6920b602f7a7a8850873618a5ba',
 'cffb01440bc6190865603c2e8760a2523ca4e3c97a004d689a106968529e7c69',
 'fc0cfdba1a4bb0d223181424213ebc7b8de96a1e252661ec1e220d325c17b3a6'
];
for(const [n,pa] of params.entries()){
 const [file,x0,y0,w0,h0,w,h,l,t]=pa,orig=task.painted[n],original=orig.original_native_lines[0],placed=[l,t,l+w,t+h];
 assert.equal(file,orig.roi_id+'_source_k.png');assert.equal(titleRefs[n].sha256,orig.candidate_sha256);
 assert.deepEqual(placed,orig.translated_native_lines[0]);assert.deepEqual(bbox(S,orig.roi,ink),original);
 const txt=exact(...pa.slice(0,7));assert.equal(sha(txt),expectedLetterSha[n]);
 let source=0,pure=0,mixed=0,covered=0,changed=0,opaque=0;
 each(original,(x,y,i,k)=>{
  assert.equal(rowID[i],0);rowID[i]=n+3;
  if(S[k+3])source++;
  if(bounds(x,y,placed)){
   const off=4*(w*(y-t)+x-l),alpha=txt[off+3];
   if(alpha){T.writeUInt32LE(txt.readUInt32LE(off),k);covered++;if(alpha===255)opaque++;}
   const oldPixel=over(txt,off,predictedPrior,k);oldPixel.copy(predictedPrior,k);
  }
  if(S[k+3]>0&&S[k+3]<16){
   allowed[i]=1;
   if(T[k+3]){
    mixed++;
    if(T.readUInt32LE(k)!==P.readUInt32LE(k))changed++;
   }else{pure++;assert.equal(S.readUInt32LE(k),P.readUInt32LE(k));}
  }
 });
 rows.push({ko:orig.korean,en:orig.english,original,placed,roi_id:orig.roi_id,role:titleRefs[n].role,donor:file,original_ab_crop_xywh:[x0,y0,w0,h0],prior_lettering_rgba:sha(txt),source_ink:source,final_ink:covered,opaque,low_alpha_source_only:pure,low_alpha_mixed:mixed,mixed_correction:changed});
}
assert(predictedPrior.equals(P),'CI not reproduced exactly; do not write');
const candidate=Buffer.from(old),F=Buffer.from(CLEAN),mask=Buffer.alloc(N);
let preserved=0,delta=0,alpha=0,rgb=0,legacy_delta=0,protectedVisible=0,unchangedOpaque=0,fringeCleared=0,prior_title_changes=0,new_physical_prompt=0,priorProtected=0;
for(let i=0;i<N;i++){
 const k=4*i,x=i%W,y=Math.floor(i/W),q=rowID[i],p=P.readUInt32LE(k),s=S.readUInt32LE(k),l=L.readUInt32LE(k);
 if(T[k+3])F.writeUInt32LE(T.readUInt32LE(k),k); // donor on zero-alpha CLEAN
 const f=F.readUInt32LE(k);
 if(y<417)assert.equal(f,l); // press, key, all gaps, transparent RGB and retained icon
 if(fringe[i]){assert.equal(f,0);fringeCleared++;}
 if(iconMask[i])assert.equal(f,s);
 if(textMask[i])assert(q!==0);
 if(q>=3&&T[k+3]===255){assert.equal(f,p);unchangedOpaque++;}
 if(l!==f)legacy_delta++;
 if(!allowed[i]){assert.equal(f,p);preserved++;if(P[k+3])protectedVisible++;if(s!==p)priorProtected++;}
 if(f!==p){
  assert(allowed[i]);assert(q!==0);assert.equal(iconMask[i],0);delta++;mask[i]=255;
  if(P[k+3]!==F[k+3])alpha++;if((p&0xffffff)!==(f&0xffffff))rgb++;
  if(q>=3){
   assert(S[k+3]>0&&S[k+3]<16);prior_title_changes++;
   if(!T[k+3])assert.equal(f,0);else assert.equal(f,T.readUInt32LE(k));
  } else new_physical_prompt++;
  candidate.writeUInt32LE(f,ofs(x,y));
 }
}
for(const r of rows){
 assert.deepEqual(bbox(F,r.original,ink),r.placed);
 const [x,y,u,v]=r.placed,[l,t,a,b]=r.original;
 r.margins_ltrb=[x-l,y-t,a-u,b-v];assert(r.margins_ltrb.every(q=>q>0));
}
assert.deepEqual([rows.slice(2).reduce((acc,w)=>acc+w.low_alpha_source_only,0),rows.slice(2).reduce((acc,w)=>acc+w.low_alpha_mixed,0)],[511,159]);
assert.equal(unchangedOpaque,5977);assert.equal(fringeCleared,298);assert.equal(new_physical_prompt,15527);
assert(legacy_delta>0);assert(decode(candidate).equals(F));assert(src.subarray(0,128).equals(candidate.subarray(0,128)));
const result={sha256:sha(candidate),delta,rgb,alpha,preserved,protectedVisible,priorProtected,legacy_delta,unchangedOpaque,fringeCleared,prior_title_changes,new_physical_prompt,sourceCount,iconCount,masked_low_alpha:670,new_prompt_source_union:19288,old_mask_rgba_match:P.equals(predictedPrior),rows};

// Dry lock before writing any candidate. Distinct from both CI and C267.
// All generated stored data are in this isolated slot; refusing to overwrite.
assert.deepEqual([result.delta,result.rgb,result.alpha,result.preserved,result.prior_title_changes,result.legacy_delta],[16058,10709,9010,2077194,531,170558]);
assert.equal(result.sha256,'85068e064503bd713f970c7ac9b0223dbb8fef203a3e57fffab02d75436ab720');
const out=process.argv[2]||'candidate';
const save=(name,b)=>{
 const file=path.join(out,name);fs.mkdirSync(path.dirname(file),{recursive:true});
 if(fs.existsSync(file))assert(fs.readFileSync(file).equals(b),'different output already present: '+name);else fs.writeFileSync(file,b,{flag:'wx'});
 const check=fs.readFileSync(file);assert(check.equals(b));return check;
};
const persisted=save(task.target,candidate),R=decode(persisted);
assert(R.equals(F));assert.equal(sha(persisted),result.sha256);
const qaFiles={};
const view=(name,b)=>{const u='qa/'+name+'.png';qaFiles[name]=sha(save(u,b));return path.join(out,u);};
for(const [n,z] of Object.entries({SOURCE:S,PRIOR:P,LEGACY:L,CLEAN,LETTERING:T,READABLE:R,RAW:persisted.subarray(128)})){
 const f=view(n,magick(['-size','2048x1024','-depth','8','rgba:-','-strip','PNG32:-'],z));
 assert(magick([f,'-depth','8','rgba:-']).equals(z));
}
for(const [n,z] of Object.entries({ALLOWED:allowed.map(i=>i?255:0),DELTA:mask})){
 const f=view(n,magick(['-size','2048x1024','-depth','8','gray:-','-strip','PNG8:-'],z));assert(magick([f,'-depth','8','gray:-']).equals(z));
}
const frames=['SOURCE','PRIOR','CLEAN','READABLE'].map(n=>path.join(out,'qa',n+'.png'));
for(const [name,bg] of Object.entries({black:'#000000',dark:'#333333',gray:'#999999',white:'#ffffff'})){
 for(const scale of [100,75,50,200]){
  const a=[...frames,'-crop','480x112+128+294','+repage','-background',bg,'-alpha','remove','-alpha','off'];
  if(scale===200)a.push('-filter','Point');
  a.push('-resize',scale+'%','-append','-strip','PNG24:-');
  view('enter_'+name+'_'+scale,magick(a));
 }
 const two=[frames[1],frames[3],'-crop','880x612+0+412','+repage','-background',bg,'-alpha','remove','-alpha','off'];
 for(const scale of [100,75,50])view('titles_'+name+'_'+scale,magick([...two,'-resize',scale+'%','+append','-strip','PNG24:-']));
 for(const [x,tag] of [[96,'left'],[528,'right']]){
  const a=[...frames,'-crop','80x110+'+x+'+426','+repage','-background',bg,'-alpha','remove','-alpha','off','-filter','Point','-resize','400%','+append','-strip','PNG24:-'];
  view('fringe_'+name+'_'+tag+'_400',magick(a));
 }
}
view('common_context',magick([frames[3],'-crop','900x744+0+280','+repage','-background','#555555','-alpha','remove','-alpha','off','-strip','PNG24:-']));
const bridge={schema:'Q140_COMMON_PC_ENTER_AND_CLEANUP.v1',repo:ref.repo,base:ref.base,archived_run:ref.run,run_source:'c03151f87e25946f5d666214bd27a28c3acc8619',manifest_sha256:ref.manifest_sha256,manifest_ordinal:23,
 target:task.target,task_id:task.task_id,priority:0,hold,
 source_sha256:sha(src),prior_sha256:sha(old),legacy_sha256:sha(legacy),saved_sha256:sha(persisted),header_sha256:sha(src.subarray(0,128)),
 bytes:persisted.length,format:'2048x1024 RGBA32 FLIPY mip=1',script_sha256:sha(fs.readFileSync(__filename)),inputs:refs,
 donor_selection:'The current Q140_629b3efe8d2c5d78 sketch draws a substitute Enter icon with the letters, so none of that bitmap is overlaid. Its wording only is cross-checked. The two native B224 donor words match the registered mapping and retain black outlines. The protected Enter icon is solely from the canonical DDS via C140 exact CLEAN.',
 scope:'One common PC Enter prompt. Two physical word groups around one protected icon. Four already-positioned current A/B headings retain their exact donor layers; remove only verified low-alpha English. No release, gameplay test, ticket closure, other device, queue or shared file update. Do not carry over an earlier QA status.',
 lower_replay:'All 2097152 prior RGBA tuples exactly reproduced by the registered PNG coverage plus source before applying the stronger C140 CLEAN. Each correction is restricted to a 1..15 source-alpha sample. Of 159 overlaps, 20 stored pixels change on removing English; 139 already equal the expected letter. No opaque Korean changes.',
 prompt:{registered:'누르세요 [엔터 키 아이콘] 키',icon_bbox:I,icon_alpha_positive:3661,icon_changed:0,old_B58_fringe_removed:298,word_count:2,logical_prompts:1,placement:'Original icon and two exact registered word cells; no assumed runtime placement or input convention.'},
 result,operator_notes:'READABLE half-open native. enter sheets top to bottom: SOURCE/PRIOR/CLEAN/FINAL. titles sheets left PRIOR, right FINAL. fringe sheets from left SOURCE/PRIOR/CLEAN/FINAL, point 4x on the prior x126 and x566 residual strokes. RAW, LETTERING, allowed mask and actual DELTA saved separately. Actual game background and prompt order not runtime-verified.',
 qaFiles,producer_machine_status:'MATCH_PENDING_INDEPENDENT_C1',prior_qa_transfer:false,runtime_validation:'UNTESTED',release_approved:false,c3:'NOT_RUN',queue_modified:false};
const receipt=save('receipt.json',Buffer.from(JSON.stringify(bridge,null,2)+'\n'));console.log('DDS',result.sha256,'producer',bridge.script_sha256,'receipt',sha(receipt));

