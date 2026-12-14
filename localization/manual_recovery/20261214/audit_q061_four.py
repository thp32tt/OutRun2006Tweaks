"""Q061 #55 numeric, provenance and byte readback. Read-only; never draws or writes an image."""
from pathlib import Path
import json,hashlib,csv,struct,sys
from PIL import Image
from scipy.ndimage import label,distance_transform_cdt
import numpy as np
D=Path('kor-q061-four');inp=D/'inputs';out=D/'candidate';qa=out/'qa'
I=Path('kor-q061-instructions');E=I/'inputs';TH=Path('kor-q061-three/candidate')
t='textures/load/spr_sprani_game_cvt_Exst/C4A2937B_1024x1024.dds'
uv=np.s_[1008:1128,3568:4072];area=np.s_[1026:1112,3608:4031];window=np.s_[1031:1107,3620:4020]
def jj(f):return json.loads(f.read_bytes())
def sha(f):
 with f.open('rb')as k:return hashlib.file_digest(k,'sha256').hexdigest()
def digest(b):return hashlib.sha256(b).hexdigest()
def same(a,b):assert np.array_equal(a,b)
def cnt(m):return int(np.count_nonzero(m))
def cmp(a,b):return (a!=b).any(2)
def bb(m,dx=0,dy=0):
 y,x=np.nonzero(m);return [int(x.min()+dx),int(y.min()+dy),int(x.max()+1+dx),int(y.max()+1+dy)]
def dds(f):
 with f.open('rb') as h:assert digest(h.read(128))=='1423e78cee15fd3ff3c64370535b96c9892e47010f24f4f692e4ca6d59faf24f'
 assert f.stat().st_size==67108992
 return np.memmap(f,dtype=np.uint8,mode='r',offset=128,shape=(4096,4096,4))[::-1]
def png(f):return np.asarray(Image.open(f))
def rgbafp(a):return digest(a.tobytes())
prior_c1=Path('C1/C1_QA_20261214_MAX_REPAIRS_Q061_THREE_ONLY.json')
assert sha(prior_c1)=='fd0693ad50f801f15f29f9001d23c2fcf4203212c474bdeba8674604908468f4'
R=jj(prior_c1)['records'][0];assert R['verdict']=='C1_STATIC_PASS'
assert sha(E/'source.dds')==R['source_dds_sha256'] and sha(E/'prior.dds')==R['original_run_prior_dds_sha256']
assert sha(TH/t)==R['candidate_dds_sha256'] and sha(I/'candidate'/t)==R['parent_candidate_dds_sha256']
S,P,B,V=map(dds,[E/'source.dds',E/'prior.dds',TH/t,I/'candidate'/t])
s,p,b,v=map(lambda ar:ar[uv],[S,P,B,V]);same(s,b);same(p,v)
assert sha(inp/'refs55.json')=='f441ddaa4429da08e2d3a269d9eedda7c878f9e509f04fb24f1ea469efde4d49'
info=jj(inp/'refs55.json')
for row in info:
 raw=(inp/row['name']).read_bytes()
 assert len(raw)==row['size'] and digest(raw)==row['sha256'] and hashlib.sha1(b'blob %d\0'%len(raw)+raw).hexdigest()==row['blob']
rec=jj(E/'task.json')['painted'][0]
assert info[0]['sha256']==rec['candidate_sha256']=='e1c1be3286947dbf305e25b4c350d320c88139cc0adae242c61f9b22c428053e'
with (inp/'ab_roi_crosswalk.csv').open(encoding='utf-8-sig') as k:xs=[r for r in csv.DictReader(k) if r['roi_id']==rec['roi_id']]
assert len(xs)==1
x=xs[0];assert x['roles']=='A' and x['source_dds_path']==t and x['source_dds_sha256']==sha(E/'source.dds') and x['candidate_paths'].endswith('/A/'+info[0]['name'])
trans=[json.loads(line) for line in (inp/'transcriptions.jsonl').read_text(encoding='utf-8-sig').splitlines() if line.strip()]
trans=[r for r in trans if r['index']==61]
assert len(trans)==1 and trans[0]['status']=='transcribed_reviewed' and trans[0]['path']==t
assert x['english']==rec['english']=='Double the speed!' and x['korean']==rec['korean']=='속도를 2배로!'
assert [z for z in trans[0]['segments'] if z['source']==x['english']]==[{'source':x['english'],'korean':x['korean']}]
assert json.loads(x['bbox_xyxy'])==rec['roi']==[3586,1017,4053,1121]
donor=png(inp/info[0]['name']);assert donor.shape==(724,2172,4) and bb(donor[:,:,3]>15)==[170,178,2051,537] and cnt(donor[:,:,3]>15)==589827
source=s[:,:,3]>0;core=s[:,:,3]>15;low=source&~core;old_zeros=(p==0).all(2)
assert cnt(source)==27354 and cnt(core)==27192 and cnt(low)==162
assert cnt(old_zeros)==cnt(old_zeros&core)==3289 and cnt(old_zeros&(s[:,:,3]==255))==2987
assert bb(source,3568,1008)==[3608,1026,4031,1112] and bb(core,3568,1008)==[3609,1027,4031,1112]
whole=S[992:1144,3552:4088,3];labels,N=label(whole>0,np.ones((3,3)))
seeds=np.unique(labels[16:-16,16:-16][source]);assert len(seeds)==1 and cnt(labels==seeds[0])==27354
aGray=(s[:,:,:3]==231).all(2)&~source;white=(s[:,:,:3]==255).all(2)&~source
assert cnt(aGray)==663 and cnt(white)==32463 and cnt(~(aGray|white|source))==0
assert distance_transform_cdt(~aGray,metric='chessboard')[source].min()==16
a=S[1011:1127,3593:4046];assert cnt(a[:,:,3]==0)==25194 and np.all(a[a[:,:,3]==0]==[255,255,255,0])
def verdict(F):
 f=F[uv];body=np.zeros_like(f);body[f[:,:,3]>0]=f[f[:,:,3]>0]
 return {'unexpected_pixels_beyond_registered_body':cnt(f[:,:,3]>0)-cnt(F[window][:,:,3]),'expected_A_layer_known_fingerprint':rgbafp(body[23:99,52:452])=='bd4f210cce6ed6f33e85bce326869ee74aa7f67f78cd33a563cf7c92dfdc17c4','dark_prior_PNG_zero_fill':cnt((f==0).all(2)),'other_3_changed':cnt(cmp(F[1008:1128,2056:3568],B[1008:1128,2056:3568]))}
def accept(f):
 k=verdict(f);assert k['expected_A_layer_known_fingerprint'] and not (k['unexpected_pixels_beyond_registered_body'] or k['dark_prior_PNG_zero_fill'] or k['other_3_changed']),k
if len(sys.argv)>1:
 assert sys.argv[1]=='--red';accept({'mixed':V,'source_three':B}[sys.argv[2]])
 raise RuntimeError('invalid control unexpectedly passed')
record=jj(out/'receipt.json');ft=out/t
assert sha(ft)==record['trial_sha256']=='70bf0b073c6d13431e05238d64bcd62613f29044a7f057c75558768a50ae110b'
assert record['producer_sha256']==sha(D/'fourth_instruction.cjs')
for path,h in record['files_sha256'].items():assert sha(out/path)==h,path
assert record['input_refs55']==info and record['edit_base_sha256']==sha(TH/t)
assert sha(Path('kor-manual-delivery-dec14/OutRun_KO_HD_9f7597b_13DDS_TEST_ONLY.zip'))=='9424d31758c4d217c75ac6d0c2099731d18901f6b7e2a75dca1daa3e64e8b5dc'
F=dds(ft);f=F[uv];accept(F)
same(np.asarray(Image.open(ft)),F[::-1]);same(F,png(qa/'READABLE.png'));same(F[::-1],png(qa/'RAW.png'))
full=png(qa/'CLEAN.png');C=png(qa/'CLEAN55.png');c=C[uv];same(full[uv],c)
masks=[png(qa/(n+'.png'))>0 for n in ('DELTA','DELTA55','SOURCE_OWNER','TARGET_OWNER')]
change,d55,M,K=masks;ink=png(qa/'LETTERING.png');k=ink[uv];glyph=png(qa/'A55_REGISTERED.png')
assert glyph.shape==(76,400,4) and rgbafp(glyph)=='bd4f210cce6ed6f33e85bce326869ee74aa7f67f78cd33a563cf7c92dfdc17c4'
same(glyph,ink[window]);assert cnt(glyph[:,:,3])==cnt(k[:,:,3])==27128
same(change,cmp(F,S));same(d55,cmp(F,B));same(M,cmp(S,full));same(K,cmp(F,full));same(M[uv],source);same(K,ink[:,:,3]>0)
assert cnt(change)==129028 and cnt(d55)==cnt(d55[uv])==30454 and cnt(M)==120865 and cnt(K)==105345 and cnt(M|K)==129215
same(ink[K],F[K]);same(F[~K],full[~K]);assert cnt(cmp(B,C))==27354
assert cnt(cmp(B,F)&~(M|K))==0;assert cnt(cmp(V,F))==3410
same(S[uv][aGray],c[aGray]);same(S[uv][aGray],f[aGray])
same(C[uv][white],s[white]);assert np.all(c[source]==[255,255,255,0])
assert np.all(c[:,:,3]==0) and np.all(C[1011:1127,3593:4046]==[255,255,255,0])
assert cnt(cmp(f,s)&~source&~K[uv])==0
assert np.all(f[old_zeros]==[255,255,255,0]);assert cnt(old_zeros&~core)==0
assert cnt(cmp(p,f)&(f[:,:,3]==0)&(p[:,:,3]==0))==3289
assert cnt(cmp(p,f)&(p[:,:,3]!=f[:,:,3]))==121
assert cnt(cmp(p,f)&(p[:,:,3]>0)&(p[:,:,3]==f[:,:,3]))==0
assert cnt(cmp(p,f)&~(old_zeros|low))==0
# Check all prior composited samples against exact new registered ink and observed source.
kk=k[:,:,3]>0;solo=low&~kk;both=low&kk;fixed=both&cmp(p,f)
assert cnt(solo)==113 and cnt(both)==49 and cnt(fixed)==8 and cnt(kk&~both)==27079
same(f[kk],k[kk]);same(f[kk&~low],p[kk&~low]);same(p[solo],s[solo]);assert np.all(f[solo]==[255,255,255,0])
same(p[~source&~kk],s[~source&~kk]);assert np.all(p[core&~kk]==0)
src=s[both].astype('int64');tar=k[both].astype('int64');pre=p[both].astype('int64')
en=src[:,3];kr=tar[:,3];div=kr*255+en*(255-kr)
same(pre[:,3],(div+127)//255)
for j in range(3):
 v0=tar[:,j]*kr*255+src[:,j]*(255-kr)*en
 same(pre[:,j],(v0+div//2)//div)
points=[]
for y,x0 in zip(*np.nonzero(old_zeros|low)):
 x1=int(3568+x0);y1=int(1008+y)
 category=('OWNED_OLD_CLEAN_ZERO_RGB' if old_zeros[y,x0] else 'ENGLISH_ONLY_REMOVED' if solo[y,x0] else 'A_OVER_ENGLISH_FIXED' if fixed[y,x0] else 'A_OVER_ENGLISH_EQUAL')
 points.append([category,str(x1),str(y1),str(4095-y1)]+[a[y,x0].tobytes().hex() for a in (s,p,c,k,f)])
with (qa/'WITNESS_3451.tsv').open()as file:
 rd=csv.reader(file,delimiter='\t');next(rd);assert list(rd)==points and len(points)==3451
# The only source text effects removed belong to four real, disjoint PC sprites.
import xml.etree.ElementTree as et
atlas=jj(E/'4x_C4A2937B_1024x1024_atlas.json')['regions'];xml=et.fromstring((E/'info.xml').read_text());byidx={int(j.get('Index')):j for j in xml.findall('.//Sprite[@TextureIndex="0"]')}
assert len(byidx)==len(atlas)==132
priorclean=png(TH/'qa/CLEAN.png');preserved=0;retained=[]
for j,r in enumerate(atlas):
 x0,y,w,h=r['rect'];sl=np.s_[y:y+h,x0:x0+w]
 assert not r['rotated'] and r['name']=='sprite_'+str(j) and [x0,y,x0+w,y+h]==[4*int(byidx[j].findtext(t))for t in ['StartX','StartY','EndX','EndY']]
 assert max(abs(a-b)for a,b in zip([x0,y,x0+w,y+h],[4096*float(byidx[j].findtext(t))for t in ['StartU','StartV','EndU','EndV']]))<0.001
 if j==55:continue
 same(F[sl],B[sl]);same(C[sl],B[sl]);same(full[sl],priorclean[sl])
 if j in [52,53,54]:
  assert rgbafp(F[sl])==R['checked_lines'][j-52]['readable_uv_sha256']
  retained.append({'sprite':j,'matched_prior_sha256':rgbafp(F[sl])})
 else:
  same(F[sl],S[sl]);same(full[sl],S[sl]);preserved+=1
assert preserved==128 and cnt(cmp(S,F)&~(M|K))==0
# Each row contains the anticipated real pixels, not a diagnostic false-color image.
for scale in (100,75,50,25):
 for color,bg in (('BLACK',0),('GRAY',119),('WHITE',255)):
  for prefix,w in [('ONLY_55',504),('ALL_FOUR',2016)]:
   pic=png(qa/(prefix+'_'+color+'_'+str(scale)+'.png'));assert pic.shape==(480*scale//100,w*scale//100,3)
   orig,cleared,control,new=np.split(pic,4,axis=0)
   # The center of CLEAN is neutral. At a seam between rows under downsampling a filter may contribute <1 level.
   assert np.max(np.abs(cleared.astype(int)-bg))<=1
   assert cnt(cmp(orig,new))>500
   if prefix=='ONLY_55'and scale==100:
    for img,expect in [(orig,s),(control,v),(new,f)]:
     obj=expect.astype(np.int32);alpha=obj[:,:,3:4]
     calc=(obj[:,:,:3]*alpha + bg*(255-alpha) +127)//255
     assert np.max(np.abs(img.astype(int)-calc))<=1
   if prefix=='ALL_FOUR' and scale==100:same(control[:,:1512],new[:,:1512])
report={'schema':'Q061-four-exact-A-review-v1','scope':'New #55 only; static producer measurements, not C1. No inherited approval or deployment.','producer_sha256':record['producer_sha256'],'audit_sha256':sha(Path(__file__)),'receipt_sha256':sha(out/'receipt.json'),'prior_three_C1_sha256':sha(prior_c1),'source_sha256':sha(E/'source.dds'),'base_three_sha256':sha(TH/t),'prior_mixed_negative_control':sha(I/'candidate'/t),'trial_sha256':sha(ft),'translation':[x['english'],x['korean']],'A_png_sha256':info[0]['sha256'],'glyph_Raw_RGBA_sha256':rgbafp(glyph),'prior_accepted_three_unchanged':retained,'source_only_3_negative':verdict(B),'CI_mixed_negative':verdict(V),'trial':verdict(F),'55_positive_source':cnt(source),'55_previous_placement_full_reconstruction_samples':s.shape[0]*s.shape[1],'55_fitted_ink':cnt(kk),'55_exact_unchanged_ink':cnt(kk&~cmp(p,f)),'55_prior_white_under_Korean':cnt(both),'55_corrected_blends':cnt(fixed),'55_removed_solo_English':cnt(solo),'55_hidden_color_updates_with_exact_English_ownership':cnt(old_zeros&core),'55_hidden_were_originally_opaque':cnt(old_zeros&(s[:,:,3]==255)),'55_gray_border_unchanged':cnt(aGray),'55_moat_15px_white_bg_samples':25194,'55_source_clear_RGBA':'ffffff00','55_witness_count':len(points),'55_witness_sha256':sha(qa/'WITNESS_3451.tsv'),'55_trial_readable_sha256':rgbafp(f),'55_clean_readable_sha256':rgbafp(c),'55_change_vs_three':cnt(d55),'visible_corrections_vs_mixed':cnt(cmp(p,f)&(p[:,:,3]!=f[:,:,3])),'all_changed_vs_original':cnt(change),'all_outside_ink_unchanged':cnt(~(M|K)),'other_original_sprites':preserved,'comparison_views':24,'old_overlay_unchanged':True,'runtime':'UNTESTED','release':False}
print(json.dumps(report,ensure_ascii=False,indent=2))

