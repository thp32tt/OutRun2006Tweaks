"""Windows-only, offline, no retail game, no models. Args: 07276ab checkout, BAT staging dir.
Run on an isolated GitHub Windows runner. Only temporary files are written.
The actual BAT/PS1 entry points, installer, manager & launchers are not patched.
Only successful-test fixture PREPARE pins are substituted and QA hashes recomputed.
"""
import ctypes as c
from ctypes import wintypes as wt
from pathlib import Path
import hashlib, json, os, re, shutil, subprocess as sp, sys, tempfile, time, zipfile

SHA='07276ab33fbf7dd5c3164991bb35152169597259'
PRE='PREPARE-FERRARI16-ISOLATED.ps1'
INST='INSTALL-FERRARI16-ISOLATED.ps1'
PS='MANAGE-ASSETTO-CARS.ps1'
SET='SETUP-AC-TEST-COPY.bat'
AGAIN='START-AC-MANAGER-07276ab.bat'
WRAP='INSTALL-AC-TEST-COPY.ps1'
OPEN='OPEN-ASSETTO-MANAGER.cmd'
MODEL='ferrari_f50_1995'
def check(ok,msg):
    if not ok: raise RuntimeError(msg)
def sha(b): return hashlib.sha256(b).hexdigest()
def crlf(b): return b.replace(b'\r\n',b'\n').replace(b'\n',b'\r\n')
def snapshot(d): return {p.relative_to(d).as_posix():sha(p.read_bytes()) for p in d.rglob('*') if p.is_file()}
def fakepins(data,original):
    for leaf,h in original.items():
        data,count=re.subn(rb"('"+re.escape(leaf.encode())+rb"'=')[a-f0-9]{64}'",rb"\g<1>"+h.encode()+b"'",data)
        check(count==1,'expected one PREPARE fixture pin for '+leaf)
    return data

# Close only an exact WinForms title in a descendant of the new fixture cmd.exe.
def close_own_manager(root_pid):
    k,u=c.windll.kernel32,c.windll.user32
    class Entry(c.Structure):
        _fields_=[('size',wt.DWORD),('uses',wt.DWORD),('pid',wt.DWORD),('heap',c.c_size_t),
                  ('module',wt.DWORD),('threads',wt.DWORD),('ppid',wt.DWORD),('priority',wt.LONG),
                  ('flags',wt.DWORD),('filename',wt.WCHAR*260)]
    k.CreateToolhelp32Snapshot.restype=wt.HANDLE
    snap=k.CreateToolhelp32Snapshot(2,0)
    check(snap not in (None,c.c_void_p(-1).value),'process snapshot unavailable')
    parents={}; item=Entry(); item.size=c.sizeof(item)
    try:
        more=k.Process32FirstW(wt.HANDLE(snap),c.byref(item))
        while more:
            parents[item.pid]=(item.ppid,item.filename.lower())
            more=k.Process32NextW(wt.HANDLE(snap),c.byref(item))
    finally:
        k.CloseHandle(wt.HANDLE(snap))
    closed=[]
    @c.WINFUNCTYPE(wt.BOOL,wt.HWND,wt.LPARAM)
    def visit(hwnd,_):
        hwnd=wt.HWND(hwnd)
        title=c.create_unicode_buffer(200)
        u.GetWindowTextW(hwnd,title,200)
        if title.value!='OutRun 2006 VR  |  AC 차량 관리자' or not u.IsWindowVisible(hwnd): return True
        pid=wt.DWORD()
        u.GetWindowThreadProcessId(hwnd,c.byref(pid))
        current=pid.value
        if parents.get(current,(0,''))[1]!='powershell.exe': return True
        for n in range(8):
            current=parents.get(current,(0,''))[0]
            if not current: break
            if current==root_pid:
                if u.PostMessageW(hwnd,0x10,0,0): closed.append(pid.value)
                return False
        return True
    u.EnumWindows(visit,0)
    return bool(closed)

def run_bat(directory,bat,source,expect_gui):
    payload=(('"' + str(source) + '"\r\n') if source else '')+'x\r\n'
    with tempfile.TemporaryFile() as log:
        p=sp.Popen([os.environ['COMSPEC'],'/d','/v:off','/c',bat],cwd=directory,
                   env=dict(os.environ,PSExecutionPolicyPreference='Restricted'),
                   stdin=sp.PIPE,stdout=log,stderr=sp.STDOUT)
        p.stdin.write(payload.encode('ascii')); p.stdin.close()
        end=time.monotonic()+90
        seen=False
        try:
            while p.poll() is None and time.monotonic()<end:
                if expect_gui and not seen: seen=close_own_manager(p.pid)
                time.sleep(.2)
        finally:
            if p.poll() is None:
                sp.run(['taskkill.exe','/pid',str(p.pid),'/t','/f'],timeout=10,check=False)
                p.wait(timeout=10)
                log.seek(0)
                raise RuntimeError('fixture timed out: '+repr(log.read()))
        log.seek(0); output=log.read()
        print(bat,'exit=',p.returncode,'WinForms=',seen,output.decode('ascii','replace'),flush=True)
        check(seen==expect_gui,'expected fixture-owned manager window: '+str(expect_gui))
        return p.returncode,output

def manager(d,*args,fail=False):
    ps=Path(os.environ['SystemRoot'])/'System32/WindowsPowerShell/v1.0/powershell.exe'
    r=sp.run([str(ps),'-NoProfile','-STA','-ExecutionPolicy','Bypass','-File',str(d/PS),*args],
             cwd=d,capture_output=True,timeout=60,env=dict(os.environ,PSExecutionPolicyPreference='Restricted'))
    check((r.returncode!=0)==fail,repr((args,r.stdout,r.stderr)))
    return r.stdout if fail or '-Launch' in args else json.loads(r.stdout)

def smoke(repo,staging,tmp):
    sys.path.insert(0,str(repo/'tools/ferrari16'))
    import private_test_package as pkg
    src=tmp/'v0.03 & original ! (test)'; src.mkdir()
    folder=tmp/'package & installer ! (test)'; folder.mkdir()
    csc=Path(os.environ['SystemRoot'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    cs=tmp/'Probe.cs'
    cs.write_text('''
using System;
using System.IO;
using System.Reflection;
class Probe {
    static int Main(string[] args) {
        string exe=Assembly.GetExecutingAssembly().Location;
        string file=exe+".probe";
        string text=Directory.GetCurrentDirectory()+"\\n"+string.Join(" ",args);
        foreach(string k in new string[]{"TEST","CAR","SLOT","SKIN"})
            text+="\\n"+k+"="+Environment.GetEnvironmentVariable("OUTRUN_VR_ASSETTO_KN5_"+k);
        File.WriteAllText(file+".part",text);
        File.Move(file+".part",file);
        return 0;
    }
}
''',encoding='ascii')
    def compile_to(name,platform,kind):
        sp.run([str(csc),'/nologo','/platform:'+platform,'/target:'+kind,'/out:'+str(name),str(cs)],check=True)
    compile_to(src/'OR2006C2C.exe','x86','winexe')
    shutil.copyfile(src/'OR2006C2C.exe',src/'outrun-vr-host.exe')
    (src/'dinput8.dll').write_bytes(b'original test only')
    (src/'OutRun2006Tweaks.ini').write_bytes(b'original ini')
    compile_to(tmp/'dinput8.dll','x86','library')
    # CLR-only x64 assemblies may have AddressOfEntryPoint=0. Use a native
    # host so the real package's PE envelope checker can run unchanged.
    vswhere=Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs=sp.check_output([str(vswhere),'-latest','-products','*','-requires',
          'Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-property','installationPath'],text=True).strip()
    vc=Path(vs)/'VC/Auxiliary/Build/vcvars64.bat'
    check(vc.is_file(),'missing MSVC environment')
    (tmp/'host.cpp').write_text(r'''
#include <Windows.h>
#include <fstream>
#include <string>
#include <cstdlib>
int main() {
    char root[MAX_PATH]={};
    if(!GetCurrentDirectoryA(MAX_PATH,root)) return 2;
    std::ofstream file("outrun-vr-host.exe.probe.part");
    file << root << "\n";
    for(auto field : {"TEST","CAR","SLOT","SKIN"}) {
        auto value=std::getenv((std::string("OUTRUN_VR_ASSETTO_KN5_")+field).c_str());
        file << field << "=" << (value?value:"") << "\n";
    }
    file.close();
    return MoveFileA("outrun-vr-host.exe.probe.part","outrun-vr-host.exe.probe") ? 0 : 1;
}
''',encoding='ascii')
    (tmp/'compile.cmd').write_bytes(crlf(('@echo off\ncall "'+str(vc)+'" >nul || exit /b 1\n'+
         'cl /nologo /EHsc /MT /D_CRT_SECURE_NO_WARNINGS /Fe:outrun-vr-host.exe host.cpp\n'+
         'exit /b %errorlevel%\n').encode('ascii')))
    sp.run([os.environ['COMSPEC'],'/d','/c','compile.cmd'],cwd=tmp,check=True)
    original=snapshot(src)
    artifact=tmp/'test.zip'
    pkg.build_package(repo,tmp/'dinput8.dll',tmp/'outrun-vr-host.exe',SHA,artifact)
    with zipfile.ZipFile(artifact) as z: z.extractall(folder)
    qa=json.loads((folder/'QA.json').read_bytes())
    # Match the Windows release artifact's line endings and check its exact script hashes.
    for path in list(folder.rglob('*.cmd'))+list(folder.rglob('*.ps1')):
        path.write_bytes(crlf(path.read_bytes()))
        qa['ContentSha256'][path.relative_to(folder).as_posix()]=sha(path.read_bytes())
    for k,h in {PRE:'99f65804d68698b10f37a6a985a0dec1bce55462e46135b85272c37682e2859c',
                INST:'7895a32f92ae9c0b0cf012b08b38f58f0507652ccdac2a6e56922d9382adce97',
                'LAUNCHERS/'+PS:'bd7216876eeea54d329c439209705b852f2aec679a5feb042fe3d249796b7ad6',
                'LAUNCHERS/RUN-FERRARI16-V003-PBR-TRACE.cmd':'4e3da89e1ec7f2f71d25261c9f2bc9be17d91215691f382dd3709384df2d7f8f'}.items():
        check(qa['ContentSha256'][k]==h,'unexpected release script: '+k)
    for name in [SET,WRAP,AGAIN]:
        (folder/name).write_bytes(crlf((staging/name).read_bytes()))
        print(name,sha((folder/name).read_bytes()))
    (folder/'QA.json').write_text(json.dumps(qa),encoding='utf8')
    rc,out=run_bat(folder,AGAIN,None,False)
    check(rc==2,'staged re-entry must not run')
    rc,out=run_bat(folder,SET,src,False)
    check(rc!=0 and b'source hash mismatch' in out and not list(tmp.glob('OutRun-v003-*')),
          'production PREPARE must reject dummy source before copying')
    check(original==snapshot(src),'source changed by negative test')
    test_pre=fakepins((folder/PRE).read_bytes(),original)
    (folder/PRE).write_bytes(test_pre)
    qa['ContentSha256'][PRE]=sha(test_pre)
    (folder/'QA.json').write_text(json.dumps(qa),encoding='utf8')
    (folder/'SHA256SUMS.txt').write_bytes(pkg.contents_sha({k:(folder/k).read_bytes() for k in qa['ContentSha256']}))
    rc,out=run_bat(folder,SET,src,True)
    check(rc==0 and b'VERIFY PASS' in out and b'PASS: isolated test runtime installed' in out,
          'verify-only must return to setup and install')
    d,=tmp.glob('OutRun-v003-AC-07276ab-*')
    check((d/AGAIN).read_bytes()==(folder/AGAIN).read_bytes(),'missing reusable launcher')
    check((d/OPEN).read_bytes()==(folder/'LAUNCHERS'/OPEN).read_bytes(),'changed original launcher')
    receipt,=d.glob('FERRARI16_BACKUP_*/manifest.json')
    check(json.loads(receipt.read_text(encoding='utf-8-sig'))['SourceSha']==SHA,'wrong receipt')
    check(manager(d,'-Stock')['Checked']=='FILES_ONLY','stock preflight')
    check(manager(d,'-List')['Cars']==[],'unexpected preinstalled car')
    car=d/'ExternalCars/AssettoCorsa/Cars'/MODEL
    (car/'data').mkdir(parents=True)
    (car/'skins/01 Red').mkdir(parents=True)
    (car/'collider.kn5').write_bytes(b'not a body')
    (car/'data/analog_instruments.ini').write_bytes(b'not a real model')
    selection=['-Car',MODEL,'-Slot','2','-Skin','01 Red']
    manager(d,*selection,fail=True)
    (car/'test.kn5').write_bytes(b'synthetic preflight only')
    before=snapshot(car)
    listing=manager(d,'-List')
    check(listing['Cars']==[MODEL] and len(listing['Slots'])==16,'catalog')
    check(manager(d,*selection)['Checked']=='FILES_ONLY','AC preflight')
    check(not list(d.glob('*.probe')),'preflight launched dummy game')
    rc,_=run_bat(d,AGAIN,None,True)
    check(rc==0,'re-entry failed')
    manager(d,*selection,'-Launch')
    game=d/'OR2006C2C.exe.probe'; host=d/'outrun-vr-host.exe.probe'
    for i in range(100):
        if game.exists() and host.exists(): break
        time.sleep(.1)
    for p in (game,host):
        text=p.read_text(encoding='utf-8-sig')
        check(str(d).lower()==text.splitlines()[0].lower(),'wrong cwd: '+text)
        for t in ['TEST=1','CAR='+MODEL,'SLOT=2','SKIN=01 Red']:
            check(t in text.splitlines(),'missing '+t+' in '+text)
    check('-VR.ExternalFerrariTestCarId=2' in game.read_text(encoding='utf-8-sig'),'bad slot argument')
    check(original==snapshot(src) and before==snapshot(car),'source or model changed')
    check(not list(d.glob('*.ovc')),'unexpected model conversion')
    print('PASS: real BAT setup / verify-only / install / GUI twice / model preflight / two stub processes. '
          'Successful fixture uses test PREPARE hashes. No proprietary game, actual model, VR DLL or hardware tested.')

if __name__=='__main__':
    check(os.name=='nt' and os.environ.get('RUNNER_TEMP'),'Windows CI runner only')
    with tempfile.TemporaryDirectory(dir=os.environ['RUNNER_TEMP'],prefix='ACqa') as tmp:
        smoke(Path(sys.argv[1]).resolve(),Path(sys.argv[2]).resolve(),Path(tmp).resolve())
