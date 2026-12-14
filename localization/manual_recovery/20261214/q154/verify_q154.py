"""Local-only verification on caller-supplied test files, without modifying game files."""
from pathlib import Path
from hashlib import sha256
import argparse, tempfile, json
import numpy as np
from PIL import Image

HASHES={
 'base':'541ae046ab004dd652a630490cca3eeccb3fbe1ffea2dd752c604eb3b112653c',
 'expanded':'b1228584751e6668caba74df87feee11309ab3a1270528651e82e08b32d33fdd'}
D='4D38BBB0_1024x256.dds'
EXPECTED_HEADER='361af3a53b61fab028fd24678aa02b87401e3a8ec3bea17399f32e280e93ddcf'
PRESERVE=[(15,203,1235,347),(1610,286,2197,350)]
LOWER=(2566,952,3086,1014)
EXTRA=[(13,548,1954,696),(2007,541,3468,689)]
def need(check,message):
    if not check:raise ValueError(message)
def rgba(p,want):
    raw=p.read_bytes()
    need(sha256(raw).hexdigest()==want,p.name+' bytes changed')
    need(sha256(raw[:128]).hexdigest()==EXPECTED_HEADER,'header changed')
    return np.frombuffer(raw,dtype=np.uint8,offset=128).reshape((1024,4096,4))[::-1]
def gap(a,b,boxes):
    mask=np.any(a!=b,axis=2)
    for x,y,r,b in boxes:
        need(mask[y:b,x:r].any(),'expected delta missing')
        mask[y:b,x:r]=False
    need(not mask.any(),'outside-ROI changes')
def check(source,prior,base,expanded):
    src=rgba(source,'15a10e6b44ca5f1267fdf24eebbe902bb18a77b3903896370e183fea8a401bcf')
    prev=rgba(prior,'437606a56dc83aa534fa06eec9baef74c8144687af0c6a0ed9ce0617ec009cf8')
    old=int(np.any(src[840:,2376:2560]!=prev[840:,2376:2560],axis=2).sum())
    need(old==32736,'not the affected prior')
    a=rgba(base/D,HASHES['base']);b=rgba(expanded/D,HASHES['expanded'])
    gap(prev,a,[(2376,840,3086,1024)])
    gap(a,b,EXTRA)
    for key,data,path,extras in [('base',a,base,[]),('expanded',b,expanded,EXTRA)]:
        boxes=PRESERVE+[LOWER]+extras
        gap(src,data,boxes)
        need(np.array_equal(data[704:,:2560],src[704:,:2560]),'vehicle region changed')
        expect=src.copy()
        for x,y,r,t in boxes:
            cell=expect[y:t,x:r]
            cell[cell[...,3]>0]=0
            yy,xx=np.where(data[y:t,x:r,3]>15)
            need(0<xx.size and int(np.ptp(xx))+1<=(r-x)*95//100 and int(np.ptp(yy))+1<=(t-y)*95//100,'95% cap')
        for name,arr in [('source',src),('clean',expect),('final',data)]:
            with Image.open(path/(name+'.png')) as image:need(image.mode=='RGBA' and np.array_equal(arr,np.array(image)),name+' preview mismatches')
        print(key,HASHES[key], 'car: 32736 -> 0; checks passed')
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('source','prior','base','expanded'):parser.add_argument('--'+name,type=Path,required=True)
    check(**vars(parser.parse_args()))
