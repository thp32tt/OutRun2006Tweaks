"""Q193 audit: read-only measurements against the restored DDS and archived
source, 3-row reference plates and previous CI bytes. No pixel output.
Run python audit_q193.py from kor-q193-showroom; requires access to exact
C1/vision.zip and C1/repair.zip in the parent folder.
"""
import hashlib,io,json,struct,zipfile
from pathlib import Path
from PIL import Image
import numpy as np
base=Path(__file__).resolve().parent
d=base/'candidate';inp=base/'inputs';qa=d/'qa'
def sha(b):return hashlib.sha256(b).hexdigest()
def ns(x):return int(np.count_nonzero(x))
def equal(x,y):assert np.array_equal(x,y)
def obj(p):return json.loads(p.read_text())
def read(p,mode='RGBA'):
 with Image.open(p) as im:
  return np.asarray(im.convert(mode))
def box(m,x=0,y=0):
 yy,xx=np.nonzero(m)
 return [x+int(xx.min()),y+int(yy.min()),x+1+int(xx.max()),y+1+int(yy.max())]
def colors(im):
 v=im[:,:,:3][im[:,:,3]==255];return np.median(v,axis=0).astype(int).tolist()
def covered_by_current_alpha(source,new,old,roi,x0,y0):
 # Verify numerically that restoring the old CI omission of weak English
 # samples would produce exactly the previous Korean and English overlap.
 l,t,r,b=roi
 y,x=np.indices(source.shape[:2]);y+=y0;x+=x0
 A=source[:,:,3].astype('i8');B=new[:,:,3].astype('i8')
 src_visible=(A>0)&(~((A>=16)&(x>=l)&(x<r)&(y>=t)&(y<b)))
 both=src_visible&(B>0)
 equal(source[src_visible&~both],old[src_visible&~both])
 equal(new[~src_visible],old[~src_visible])
 assert not np.any(A[both]>=16)
 remain=A[both]*(255-B[both]);total=B[both]*255+remain
 numer=(B[both]*255*255*128)//total
 for c in range(3):
  tmp=new[:,:,c][both]*numer+source[:,:,c][both]*(255*128-numer)+16384
  equal((tmp+(tmp>>8))>>15,old[:,:,c][both])
 equal((total+128+((total+128)>>8))>>8,old[:,:,3][both])
 return ns(both),ns(src_visible&~both)
receipt=obj(d/'receipt.json');t=obj(inp/'task.json');target=t['target']
assert target==receipt['target']=='textures/load/spr_sprani_sumo_fe_cvt_Exst/97E863AD_512x256.dds'
assert t['priority']==1 and t['orientation']=='FLIPY'
assert set(d.rglob('*.dds'))=={d/target}
assert sha((base/'restore_q193.cjs').read_bytes())==receipt['script_sha256']=='7ab41a4bf05bcde70cb9105b3984cb9f02c15a0d74f563ab6ff611183affbef8'
for ref in receipt['source_refs']:
 b=(inp/ref['name']).read_bytes()
 assert len(b)==ref['length'] and sha(b)==ref['sha256']
 assert hashlib.sha1(('blob '+str(len(b))+'\0').encode()+b).hexdigest()==ref['blob']
src,prev,new=(inp/'source.dds',inp/'prior.dds',d/target)
a,b,z=(v.read_bytes() for v in (src,prev,new))
assert sha(a)==t['source_dds_sha256']=='d308bf0558ed46ab531c869c65260e37a02f125ceaf7efd0f12524c3d0266451'
assert sha(b)==t['candidate_dds_sha256']=='c26413b24ed5a8921bf9b342d56f741223bd7c02124f67b8f12d7094a3fba8f6'
assert sha(z)==receipt['sha256']=='f1c2b73ae7a7ac5d4bf23c78d1f50d5a1eb260996fc4db60e2e472ac28290400'
archive=zipfile.ZipFile(base.parent/'C1/repair.zip')
manifest=archive.read('qa_report.json')
assert manifest==zipfile.ZipFile(base.parent/'C1/vision.zip').read('manifest.json')
assert sha(manifest)==receipt['manifest_sha256']=='73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977'
assert json.loads(manifest)['tasks'][51]==t
inner=archive.read('OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip')
assert sha(inner)=='35cd337ddc3ae08dbe67d5e981ebedb7151804e2b74e5cb0985847633606d94e'
assert zipfile.ZipFile(io.BytesIO(inner)).read(target)==b
del inner
assert len(a)==len(b)==len(z)==8388736 and a[:128]==b[:128]==z[:128]
assert struct.unpack_from('<III',z,12)==(1024,2048,8192) and struct.unpack_from('<I',z,28)==(1,)
assert struct.unpack_from('<7I',z,80)==(65,0,32,255,65280,16711680,4278190080)
s,p,f=[read(k)[::-1] for k in [src,prev,new]]
for image,data,n in [(s,a,'SOURCE'),(p,b,'PRIOR'),(f,z,'READABLE')]:
 equal(image[::-1],np.frombuffer(data,np.uint8,offset=128).reshape(1024,2048,4));equal(image,read(qa/(n+'.png')))
equal(f[::-1],read(qa/'RAW.png'))
c=read(qa/'CLEAN.png');k=read(qa/'LETTERING.png');plate=read(inp/'A206_CLEAN_PLATE_FLIPY.png')
A=obj(inp/'A206_Q193_RANK_HELP_TRIAL_REPORT.json')['rows']
D=read(inp/'A247_ONLINE_RANKING_HELP_EXTRACTED_SAVED_LETTERING_NATIVE.png')
assert not ns(D[:,472:481,3]) and not ns(D[:,531:554,3]) and not ns(D[:,791:802,3])
equal(f[384:450,223:695],D[:,:472]);equal(f[384:450,718:955],D[:,554:791])
assert not ns(f[384:450,695:718,3])
assert ns(D[:,481:531,3])+ns(D[:,802:817,3])==2208
seen=np.zeros(f.shape[:2],bool);union=seen.copy()
delta=np.any(p!=f,axis=2);initial=np.any(s!=p,axis=2);stats=[]
for i,anchor in enumerate(A):
 l,t0,r,b0=anchor['source_glyph_bbox'];u=np.s_[t0:b0,l:r]
 L,T,R,B=anchor['cell'];v=np.s_[T:B,L:R]
 assert not ns(seen[u]);seen[u]=True
 s0,p0,f0=s[u],p[u],f[u]
 m=s0[:,:,3]>0;ink=f0[:,:,3]>0
 assert not ns(c[u]) and not ns(plate[u]);equal(f0,k[u])
 assert box(s[v][:,:,3]>0,L,T)==[l,t0,r,b0] and ns(s[v][:,:,3])==ns(m)
 assert ns(m)==[26618,25334,26312][i] and ns(ink)==[22198,37394,30633][i]
 assert box(ink,l,t0)==receipt['ledger'][i]['saved_bbox']
 assert not ns(f0[m&~ink])
 union[u]=m|ink
 report=dict(label=receipt['ledger'][i]['korean'],box=[l,t0,r,b0],ink=ns(ink),source=ns(m),native_bbox=box(ink,l,t0),
   source_solid_median_rgb=colors(s0),final_solid_median_rgb=colors(f0),changed=ns(delta[u]),alpha_clean=0)
 if i==0:
  equal(s0,p0);assert ns(delta[u])==34255 and colors(f0)==colors(s0)==[63,71,74]
  equal(s0,read(inp/'A247_ONLINE_RANKING_HELP_SOURCE_NATIVE.png'))
  equal(c[u],read(inp/'A247_ONLINE_RANKING_HELP_CLEAN_NATIVE.png'))
  assert not ns(f0[:,:218,3]) and not ns(f0[:,948:,3])
 else:
  record=next(z for z in t['painted'] if z['english']==anchor['source'])
  both,standalone=covered_by_current_alpha(s0,f0,p0,record['roi'],l,t0)
  same=(np.all(s0==p0,axis=2)&m);mixed=delta[u]&ink
  assert ns(same)==standalone==[0,3688,2005][i]
  assert ns(mixed)==[0,37,82][i] and ns(same&ink)==0 and ns(mixed&~m)==0
  assert ns(delta[u]&(f0[:,:,3]==255))==0
  assert int(s0[mixed,3].max())<16 and int(f0[mixed,3].max())<255
  assert ns(delta[u])==ns(same)+ns(mixed)
  assert not ns(f0[:,:218,3]);assert not ns(f0[(f0[:,:,3]==0)])
  assert box(same&(p0[:,:,3]>=16),l,t0)==[[0],[7,544,153,598],[7,704,67,757]][i]
  xl,yt,xr,yb=record['translated_native_lines'][0]
  assert sha(f[yt:yb,xl:xr].tobytes())==['','ab1589d1dfea6f00dbdbbbca5759d3388aa77dd31b39941c0d002c01de8d4f41','469fc6d110da553f778d8c38319f0d90cc268313c04c277be1ff5d6a18152667'][i]
  report.update(visible_source_prefix='View' if i==1 else 'Vi',source_left=7,prior_automatic_left=record['original_native_lines'][0][0],
     residual_unblended_cleared=standalone,prior_blended_samples=both,visible_difference_to_clean_korean_brush=ns(mixed),
     original_korean_opaque_changes=0,reconstructed_prior_mismatch=0,all_touched_samples_owned_by_original_english=True)
 stats.append(report)
assert ns(~union)==1966600 and ns(initial&~union)==53743
assert not ns(delta&~union) and not ns(k[~union]);equal(c[~union],p[~union]);equal(f[~union],p[~union])
assert ns(delta)==40067 and ns(f[:,:,3]!=p[:,:,3])==40066
for bg,N in [('white',255),('gray',136),('black',0)]:
 board=read(qa/(bg+'_100.png'),'RGB').reshape(4,3,96,1160,3)
 assert not ns(board[2]!=N) and not ns(board[3,:,:,:225]!=N)
 left=read(qa/(bg+'_ghost_2x.png'),'RGB').reshape(4,2,96,2,274,2,3)
 equal(left,np.broadcast_to(board[:,1:,:,:274][:,:,:,None,:,None,:],left.shape))
proof=dict(scope='Q193_COMMON_PC_RANKING_ONLY_PRODUCER_STATIC',independent_C1='SEPARATE_RECEIPT_REQUIRED',
 C3='NOT_RUN',runtime_validation='UNTESTED',release_approved=False,commit=receipt['base'],source=sha(a),prior=sha(b),candidate=sha(z),
 task=t['task_id'],target=target,manifest=sha(manifest),header_unchanged=True,format=receipt['format'],
 rows=stats,prior_overlap_subtracted=119,prior_pure_english_removed=5693,
 changed_rgba=ns(delta),changed_alpha=ns(f[:,:,3]!=p[:,:,3]),protected=ns(~union),prior_edits_protected=ns(initial&~union),
 prior_replay='Prior compositing using the two exact Korean-only glyph rasters and omitted source alpha recreated every old CI pixel in both original lines.',
 ownership=receipt['ownership'],accounting=receipt['accounting'],
 review='Native, 75%, 50%, white, gray and black plates show no remaining English prefix. All three rows dark as in the source. Black background contrast is low, and the two untouched established Hangul designs remain heavier than the new upright/flat online line; not a complete typography or actual game approval.',
 files={str(f.relative_to(base)):sha(f.read_bytes()) for f in [base/'restore_q193.cjs',base/'audit_q193.py',d/'receipt.json',*sorted(qa.glob('*.png'))]})
print(json.dumps(proof,ensure_ascii=False,indent=2))

