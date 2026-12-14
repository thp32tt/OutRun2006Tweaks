"""Q121 native selector repair, offline and SHA-pinned. Five manually isolated text sprites.
Run: python recover_q121.py source.dds baseline.dds GLYPH_DIR NEW_OUT
No external calls, no generation, no queue or installed game writes. Requires numpy and Pillow.
"""
import argparse
import hashlib
import io
import json
import struct
from pathlib import Path

import numpy as np
import PIL
from PIL import Image, ImageDraw

SRC='f7847db97bedbe2168d545664b39eea77367a667dad6dbd95646888c241d4b3e'
BASE='aaafac5ed2fd21f19473d91b3efab1116ac710d7dff95c5d66784266609f8f92'
EXPECTED='9a1b83e90434880fbecb1312f48aae2f2aa80631c4f4271be980d460da7ea63a'
TARGET='textures/load/spr_sprani_selector_cvt_Exst/FD90AA9_1024x1024.dds'
TASK='HDAT-0d9395c161f3e898f3ea5f1b'
# Preserve the existing crosswalk owners, including explicit B rebalance rows.
# Alpha boxes are measured on the original, READABLE (FLIPY) half-open coordinates.
CELLS=[
  ('Q121_30667e7a5825aca0','A','Maximum Speed','최고 속도',
   'f33998d01c2679e8217dfd6f6e94d9dbfea51dd4f2c8b5ce0cb906e909b09176',(940,562,1370,625),12448,'black_blue_face'),
  ('Q121_24b34af9518cc1ea','A','Transmission','변속기',
   '6db21066e8e05b2deeec4f44f0107601e80ad969e08f3d20c08a40569d8684b2',(1254,780,1774,843),17858,'black_gold_face'),
  ('Q121_b0e5eeeba94ae7c8','A','For Experts','상급자용',
   '91bca0e9ec2ce3483817223b8adc72b6a84db2a10602ddfab4fce86054418583',(1804,761,2219,870),33712,'as_is'),
  ('Q121_9a62ccb58daa23ae','B','Normal difficult','보통 난이도',
   '8a8d99b5ba30a4e8abe94518841b9977a8cc780432ff414fc141572b27ca9bd1',(2613,755,3285,864),57065,'as_is'),
  ('Q121_a9fbb2d93b8b6dbd_RB_B','B','Select car setting','차량 설정 선택',
   '938a732e9d4b377315a68331b64e2d6c002a33907865732fefe0cbce0cfc21f3',(2489,1263,3394,1367),46031,'as_is')]
def require(ok,message):
    if not ok:
        raise ValueError(message)
def sha(b):
    return hashlib.sha256(b).hexdigest()
def checked(f,expected):
    b=f.read_bytes()
    require(sha(b)==expected,'SHA256 mismatch: '+f.name)
    return b
def view(b):
    require(len(b)==128+4096*4096*4 and b[:4]==b'DDS ','Not a native Q121 DDS')
    require(struct.unpack_from('<II',b,12)==(4096,4096) and struct.unpack_from('<I',b,28)==(1,),'Incorrect DDS dimensions/mips')
    require(struct.unpack_from('<8I',b,76)==(32,65,0,32,255,65280,16711680,4278190080),'Not RGBA8')
    return np.frombuffer(b,np.uint8,offset=128).reshape(4096,4096,4)[::-1]
def bounds(mask):
    y,x=mask.nonzero()
    require(len(x)>0,'Empty mask')
    return [int(x.min()),int(y.min()),int(x.max()+1),int(y.max()+1)]
def glyph(b,style,maxwidth,maxheight):
    im=Image.open(io.BytesIO(b))
    require(im.mode=='RGBA','Expected RGBA layer')
    a=np.array(im)
    keep=a[...,3]>=16
    if style in ('green_left','red_right'):
        # The two slanted PNG stickers overlap in x but form separate connected
        # components. Flood only the exact alpha>=16 masks, not a vertical cut.
        parts=Image.fromarray(keep.astype('uint8')).copy()
        ImageDraw.floodfill(parts,(376,360),2)
        ImageDraw.floodfill(parts,(1450,360),3)
        arr=np.asarray(parts)
        require(not (arr==1).any() and (arr==2).sum()==236138 and (arr==3).sum()==338121,
                'Unexpected Normal/difficult components')
        keep=arr==(2 if style=='green_left' else 3)
    elif style!='as_is':
        # The two original UI labels are pure black. Use just the already
        # painted face silhouette; their navy rim is not part of this sprite.
        if style=='black_gold_face':
            keep &= a[...,0]>=110
        elif style=='black_blue_face':
            keep &= a[...,1]>=95
        else:
            raise ValueError('Unexpected style binding')
        a[...,:3]=0
    a[~keep]=0
    crop=bounds(keep)
    x,y,X,Y=crop
    scale=min(1.,maxwidth/(X-x),maxheight/(Y-y))
    size=(round((X-x)*scale),round((Y-y)*scale))
    sticker=Image.fromarray(a[y:Y,x:X]).resize(size,Image.Resampling.LANCZOS)
    return np.asarray(sticker),crop

def run(source,prior,arts,out):
    src_bytes=checked(source,SRC)
    src=view(src_bytes)
    old_bytes=checked(prior,BASE)
    old=view(old_bytes)
    require(old_bytes[:128]==src_bytes[:128],'Header drift')
    clean=src.copy()
    result=old.copy()
    touched=np.zeros((4096,4096),bool)
    evidence=[]
    for rid,owner,en,ko,checksum,box,count,style in CELLS:
        x,y,X,Y=box
        region=src[y:Y,x:X]
        ink=region[...,3]>0
        require(bounds(ink)==[0,0,X-x,Y-y] and int(ink.sum())==count,'Wrong alpha support')
        require(np.count_nonzero(src[y-2:Y+2,x-2:X+2,3])==count,'Neighbor inside two-pixel moat')
        require(np.array_equal(region,old[y:Y,x:X]),'Prior translation overlaps held source')
        require(not touched[y:Y,x:X].any(),'Duplicate write')
        if style!='as_is':
            require((region[ink,:3]==0).all(),'Source label is not black')
        touched[y:Y,x:X]=True
        clean[y:Y,x:X][ink]=0
        require(not clean[y:Y,x:X,3].any(),'Original alpha remains')
        result[y:Y,x:X]=clean[y:Y,x:X]
        suffix='_k.png' if rid=='Q121_9a62ccb58daa23ae' else '_source_k.png'
        filename=rid.removesuffix('_RB_B')+suffix
        layer=checked(arts/filename,checksum)
        segments=[(box,style,count)]
        if rid=='Q121_9a62ccb58daa23ae':
            segments=[((2613,755,3004,864),'green_left',34882),
                      ((3008,763,3285,855),'red_right',22183)]
        placed=[]
        for (cx,cy,cX,cY),transfer,needed in segments:
            require(np.count_nonzero(src[cy:cY,cx:cX,3])==needed,'Child source mismatch')
            sticker,crop=glyph(layer,transfer,cX-cx-6,int((cY-cy)*0.95))
            h,w=sticker.shape[:2]
            l,t=(cX+cx-w)//2,(cY+cy-h)//2
            if transfer=='green_left':
                l=cX-5-w
            elif transfer=='red_right':
                l=cx+5
            require(l>cx and t>cy and l+w<cX and t+h<cY,'Unsafe layout')
            dst=result[t:t+h,l:l+w]
            require(not dst[...,3].any(),'Nonempty destination')
            mask=sticker[...,3]>0
            dst[mask]=sticker[mask]
            require(int(mask.sum())>0,'Empty lettering')
            placed.append(dict(source_child=[cx,cy,cX,cY],source_png_ink=crop,transfer=transfer,
                               placement=[l,t,l+w,t+h],new_visible=int(mask.sum())))
        evidence.append(dict(roi_id=rid,owner=owner,english=en,korean=ko,png=filename,png_sha256=checksum,
          source_readable=box,source_raw=[x,4096-Y,X,4096-y],source_visible=count,clear_moat_px=2,
          placed=placed,clean_alpha_visible=0))
    delta=np.any(result!=old,axis=-1)
    require(not delta[~touched].any(),'Changed another sprite')
    require(not np.any((clean!=src).any(axis=2)&~touched),'Changed source outside inspected text')
    packed=src_bytes[:128]+result[::-1].tobytes()
    require(np.array_equal(view(packed),result),'RAW inversion error')
    require(sha(packed)==EXPECTED,'Unexpected DDS identity; check resampler and mask versions')
    report=dict(task_id=TASK,asset_sha='c03151f87e25946f5d666214bd27a28c3acc8619',
      baseline_run_id=45530926148,asset_owner='A',target=TARGET,source_dds_sha256=SRC,baseline_dds_sha256=BASE,
      candidate_dds_sha256=sha(packed),header_unchanged=True,native_size=[4096,4096],format='RGBA8',
      orientation='FLIPY',mip_count=1,source_scope='FIVE_MANUALLY_ISOLATED_HOLD_CELLS_ONLY',
      rows=evidence,changed_from_baseline=int(delta.sum()),outside_cells=0,
      untouched_prior_painted=11,held_outside_this_trial=11,independent_qa='PENDING',
      release_approved=False,runtime_validation='UNTESTED',IGR_OPEN=['IGR-030','IGR-031','IGR-040'],
      protected_model_note='No Dino mapping asserted. No edits to badges, artwork or other text sprites.',
      numpy=np.__version__,pillow=PIL.__version__)
    out.mkdir(parents=True,exist_ok=False)
    dest=out/TARGET
    dest.parent.mkdir(parents=True)
    dest.write_bytes(packed)
    checked(dest,sha(packed))
    for name,a in [('original',src),('clean_scoped',clean),('final',result)]:
        # Native source crop containing all changed cells, in readable order.
        Image.fromarray(a[530:1400,900:3420]).save(out/(name+'_900_530.png'))
    (out/'Q121.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    return sha(packed)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('source','prior','arts','out'):
        parser.add_argument(key,type=Path)
    print(run(**vars(parser.parse_args())))
