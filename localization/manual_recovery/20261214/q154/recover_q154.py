"""TEST_ONLY Q154 rebind. No network, new lettering, browser, queue edits, or executable changes.
CLI inputs: source, earlier exact test DDS, existing B PNG directory and B225 report.
Only replaces alpha-proven, isolated ink cells and restores unrelated material byte-for-byte.
"""
import argparse, hashlib, io, json, struct
from pathlib import Path
import numpy as np
from PIL import Image, __version__ as pillow
from scipy.ndimage import label

TARGET='textures/load/spr_sprani_sumo_fe_cvt_Exst/4D38BBB0_1024x256.dds'
ASSET='c03151f87e25946f5d666214bd27a28c3acc8619'
SOURCE='15a10e6b44ca5f1267fdf24eebbe902bb18a77b3903896370e183fea8a401bcf'
PREVIOUS='437606a56dc83aa534fa06eec9baef74c8144687af0c6a0ed9ce0617ec009cf8'
B225='af9a3190edde05c76e9f95e3d4b3906a5625c0731f38cfe6ed243aab4b20c226'
# Legacy ownership evidence: localization/graphics/role_B/20261007-B-MANUALQA225-4D38BBB0.
PRESERVE={'multiplayer_red':('Q154_063fc310b20287c3',(15,203,1235,347)),
          'single_player_gray':('Q154_7c6a5c11159f61fa',(1610,286,2197,350))}
PATCH={
 'multiplayer_gray':('Q154_fec84edfb3865d45','MULTIPLAYER','멀티플레이',(2566,952,3086,1014),17402,'dac69e96f87f46bc3b284f12b548e7a0be1547c5dfbc560c6fedd77f9520dc21'),
 'create_new_license':('Q154_e8a897312260427b','CREATE NEW LICENSE','새 라이선스 만들기',(13,548,1954,696),142103,'43174ad2a5caacf901c428ddc71de70367b7c203ab4f0f7393b18b672ed333db'),
 'select_license':('Q154_c77364034f64bc4e','SELECT LICENSE','라이선스 선택',(2007,541,3468,689),105320,'9018d8721a549e0b1bc8443f78add99f1bb2f2df4c23e76f617883f528e80381')}
def require(ok,detail):
    if not ok: raise ValueError(detail)
def sha(b): return hashlib.sha256(b).hexdigest()
def exact(path,want):
    data=path.read_bytes()
    require(sha(data)==want,'identity mismatch '+path.name)
    return data
def rect(a,box):
    x,y,r,b=box
    return a[y:b,x:r]
def bits(a): return sha(a.tobytes(order='C'))
def changed(a,b): return int(np.count_nonzero(np.any(a!=b,axis=2)))
def decode(data): return np.frombuffer(data,offset=128,dtype=np.uint8).reshape((1024,4096,4))[::-1]
def ink(source,box):
    x,y,r,b=box
    guard=source[y-3:b+3,x-3:r+3,3].copy()
    guard[3:-3,3:-3]=0
    require(not guard.any(),'source touches another sprite')
    mask=rect(source,box)[...,3]>0
    require(all(edge.any() for edge in (mask[0],mask[-1],mask[:,0],mask[:,-1])),'source not tight')
    return mask
def convert(source_path,previous_path,inputs,b225,out,expanded=False):
    sb=exact(source_path,SOURCE);pb=exact(previous_path,PREVIOUS)
    names=json.loads(exact(b225,B225))
    require(names['source_sha256']==SOURCE and names['asset']==TARGET,'B225 wrong atlas')
    rows={r['key']:r for r in names['rows']}
    require(pb[:128]==sb[:128] and len(sb)==len(pb)==16777344,'wrong container')
    require(struct.unpack_from('<5I',sb,12)==(1024,4096,16384,1,1),'not 4096x1024 mip1')
    require(struct.unpack_from('<8I',sb,76)==(32,65,0,32,255,65280,16711680,4278190080),'not RGBA32')
    src=decode(sb);prior=decode(pb)
    # Restore the complete atlas from the exact original; import just the two approved-to-retain regions.
    final=src.copy();clean=src.copy();allowed=np.zeros(src.shape[:2],bool)
    old=np.any(prior!=src,axis=2)
    damaged=(2376,840,3086,1024);car=(2376,840,2560,1024);photo=(0,704,2560,1024)
    rect(old,damaged)[:]=False
    require(changed(rect(src,car),rect(prior,car))==32736,'unknown prior damage')
    require((rect(src,photo)[...,3]==255).all() and not src[840:,2560:2566,3].any(),'photo or transparent separation changed')
    kept=[]
    for key,(tid,box) in PRESERVE.items():
        require(tuple(rows[key]['source_bbox'])==box,'retained geometry')
        m=ink(src,box)
        rect(clean,box)[m]=0
        rect(final,box)[:]=rect(prior,box)
        rect(allowed,box)[:]=True;rect(old,box)[:]=False
        kept.append(dict(roi_id=tid,bbox=box,prior_rgba_sha256=bits(rect(prior,box)),final_rgba_sha256=bits(rect(final,box)),changed_vs_prior=changed(rect(prior,box),rect(final,box))))
    require(not old.any(),'prior damage outside known regions')
    results=[]
    for key,(tid,en,ko,box,count,pngsha) in PATCH.items():
        if not expanded and key!='multiplayer_gray':continue
        row=rows[key]
        require(tuple(row['source_bbox'])==box and en==row['source'] and ko==row['korean'],'owner/word mismatch')
        require(not rect(allowed,box).any(),'overlap')
        x,y,r,b=box
        mask=ink(src,box)
        components=label(mask,structure=np.ones((3,3),np.uint8))[1]
        require(int(mask.sum())==count,'source alpha area')
        if key=='multiplayer_gray':require(components==10,'unexpected text components')
        # Zero only positively identified nonzero-alpha English ink. No rectangular fill.
        rect(clean,box)[mask]=0;rect(final,box)[mask]=0
        require(not rect(clean,box)[...,3].any(),'English left on clean')
        raw=exact(inputs/(tid+'_source_k.png'),pngsha)
        art=Image.open(io.BytesIO(raw))
        require(art.mode=='RGBA' and art.size==(2172,724),'not the B master')
        content=art.getchannel('A').point(lambda v:255 if v>8 else 0).getbbox()
        crop=art.crop(content)
        scale=min(1,((r-x)*95//100)/crop.width,((b-y)*95//100)/crop.height)
        w,h=round(crop.width*scale),round(crop.height*scale)
        require(0<w<=(r-x)*95//100 and 0<h<=(b-y)*95//100,'95% native gate')
        # A single uniform downscale on existing transparent lettering only.
        letter=np.asarray(crop.resize((w,h),Image.Resampling.LANCZOS))
        left,top=(x+r-w)//2,(y+b-h)//2
        target=(left,top,left+w,top+h)
        alpha=letter[...,3]>0
        require(not rect(final,target)[...,3].any(),'protected content at destination')
        rect(final,target)[alpha]=letter[alpha]
        rect(allowed,box)[mask]=True;rect(allowed,target)[alpha]=True
        expected=np.zeros((b-y,r-x,4),dtype=np.uint8)
        rect(expected,(left-x,top-y,left-x+w,top-y+h))[alpha]=letter[alpha]
        require(np.array_equal(rect(final,box)[...,:][mask],expected[mask]),'English ink not fully replaced')
        require(np.array_equal(rect(final,target)[alpha],letter[alpha]),'Korean sprite mismatch')
        require(int(np.count_nonzero(rect(final,box)[...,3]))==int(alpha.sum()),'non-Korean content in clean cell')
        results.append(dict(roi_id=tid,english=en,korean=ko,source_bbox=box,source_rgba_sha256=bits(rect(src,box)),source_ink_count=count,source_8_connected_components=components,transparent_guard_px=3,clean_nonzero_alpha=int(np.count_nonzero(rect(clean,box)[...,3])),source_mask_sha256=bits(mask.astype(np.uint8)),b_png_sha256=pngsha,b_crop_alpha_gt8=content,fit=target,fit_wh=[w,h],korean_ink_count=int(alpha.sum()),final_rgba_sha256=bits(rect(final,box))))
    require(np.array_equal(rect(src,photo),rect(final,photo)),'photo damage')
    require(not np.any(np.any(src!=final,axis=2) & ~allowed),'changed outside ownership')
    payload=sb[:128]+final[::-1].tobytes()
    out.mkdir(parents=True,exist_ok=True)
    dest=out/Path(TARGET).name
    outputs={dest:payload}
    for name,array in [('source',src),('clean',clean),('final',final)]:
        buf=io.BytesIO()
        Image.fromarray(array).save(buf,'PNG',compress_level=3)
        outputs[out/(name+'.png')]=buf.getvalue()
    info=dict(schema='q154-rebind-test-only-v1',target=TARGET,task_id='HDAT-e34182bd4129a3d9e67e831d',
              asset_sha=ASSET,source_dds_sha256=SOURCE,prior_dds_sha256=PREVIOUS,prior_run=45530926148,
              b225_sha256=B225,final_dds_sha256=sha(payload),header_sha256=sha(sb[:128]),byte_count=len(payload),format='RGBA32',mips=1,native_size=[4096,1024],orientation='FLIPY',
              mode='expanded' if expanded else 'base',pillow=pillow,car_before_damaged_pixels=changed(rect(src,car),rect(prior,car)),
              car_after_damaged_pixels=changed(rect(src,car),rect(final,car)),car_bbox=car,car_rgba_sha256=bits(rect(final,car)),
              full_photo_bbox=photo,full_photo_rgba_sha256=bits(rect(final,photo)),photo_changed_pixels=changed(rect(src,photo),rect(final,photo)),
              changed_vs_prior=changed(final,prior),changed_vs_source=changed(final,src),
              source_outside_owned_changes=int((np.any(src!=final,axis=2)&~allowed).sum()),preserved=kept,rebound=results,
              outstanding_registered_holds=[] if expanded else [PATCH['create_new_license'][0],PATCH['select_license'][0]],
              untouched_unregistered_english=['SINGLE PLAYER (red)','DEFAULT LICENSE','SHOWROOM'],registered_roi=5,
              output_sha256={p.name:sha(raw) for p,raw in outputs.items()},independent_qa='PENDING',runtime_validation='UNTESTED',release_approved=False)
    outputs[out/'report.json']=(json.dumps(info,ensure_ascii=False,indent=2)+'\n').encode()
    for path,raw in outputs.items():
        if path.exists():require(path.read_bytes()==raw,'use fresh output dir')
    for path,raw in outputs.items():
        if not path.exists():
            with path.open('xb') as f:f.write(raw)
        require(path.read_bytes()==raw,'readback failed')
    require(np.array_equal(decode(dest.read_bytes()),final),'raw DDS readback')
    return info
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for field in ('source','prior','inputs','b225','out'):p.add_argument('--'+field,type=Path,required=True)
    p.add_argument('--expanded',action='store_true')
    args=p.parse_args()
    print(json.dumps(convert(args.source,args.prior,args.inputs,args.b225,args.out,args.expanded),ensure_ascii=False,indent=2))
