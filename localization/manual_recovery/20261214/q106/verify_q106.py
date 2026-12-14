#!/usr/bin/env python3
"""Independent, read-only native RGBA proof for Q106 (no image editing)."""
import io,sys,hashlib,struct,json
from pathlib import Path
from PIL import Image
import numpy as np
from scipy.ndimage import label, find_objects, binary_dilation

def sha(b): return hashlib.sha256(b).hexdigest()
def count(a): return int(np.count_nonzero(a))
def neq(a,b): return (a!=b).any(axis=2)
def area(x,y,X,Y):
    a=np.zeros((1024,2048),bool); a[y:Y,x:X]=True;return a
def box(a):
    ys,xs=np.nonzero(a)
    assert len(xs)
    return [int(xs.min()),int(ys.min()),int(xs.max()+1),int(ys.max()+1)]
def rgba(p): return np.asarray(Image.open(p).convert('RGBA'))
def dds(p):
    b=Path(p).read_bytes()
    assert len(b)==8388736 and b[:4]==b'DDS ' and struct.unpack_from('<5I',b,12)==(1024,2048,8192,1,1)
    assert struct.unpack_from('<8I',b,76)==(32,65,0,32,255,65280,16711680,4278190080)
    im=rgba(io.BytesIO(b))
    assert im.shape==(1024,2048,4) and im.tobytes()==b[128:]
    return b,im[::-1]
def run(fn,check_files=True):
    sr,s=dds('Q106-source.dds');pr,p=dds('Q106-prior.dds');fr,f=dds(fn)
    assert sha(sr)=='4e486f35ca8982266f7f52e4d45aca20a12a2a4fe2a62fee9083db72c7454f9b'
    assert sha(pr)=='41e3dc40ca98b8733eb9f550bf6e9433ac778d47df7fef745edeeb9b074d8fff'
    assert sr[:128]==fr[:128]==pr[:128]
    a=s[:,:,3]; comps,n=label(a>0,np.ones((3,3),bool))
    def comp_at_box(b):
        k=[i+1 for i,(r,c) in enumerate(find_objects(comps)) if [c.start,r.start,c.stop,r.stop]==b]
        assert len(k)==1
        return comps==k[0]
    title=comp_at_box([3,92,439,196]);logo=comp_at_box([438,104,845,192]);lever=comp_at_box([259,315,443,535])
    assert [count(x) for x in (title,logo,lever)]==[33900,31491,18869]
    def complete_in(rect):
        ids=np.unique(comps[rect & (a>0)]); result=np.isin(comps,ids)
        assert not np.any(result&~rect)
        return result
    black=complete_in(area(0,206,560,302)); white=complete_in(area(574,208,1128,294))
    assert count(black)==count(white)==17858
    assert np.array_equal(np.roll(black,569,axis=1),white)
    assert np.array_equal(a[black],a[white])
    assert (s[black,:3]==0).all() and (s[white,:3]==255).all()
    one=area(947,116,1294,193); two=area(1134,198,1832,318)
    assert not np.any(neq(p,s)&~(one|two))
    approved=(one|two)&(a>0)
    new_english=title|black|white
    legacy=np.asarray(Image.open('legacy/788CE557_SOURCE_TEXT_MASK.png'))!=0
    lclean=rgba('legacy/788CE557_CLEAN_PLATE.png')
    assert np.array_equal(legacy,neq(lclean,s))
    old_risk=legacy&~(new_english|approved)
    assert [count(old_risk&v) for v in (logo,lever)]+[count(old_risk)]==[153,65,218]
    assert not np.any((approved|new_english)&~legacy)
    assert np.all(lclean[new_english|approved]==0)
    assert count(new_english)==69616
    assert count(approved)==46016
    newboxes=[[3,92,439,196],[22,220,542,283],[591,220,1111,283]]
    allowed=np.logical_or.reduce([area(*b) for b in newboxes])&~logo
    assert not np.any(neq(f,p)&~allowed),'visible or hidden RGBA leak outside allowed source cells'
    assert not np.any(neq(f,s)&(logo|lever|old_risk)),'protected logo or lever changed'
    assert not np.any(neq(f,p)&(one|two)),'pre-existing repair regressed'
    assert not np.any(neq(f,s)&area(0,306,2048,1024)),'vehicle/icon area changed'
    regions=[]
    for name,r,srcmask in zip(('For Experts','Transmission: black','Transmission: white'),newboxes,(title,black,white)):
        z=area(*r)&~logo
        old=s[:,:,3]*z;new=f[:,:,3]*z
        assert not np.array_equal(old,new),name+' still contains the English original'
        rect=box(new>0);left,top,right,bottom=rect
        assert left>r[0] and top>r[1] and right<r[2] and bottom<r[3]
        assert right-left<=int(.95*(r[2]-r[0])) and bottom-top<=int(.95*(r[3]-r[1]))
        assert count(new>128)>1200
        assert not np.any((new>0)&binary_dilation((a>0)&~srcmask,structure=np.ones((5,5),bool)))
        regions.append(dict(physical=name,native_source_box=r,source_pixels=count(srcmask),native_new_box=rect,coverage_pixels=count(new>0),changed_pixels=count(neq(f,p)&z)))
    assert np.array_equal(f[220:283,22:542,3],f[220:283,591:1111,3])
    for x,clr in ((22,0),(591,255)):
        q=f[220:283,x:x+520];assert np.all(q[q[:,:,3]>0,:3]==clr)
    previous_fringe=[]
    for r,d in ((one,[1002,128,1240,185]),(two,[1262,215,1703,301])):
        q=f[r&~area(*d),3];assert q.max()<=15
        previous_fringe.append([count(q),int(q.max())])
    if check_files:
        parent=Path(fn).parent
        clean=rgba(parent/'CLEAN.png'); layer=rgba(parent/'ADDED_LAYER.png')
        assert not np.any(neq(clean,s)&~(new_english|approved))
        assert not np.any(clean[new_english|approved])
        assert np.array_equal(neq(clean,s),new_english|approved)
        assert not np.any(layer[~allowed])
        assert not np.any(layer[(a>0)&~new_english])
        assert np.array_equal(f[(layer[:,:,3]>0)],layer[(layer[:,:,3]>0)])
        assert not np.any(f[new_english&(layer[:,:,3]==0)])
        assert not np.any(neq(f,p)&~(new_english|(layer[:,:,3]>0)))
        assert np.array_equal(rgba(parent/'READABLE.png'),f)
        assert np.array_equal(rgba(parent/'RAW.png'),f[::-1])
        assert np.array_equal(np.asarray(Image.open(parent/'SOURCE_MASK.png'))>0,new_english|approved)
        assert np.array_equal(np.asarray(Image.open(parent/'PROTECTED.png'))>0,(a>0)&~(new_english|approved))
    return dict(sha256=sha(fr),source_sha256=sha(sr),previous_dds_sha256=sha(pr),raw_redecode_rgba_exact=True,header_exact=True,header_sha256=sha(sr[:128]),native_dimensions=[2048,1024],format='RGBA8',mips=1,readable_transform='FLIPY',new_source_mask_pixels=count(new_english),full_clean_removed_pixels=count(new_english|approved),additional_changed_rgba_pixels=count(neq(f,p)),total_changed_rgba_pixels=count(neq(f,s)),new_changes_outside_owned_footprints=0,prior_painted_changes=0,logo_checked_pixels=count(logo),gear_lever_checked_pixels=count(lever),protected_changes=0,corrupt_legacy_mask_excluded={'logo':153,'gear_lever':65},dual_mask_dx_px=569,dual_mask_alpha_equal=True,original_covered_weak_fringe_pixels_and_max_alpha=previous_fringe,physical=regions)
if __name__=='__main__':
    print(json.dumps(run(sys.argv[1],len(sys.argv)<3),indent=2))

