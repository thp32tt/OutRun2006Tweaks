'use strict';
// Offline conditional test overlay. No Git operations, no runtime, no pack edits.
const fs=require('fs'), path=require('path'), cp=require('child_process'), crypto=require('crypto'), assert=require('assert').strict;
const eq=assert.deepEqual, read=p=>fs.readFileSync(p), js=p=>JSON.parse(read(p)), inp=n=>'inputs/'+n, h=b=>crypto.createHash('sha256').update(b).digest('hex');
const sha1git=b=>crypto.createHash('sha1').update('blob '+b.length+'\0').update(b).digest('hex');
const frozen=(p,id)=>{let b=read(p);eq(h(b),id,p);return b};
const references_sha='d6a091a4cb72c35361eb99a9086bfd10cc7dff2472519c7ecb9bb016ae97feaf';
const refs=JSON.parse(frozen(inp('references.json'),references_sha));
eq(refs.length,18);
for(let r of refs){let z=frozen(r.name.startsWith('../')?r.name:inp(r.name),r.sha256);eq(z.length,r.bytes);eq(sha1git(z),r.blob,r.name)}
const target='textures/load/Keyboard/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds', old='../kor-q054-repair/', dir='candidate/', qa=dir+'qa/';
const task=JSON.parse(frozen(old+'task.json','480841c398f955c73318cbb469e547d96c89f4c4fa0faee4f577f6c226eec254'));
eq([task.target,task.task_id,task.orientation,task.hold_count,task.painted_count],[target,'HDAT-7153fa31b865ab6ccaafc147','FLIPY',6,2]);
const oldReport=frozen(old+dir+'report.json','d761420506099c7c24ddb82103a4a1127780e0b6ff7807cb6ea37e747d244631');
const src=read('../C1/src1.dds'), ci=frozen(old+'prior.dds','fbd31c135d05a46de4e5b6bda46e6a7dca96fb0889a5a5b033144eb70b07af02'),
  prev=frozen(old+dir+target,'e9c368a6c844bbfa47bf0aff30c32a1d01125f0d4081eb96dd7aa14592fe2afe'), donor=read(inp('B229.ref'));
eq([h(src),h(ci)],[task.source_dds_sha256,task.candidate_dds_sha256]);
const oldPass=read('../C1/C1_QA_20261214_MAX_REPAIRS_Q054.json');
assert(oldPass.includes(h(prev))&&oldPass.includes('C1_STATIC_PASS'));
const W=4096,H=2048,N=W*H,head=src.subarray(0,128);
eq(h(head),'8879e51b5ae7689d58b86a80001060eda7286fbfde07a03702b2f4cfa128df57');
eq([12,16,28,88,92,96,100,104].map(i=>head.readUInt32LE(i)),[H,W,1,32,255,65280,16711680,4278190080]);
for(let b of [src,ci,prev,donor]){eq(b.length,128+4*N);assert(head.equals(b.subarray(0,128)))}
const B=js(inp('B229_FA7_REPORT.json')),R=js(inp('B_RECOVERY01_FA7BBB13_REPORT.json')),C=js(inp('C251_Q054_FA7BBB13_MACHINE_QA.json')),oldC=js(inp('C1_Q053_Q054_Q063_Q111_SHA_BOUND_VERDICTS.json')).candidates.find(r=>r.index===54);
eq([B.source_sha256,R.source_sha256,C.source_sha256,oldC.source.sha256],Array(4).fill(h(src)));
eq([B.candidate_sha256,C.candidate_sha256,oldC.final.sha256],Array(3).fill(h(donor)));
eq([B.machine_qa.protected_changed,B.rows.length,oldC.final.review],[0,17,'HOLD_UI_CELL_UV_NOT_DOCUMENTED']);
eq(oldC.clean.sha256,h(read(inp('FA7BBB13_CLEAN_PLATE.png'))));
eq(oldC.clean.mask_sha256,h(read(inp('FA7BBB13_SOURCE_TEXT_MASK.png'))));
const magick=(args,input)=>cp.execFileSync('magick',args,{input,maxBuffer:72*1024*1024,env:{...process.env,MAGICK_THREAD_LIMIT:'2'}});
function decode(file,rgba=false){
 let b=magick([inp(file+'.png'),'-depth','8',rgba?'rgba:-':'gray:-']);eq(b.length,N*(rgba?4:1));return b;
}
const sourceMask=decode('FA7BBB13_SOURCE_TEXT_MASK'),allowedOld=decode('FA7BBB13_ALLOWED_TEXT_REGION_MASK'),protectedOld=decode('FA7BBB13_PROTECTED_MASK'),letterMask=decode('B229_FA7_TARGET_TEXT_MASK'),plate=decode('FA7BBB13_CLEAN_PLATE',true);
const xml=read(inp('info.xml')).toString('utf8'), gps=[...xml.matchAll(/<Sprite Index="(\d+)" TextureIndex="1">([\s\S]*?)<\/Sprite>/g)];
eq(gps.length,83);
const cells=new Map();
for(let [,ids,body] of gps){const val=k=>Number(body.split('<'+k+'>')[1].split('</'+k+'>')[0]);
 const box=['StartX','StartY','EndX','EndY'].map(k=>4*val(k)), nbox=['StartU','StartV','EndU','EndV'].map((k,i)=>[W,H][i%2]*val(k));
 box.forEach((v,i)=>assert(Math.abs(v-nbox[i])<.001));cells.set(+ids,box)}
eq(cells.size,83);
for(let atlas of ['4x_FA7BBB13_1024x512_atlas','FA7BBB13_1024x512_atlas','texture_1_atlas']){
 const a=js(inp(atlas+'.json')),k=atlas.startsWith('4x_')?1:4;eq([a.width,a.height],k===1?[4096,2048]:[512,512]); // Both stock JSON containers declare stale width; only XYWH corroborates XML and native 4x atlas.
 eq(a.regions.length,83);eq(new Set(a.regions.map(r=>r.name)).size,83);
 for(let r of a.regions){let [x,y,w,t]=r.rect.map(v=>k*v);eq(r.rotated,false);eq(cells.get(+r.name.slice(7)),[x,y,x+w,y+t],r.name)}
}
const inside=([l,t,r,b],x,y)=>l<=x&&x<r&&t<=y&&y<b;
const intersects=([l,t,r,b],[x,y,u,v])=>Math.max(l,x)<Math.min(r,u)&&Math.max(t,y)<Math.min(b,v);
const contains=(a,b)=>inside(a,b[0],b[1])&&inside(a,b[2]-1,b[3]-1);
const picks=[
 ['count_green','Q054_aebea8a45337d7b2',119,[0,208,748,316],[51,230,661,307],[95,232,617,305],[36624,30037,24903,41758,37453,499,0]],
 ['count_red','Q054_297a75bdfd299a60',144,[2748,356,3496,464],[2802,373,3345,450],[2814,375,3332,448],[33386,30703,25939,38150,34297,325,261]]
];
const slip=B.rows.find(z=>z.key==='slipstream_cars');eq(slip.localized_bbox,[2329,458,2919,557]);
const at=(x,y)=>128+4*((H-1-y)*W+x), hex=(buf,i)=>buf.toString('hex',i,i+4);
const readable=b=>{let a=Buffer.alloc(4*N);for(let y=0;y<H;y++)b.copy(a,4*y*W,at(0,y),at(0,y)+4*W);return a};
const scoped=readable(prev),letters=Buffer.alloc(4*N),trial=Buffer.from(prev);
const maps=Object.fromEntries(['SOURCE_OWNER','TARGET_OWNER','UNION','DELTA','CONDITIONAL824','EXCLUDE261','PREVIOUS599'].map(s=>[s,Buffer.alloc(N)]));
let witness=['kind\tsprite\tx\ty\tRAW_y\tSRC_RGBA\tCI_RGBA\tPREV_RGBA\tB_RECOVERY_CLEAN_RGBA\tB229_RGBA\tSCOPED_CLEAN_RGBA\tTRIAL_RGBA'];
function record(kind,id,x,y){
 const i=at(x,y), j=4*(y*W+x);witness.push([kind,id,x,y,H-1-y,hex(src,i),hex(ci,i),hex(prev,i),hex(plate,j),hex(donor,i),hex(scoped,j),hex(trial,i)].join('\t'));
}
let red599=0,opaque599=0,oldChange=0,byRow=[0,0,0];
for(let p=0;p<N;p++){
 const x=p%W,y=p>>>12,i=at(x,y);
 if((protectedOld[p]!==0&&protectedOld[p]!==255)||protectedOld[p]+allowedOld[p]!==255)throw Error('old helper complement');
 if(src.readUInt32LE(i)!==prev.readUInt32LE(i))oldChange++;
 if(ci.readUInt32LE(i)!==prev.readUInt32LE(i)){
  assert(inside([952,115,1356,118],x,y));eq(prev.readUInt32LE(i),src.readUInt32LE(i));assert(src[i+3]>0);eq(ci[i+3],0);
  red599++;byRow[y-115]++;opaque599+=(src[i+3]===255);maps.PREVIOUS599[p]=255;
 }
}
eq([red599,byRow,opaque599,oldChange],[599,[279,225,95],14,69183]);
const rows=[];
for(let [key,roi_id,id,uv,box,ink,expected] of picks){
 const taskRow=task.holds.find(o=>o.roi_id===roi_id), ref=B.rows.find(r=>r.key===key), rr=R.rows.find(r=>r.key===key), cr=C.machine_qa.per_region.find(r=>r.key===key);
 eq([ref.source,ref.korean,ref.original_bbox,ref.localized_bbox],[taskRow.english,taskRow.korean,box,ink]);
 eq([rr.source,rr.korean,rr.original_bbox],[ref.source,ref.korean,box]);eq([cr.source_bbox,cr.localized_bbox],[box,ink]);
 eq(cells.get(id),uv);assert(contains(uv,box)&&contains(box,ink)&&contains(taskRow.bbox_xyxy,box));
 for(let [other,ob] of cells)if(other!==id)assert(!intersects(uv,ob),'UV overlap '+other);
 for(let o of B.rows)if(o.key!==key)assert(!intersects(box,o.original_bbox)&&!intersects(box,o.localized_bbox),'donor overlap '+o.key);
 for(let o of task.painted)assert(!intersects(box,o.roi),'current Korean ROI overlap');
 for(let o of task.holds)if(o.roi_id!==roi_id)assert(!intersects(box,o.bbox_xyxy),'other coarse group '+o.english);
 let countS=0,countK=0,both=0,union=0,delta=0,exception=0,exclude=0,redGhost=0,early=0;
 let srcBox=[W,H,-1,-1],glyphBox=[W,H,-1,-1],exBox=[W,H,-1,-1],foreignBox=[W,H,-1,-1];
 const grow=(a,x,y)=>{a[0]=Math.min(a[0],x);a[1]=Math.min(a[1],y);a[2]=Math.max(a[2],x+1);a[3]=Math.max(a[3],y+1)};
 for(let y=uv[1];y<uv[3];y++)for(let x=uv[0];x<uv[2];x++){
   let p=y*W+x,i=at(x,y),j=4*p,s=src.readUInt32LE(i),prevPixel=prev.readUInt32LE(i),ciPixel=ci.readUInt32LE(i),d=donor.readUInt32LE(i),c=plate.readUInt32LE(j);
   if(s!==prevPixel||s!==ciPixel)throw Error('cell not pristine');
   const source=src[i+3]>0, tg=letterMask[p]===255, glyph=tg&&inside(ink,x,y), foreign=tg&&!glyph;
   if(sourceMask[p]!==255*source||letterMask[p]!==255*(donor[i+3]>0))throw Error('mask mismatch '+[x,y]);
   if(plate[j+3]!==0||(!source&&s!==c))throw Error('wrong clean '+[x,y]);
   if(source){
      assert(inside(box,x,y));eq(c,0);eq(allowedOld[p],255);countS++;redGhost+=prev[i+3]>0;grow(srcBox,x,y);
      scoped.writeUInt32LE(c,j);trial.writeUInt32LE(c,i);maps.SOURCE_OWNER[p]=255;
   }
   if(glyph){
      assert(inside(box,x,y));countK++;grow(glyphBox,x,y);both+=source;letters.writeUInt32LE(d,j);trial.writeUInt32LE(d,i);maps.TARGET_OWNER[p]=255;
   }
   if(source||glyph){
      union++;maps.UNION[p]=255;
      if(s!==trial.readUInt32LE(i)){maps.DELTA[p]=255;delta++}
      if(protectedOld[p]===255){
        assert(!source&&glyph);eq(s,0x00ffffff);eq(s,c);eq(s,prevPixel);eq(s,ciPixel);
        assert(d!==s&&donor[i+3]>0);exception++;maps.CONDITIONAL824[p]=255;grow(exBox,x,y);record('conditional_transparent',id,x,y);
      }
   }
   if(foreign){
     assert(id===144&&inside(slip.localized_bbox,x,y)&&!inside(box,x,y)&&!source);
     eq(protectedOld[p],255);eq(s,trial.readUInt32LE(i));eq(s,scoped.readUInt32LE(j));
     assert(d!==s);exclude++;maps.EXCLUDE261[p]=255;grow(foreignBox,x,y);record('reject_slipstream',id,x,y);
   }
   if(protectedOld[p]&&tg)early++;
   if(scoped[j+3])throw Error('CLEAN alpha residue');
   if((trial[i+3]!==0)!==glyph||trial.readUInt32LE(i)!==(glyph?d:c))throw Error('non-glyph residue');
 }
 eq([srcBox,glyphBox],[box,ink]);eq([countS,countK,both,union,delta,exception,exclude],expected);eq(redGhost,countS);eq(early,exception+exclude);
 if(exclude)eq(foreignBox,[2748,458,2869,464]);
 rows.push({sprite_index:id,b229_key:key,roi_id,english:ref.source,korean:ref.korean,prior_hold:taskRow.reason,coarse_metadata_not_a_mask:taskRow.bbox_xyxy,uv_xyxy:uv,source_xyxy:box,localized_xyxy:ink,original_alpha:countS,unchanged_english_before: redGhost,localized_alpha:countK,overlap:both,union,changed_rgba:delta,visible_after_scoped_clean:0,alpha_outside_exact_lettering:0,conflict_with_helper_before_filter:early,transparent_helper_conditional:exception,transparent_helper_bbox:exBox,slipstream_excluded:exclude,excluded_bbox:exclude?foreignBox:null,other_82_sprite_intersections:0,other_16_B229_source_or_target_intersections_with_original_bbox:0});
}
let changed=0,priorKept=0,priorCorrections=0,outside=0,cond=0,extra=0,unionPx=0,nativeUpdate=0,slipKept=0;
for(let p=0;p<N;p++){
 const x=p%W,y=p>>>12,i=at(x,y),s=src.readUInt32LE(i),o=prev.readUInt32LE(i),t=trial.readUInt32LE(i),a=maps.UNION[p];
 if(s!==o){if(o!==t)throw Error('changed existing translation');priorKept++}
 if(maps.PREVIOUS599[p]){if(s!==t)throw Error('prior 599');priorCorrections++;record('keep_previous',null,x,y)}
 if(maps.EXCLUDE261[p]){if(t!==s||o!==s||a!==0)throw Error('slipstream');slipKept++}
 if(a)unionPx++;else if(t!==o||scoped.readUInt32LE(4*p)!==o)outside++;
 if((t!==o)!==(maps.DELTA[p]!==0))throw Error('delta mismatch');
 if(t!==o){changed++;if(protectedOld[p])maps.CONDITIONAL824[p]?cond++:extra++}
 if(s!==t)nativeUpdate++;
}
eq([changed,priorKept,priorCorrections,outside,cond,extra,unionPx,nativeUpdate,slipKept],[71750,69183,599,0,824,0,79908,140933,261]);
eq(witness.length,1+824+261+599);
console.log(JSON.stringify({candidate_sha256:h(trial),rows,changed,priorKept,priorCorrections,outside,cond,extra,unionPx,nativeUpdate,slipKept},null,2));
eq(h(trial),'1d26384f94df92ed63aa500a1aa2fe810955a008b6ed6175b87bffe3cf615d21');
const hashes={};
function save(rel,b){
 let f=dir+rel;fs.mkdirSync(path.dirname(f),{recursive:true});if(fs.existsSync(f))assert(read(f).equals(b),'refuse to overwrite different '+rel);else fs.writeFileSync(f,b,{flag:'wx'});
 hashes[rel]=h(read(f));eq(hashes[rel],h(b));return f;
}
function png(name,buf,rgb=true){
 let kind=rgb?'rgba:-':'gray:-',dest=rgb?'PNG32:-':'PNG8:-';
 let data=magick(['-size','4096x2048','-depth','8',kind,'-strip','-define','png:exclude-chunk=date,time',...(rgb?[]:['-type','Grayscale','-define','png:color-type=0']),rgb?dest:'PNG:-'],buf);
 let file=save('qa/'+name+'.png',data);let recovered=magick([file,'-depth','8',kind]);assert(recovered.equals(buf),'roundtrip '+name);
}
save('qa/witness.tsv',Buffer.from(witness.join('\n')+'\n'));
for(let [name,buf] of Object.entries(maps))png(name,buf,false);
png('SOURCE',readable(src));png('PRIOR',readable(prev));png('CLEAN',scoped);png('LETTERING',letters);png('RAW',trial.subarray(128));png('READABLE',readable(trial));
for(let [label,bg] of [['GRAY','#777777'],['BLACK','black'],['WHITE','white']]){
 const stack=[];
 for(let [x,y] of [[0,208],[2748,356]]){
  for(let layer of ['SOURCE','PRIOR','CLEAN','READABLE']){
   stack.push('(',qa+layer+'.png','-crop','748x108+'+x+'+'+y,'+repage','-background',bg,'-alpha','remove','-alpha','off',')');
  }
 }
 const buf=magick([...stack,'-append','-strip','PNG24:-']);save('qa/'+label+'_100.png',buf);
 for(let pct of [75,50])save('qa/'+label+'_'+pct+'.png',magick(['png:-','-filter','Lanczos','-resize',pct+'%','-strip','PNG24:-'],buf));
}
function proof(layers,geometry,name){
 let a=[];
 for(let src of layers)a.push('(',...src,'-crop',geometry,'+repage','-background','white','-alpha','remove','-alpha','off',')');
 save('qa/'+name+'.png',magick([...a,'-append','-sample','300%','-strip','PNG24:-']));
}
const ddsv=(p)=>['-size','4096x2048+128','-depth','8','rgba:'+p,'-flip'];
proof([ddsv(inp('B229.ref')),...['SOURCE','PRIOR','CLEAN','READABLE'].map(n=>[qa+n+'.png'])],'199x40+2725+438','SLIPSTREAM_3X');
proof([ddsv(old+'prior.dds'),...['SOURCE','PRIOR','CLEAN','READABLE'].map(n=>[qa+n+'.png'])],'472x34+901+97','KEEP_PREVIOUS_3X');
const saved=save(target,trial);assert(read(saved).equals(trial));
const receipt={
 schema:'outrun.keyboard.Q054.count-pair.conditional.v1',role:'B-owned existing payload reused, manual production only',target,
 status:'ISOLATED_TEST_ONLY_PENDING_INDEPENDENT_C1',runtime:'UNTESTED',c3:'NOT_CLAIMED',release_approved:false,queue_writes:0,remote_writes:0,pack_writes:0,
 scope:'Only the two physical sprites below in Keyboard. Supersedes no artifact until separate approval. No shared/PlayStation/Switch or other language candidates changed.',
 repository:'thp32tt/OutRun2006Tweaks',branch:'korean-localization-recovery-20260928',pinned_reference_head:'dec52a617513084bf640e6b36124ca402df404ae',input_references_sha256:references_sha,
 input_references:refs,source_sha256:h(src),prior_run:45530926148,prior_source_ref:'c03151f87e25946f5d666214bd27a28c3acc8619',
 prior_task_id:task.task_id,prior_task_sha256:h(read(old+'task.json')),ci_prior_sha256:h(ci),prior_correction_report_sha256:h(oldReport),prior_c1_sha256:h(oldPass),edit_base_sha256:h(prev),b229_donor_sha256:h(donor),candidate_sha256:h(trial),producer_sha256:h(read(__filename)),
 dds:{width:W,height:H,orientation:'RAW=FLIPY(READABLE), byte offset 128+4*((2047-y)*4096+x)',channel_masks:[255,65280,16711680,4278190080],native:'RGBA8 little-endian, uncompressed, single mip',header_sha256:h(head),length:trial.length},
 uv_authority:{texture_index:1,xml_normalized_times_actual_dimensions_matches_xy_times_four:true,matched_sprite_count:83,primary:'PC XML XY/UV and HD 4x atlas at 4096x2048, matched exact upstream/source blob',qualifier:'Two stock atlas JSON files declare width 512 despite rect x ending at 1020. Only XYWH x4 is corroborative; their width is not used.',coordinates:'Half-open READABLE native xyxy; raw atlas rect values are xywh.'},
 decisions:{reuse:'Reused two exact approved-text B229 native RGBA glyph layers via its target alpha and per-row bounds. No text redrawing, scaling, font synthesis or background generation. Existing automatic PNGs retained only as references.',
 historical_B229_verdict:oldC.final.review,historical_verdict_carried:false,prior_helper:'Original allowed/protected are exact complements. Conditional trial changes 824 previously protected transparent pixels only; no general relaxation, no mutation of any input or prior mask.',
 witness:'Every exception belongs to both its measured original text bbox and its own B229 target within one exclusive PC UV. No intersection with any other B229 source/target, active painted row or other outstanding coarse hold. Source, CI, immediate prior and official B_RECOVERY01 CLEAN are all FFFFFF00. C1 must reproduce independently.',
 red_test:'Both prior sprites were 70010 unremoved English pixels. Blind donor UV transfer also writes a 261-pixel non-target Slipstream fragment onto #144. Exact per-row donor and source alpha masks exclude all 261.',
 clean:'CLEAN.png starts from the accepted prior and copies verified B_RECOVERY01 plate RGBA only on the 70010 owned source pixels. All original anti-aliased pixels down to alpha 1 included. Only the two B229 targets are then placed.'},
 rows,other_holds_retained:task.holds.filter(t=>!rows.some(r=>r.roi_id===t.roi_id)).map(t=>({roi:t.roi_id,english:t.english,reason:t.reason})),
 protected:{existing_changed_vs_original_preserved:priorKept,previous_599_restored_preserved:priorCorrections,previous_599_by_y115_116_117:byRow,previous_opaque:opaque599,entire_prior_corrections_changed:0,slipstream_excluded:slipKept,slipstream_changed:0,old_protected_touched_conditional_only:cond,old_protected_unaccounted:extra,source_plus_target_union:unionPx,outside_union_unchanged:N-unionPx,outside_union_changed:outside,changed_rgba_vs_immediate_prior:changed,changed_rgba_vs_original:nativeUpdate},
 QA_order:'GRAY/WHITE/BLACK: #119 then #144; each SOURCE, PRIOR, scoped CLEAN, trial READABLE. SLIPSTREAM_3X: rejected B229 then SOURCE/PRIOR/CLEAN/READABLE. KEEP_PREVIOUS_3X: CI before previous 599 repair then SOURCE/PRIOR/CLEAN/READABLE. witness.tsv: per-pixel RGBA hex in little-endian byte order.',
 files_sha256:{...hashes}
};
save('receipt.json',Buffer.from(JSON.stringify(receipt,null,2)+'\n'));
console.log('receipt',hashes['receipt.json'],'producer',receipt.producer_sha256,'candidate',h(trial));

