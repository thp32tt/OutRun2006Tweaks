"""Q193_A249 producer second-decoder readback. No asset writes or networking."""
from pathlib import Path
import hashlib,struct,json,sys
import numpy as np
from PIL import Image
here=Path(__file__).resolve().parent
qa=here/'candidate/qa'
slot=here.parent/'kor-q193-showroom'
inp=slot/'inputs'
def digest(b):return hashlib.sha256(b).hexdigest()
def sha(p):return digest(p.read_bytes())
def same(a,b):assert np.array_equal(a,b)
def read(p):
 with Image.open(p) as f:return np.asarray(f.convert('RGBA'))
def crop(a,b):
 x,y,u,v=b
 return a[y:v,x:u]
def bbox(mask,xx,yy):
 y,x=np.nonzero(mask)
 return [int(x.min()+xx),int(y.min()+yy),int(x.max()+xx+1),int(y.max()+yy+1)]
def count(mask):return int(np.count_nonzero(mask))
def color(a):
 rgb=np.median(a[a[...,3]>=224,:3],axis=0); same(rgb,[46,53,57])
 z=rgb/255
 y=(np.where(z<=.04045,z/12.92,((z+.055)/1.055)**2.4)*[.2126,.7152,.0722]).sum()
 return dict(median_rgb_at_alpha224=rgb.astype('i').tolist(),solid_white_ratio=round(float(1.05/(y+.05)),3),solid_black_ratio=round(float((y+.05)/.05),3),opaque=count(a[...,3]==255))
assert __debug__
receipt=here/'candidate/receipt.json'
assert sha(receipt)=='8f25924ca409aec6e9cc52895af88137eda8f29f3e609ae3802308121dace2a0'
r=json.loads(receipt.read_text())
prior_c1=here.parent/'C1/C1_QA_20261214_MAX_REPAIRS_Q193.json'
assert sha(prior_c1)==r['prior_c1_sha256']
prev=json.loads(prior_c1.read_text())['records'][0]
assert prev['verdict']=='C1_STATIC_PASS' and prev['candidate_dds_sha256']==r['prior_sha256']
assert sha(here/'restore_q193_a249.cjs')==r['script_sha256']
def dds(p,expect):
 b=p.read_bytes()
 assert digest(b)==expect and digest(b[:128])==prev['header_sha256'] and len(b)==8388736
 assert b[:4]==b'DDS ' and struct.unpack_from('<5I',b,12)==(1024,2048,8192,1,1)
 assert struct.unpack_from('<7I',b,80)==(65,0,32,255,65280,16711680,4278190080)
 raw=np.frombuffer(b,offset=128,dtype=np.uint8).reshape(1024,2048,4)
 same(read(p),raw)
 return raw[::-1]
s=dds(inp/'source.dds',r['source_sha256'])
p=dds(slot/'candidate'/r['target'],r['prior_sha256'])
f=dds(here/'candidate'/r['target'],r['sha256'])
assert digest(p.tobytes())==prev['candidate_readable_rgba_sha256']
for n,a in [('RAW',f[::-1]),('READABLE',f),('SOURCE',s),('PRIOR',p)]:same(a,read(qa/(n+'.png')))
c=read(qa/'CLEAN.png')
for ref in r['refs']:
 b=(inp/ref['name']).read_bytes()
 assert digest(b)==ref['sha256'] and hashlib.sha1(('blob %d\0'%len(b)).encode()+b).hexdigest()==ref['blob']
source,clean,donor=[read(inp/ref['name']) for ref in r['refs'][:3]]
a249=json.loads((inp/r['refs'][3]['name']).read_text())
assert a249['source_text']=='SHOWROOM (neighboring OUTRUN preserved)' and a249['korean_text']=='쇼룸'
assert a249['proofs']['EXTRACTED_KOREAN']['sha256']==a249['proofs']['OFFICIAL']['sha256']==a249['proofs']['SAVED_A246']['sha256']==r['refs'][2]['sha256']
box=a249['source_bbox_readable']
assert box==[1205,957,1594,1011]
for a,expected in ((s,source),(p,source),(c,clean),(f,donor)):same(crop(a,box),expected)
assert not clean.any()
e,k=source[...,3]>0,donor[...,3]>0
assert bbox(e,1205,957)==box and bbox(k,1205,957)==[1207,959,1302,1009]
assert [count(e),count(k),count(e&k),count(e|k)]==[11379,2634,1363,12650]
changed=np.any(f!=p,axis=2); previous=np.any(s!=p,axis=2); cleaned=np.any(c!=p,axis=2)
support=np.zeros_like(changed)
crop(support,box)[:]=e|k
assert not changed[~support].any() and not cleaned[~support].any() and not previous[support].any()
same(crop(cleaned,box),e); same(crop(np.any(f!=c,axis=2),box),k)
assert not crop(f,box)[~k].any()
rgba,rgb,alpha=count(changed),count(np.any(f[...,:3]!=p[...,:3],axis=2)),count(f[...,3]!=p[...,3])
assert [rgba,rgb,alpha,count(previous)]==[11782,11509,11782,178578]
head=s[878:943,1190:1616]
assert bbox(head[...,3]!=0,1190,878)==[1206,890,1467,943] and count(head[...,3])==7527
for a in s,p,c,f:
 same(a[878:943,1190:1616],head)
 assert not a[943:957,1190:1616,3].any() and not a[1011:,1190:1616,3].any()
assert not f[943:959,1190:1616,3].any()
protected={}
for entry in prev['checked_lines']+prev['protected_regions']:
 name=entry.get('roi_id',entry.get('label'))
 if name=='OUTRUN_SHOWROOM':continue
 rect=entry.get('original_bbox',entry.get('rect'))
 assert not crop(changed|cleaned,rect).any()
 protected[name]=dict(rect=rect,changed=0,prior_region_rgba_sha256=digest(crop(p,rect).tobytes()))
assert len(protected)==15
photometry={}
bands=np.stack([a[864:,1120:1640].astype('i4') for a in (s,p,c,f)])
a=bands[...,3:4]
for style,level in [('white',255),('gray',153),('black',0)]:
 boards={}
 for size in (100,75,50,200):
  z=read(qa/f'{style}_{size}.png')
  assert z.shape==(640*size//100,520*size//100,4) and np.all(z[...,3]==255)
  boards[size]=z[...,:3].reshape(4,160*size//100,520*size//100,3)
  same(boards[size][0],boards[size][1])
 ref=(bands[...,:3]*a+(255-a)*level+127)//255
 err=int(np.abs(boards[100]-ref).max())
 assert err<=1 and np.all(boards[100][2,93:147,85:474]==level)
 assert np.all(boards[200].reshape(4,160,2,520,2,3)==boards[100][:,:,None,:,None,:])
 photometry[style]=dict(worst_native_level_error=err,non_background_clean=0,point_2x_exact=True,verified_sizes=list(boards))
context=read(qa/'row_context.png')[...,:3]
ctx=f[780:].astype('i4'); al=ctx[...,3:4]
assert np.abs(context-(ctx[...,:3]*al+255*(255-al)+127)//255).max()<=1
result=dict(schema='Q193_A249_producer_read_only_recheck_v1',self_sha256=sha(Path(__file__)),receipt_sha256=sha(receipt),
 source_ref=r['base'],source_sha256=r['source_sha256'],prior_c1_sha256=r['prior_c1_sha256'],prior_dds_sha256=r['prior_sha256'],
 saved_dds_sha256=r['sha256'],saved_readable_rgba_sha256=digest(f.tobytes()),saved_raw_rgba_sha256=digest(f[::-1].tobytes()),
 header_sha256=prev['header_sha256'],target=r['target'],size=8388736,pillow_matches_raw=True,readable_matches_flipy=True,
 original_format='2048x1024 RGBA32 mip1',physical_line='SHOWROOM → 쇼룸',box=box,ink=[1207,959,1302,1009],
 original_removed=11379,final_ink=2634,clean_nonzero=0,prior_changed=rgba,rgb_changed=rgb,alpha_changed=alpha,
 allowed_support_union=12650,protected_pixels=count(~support),changed_outside_support=0,prior_edit_pixels_preserved=count(previous),
 protected_pixels_sha256=digest(f[~support].tobytes()),protected_upper_ink=7527,unchanged_regions=protected,
 color=dict(upper=color(head),original=color(source),saved=color(donor)),photometry=photometry,
 files={x.name:sha(x) for x in sorted(qa.glob('*.png'))},
 narrow_verdict='PRODUCER_READBACK_MATCH_ONLY',compound_row='Q193_53d6085638ec9c80 HOLD; upper OUTRUN stays original',runtime='UNTESTED',release=False)
print(json.dumps(result,ensure_ascii=False,indent=2))

