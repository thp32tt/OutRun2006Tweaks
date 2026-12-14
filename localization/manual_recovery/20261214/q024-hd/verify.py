"""Q024 local-only evidence gates. PIL reads assets for verification, never writes pixels.
Compile q024_bc3.cpp locally. Then: python3 verify.py [optional candidate.dds].
"""
from pathlib import Path
import hashlib, io, json, struct, sys
from xml.etree import ElementTree
import numpy as np
from PIL import Image
from scipy import ndimage as ndi

HERE = Path(__file__).resolve().parent
INPUT = HERE.parent.parent / "kor-runtime-dec14/input"
BLOBS = {
    "hd-5ead8ed3-source.dds":"5ead8ed386e7f4b5b97b6f8b1d861e3e61a185b4",
    "stock-545bf917-source.dds":"545bf917271228efe6765fc848784a2cd2c611df",
    "B209_ALLOWED_BBOX_MASK.png":"6e630b15c7b5b46edd023fb1871eb4df846b1f8e",
    "B209_LOCALIZED_JAMO_MASK.png":"3ed16bae674bc02dc4cec20a026da04eca9ff281",
    "B209_SOURCE_AZ_MASK.png":"665bba0d44556fc3f43d789ae35ee5b719839faf",
    "B209_FINAL_READABLE.png":"61835eea19527e57e7e338cb1fe17a55994ab67c",
    "B209_JAMO_KEYCAP_REPORT.json":"ced86dda4167b5590a4fcacd47602bb9ebc34360",
    "4x_66743AA8_1024x1024_atlas.json":"c8d465b5a5abbf8e9a0dadc6b684a4c4c71ac030",
    "66743AA8_1024x1024_atlas.json":"4dce68335987d24bfab87bc30dd3b3e39d845aed",
    "info.xml":"659f7837282eb2f9dec0d37e2b756d09929b3c11",
}
SHA = lambda b: hashlib.sha256(b).hexdigest()
def check_inputs():
    for name,sha in BLOBS.items():
        b=(INPUT/name).read_bytes()
        assert hashlib.sha1(b"blob "+str(len(b)).encode()+b"\0"+b).hexdigest()==sha,name
    hd=(INPUT/"hd-5ead8ed3-source.dds").read_bytes()
    assert SHA(hd)=="7aa21de138af2d7f2aae54022a08f0aca79093a2a34a2bd74a87a442efaa60aa"
    assert len(hd)==128+(4096**2) and hd[:4]==b"DDS " and hd[84:88]==b"DXT5"
    assert struct.unpack_from("<II",hd,12)==(4096,4096) and struct.unpack_from("<I",hd,28)==(1,)
    stock=(INPUT/"stock-545bf917-source.dds").read_bytes()
    assert SHA(stock)=="8e18676ac303b07a56d81d1d21c5e025e0baf46da49b16ae9d2e411960181f73"
    ko=b"".join(p.read_bytes() for p in sorted(INPUT.glob("q024-*.part")))
    assert SHA(ko)=="c6daaf2e7aa0bb20714e257bf47b0a99e8faee3d46bd2c1382e3a92bd7da485e"
    assert stock[:128]==ko[:128] and ko[84:88]==b"DXT3"
    return hd,stock,ko

def decode(raw):
    im=Image.open(io.BytesIO(raw))
    assert im.mode=="RGBA"
    return np.array(im)[::-1]
def bbox(mask):
    y,x=np.where(mask)
    return [int(n) for n in [x.min(),y.min(),x.max()+1,y.max()+1]]
def components(mask):
    structure=np.ones((3,3),bool)
    n=ndi.label(mask,structure=structure)[1]
    holes=ndi.label(ndi.binary_fill_holes(mask)&~mask)[1]
    return [int(n),int(holes)]
def check_anchors():
    report=json.loads((INPUT/"B209_JAMO_KEYCAP_REPORT.json").read_text())
    rows=report["qa"]["rows"]
    assert len(rows)==26 and "".join(r["jamo"] for r in rows)=="ㅁㅠㅊㅇㄷㄹㅎㅗㅑㅓㅏㅣㅡㅜㅐㅔㅂㄱㄴㅅㅕㅍㅈㅌㅛㅋ"
    j1,j4=[json.loads((INPUT/(prefix+"66743AA8_1024x1024_atlas.json")).read_text()) for prefix in ("","4x_")]
    assert j1["width"]==j1["height"]==1024 and j4["width"]==j4["height"]==4096
    assert len(j1["regions"])==len(j4["regions"])==49
    uv=ElementTree.fromstring((INPUT/"info.xml").read_text()).find("ScrTbl")
    protected=np.zeros((4096,4096),dtype=np.uint8)
    atlas={}
    for n,(v,w) in enumerate(zip(j1["regions"],j4["regions"])):
        index=44+n
        assert v["name"]==w["name"]=="sprite_"+str(index)
        assert not v["rotated"] and not w["rotated"]
        assert w["rect"]==[4*q for q in v["rect"]]
        x,y,a,b=v["rect"]
        assert a==b==96
        box=[x,y,x+a,y+b]
        s=uv.find("Sprite[@Index='%s']"%index)
        assert s.get("TextureIndex")=="2"
        assert [int(s.findtext(k)) for k in ("StartX","StartY","EndX","EndY")]==box
        assert [round(4096*float(s.findtext(k))) for k in ("StartU","StartV","EndU","EndV")]==[4*q for q in box]
        sl=np.s_[4*y:4*(y+b),4*x:4*(x+a)]
        assert not protected[sl].any()
        protected[sl]=index
        atlas[v["name"]]=box
    for i,r in enumerate(rows):
        assert r["letter"]==chr(65+i) and r["sprite"]=="sprite_"+str(92-i)
        assert atlas[r["sprite"]]==r["cell_rect"]
    return rows,protected
def inputs():
    hd,stock,ko=check_inputs()
    rows,regions=check_anchors()
    orig=decode(stock);past=decode(ko);src=decode(hd)
    pre=np.array(Image.open(INPUT/"B209_FINAL_READABLE.png"))
    assert pre.shape==orig.shape
    allowed,az,jamo=[np.array(Image.open(INPUT/("B209_"+name+"_MASK.png")))>0 for name in ("ALLOWED_BBOX","SOURCE_AZ","LOCALIZED_JAMO")]
    assert np.array_equal((orig[:,:,3]>0)&allowed,az)
    assert not np.any((past[:,:,3]!=orig[:,:,3])&~allowed)
    assert not np.any((pre[:,:,3]!=orig[:,:,3])&~allowed)
    # The stored B209 readable PNG is the BC2-decompressed result. The
    # separately supplied pre-BC2 binary glyph mask is the stroke footprint.
    assert np.array_equal(pre,past)
    decoded=(pre[:,:,3]>0)&allowed
    assert int(np.count_nonzero(decoded&~jamo))==949
    assert int(np.count_nonzero(jamo&~decoded))==180
    assert np.all(ndi.distance_transform_edt(~decoded)[jamo] <= 1)
    assert np.all(ndi.distance_transform_edt(~jamo)[decoded] <= 1)
    for r in rows:
        x,y,z,t=r["cell_rect"];sl=np.s_[y:t,x:z]
        for surf,field in [(orig[:,:,3],"original_bbox"),(jamo,"localized_bbox"),(past[:,:,3],"decoded_localized_bbox")]:
            assert (np.array(bbox(surf[sl]>0))+[x,y,x,y]).tolist()==r[field],r["letter"]
        assert np.count_nonzero(allowed[sl])==(r["original_size"][0]*r["original_size"][1])
    return hd,src,rows,regions,pre,jamo
def blockmask(mask):
    return mask.reshape(1024,4,1024,4).any(axis=(1,3))
def audit(path):
    hd,src,rows,regions,pre,jamo=inputs()
    new=path.read_bytes()
    assert hd[:128]==new[:128] and len(hd)==len(new)
    clean=(path.parent/"CLEAN_Q024.dds").read_bytes()
    assert hd[:128]==clean[:128] and len(clean)==len(hd)
    plate=decode(clean)
    dst=decode(new)
    diff=np.any(src!=dst,axis=2)
    letters=regions>=67
    assert not np.any(diff&~letters)
    unassigned=int(np.count_nonzero((regions==0)&(src[:,:,3]>0)))
    assert unassigned==342
    src_ink=(src[:,:,3]>0)&letters
    assert np.array_equal(plate[:,:,:3],src[:,:,:3])
    assert not np.any(plate[:,:,3][letters])
    assert np.array_equal(plate[~letters],src[~letters])
    original_blocks=np.frombuffer(hd[128:],np.uint8).reshape(1024,1024,16)
    clean_blocks=np.frombuffer(clean[128:],np.uint8).reshape(1024,1024,16)
    erase=blockmask(src_ink[::-1])
    assert np.array_equal(original_blocks[~erase],clean_blocks[~erase])
    assert np.array_equal(original_blocks[:,:,8:],clean_blocks[:,:,8:])
    assert not np.any(clean_blocks[:,:,:8][erase])
    dst_ink=(dst[:,:,3]>0)&letters
    touched=blockmask((src_ink|dst_ink)[::-1])
    blocks=[np.frombuffer(b[128:],np.uint8).reshape(1024,1024,16) for b in (hd,new)]
    changed=np.any(blocks[0]!=blocks[1],axis=2)
    assert not (changed&~touched).any()
    outside_blocks=np.count_nonzero(changed&~blockmask(letters[::-1]))
    assert outside_blocks==0
    assert not np.any(src[:,:,3][regions==44]) and not np.any(dst[:,:,3][regions==44])
    assert np.array_equal(blocks[0][~touched],blocks[1][~touched])
    inside=(src_ink|dst_ink)
    assert not np.any(diff&~inside&(src[:,:,3]>0))
    checks=[]
    for i,r in enumerate(rows):
        x,y,z,t=r["cell_rect"]
        sl=np.s_[y*4:t*4,x*4:z*4]
        left=np.array(bbox(src_ink[sl]))+[4*x,4*y,4*x,4*y]
        right=np.array(bbox(dst_ink[sl]))+[4*x,4*y,4*x,4*y]
        margins=((right-left)*[1,1,-1,-1]).tolist()
        assert min(margins)>0,(r["letter"],margins)
        before=components(jamo[y:t,x:z])
        after=components(dst[sl][:,:,3]>=128)
        # The smoothing experiment eliminated only the preidentified
        # 1..6 px pinholes in the B209 dark rim of F, O, and Y. Account
        # for them explicitly, with no exception for letterface counters.
        m=jamo[y:t,x:z]
        counts=np.bincount(ndi.label(ndi.binary_fill_holes(m)&~m)[0].flatten())[1:]
        specks=sorted(int(v) for v in counts if v<=6)
        assert specks=={"F":[1],"O":[1]*8,"Y":[2,5,6]}.get(r["letter"],[])
        assert after==[before[0],before[1]-len(specks)],(r["letter"],before,after)
        # Independent, center-mapped projection of the historical mask.
        # No output from the native writer is used to derive the reference.
        u,v,rgt,bot=r["localized_bbox"]
        scale={"K":3.9,"P":3.925}.get(r["letter"],4.0)
        cy=2*(v+bot);cx=2*(u+rgt)
        xs=np.floor((np.arange(4*x,4*z)+.5-cx)/scale+cx/4).astype(int)
        ys=np.floor((np.arange(4*y,4*t)+.5-cy)/scale+cy/4).astype(int)
        valid=(xs[None,:]>=u)&(xs[None,:]<rgt)&(ys[:,None]>=v)&(ys[:,None]<bot)
        target=valid&jamo[ys[:,None].clip(0,1023),xs[None,:].clip(0,1023)]
        fg=dst[sl][:,:,3]>=128
        overlap=float(np.sum(fg&target)/np.sum(fg|target))
        outside=float(ndi.distance_transform_edt(~target)[dst_ink[sl]].max())
        missing=float(ndi.distance_transform_edt(~fg)[target].max())
        assert overlap>=.95 and outside<=6 and missing<=6,(r["letter"],overlap,outside,missing)
        stats=[]
        for im in (src,dst):
            pix=im[sl][:,:,:3][im[sl][:,:,3]>=224]
            dark=pix[pix[:,2]<96]
            rim=pix[(pix[:,0]>185)&(pix[:,1]>214)]
            face=pix[(pix[:,0]<170)&(pix[:,2]>236)&(pix[:,1]>92)]
            assert min(len(dark),len(rim),len(face))>60
            stats.append([np.round(np.median(x,axis=0),2).tolist() for x in (dark,rim,face)])
        checks.append(dict(scale=scale,base_microholes_before_aa=specks,mask_iou=round(overlap,6),max_outward_distance=outside,max_missing_distance=missing,key=r["letter"],jamo=r["jamo"],sprite=r["sprite"],selection=10+i,uv_cell_xyxy=[4*u for u in r["cell_rect"]],src_xyxy=left.tolist(),out_xyxy=right.tolist(),margins_ltrb=margins,components_holes=after,source_medians_dark_rim_face=stats[0],output_medians_dark_rim_face=stats[1]))
    print(json.dumps(dict(source=SHA(hd),candidate=SHA(new),clean_sha256=SHA(clean),alpha_clear_blocks=int(erase.sum()),no_release=True,format="BC3 DXT5 4096x4096 mip1",source_blobs=BLOBS,total_blocks=int(changed.size),non_target_blocks_exact=int((~touched).sum()),changed_blocks=int(changed.sum()),outside_blocks=int(outside_blocks),hd_sprite_44_alpha_before_after=[0,0],unused_alpha_pixels_preserved=unassigned,source_ink=int(src_ink.sum()),output_ink=int(dst_ink.sum()),all_49_uv_exact=True,rows=checks),ensure_ascii=False,indent=2))

if __name__=="__main__":
    if len(sys.argv)==2:audit(Path(sys.argv[1]))
    else:
        hd,src,rows,regions,pre,jamo=inputs()
        print("PASS: exact HD source+stock+prior glyphs, 49 official UV cells, 26 per-cell anchors.")

