"""Q119 read-only audit: recompute all observations from disk with Pillow and numpy.
This helper does not write any image or DDS. Usage: python audit_q119.py > evidence.json
"""
import hashlib,json,math,struct,zipfile
from pathlib import Path
import numpy as np
from PIL import Image
from scipy.ndimage import label,find_objects
H,W=256,2048
p=Path(__file__).resolve().parent
q=p/'candidate/qa'
inputs=p/'inputs'
def sha(blob):return hashlib.sha256(blob).hexdigest()
def reader(path):
 with Image.open(path) as im:
  assert im.size==(W,H)
  return np.asarray(im.convert('RGBA'))
task=json.loads((inputs/'task.json').read_text())
manifest=zipfile.ZipFile(p.parent/'C1/repair.zip').read('qa_report.json')
assert sha(manifest)=='73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977'
assert json.loads(manifest)['tasks'][43]==task
assert manifest==zipfile.ZipFile(p.parent/'C1/vision.zip').read('manifest.json')
S=inputs/'source.dds';F=p/'candidate'/task['target']
raw,fin=S.read_bytes(),F.read_bytes()
assert sha(raw)==task['source_dds_sha256']==task['candidate_dds_sha256']=='2336da3c2d08d1bfb99e3a8612a3fe7d39f9c852d7da433204c8d4a19b49c552'
assert sha(fin)=='6515ad27129a488ba54499e729c3e2967d4b179b2a9ba4934e6e8a99b70d86d3'
assert raw[:128]==fin[:128] and len(raw)==len(fin)==128+W*H
assert struct.unpack_from('<II',fin,12)==(H,W) and struct.unpack_from('<I',fin,28)[0]==1 and fin[84:88]==b'DXT5'
files=json.loads((inputs/'source_refs.json').read_text())
for f in files:
 data=(inputs/f['name']).read_bytes()
 assert len(data)==f['length'] and hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()==f['blob']
 f['sha256']=sha(data)
assert all(task[k] for k in ['retained_baseline','source_unchanged'])
s=reader(S)[::-1];f=reader(F)[::-1];c=reader(q/'CLEAN.png');ideal=reader(q/'BRUSH.png')
assert np.array_equal(reader(q/'SOURCE.png'),s)
assert np.array_equal(reader(q/'READABLE.png'),f) and np.array_equal(reader(q/'RAW.png'),f[::-1])
assert np.array_equal(reader(inputs/'A192R_SOURCE_READABLE.png'),s)
assert np.array_equal(reader(inputs/'A192R_CLEAN_PLATE.png'),c)
assert np.array_equal(reader(inputs/'A192R_SOURCE_TEXT_MASK.png')[:,:,0]>0,s[:,:,3]>0)
a=np.zeros((H,W),bool);a[54:200,390:1632]=1
ar=a[::-1].reshape(H//4,4,W//4,4).transpose(0,2,1,3).reshape(-1,16)
assert not c[:,:,3].any() and not c[a].any()
assert np.array_equal(s[~a],c[~a]) and np.array_equal(s[~a],f[~a])
assert not np.any(s[~a,3]) and not np.any(f[~a,3])
def blocks(b):return np.frombuffer(b,np.uint8,offset=128).reshape(-1,16)
source,final=blocks(raw),blocks(fin)
inside=ar.all(axis=1);outside=~ar.any(axis=1);partial=~inside&~outside
assert np.array_equal(source[outside],final[outside])
assert np.array_equal(source[partial,:2],final[partial,:2]) and np.array_equal(source[partial,8:],final[partial,8:])
ai=lambda b:(int.from_bytes(b[2:8],'little')>>3*i)&7
changed=0
for n in np.flatnonzero(partial):
 for i in range(16):
  if ai(source[n])!=ai(final[n]):assert ar[n,i];changed+=1
assert changed==716
assert np.array_equal(ideal[:,:,3]>0,f[:,:,3]>0)
d=np.abs(f.astype(int)-ideal.astype(int));core=ideal[:,:,3]>=16
peak_a=int(d[:,:,3].max());peak_rgb=int(d[core,:3].max())
assert peak_a<=40 and peak_rgb<=64
def bbox(mask):
 y,x=np.where(mask);return [int(x.min()),int(y.min()),int(x.max()+1),int(y.max()+1)]
def ns(m):return int(m.sum())
def features(im,groups):
 r,g,b,a=im.transpose(2,0,1);white=(im[:,:,:3].min(axis=2)>=215)&(a>=16)
 active=a>0;l,t,rr,bb=bbox(active);cl=white.sum(axis=0)
 body,num=label((r>150)&(g>40)&(b<110)&(a>=180),np.ones((3,3)))
 word_ink,words=label((a>=16)&(b<165),np.ones((3,3)))
 assert words==3
 boxes=find_objects(body)
 anchors=[]
 for name,left,top,stop,edge in groups:
  i=next(j+1 for j,k in enumerate(boxes) if k[1].start==left)
  y=np.arange(top,stop)
  x=[int(np.flatnonzero(body[j]==i)[0 if edge=='left' else -1]) for j in y]
  fit=np.polyfit(y,x,1);res=float(max(abs(x-np.polyval(fit,y))))
  assert fit[0]<0 and res<1
  anchors.append(dict(glyph=name,edge=edge,first_xy=[x[0],top],last_xy=[x[-1],stop-1],rows=stop-top,top_right_lean=round(float(-fit[0]),5),angle_from_vertical_deg=round(math.degrees(math.atan(-fit[0])),3),peak_residual_px=round(res,3)))
 return dict(alpha_positive=ns(active),bbox_alpha_positive=[l,t,rr,bb],bbox_alpha16=bbox(a>=16),opaque=ns(a==255),near_white_alpha16=ns(white),
  bright_count_first_ten_columns=cl[l:l+10].tolist(),physical_word_clusters=words,orange_connected_components=num,
  word_boxes=[bbox(word_ink==w) for w in range(1,words+1)],anchors=anchors)
src=features(s,[('T',412,102,163,'left'),('i',474,106,173,'right')])
ko=features(f,[('타',645,90,161,'left'),('임',839,81,126,'right'),('어',902,83,169,'right'),('택',1065,82,134,'right'),('모',1137,85,127,'left'),('드',1270,84,133,'left')])
assert src['bbox_alpha_positive']==[390,54,1632,200] and ko['bbox_alpha_positive']==[624,57,1398,196]
assert src['near_white_alpha16']==38689 and ko['near_white_alpha16']==23219 and ko['orange_connected_components']==12
evidence={
 'result':'Q119_TEST_ONLY_PRODUCER_STATIC_AND_SEPARATE_DECODER_CHECK','runtime_validation':'UNTESTED','C3':'NOT_RUN','release_approved':False,
 'source_refs':files,'base_commit':'c03151f87e25946f5d666214bd27a28c3acc8619','baseline_run':45530926148,'baseline_manifest_sha256':sha(manifest),
 'prior_sha256':sha(raw),'saved_sha256':sha(fin),'target':task['target'],'file_size':len(fin),'physical_label_count':1,'duplicate_records':task['holds'],
 'format':'DXT5 FLIPY 2048x256 mip1 exact 128-byte header','source':src,'saved':ko,'margin_ltrb':[234,3,234,4],
 'delta':dict(changed_rgba=ns(np.any(f!=s,axis=2)),changed_alpha=ns(f[:,:,3]!=s[:,:,3]),
   full_blocks=ns(inside),partial_blocks=ns(partial),unchanged_outside_blocks=ns(outside),actual_partial_index_changes=changed,
   protected_unchanged=ns(~a),changed_outside=0,alpha_changed_outside=0,source_ink_in_clean=0,unexpected_saved_alpha_support=0,
   saved_alpha_error_max=peak_a,saved_alpha16_core_channel_error_max=peak_rgb),
 'text_length_difference_ignored':True,'whole_sentence_width_ratio':'diagnostic_only',
 'per_glyph_size_and_readability':'PASS_PRODUCER_VISUAL_100_75_50','source_bbox_containment':'PASS',
 'producer_visual':'타임 어택 모드; 6 Hangul blocks in 3 words; readable/RAW checked, no clipping; test only.',
 'files_sha256':{str(fp.relative_to(p)):sha(fp.read_bytes()) for fp in [p/'restore_q119.cjs',p/'audit_q119.py',p/'candidate/receipt.json',*sorted(q.glob('*.png'))]}}
print(json.dumps(evidence,indent=2,ensure_ascii=False))

