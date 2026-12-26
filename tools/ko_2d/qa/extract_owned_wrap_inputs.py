import hashlib,struct,sys
from pathlib import Path
b=Path(sys.argv[1]).read_bytes()
if hashlib.sha256(b).hexdigest()!='9a7943e0a40234112994811c667ed9a361c00227900b0c3da57d87739117c059':raise SystemExit('Unsupported English_US.bin (not modified)')
o=struct.unpack_from('<1356I',b,8)
for i in (909,910,911,912,954,962):
 s=b[o[i]:o[i+1]].decode('utf-16le').split('\0')[0]
 assert '|' not in s
 print(s.replace('\n','|'))
