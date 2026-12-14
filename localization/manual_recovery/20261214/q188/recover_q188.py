"""Rebind exactly two Q188 captions using the original HD DDS and its stored A/B glyphs.

Inputs must match the approved source identity and the inspected source art.
Offline. No generation, external service, queue write, or game installation.
Requires Pillow (tested 13.0.0) and numpy (tested 2.3.5). All boxes are half-open.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path

import numpy as np
import PIL
from PIL import Image

ORIGINAL="dfc72a0d66c30257066d56c2b325dca00832ceeda0d07d46443c27b396e0cb38"
PRIOR="bc48d3eee80a0b5761fd8b9389ab97688c323859706f4c4d62687412985f490a"
RECOVERED="647b1e5c2ad5ce538a202320452f3c1c802003ac262c2bafa745c8d2b77d7b53"
ASSET="c03151f87e25946f5d666214bd27a28c3acc8619"
TARGET="textures/load/spr_sprani_sumo_fe_cvt_Exst/8C259C68_512x512.dds"
TASK="HDAT-81d14ee93684d30fd7a4517b"
# Complete includes an extra leading word omitted by the old x=285 mask.
# Full source alpha, including faint glyph fringes; centering uses alpha>=16 bounds.
ROWS=(
    ("Q188_4e7272fce9dfd96b","A","88d4b541eb6f0e86cc73a237664690d06df563800a6fdecb16fd97ea04c38493",
     (6,1259,1727,1325),(7,1259,1721,1325),42404,[(31,289,2152,406)]),
    ("Q188_90461d9c57f8e527","B","a6b12149e9f796dd57bc777d6f7461066a30919d511c2511af72e9d5874c6758",
     (4,1901,1720,1969),(4,1903,1714,1969),40621,[(47,164,1780,373),(32,376,2142,582)]),
)
TEXT_BANDS=((1099,1165),(1259,1325),(1417,1488),(1582,1649),(1742,1809),(1901,1969))

def require(cond,msg):
    if not cond:
        raise ValueError(msg)

def sha(data):
    return hashlib.sha256(data).hexdigest()

def checked(path,expected):
    data=path.read_bytes()
    require(sha(data)==expected,"SHA256 mismatch: "+path.name)
    return data

def atlas(b):
    require(len(b)==128+2048*2048*4 and b[:4]==b'DDS ',"Invalid DDS")
    require(struct.unpack_from("<II",b,12)==(2048,2048) and struct.unpack_from("<I",b,28)==(1,),"Invalid dimensions or mips")
    require(struct.unpack_from("<8I",b,76)==(32,65,0,32,255,65280,16711680,4278190080),"Not RGBA8")
    return np.frombuffer(b,np.uint8,offset=128).reshape(2048,2048,4)[::-1]

def bounds(mask):
    y,x=np.nonzero(mask)
    require(len(y),"Empty text")
    return [int(x.min()),int(y.min()),int(x.max()+1),int(y.max()+1)]

def split_glyphs(b,boxes,unit):
    import io
    im=Image.open(io.BytesIO(b))
    require(im.mode=="RGBA" and im.size==(2172,724),"Unexpected glyph canvas")
    m=np.array(im)
    keep=m[:,:,3]>=16
    unassigned=keep.copy()
    pieces=[]
    heights=[y1-y0 for x0,y0,x1,y1 in boxes]
    for x0,y0,x1,y1 in boxes:
        mask=keep[y0:y1,x0:x1]
        require(bounds(mask)==[0,0,x1-x0,y1-y0],"Incorrect line bounds")
        unassigned[y0:y1,x0:x1]=False
        chunk=m[y0:y1,x0:x1].copy()
        chunk[~mask]=0
        # One scale for both rows; never stretch to the source sentence width.
        scale=min(1.0,unit/max(heights))
        size=tuple(round(dim*scale) for dim in (x1-x0,y1-y0))
        pieces.append(np.array(Image.fromarray(chunk).resize(size,Image.Resampling.LANCZOS)))
    require(not unassigned.any(),"Unassigned Korean strokes")
    return pieces

def recover(source,baseline,glyphs,out):
    original=checked(source,ORIGINAL)
    old=checked(baseline,PRIOR)
    src=atlas(original)
    prev=atlas(old)
    require(old[:128]==original[:128],"Header drift")
    # This text-only texture has exactly six non-overlapping monochrome alpha rows.
    # Never clear an entire bounding box or reuse this assumption on other DDS files.
    ink=src[:,:,3]>0
    require(np.all(src[ink,:3]==[63,71,74]),"Unexpected nontext color")
    ys=np.flatnonzero(np.diff(np.r_[0,ink.any(axis=1).astype(int),0])).reshape(-1,2)
    require(ys.tolist()==[list(x) for x in TEXT_BANDS],"Unexpected nontext alpha")
    clean=src.copy()
    clean[ink]=0
    require(not clean[:,:,3].any(),"CLEAN failed")
    final=prev.copy()
    touched=np.zeros(ink.shape,bool)
    info=[]
    for rid,role,psha,cell,reading,count,boxes in ROWS:
        png=checked(glyphs/(rid+"_source_k.png"),psha)
        x,y,X,Y=cell
        x0,y0,x1,y1=reading
        require(int(ink[y:Y].sum())==count,"Source ink mismatch")
        for threshold,bb in [(1,cell),(16,reading)]:
            got=bounds(src[y:Y,:,3]>=threshold)
            got[1]+=y
            got[3]+=y
            require(got==list(bb),"Source cell not exact")
        touched[y:Y,x:X]=True
        final[y:Y,x:X]=clean[y:Y,x:X]
        pieces=split_glyphs(png,boxes,int((y1-y0)*0.95))
        gap=18
        width=sum(p.shape[1] for p in pieces)+gap*(len(pieces)-1)
        left=(x0+x1-width)//2
        placed=[]
        for p in pieces:
            h,w=p.shape[:2]
            top=(y0+y1-h)//2
            require(x0<left and left+w<x1 and y0<top and top+h<y1,"Unsafe output extent")
            dst=final[top:top+h,left:left+w]
            require(not dst[:,:,3].any(),"Collision")
            visible=p[:,:,3]!=0
            dst[visible]=p[visible]
            placed.append([left,top,left+w,top+h])
            left+=w+gap
        band=final[y:Y,:,3]
        yy=np.where((band>=128).any(axis=1))[0]
        require(len(yy)>=54 and np.all(np.diff(yy)==1),"Caption is not one line")
        info.append(dict(roi_id=rid,owner=role,png_sha256=psha,source_alpha_bbox_READABLE=list(cell),
            source_alpha_bbox_RAW=[x,2048-Y,X,2048-y],removed_source_pixels=count,source_png_segments=boxes,
            final_segments=placed,final_line_count=1,protected_changes=0))
    delta=np.any(final!=prev,axis=-1)
    require(not delta[~touched].any(),"Changed another cell")
    require(not final[1259:1325,:285,3].any(),"English prefix remains")
    packed=original[:128]+final[::-1].tobytes()
    require(np.array_equal(atlas(packed),final),"Native FLIPY readback failed")
    require(sha(packed)==RECOVERED,"Unexpected output identity; check resampler version")
    report=dict(task_id=TASK,asset_sha=ASSET,baseline_run_id=45530926148,target=TARGET,source_dds_sha256=ORIGINAL,
        baseline_dds_sha256=PRIOR,candidate_dds_sha256=sha(packed),native_size=[2048,2048],orientation="FLIPY",
        format="RGBA8",mip_count=1,header_unchanged=True,unchanged_other_rows=4,changed_from_baseline=int(delta.sum()),
        changed_outside_recovered_cells=0,old_complete_prefix_alpha_ge_16=int((prev[1259:1325,:285,3]>=16).sum()),
        new_complete_prefix_alpha_nonzero=int((final[1259:1325,:285,3]>0).sum()),rows=info,
        release_approved=False,runtime_validation="UNTESTED",independent_qa="PENDING",producer_validation="TWO_CELLS_ONLY",
        pillow=PIL.__version__,numpy=np.__version__)
    out.mkdir(exist_ok=False,parents=True)
    target=out/TARGET
    target.parent.mkdir(parents=True)
    target.write_bytes(packed)
    checked(target,sha(packed))
    for label,a in [('original',src),('clean',clean),('final',final)]:
        Image.fromarray(a).save(out/(label+'.png'))
    (out/"Q188.json").write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    return sha(packed)

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    for key in ['source','baseline','glyphs','out']:
        ap.add_argument(key,type=Path)
    args=ap.parse_args()
    print(recover(args.source,args.baseline,args.glyphs,args.out))
