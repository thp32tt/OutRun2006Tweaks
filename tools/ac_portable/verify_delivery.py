"""Ensure the native ZIP itself (rather than the unzipped build tree) has working pins.
This gate checks only product contents and startup, never claims a retail or HMD pass.
"""
from pathlib import Path
import hashlib, json, os, subprocess as sp, tempfile, zipfile, sys
def sha(s):return hashlib.sha256(s).hexdigest()
def require(v,reason):
    if not v:raise ValueError(reason)
source=os.environ['GITHUB_SHA']
require(sp.check_output(['git','rev-parse','HEAD'],text=True).strip()==source,'wrong build source')
prefix='AC-Portable/docs/'
entry='00-AC-MANAGER.exe'
expected={entry,*[prefix+k for k in ('QA.json','START_KO.txt','COPYING.GPL3','THIRD_PARTY_NOTICES.md','LICENSE.md','LICENSES.txt')]}
bundle=Path(sys.argv[1])
dll,host=map(Path,sys.argv[2:4])
runtime={file.name:sha(file.read_bytes()) for file in [dll,host]}
with tempfile.TemporaryDirectory() as tmp:
    with zipfile.ZipFile(bundle) as z:
        require(z.testzip() is None and len(z.namelist())==len(expected) and set(z.namelist())==expected,'unexpected files/CRC')
        r=json.loads(z.read(prefix+'QA.json'))
        require(r['BuildSourceSha']==source and not r['TestFixture'] and r['RuntimeValidation']=='UNTESTED','QA source')
        require(r['PayloadSha256']==runtime and not r['ThirdPartyModelsBundled'],'QA payload')
        require(r['ContentSha256']=={k:sha(z.read(k)) for k in expected if k!=prefix+'QA.json'},'receipt error')
        z.extractall(tmp)
    env=dict(os.environ,PATH=tmp,PSModulePath=tmp,ComSpec=str(Path(tmp)/'unavailable.exe'))
    exe=Path(tmp)/entry
    result=sp.run([exe,'--verify-bundle'],cwd=tmp,env=env,timeout=25,capture_output=True)
    lines=result.stdout.decode('utf-8-sig').splitlines()
    print('extracted release readback',lines,flush=True)
    require(result.returncode==0 and lines==[n+' '+h for n,h in runtime.items()]+['Source '+source],'real embedded launch proof failed')
    require(sp.run([exe,'--install'],cwd=tmp,env=env,timeout=15,capture_output=True).returncode==1,'missing game not rejected')
    require(not any((Path(tmp)/n).exists() for n in runtime),'game folder modified')
    print('AC_PORTABLE_RELEASE_PASS',source,sha(bundle.read_bytes()),bundle.stat().st_size,'bytes /',len(expected),'members')
