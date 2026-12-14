"""Read-only numerical and photometric audit, isolated Q140 common-PC trial.
Only JSON is emitted. Does not invoke the producer or change any asset."""
from pathlib import Path
from hashlib import sha256,sha1
import json,struct,math,zipfile
import numpy as np
from PIL import Image
assert __debug__
base=Path(__file__).resolve().parent
cnd=base/'candidate';qa=cnd/'qa';inp=base/'inputs'
def sha(b):return sha256(b).hexdigest()
def filehash(p):return sha(p.read_bytes())
def js(p):return json.loads(p.read_text())
def same(a,b):assert np.array_equal(a,b)
def read(p,mode='RGBA'):
 with Image.open(p) as x:return np.asarray(x.convert(mode))
def count(v):return int(np.count_nonzero(v))
def rect(a,b):
 x,y,r,t=b
 return a[y:t,x:r]
def box(m):
 y,x=np.nonzero(m)
 return [int(x.min()),int(y.min()),int(x.max()+1),int(y.max()+1)]
def decoded(p,h):
 b=p.read_bytes()
 assert sha(b)==h and len(b)==8388736 and b[:4]==b'DDS '
 assert struct.unpack_from('<5I',b,12)==(1024,2048,8192,1,1)
 assert struct.unpack_from('<7I',b,80)==(65,0,32,255,65280,16711680,4278190080)
 assert sha(b[:128])==r['header_sha256']
 raw=np.frombuffer(b,offset=128,dtype=np.uint8).reshape(1024,2048,4)
 same(read(p),raw)
 return raw[::-1]
def axis(i,n,m):
 step=n/m
 center=(i+.5)*step;support=max(1.,step)
 lo=max(0,math.floor(center-3*support+.5));hi=min(n,math.floor(center+3*support+.5))
 points=np.arange(lo,hi);x=(points+.5-center)/support
 w=np.where((x>=-3)&(x<3),np.sinc(x)*np.sinc(x/3),0.0)
 coef=np.floor(.5+(1<<22)*w/w.sum()).astype(np.int64)
 return points,coef
def measured_sample(a,xywh,ink,x,y):
 """Calculate one affected AA sample directly from its tabulated original taps."""
 x0,y0,n,m=xywh;l,t,u,b=ink
 ix,wx=axis(x-l,n,u-l);iy,wy=axis(y-t,m,b-t)
 rg=a[np.ix_(y0+iy,x0+ix)].astype(np.int64)
 alpha=rg[...,3:4]
 # Integer 8-bit coverage. Remove only donor samples excluded by the old CI gate.
 taps=np.where(alpha>=16,np.concatenate([(rg[...,:3]*alpha+127)//255,alpha],axis=2),0)
 rnd=lambda v:np.clip((v+(1<<21))>>22,0,255)
 h=rnd(np.einsum('yxc,x->yc',taps,wx))
 k=rnd(np.einsum('yc,y->c',h,wy))
 return ([0]*4 if not k[3] else [*np.minimum(255,(k[:3]*255)//k[3]).tolist(),int(k[3])])
r=js(cnd/'receipt.json');t=js(inp/'task.json')
assert filehash(cnd/'receipt.json')=='72859f67011c12f1863fb867ab9735b690a3c129c69944794fa25c66e0aff479'
assert filehash(base/'restore_q140.cjs')==r['script_sha256']
for ref in r['inputs']:
 b=(inp/ref['name']).read_bytes()
 assert sha(b)==ref['sha256'] and len(b)==ref['bytes'] and sha1(('blob %s\0'%len(b)).encode()+b).hexdigest()==ref['blob']
target=t['target']
assert target=='textures/load/spr_sprani_sumo_fe_cvt_Exst/31C58963_512x256.dds' and t['priority']==0
assert set(cnd.rglob('*.dds'))=={cnd/target}
with zipfile.ZipFile(base.parent/'C1/vision.zip') as v,zipfile.ZipFile(base.parent/'C1/repair.zip') as z:
 m=z.read('qa_report.json')
 assert m==v.read('manifest.json') and sha(m)==r['manifest_sha256']
 assert t==json.loads(m)['tasks'][22] and t['orientation']=='FLIPY' and t['native_size']==[2048,1024]
 with z.open('OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip') as outer,zipfile.ZipFile(outer) as inner:
  assert (inp/'prior.dds').read_bytes()==inner.read(target)
s=decoded(inp/'source.dds',t['source_dds_sha256']);p=decoded(inp/'prior.dds',t['candidate_dds_sha256'])
l=decoded(inp/'legacy.dds',r['legacy_sha256']);f=decoded(cnd/target,r['saved_sha256'])
for name,v in [('SOURCE',s),('PRIOR',p),('LEGACY',l),('READABLE',f),('RAW',f[::-1])]:
 same(read(qa/(name+'.png')),v)
for name,h in r['qaFiles'].items():assert filehash(qa/(name+'.png'))==h
c=read(qa/'CLEAN.png');same(c,read(inp/'C140_EXACT_CLEAN_PLATE.png'))
k=read(qa/'LETTERING.png');ink=k[...,3]>0
x=np.arange(2048)[None,:];y=np.arange(1024)[:,None]
def inside(b):
 u,v,g,h=b;return (x>=u)&(x<g)&(y>=v)&(y<h)
icon=inside([376,318,443,382])&(s[...,3]>0)
source=(s[...,3]>0)&~icon
same(source,read(inp/'C140_SOURCE_TEXT_MASK.png','L')!=0)
same(icon,read(inp/'C140_ENTER_ICON_MASK.png','L')!=0)
assert count(icon)==3661 and count(source)==170177 and count(c[...,3])==3661
same(s[~source],c[~source]);assert count(c[source])==0
assert not np.any(ink&icon)
same(f[ink],k[ink]);same(f[~ink],c[~ink]);same(f[icon],s[icon])
same(f[:417],l[:417]);same(s[:417],p[:417])
prompt=(y<417)&(source|ink)
assert count(prompt)==19288
fringe=source&inside([457,319,462,381])
same(fringe,read(inp/'C140_B58_RESIDUE_MASK.png','L')!=0)
assert count(fringe)==298 and not f[fringe].any()
lower=(y>=417)
weak=(s[...,3]>0)&(s[...,3]<16)&lower
pure=weak&~ink;mixed=weak&ink
assert count(pure)==511 and count(mixed)==159
same(p[pure],s[pure]);assert not f[pure].any()
same(f[lower&~weak],p[lower&~weak])
# Verify all 159 previously blended pixels by direct 8-bit old-coverage arithmetic.
A=s[mixed,3].astype(np.int64);B=k[mixed,3].astype(np.int64)
tot=B*255+A*(255-B);factor=(B*255*255*128)//tot
for channel in range(3):
 q=k[mixed,channel]*factor+s[mixed,channel]*(255*128-factor)+16384
 same((q+(q>>8))>>15,p[mixed,channel])
same((tot+128+((tot+128)>>8))>>8,p[mixed,3])
delta=(p!=f).any(axis=2);allowed=weak|prompt
same(delta,read(qa/'DELTA.png','L')!=0);same(allowed,read(qa/'ALLOWED.png','L')!=0)
assert not np.any(delta&~allowed) and count(~allowed)==2077194 and count(delta)==16058
assert count(delta&mixed)==20 and count(delta&pure)==511 and count(delta&prompt)==15527
assert count(delta&lower&(k[...,3]==255))==0 and count(lower&(k[...,3]==255))==5977
changed_by_sample=[];rows=[]
for i,a in enumerate(r['result']['rows']):
 rect0=a['original'];rect1=a['placed'];sel=inside(rect0)
 assert box(source&sel)==rect0 and box(ink&sel)==rect1
 assert count(source&sel)==a['source_ink'] and count(ink&sel)==a['final_ink']
 assert count(c[sel,3])==0 and min(a['margins_ltrb'])>0
 rec=dict(ko=a['ko'],role=a['role'],source=rect0,final=rect1,changed=count(sel&delta))
 if i>=2:
  row=t['painted'][i-2]
  assert row['translated_native_lines']==[rect1] and row['korean']==a['ko']
  assert row['candidate_sha256']==filehash(inp/a['donor'])
  donor=read(inp/a['donor'])
  x0,y0,w0,h0=a['original_ab_crop_xywh']
  assert box(donor[...,3]>=16)==[x0,y0,x0+w0,y0+h0]
  assert sha(rect(k,rect1).tobytes())==a['prior_lettering_rgba']
  for j,h in zip(*np.nonzero(sel&weak&inside(rect1))):
   sample=measured_sample(donor,[x0,y0,w0,h0],rect1,int(h),int(j))
   same(sample,k[j,h])
   if mixed[j,h] and delta[j,h]:changed_by_sample.append([int(h),int(j)])
  rec.update(pure=count(sel&pure),mixed=count(sel&mixed),mixed_adjusted=count(sel&mixed&delta),
   checked_AA_from_donor=count(sel&weak&inside(rect1)),opaque_changed=0)
 rows.append(rec)
assert sum(a.get('checked_AA_from_donor',0) for a in rows)==197 and len(changed_by_sample)==20
assert count(delta&(p[...,3]!=f[...,3]))==9010 and count((p[...,:3]!=f[...,:3]).any(axis=2))==10709
assert count((f!=l).any(axis=2))==170558
boards={}
bands=np.stack([a[294:406,128:608].astype('i4') for a in (s,p,c,f)])
al=bands[...,3:4]
for color,level in [('black',0),('dark',51),('gray',153),('white',255)]:
 native=read(qa/f'enter_{color}_100.png','RGB').reshape(4,112,480,3)
 exact=(bands[...,:3]*al+(255-al)*level+127)//255
 err=int(np.abs(exact-native).max());assert err<=1
 two=read(qa/f'enter_{color}_200.png','RGB').reshape(4,112,2,480,2,3)
 assert np.all(two==native[:,:,None,:,None,:])
 stats=[]
 for size in [100,75,50]:
  assert read(qa/f'enter_{color}_{size}.png','RGB').shape==(448*size//100,480*size//100,3)
  assert read(qa/f'titles_{color}_{size}.png','RGB').shape==(612*size//100,1760*size//100,3)
 for tag,offset,local_x in [('left',96,126),('right',528,566)]:
  data=read(qa/f'fringe_{color}_{tag}_400.png','RGB').reshape(110,4,4,80,4,3)
  assert np.all(data==data[:,0:1,:,:,0:1,:])
  assert np.all(data[:,:,2:]==level)
  col=data[:,0,1,local_x-offset,0,:]
  stats.append(dict(x=local_x,prior_distinct_rows=count((col!=level).any(axis=1)),clean_or_final_distinct=0))
 boards[color]=dict(native_worst_error=err,point_2x_matches=True,corrected_fringe=stats)
evidence=dict(schema='Q140_producer_read_only_static_recheck_v1',commit=r['base'],manifest=r['manifest_sha256'],ordinal=23,
 target=target,task=t['task_id'],source_sha256=r['source_sha256'],prior_sha256=r['prior_sha256'],legacy_sha256=r['legacy_sha256'],
 saved_sha256=r['saved_sha256'],script_sha256=r['script_sha256'],receipt_sha256=filehash(cnd/'receipt.json'),audit_sha256=filehash(Path(__file__)),
 raw_equals_pillow=True,raw_rgba_sha256=sha(f[::-1].tobytes()),readable_rgba_sha256=sha(f.tobytes()),
 format=r['format'],header_sha256=r['header_sha256'],one_compound_prompt='누르세요 [원본 Enter] 키',new_word_groups=2,
 title_cleanup_only=4,original_icon_unchanged=3661,old_key_fringe_clear=298,previous_title_ghost_removed=511,prior_mixed_unchanged=139,
 mixed_corrections_xy=changed_by_sample,old_opaque_korean_changes=0,matched_AA_against_AB_original=197,
 rows=rows,changed=16058,alpha_delta=9010,rgb_delta=10709,protected=count(~allowed),changed_outside=0,
 protected_sha256=sha(f[~allowed].tobytes()),photometry=boards,
 notes='One common PC file, no device-specific variants; same native wording as registered B224 and current B drawing. Original Enter icon is never replaced. No confirmation of live UI ordering, keyboard binding, or real background. No historical QA transfer.',
 independent_C1='SEPARATE_RECEIPT_REQUIRED',c3='NOT_RUN',runtime_validation='UNTESTED',release_approved=False)
print(json.dumps(evidence,ensure_ascii=False,indent=2))

