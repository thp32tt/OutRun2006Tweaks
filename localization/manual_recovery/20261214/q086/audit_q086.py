"""Read-only Q086 pixel and UV audit; python audit_q086.py > evidence.json.
Pillow independently decodes source, prior and saved texture. No image or DDS writes.
"""
import hashlib,json,math,struct,zipfile,io
from pathlib import Path
import numpy as np
from PIL import Image
from scipy.ndimage import label,find_objects
H=W=4096
p=Path(__file__).resolve().parent
q=p/'candidate/qa'
inputs=p/'inputs'
def sha(blob):return hashlib.sha256(blob).hexdigest()
def reader(path):
 with Image.open(path) as im:return np.asarray(im.convert('RGBA'))
def ns(a):return int(np.count_nonzero(a))
def bounds(m,x=0,y=0):
 v,u=np.where(m)
 return [int(u.min())+x,int(v.min())+y,int(u.max()+1)+x,int(v.max()+1)+y]
task=json.loads((inputs/'task.json').read_text())
archive=zipfile.ZipFile(p.parent/'C1/repair.zip')
manifest=archive.read('qa_report.json')
assert sha(manifest)=='73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977'
assert json.loads(manifest)['tasks'][36]==task
assert manifest==zipfile.ZipFile(p.parent/'C1/vision.zip').read('manifest.json')
S=inputs/'source.dds';P=inputs/'prior.dds';F=p/'candidate'/task['target']
raw,old,fin=S.read_bytes(),P.read_bytes(),F.read_bytes()
z=archive.read('OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip')
assert sha(z)=='35cd337ddc3ae08dbe67d5e981ebedb7151804e2b74e5cb0985847633606d94e'
assert zipfile.ZipFile(io.BytesIO(z)).read(task['target'])==old
del z
assert sha(raw)==task['source_dds_sha256']=='9caaf9d94bb853f8cc00faad6bf03fb6460e893a726c5e200fe4a7826768f3bf'
assert sha(old)==task['candidate_dds_sha256']=='6e9604ad888be525d3aed2a83c22eda75e498168a9b624c560f5bc6e5a9ab9e7'
assert sha(fin)=='7a8b6657ab2200a96c24d272b6e22f5a6b767244da836e1080d9137e3794534c'
assert raw[:128]==fin[:128]==old[:128] and len(raw)==len(old)==len(fin)==128+W*H
assert struct.unpack_from('<II',fin,12)==(H,W) and struct.unpack_from('<I',fin,28)[0]==1 and fin[84:88]==b'DXT5'
files=json.loads((inputs/'source_refs.json').read_text())
for f in files:
 data=(inputs/f['name']).read_bytes()
 assert len(data)==f['length'] and hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()==f['blob']
 f['sha256']=sha(data)
s=reader(S)[::-1];base=reader(P)[::-1];f=reader(F)[::-1]
c=reader(q/'CLEAN.png');ideal=reader(q/'BRUSH.png');qa=reader(q/'READABLE.png')
assert np.array_equal(reader(q/'SOURCE.png'),s[896:1280]) and np.array_equal(reader(q/'PRIOR.png'),base[896:1280])
assert np.array_equal(qa,f[896:1280]) and np.array_equal(reader(q/'RAW.png'),f[896:1280][::-1])
M=json.loads((inputs/'B139_C598_REPORT.json').read_text())
assert M['source_provenance']['source_sha256']==sha(raw)
B={v['region_idx']:v for v in M['elements']}
sm=np.asarray(Image.open(inputs/'B139_SOURCE_TEXT_MASK.png'))>0
pro=np.asarray(Image.open(inputs/'B139_PROTECTED_MASK.png'))>0
bm=np.asarray(Image.open(inputs/'B139_ALLOWED_EXACT_BBOX_MASK.png'))>0
bplate=reader(inputs/'B139_CLEAN_PLATE.png')
A=np.zeros((H,W),bool);src_support=np.zeros_like(A)
anchors={40:[(24,1156,1207,0,'T'),(895,1140,1215,0,'기')],43:[(2613,1164,1230,0,'H'),(2919,1170,1206,0,'트')],
         46:[(2481,1000,1066,1,'1'),(2813,1006,1062,1,'1')],47:[(3601,997,1063,0,'R'),(3855,1004,1036,1,'킹')]}
def lean(roi,num,idx,l,t):
 m=(roi[:,:,:2].min(axis=2)>145)&(roi[:,:,3]>127);k,n=label(m,np.ones((3,3)))
 ax,y0,y1,right,glyph=anchors[num][idx]
 j=next(j for j,v in enumerate(find_objects(k),1) if v[1].start+l==ax)
 y=np.arange(y0,y1);x=[int(np.flatnonzero(k[v-t]==j)[-right])+l for v in y];fit=np.polyfit(y,x,1)
 res=float(max(abs(x-np.polyval(fit,y))))
 assert fit[0]<0 and res<3
 return dict(glyph=glyph,rows=len(y),first_xy=[x[0],y0],last_xy=[x[-1],y1-1],top_right_lean=round(float(-fit[0]),6),degrees_from_vertical=round(math.degrees(math.atan(-fit[0])),3),max_residual_px=round(res,4))
cells=[];disjoint=0
for num in [40,43,46,47]:
 el=B[num];cx,cy,cw,ch=el['cell'];u=np.s_[cy:cy+ch,cx:cx+cw]
 alpha=s[u][:,:,3];ll,n=label(alpha>0,np.ones((3,3)))
 labels=[j for j in range(1,n+1) if np.any(alpha[ll==j]>=16)]
 owned=np.isin(ll,labels);fringe=(alpha>0)&~owned
 assert not np.any(owned&~sm[u])
 if num==46:
  assert ns(fringe)==96 and ns(fringe&sm[u])==32 and int(alpha[fringe].max())==2
  assert np.array_equal(f[u][fringe],s[u][fringe])
 else:assert ns(fringe)==0
 disjoint+=ns(fringe)
 l,t,r,b=bounds(owned,cx,cy)
 i=np.s_[t:b,l:r];v=np.s_[t-896:b-896,l:r]
 assert not np.any(A[i]);A[i]=True;src_support[u]|=owned
 assert not np.any(pro[i]) and bm[i].all() and np.array_equal(s[i],base[i])
 assert not np.any(c[v][:,:,3]) and np.array_equal(c[v],bplate[i])
 assert np.array_equal(f[i][:,:,3]>0,ideal[v][:,:,3]>0)
 vis=f[i][:,:,3]>0;bb=bounds(vis,l,t);margins=[bb[0]-l,bb[1]-t,r-bb[2],b-bb[3]]
 assert min(margins)>=3
 assert np.array_equal(sm[i],s[i][:,:,3]>0)
 cells.append(dict(uv_index=num,source=el['source'],korean=el['korean'],cell_xywh=el['cell'],original_effect=[l,t,r,b],
  ink_count=ns(owned),original_alpha_clusters=len(labels),saved_bbox=bb,saved_alpha_positive=ns(vis),margins_ltrb=margins,
  source_lean=lean(s[i],num,0,l,t),saved_lean=lean(f[i],num,1,l,t),disjoint_samples_unchanged=ns(fringe)))
prior_changed=np.any(s!=base,axis=2);delta=np.any(f!=base,axis=2);adelta=f[:,:,3]!=base[:,:,3]
assert not np.any(delta&~A) and not np.any(adelta&~A)
assert not np.any(delta&pro) and not np.any(A&prior_changed)
assert not np.any(delta&prior_changed)
assert np.array_equal(c[~A[896:1280]],base[896:1280][~A[896:1280]])
core=A[896:1280]&(ideal[:,:,3]>=16)
diff=np.abs(qa.astype(np.int16)-ideal.astype(np.int16))
peak_a=int(diff[A[896:1280],3].max());peak_rgb=int(diff[core,:3].max())
assert peak_a<=40 and peak_rgb<=64
def bam(a):return a[::-1].reshape(H//4,4,W//4,4).transpose(0,2,1,3).reshape(-1,16)
def blocks(b):return np.frombuffer(b,np.uint8,offset=128).reshape(-1,16)
ar=bam(A);inks=bam(src_support)
source,prev,final=blocks(raw),blocks(old),blocks(fin)
changed=np.any(prev!=final,axis=1);orig=np.any(source!=prev,axis=1)
assert not np.any(changed&orig)
inside=ar.all(axis=1);outside=~ar.any(axis=1);partial=(~inside&~outside)&changed
assert not np.any(changed&outside)
assert np.array_equal(prev[partial,:2],final[partial,:2]) and np.array_equal(prev[partial,8:],final[partial,8:])
aidx=lambda b,i:(int.from_bytes(b[2:8],'little')>>3*i)&7
count=0
for n in np.flatnonzero(partial):
 for j in range(16):
  if aidx(prev[n],j)!=aidx(final[n],j):
   assert ar[n,j] and inks[n,j]
   count+=1
assert count==439
assert ns(changed)==17057 and ns(orig)==11844 and ns(partial)==96
assert ns(src_support)==211147 and ns(A)==352582 and ns(delta)==259801 
both=reader(inputs/'Q086_11895901f9313213_source_k.png')[:,:,3]>=16
assert not np.any(both[:,1530:1557])
assert ns(both[:,:1530])==286982 and ns(both[:,1557:])==121482
# One isolated pixel alpha=18 belongs to the left crop; it never reached saved glyph support.
ghost=reader(inputs/'Q086_11895901f9313213_source_k.png')[272,465]
assert ghost.tolist()==[56,56,56,18] and both[271:274,464:467].sum()==1
for cell in cells:
 l,t,r,b=cell['original_effect']
 labels,n=label(f[t:b,l:r,3]>0,np.ones((3,3)))
 assert n=={40:4,43:3,46:2,47:1}[cell['uv_index']]
 assert np.min(np.bincount(labels.ravel())[1:])>=8000
 cell['saved_word_groups']=n
evidence={
 'result':'Q086_TEST_ONLY_PRODUCER_STATIC_AND_SEPARATE_DECODER_CHECK','runtime_validation':'UNTESTED','C3':'NOT_RUN','release_approved':False,
 'base_commit':'c03151f87e25946f5d666214bd27a28c3acc8619','run':45530926148,'manifest_sha256':sha(manifest),
 'prior_sha256':sha(old),'saved_sha256':sha(fin),'target':task['target'],'file_size':len(fin),
 'format':'DXT5 4096x4096 mip1 FLIPY 128-byte header exact','reported_priority':'PJR-022 P0; manifest priority 1',
 'prior_painted':12,'prior_held':13,'current_scope_only':3,'untouched_holds':10,'separate_uv_count':4,
 'three_roi_ids':['Q086_deaf9fd898e08025','Q086_b992fc73b6a3bc92','Q086_11895901f9313213'],
 'shared_png_zero_alpha16_split_columns':[1530,1557],'shared_png_alpha16_left_right':[286982,121482],'donor_left_singleton_alpha18_xy':[465,272],'saved_detached_fragments':0,'uv_verification':cells,
 'physical_layout_note':'#46 and #47 remain centered per individual historical UV cells. Actual in-game relative spacing requires a new game test.',
 'delta':dict(changed_rgba=ns(delta),changed_alpha=ns(adelta),source_ink_owned=ns(src_support),disjoint_weak_samples_preserved=disjoint,
   original_changed_pixels_preserved=ns(prior_changed),prior_changed_blocks_preserved=ns(orig),changed_blocks=ns(changed),unchanged_blocks=ns(~changed),
   changed_partial_blocks=ns(partial),boundary_interior_alpha_index_changes=count,
   protected_outside=ns(~A),changed_outside=0,alpha_changed_outside=0,source_ink_in_clean=0,unexpected_saved_alpha_support=0,
   saved_alpha_error_max=peak_a,saved_alpha16_core_channel_error_max=peak_rgb),
 'text_length_difference_ignored':True,'whole_sentence_width_ratio':'diagnostic_only',
 'per_glyph_size_and_readability':'PASS_PRODUCER_VISUAL_100_75_50','source_bbox_containment':'PASS',
 'producer_visual':'15코스 연속 / 랭킹; 각 골별 최고 기록; 하트 어택 모드. No clipping. White and black backgrounds, gray native/75/50 inspected. Test only.',
 'not_modified':'Other 10 HOLD rows, including white and gold treatments of OutRun MODE. No previous C3 approval inherited.',
 'source_refs':files,'files_sha256':{str(fp.relative_to(p)):sha(fp.read_bytes()) for fp in [p/'restore_q086.cjs',p/'audit_q086.py',p/'candidate/receipt.json',*sorted(q.glob('*.png'))]}}
print(json.dumps(evidence,indent=2,ensure_ascii=False))

