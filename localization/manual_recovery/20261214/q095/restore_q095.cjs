'use strict';
// Q095, private TEST_ONLY. Inputs are immutable. No GitHub/controller/install access.
const fs = require('node:fs'), path = require('node:path'), crypto = require('node:crypto');
const assert = require('node:assert/strict'), execFileSync=require('node:child_process').execFileSync;
const sha = x => crypto.createHash('sha256').update(x).digest('hex');
const [root,out] = process.argv.slice(2);
assert(root && process.arch==='x64');
const hashes = {
 'source.dds':'7b41a04e2b0736717dd0da4d82f9e18f3aac7c469a5738848c5cfa6bf28e15b5',
 'prior.dds':'df2f05d0269cbb3f623f2c3d19cb396bbe832987876908c960404538e619475e',
 'v02.psd':'844ed762ca5d31d36f2cb22c5ba1a3a3a1c92075ab59f772f31c7afeec397e3b',
 'Q095_bb4a4dedf29da3b9_source_k.png':'651eb7c0288562d5e6ed476e49ad8e0e8c7180f7e2e5260b208e5d045d4feae4',
 'Q095_d1e36e6a4765a908_k.png':'e2c71f09527d9a83b4a4f4af194aa8238346928b2fe80ffff5aa24b102e6079f'
};
function input(n){const a=fs.readFileSync(path.join(root,n));assert.equal(sha(a),hashes[n],n);return a;}
const s=input('source.dds'),p=input('prior.dds'),psd=input('v02.psd');
const W=4096,H=4096, target='textures/load/spr_sprani_selector_cvt_Exst/37759842_1024x1024.dds';
assert(s.subarray(0,128).equals(p.subarray(0,128)));
assert.deepEqual([12,16,28,88,92,96,100,104].map(x=>s.readUInt32LE(x)),[H,W,1,32,255,65280,16711680,4278190080]);
assert.equal(s.length,128+4*W*H);assert.equal(s.length,p.length);
const pos=(x,y)=>x+(H-1-y)*W;
const rgb=(r,g,b,a=255)=>(r|(g<<8)|(b<<16)|(a<<24))>>>0;
const inside=(x,y,[l,t,r,b])=>x>=l&&y>=t&&x<r&&y<b;
function walk([l,t,r,b],fn){for(let y=t;y<b;y++)for(let x=l;x<r;x++)fn(x,y,pos(x,y));}
const u32=buf=>new Uint32Array(buf.buffer,buf.byteOffset+128,W*H);
const S=u32(s),P=u32(p),c=Buffer.from(s),C=u32(c);
const keep=[[10,40,1614,155],[1633,40,2980,157],[1604,739,3324,918]],oldNo=[0,3254,628,3618];
let priorRetained=0, priorNo=0,priorLost=0;
for(let y=0;y<H;y++)for(let x=0,i=pos(0,y);x<W;x++,i++)if(S[i]!==P[i]){
 if(inside(x,y,oldNo)){priorNo++;if((S[i]>>>24)===255&&(P[i]>>>24)===0)priorLost++;}
 else{assert(keep.some(b=>inside(x,y,b)));C[i]=P[i];priorRetained++;}
}
assert.deepEqual([priorRetained,priorNo,priorLost],[473357,130461,86585]);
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
 j+=16+be32(j+12);layers.push({l,t,r,b,w:r-l,h:b-t,ch});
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
const covers=(n,x,y)=> sample(n,x,y)>0 || sample(n,x-(n===127?5:2),y-(n===127?14:7))>0;
const sky=rgb(126,191,255),ellipse=rgb(191,224,255);
const lut=new Map();
// Infer the PSD blue icon gradient only from unlettered canonical source samples.
// Require each gray value to resolve to exactly one RGBA value across both clock and car artwork.
let calibration=0;
for(const [icon,n] of [[188,193],[82,87],[162,167],[56,61]]){
 const L=layers[icon];
 walk([L.l,L.t,L.r,L.b],(x,y,i)=>{
  if(covers(n,x,y)||sample(icon,x,y)!==255)return;
  const g=sample(icon,x,y,0);assert.equal(g,sample(icon,x,y,1));assert.equal(g,sample(icon,x,y,2));
  if(lut.has(g))assert.equal(lut.get(g),S[i]);lut.set(g,S[i]);calibration++;
 });
}
assert.equal(lut.get(0),rgb(0,93,191));assert.equal(lut.get(255),rgb(204,221,255));
function baseAt(icon,x,y){
 if(icon===124){assert.equal(sample(124,x,y),255);return ellipse;}
 const a=sample(icon,x,y);
 if(!a)return sky;
 const g=sample(icon,x,y,0);assert(lut.has(g));
 if(a===255)return lut.get(g);
 assert.equal(g,255);
 return rgb(126+Math.round(78*a/255),191+Math.round(30*a/255),255);
}
const cells=[
 {id:'NO',n:127,icon:124,box:[168,3368,417,3504],expected:19897},
 {id:'TA_BIG_1',n:193,icon:188,box:[1855,3287,2114,3492],expected:22786},
 {id:'TA_BIG_2',n:87,icon:82,box:[1271,3727,1530,3932],expected:22786}
];
for(let row of cells){
 let {n,icon,box}=row, pixels=0,maskedIcon=0,checked=0,opaque=0;
 const L=layers[icon];
 walk([L.l,L.t,L.r,L.b],(x,y,i)=>{
  if(covers(n,x,y)||!sample(icon,x,y))return;
  if(icon===124&&sample(124,x,y)!==255)return;
  assert.equal(S[i],baseAt(icon,x,y),'source icon mismatch '+x+','+y);checked++;
 });
 walk(box,(x,y,i)=>{
  if(!covers(n,x,y))return;
  assert.equal(S[i]>>>24,255);assert.equal(C[i],S[i]);
  if(sample(n,x,y)===255){assert.equal(S[i],rgb(255,150,0));opaque++;}
  C[i]=baseAt(icon,x,y);assert.notEqual(C[i],S[i]);pixels++;
  if(icon!==124&&sample(icon,x,y)>0)maskedIcon++;
 });
 assert.equal(pixels,row.expected);assert.equal(maskedIcon,n===127?0:2606);
 row.cleaned=pixels;row.opaque_face=opaque;row.icon_samples_verified=checked;row.covered_icon_restored=maskedIcon;
}
// NO letters have an independent alpha/chroma cross-check. The ellipse itself is not erased.
walk([150,3350,425,3517],(x,y,i)=>assert.equal(covers(127,x,y),((S[i]>>>16)&255)<255));
const final=Buffer.from(c),F=u32(final);
const noName='Q095_bb4a4dedf29da3b9_source_k.png',taName='Q095_d1e36e6a4765a908_k.png';
const lettered=[];
function png(n,w,h){
 input(n); const a=execFileSync('magick',[path.join(root,n),'-depth','8','rgba:-'],{maxBuffer:16*1024*1024});
 assert.equal(a.length,w*h*4);return {a,w,h};
}
const no=png(noName,1672,941),ta=png(taName,1384,1136);
// Integer area sampling of pre-existing RGBA sprites in premultiplied space. No font or art synthesis.
function place(row,label,img,[l,t,r,b],destX,destY,dw){
 const w=r-l,h=b-t,dh=Math.round(h*dw/w);
 const painted=[];
 for(let yy=0;yy<dh;yy++)for(let xx=0;xx<dw;xx++){
  let alph=0, R=0,G=0,B=0;
  for(let sy=Math.floor(yy*h/dh);sy<Math.ceil((yy+1)*h/dh);sy++){
   const wy=Math.min((yy+1)*h,(sy+1)*dh)-Math.max(yy*h,sy*dh);
   for(let sx=Math.floor(xx*w/dw);sx<Math.ceil((xx+1)*w/dw);sx++){
    const wx=Math.min((xx+1)*w,(sx+1)*dw)-Math.max(xx*w,sx*dw);
    const k=4*((t+sy)*img.w+l+sx),a=img.a[k+3];
    if(a<=8)continue;
    const weight=wx*wy*a;alph+=weight;R+=weight*img.a[k];G+=weight*img.a[k+1];B+=weight*img.a[k+2];
   }
  }
  if(alph<0.5*w*h)continue;
  let x=destX+xx,y=destY+yy,i=pos(x,y);
  assert(inside(x,y,row.box));assert.equal(F[i],C[i]);
  const panel=row.n===127?ellipse:sky;
  for(let dy=-2;dy<=2;dy++)for(let dx=-2;dx<=2;dx++){
   assert.equal(C[pos(x+dx,y+dy)],panel,'panel clearance '+x+','+y);
   if(row.n!==127)assert.equal(sample(row.icon,x+dx,y+dy),0,'clock clearance');
  }
  const over=(v,sh)=>Math.round((v+((panel>>>sh)&255)*(w*h*255-alph))/(w*h*255));
  F[i]=rgb(over(R,0),over(G,8),over(B,16));painted.push(i);
 }
 lettered.push({slot:row.id,label,src:[l,t,r,b],fit:[destX,destY,destX+dw,destY+dh],ink:painted.length});
}
place(cells[0],'아니오',no,[166,258,1541,716],181,3399,220);
for(const row of cells.slice(1)){
 const [x,y]=row.box;
 place(row,'타임',ta,[49,302,677,605],x+69,y+8,126);
 place(row,'어택',ta,[704,304,1336,605],x+45,y+74,126);
 place(row,'모드',ta,[368,619,982,890],x+19,y+141,123);
}
let diff=0,alpha=0;
for(let y=0;y<H;y++)for(let x=0,i=pos(0,y);x<W;x++,i++){
 if(F[i]!==P[i]){assert(inside(x,y,oldNo)||cells.slice(1).some(c=>inside(x,y,c.box)));diff++;}
 if((F[i]>>>24)!==(S[i]>>>24)){assert(keep.some(b=>inside(x,y,b)));alpha++;}
}
const report={test_only:true,release_approved:false,runtime:'UNTESTED',asset:'Q095',target,
 source_ref:'c03151f87e25946f5d666214bd27a28c3acc8619',baseline:45530926148,artifact:14986748708,
 upstream_psd:'Sonic-TV/OR2006Sprites@3ce344e7ed6b1b535f5e4d34c1192071ff7afbe6',psd_git_blob:'05251ab2d8549b405ec0437ac9cb00b1d5285988',
 hashes,final_dds_sha256:sha(final),clean_raw_rgba_sha256:sha(c.subarray(128)),bytes:s.length,
 format:'RGBA32',native:[W,H],mips:1,orientation:'FLIPY',header_sha256:sha(s.subarray(0,128)),
 keep,priorRetained,priorNo,priorLost,changed_vs_prior:diff,alpha_changes_in_repair_scope:0,alpha_changes_in_retained_CI:alpha,
 source_gradient_samples:calibration,gradient_keys:lut.size,cells,lettered,
 note:'CLEAN covers these three slots only. Prior 3 CI fields preserved. A NO rebound; 2 physical large TA slots only. Small TA ROI not counted as resolved. No A81/A137 lettering or fill; no release or gameplay claim.'};
assert.equal(sha(final),'6eaf209a0083f178a2821919f5be0a0f176686d1b8b2457df7601d569524ef3c');
if(out){
 fs.mkdirSync(out);const dst=path.join(out,target);fs.mkdirSync(path.dirname(dst),{recursive:true});
 fs.writeFileSync(dst,final,{flag:'wx'});assert.equal(sha(fs.readFileSync(dst)),sha(final));
 fs.writeFileSync(path.join(out,'clean.raw.rgba'),c.subarray(128),{flag:'wx'});
 fs.writeFileSync(path.join(out,'report.json'),JSON.stringify(report,null,2)+'\n',{flag:'wx'});
}
console.log(JSON.stringify(report));
