'use strict';
// Checkpoint recovery: no new DDS. Finish corrected proof sheets from the already saved exact PNGs.
const fs=require('fs'),cp=require('child_process'),crypto=require('crypto'),assert=require('assert/strict');
const eq=assert.deepEqual,h=b=>crypto.createHash('sha256').update(b).digest('hex'),read=f=>fs.readFileSync(f);
const producer=read('restore_q095_registered.cjs');eq(h(producer),'2ce902fa76e8227a4376dd2fee9b4731d0d6b8a5f04f146ad611d9594744aa31');
const before=read('rejected-visual-dry-run/receipt.json');eq(h(before),'d4ec6cef52b077cbc7e56804c436ff6a59fcc0b89e785673ab96fa210d2f2af7');
const rec={visual_gate:'All 100% sheets validate size before saving; full 944x544 GEARS, 1544x800 STANDBY. Setup-only failed previews excluded, same single trial DDS unchanged.',...JSON.parse(before)};
const qa='candidate/qa/',files=rec.files_sha256;rec.producer_sha256=h(producer);eq(rec.trial_sha256,'a2eabaf1b5bef859429f19faea269e2f8b0731c24d7065ead9c3c0ef111817c5');
for(let [f,d] of Object.entries(files))if(!f.startsWith('qa/GEARS_'))eq(h(read('candidate/'+f)),d,f);
function M(args,input){return cp.execFileSync('magick',args,{input,maxBuffer:32<<20,env:{...process.env,MAGICK_THREAD_LIMIT:'1',MAGICK_MEMORY_LIMIT:'320MiB'}})}
function save(name,b){
 let f='candidate/'+name;if(fs.existsSync(f))assert(read(f).equals(b),f);else fs.writeFileSync(f,b,{flag:'wx'});
 if(name!=='receipt.json')files[name]=h(read(f));
}
function crop(infile,geo,bg){return ['(',infile,'-gravity','NorthWest','-crop',geo,'+repage','-background',bg,'-alpha','remove','-alpha','off',')']}
for(let [key,bg]of [['GRAY','#777777'],['BLACK','black'],['WHITE','white']]){
 let n='qa/GEARS_'+key+'_100.png',data;
 if(fs.existsSync('candidate/'+n))data=read('candidate/'+n);
 else{
 let mini=[];
 for(let k of ['SOURCE','PRIOR','CLEAN','READABLE']){
  let f=qa+k+'.png';mini.push('(',...crop(f,'552x136+2800+208',bg),...crop(f,'392x120+2976+40',bg),'-background',bg,'-gravity','center','+append',')');
 }
 data=M(['-regard-warnings',...mini,'-append','-strip','PNG24:-']);
 }
 eq([data.readUInt32BE(16),data.readUInt32BE(20)],[944,544]);save(n,data);
 for(let scale of [75,50,25])save('qa/GEARS_'+key+'_'+scale+'.png',M(['png:-','-filter','Lanczos','-resize',scale+'%','-strip','PNG24:-'],data));
}
for(let [n,d]of Object.entries(files))eq(h(read('candidate/'+n)),d,n);
save('receipt.json',Buffer.from(JSON.stringify(rec,null,2)+'\n'));
console.log('receipt',h(read('candidate/receipt.json')),'trial',h(read('candidate/'+rec.target)));
