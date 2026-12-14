'use strict';
// Q061 fourth registered instruction ONLY. No user install paths, uploads or deployment.
// Run from this workspace folder. No dynamic inputs, no font drawing. Build from the
// immutable 3-scope source-only candidate. CI prior, mixed candidate are controls only.
const fs=require('fs'),path=require('path'),cp=require('child_process'),crypto=require('crypto'),assert=require('assert/strict');
const eq=assert.deepEqual,read=f=>fs.readFileSync(f),hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const git=b=>crypto.createHash('sha1').update('blob '+b.length+'\0').update(b).digest('hex');
const check=(f,id)=>{let a=read(f);eq(hash(a),id,f);return a};
const readJSON=f=>JSON.parse(read(f));

const dir='candidate/',qa=dir+'qa/',I='../kor-q061-instructions/',E=I+'inputs/',TH='../kor-q061-three/candidate/',Q='inputs/';
const c1id='fd0693ad50f801f15f29f9001d23c2fcf4203212c474bdeba8674604908468f4';
const c1=JSON.parse(check('../C1/C1_QA_20261214_MAX_REPAIRS_Q061_THREE_ONLY.json',c1id)).records[0];
const earlier=JSON.parse(check('../C1/C1_QA_20261214_MAX_REPAIRS_Q061_INSTRUCTIONS.json',c1.parent_c1_receipt_sha256)).records[0];
const refs=JSON.parse(check(Q+'refs55.json','f441ddaa4429da08e2d3a269d9eedda7c878f9e509f04fb24f1ea469efde4d49'));
for(let row of refs){let b=check(Q+row.name,row.sha256);eq([git(b),b.length,row.ref],[row.blob,row.size,'9f7597bb6d11d10e533044fa918eeff0667f16eb'])}
const target='textures/load/spr_sprani_game_cvt_Exst/C4A2937B_1024x1024.dds';
const uid='Q061_112529fb9e9964f7',en='Double the speed!',label='속도를 2배로!';
const task=JSON.parse(check(E+'task.json','eed486a77082b4f2976c806d08fa3bccabeefcd9ed256853b9070cd27bbf3583')),a=task.painted[0];
eq([c1.target,task.target,task.painted.length,a.roi_id,a.english,a.korean,a.candidate_sha256,c1.verdict],[target,target,1,uid,en,label,refs[0].sha256,'C1_STATIC_PASS']);
eq(a.original_native_lines,[[3609,1027,4031,1112]]);eq(a.translated_native_lines,[[3620,1031,4020,1107]]);
const tr=read(Q+'transcriptions.jsonl').toString('utf8').replace(/^\uFEFF/,'').split(/\r?\n/).filter(Boolean).map(z=>JSON.parse(z)).filter(v=>v.index===61);
eq([tr.length,tr[0].status,tr[0].path],[1,'transcribed_reviewed',target]);eq(tr[0].segments.filter(k=>k.source===en),[{source:en,korean:label}]);
const cross=read(Q+'ab_roi_crosswalk.csv').toString('utf8').split(/\r?\n/).filter(z=>z.startsWith(uid+','));
eq(cross.length,1);assert(cross[0].includes('/candidate_outputs/A/'+refs[0].name+',A,'+target+','+c1.source_dds_sha256+','));
assert(cross[0].endsWith('"[3586, 1017, 4053, 1121]",'+en+','+label+',UNVERIFIED,UNTESTED,NOT_BUILT'));
eq(refs[0].path,'localization/automation_inputs/candidate_outputs/A/'+uid+'_source_k.png');
const s=check(E+'source.dds',c1.source_dds_sha256),p=check(E+'prior.dds',c1.original_run_prior_dds_sha256),b=check(TH+target,c1.candidate_dds_sha256),v=check(I+'candidate/'+target,c1.parent_candidate_dds_sha256);
const W=4096,H=4096,N=W*H,head=s.subarray(0,128),native=b=>new Uint32Array(b.buffer,b.byteOffset+128,N);
eq(hash(head),c1.header_sha256);for(let y of [s,p,b,v]){eq(y.length,128+N*4);assert(head.equals(y.subarray(0,128)))}
const M=(args,b)=>cp.execFileSync('magick',args,{input:b,maxBuffer:80*1024*1024,env:{...process.env,MAGICK_THREAD_LIMIT:'2'}});
const oldQA=(n,fmt='gray',flip=false)=>{
 let name=n+'.png',f=I+'candidate/qa/'+name;check(f,earlier.evidence_png_sha256[name]);return M([f,...(flip?['-flip']:[]),'-depth','8',fmt+':-']);
};
const priorCleanFile=TH+'qa/CLEAN.png';check(priorCleanFile,c1.clean_png_sha256);
const trial=Buffer.from(b),clean=Buffer.concat([head,M([priorCleanFile,'-flip','-depth','8','rgba:-'])]),clean55=Buffer.from(b);
const S=native(s),P=native(p),B=native(b),V=native(v),F=native(trial),C=native(clean),C55=native(clean55);
const sourceOwner=oldQA('SOURCE_OWNER'),targetOwner=oldQA('TARGET_OWNER'),ink=oldQA('LETTERING','rgba'),K=new Uint32Array(ink.buffer,ink.byteOffset,N);
const delta55=Buffer.alloc(N),delta=Buffer.alloc(N);
const pos=(x,y)=>x+(H-1-y)*W;
const contains=(b,x,y)=>b[0]<=x&&x<b[2]&&b[1]<=y&&y<b[3],intersect=(a,b)=>Math.max(a[0],b[0])<Math.min(a[2],b[2])&&Math.max(a[1],b[1])<Math.min(a[3],b[3]);
const inset=(b,u)=>[b[0]-u[0],b[1]-u[1],u[2]-b[2],u[3]-b[3]];
const each=(a,fn)=>{for(let y=a[1];y<a[3];y++)for(let x=a[0];x<a[2];x++)fn(x,y,pos(x,y),W*y+x)};
const grow=(b,x,y)=>{b[0]=Math.min(b[0],x);b[1]=Math.min(b[1],y);b[2]=Math.max(b[2],x+1);b[3]=Math.max(b[3],y+1)},blank=()=>[W,H,0,0];

const atlas=readJSON(E+'4x_C4A2937B_1024x1024_atlas.json');
eq([atlas.width,atlas.height,atlas.regions.length],[4096,4096,132]);
let cells={};for(let [,sId,txt] of read(E+'info.xml').toString('utf8').matchAll(/<Sprite Index="(\d+)" TextureIndex="0">([\s\S]*?)<\/Sprite>/g)){
 const val=k=>Number(txt.split('<'+k+'>')[1].split('</'+k+'>')[0]),xy=['StartX','StartY','EndX','EndY'].map(k=>4*val(k)),fu=['StartU','StartV','EndU','EndV'].map(k=>W*val(k));
 xy.forEach((q,k)=>assert(Math.abs(q-fu[k])<.001));cells[sId]=xy;
}
eq(Object.keys(cells).length,132);
for(let r of atlas.regions){let [x,y,w,h]=r.rect;eq(r.rotated,false);eq(cells[r.name.slice(7)],[x,y,x+w,y+h])}
const uv=cells[55],uv3=[2056,1008,3568,1128],box=[3608,1026,4031,1112],moat=[3593,1011,4046,1127],dest=a.translated_native_lines[0];
eq(uv,[3568,1008,4072,1128]);eq(Object.keys(cells).filter(k=>intersect(uv,cells[k])),['55']);
for(let h of task.holds)assert(!intersect(h.bbox_xyxy,uv));
function comps(w,h,isIn,seed,use){
 let seen=Buffer.alloc(w*h),fifo=new Int32Array(w*h),groups=[];
 for(let q=0;q<w*h;q++){
  if(seen[q]||!isIn(q))continue;let front=0,back=1,k=0,b=blank();
  fifo[0]=q;seen[q]=1;
  while(front<back){
   let ix=fifo[front++],x=ix%w,y=Math.floor(ix/w);
   grow(b,x,y);if(seed(ix))k++;
   for(let y0=Math.max(0,y-1);y0<=Math.min(h-1,y+1);y0++)for(let x0=Math.max(0,x-1);x0<=Math.min(w-1,x+1);x0++){
    let i=y0*w+x0;if(seen[i]||!isIn(i))continue;seen[i]=1;fifo[back++]=i;
   }
  }
  let row={bbox:b,alpha_pixels:back,seeds:k};groups.push(row);use(row,fifo.subarray(0,back));
 }
 return groups;
}

// Deterministic renderer for the existing registered PNG only: CI 95% cap,
// box-centred fit, 8-bit premultiplied RGBA and separable radius-three Lanczos.
// Its output is checked against every eligible persisted alpha/color sample,
// not accepted from visual similarity. No text/font/glyph is rendered.
function sampleWeights(n,m){
 let r=n/m,weights=[],stretch=Math.max(1,r),span=stretch*3;
 const sinc=x=>{let v=Math.PI*x;return v===0?1:Math.sin(v)/v};
 for(let j=0;j<m;j++){
  let mid=(j+.5)*r,beg=Math.max(0,Math.floor(mid-span+.5)),end=Math.min(n,Math.floor(mid+span+.5)),w=[],total=0;
  for(let k=beg;k<end;k++){let q=(k+.5-mid)/stretch,weight=Math.abs(q)<3?sinc(q)*sinc(q/3):0;w.push(weight);total+=weight}
  weights.push([beg,w.map(a=>Math.round(a*4194304/total))]);
 }
 return weights;
}
function fitPrior(source,sw,sh){
 let bb=[sw,sh,0,0],solid=0;
 for(let j=0;j<sw*sh;j++)if(source[j*4+3]>15){
  let x=j%sw,y=Math.floor(j/sw);bb=[Math.min(x,bb[0]),Math.min(y,bb[1]),Math.max(x+1,bb[2]),Math.max(y+1,bb[3])];solid++;
 }
 eq(bb,[170,178,2051,537]);eq(solid,589827);
 const x1=bb[0],y1=bb[1],cw=bb[2]-x1,ch=bb[3]-y1;
 const cap=Math.min(1,Math.floor(.95*(4031-3609))/cw,Math.floor(.95*(1112-1027))/ch),fw=Math.floor(cw*cap),fh=Math.floor(ch*cap);
 eq([fw,fh],[400,76]);const hx=sampleWeights(cw,fw),vy=sampleWeights(ch,fh);
 const prec=Buffer.alloc(cw*ch*4),line=Buffer.alloc(fw*ch*4),final=Buffer.alloc(fw*fh*4);
 for(let y=0;y<ch;y++)for(let x=0;x<cw;x++){
  const j=((y+y1)*sw+x+x1)*4,k=(y*cw+x)*4,a=source[j+3];if(a<=15)continue;
  prec[k+3]=a;for(let c=0;c<3;c++)prec[k+c]=Math.round(source[j+c]*a/255);
 }
 const scan=(from,i,step,w)=>{
   let d=2097152;for(let k=0;k<w.length;k++)d+=w[k]*from[i+step*k];return Math.min(255,Math.max(0,Math.floor(d/4194304)));
 };
 for(let y=0;y<ch;y++)for(let x=0;x<fw;x++){
   let [beg,w]=hx[x];for(let c=0;c<4;c++)line[4*(y*fw+x)+c]=scan(prec,4*(y*cw+beg)+c,4,w);
 }
 for(let y=0;y<fh;y++)for(let x=0;x<fw;x++){
   let [beg,w]=vy[y];for(let c=0;c<4;c++)final[4*(y*fw+x)+c]=scan(line,4*(beg*fw+x)+c,4*fw,w);
 }
 for(let k=0;k<final.length;k+=4){
   let a=final[k+3];for(let c=0;c<3;c++)final[k+c]=a?Math.min(255,Math.floor(final[k+c]*255/a)):0;
 }
 return final;
}

const A=M([Q+refs[0].name,'-depth','8','rgba:-']);eq(A.length,2172*724*4);
const glyph=fitPrior(A,2172,724);
eq(hash(glyph),'bd4f210cce6ed6f33e85bce326869ee74aa7f67f78cd33a563cf7c92dfdc17c4');
const src=Buffer.alloc(504*120),empty=0x00ffffff,gray=0x00e7e7e7;
let originBounds=blank(),whiteBG=0,grayBG=0,nearby=0,high=0,low=0,owned=0,foot=blank();
each(uv,(x,y,i,j)=>{
 assert(B[i]===S[i]&&V[i]===P[i]&&C[i]===S[i]&&C55[i]===S[i]&&!sourceOwner[j]&&!targetOwner[j]&&!K[j]);
 let t=S[i]>>>24;
 if(t){
  assert(contains(box,x,y)&&contains(a.roi,x,y));grow(originBounds,x,y);owned++;
  if(t>=16){high++;grow(foot,x,y)}else{low++;eq(S[i]&0xffffff,empty)}
  src[(y-1008)*504+x-3568]=t;
 }else{
  if(S[i]===gray)grayBG++;else{eq(S[i],empty);whiteBG++}
  if(contains(moat,x,y)){eq(S[i],empty);nearby++}
 }
});
eq([originBounds,foot,owned,high,low,whiteBG,grayBG,nearby],[box,a.original_native_lines[0],27354,27192,162,32463,663,25194]);
const groups=comps(504,120,i=>src[i]>0,i=>src[i]>15,(q,points)=>{
 eq([q.alpha_pixels,q.seeds],[27354,27192]);
 for(const z of points){let x=3568+z%504,y=1008+Math.floor(z/504),i=pos(x,y);
  sourceOwner[W*y+x]=255;C[i]=C55[i]=F[i]=empty;
 }
});
eq(groups.length,1);assert(Math.min(...inset(box,uv))>0);
const boxK=blank();
for(let j=0;j<400*76;j++){
 const pixel=glyph.readUInt32LE(4*j);if(!(pixel>>>24))continue;
 const x=3620+j%400,y=1031+Math.floor(j/400),i=pos(x,y),f=W*y+x;
 assert(contains(box,x,y)&&contains(uv,x,y));eq(C[i],empty);eq(C55[i],empty);eq(K[f],0);
 grow(boxK,x,y);K[f]=F[i]=pixel;targetOwner[f]=255;
}
eq(boxK,dest);eq(inset(dest,box),[12,5,11,5]);
function pastComposite(base,g){
 const A=base>>>24,a=g>>>24;
 if(!a)return base;if(!A||a===255)return g;
 let den=255*a+(255-a)*A,out=Math.round(den/255)*16777216;
 for(let k=0;k<3;k++){let q=8*k;out+=Math.round((((g>>>q)&255)*a*255+(255-a)*A*((base>>>q)&255))/den)*(1<<q)}
 return out;
}
const boundary=['class\tx\ty\tRAW_y\tORIGINAL\tCI_1097706f\tNEW_CLEAN\tREGISTERED_A\tFINAL'];
const rgba=(ar,n)=>ar.toString('hex',n,n+4);
let hidden=0,opaqueHidden=0,unmixed=0,ghost=0,blended=0,changedBlend=0,exactK=0,kPositive=0,d55=0,plateCount=0,bodyCount=0,grayUntouched=0;
each(uv,(x,y,i,j)=>{
 let orig=S[i],alpha=orig>>>24,k=K[j],ka=k>>>24,f=F[i],prior=P[i];
 let expected=pastComposite(alpha>15?0:orig,k);
 eq(expected,prior,'legacy reproduction mismatch '+x+','+y);
 if(orig===gray){eq(F[i],gray);eq(C[i],gray);grayUntouched++}
 if(ka){eq(f,k);kPositive++;if(k===prior)exactK++;if(!alpha||alpha>=16){eq(f,prior);unmixed++}}
 if(!ka){eq(f,C[i]);eq(f>>>24,0)}
 let log='';
 if(alpha&&alpha<=15){
   if(ka){blended++;if(f!==prior){changedBlend++;log='A_OVER_ENGLISH_FIXED'}else log='A_OVER_ENGLISH_EQUAL'}
   else{eq(prior,orig);eq(f,empty);ghost++;log='ENGLISH_ONLY_REMOVED'}
 }else if(prior===0){
   assert(alpha>=16&&sourceOwner[j]&&!ka&&contains(a.original_native_lines[0],x,y));eq(f,empty);hidden++;
   if(alpha===255)opaqueHidden++;log='OWNED_OLD_CLEAN_ZERO_RGB';
 }else{eq(f,prior)}
 if(log){let o=128+4*i;boundary.push([log,x,y,H-1-y,rgba(s,o),rgba(p,o),rgba(clean,o),rgba(ink,4*j),rgba(trial,o)].join('\t'))}
 if(C[i]!==S[i])plateCount++;if(targetOwner[j]||sourceOwner[j])bodyCount++;
 if(f!==B[i]){delta55[j]=255;d55++}
});
eq([unmixed,ghost,blended,changedBlend,hidden,opaqueHidden,exactK,kPositive,plateCount,grayUntouched],[27079,113,49,8,3289,2987,27120,27128,27354,663]);
eq(boundary.length,3452);
let diffS=0,diffB=0,diffV=0,scope=0,sOwn=0,kOwn=0,varyA=0;
for(let y=0;y<H;y++)for(let i=pos(0,y),j=W*y,end=j+W;j<end;j++,i++){
 const is55=y>=1008&&y<1128&&i%W>=3568&&i%W<4072;
 if(!is55&&(F[i]!==B[i]||C55[i]!==B[i]))throw Error('changed approved or unrelated area');
 if((F[i]!==B[i])!==!!delta55[j])throw Error('delta55 mismatch');
 if((C[i]!==S[i])!==!!sourceOwner[j]||(F[i]!==C[i])!==!!targetOwner[j])throw Error('ownership mismatch');
 if(sourceOwner[j])sOwn++;if(targetOwner[j])kOwn++;if(sourceOwner[j]||targetOwner[j])scope++;
 if(F[i]!==S[i]){delta[j]=255;diffS++}
 if(F[i]!==B[i])diffB++;if(F[i]!==V[i])diffV++;if((F[i]>>>24)!==(V[i]>>>24))varyA++;
}
eq([sOwn,kOwn,diffB,diffS,diffV,varyA],[120865,105345,d55,98574+d55,3410,121]);
const details={source55:owned,source55_high:high,source55_low:low,original_alpha0_white:whiteBG,moat_samples:nearby,gray_pixels:grayUntouched,gray_changed:0,old_55_reproduced:504*120,unmixed_glyph:unmixed,unmixed_mismatch:0,eng_low_was_under_glyph:blended,changed_under_glyph:changedBlend,old_solo_English_removed:ghost,old_hidden_clear_owned:hidden,old_hidden_original_opaque:opaqueHidden,prior_lettering_identical:exactK,new_lettering:kPositive,owner_union55:bodyCount,delta55:d55,delta_vs_3:diffB,delta_vs_mixed:diffV,alpha_changes_vs_mixed:varyA,delta_vs_source:diffS,all_ink_owners:sOwn,all_letter_owners:kOwn,combined_union:scope,protected_outside_combined:N-scope,other_sprites:128};
console.log(JSON.stringify({sha:hash(trial),details}));
if(process.argv.includes('--dry'))process.exit(0);
eq(hash(trial),'70bf0b073c6d13431e05238d64bcd62613f29044a7f057c75558768a50ae110b');
eq([d55,diffS,scope],[30454,129028,129215]);
const assets={};
function save(r,data){
 let f=dir+r;fs.mkdirSync(path.dirname(f),{recursive:true});
 if(fs.existsSync(f))assert(read(f).equals(data),'no replacement of '+r);else fs.writeFileSync(f,data,{flag:'wx'});
 eq(hash(read(f)),hash(data));assets[r]=hash(data);return f;
}
const readDir='qa/';
function rawPNG(k,buf,flip=false,gray=false){
 let type=gray?'gray:-':'rgba:-', src=['-size','4096x4096','-depth','8',type,...(flip?['-flip']:[]),'-strip','-define','png:exclude-chunk=date,time','-define','png:compression-level=4',...(gray?['-type','Grayscale','-define','png:color-type=0','PNG:-']:['PNG32:-'])];
 let file=save(readDir+k+'.png',M(src,buf));assert(M([file,...(flip?['-flip']:[]),'-depth','8',type]).equals(buf),'PNG byte readback: '+k);
}

save('qa/WITNESS_3451.tsv',Buffer.from(boundary.join('\n')+'\n'));
for(let [name,v] of [['SOURCE_OWNER',sourceOwner],['TARGET_OWNER',targetOwner],['DELTA',delta],['DELTA55',delta55]])rawPNG(name,v,false,true);
for(let [name,v] of [['CLEAN',clean],['CLEAN55',clean55],['READABLE',trial]])rawPNG(name,v.subarray(128),true);
rawPNG('RAW',trial.subarray(128));rawPNG('LETTERING',ink);
const donor=M(['-size','400x76','-depth','8','rgba:-','-strip','PNG32:-'],glyph);
save('qa/A55_REGISTERED.png',donor);
assert(M([qa+'A55_REGISTERED.png','-depth','8','rgba:-']).equals(glyph));
function sheet(frames,rect,bg,threshold=false){
 const [left,top,right,bottom]=rect,w=right-left,h=bottom-top,buf=Buffer.alloc(4*w*h*frames.length);
 for(let n=0;n<frames.length;n++)for(let y=top;y<bottom;y++){
  let q=128+4*pos(left,y);frames[n].copy(buf,4*w*(n*h+y-top),q,q+4*w);
 }
 let args=['-regard-warnings','-size',w+'x'+h*frames.length,'-depth','8','rgba:-'];
 let img=M([...args,...(threshold?['-alpha','extract','-threshold','0']:['-background',bg,'-alpha','remove','-alpha','off']),'-strip','PNG24:-'],buf);
 eq([img.readUInt32BE(16),img.readUInt32BE(20)],[w,h*frames.length]);return img;
}
const std=[s,clean,v,trial];
for(let [label,bg]of [['BLACK','black'],['GRAY','#777777'],['WHITE','white']]){
 for(let [name,region]of [['ALL_FOUR',[2056,1008,4072,1128]],['ONLY_55',uv]]){
  let proof=sheet(std,region,bg);
  save('qa/'+name+'_'+label+'_100.png',proof);
  for(let n of [75,50,25])save('qa/'+name+'_'+label+'_'+n+'.png',M(['png:-','-filter','Lanczos','-resize',n+'%','-strip','PNG24:-'],proof));
 }
}
save('qa/CONTEXT.png',sheet([s,b,clean55,trial],[2016,912,4072,1184],'#777777'));
save('qa/ALPHA_GT0_55.png',sheet(std,uv,'white',true));
for(let [name,crop]of [['left',[3596,1016,3706,1118]],['right',[3982,1016,4040,1118]]]){
 for(let [mode,mask]of [['REAL',false],['ALPHA_GT0',true]]){
  let img=sheet(std,crop,'black',mask);
  save('qa/EDGE_'+name+'_'+mode+'_4X.png',M(['png:-','-sample','400%','-strip','PNG24:-'],img));
 }
}
save(target,trial);
const refsProduction=[
 ['tools/localization/hd_existing_candidate_salvage.py','da0f15725b1587d7699d0d998e58c30b3873db96','candidate fringe threshold=15'],
 ['tools/localization/hd_cleanplate_repair.py','d9f00e482a8cc7dacf946c0730d2fe04301f3a45','95% extent cap and centred uniform sizing'],
 ['tools/localization/hd_strict_qa.py','f0c6e6a66d2bfa22a66f1c9e0c972d1f61d94ae2','source and donor threshold, Lanczos, removal and original composite']
];
const receipt={
 schema:'outrun.Q061.four.v1',status:'PRIVATE_TEST_ONLY_REQUEST_NEW_C1_FOR_NEW_SHA_NO_CARRIED_APPROVAL',runtime:'UNTESTED',release_approved:false,c3:'NOT_RUN',
 target,scope:'Common PC TextureIndex=0, four isolated physical instructions. #52 #53 #54 unchanged from the frozen source-only candidate. #55 evaluated as a NEW material scope on a new SHA. No other UI, platform, deployment or controller changes.',
 new_scope:{sprite:55,roi:uid,owner:'A',en,label,source_status:'transcribed_reviewed',crosswalk_status:'CANDIDATE_ONLY_QA_UNVERIFIED',uv,original_alpha_gt0:box,original_alpha_ge16:foot,donor_bbox_alpha_ge16:[170,178,2051,537],native_placed:boxK,original_ink_margins:inset(boxK,box),outer_uv_margins:inset(boxK,uv),source_components:1},
 other_reviewed_scopes:c1.checked_lines.map(x=>({sprite:x.sprite,id:x.id})),unrelated_original_held:task.holds.filter(r=>!['Q061_d09b126a2b69bc9e','Q061_ec334afe238fd69e','Q061_c1c73f966f0ec18f'].includes(r.roi_id)).map(r=>r.roi_id),
 asset_ref:refs[0].ref,source_ci_ref:'c03151f87e25946f5d666214bd27a28c3acc8619',ci_run:45530926148,ci_artifact:14986748708,task_id:task.task_id,
 source_sha256:hash(s),prior_ci_control_sha256:hash(p),edit_base_sha256:hash(b),prior_mixed_control_sha256:hash(v),prior_three_c1_sha256:c1id,previous_mixed_c1_sha256:c1.parent_c1_receipt_sha256,
 prior_three_only_receipt_sha256:c1.producer_metadata_sha256,previous_three_only_verdict_not_migrated:true,previous_C1_frozen55:earlier.preserved_55.verdict,previous_13_DDS_overlay_unchanged:true,
 trial_sha256:hash(trial),bytes:trial.length,format:'DDS RGBA8 little-endian, native 4096 squared, mip 1. Identical 128-byte header. READABLE=flipY(RAW), half-open READABLE xyxy.',header_sha256:hash(head),
 producer_sha256:hash(read(__filename)),input_refs55:refs,original_references:readJSON(E+'sources.json').filter(r=>['source.dds','4x_C4A2937B_1024x1024_atlas.json','info.xml'].includes(r.name)),producer_algorithm_identity:refsProduction,
 placement_method:'One measured 1881x359 crop from exact registered role A lettering PNG. Retain only input pixels with alpha >15 as in the producer CI. 95% source INK cap, uniform fit by native integer floor to 400x76. Reconstruct the original registered PNG sampling by 22-bit normalized Lanczos-3 on 8-bit premultiplied channels. The recomposition of OLD glyphs over the OLD alpha>=16 removal rule matches EVERY prior #55 RGBA texel. New output uses only the thus proven lettering over the newly isolated, fully clean plate.',
 donor_glyph_raw_sha256:hash(glyph),proof_measures:details,
 clean_proof:'Single complete 8-component within #55 original text UV contains all 27,354 original alpha-positive texels. 25,194 existing transparent samples in original ink box plus 15-px surround are unanimously FFFFFF00. All 663 gray alpha-zero border samples are at least 16 Chebyshev pixels away and unchanged. The 3,289 old 00000000 literals changed to FFFFFF00 are ALL in the original >=16 text mask (2,987 original alpha255); no other hidden prior-zero change allowed.',
 witness_rule:'WITNESS_3451: 3,289 old high-alpha English mask points cleared to black in CI, 113 solo low-alpha English residue points, and 49 low-alpha points under registered letters (8 mixed-color/alpha corrections plus 41 physically identical). A55_REGISTERED is the 400x76 native transported effect only; transparent samples in it are not copied over non-owned pixels.',
 evidence_order:'ONLY_55, ALL_FOUR, EDGE and ALPHA_GT0: SOURCE, fully CLEAN, previously mixed control e50bd029, NEW FINAL. CONTEXT: SOURCE, approved three b1e6d050, #55-only CLEAN on approved three, NEW FINAL. Thresholds diagnostic only. Original source and parent references remain in the separate prior proof folder.',
 deploy_guard:'NO user installation. Do not replace unknown or modified variants. Before any separate future test installation, verify exact current DDS hash and original backdrop, keep a byte-for-byte backup and verify restoration. Hash equality does not imply package approval. User home installation hash is unknown.',
 files_sha256:{...assets}};
save('receipt.json',Buffer.from(JSON.stringify(receipt,null,2)+'\n'));console.log('receipt',assets['receipt.json'],'producer',receipt.producer_sha256,'trial',receipt.trial_sha256);

