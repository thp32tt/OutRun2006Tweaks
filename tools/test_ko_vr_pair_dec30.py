"""Check exact pair validator using synthetic PEs (does not execute files)."""
import struct
from verify_ko_vr_pair_dec30 import verify
S='0123456789abcdeffedcba987654321001234567'
def fake(dll=True):
 b=bytearray(1024);b[:2]=b'MZ';struct.pack_into('<I',b,60,128)
 b[128:132]=b'PE\0\0';struct.pack_into('<H',b,132,332 if dll else 34404)
 struct.pack_into('<H',b,150,8192 if dll else 0);struct.pack_into('<H',b,152,267 if dll else 523)
 mark=(S[:12]+' VR R26+HUD SAFE TEST: KoreanSafeLiteral enable-ko-v003-field-theater.flag enable-ko-v003-field-hud.flag').encode()
 b[256:256+len(mark)]=mark;return b
def run():
 n=0
 for name,dll in [('dinput8.dll',True),('outrun-vr-host.exe',False)]:
  raw=fake(dll);assert len(verify(name,raw,S))==64;n+=1
  for mutated,sha in [(fake(not dll),S),(raw,'ab'*20),(raw[:131],S),(bytearray(800),S)]:
   try:verify(name,mutated,sha)
   except (ValueError,AssertionError,struct.error):n+=1
   else:raise AssertionError('gate accepted wrong image/commit')
 a=fake();a[327:350]=bytes(23)
 try:verify('dinput8.dll',a,S)
 except ValueError:n+=1
 else:raise AssertionError('absent Korean route marker')
 print(f'PASS {n} exact-pair positive/negative cases; synthetic headers only')
if __name__=='__main__':run()
