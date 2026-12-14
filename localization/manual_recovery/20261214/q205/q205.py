"""Rebind two isolated B306 red titles to the exact #45530926148 Q205 base atlas.

All inputs pinned. No rendering, resampling, automation, live queue, or branch writes.
Coordinates are half-open READABLE FLIPY native DDS pixels, not scaled QA previews.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path

import numpy as np
from PIL import Image

BASE = Path(__file__).resolve().parent
TARGET = 'textures/load/spr_sprani_sumo_fe_cvt_Exst/ACF61D7C_1024x512.dds'
ASSET = 'c03151f87e25946f5d666214bd27a28c3acc8619'
SOURCE = '58a75fe75b5672169dcc2ed1f9993d462d80b700d4e12dad453b70f2ab701a5f'
PRIOR = '0c5f93a8e56496203157f737a272431873cea8b75786fa85e982c69e331f6a4a'
DONOR = 'd309c8b5243e901642e640eb3b9f3593e5c5b60981156ce11901f88ab8279b70'
EVIDENCE = 'af52eef4ff3d6acc4a6a5034ae36b09ecafee007a8508f7ff2fee550b00ce817'
TASK = 'd6f11bf6cefc033d808a169d8324c7c1b6d8d4e634e88e4995e176041525e8a9'
PRIOR_ID = 'Q205_0e3ad8edf0bfe64d_RB_B'
TITLES = {
    'options': ('IGR-026','옵션',(1591,1423,2316,1568),56371,18084),
    'rankings': ('IGR-027','랭킹',(33,1245,930,1388),68359,18221),
}

def require(ok, why):
    if not ok:
        raise ValueError(why)

def sha(data):
    return hashlib.sha256(data).hexdigest()

def exact(path, expected):
    data = path.read_bytes()
    require(sha(data) == expected, f'input SHA mismatch: {path.name}')
    return data

def decode(data):
    return np.frombuffer(data, offset=128, dtype=np.uint8).reshape(2048,4096,4)[::-1]

def crop(a, box):
    x,y,r,b = box
    return a[y:b,x:r]

def delta(a,b):
    return int(np.count_nonzero(np.any(a != b, axis=2)))

def extent(a, box, threshold=0):
    x,y,_,_ = box
    ys,xs = np.where(a[...,3] > threshold)
    return [int(p) for p in [x+xs.min(),y+ys.min(),x+xs.max()+1,y+ys.max()+1]]

def gray_proof(sources, out):
    folder = out/'gray'
    folder.mkdir(exist_ok=True)
    for name, (_,_,box,_,_) in TITLES.items():
        x,y,r,b = box
        w,h = r-x+24,b-y+24
        sheet = Image.new('RGB',(w,h*4),(150,150,150))
        for i,im in enumerate(sources):
            region = im.crop(box)
            sheet.paste(region, (12,h*i+12), region.getchannel('A'))
        for scale in (100,75,50):
            proof = sheet if scale==100 else sheet.resize((round(w*scale/100),round(h*4*scale/100)),Image.Resampling.LANCZOS)
            proof.save(folder/f'{name}_{scale}.png')

def build(inputs, out):
    sb = exact(inputs/'source.dds',SOURCE)
    pb = exact(inputs/'prior.dds',PRIOR)
    db = exact(inputs/'B306.dds',DONOR)
    task = json.loads(exact(inputs/'task.json',TASK))
    evidence = json.loads(exact(inputs/'B306_CONTROLLER_SELF_QA_FINAL.json',EVIDENCE))
    require(task['target']==TARGET and task['orientation']=='FLIPY' and
            task['candidate_dds_sha256']==PRIOR and task['source_dds_sha256']==SOURCE,'wrong atlas')
    require((evidence['role'],evidence['run'],evidence['queue_index'])==('B','B306',205) and
            evidence['source_sha256']==SOURCE and evidence['new_candidate_sha256']==DONOR,'donor binding')
    refs = {r['name']: r for r in evidence['direct_pixel_first_review']}
    require(len(sb)==len(pb)==len(db)==33554560 and sb[:128]==pb[:128]==db[:128],'DDS envelope')
    require(struct.unpack_from('<5I',sb,12)==(2048,4096,16384,1,1),'DDS size/mips')
    require(struct.unpack_from('<8I',sb,76)==(32,65,0,32,255,65280,16711680,4278190080),'DDS format')
    source,prior,donor = map(decode,(sb,pb,db))
    clean,final = source.copy(),prior.copy()
    allowed = np.zeros((2048,4096),bool)
    records = []
    for name,(igr,ko,box,n_src,n_ko) in TITLES.items():
        require(tuple(refs[name]['source_bbox'])==box and not crop(allowed,box).any(),'unbound or overlapping cell')
        s,p,d = (crop(a,box) for a in (source,prior,donor))
        for cell,n in ((s,n_src),(d,n_ko)):
            visible = cell[cell[...,3]>0]
            require(len(visible)==n and (visible[:,:3]==(186,0,0)).all(),'unexpected art or color')
        require(extent(s,box)==list(box) and extent(d,box)==refs[name]['new_bbox'],'ink extent')
        x,y,r,b = box
        l,t,u,v = refs[name]['new_bbox']
        require([l-x,r-u,t-y,b-v]==refs[name]['positive_margins'] and
                min(refs[name]['positive_margins'])>=6,'unsafe clearance')
        ring = source[y-5:b+5,x-5:r+5].copy()
        ring[5:-5,5:-5] = 0
        yy,xx = np.where(ring[...,3]>0)
        if name=='rankings':
            require(np.array_equal(s,p),'current RANKINGS changed, reassess')
            require(len(yy)==32 and np.all(yy+y-5==1388) and not ring[yy,xx,:3].any(),'adjacent ink')
        else:
            require(len(yy)==0 and extent(p,box,15)==[1791,1427,2115,1564],'current OPTIONS changed')
        # CLEAN proves removal of the original source ink, not removal of neighboring text.
        crop(clean,box)[s[...,3]>0] = 0
        require(not crop(clean,box)[...,3].any(),'opaque underlay')
        # Use the exact reviewed bytes including alpha-zero color padding, no recomposition.
        crop(final,box)[:] = d
        crop(allowed,box)[:] = True
        records.append(dict(name=name,igr=igr,korean=ko,source_bbox=box,source_ink=n_src,
            prior_roi_id=PRIOR_ID if name=='options' else None,prior_ink_gt15=extent(p,box,15),
            final_bbox=extent(d,box),final_ink=n_ko,final_color=[186,0,0],
            margin_lrtb=refs[name]['positive_margins'],changed_rgba_vs_prior=delta(p,d),
            changed_alpha_vs_prior=int(np.count_nonzero(p[...,3]!=d[...,3])),
            source_cell_sha256=sha(s.tobytes()),prior_cell_sha256=sha(p.tobytes()),
            clean_cell_sha256=sha(crop(clean,box).tobytes()),donor_and_final_cell_sha256=sha(d.tobytes())))
    require(not (np.any(final!=prior,axis=2)&~allowed).any(),'off-target final write')
    require(not (np.any(clean!=source,axis=2)&~allowed).any(),'off-target clean write')
    prev = {r['roi_id']:r['roi'] for r in task['painted'] if r['roi_id']!=PRIOR_ID}
    holds = {r['roi_id']:r['bbox_xyxy'] for r in task['holds']}
    require(len(prev)==15 and len(holds)==4,'prior inventory')
    protected = {**prev,**holds,'gray_rankings':[3409,1978,3779,2038],'lower_guard':[33,1388,930,1389]}
    for key,roi in protected.items():
        require(not crop(allowed,roi).any() and np.array_equal(crop(final,roi),crop(prior,roi)),key)
    stored = pb[:128]+final[::-1].tobytes()
    out.mkdir(parents=True,exist_ok=True)
    dds = out/Path(TARGET).name
    dds.write_bytes(stored)
    persisted = dds.read_bytes()
    require(persisted==stored and np.array_equal(decode(persisted),final),'readback mismatch')
    pics = {}
    for key,data in [('source',source),('clean',clean),('prior',prior),('final',decode(persisted))]:
        im = Image.fromarray(np.ascontiguousarray(data))
        pics[key] = im
        path = out/f'{key}.png'
        im.save(path)
        require(np.array_equal(np.asarray(Image.open(path)),data),'preview not native')
    gray_proof(pics.values(),out)
    report = dict(status='TEST_ONLY',target=TARGET,asset_commit=ASSET,run=45530926148,
        task_id=task['task_id'],source_sha256=SOURCE,prior_sha256=PRIOR,donor_B306_sha256=DONOR,
        donor_B306_evidence_sha256=EVIDENCE,
        donor_evidence_path='localization/graphics/role_B/20261009-B306-Q205-P0-SOURCE-BLOCK-SANS/B306_CONTROLLER_SELF_QA_FINAL.json',
        final_sha256=sha(persisted),bytes=len(persisted),header_sha256=sha(stored[:128]),
        layout='4096x2048 FLIPY RGBA32 mip1; half-open XYXY',cells=records,
        selected_area=int(allowed.sum()),protected_pixels=int((~allowed).sum()),
        changed_rgba_vs_prior=delta(final,prior),changed_rgba_outside_two_vs_prior=0,
        changed_alpha_outside_two_vs_prior=0,clean_changed_rgba_outside_two_vs_source=0,
        retained_earlier_translations=prev,unchanged_registered_holds=holds,
        preserved_neighbor_black_pixels_y1388=32,
        note='No HOLD cleared. Q205_10e5e41cecc715df is the help-line tail, not the red title. Small gray RANKINGS [3409,1978,3779,2038] remains English. No IGR-028 or variant changes.',
        proofs='Native FLIPY PNG with alpha. Gray rows: SOURCE, scoped SOURCE CLEAN, PRIOR #45530926148, FINAL.',
        png_sha256={p.relative_to(out).as_posix():sha(p.read_bytes()) for p in sorted(out.rglob('*.png'))},
        independent_review='PENDING',user_regressions='OPEN_USER_INGAME_FAIL',runtime='UNTESTED',release_approved=False)
    (out/'report.json').write_text(json.dumps(report,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
    print(dds,sha(persisted))
    print(json.dumps({k:report[k] for k in ('selected_area','protected_pixels','changed_rgba_vs_prior','changed_rgba_outside_two_vs_prior')}))

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--inputs',type=Path,default=BASE/'inputs')
    parser.add_argument('--out',type=Path,default=BASE/'candidate')
    args=parser.parse_args()
    build(args.inputs,args.out)
