"""Verify the candidate's native source identities read-only against a user's
exact compatible executable and original English table. No source text output.
Usage: python audit_native_text_inputs.py EXE ENGLISH_BIN KO_TSV
"""
import hashlib, re, struct, sys
from pathlib import Path
if len(sys.argv)!=4:
    raise SystemExit(__doc__)
exe, english, catalog=map(Path,sys.argv[1:])
b=exe.read_bytes(); e=english.read_bytes()
assert hashlib.sha256(b).hexdigest()=="68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3"
assert hashlib.sha256(e).hexdigest()=="9a7943e0a40234112994811c667ed9a361c00227900b0c3da57d87739117c059"
offsets=struct.unpack_from("<1356I",e,8)
rows=[e[offsets[i]:offsets[i+1]].decode("utf-16le").split("\0")[0] for i in range(1355)]
ko={}
for line in catalog.read_text(encoding="utf8").splitlines():
    n,v=line.split("\t",1); assert int(n) not in ko and v; ko[int(n)]=v
assert len(rows)==1355 and len(ko)==1063
# This exact PE has .rdata/.data offset delta 0x401000.
def fnv(s):
    h=2166136261
    for ch in s:h=((h^ch)*16777619)&0xffffffff
    return h
root=Path(__file__).resolve().parents[3]
field=(root/"src/ko_2d_field.inl").read_text(encoding="utf8")
fmt=(root/"src/ko_2d_format.hpp").read_text(encoding="utf8")
def array(name):
    part=field.split(name,1)[1].split("};",1)[0]
    return [int(x,16) for x in re.findall(r"0x[0-9a-f]+",part)]
addresses=array("stageAddresses{")
fingerprints=array("stageFingerprints{")
assert len(addresses)==len(fingerprints)==66
assert tuple(addresses)==struct.unpack_from("<66I",b,0x635f40-0x401000)
for i,(address,check) in enumerate(zip(addresses,fingerprints)):
    raw=b[address-0x401000:address-0x401000+128].split(b"\0")[0]
    assert fnv(raw)==check
    if i<60:
        assert raw.decode().replace(" (R)","(R)")==rows[129+i]
        assert 129+i in ko
formats=re.findall(r"\{(\d+),0x([a-f0-9]+)u,(\d+),'([ds])',\"",fmt)
assert len(formats)==24
for ident,check,byte_count,kind in formats:
    raw=rows[int(ident)].encode("ascii")
    assert len(raw)==int(byte_count) and fnv(raw)==int(check,16)
    assert re.findall(rb"%([ds])",raw)==[kind.encode()]
# Exact direct E8 calls: target and return address. No game bytes copied.
direct_pairs=[(0x4b4e8a,0x42cce0),(0x4b4ec5,0x42cce0),(0x4b4efc,0x42cce0),
(0x4eada8,0x48ee80),(0x4eae55,0x48ee80),(0x4e7756,0x48f280),
(0x4563cb,0x42cdd0),(0x456435,0x42cdd0),(0x4edbe7,0x42cdd0),
(0x49333d,0x4edaf0),(0x4d76c6,0x4edaf0),(0x4e6ba5,0x4edaf0),
(0x4ec35b,0x4edaf0),(0x4ec3af,0x4edaf0),(0x4ec403,0x4edaf0),
(0x4ec455,0x4edaf0),(0x4ec8ee,0x4edaf0),(0x4ec9ce,0x4edaf0),(0x4ed20b,0x4edaf0)]
for ret,dest in direct_pairs:
    off=ret-5-0x400c00
    assert b[off]==0xe8 and ret+struct.unpack_from("<i",b,off+1)[0]==dest,hex(ret)
assert b[0x4e7a16-0x400c00:0x4e7a19-0x400c00]==bytes([0xff,0x52,0x0c])
assert b[0x4edc80-0x400c00:0x4edc8a-0x400c00]==bytes([0x8b,0xd1,0x33,0xc0,0x57,0xb9,0x19,0,0,0])
assert all(i in ko for i in (897,1092,1093,1094,1122,1123,967))
print(f"PASS: {len(rows)} original slots; {len(ko)} shipped TSV rows; 66 exact stage addresses/fingerprints; 24 one-arg format identities; {len(direct_pairs)} renderer/setter sources; vtable draw/reset identity")
