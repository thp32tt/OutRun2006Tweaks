'use strict';
// Offline, source-locked Q193 lower SHOWROOM only. No font, redraw, AI art,
// UV change, file-size change, platform duplication, external write or launch.
// Usage, from the isolated slot: node restore_q193_a249.cjs
// [prior working folder] [prior C1 JSON] [output folder]
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto'),assert=require('node:assert/strict');
const magick=(args,b)=>require('node:child_process').execFileSync('magick',args,{input:b,maxBuffer:24<<20});
const slot=process.argv[2]||'../kor-q193-showroom',c1=process.argv[3]||'../C1/C1_QA_20261214_MAX_REPAIRS_Q193.json',out=process.argv[4]||'candidate';
const sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const git=b=>crypto.createHash('sha1').update('blob '+b.length+'\0').update(b).digest('hex');
const read=f=>fs.readFileSync(f),input=f=>read(path.join(slot,'inputs',f));
const save=(n,b)=>{
 const dest=path.join(out,n);fs.mkdirSync(path.dirname(dest),{recursive:true});
 if(fs.existsSync(dest))assert(read(dest).equals(b),'conflicting file: '+n);else fs.writeFileSync(dest,b,{flag:'wx'});
 const reload=read(dest);assert(reload.equals(b));return reload;
};
const refs=[
  {
    "name": "A249_SHOWROOM_SOURCE_NATIVE.png",
    "path": "localization/graphics/role_A/20261012-A249-Q193-SHOWROOM-SOURCE-CLEAN/A249_SHOWROOM_SOURCE_NATIVE.png",
    "blob": "c6b10027b7e4c35cd284303a13c84a1b0b87d690",
    "sha256": "cf6ff48ad92e0b126124b02c51f9d424fa0ce21bfbcc737e3e14cbdb6c8af213"
  },
  {
    "name": "A249_SHOWROOM_CLEAN_NATIVE.png",
    "path": "localization/graphics/role_A/20261012-A249-Q193-SHOWROOM-SOURCE-CLEAN/A249_SHOWROOM_CLEAN_NATIVE.png",
    "blob": "d774053c5b6f8263ea414473eba70913296e6833",
    "sha256": "594c8817d7ed41030c196fc6cb018cac9e373c095bb746c9c6230f63382e2b18"
  },
  {
    "name": "A249_SHOWROOM_EXTRACTED_KOREAN_NATIVE.png",
    "path": "localization/graphics/role_A/20261012-A249-Q193-SHOWROOM-SOURCE-CLEAN/A249_SHOWROOM_EXTRACTED_KOREAN_NATIVE.png",
    "blob": "08e07764d1bb0eb475b3fa41655c6c412ffccac2",
    "sha256": "fa5ef4710d8d8f11fe8200803b2ad2d6aa6f08ad3a83fa2599b7d902628ab5c9"
  },
  {
    "name": "A249_SHOWROOM_SOURCE_CLEAN_GLYPH_MACHINE.json",
    "path": "localization/graphics/role_A/20261012-A249-Q193-SHOWROOM-SOURCE-CLEAN/A249_SHOWROOM_SOURCE_CLEAN_GLYPH_MACHINE.json",
    "blob": "5a1db9195761e0a87aa1d01234a281c332d7b93a",
    "sha256": "752239d0397916da3ed8ed563ead0c8b1c5883845a1541bdd1c01807077e693c"
  }
];
for(const ref of refs){const b=input(ref.name);assert.equal(git(b),ref.blob);assert.equal(sha(b),ref.sha256);}
const task=JSON.parse(input('task.json')),a=JSON.parse(input(refs[3].name)),priorProof=read(c1);
assert.equal(sha(input('task.json')),'f9442e587c0ade9c54b541f099e30c1a8301b82a1287a9184934c8342a26ff3c');
assert.equal(sha(priorProof),'f36e22b994f9980fa85c106f78faec23226a65155aea3f4ebb6ee9344cc72825');
assert.equal(git(priorProof),'0ddf10a375344f7979f248cc65ade0cc0e51e82b');
const row=JSON.parse(priorProof).records[0],hold=task.holds.find(r=>r.roi_id==='Q193_53d6085638ec9c80');
assert.equal(row.verdict,'C1_STATIC_PASS');assert.equal(row.target,task.target);
assert.equal(row.target,'textures/load/spr_sprani_sumo_fe_cvt_Exst/97E863AD_512x256.dds');
assert.equal(hold.english,'OUTRUN SHOWROOM');assert.equal(hold.korean,'아웃런 쇼룸');
assert.deepEqual(hold.bbox_xyxy,[1205,890,1594,1011]);assert.equal(a.role,'A');
assert.equal(a.source_text,'SHOWROOM (neighboring OUTRUN preserved)');assert.equal(a.korean_text,'쇼룸');
assert.deepEqual(a.source_bbox_readable,[1205,957,1594,1011]);assert.equal(a.queue_index,193);
const source=input('source.dds'),prior=read(path.join(slot,'candidate',row.target));
assert.equal(git(source),'71c9961992b6718cd3da0222c83a88bd9cd22d7f');
assert.equal(sha(source),a.source_sha256);assert.equal(sha(source),row.source_dds_sha256);
assert.equal(sha(prior),row.candidate_dds_sha256);
assert.equal(sha(prior),'f1c2b73ae7a7ac5d4bf23c78d1f50d5a1eb260996fc4db60e2e472ac28290400');
const W=2048,H=1024,N=W*H;
const offset=(x,y)=>128+4*((H-1-y)*W+x);
const decode=b=>{const r=Buffer.alloc(N*4);for(let y=0;y<H;y++)b.copy(r,4*W*y,offset(0,y),offset(0,y)+4*W);return r;};
assert.equal(prior.length,128+N*4);assert.equal(source.length,prior.length);assert(prior.subarray(0,128).equals(source.subarray(0,128)));
assert.deepEqual([12,16,20,28,80,88,92,96,100,104].map(k=>source.readUInt32LE(k)),[1024,2048,8192,1,65,32,255,65280,16711680,4278190080]);
assert.equal(task.orientation,'FLIPY');
const [eng,blank,ko]=refs.slice(0,3).map(ref=>magick([path.join(slot,'inputs',ref.name),'-depth','8','rgba:-']));
for(const b of [eng,blank,ko])assert.equal(b.length,389*54*4);
assert(!blank.some(Boolean));assert.equal(a.proofs.SAVED_A246.sha256,refs[2].sha256);
const src=decode(source),prev=decode(prior),clean=Buffer.from(prev),final=Buffer.from(prior),union=Buffer.alloc(N);
let original=0,savedInk=0,both=0,left=W,top=H,right=0,bottom=0;
for(let y=957;y<1011;y++)for(let x=1205;x<1594;x++){
 const i=y*W+x,k=4*i,p=4*((y-957)*389+x-1205),e=eng.readUInt32LE(p),g=ko.readUInt32LE(p);
 assert.equal(e,src.readUInt32LE(k));assert.equal(e,prev.readUInt32LE(k));
 const visible=eng[p+3]!==0,target=ko[p+3]!==0;
 if(!visible)assert.equal(e,0);if(!target)assert.equal(g,0);
 if(visible){original++;clean.writeUInt32LE(blank.readUInt32LE(p),k);}
 if(target){savedInk++;left=Math.min(left,x);top=Math.min(top,y);right=Math.max(right,x+1);bottom=Math.max(bottom,y+1);}
 if(visible&&target)both++;
 assert.equal(clean.readUInt32LE(k),0);
 if(visible||target){union[i]=1;final.writeUInt32LE(g,offset(x,y));}
}
assert.equal(original,11379);assert.equal(savedInk,2634);assert.equal(both,1363);
assert.deepEqual([left,top,right,bottom],[1207,959,1302,1009]);
function verify(buf){
 assert.equal(buf.length,prior.length);assert(buf.subarray(0,128).equals(prior.subarray(0,128)));
 const saved=decode(buf);let changes=0,alpha=0,rgb=0,upper=0,protectedPixels=0,priorEdits=0;
 for(let i=0;i<N;i++){
  const x=i%W,y=Math.floor(i/W),k=4*i;
  const s=src.readUInt32LE(k),p=prev.readUInt32LE(k),c=clean.readUInt32LE(k),f=saved.readUInt32LE(k);
  if(!union[i]){protectedPixels++;assert.equal(c,p);assert.equal(f,p);}
  if(s!==p){priorEdits++;assert.equal(f,p);assert.equal(c,p);}
  if(x>=1190&&x<1616&&y>=878&&y<1024){
   assert.equal(s,p);
   if(y<943){if(src[k+3])upper++;assert.equal(f,s);}
   else if(y>=957&&y<1011&&x>=1205&&x<1594){
    const local=4*((y-957)*389+x-1205);
    assert.equal(f,ko.readUInt32LE(local));assert.equal(c,0);
   }else{assert.equal(src[k+3],0);assert.equal(saved[k+3],0);}
  }
  if(p!==f)changes++;if(prev[k+3]!==saved[k+3])alpha++;if((p&0xffffff)!==(f&0xffffff))rgb++;
 }
 assert.deepEqual([changes,alpha,upper,protectedPixels,priorEdits],[11782,11782,7527,2084502,178578]);
 return {changed_rgba:changes,changed_alpha:alpha,changed_rgb:rgb,upper_OUTRUN_alpha_unchanged:upper,
  upper_OUTRUN_bbox:[1206,890,1467,943],original_blank_gap_px:14,saved_blank_gap_px:16,source_english_removed:original,
  saved_korean_alpha:savedInk,support_overlap:both,source_plus_letter_union:N-protectedPixels,protected_pixels_unchanged:protectedPixels,
  changed_outside_union:0,changed_prior_edits:0,preserved_prior_edits:priorEdits,existing_ranking_lines_untouched:3,source_ink_in_clean:0,
  clean_outside_original_changed:0,original_box:[1205,957,1594,1011],saved_box:[left,top,right,bottom],saved_raw_box:[left,H-bottom,right,H-top],
  margins:[left-1205,top-957,1594-right,1011-bottom],original_header_identical:true,mips:1,format:'2048x1024 RGBA32 FLIPY'};
}
const dry=verify(final);

assert.equal(sha(final),'bbcf8e70b10e242e3fbcc90a30f5c9a3b3871d9a69a04d340edd42ab2a5257be');
const persisted=save(row.target,final),qa=verify(persisted);
assert.deepEqual(qa,dry);
const proof={SOURCE:src,PRIOR:prev,CLEAN:clean,READABLE:decode(persisted),RAW:persisted.subarray(128)};
for(const [n,b] of Object.entries(proof)){
 const file=magick(['-size','2048x1024','-depth','8','rgba:-','-strip','PNG32:-'],b);
 save('qa/'+n+'.png',file);
 assert(magick([path.join(out,'qa',n+'.png'),'-depth','8','rgba:-']).equals(b));
}
const views=['SOURCE','PRIOR','CLEAN','READABLE'].map(n=>path.join(out,'qa',n+'.png'));
for(const [style,bg] of Object.entries({white:'white',gray:'#999999',black:'black'})){
 for(const k of [100,75,50,200]){
  const args=[...views,'-crop','520x160+1120+864','+repage','-background',bg,'-alpha','remove','-alpha','off'];
  if(k===200)args.push('-filter','Point');
  args.push('-resize',k+'%','-append','-strip','PNG24:-');
  save('qa/'+style+'_'+k+'.png',magick(args));
 }
}
save('qa/row_context.png',magick([views[3],'-crop','2048x244+0+780','+repage','-background','white','-alpha','remove','-alpha','off','-strip','PNG24:-']));
const receipt={
 scope:'Q193_A249_LOWER_SHOWROOM_ONLY',repo:'thp32tt/OutRun2006Tweaks',base:'36004e5b4fd66b12c04d5459b63a267b91101afb',
 current_run:45530926148,run_source:'c03151f87e25946f5d666214bd27a28c3acc8619',task:row.task_id,target:row.target,
 source_path:'localization/graphics/hd_source/OR2-HD-GUI-v0.25.10a/'+row.target,source_sha256:sha(source),source_blob:git(source),
 prior_c1_path:'localization/qa_evidence/C1_QA_20261214_MAX_REPAIRS_Q193.json',prior_c1_sha256:sha(priorProof),prior_c1_blob:git(priorProof),
 prior_sha256:sha(prior),prior_base_before_ranking:row.prior_dds_sha256,sha256:sha(persisted),bytes:persisted.length,script_sha256:sha(read(__filename)),
 owner:'A',issue_scope:['IGR-003','IGR-033'],queue_hold:hold,scope_text:'SHOWROOM → 쇼룸',protected_text:'OUTRUN',
 trial_layer_source_unchanged_sha256:a.saved_trial_sha256_unchanged,refs,
 historical_independent_reference:{path:'localization/graphics/role_C/20261012-C2-Q193-A249-SHOWROOM-FIRST-PLATE/C2_Q193_A249_SHOWROOM_FIRST_INDEPENDENT_QA.json',
 blob:'b8123000ebe5df8015c7aa4f53a3cc2e04f047b1',machine_blob:'dcbd6ed2e65e11acfeb357b5164625d1517c01c1',
 scope:'Static A249 full lower plate and glyph readback only; no inherited C1/C3 claim on this assembly.'},
 accounting:'One physical lower line only. Prior ranking help 3 retained, no duplicate file. Full two-line OUTRUN SHOWROOM ticket still HOLD: upper OUTRUN is a protected neighbor in A249. No change to other titles/atlases or IGR statuses.',
 plate_and_glyph:'Exact native prior plates, no resize, recolor, generation or typography changes.',
 qa,visual:'SOURCE/PRIOR/CLEAN/FINAL from top to bottom. Three backgrounds at 100%, 75%, 50% and point 200%. RAW texture separately exported.',
 status:'TEST_ONLY_PRODUCER_STATIC_PENDING_FRESH_C1',whole_Q193:'HOLD',release_approved:false,runtime_validation:'UNTESTED',c3:'NOT_RUN',queue_changes:false,deployment:false
};
save('receipt.json',Buffer.from(JSON.stringify(receipt,null,2)+'\n'));
console.log(receipt.sha256,receipt.script_sha256,receipt.qa);

