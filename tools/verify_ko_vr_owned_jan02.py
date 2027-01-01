"""Local-only: verify source identities on the owner's exact EXE/language data.
Reads only. Never copies or emits original game assets. Not a gameplay test.
Usage: python tools/verify_ko_vr_owned_jan02.py GAME_EXE ENGLISH_US_BIN
"""
import hashlib,re,struct,sys
from pathlib import Path
def main(exe,lang):
    b=Path(exe).read_bytes(); t=Path(lang).read_bytes()
    def require(v):
        if not v: raise ValueError('native evidence mismatch; no compatible game established')
    require(hashlib.sha256(b).hexdigest()=='68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3')
    require(hashlib.sha256(t).hexdigest()=='9a7943e0a40234112994811c667ed9a361c00227900b0c3da57d87739117c059')
    def pos(a):
        for base,offset,length in [(0x401000,0x400,0x194881),(0x596000,0x195000,0x98ae6),(0x62f000,0x22e000,0x1510ff)]:
            if base<=a<base+length:return offset+a-base
        raise ValueError('not a file-backed expected section')
    def u32(a):return struct.unpack_from('<I',b,pos(a))[0]
    def code(a,bs):require(b[pos(a):pos(a)+len(bs)]==bs)
    def call(a,to):
        code(a,b'\xe8'+struct.pack('<i',to-a-5))
    def text(i):
        p=struct.unpack_from('<I',t,8+4*i)[0]
        return t[p:].decode('utf-16le').split('\0',1)[0]
    src=(Path(__file__).resolve().parents[1]/'src/ko_vr_frontend_field.inl').read_text()
    pool=list(map(lambda z:int(z,16),re.findall('0x[0-9a-f]+',src.split('courseOffsets[]{')[1].split('};')[0])))
    require(len(pool)==66)
    for i in range(66):
        ptr=u32(0x635f40+4*i);require(ptr==0x5a3f10+pool[i]);native=b[pos(ptr):pos(ptr)+128].split(b'\0',1)[0].decode('ascii')
        if i<60:require(native.replace(' (R)','(R)')==text(129+i))
        else:require(native==text(144 if i%2 else 129)+' ('+('T','BT','BR')[(i-60)//2]+')')
    require(u32(0x5cdf48)==0x4e7a80 and u32(0x5c18ac)==0x48f3c0 and u32(0x5cec28)==0x4ea610)
    for site,dest in [(0x4e7741,0x44be80),(0x4e7751,0x48f280),(0x48f455,0x42cdd0),(0x4eada3,0x48ee80),(0x4eae50,0x48ee80),
                      (0x4ead9c,0x465eb0),(0x4eae49,0x465eb0),(0x4b4e85,0x42cce0),(0x4b4ec0,0x42cce0),(0x4b4ef7,0x42cce0),
                      (0x4b4e7f,0x465eb0),(0x4b4eba,0x465eb0),(0x4b4ef1,0x465eb0)]:call(site,dest)
    code(0x4e7a16,bytes.fromhex('ff520c'));code(0x4ea610,bytes.fromhex('83ec20'))
    for a,i in [(0x4ead91,1122),(0x4eae37,1123),(0x4eae3e,897),(0x4b4e7a,1094),(0x4b4eb5,1093),(0x4b4eec,1092)]:
        code(a,b'\x68'+struct.pack('<I',i))
    for a in [0x4eadb6,0x4eae63]:
        code(a,b'\xff'+(b'\x62' if a==0x4eadb6 else b'\x60')+b'\x0c')
    # T_RANKING mode selects the result event; an event ID isn't itself a game mode.
    require(u32(0x5995bc+16*0x1a)==0x49aa60 and u32(0x59be80+20*0x16)==0x4b4f20)
    code(0x49aaa8,bytes.fromhex('6a16'));call(0x49aaaf,0x440110);call(0x4b4f23,0x4b46f0)
    # Mode 0x21's logic and draw jump to the singleton 0x836d30 modal.
    require(u32(0x5995bc+16*0x21)==0x49d850)
    require(u32(0x499918+4*b[pos(0x499940+0x21-0xd)])==0x4998ff)
    code(0x499908,bytes.fromhex('b9306d8300'));code(0x49d8cb,bytes.fromhex('b9306d8300'))
    call(0x49d8d0,0x48d0c0)
    for a,i in [(0x49d8af,968),(0x49d8bd,969),(0x48d2d2,498),(0x48d351,497)]:
        code(a,b'\x68'+struct.pack('<I',i))
    print('PASS exact EXE/catalogue, 66 independent name mappings, 3 introduction IDs, 3 result IDs, 4 post-score dialog IDs, native setters/draws and virtual targets. Static-only.')
if __name__=='__main__':main(*sys.argv[1:])
