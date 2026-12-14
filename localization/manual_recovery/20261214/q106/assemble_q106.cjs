// Deterministic DDS assembly for IGR-017; not a font renderer. Offline. Node + ImageMagick 7.
'use strict';
const fs=require('fs'), {execFileSync}=require('child_process'), {createHash}=require('crypto'), assert=require('assert/strict');
const hash=x=>createHash('sha256').update(x).digest('hex');
const pinned=(file,h)=>{ const b=fs.readFileSync(file);assert.equal(hash(b),h,file);return b };
const run=(args,input)=>execFileSync('magick',args,{input,maxBuffer:32<<20,env:{...process.env,MAGICK_THREAD_LIMIT:'1'}});
const W=2048,H=1024,N=W*H,S=4*W;
const ori=p=>{ const dest=Buffer.alloc(N*4);for(let y=0;y<H;y++) p.copy(dest,(H-1-y)*S,y*S,(y+1)*S);return dest };
const src=pinned('Q106-source.dds','4e486f35ca8982266f7f52e4d45aca20a12a2a4fe2a62fee9083db72c7454f9b');
const prev=pinned('Q106-prior.dds','41e3dc40ca98b8733eb9f550bf6e9433ac778d47df7fef745edeeb9b074d8fff');
assert.equal(src.length,128+4*N);assert.equal(prev.length,src.length);assert(src.subarray(0,128).equals(prev.subarray(0,128)));
const s=ori(src.subarray(128)),p=ori(prev.subarray(128));
const readimg=(bytes,format='rgba')=>run(['png:-','-depth','8',format+':-'],bytes);
const historical=readimg(pinned('legacy/788CE557_CLEAN_PLATE.png','76db22cd2865fa2fcc9ecc7871e77772e47adc7a9c96057a12a3b363ddc71995'));
const oldmask=readimg(pinned('legacy/788CE557_SOURCE_TEXT_MASK.png','f4b9ddd5d0844535f9208efcdf3040a85c07104593b32914c505a62da53be8b0'),'gray');
assert.equal(historical.length,N*4); assert.equal(oldmask.length,N);
// Recover exact source component at the For Experts red fill. A bounding box
// alone would conflate the two almost touching title/product glow footprints.
const m=Buffer.alloc(N), protect=Buffer.alloc(N), onlyNew=Buffer.alloc(N),visited=Buffer.alloc(N);
function fill(i){
  assert(s[4*i+3]>0);const seq=[i];visited[i]=1;
  for(let j=0;j<seq.length;j++){const k=seq[j],x=k%W,y=Math.floor(k/W);
    for(let dy=-1;dy<=1;dy++) for(let dx=-1;dx<=1;dx++) {
      if(x+dx<0||y+dy<0||x+dx>=W||y+dy>=H)continue;
      const a=k+dx+W*dy;if(!visited[a]&&s[4*a+3]){visited[a]=1;seq.push(a)}
    }
  }
  return seq;
}
const title=fill(144*W+70);assert.equal(title.length,33900);
for(const i of title)m[i]=onlyNew[i]=255;
let pairs=0;
for(let y=220;y<283;y++)for(let x=22;x<542;x++){
  const i=x+W*y,j=i+569;
  assert.equal(s[i*4+3],s[j*4+3]);
  if(!s[i*4+3])continue;
  for(let c=0;c<3;c++){assert.equal(s[i*4+c],0);assert.equal(s[j*4+c],255)}
  pairs++;m[i]=m[j]=onlyNew[i]=onlyNew[j]=255;
}
assert.equal(pairs,17858);
const clean=Buffer.from(s),final=Buffer.from(s), layer=Buffer.alloc(4*N);
let rejectedTitle=0,rejectedLever=0,keptOld=0,removals=0,retainedPixels=0;
for(let i=0;i<N;i++){
  const x=i%W,y=Math.floor(i/W),j=i*4,priorROI=(x>=947&&x<1294&&y>=116&&y<193)||(x>=1134&&x<1832&&y>=198&&y<318);
  if(priorROI&&s[j+3])m[i]=255;
  if(oldmask[i]&&!m[i]){
    if(y>=315&&y<320&&x>=259&&x<443)rejectedLever++;
    else if(y>=123&&y<173&&x>=458&&x<560)rejectedTitle++;
    else throw Error('Unattributed older edit');
  }
  if(m[i]){
    assert.equal(oldmask[i],255);assert.equal(historical.readUInt32LE(j),0);
    clean.writeUInt32LE(historical.readUInt32LE(j),j);removals++;
  }else if(s[j+3])protect[i]=255;
  if(onlyNew[i])final.writeUInt32LE(clean.readUInt32LE(j),j);
  if(s.readUInt32LE(j)!==p.readUInt32LE(j)){
    assert(priorROI);assert(!onlyNew[i]);final.writeUInt32LE(p.readUInt32LE(j),j);retainedPixels++;
  }
}
assert.deepEqual([removals,rejectedTitle,rejectedLever,retainedPixels],[115632,153,65,60874]);
// No art generation. Candidate input alpha <=15 is ignored; use the existing
// unmodified red/blue RGBA. For the matching solid black/white source states,
// extract the light face, not dark effects that close counters in a silhouette.
const red=pinned('Q106_2542090830592967_source_k.png','b11dc8483377888bc5f89142ecf258802a4cbcf2ada512c197220310231051b0');
const dual=pinned('Q106_637d5c496e789cf7_source_k.png','5dcf2c73cffc89b162365bb959aae62b7e68113a98086d12eafa4e796b8a33b6');
const prep=(crop,ops,sz,fmt,img)=>run(['png:-','-crop',crop,'+repage','-channel','A','-fx','a>15/255?a:0','+channel',...ops,'-filter','Lanczos','-resize',sz,'-depth','8',fmt+':-'],img);
const redData=prep('1500x364+150+260',[],'x96','rgba',red);
const dualData=prep('1253x342+481+177',['-background','black','-alpha','remove','-colorspace','Gray','-level','10%,95%'],'x59','gray',dual);
const rw=redData.length/(4*96),dw=dualData.length/59;
assert.equal(rw,396);assert.equal(dw,216);
function place(x,y,r,g,b,a){
  if(!a)return; const i=y*W+x,j=i*4;
  assert(!protect[i]&&!layer[j+3]&&!final[j+3]);
  for(let d of [layer,final]){d[j]=r;d[j+1]=g;d[j+2]=b;d[j+3]=a}
}
for(let y=0;y<96;y++)for(let x=0;x<rw;x++){
  const j=(y*rw+x)*4;place(x+23,y+96,redData[j],redData[j+1],redData[j+2],redData[j+3]);
}
for(let y=0;y<59;y++)for(let x=0;x<dw;x++){
  const a=dualData[y*dw+x];place(24+x,222+y,0,0,0,a);place(593+x,222+y,255,255,255,a);
}
const dir=process.argv[2];assert(/^[A-Za-z0-9_-]+$/.test(dir));fs.mkdirSync(dir);
const save=(nm,data)=>fs.writeFileSync(dir+'/'+nm,data,{flag:'wx'});
const raw=ori(final),dds=Buffer.concat([src.subarray(0,128),raw]);
save('788CE557_512x256.dds',dds);
const png=(name,data,gray=false)=>save(name+'.png',run(['-size',W+'x'+H,'-depth','8',gray?'gray:-':'rgba:-','-strip','-define','png:exclude-chunk=date,time',gray?'PNG00:-':'PNG32:-'],data));
png('CLEAN',clean);png('SOURCE_MASK',m,true);png('PROTECTED',protect,true);png('ADDED_LAYER',layer);png('READABLE',final);png('RAW',raw);
console.log(JSON.stringify({dds:hash(dds),retainedPixels,pairs,removals,rejectedTitle,rejectedLever}));

