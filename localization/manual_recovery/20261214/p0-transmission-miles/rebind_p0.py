"""Offline exact-source Korean glyph rebind for Q137 or Q060. No fonts, synthesis, or queue writes.
All boxes are native half-open FLIPY. Persist only original header + uncompressed native rows.
"""
import argparse, hashlib, json, struct
from pathlib import Path
import numpy as np
from PIL import Image

ASSET='c03151f87e25946f5d666214bd27a28c3acc8619'
SPECS={
  "137": {
    "index": 84,
    "run": "B320",
    "igs": [
      "IGR-005",
      "IGR-041"
    ],
    "task_id": "HDAT-637d1e1ea1af93aa3cc53d43",
    "target": "textures/load/spr_sprani_sumo_fe_cvt_Exst/30CF0D_512x256.dds",
    "shape": [
      2048,
      1024
    ],
    "fmt": "BGRA",
    "head": "532576d0ccd0d1eb3392c6754f1d13cf0afb4d34d02dd4fd9e1c14c2c4ea0a0f",
    "source": "11c90e063e83e485d15da16a157a7da7f4c99144b0ee9004205ef4ee724d21cc",
    "prior": "cfcbc9a158bd0bddd45570e11f2640735b784d4e480037aa97360bf9a5944744",
    "donor": "cdd4a34879b7dce582db643c8e4f9494ef8cb19d533634aef23eb4ecfd186a92",
    "files": {
      "task.json": "bd3786ad04ac4afb1b719a912e665c1f78ea15a58944d009605e42acceb77a4b",
      "b137.json": "62726856489de5ecd87ae6db49c83c8ab58085252fcd997303d428acd2a4c6b2",
      "c137.json": "e49bb9fa868f200866f3d57012ad35f9e5ea39709819abf06225ad9f2aa05077",
      "pinned_clean.png": "b128a8fd82f3ccae6300511c22e63bf40e2938e114b8417aada19bbd49bc9098"
    },
    "cells": [
      [
        "select_transmission",
        [
          5,
          67,
          867,
          130
        ],
        [
          168,
          71,
          704,
          126
        ],
        55,
        29383,
        14813,
        255
      ],
      [
        "transmission_small",
        [
          1288,
          96,
          1569,
          128
        ],
        [
          1340,
          99,
          1516,
          125
        ],
        26,
        5472,
        2471,
        170
      ],
      [
        "manual_small",
        [
          14,
          148,
          339,
          210
        ],
        [
          74,
          152,
          279,
          206
        ],
        54,
        10860,
        5621,
        170
      ],
      [
        "automatic_small",
        [
          822,
          147,
          1269,
          210
        ],
        [
          982,
          151,
          1216,
          212
        ],
        54,
        14742,
        7262,
        170
      ],
      [
        "manual_large",
        [
          17,
          235,
          397,
          306
        ],
        [
          74,
          239,
          324,
          311
        ],
        65,
        14200,
        8829,
        255
      ],
      [
        "automatic_large",
        [
          895,
          233,
          1411,
          306
        ],
        [
          1136,
          237,
          1528,
          310
        ],
        65,
        19308,
        13201,
        255
      ]
    ],
    "alphas": [
      "1809aad91b48c9c1000341f6e54c037d20dbaf7e625d65fb2e9c479375920005",
      "93e15d13b031ff8d819accaaaddfabc0735255d95c262a1919d3501c545f2198",
      "68f950281d091dbfcf0df5a19ad091f4eac0f9ec29e7affd6ab3aaac4ed97526",
      "cb3c343ae9300aad4a7a7d25d4706d6f1db863a6bd7bf4536c9dfb1165072918",
      "77d11c30aaecfc0360fa8182654f3d512ecd2a2b8e6620c98693c1ef3e0300bd",
      "9e5c54164cf69c5bfd74a28452c4f13299427c9129834b7487a5bbf285a3b10b"
    ],
    "notes": "Six physical text rows. Four overlapping OCR HOLD records; Q137_49a7ab972b3d9fc7_RB_B is a substring of the SELECT TRANSMISSION header, not another independent title. Previous TRANSMISSION small replaced to restore gray-alpha hierarchy. No queue changes."
  },
  "060": {
    "index": 34,
    "run": "B332R",
    "igs": [
      "IGR-044"
    ],
    "task_id": "HDAT-3538a060cb430602653449ec",
    "target": "textures/load/spr_sprani_game_cvt_Exst/A064FDFC_1024x512.dds",
    "shape": [
      4096,
      2048
    ],
    "fmt": "RGBA",
    "head": "8879e51b5ae7689d58b86a80001060eda7286fbfde07a03702b2f4cfa128df57",
    "source": "6a33c7307e33337af085f0fffea081de8659ed1806f4ef4d2a8809d4120cadbc",
    "prior": "becdd4760dfbcdbe3f0a8e6d1414449c7bd27753df78549ec4b8a99ec364ca78",
    "donor": "d81d0d144f2c4b8192021f9e0b49c7ad44f753da68d6f5dd66f18fe907d06b01",
    "files": {
      "task.json": "12e0426694f154dbfef50f888363a4aa664ebec197d8dad928249fb03e4cd861",
      "b060.json": "a2853cfc3c647bb149c9c56137d83039b58d4a34927ebdec7a3e020ad9acd883",
      "c060.json": "f393b748cf0d5ec2fa84f7eae67696543db115b37d61527dab4eb78541dc69ad",
      "p060.json": "ab5c6791a45d64bf648f6d64b99c89d42b8dd65d58964a528e481aae42e1fccf",
      "r060.json": "cda44c7ed371c12cc3ca2c6ff2cb4a4e52582670df39304167354a45490a2343",
      "g060.json": "26f3d64c10626551dcd5507f638e698c5ff5948db3a2154dfe3ace62e7a2ac70",
      "pinned_clean.png": "eaf4089fc460d648e479023be8e1bc268a6b8feb69406ba07e148f164f222198",
      "protected.png": "e63ebf4d5e8cba46db153bc21577e520c43d10021675c8b178311539c5c8f941",
      "removal.png": "50e12fa7c7f18926611a0b8570995dbd55a7a55d637a879caf0299ab70023168",
      "edit.png": "5937cd57f30e444fbf5238a71a91215a3ee2c949c363c1df92d3205842c01ca4"
    },
    "cells": [
      [
        "outrun_miles",
        [
          2081,
          239,
          2793,
          332
        ],
        [
          2133,
          235,
          2807,
          332
        ],
        87,
        57095,
        47843,
        255
      ]
    ],
    "alphas": [
      "57292af09c9b2de304c20b331b0eaaf92010863da5031e174036f782818d981b"
    ],
    "notes": "One physical gold header only: Q060_c8f5068ad89a5b9c. Orange BEST TIME and all remaining atlas pixels, including prior DUMPED!, must stay byte-identical to run 45530926148. No queue changes."
  }
}
PROVENANCE={
  "b137": "localization/graphics/role_B/20261009-B320-Q137-P0-SMALL-MODE-HIERARCHY/B320_CONTROLLER_SELF_QA_FINAL.json",
  "c137": "localization/graphics/role_C/20261012-C2-Q137-P0-SIX-REGION-FIRST-INDEPENDENT/C2_Q137_P0_SIX_REGION_INDEPENDENT_QA.json",
  "b060": "localization/graphics/role_B/20261009-B332-Q060-ORANGE-PROTECTED-SIBLING-RESTORE/B332R_CONTROLLER_SELF_QA_FINAL.json",
  "c060": "localization/graphics/role_B/20261009-B335-Q060-SOURCE-PLATE-P1-GUARD/B335_CONTROLLER_P1_VISUAL_QA.json",
  "g060": "localization/graphics/role_B/20261009-B335-Q060-SOURCE-PLATE-P1-GUARD/B335_P1_MACHINE_GUARD.json",
  "p060": "localization/graphics/role_B/20261009-B335-Q060-SOURCE-PLATE-P1-GUARD/B335_P1_PLATE_MANIFEST.json",
  "r060": "localization/graphics/role_B/20261009-B335-Q060-SOURCE-PLATE-P1-GUARD/recipe.json"
}

def must(condition, label):
    if not condition: raise ValueError(label)
def sha(raw):return hashlib.sha256(raw).hexdigest()
def digest(arr):return sha(arr.tobytes())
def load(path,expected):
    raw=path.read_bytes()
    must(sha(raw)==expected,'wrong input: '+path.name)
    return raw
def rect(a,box):
    x,y,r,b=box
    return a[y:b,x:r]
def extent(mask):
    ys,xs=np.nonzero(mask)
    return [int(z) for z in (xs.min(),ys.min(),xs.max()+1,ys.max()+1)]
def count(a):return int(np.count_nonzero(a))
def diff(a,b):return np.any(a!=b,axis=2)
def area_weights(n,m):
    # Source texel i covers [i*m, (i+1)*m), destination j [j*n,(j+1)*n).
    a=np.arange(n,dtype=np.int64)[None,:]*m
    b=np.arange(m,dtype=np.int64)[:,None]*n
    w=np.maximum(0,np.minimum(a+m,b+n)-np.maximum(a,b))
    must((w.sum(axis=1)==n).all(),'resampling kernel')
    return w
def fit(u,height):
    h,w=u.shape[:2]
    must(0<height<=h,'never upscale')
    if h==height:return u.copy()
    width=(w*height+h//2)//h
    x,y=area_weights(w,width),area_weights(h,height)
    # Exact integer area downsampling of premultiplied donor ink, without edge ringing.
    a=u[...,3].astype(np.int64)
    denominator=y@a@x.T
    result=np.zeros((height,width,4),np.uint8)
    result[...,3]=(denominator+h*w//2)//(h*w)
    for chan in range(3):
        premul=y@(u[...,chan]*a)@x.T
        result[...,chan]=(premul+denominator//2)//np.maximum(denominator,1)
    return result
def make(key,folder):
    spec=SPECS[key]; src=folder/'inputs';out=folder/'candidate'
    values={k:load(src/k,v) for k,v in spec['files'].items()}
    task=json.loads(values['task.json'])
    must((task['task_id'],task['target'],task['source_dds_sha256'],task['candidate_dds_sha256'])==
         (spec['task_id'],spec['target'],spec['source'],spec['prior']),'task binding')
    sb,pb,db=[load(src/(k+'.dds'),spec[k]) for k in ('source','prior','donor')]
    W,H=spec['shape']
    must(sb[:128]==pb[:128]==db[:128] and sha(sb[:128])==spec['head'],'header')
    must(len(sb)==len(pb)==len(db)==128+W*H*4,'length')
    def decode(data):
        return np.frombuffer(data,np.uint8,offset=128).reshape(H,W,4)[::-1]
    def rgba(a):
        return np.ascontiguousarray(a if spec['fmt']=='RGBA' else a[:,:,[2,1,0,3]])
    s,p,d=map(decode,(sb,pb,db))
    old_changed=diff(s,p)
    donor_changed=diff(s,d)
    hist=np.asarray(Image.open(src/'pinned_clean.png').convert('RGBA'))
    facts={}
    if key=='137':
        b=json.loads(values['b137.json']);c=json.loads(values['c137.json'])
        must(b['after_candidate_sha256']==spec['donor']==c['candidate']['sha256'],'B320 provenance')
        catalog={item['id']:item for item in c['observed_glyphs']}
        hist=hist[:,:,[2,1,0,3]]
        must(count(diff(hist,s))==107239 and count(diff(hist,d))==106016,'B320 input plate')
        facts['old_panel_damage_px']=count(donor_changed[312:])
        must(facts['old_panel_damage_px']==2516 and not old_changed[312:].any(),'B320 panel defect not reproduced')
        must(not s[306:312,:,3].any(),'original 6-row transparent moat')
        guards={'carbon_panel_AT_badge_and_entire_lower_atlas':[0,312,2048,1024],
                'double_chevron':[1778,50,2048,200]}
    else:
        b=json.loads(values['b060.json']);c=json.loads(values['c060.json'])
        must(b['material_sha256']==spec['donor']==c['persisted_current_sha256'],'B332R provenance')
        catalog={'outrun_miles':dict(en='OUTRUN MILES:',ko='아웃런 마일:',saved_changed_bbox=b['new_letter_bbox'])}
        hist=hist[::-1]
        E,P,R=[np.asarray(Image.open(src/(q+'.png')).convert('L'))[::-1]>0 for q in ('edit','protected','removal')]
        must(np.array_equal(R,E&~P) and count(P)==17879 and not hist[...,3][R].any(),'B335 provenance')
        must(not diff(s,hist)[P].any() and not donor_changed[P].any(),'B335 protected')
        must(not s[332:340,2081:2860,3].any(),'original 8-row transparent moat')
        bad=R[340:]&(s[340:,:,3]>0)&(d[340:,:,3]==0)
        facts['legacy_mask_lower_source_ink_removed_px']=count(bad)
        must(count(bad)==278,'B335 boundary defect not reproduced')
        guards={'BEST_TIME_whole_band':[2000,332,3072,500],'prior_DUMPED':[2527,1237,3621,1532]}
    allowed=np.zeros((H,W),bool)
    clean=s.copy();final=p.copy()
    records=[]
    for (name,original,donor,h,n0,n1,peak),alpha_pin in zip(spec['cells'],spec['alphas'],strict=True):
        entry=catalog[name]
        must(donor==entry['saved_changed_bbox'],'wrong donor geometry')
        x,y,r,b=original
        raw=rect(s,original)
        alpha=raw[...,3]
        must(digest(alpha)==alpha_pin and count(alpha)==n0,'source alpha pin')
        must(extent(alpha>0)==[0,0,r-x,b-y] and int(alpha.max())==peak,'not tight')
        must(count(s[y-3:b+3,x-3:r+3,3])==n0,'not isolated')
        must(not rect(allowed,original).any(),'overlap')
        rect(allowed,original)[:]=True
        glyph=rect(d,donor)
        must(count(glyph[...,3])==n1 and int(glyph[...,3].max())==peak,'donor ink')
        must(not rect(hist,donor)[...,3].any(),'donor has non-text underlay')
        scaled=fit(glyph,h);hh,ww=scaled.shape[:2]
        l=x+(r-x-ww)//2;t=y+(b-y-hh)//2
        dest=[l,t,l+ww,t+hh]
        margins=[l-x,t-y,r-l-ww,b-t-hh]
        must(min(margins)>=3,'out of cell')
        # Remove only actual original alpha. Never copy historical plate rectangles.
        rect(clean,original)[alpha>0]=0
        rect(final,original)[:]=rect(clean,original)
        coverage=scaled[...,3]>0
        rect(final,dest)[coverage]=scaled[coverage]
        must(not rect(clean,original)[...,3].any(),'clean underlay')
        must(extent(rect(final,original)[...,3]>0)==[l-x,t-y,l+ww-x,t+hh-y],'ink extent')
        dx,dy,dr,dbb=donor
        over=n1-count(d[max(y,dy):min(b,dbb),max(x,dx):min(r,dr),3])
        records.append(dict(id=name,en=entry['en'],ko=entry['ko'],source_bbox=original,
            source_alpha_sha256=alpha_pin,source_ink_count=n0,source_rgba_sha256=digest(rgba(raw)),
            donor_bbox=donor,donor_ink_count=n1,donor_rgba_sha256=digest(rgba(glyph)),
            donor_ink_outside_true_source_box=over,final_ink_outside_true_source_box=0,
            final_bbox=dest,margins_ltrb=margins,final_ink_count=count(coverage),alpha_peak=peak,
            final_rgba_sha256=digest(rgba(rect(final,original)))))
    edits=diff(final,p);ink=(s[...,3]>0)|(p[...,3]>0)|(final[...,3]>0)
    must(not (edits&~allowed).any() and not (edits&~ink).any(),'out-of-scope mutation')
    must(not (diff(clean,s)&~allowed).any(),'bad clean')
    source_guard=~allowed
    if key=='137':
        must(not (old_changed&source_guard).any() and not (diff(s,final)&source_guard).any(),'protected Q137')
        must(count(donor_changed&source_guard)==16155,'B320 drift changed')
        must(count((s[:312,:,3]>0)&~allowed[:312])==1656,'arrow coverage')
    else:
        must(not old_changed[allowed].any() and not edits[P].any(),'Q060 old changes overlap')
        must(not diff(final,s)[332:500,2000:3072].any(),'BEST TIME collateral')
        must(not (edits&~R).any(),'outside legacy allowable mask')
    proof={}
    for name,box in guards.items():
        before=rect(p,box);after=rect(final,box)
        must(np.array_equal(before,after),name)
        proof[name]=dict(box=box,pixels=int(before.shape[0]*before.shape[1]),visible=count(before[...,3]),
                         prior_and_final_rgba_sha256=digest(rgba(before)),changed_vs_prior=0,
                         changed_vs_source=count(diff(after,rect(s,box))))
    raw=sb[:128]+final[::-1].tobytes()
    out.mkdir(parents=True,exist_ok=True)
    dds=out/Path(task['target']).name
    dds.write_bytes(raw)
    actual=dds.read_bytes()
    must(actual==raw and np.array_equal(decode(actual),final),'storage')
    masks=out/'masks'; masks.mkdir(exist_ok=True)
    for label,mat in [('restrictions',allowed.astype(np.uint8)*255),('changes',edits.astype(np.uint8)*255),
                      ('source_alpha',np.where(allowed,s[...,3],0)),('final_alpha',np.where(allowed,final[...,3],0))]:
        Image.fromarray(mat).save(masks/(label+'.png'))
    gray=out/'gray';gray.mkdir(exist_ok=True)
    boxes=({'transmission':[0,44,1872,333]} if key=='137' else {'miles':[2000,197,3072,495]})
    for label,arr in [('source',s),('prior',p),('clean',clean),('final',decode(actual))]:
        Image.fromarray(rgba(arr)).save(out/(label+'.png'))
    for name,box in boxes.items():
        x,y,r,b=box;w=r-x;h=b-y
        sheet=Image.new('RGB',(w,4*h),(95,99,105))
        for j,arr in enumerate((s,clean,p,decode(actual))):
            tile=Image.fromarray(rgba(rect(arr,box)))
            sheet.paste(tile,(0,j*h),tile.getchannel('A'))
        for scale in (100,75,50):
            scaled=sheet if scale==100 else sheet.resize((round(w*scale/100),round(h*4*scale/100)),Image.Resampling.LANCZOS)
            scaled.save(gray/(name+'_'+str(scale)+'.png'))
    report=dict(status='TEST_ONLY',asset_commit=ASSET,archive_run=45530926148,orientation='FLIPY half-open XYXY',
        key=key,input_spec=spec,repository_proofs={k:v for k,v in PROVENANCE.items() if k[1:]==key},
        output_sha256=sha(actual),bytes=len(raw),header_preserved=True,format=spec['fmt']+'32 mip1',
        algorithm='No new glyphs. Isolated existing transparent Korean glyph coverage only; downscale where needed by exact integer premultiplied area, nearest aspect ratio width. Center inside actual source ink with >=3 px edges.',
        cells=records,guards=proof,diagnostics=facts,scoped_area=count(allowed),protected_area=count(~allowed),
        changed_vs_prior=count(edits),changed_outside_vs_prior=0,changed_alpha_outside_vs_prior=0,
        changed_outside_vs_source=count(old_changed&~allowed),clean_outside_vs_source=0,
        archive_hold_ids=[r['roi_id'] for r in task['holds']],queue_updated=False,
        PNG_rows='GRAY top to bottom: original, scoped source clean, previous run, new stored DDS',
        files={p.relative_to(out).as_posix():sha(p.read_bytes()) for p in sorted(out.rglob('*.png'))},
        runtime='UNTESTED',user_retest='OPEN',release_approved=False)
    (out/'report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(dds,sha(actual),'protected',count(~allowed),'changed',count(edits),facts)
    print([(m['id'],m['final_bbox'],m['margins_ltrb']) for m in records])
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('key',choices=['060','137'])
    p.add_argument('folder',type=Path)
    args=p.parse_args()
    make(args.key,args.folder)

