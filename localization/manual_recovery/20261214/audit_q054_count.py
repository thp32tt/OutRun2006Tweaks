"""Read-only numeric and native DDS/PNG readback of the isolated Q054 delta.
Run from kor-q054-count. Never writes graphics or a package. This producer cross-check is not independent C1."""
import io,json,sys,csv,hashlib,struct,zipfile,xml.etree.ElementTree as ET
from pathlib import Path as P
import numpy as np
from scipy.ndimage import label
from PIL import Image
def sha(x):return hashlib.sha256(x).hexdigest()
def read(f,expected=None):
 b=P(f).read_bytes()
 if expected:assert sha(b)==expected,(str(f),sha(b),expected)
 return b
def git(b):return hashlib.sha1(b'blob %d\0'%len(b)+b).hexdigest()
def rgb(f):
 with Image.open(f) as im:
  assert im.mode=='RGBA', (im.mode,str(f))
  return np.asarray(im)
def mask(f):
 with Image.open(f) as im:
  a=np.asarray(im)
 assert a.ndim==2 and np.logical_or(a==0,a==255).all()
 return a==255
def bbox(m):
 y,x=np.nonzero(m);return [int(x.min()),int(y.min()),int(x.max()+1),int(y.max()+1)] if y.size else None
def nn(m):return int(np.count_nonzero(m))
def size(f):return P(f).stat().st_size
def sl(b):l,t,r,u=b;return np.s_[t:u,l:r]
def same(a,b):assert np.array_equal(a,b), (a.shape,b.shape)
def d(a,b):return np.any(a!=b,axis=-1)
def paddim(v,bb):
 x,y,u,w=bb
 return [int(v[0]-x),int(v[1]-y),int(u-v[2]),int(w-v[3])]
I=P('inputs');D=P('candidate');Q=D/'qa';O=P('../kor-q054-repair');C=P('../C1')
f='textures/load/Keyboard/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds'
rhash='58c1d4990ca9c07124a3e994032c9c43ebc5a5bb2f4dfc2559c048ab0210548c'
rec=json.loads(read(D/'receipt.json',rhash));read('restore_q054_count.cjs',rec['producer_sha256'])
assert rec['target']==f
for k,h in rec['files_sha256'].items():read(D/k,h)
refs=json.loads(read(I/'references.json','d6a091a4cb72c35361eb99a9086bfd10cc7dff2472519c7ecb9bb016ae97feaf'));assert refs==rec['input_references']
for q in refs:
 n=q['name'];b=read(n if n.startswith('../') else I/n,q['sha256'])
 assert [git(b),len(b)]==[q['blob'],q['bytes']]
del b
zip_info={}
for k,h in [('vision.zip','d992d3c12a748141b1bc9117156135ef9169585f6887f3956e04ed5dd5e64ffa'),('repair.zip','3dd3072fd813ce472bcd4f8011ca1059303b335e28cb4f2b824a3b1f62aa097c')]:
 with (C/k).open('rb') as fp:
  chk=hashlib.sha256()
  while z:=fp.read(1<<20):chk.update(z)
  assert chk.hexdigest()==h;zip_info[k]=h
with zipfile.ZipFile(C/'vision.zip') as v,zipfile.ZipFile(C/'repair.zip') as z:
 m=v.read('manifest.json');assert m==z.read('qa_report.json')
 assert sha(m)=='73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977'
 man=json.loads(m); assert man['asset_sha']=='c03151f87e25946f5d666214bd27a28c3acc8619' and len(man['tasks'])==104
 t=man['tasks'][0];assert t==json.loads(read(O/'task.json',rec['prior_task_sha256'])) and t['target']==f and t['task_id']==rec['prior_task_id']
 with z.open('OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip') as stream,zipfile.ZipFile(stream) as nested:
  assert nested.namelist().count(f)==1 and nested.read(f)==read(O/'prior.dds',t['candidate_dds_sha256'])
oldc1=json.loads(read(C/'C1_QA_20261214_MAX_REPAIRS_Q054.json',rec['prior_c1_sha256']))
assert oldc1['prior_manifest_sha256']==sha(m) and oldc1['prior_run_id']==45530926148
pc=oldc1['records'][0];assert pc['target']==f
assert [pc[x] for x in ['source_dds_sha256','prior_dds_sha256','candidate_dds_sha256']]==[rec[x] for x in ['source_sha256','ci_prior_sha256','edit_base_sha256']]
assert t['source_dds_sha256']==rec['source_sha256']
assert rec['candidate_sha256']=='1d26384f94df92ed63aa500a1aa2fe810955a008b6ed6175b87bffe3cf615d21'
H,W=2048,4096
def dds(path,key):
 b=read(path,rec[key]);assert sha(b[:128])=='8879e51b5ae7689d58b86a80001060eda7286fbfde07a03702b2f4cfa128df57'
 assert b[:4]==b'DDS ' and len(b)==128+4*H*W
 assert struct.unpack_from('<5I',b,88)==(32,255,65280,16711680,4278190080)
 with Image.open(path) as probe:
  assert probe.size==(W,H) and probe.mode=='RGBA' and probe.tile[0].args==(32,(255,65280,16711680,4278190080))
 return np.memmap(path,mode='r',dtype=np.uint8,offset=128,shape=(H,W,4))[::-1]
s=dds(C/'src1.dds','source_sha256'); ci=dds(O/'prior.dds','ci_prior_sha256'); base=dds(O/'candidate'/f,'edit_base_sha256')
legacy=dds(I/'B229.ref','b229_donor_sha256'); trial=dds(D/f,'candidate_sha256')
for img,n in [(s,'SOURCE'),(base,'PRIOR'),(trial,'READABLE'),(trial[::-1],'RAW')]:same(rgb(Q/(n+'.png')),img)
plate=rgb(I/'FA7BBB13_CLEAN_PLATE.png');clean=rgb(Q/'CLEAN.png');ink=rgb(Q/'LETTERING.png')
a=mask(I/'FA7BBB13_ALLOWED_TEXT_REGION_MASK.png');p=mask(I/'FA7BBB13_PROTECTED_MASK.png');same(p,~a)
es=mask(I/'FA7BBB13_SOURCE_TEXT_MASK.png');ks=mask(I/'B229_FA7_TARGET_TEXT_MASK.png')
same(d(s,plate),es);same(d(legacy,plate),ks)
prior=d(ci,base);same(prior,mask(Q/'PREVIOUS599.png')); assert nn(prior)==599 and bbox(prior)==[952,115,1356,118]
same(trial[prior],s[prior]);same(base[prior],s[prior]);assert (ci[prior][:,3]==0).all()
assert np.sum(prior,axis=1)[115:118].tolist()==[279,225,95]
comps,n=label(s[:122,900:1370,3]>0,np.ones((3,3),int))
measured=[]
for i in range(1,n+1):
 owner=comps==i;recover=owner&prior[:122,900:1370];nrec=nn(recover)
 if not nrec:continue
 x0,y0,x1,y1=bbox(owner); opaque=nn(s[:122,900:1370,3][recover]==255)
 measured.append({'source_xyxy':[x0+900,y0,x1+900,y1],'restored':nrec,'restored_opaque':opaque})
assert measured==pc['restored_components_alpha_gt_zero_8_connected']
same(s[sl(pc['source_equals_final_upper_region'])],trial[sl(pc['source_equals_final_upper_region'])])
same(base[:208],trial[:208]);other=d(s,base);assert nn(other)==69183
same(base[other],trial[other]);same(clean[other],base[other])
for row in t['painted']:same(base[sl(row['roi'])],trial[sl(row['roi'])])
xml=ET.fromstring((I/'info.xml').read_text(encoding='utf8'));uv={}
for e in xml.findall('.//Sprite[@TextureIndex="1"]'):
 i=int(e.get('Index'))
 b=[int(e.findtext(k))*4 for k in ('StartX','StartY','EndX','EndY')]
 actual=[float(e.findtext(k))*d0 for k,d0 in zip(('StartU','StartV','EndU','EndV'),(W,H,W,H))]
 assert np.max(np.abs(np.array(actual)-b))<.001 and i not in uv
 uv[i]=b
assert len(uv)==83
for k in ('4x_FA7BBB13_1024x512_atlas.json','FA7BBB13_1024x512_atlas.json','texture_1_atlas.json'):
 raw=json.loads(read(I/k));res={}
 for r in raw['regions']:
  x,y,w,h=[v*(1 if k.startswith('4x_') else 4) for v in r['rect']];assert not r['rotated'];res[int(r['name'][7:])]=[x,y,x+w,y+h]
 assert res==uv
assert [uv[119],uv[144]]==[[0,208,748,316],[2748,356,3496,464]]
entries=json.loads(read(I/'B229_FA7_REPORT.json'))['rows']; assert len(entries)==17
owners={e['key']:e for e in entries}
def rect(b):
 yy,xx=np.ogrid[:H,:W]
 x,y,w,h=b
 return (xx>=x)&(xx<w)&(yy>=y)&(yy<h)
def hits(b,c):return max(b[0],c[0])<min(b[2],c[2]) and max(b[1],c[1])<min(b[3],c[3])
visible=(s[:,:,3]>0)
screen=rect(uv[119])|rect(uv[144]);same(visible[screen],es[screen])
whole=screen&ks
source=visible&screen
target=(rect(owners['count_green']['localized_bbox'])|rect(owners['count_red']['localized_bbox']))&whole
union=target|source
escape=whole&~target
exceptions=p&target
chg=d(base,trial)
assert [nn(m) for m in [screen,whole,source,target,union,escape,exceptions,chg]]==[161568,61001,70010,60740,79908,261,824,71750]
assert nn(whole&p)==1085 and nn(escape&p)==261
assert np.all((s[exceptions]==[255,255,255,0]).all(axis=1))
for layer in (base,ci,plate,clean):
 same(layer[exceptions],s[exceptions]);same(layer[screen&~source],s[screen&~source])
for layer in (base,ci):same(layer[screen],s[screen])
assert nn(plate[screen][:,3])==nn(clean[screen][:,3])==0
assert nn(clean[source])==0
same(clean[screen],plate[screen]);same(clean[~screen],base[~screen]);same(ink[target],legacy[target]);assert nn(ink[~target])==0
same(trial[target],legacy[target]);same(trial[~target],clean[~target]);same(trial[~union],base[~union])
same((trial[:,:,3]>0)&screen,target);same(chg&p,exceptions)
same(escape,d(legacy,trial)&screen);same(escape,ks&screen&rect(owners['slipstream_cars']['localized_bbox']))
assert bbox(escape)==[2748,458,2869,464] and not np.any(escape&union)
same(trial[escape],s[escape])
for name,proof_mask in [('SOURCE_OWNER',source),('TARGET_OWNER',target),('UNION',union),('DELTA',chg),('CONDITIONAL824',exceptions),('EXCLUDE261',escape)]:same(mask(Q/(name+'.png')),proof_mask)
def digest(a):return sha(a.tobytes())
pairs=[]
for key,idx,roi,ex_count in [('count_green',119,'Q054_aebea8a45337d7b2',499),('count_red',144,'Q054_297a75bdfd299a60',325)]:
 e=owners[key];o=e['original_bbox'];b=e['localized_bbox'];u=uv[idx];valid=rect(u)
 assert bbox(valid&source)==o and bbox(valid&target)==b
 assert nn(valid&exceptions)==ex_count and nn(valid&exceptions&~(rect(o)&rect(b)))==0
 assert all(not hits(u,q) for i,q in uv.items() if i!=idx)
 assert not any(hits(o,v[k]) for k in ['original_bbox','localized_bbox'] for v in entries if v['key']!=key)
 assert all(not hits(o,v['bbox_xyxy']) for v in t['holds'] if v['roi_id']!=roi)
 assert all(not hits(o,v['roi']) for v in t['painted'])
 r=next(v for v in t['holds'] if v['roi_id']==roi)
 assert (r['english'],r['korean'])==(e['source'],e['korean'])
 assert min(paddim(b,o))>0 and min(paddim(o,u))>0
 assert all(not hits(b,v[k]) for k in ['original_bbox','localized_bbox'] for v in entries if v['key']!=key)
 same(legacy[sl(b)],trial[sl(b)])
 pairs.append(dict(id=idx,roi=roi,source=e['source'],korean=e['korean'],source_bbox=o,localized_bbox=b,source_alpha=nn(valid&source),K_alpha=nn(valid&target),extra_transparent=nn(valid&exceptions),excluded_foreign=nn(valid&escape),changed=nn(valid&chg),changed_readable_xyxy=bbox(chg&valid),changed_raw_xyxy=bbox((chg&valid)[::-1]),localized_UV_margins_LTRB=paddim(b,u),localized_original_bbox_margins_LTRB=paddim(b,o),glyph_box_rgba_sha256=digest(trial[sl(b)]),UV_rgba_sha256=digest(trial[sl(u)]),other_UI_intersections=0))
ew={};layers=[s,ci,base,plate,legacy,clean,trial]
for key,lab in [('conditional_transparent',exceptions),('reject_slipstream',escape),('keep_previous',prior)]:
 yy,xx=np.nonzero(lab)
 for y,x in zip(yy.tolist(),xx.tolist()):ew[x,y]=[key, str(119 if x<748 else 144) if key!='keep_previous' else '',str(x),str(y),str(H-1-y)]+[a[y,x].tobytes().hex() for a in layers]
with (Q/'witness.tsv').open() as fd:
 rows=csv.reader(fd,delimiter='\t'); header=next(rows);assert len(header)==12
 for row in rows:assert row==ew.pop((int(row[2]),int(row[3])))
assert len(ew)==0
origin_blobs=[["Release/Keyboard/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds","b32fdd46f0d60840977dd913f4631afe0ba6499d",33554560],["Release/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds","b32fdd46f0d60840977dd913f4631afe0ba6499d",33554560],["localization/graphics/hd_source/OR2-HD-GUI-v0.25.10a/textures/load/Keyboard/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds","b32fdd46f0d60840977dd913f4631afe0ba6499d",33554560],["localization/graphics/hd_source/OR2-HD-GUI-v0.25.10a/textures/load/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds","b32fdd46f0d60840977dd913f4631afe0ba6499d",33554560]]
assert len(origin_blobs)==4 and all(k[1:]==[git(read(C/'src1.dds')),size(C/'src1.dds')] for k in origin_blobs)
evidence=dict(schema='outrun-Q054-conditional-delta-reread-v1',scope='Read-only producer cross-check of two physical cells in the isolated Keyboard DDS only. Not a C1/C3 decision.',runtime='UNTESTED',release_approved=False,triggered_remote_writes=0,trial_packaging_performed_by_producer=False,
 assets=dict(authoritative_head=rec['pinned_reference_head'],ingame_unverified=True,upstream_pinned_head='3ce344e7ed6b1b535f5e4d34c1192071ff7afbe6',tree_rows_in_order='Sonic-TV/OR2006Sprites Release Keyboard/common, thp32tt/OutRun2006Tweaks pinned HD Keyboard/common. Recorded from inspected trees, verified identical locally against their Git object ID.',source_blob_rows=origin_blobs,source_sha256=sha(read(C/'src1.dds')),ci_sha256=sha(read(O/'prior.dds')),immediate_prior_sha256=sha(read(O/'candidate'/f)),source_run=45530926148,CI_commit=man['asset_sha'],CI_manifest_sha256=sha(m),CI_archive_sha256=zip_info,CI_inner_DDS_exact=True,receipt_sha256=rhash,producer_sha256=rec['producer_sha256'],candidate=f,trial_sha256=sha(read(D/f)),files_readback_SHA256=len(rec['files_sha256']),audit_sha256=sha(read('audit_q054_count.py')) if P('audit_q054_count.py').is_file() else 'dry'),
 checks=dict(pillow_header_and_raw_masks_verified_all_five_DDS=True,orientation='READABLE=FLIPY(RAW)',xml_all_normalized_match_XY=True,N_cells_checked=len(uv),authoritative_HD_width=4096,stock_width_note='The two 1x JSON width metadata values are wrong; only XYWH x4 corroborates the XML, 4x and native dimensions.',original_helper_unmodified=True,official_source_mask_equals_original_minus_clean=nn(es),official_target_mask_equals_B229_minus_clean=nn(ks),rows=pairs,proof='Prior masks left intact: conditional exception is exactly new_target AND old_protected. Whole-cell donor transfer instead causes other-row bleed in #144.',naive_legacy_protected_hits=nn(p&whole),deliverable_requires_separate_approval=True,conditional_protected_hits=nn(exceptions),conditional_rgba_every_source_current_and_clean='FFFFFF00',unchanged_slipstream=nn(escape),unchanged_slipstream_coordinates=bbox(escape),unchanged_previous_599=measured,unchanged_previous_korean=nn(other),previous_edits_touched=nn(chg&other),unchanged_outside_union=nn(~union),changed_outside_union=nn(chg&~union),actual_changed_vs_immediate_prior=nn(chg),raw_english_alpha_before=nn(source),cleaned_source_alpha_after=nn(clean[screen][:,3]),K_ink_alpha=nn(target),visible_after_not_K=nn((trial[:,:,3]>0)&screen&~target),conditional_824_source_hash=digest(s[exceptions]),slipstream_excluded_original_equals_trial_hash=digest(trial[escape]),previous599_original_equals_trial_hash=digest(trial[prior]),everything_outside_union_prior_equals_trial_hash=digest(trial[~union]),witness_sha256=sha(read(Q/'witness.tsv')),verified_witnesses=1684))
assert evidence['assets']['CI_manifest_sha256']==oldc1['prior_manifest_sha256']
assert int(evidence['checks']['verified_witnesses'])==sum(map(nn,[prior,escape,exceptions]))
evidence['producer_visual_readback']={'sheets_verified':['GRAY','BLACK','WHITE'],'scales_percent':[100,75,50],'detail_percent':300,'observation':'SOURCE and PRIOR are the same English per cell. Scoped CLEAN has no visible content. Both native Korean strings and punctuation are readable at the three sampled scales. No Slipstream fragment on the red-car cell, no loss on the earlier restored top edge. This is not a gameplay or C1 verdict.'}
print(json.dumps(evidence,ensure_ascii=False,indent=2))

