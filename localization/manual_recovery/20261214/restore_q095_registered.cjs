'use strict';
// Offline, non-release Q095 extension. Only current A/B letterings and the exact prior common DDS.
// Coordinate convention: READABLE native half-open xyxy unless specifically marked RAW.
const fs=require('fs'),path=require('path'),cp=require('child_process'),crypto=require('crypto'),assert=require('assert/strict');
const eq=assert.deepEqual,read=f=>fs.readFileSync(f),hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const git=b=>crypto.createHash('sha1').update('blob '+b.length+'\0').update(b).digest('hex');
const check=(f,id)=>{let a=read(f);eq(hash(a),id,f);return a};
const readJSON=f=>JSON.parse(read(f));
const R='../kor-q095-repair/',I=R+'inputs/',Q='inputs/',target='textures/load/spr_sprani_selector_cvt_Exst/37759842_1024x1024.dds',dir='candidate/',qa=dir+'qa/';
const pin='570815300283c9f32a76fc32246a0083f50fa339';
const refs=JSON.parse(check(Q+'refs.json','9b4152609bd29a59b12b97fb7615b4cd62b1542f16c51715da9c108d4b9df359'));
const reg=JSON.parse(check(Q+'registered_refs.json','e2773698dca5f660974f7331cca4efd0a8cfcc5e5c7b7cafcb546a4de02ffcd9'));
const oldRefs=JSON.parse(check(I+'source_refs.json','e32db6ba7a3f437c77ff122aa3c7b54e3149bc4b716021634a2dc36d68d3785c'));
for(let r of refs.concat(reg)){
 if(r.name.endsWith('donor.dds')||(/_k.png$/.test(r.name)&&r.name.startsWith('../')))continue;
 let b=check(r.name.startsWith('../')?r.name:Q+r.name,r.sha256);eq(git(b),r.blob);eq(b.length,r.bytes);
}
const masksRef=oldRefs.filter(k=>k.name.endsWith('.png')).map(k=>{let b=read(I+k.name);eq(git(b),k.blob);eq(b.length,k.length);return {...k,ref:'c03151f87e25946f5d666214bd27a28c3acc8619',sha256:hash(b)}});
const task=JSON.parse(check(I+'task.json','c5a74338b36819f955cfc1aab383ed930035dc302c4c06e775819e7e3b4836fd'));
eq([task.target,task.task_id,task.orientation],[target,'HDAT-15c55c7b8c25fd590e80080d','FLIPY']);
const oldReport=JSON.parse(check(R+'candidate/report.json','15770f262214cb965e43dae8eb681a6311f09101808c5095a35ec40250853c1f'));
const priorC1=check('../C1/C1_QA_20261214_MAX_REPAIRS_Q095.json','b3765a18f73cd1953e3e340bb3b668573c1a27ed4b98d682bcb03954eb2e23fd');
eq(git(priorC1),'c955ee00c03b3d0a4ceb7bea3d53887f5524c73d');
const c1=JSON.parse(priorC1).records[0],A=readJSON(I+'A81.json');
eq([c1.target,c1.verdict,c1.candidate_dds_sha256],[target,'C1_STATIC_PASS',oldReport.final_dds_sha256]);
eq([task.source_dds_sha256,task.candidate_dds_sha256],[c1.source_dds_sha256,c1.prior_dds_sha256]);
const s=check(I+'source.dds',c1.source_dds_sha256),ci=check(I+'prior.dds',c1.prior_dds_sha256),p=check(R+'candidate/'+target,c1.candidate_dds_sha256),psd=check(I+'v02.psd',c1.PSD_sha256);
const W=4096,H=4096,N=W*H,head=s.subarray(0,128);
eq([12,16,28,88,92,96,100,104].map(o=>head.readUInt32LE(o)),[H,W,1,32,255,65280,16711680,4278190080]);eq(hash(head),oldReport.header_sha256);
for(let v of [s,p,ci]){eq(v.length,128+4*N);assert(head.equals(v.subarray(0,128)))}
const native=b=>new Uint32Array(b.buffer,b.byteOffset+128,N),S=native(s),P=native(p),CI=native(ci);
const clean=Buffer.from(p),C=native(clean),trial=Buffer.from(p),F=native(trial),ink=Buffer.alloc(4*N),K=new Uint32Array(ink.buffer,ink.byteOffset,N);
const pos=(x,y)=>x+(H-1-y)*W;
const contains=(b,x,y)=>b[0]<=x&&x<b[2]&&b[1]<=y&&y<b[3],intersect=(a,b)=>Math.max(a[0],b[0])<Math.min(a[2],b[2])&&Math.max(a[1],b[1])<Math.min(a[3],b[3]);
const inset=(b,u)=>[b[0]-u[0],b[1]-u[1],u[2]-b[2],u[3]-b[3]];
const each=(a,fn)=>{for(let y=a[1];y<a[3];y++)for(let x=a[0];x<a[2];x++)fn(x,y,pos(x,y),W*y+x)};
const grow=(b,x,y)=>{b[0]=Math.min(b[0],x);b[1]=Math.min(b[1],y);b[2]=Math.max(b[2],x+1);b[3]=Math.max(b[3],y+1)},blank=()=>[W,H,0,0];
const xml=read(Q+'info.xml').toString('utf8'),atlas=readJSON(Q+'4x_37759842_1024x1024_atlas.json');
eq([atlas.width,atlas.height,atlas.regions.length],[W,H,87]);eq(git(read(Q+'4x_37759842_1024x1024_atlas.json')),A.atlas_provenance.git_blob_sha1);
let cells={};for(let [,sId,txt] of xml.matchAll(/<Sprite Index="(\d+)" TextureIndex="32">([\s\S]*?)<\/Sprite>/g)){
 let val=k=>Number(txt.split('<'+k+'>')[1].split('</'+k+'>')[0]);const xy=['StartX','StartY','EndX','EndY'].map(k=>4*val(k)),u=['StartU','StartV','EndU','EndV'].map(k=>W*val(k));
 xy.forEach((z,i)=>assert(Math.abs(z-u[i])<.001));cells[sId]=xy;
}
eq(Object.keys(cells).length,87);
for(let r of atlas.regions){let [x,y,w,h]=r.rect;eq(r.rotated,false);eq(cells[r.name.slice(7)],[x,y,x+w,y+h])}
const M=(args,b)=>cp.execFileSync('magick',args,{input:b,maxBuffer:80*1024*1024,env:{...process.env,MAGICK_THREAD_LIMIT:'2'}});
const helper=(k,fmt='gray')=>M([I+k+'.png','-depth','8',fmt+':-']);
const allM=helper('letters'),core=helper('core'),allowed=helper('allowed'),protectedM=helper('protected'),plate=helper('plate','rgba');
eq([allM.length,core.length,allowed.length,protectedM.length,plate.length],[N,N,N,N,4*N]);
const sourceOwner=Buffer.alloc(N),targetOwner=Buffer.alloc(N),delta=Buffer.alloc(N);
const regRows=[
 {id:445,idx:63,n:778,uid:'Q095_b69d89272fa52a60',role:'A',label:'잠시 기다려 주세요.',en:'Please stand by.',uv:[0,528,1544,728],box:[159,537,1369,714],psdBox:[171,545,1341,680],psdInk:56679,src:146438,cc:[61788,54190,30460],wh:[2126,740],kept:[130521,90579,142399],dust:743,cut:[53,235,2064,485],fit:'1190x168'},
 {id:464,idx:82,n:789,uid:'Q095_13497d0995cb4553',role:'B',label:'수동',en:'Manual',uv:[2800,208,3352,344],box:[2876,218,3276,330],psdBox:[2894,237,3257,311],psdInk:15012,src:36825,cc:[36825],wh:[2172,724],kept:[506502],dust:312,cut:[536,88,1683,635],fit:'390x106'},
 {id:467,idx:85,n:798,uid:'Q095_4c3294f9e9264168',role:'A',label:'튜닝',en:'Tuned',uv:[2976,40,3368,160],box:[3003,41,3341,153],psdBox:[3022,60,3322,134],psdInk:11420,src:31092,cc:[31092],wh:[2153,730],kept:[1004204],dust:18,cut:[276,1,2020,716],fit:'328x106'}
];
// Read exact PSD records, 1-based file order; only needed channels, no PSD compositing.
assert.equal(psd.toString('ascii',0,4),'8BPS'); const be16=i=>psd.readUInt16BE(i),be32=i=>psd.readUInt32BE(i);
assert.deepEqual([be16(4),be32(14),be32(18),be16(22),be16(24)],[1,H,W,8,3]);
let j=26;for(let n=0;n<2;n++)j+=4+be32(j);j+=8;
const count=Math.abs(psd.readInt16BE(j));j+=2;assert.equal(count,825);
const layers=[null];
for(let n=1;n<=count;n++){
 let t=psd.readInt32BE(j),l=psd.readInt32BE(j+4),b=psd.readInt32BE(j+8),r=psd.readInt32BE(j+12);
 let nc=be16(j+16),ch=[];j+=18;
 for(let k=0;k<nc;k++){ch.push({id:psd.readInt16BE(j),size:be32(j+2)});j+=6;}
 let e=j+16; e+=4+be32(e);e+=4+be32(e); let name=psd.toString("latin1",e+1,e+1+psd[e]);let blend=psd.toString("ascii",j+4,j+8),vis=!(psd[j+10]&2),alpha=psd[j+8];j+=16+be32(j+12);layers.push({name,blend,vis,alpha,l,t,r,b,w:r-l,h:b-t,ch});
}
for(const L of layers.slice(1))for(const q of L.ch){q.off=j;j+=q.size;}
function channel(n,id){
 let L=layers[n],kk='c'+id;
 if(L[kk])return L[kk];
 let q=L.ch.find(v=>v.id===id), o=q.off, size=L.w*L.h, z=Buffer.alloc(size),k=0;
 assert.equal(be16(o),1);o+=2+2*L.h;
 while(o<q.off+q.size){
  let run=psd[o++];
  if(run===128)continue;
  if(run<128){run++;psd.copy(z,k,o,o+run);k+=run;o+=run;}
  else{run=257-run;z.fill(psd[o++],k,k+run);k+=run;}
 }
 assert.equal(k,size);assert.equal(o,q.off+q.size);L[kk]=z;return z;
}
function sample(n,x,y,id=-1){const v=layers[n];if(x<v.l||x>=v.r||y<v.t||y>=v.b)return 0;return channel(n,id)[(y-v.t)*v.w+x-v.l];}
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
const witness=['class\tsprite\tx\ty\tRAW_y\tSRC_RGBA\tPREVIOUS_RGBA\tLEGACY_PLATE\tSCOPED_CLEAN\tFINAL_RGBA\tPSD_owner_layer\tPSD_owning_alpha'];
let enzo=0,tuned=0;
const rgba=(v,k)=>v.toString('hex',k,k+4);
for(let r of regRows){
 const {id,idx,n,uid,uv,box,en,label:ko}=r;
 const t=task.holds.find(q=>q.roi_id===uid),a=A.rows.find(q=>q.idx===idx),L=layers[n],original=reg.find(z=>z.name.startsWith(uid+'_'));
 eq([t.english,t.korean,a.korean_lines],[en,ko,[ko]]);eq(cells[id],uv);eq(A.binding.localized_indices.includes(idx),true);
 eq([L.name,L.vis,L.l,L.t,L.r,L.b],[en,true,...r.psdBox]);eq([layers[749].name,layers[749].vis],['Enzo-Ferrari-logo',true]);
 assert(original.path.includes('/'+r.role+'/')&&original.ref===pin);
 for(let [k,u] of Object.entries(cells))if(+k!==id)assert(!intersect(u,uv),'foreign UV');
 for(let z of task.painted)assert(!intersect(z.roi,box),'painted overlap');
 for(let z of task.holds)if(z.roi_id!==uid)assert(!intersect(z.bbox_xyxy,box),'coarse intersection');
 for(let z of A.rows)if(z.idx!==idx)assert(!intersect(z.source_effect_bbox,box)&&!intersect(z.localized_bbox,box),'historical other text');
 const [l,t0,right,bottom]=uv,w=right-l,h=bottom-t0, xy=q=>[l+q%w,t0+Math.floor(q/w)],ownBox=blank(),all=Buffer.alloc(w*h),corePSD=Buffer.alloc(w*h);
 let active=0,seed=0;
 each(uv,(x,y,pix,j)=>{
  if(S[pix]!==P[pix]||S[pix]!==CI[pix])throw Error('UV not pristine');
  let i=(y-t0)*w+x-l;
  all[i]=(S[pix]>>>24)>0?1:0;corePSD[i]=sample(n,x,y);
  if(corePSD[i]&&!all[i])throw Error('PSD text outside visible support');
  if(allM[j]!==255*all[i]||core[j]!==255*all[i]||protectedM[j]!==0)throw Error('Mismatched source alpha');
  if(corePSD[i])seed++;
 });
 eq(seed,r.psdInk);
 const sg=comps(w,h,i=>all[i],i=>corePSD[i],(g,q)=>{
  for(let i of q){
   let [x,y]=xy(i),j=y*W+x,k=pos(x,y);
   if(!g.seeds){
    assert(id===445&&y===528&&x>=1331&&x<1342);eq(sample(749,x,y),255);eq(S[k],0x01010101);eq(plate.readUInt32LE(4*j),0);
    enzo++;continue;
   }
   assert(contains(box,x,y)&&contains(a.source_effect_bbox,x,y));eq(allowed[j],255);eq(plate.readUInt32LE(4*j),0);
   if(!contains(t.bbox_xyxy,x,y)){
     assert(id===467&&x===3340&&y>=56&&y<=66);assert((S[k]>>>24)>=1&&(S[k]>>>24)<=3);tuned++;
   }
   active++;grow(ownBox,x,y);sourceOwner[j]=255;C[k]=F[k]=plate.readUInt32LE(4*j);
  }
 });
 eq(sg.filter(g=>g.seeds).map(g=>g.alpha_pixels),r.cc);eq(active,r.src);eq(ownBox,box);
 r.prior_hold=t.reason;r.coarse=t.bbox_xyxy;r.legacy_source=a.source_effect_bbox;
 r.component_readable=sg.map(z=>({...z,bbox:z.bbox.map((v,i)=>v+(i%2?t0:l))}));
 const raw=M([Q+original.name,'-depth','8','rgba:-']),[u,v]=r.wh;eq(raw.length,4*u*v);
 let crop=blank(),dust=0;
 const dg=comps(u,v,i=>raw[4*i+3]>0,i=>raw[4*i+3]>=16,(g,ps)=>{
   if(g.seeds){for(let i of ps)grow(crop,i%u,Math.floor(i/u));return}
   for(let i of ps){eq(raw[i*4+3],1);raw.fill(0,i*4,i*4+4);dust++}
 });
 eq(dg.filter(g=>g.seeds).map(g=>g.alpha_pixels),r.kept);eq([crop,dust],[r.cut,r.dust]);
 let [x1,y1,x2,y2]=crop,cw=x2-x1,ch=y2-y1;
 const args=['-size',u+'x'+v,'-depth','8','rgba:-','-crop',cw+'x'+ch+'+'+x1+'+'+y1,'+repage','-filter','Lanczos','-resize',r.fit];
 let [dw,dh]=M([...args,'-format','%w %h','info:'],raw).toString().trim().split(' ').map(Number);
 let resized=M([...args,'-depth','8','rgba:-'],raw);eq(resized.length,4*dw*dh);
 assert(Math.abs(dw/dh/(cw/ch)-1)<.007);
 const x0=Math.floor((box[0]+box[2]-dw)/2),y0=Math.floor((box[1]+box[3]-dh)/2),b=blank();let cnt=0;
 for(let yy=0;yy<dh;yy++)for(let xx=0;xx<dw;xx++){
  let word=resized.readUInt32LE(4*(yy*dw+xx));if(!(word>>>24))continue;
  let x=xx+x0,y=yy+y0,i=pos(x,y),j=y*W+x;
  assert(contains(box,x,y)&&contains(t.bbox_xyxy,x,y)&&contains(uv,x,y));
  assert(!C[i]||!(C[i]>>>24));eq(allowed[j],255);eq(protectedM[j],0);
  targetOwner[j]=255;K[j]=word;F[i]=word;grow(b,x,y);cnt++;
 }
 assert(Math.min(...inset(b,box))>0);
 r.donor=original.name;r.lettering_method='Native A/B PNG; retain alpha-positive 8-components with >=16 seed, discard only unconnected alpha=1 dust. Uniform Lanczos fit with centered placement.';r.destination=[x0,y0,x0+dw,y0+dh];r.actual_lettering=b;r.ink=cnt;r.margins_LTRB=inset(b,box);r.uv_margins_LTRB=inset(b,uv);
 let changed=0,union=0,common=0,red=0,remnants=0;
 each(uv,(x,y,i,j)=>{
  let own=sourceOwner[j]!==0,kr=targetOwner[j]!==0;
  if(own||kr)union++;if(own&&kr)common++;
  if(P[i]!==F[i]){assert(own||kr);delta[j]=255;changed++}
  if(own&&(P[i]>>>24)>0)red++;
  if(own&&(C[i]>>>24)>0)remnants++;
  if(!own&&!kr)assert(P[i]===F[i]&&C[i]===P[i]);
  if(kr)assert(K[j]===F[i]&&!(C[i]>>>24));else assert(F[i]===C[i]);
  if(id===445&&y===528&&x>=1331&&x<1342||id===467&&x===3340&&y>=56&&y<67){
    let q=128+4*i,en=id===445,owner=en?749:n;
    witness.push([en?'keep_enzo':'remove_tuned_shadow',id,x,y,H-1-y,rgba(s,q),rgba(p,q),rgba(plate,4*j),rgba(clean,q),rgba(trial,q),owner,sample(owner,x,y)].join('\t'));
    if(en)assert(S[i]===F[i]&&S[i]===C[i]);else assert(!F[i]&&!C[i]&&own);
  }
 });
 eq(red,active);eq(remnants,0);Object.assign(r,{changed,union,common,red,remnants});
}
eq([enzo,tuned,witness.length],[11,11,23]);
let affected=0,owned=0,countK=0,scope=0,priorAll=0,diffCI=0,oldLost=0,oldRestored=0;
for(let y=0;y<H;y++)for(let x=0,i=pos(0,y),j=y*W;x<W;x++,i++,j++){
 let touched=sourceOwner[j]||targetOwner[j];
 if(touched){scope++;if(allowed[j]!==255||protectedM[j])throw Error('protected update');if(S[i]!==P[i])throw Error('prior change');}
 else if(P[i]!==F[i]||P[i]!==C[i])throw Error('out of scope');
 if(S[i]!==P[i])priorAll++;
 if(P[i]!==CI[i])diffCI++;
 if(P[i]!==F[i]){affected++;if(!delta[j])throw Error('delta entry')}
 if(sourceOwner[j])owned++;if(targetOwner[j])countK++;
 if(x<628&&y>=3254&&y<3618&&(S[i]>>>24)===255&&(CI[i]>>>24)===0){oldLost++;if((F[i]>>>24)===255&&F[i]===P[i])oldRestored++}
}
eq([priorAll,diffCI,oldLost,oldRestored,owned],[554543,188607,86585,86585,214355]);
const totals={affected,owned,countK,scope,priorAll,diffCI,oldLost,oldRestored,unchanged_outside_union:N-scope,old_changes_touched:0,other_cells_touched:0,Enzo_protected:enzo,Tuned_column_owned:tuned};
console.log(JSON.stringify({sha256:hash(trial),totals,rows:regRows.map(r=>[r.id,r.destination,r.actual_lettering,r.changed,r.ink,r.union])}));

eq(hash(trial),'a2eabaf1b5bef859429f19faea269e2f8b0731c24d7065ead9c3c0ef111817c5');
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
save('qa/witness_22.tsv',Buffer.from(witness.join('\n')+'\n'));
for(let [name,v] of [['SOURCE_OWNER',sourceOwner],['TARGET_OWNER',targetOwner],['DELTA',delta]])rawPNG(name,v,false,true);
for(let [name,v] of [['SOURCE',s],['PRIOR',p],['CLEAN',clean],['READABLE',trial]])rawPNG(name,v.subarray(128),true);
rawPNG('RAW',trial.subarray(128));rawPNG('LETTERING',ink);
function crop(infile,geo,bg){return ['(',infile,'-gravity','NorthWest','-crop',geo,'+repage','-background',bg,'-alpha','remove','-alpha','off',')']}
const layersQA=['SOURCE','PRIOR','CLEAN','READABLE'];
for(let [key,bg] of [['GRAY','#777777'],['BLACK','black'],['WHITE','white']]){
 let combined=[],mini=[];
 for(let name of layersQA){
  let f=qa+name+'.png';
  combined.push(...crop(f,'1544x200+0+528',bg));
  mini.push('(',...crop(f,'552x136+2800+208',bg),...crop(f,'392x120+2976+40',bg),'-background',bg,'-gravity','center','+append',')');
 }
 for(let [name,frames] of [['STANDBY',combined],['GEARS',mini]]){
  const data=M(['-regard-warnings',...frames,'-append','-strip','PNG24:-']);eq([data.readUInt32BE(16),data.readUInt32BE(20)],name==='GEARS'?[944,544]:[1544,800]);save('qa/'+name+'_'+key+'_100.png',data);
  for(let scale of [75,50,25])save('qa/'+name+'_'+key+'_'+scale+'.png',M(['png:-','-filter','Lanczos','-resize',scale+'%','-strip','PNG24:-'],data));
 }
}
for(let [name,geo] of [['ENZO','132x30+1274+513'],['TUNED','110x56+3250+40']]){
 let pix=[],mask=[];
 for(let f of [qa+'SOURCE.png',I+'plate.png',qa+'CLEAN.png',qa+'READABLE.png']){
   pix.push(...crop(f,geo,'white'));mask.push('(',f,'-crop',geo,'+repage','-alpha','extract','-threshold','0',')');
 }
 save('qa/'+name+'_3X.png',M([...pix,'-append','-sample','300%','-strip','PNG24:-']));
 save('qa/'+name+'_ALPHA_GT0_3X.png',M([...mask,'-append','-sample','300%','-strip','PNG24:-']));
}
save(target,trial);
const receipt={
 visual_gate:'All 100% sheets validate size before saving; full 944x544 GEARS, 1544x800 STANDBY. Setup-only failed previews excluded, same single trial DDS unchanged.',
 schema:'outrun.Q095.registered-three.v1',render_role:'Manual isolated producer reusing exact native A/B assets.',status:'TEST_ONLY_PENDING_INDEPENDENT_C1',runtime:'UNTESTED',c3:'NOT_CLAIMED',release_approved:false,
 source_repo:'thp32tt/OutRun2006Tweaks',branch:'korean-localization-recovery-20260928',input_reference_head:pin,original_build:'c03151f87e25946f5d666214bd27a28c3acc8619',CI_run:45530926148,CI_artifact:14986748708,
 target,scope:'Common selector / TextureIndex 32 only. No Keyboard, PlayStation, Switch or other variant or mode alias. Three exact registered current physical cells only; no approval for installation or unrelated atlas text.',
 original_sha256:hash(s),ci_sha256:hash(ci),edit_base_sha256:hash(p),previous_c1_sha256:hash(priorC1),previous_c1_blob:git(priorC1),previous_c1_path:'localization/qa_evidence/C1_QA_20261214_MAX_REPAIRS_Q095.json',trial_sha256:hash(trial),task_id:task.task_id,task_sha256:hash(read(I+'task.json')),
 producer_sha256:hash(read(__filename)),public_reference_meta_sha256:hash(read(Q+'refs.json')),registered_meta_sha256:hash(read(Q+'registered_refs.json')),reference_files:refs.filter(r=>!r.name.endsWith('donor.dds')&&!r.name.endsWith('_k.png')),donors:reg,historical_immutable_masks:masksRef,
 dds:{bytes:trial.length,native:[4096,4096],header_sha256:hash(head),format:'RGBA8 LE, one mip, exact header',orientation:'RAW=flipY(READABLE). Coordinates are half-open native READABLE xyxy. Historical atlas rect is xywh, normalized XML matches native.'},
 sprite_proof:{texture_index:32,matched_XML_XY_UV_and_4x:87,disjoint_from_other_sprites:true,source_rule:'8-connected positive-alpha actual source components seeded only by the authoritative PSD text layers. All source and target support is inside A81 existing allowed and outside A81 protected. A81 source mask is tightened at the Enzo boundary, never expanded.',
 enzo:'The 11 pixels [1331,528,1342,529) belong to #749 Enzo-Ferrari-logo, not #778. Old full A81 CLEAN erroneously removes them. Preserve all 01010101 source bytes, even at alpha 1.',
 tuned:'The 11 at [3340,56,3341,67) outside old coarse right edge are within exact XML UV, A81 effect bbox, source+core and allowed masks and in the same 8-component as PSD #798. Remove alpha 1..3 shadow, not an exception to registered A81 authorization.'},
 rows:regRows,totals,
 held:task.holds.filter(z=>!regRows.some(y=>y.uid===z.roi_id)).map(q=>q.roi_id),
 excluded:'No 15-course or small Time Attack changes. Do not use the defective flattened A137 or old full A81 plate as a replacement. Two dark protected gray-183 samples are obscured and not uniquely established. Earlier NO button and both large TA panels preserved exactly.',
 qa_order:'STANDBY or GEARS: SOURCE, prior 6eaf209a, scoped CLEAN, trial FINAL. Gears left is Manual, right Tuned. ENZO/TUNED details: source, old A81 CLEAN control, scoped CLEAN, trial. ALPHA_GT0 detail is diagnostic, not visible RGBA.',
 remote_writes:0,operational_changes:0,prior_files_overwritten:0,files_sha256:{...assets}
};
save('receipt.json',Buffer.from(JSON.stringify(receipt,null,2)+'\n'));
console.log('receipt',assets['receipt.json'],'producer',receipt.producer_sha256,'trial',receipt.trial_sha256);

