"""Q095 producer cross-check. Run from workspace root. Pure reads; prints JSON. Never emits graphics."""
from pathlib import Path
import hashlib,json,zipfile,xml.etree.ElementTree as ET,struct,csv
import numpy as np
from PIL import Image
from scipy.ndimage import label
base=Path('kor-q095-register');out=base/'candidate';qa=out/'qa';other=Path('kor-q095-repair');O=other/'inputs'
def h(f):
 a=hashlib.sha256()
 with Path(f).open('rb') as src:
  while b:=src.read(1<<20):a.update(b)
 return a.hexdigest()
def same(a,b):assert np.array_equal(a,b),(a.shape,b.shape)
def P(f):return json.loads(Path(f).read_bytes())
def sha(b):return hashlib.sha256(b).hexdigest()
def g(f):
 b=Path(f).read_bytes();return hashlib.sha1(b'blob %d\0'%len(b)+b).hexdigest()
def digest(a):return sha(a.tobytes())
def png(f):
 with Image.open(f) as pic:return np.asarray(pic)
def masks(f):
 a=png(f)
 assert a.ndim==2 and np.all((a==0)|(a==255))
 return a>0
def d(a,b):return np.any(a!=b,axis=-1)
def dds(f):
 with Image.open(f) as img:
  assert img.mode=='RGBA' and img.size==(4096,4096) and img.tile[0].args==(32,(255,65280,16711680,4278190080))
 with f.open('rb') as fh:head=fh.read(128)
 assert sha(head)=='1423e78cee15fd3ff3c64370535b96c9892e47010f24f4f692e4ca6d59faf24f'
 assert f.stat().st_size==67108992 and struct.unpack_from('<I',head,28)==(1,)
 return np.memmap(f,mode='r',offset=128,dtype=np.uint8,shape=(4096,4096,4))[::-1]
rec=P(out/'receipt.json');target='textures/load/spr_sprani_selector_cvt_Exst/37759842_1024x1024.dds'
assert rec['target']==target and rec['trial_sha256']=='a2eabaf1b5bef859429f19faea269e2f8b0731c24d7065ead9c3c0ef111817c5'
for k,sha256 in rec['files_sha256'].items():assert h(out/k)==sha256,k
assert rec['producer_sha256']==h(base/'restore_q095_registered.cjs')
for row in rec['historical_immutable_masks']+rec['reference_files']+rec['donors']:
 name=row['name'];f=(O/name if row in rec['historical_immutable_masks'] else (base/name if name.startswith('../')else base/'inputs'/name))
 assert g(f)==row['blob'] and h(f)==row['sha256']
assert h(O/'task.json')==rec['task_sha256']
with zipfile.ZipFile('C1/vision.zip') as v,zipfile.ZipFile('C1/repair.zip') as z:
 manifest=v.read('manifest.json')
 assert manifest==z.read('qa_report.json') and sha(manifest)=='73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977'
 a=json.loads(manifest);assert a['asset_sha']=='c03151f87e25946f5d666214bd27a28c3acc8619'
 assert [e for e in a['tasks'] if e['target']==target]==[P(O/'task.json')]
 with z.open('OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip') as stream,zipfile.ZipFile(stream) as bundle:
  assert bundle.namelist().count(target)==1 and bundle.read(target)==(O/'prior.dds').read_bytes()
oldc=Path('C1/C1_QA_20261214_MAX_REPAIRS_Q095.json')
assert h(oldc)==rec['previous_c1_sha256'] and g(oldc)==rec['previous_c1_blob']=='c955ee00c03b3d0a4ceb7bea3d53887f5524c73d'
cr=P(oldc)['records'][0]
assert cr['verdict']=='C1_STATIC_PASS' and cr['target']==target
for key,src in [('source_dds_sha256',O/'source.dds'),('prior_dds_sha256',O/'prior.dds'),('candidate_dds_sha256',other/'candidate'/target)]:
 assert cr[key]==h(src)
assert h(other/'candidate'/target)==rec['edit_base_sha256']=='6eaf209a0083f178a2821919f5be0a0f176686d1b8b2457df7601d569524ef3c'
import struct,zlib,re
from pathlib import Path
p=(Path('kor-q095-repair')/'inputs/v02.psd').read_bytes()
def u(k,n=4):return int.from_bytes(p[k:k+n],'big')
def i(k,n=4):return int.from_bytes(p[k:k+n],'big',signed=True)
def pn(o):
 v=u(o+4,2); w,h=u(o+18),u(o+14); ll=v*4;b=o+26
 for n in range(2):b+=4+u(b)
 b+=ll
 if u(b,ll)<2:return v,w,h,[]
 b+=ll;num=abs(i(b,2));b+=2
 out=[]
 for n in range(1,num+1):
  t,l,y,x=struct.unpack_from('>4i',p,b);ch=u(b+16,2);b+=18
  c=[]
  for k in range(ch):c.append([i(b,2),u(b+2,ll)]);b+=2+ll
  blend=p[b+4:b+8];opacity=p[b+8];vis=not p[b+10]&2
  end=b+16+u(b+12);b+=16
  for _ in range(2):b+=4+u(b)
  name=p[b+1:b+1+p[b]].decode('latin1');b+=((1+p[b]+3)//4)*4
  tags={}
  while b+12<=end:
   sig=p[b:b+4];key=p[b+4:b+8].decode('latin1');cnt=8 if sig==b'8B64' else 4
   ln=u(b+8,cnt);ts=b+8+cnt;tags[key]=[ts,ln];b=ts+ln+ln%2
  b=end
  out.append(dict(n=n,b=(l,t,x,y),name=name,vis=vis,opacity=opacity,channels=c,tags=tags))
 for row in out:
  for ch in row['channels']:ch.append(b);b+=ch[1]
 return v,w,h,out
import numpy as np,functools
psdl=pn(0)[3]
@functools.lru_cache(128)
def chn(n,c=-1,off=0):
 row=(psdl if not off else pn(off)[3])[n-1]
 l,t,r,b=row['b']
 _,ln,pt=next(v for v in row['channels'] if v[0]==c);assert u(pt,2)==1
 j=pt+2+(4 if off else 2)*(b-t)
 a=bytearray()
 while j<pt+ln:
  z=p[j];j+=1
  if z<128:a+=p[j:j+1+z];j+=z+1
  elif z>128:a+=p[j:j+1]*(257-z);j+=1
 assert j==pt+ln;assert len(a)==(r-l)*(b-t)
 return np.frombuffer(a,np.uint8).reshape(b-t,r-l)
def layer(n,c,box,dx=0,dy=0):
 l,t,r,b=box
 x,y,X,Y=psdl[n-1]['b'];a=chn(n,c)
 x+=dx;X+=dx;y+=dy;Y+=dy
 yy,xx=np.ogrid[t:b,l:r]
 return np.where((yy<y)|(yy>=Y)|(xx<x)|(xx>=X),0,a[(yy-y)%a.shape[0],(xx-x)%a.shape[1]])
S=np.memmap('kor-q095-repair/inputs/source.dds',mode='r',offset=128,dtype=np.uint8,shape=(4096,4096,4))[::-1]
def readb(arr,box):l,t,r,b=box;return arr[t:b,l:r]
def cc(a,N=10):
 from collections import Counter
 u,c=np.unique(a.reshape(-1,a.shape[-1]),axis=0,return_counts=True)
 ii=np.argsort(-c)
 return [ (u[i].tolist(),int(c[i])) for i in ii[:N]]
def bb(m):
 ys,xs=np.nonzero(m)
 if len(xs):return [int(xs.min()),int(ys.min()),int(xs.max())+1,int(ys.max())+1]

from scipy.ndimage import label
import json
A=json.load(open('kor-q095-register/inputs/4x_37759842_1024x1024_atlas.json'))['regions']
def uv(idx):
 x,y,w,h=A[idx]['rect'];return (x,y,x+w,y+h)
def count(m):return int(np.count_nonzero(m))
def overlap(a,b):
 x,y,w,h=a;l,t,r,q=b
 return max(x,l)<min(w,r) and max(y,t)<min(h,q)
def mask_file(k):
 from PIL import Image
 a=np.asarray(Image.open('kor-q095-repair/inputs/'+k+'.png'))
 return a>0
prev=np.memmap('kor-q095-repair/candidate/textures/load/spr_sprani_selector_cvt_Exst/37759842_1024x1024.dds',mode='r',offset=128,dtype=np.uint8,shape=(4096,4096,4))[::-1]
task=json.load(open('kor-q095-repair/inputs/task.json'))
assert sha(p)==cr['PSD_sha256'];same(dds(O/'source.dds'),S)
T=dds(out/target);CI=dds(O/'prior.dds')
for n,b in [('SOURCE',S),('PRIOR',prev),('READABLE',T),('RAW',T[::-1])]:same(png(qa/(n+'.png')),b)
letter=png(qa/'LETTERING.png');cl=png(qa/'CLEAN.png')
plate=png(O/'plate.png')
oldM=masks(O/'letters.png');oldCore=masks(O/'core.png');allowed=masks(O/'allowed.png');protect=masks(O/'protected.png')
xml=ET.fromstring((base/'inputs'/'info.xml').read_text(encoding='utf8'));byIndex={}
for row in xml.findall('.//Sprite[@TextureIndex="32"]'):
 idx=int(row.get('Index'))
 xy=[int(row.findtext(k))*4 for k in ('StartX','StartY','EndX','EndY')]
 UV=[float(row.findtext(k))*4096 for k in ('StartU','StartV','EndU','EndV')]
 assert np.max(np.abs(np.subtract(xy,UV)))<.001 and idx not in byIndex
 byIndex[idx]=tuple(xy)
assert len(A)==len(byIndex)==87
for a in A:assert uv(a['idx'])==byIndex[int(a['name'][7:])] and (not a['rotated'])
actualM=masks(qa/'SOURCE_OWNER.png');actualK=masks(qa/'TARGET_OWNER.png');change=masks(qa/'DELTA.png')
same(change,d(T,prev));same(d(cl,prev),actualM);same(d(T,cl),actualK);same(actualK,letter[:,:,3]>0)
assert not np.any((actualM|actualK)&(~allowed|protect))
same(T[actualK],letter[actualK]);same(T[~actualK],cl[~actualK]);same(cl[actualM],plate[actualM]);assert count(cl[actualM])==0
priorEdits=d(prev,S);assert count(priorEdits)==554543 and count(d(prev,CI))==188607 and count(change&priorEdits)==0
same(prev[priorEdits],T[priorEdits])
recovery=(CI[3254:3618,:628,3]==0)&(S[3254:3618,:628,3]==255)
assert count(recovery)==86585 and np.all(T[3254:3618,:628,3][recovery]==255)
frozen=[]
for idx in [3,4,5,6,9,45,46,47,50]:
 u0=uv(idx);same(readb(T,u0),readb(prev,u0));same(readb(cl,u0),readb(prev,u0))
 frozen.append({'sprite':int(A[idx]['name'][7:]),'uv':u0,'prior_equals_final_sha256':digest(readb(T,u0))})
for k in task['painted']:same(readb(T,k['roi']),readb(prev,k['roi']))

def globalbb(m,u):
 a=bb(m);return [x+u[j%2] for j,x in enumerate(a)] if a else []
def rect(b,x,y):return (x>=b[0])&(y>=b[1])&(x<b[2])&(y<b[3])
verified=[];tracked=0;detect=[]
for idx,n,owner,ticket,words in [(63,778,'A','Q095_b69d89272fa52a60','잠시 기다려 주세요.'),(82,789,'B','Q095_13497d0995cb4553','수동'),(85,798,'A','Q095_4c3294f9e9264168','튜닝')]:
 u0=uv(idx);r=next(r for r in rec['rows'] if r['idx']==idx);old=next(v for v in task['holds'] if v['roi_id']==ticket)
 ring=next(a for a in rec['donors'] if ticket in a['name'])
 assert ring['path'].startswith('localization/automation_inputs/candidate_outputs/'+owner+'/') and r['role']==owner
 assert words==r['label']==old['korean'] and psdl[n-1]['name']==old['english']==r['en']
 assert list(u0)==r['uv'] and psdl[n-1]['vis'] and list(psdl[n-1]['b'])==r['psdBox']
 assert len([i for i in range(len(A)) if i!=idx and overlap(u0,uv(i))])==0
 assert all(not overlap(r['box'],z['bbox_xyxy']) for z in task['holds'] if z!=old)
 assert all(not overlap(r['box'],z['roi']) for z in task['painted'])
 assert tuple(psdl[n-1]['b'])==tuple(r['psdBox'])
 # Label a padded surrounding area, not just the UV. Do not split a touching component at an artificial edge.
 l,t,rr,b=u0;e=[max(0,l-48),max(0,t-48),min(4096,rr+48),min(4096,b+48)]
 cc,nc=label(readb(S,e)[:,:,3]>0,np.ones((3,3),np.uint8))
 seeds=layer(n,-1,e)>0;tags=np.unique(cc[seeds]);assert 0 not in tags
 yes=np.isin(cc,tags);assert count(yes)==r['src']
 yy,xx=np.ogrid[e[1]:e[3],e[0]:e[2]]
 assert count(yes&~rect(u0,xx,yy))==0 and count(yes&~rect(r['box'],xx,yy))==0
 assert globalbb(yes,e)==r['box']
 m=readb(actualM,u0);k=readb(actualK,u0);z=readb(change,u0);p0=readb(prev,u0);src=readb(S,u0)
 same(m,yes[t-e[1]:b-e[1],l-e[0]:rr-e[0]])
 same(src,p0);same(src,readb(CI,u0));same(src[:,:,3]>0,readb(oldCore,u0));same(src[:,:,3]>0,readb(oldM,u0))
 assert count(m&~readb(allowed,u0))==0
 assert count(k&~readb(allowed,u0))==0
 assert count(m&readb(protect,u0))==0
 assert count(k&readb(protect,u0))==0
 assert count(readb(cl,u0)[m])==0
 stay=(src[:,:,3]>0)&~m
 assert count(stay)==(11 if idx==63 else 0)
 if idx==63:
  assert globalbb(stay,u0)==[1331,528,1342,529] and psdl[748]['name']=='Enzo-Ferrari-logo'
  assert np.all(layer(749,-1,u0)[stay]==255) and np.all(src[stay]==1) and count(readb(plate,u0)[stay])==0
  same(src[stay],readb(cl,u0)[stay]);same(src[stay],readb(T,u0)[stay])
 same(readb(T,u0)[:,:,3]>0,k|stay);same(readb(cl,u0)[:,:,3]>0,stay)
 assert globalbb(k,u0)==r['actual_lettering']
 tracked+=count(z)
 yy,xx=np.ogrid[t:b,l:rr]
 escaped=m&~rect(old['bbox_xyxy'],xx,yy)
 assert count(escaped)==(11 if idx==85 else 0)
 if idx==85:
  assert globalbb(escaped,u0)==[3340,56,3341,67] and int(src[escaped][:,3].max())==3
  assert count(readb(T,u0)[escaped])==0
 assert count(k&~rect(old['bbox_xyxy'],xx,yy))==0
 assert count(k&~rect(r['box'],xx,yy))==0
 assert count(z&~(m|k))==0
 donor=png(base/'inputs'/ring['name']);dl,nc=label(donor[:,:,3]>0,np.ones((3,3),np.uint8));inK=np.isin(dl,np.unique(dl[donor[:,:,3]>=16]))
 assert bb(inK)==r['cut'] and np.max(donor[:,:,3][~inK])==1
 assert int(np.count_nonzero(donor[:,:,3][~inK]))==r['dust']
 verified.append({'idx':idx,'sprite':r['id'],'roi':ticket,'owner':owner,'registered':words,'uv':u0,'actual_positive_alpha_bbox':r['box'],'final_positive_alpha_bbox':globalbb(k,u0),'PSD_text_layer':n,'PSD_text_seeds':count(seeds),'actual_components':len(tags),'owned_source':count(m),'CLEAN_owned_alpha_remaining':count(readb(cl,u0)[m][:,3]),'coarse_extra_English_pixels':count(escaped),'preserved_foreign':count(stay),'target':count(k),'union':count(m|k),'delta':count(z),'PSD_bounded_raw_sha256':digest(readb(T,u0)[::-1]),'K_input_clean_alpha1_disconnected_only':r['dust'],'new_target_in_unapproved':0})
 for selected,owner_name,layer_id in [(stay,'keep_enzo',749),(escaped,'remove_tuned_shadow',n)]:
  for y,x in zip(*np.nonzero(selected)):
   gx,gy=int(x+l),int(y+t)
   detect.append([owner_name,str(r['id']),str(gx),str(gy),str(4095-gy)]+[im[gy,gx].tobytes().hex()for im in (S,prev,plate,cl,T)]+[str(layer_id),str(int(layer(layer_id,-1,u0)[y,x]))])
with (qa/'witness_22.tsv').open() as ff:
 tab=csv.reader(ff,delimiter='\t');hdr=next(tab);assert list(tab)==detect and len(detect)==22
assert tracked==count(change)==235433 and count(actualM)==214355 and count(actualK)==168338
assert count(actualM|actualK)==235475 and count(change&~(actualM|actualK))==0
# Numeric visual proof gate: ALL 4 rows actually present, never silent crop-to-one-pixel.
dims={}
for bg,col in [('BLACK',0),('GRAY',119),('WHITE',255)]:
 for prefix,w,hg in [('STANDBY',1544,800),('GEARS',944,544)]:
  counts=[]
  for scale in [100,75,50,25]:
   fil=qa/(prefix+'_'+bg+'_'+str(scale)+'.png');pic=png(fil)
   assert pic.shape[:2]==(hg*scale//100,w*scale//100)
   n=list(np.split(pic,4,axis=0))
   levels=[count(np.max(np.abs(q.astype(int)-col),axis=2)>5) for q in n]
   assert min(levels[0],levels[1],levels[3])>=600 and levels[2]==0,(fil,levels)
   if scale==100:same(n[0],n[1])
   counts.append(levels)
  dims[prefix+'_'+bg]=counts

# Non-delivery evidence. These observations do not grant authority to extrapolate missing samples.

groups=[(154,149,(640,3271,1117,3601),55687292),(140,135,(1224,3271,1701,3601),59748544)]
known={}; need={};raw_rows=[]
from collections import Counter
for n,g0,box,off in groups:
 a=layer(n,-1,box);shd=layer(n,-1,box,2,7);m=(a>0)|(shd>0);ic=layer(g0,-1,box);v=layer(g0,0,box);s=readb(S,box)
 assert np.all(v[ic>0]==layer(g0,1,box)[ic>0]) and np.all(v[ic>0]==layer(g0,2,box)[ic>0])
 for y,x in zip(*np.nonzero(ic>0)):
  k=(int(ic[y,x]),int(v[y,x]));color=tuple(int(b)for b in s[y,x,:3])
  if m[y,x]:need.setdefault(k,[]).append((n,int(x),int(y),color))
  else:known.setdefault(k,set()).add(color)
 raw_rows.append((n,g0,a,shd,m,ic,v,s))
assert all(len(s)==1 for s in known.values())
assert {k[1]for k in known if k[0]==255}==set(range(256))-{183}
assert [k for k in need if k[0]==255 and k not in known]==[(255,183)]
assert len(known)==497 and len(need)==417
for (alpha,gray),colors in known.items():
 if alpha<255:
  assert gray==255 and colors=={tuple((32*(255-alpha)+x*alpha+127)//255 for x in (114,112,112))}
ncold=0;held15=[]
for n,gid,uv0,so in groups:
 for ch in (-1,0,1,2):
  same(chn(n,ch),chn(11,ch,so));same(chn(gid,ch),chn(6,ch,so))
 so_layer=267 if n==154 else 262
 q=psdl[so_layer-1]['tags']['PlLd'][0];uid=p[q+9:q+45];assert p.find(b'8BPS',p.find(uid,25069744))==so
 affine=struct.unpack_from('>8d',p,q+61)
 pt=next(v for v in need[(255,183)] if v[0]==n);xx,yy=pt[1]+uv0[0],pt[2]+uv0[1]
 assert tuple(S[yy,xx,:3])==pt[3] and layer(gid,0,uv0)[pt[2],pt[1]]==183
 held15.append({'sprite':386 if n==154 else 387,'derived_small_sprite':427 if n==154 else 428,'psd_main_text':n,'psd_main_icon':gid,'nested_psb_offset':so,'small_PSD_layer':so_layer,'small_transform_PLld':affine,'nested_and_large_text_icon_all_channels_match':True,'missing_gray_183_at':[xx,yy],'visible_preexisting_RGBA':S[yy,xx].tolist(),'untouched':np.array_equal(prev[yy,xx],T[yy,xx])})
 assert int(chn(gid,-1)[yy-psdl[gid-1]['b'][1],xx-psdl[gid-1]['b'][0]])==255
assert [v['missing_gray_183_at'] for v in held15]==[[886,3460],[1427,3435]]
q=psdl[281]['tags']['PlLd'][0];uid=p[q+9:q+45];assert p.find(b'8BPS',p.find(uid,25069744))==58245914
small_ordinary={'sprite':432,'psd_main_layer':282,'nested_psb_offset':58245914,'reason':'Only merged, transformed small output. The native small text/clock seam was not demonstrated pixel-exactly with no text. No resized mask substitution.'}
before_psd=base/'inputs'/'v01.psd'
assert g(before_psd)=='22856a7bac060583c1a48b1df582b9dac4c65e3d'
assert len(p)==76719453
p=before_psd.read_bytes();r1=pn(0)[3];assert len(r1)==478
assert r1[139]['b']==(836,3402,1010,3576) and r1[95]['b']==(1330,3417,1606,3579)
assert r1[139]['b']!=psdl[148]['b'] and r1[95]['b']!=psdl[134]['b']
assert h(out/'receipt.json')=='ab3d15cc8b4b32645e0cd20b47fc35c1ae33f399b429649c274ca13956f2e2b8'
report={'schema':'Q095-selector-three-native-readback-v1','scope':'Producer audit only; not C1, C3 or runtime. Actual common texture index 32, not the mode name or a Keyboard/controller alias.',
 'script_sha256':h(base/'audit_registered.py') if (base/'audit_registered.py').is_file() else 'dry',
 'receipt_sha256':h(out/'receipt.json'),'producer_sha256':rec['producer_sha256'],'verification_finish_sha256':h(base/'finish_verification.cjs'),
 'source_sha256':h(O/'source.dds'),'CI_45530926148_manifest_sha256':sha(manifest),'exact_CI_nested_prior':True,'CI_prior_sha256':h(O/'prior.dds'),'previous_C1_sha256':h(oldc),'immediate_prior_sha256':h(other/'candidate'/target),'candidate_sha256':h(out/target),'checked_qa_files':len(rec['files_sha256']),
 'registered':verified,'held_unchanged_other_cells':frozen,'all_87_XML_XY_UV_match_4x':True,'Enzo_kept_11_hex':'01010101','Tuned_column_removed_11':True,'witness_22_sha256':h(qa/'witness_22.tsv'),'all_previous_554543_preserved':True,'previous_86585_preserved':True,
 'charged_owner_alpha':count(actualM),'new_ink_alpha':count(actualK),'union':count(actualM|actualK),'exact_changed':count(change),'outside_unchanged':count(~(actualM|actualK)),'outside_changed':count(change&~(actualM|actualK)),
 'QA_sheets_at_100_75_50_25_rows_above_5_channels':dims,
 'visual_gate':'Checked cropped sheets match all four rows, region and prescribed dimensions. Corrected preview only after failed GEARS crop setup. Only one saved DDS, not republished.',
 'hold_15cc':{'scope':'No intervention. 255 of 256 opaque gray values had direct unoccluded samples on the dark plates. Two gray-183 points remain ambiguous in red. Never substitute an adjacent shade.', 'unique_keys':len(known),'unknown_opaque_gray':183,'known_adjacent_182':list(known[(255,182)])[0],'known_adjacent_184':list(known[(255,184)])[0],'dark_panel_evidence':held15,
 'v01_git_blob':g(before_psd),'v01_clock_circle_bbox':r1[139]['b'],'v02_clock_bbox':psdl[148]['b'],'v01_car_bbox':r1[95]['b'],'v02_car_bbox':psdl[134]['b'],'reject_v01_geometry':True},
 'hold_small_time_attack':small_ordinary,'original_files_preserved':True,'package_written':False,'remote_writes':0,'runtime':'UNTESTED','release':False}
print(json.dumps(report,ensure_ascii=False,indent=2))

