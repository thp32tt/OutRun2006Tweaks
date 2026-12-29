"""Stage a SOURCE-IDENTIFIED CI RUNTIME PAIR ONLY. Not a game or release packager."""
import argparse, hashlib, json, re, struct
from pathlib import Path

def verify(name, b, sha):
    assert re.fullmatch(r'[0-9a-f]{40}',sha), 'full commit required'
    if len(b)<512 or b[:2]!=b'MZ':raise ValueError(f'{name}: not PE')
    off=struct.unpack_from('<I',b,0x3c)[0]
    if off+26>len(b) or b[off:off+4]!=b'PE\0\0':raise ValueError(f'{name}: bad PE')
    machine=struct.unpack_from('<H',b,off+4)[0]
    flags=struct.unpack_from('<H',b,off+22)[0]
    magic=struct.unpack_from('<H',b,off+24)[0]
    want={'dinput8.dll':(0x14c,0x10b,True),'outrun-vr-host.exe':(0x8664,0x20b,False)}[name]
    if (machine,magic,bool(flags&0x2000))!=want:raise ValueError(f'{name}: wrong binary/architecture')
    if sha[:12].encode() not in b:raise ValueError(f'{name}: not same source SHA')
    if name=='dinput8.dll' and not all(text in b for text in (b'VR R26+HUD SAFE TEST:',b'KoreanSafeLiteral',b'enable-ko-v003-field-theater.flag',b'enable-ko-v003-field-hud.flag')):
        raise ValueError('not Korean R26+HUD-enabled game binary')
    return hashlib.sha256(b).hexdigest()

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for n in ('dll','host','sha','stage'):ap.add_argument(n)
    x=ap.parse_args();data={}
    for path,name in ((Path(x.dll),'dinput8.dll'),(Path(x.host),'outrun-vr-host.exe')):
        if path.name.lower()!=name:raise ValueError(name)
        b=path.read_bytes();data[name]=(verify(name,b,x.sha),b)
    out=Path(x.stage);out.mkdir(exist_ok=False)
    for name,(h,b) in data.items():(out/name).write_bytes(b)
    receipt={'lane':'KO-VR-GENERAL','source_commit':x.sha,'kind':'CI pair only; no standalone installation','sha256':{k:v[0] for k,v in data.items()}}
    (out/'VR-KO-PAIR.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
if __name__=='__main__':main()
