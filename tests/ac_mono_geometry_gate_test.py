"""Exercise the exact desktop-only gate extracted from DrawNativeScene, without D3D or assets."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os, subprocess
root=Path(__file__).resolve().parents[1]
s=(root/'src/vr/game/dino_external_d3d9.hpp').read_text()
a=s.index('offerMonoGeometry=shaderMono')
gate=s[a:s.index(';',a)+1]
assert s.index('const HRESULT restore=applySaved();')<a<s.index('const bool jointRestore=restoreWholeStockState()')
assert 'const bool shaderMono=mono&&cpu_.acVisual&&pbrReady_;' in s
assert 'const bool mono=isolated&&isolated->desktop;' in s
assert '!UsesKn5Cockpit()||role_!=SidecarRole::Vehicle' in s
assert 'stateOk&&rasterCurrent&&SUCCEEDED(hr)' in s
assert 'return current()&&restorable()&&writerCurrent();' in s
src=r'''
#include <cassert>
#include <cstdio>
bool SUCCEEDED(int code){return code>=0;}
int main(){
 int accepted=0;
 for(unsigned missing=0;missing<(1u<<15);++missing){
   auto good=[&](unsigned n){return (missing&(1u<<n))==0;};
   bool shaderMono=good(0);unsigned bodyParts=good(1)?1:0;
   bool between=!good(2),glassRun=!good(3);
   int restore=good(4)?0:-1,hr=good(5)?0:-1;
   struct {bool api,fatalDevice;struct {unsigned expectedMeshes,attemptedMeshes,submittedMeshes;}receipt;} result;
   result.api=!good(6);result.fatalDevice=!good(7);
   bool interleaveDirty=!good(8),interleaveFailed=!good(9);
   result.receipt.expectedMeshes=good(10)?354:0;
   result.receipt.attemptedMeshes=good(11)?354:353;
   result.receipt.submittedMeshes=good(12)?354:353;
   auto current=[&]{return good(13);};auto verifyStockWvp=[&]{return good(14);};
   bool offerMonoGeometry=false;
   XXX
   assert(offerMonoGeometry==(missing==0));accepted+=offerMonoGeometry;
 }
 std::printf("32768 policy combinations; %d eligible complete transaction\n",accepted);
}
'''.replace('XXX',gate)
with TemporaryDirectory() as t:
 p=Path(t)/'gate.cpp';out=Path(t)/'gate';p.write_text(src)
 subprocess.run([os.environ.get('CXX','g++'),'-std=c++17','-Wall','-Wextra','-Werror','-pedantic',str(p),'-o',str(out)],check=True)
 subprocess.run([str(out)],check=True)
