"""Only run on a disposable Windows GitHub runner. Two args: 07276ab checkout and drop-in helper directory.
No retail executable, driving, headset or model contents. Only test hash constants differ in the positive fixture.
"""
import ctypes as c
from ctypes import wintypes as wt
from pathlib import Path
import hashlib, json, os, re, shutil, subprocess as sp, sys, tempfile, time, zipfile

SHA='07276ab33fbf7dd5c3164991bb35152169597259'
PRE='PREPARE-FERRARI16-ISOLATED.ps1'
INST='INSTALL-FERRARI16-ISOLATED.ps1'
PS='MANAGE-ASSETTO-CARS.ps1'
SET='00-START-AC.bat'
INNER='AC-KIT-07276ab'
WRAP='direct.ps1'
OPEN='OPEN-ASSETTO-MANAGER.cmd'
MODEL='ferrari_f50_1995'
def check(ok,msg):
    if not ok: raise RuntimeError(msg)
def sha(b): return hashlib.sha256(b).hexdigest()
def crlf(b): return b.replace(b'\r\n',b'\n').replace(b'\n',b'\r\n')
def snapshot(d): return {p.relative_to(d).as_posix():sha(p.read_bytes()) for p in d.rglob('*') if p.is_file()}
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
    src=Path(r'I:\game\OutRun_vr'); src.mkdir(parents=True)
    d=src.with_name('OutRun_vr_1'); d.mkdir()
    folder=d/INNER; folder.mkdir()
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
    (src/'OutRun2006Tweaks.ini').write_bytes(b'user settings preserved')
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
    for f in src.iterdir(): shutil.copyfile(f,d/f.name)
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
    fresh=(staging/WRAP).read_bytes()
    (d/SET).write_bytes(crlf((staging/SET).read_bytes()))
    (folder/WRAP).write_bytes(crlf(fresh))
    (folder/'QA.json').write_bytes(json.dumps(qa).encode('utf8'))
    qa_hash=sha((folder/'QA.json').read_bytes())
    print('shipping BAT',sha((d/SET).read_bytes()),'shipping PS1',sha((folder/WRAP).read_bytes()))
    # Reject wrong path before attempting PS or a write, even if the game is present.
    scratch=tmp/'wrong-path'; scratch.mkdir()
    shutil.copyfile(d/SET,scratch/SET)
    rc,out=run_bat(scratch,SET,None,False)
    check(rc!=0 and b'OutRun_vr_1' in out,'wrong target guard')
    def verify_intact():
        check(original==snapshot(src),'original altered')
        check(all(sha((d/n).read_bytes())==h for n,h in original.items()),'copy altered')
        check(not (d/'.ferrari16-isolated.json').exists(),'unexpected marker')
        check(not list(d.glob('FERRARI16_BACKUP_*')),'unexpected install')
    # No user settings shipped; production pins must not match fake code.
    rc,out=run_bat(d,SET,None,False)
    check(rc!=0 and (b'QA.json' in out or b'OR2006C2C.exe' in out),'real pins failed to reject fixture')
    verify_intact()
    template=crlf(fresh).decode('utf-8-sig')
    def replacepin(script,old,new):
        check(script.count(old)==1,'pin count: '+old)
        return script.replace(old,new)
    template=replacepin(template,'5b80b94faf255b6f1c99c0c33b5e003be695f0a1ed37709ffccd954a9b8eb807',qa_hash)
    def write_ps(s): (folder/WRAP).write_bytes(s.encode('utf-8-sig'))
    write_ps(template)
    rc,out=run_bat(d,SET,None,False)
    check(rc!=0 and b'OR2006C2C.exe' in out,'stock source pin ignored')
    verify_intact()
    pins={'OR2006C2C.exe':'68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3',
          'dinput8.dll':'5d3c4fa550f3589323d1bddf65f475915f97b1bcdd3904ba50df865e002b7443',
          'outrun-vr-host.exe':'8c7e574214eb39a11db906e97465da77e69402bc7aeaeb835bc8e732ad3d661f'}
    for name,pin in pins.items(): template=replacepin(template,pin,original[name])
    write_ps(template)
    old=d/'dinput8.dll'; old.unlink(); os.link(src/old.name,old)
    rc,out=run_bat(d,SET,None,False)
    check(rc!=0 and b'link' in out.lower(),'hard link not rejected')
    verify_intact()
    old.unlink(); shutil.copyfile(src/old.name,old)
    old=d/'OutRun2006Tweaks.ini'; old.write_bytes(b'other user')
    rc,out=run_bat(d,SET,None,False)
    check(rc!=0 and b'OutRun2006Tweaks.ini' in out,'unknown INI must not be overwritten')
    check(old.read_bytes()==b'other user','wrote unknown INI')
    shutil.copyfile(src/old.name,old)
    verify_intact()
    # A failed manual extraction may already have copied the exact manager to game root.
    for leaf in [PS,OPEN]: shutil.copyfile(folder/'LAUNCHERS'/leaf,d/leaf)
    car=d/'ExternalCars/AssettoCorsa/Cars'/MODEL
    (car/'data').mkdir(parents=True)
    (car/'skins/01 Red').mkdir(parents=True)
    (car/'test.kn5').write_bytes(b'synthetic preflight only')
    (car/'data/analog_instruments.ini').write_bytes(b'not a real model')
    before=snapshot(car)
    for attempt in (1,2):
        rc,out=run_bat(d,SET,None,True)
        check(rc==0,'manager failed '+str(attempt))
        check((b'PASS: isolated test runtime installed' in out)==(attempt==1),'repeat install')
        check(sha((d/PS).read_bytes())==qa['ContentSha256']['LAUNCHERS/'+PS],'wrong manager')
        backup,=d.glob('FERRARI16_BACKUP_*/manifest.json')
        marker=d/'.ferrari16-isolated.json'
        marker_data=json.loads(marker.read_bytes().decode('utf-8-sig'))
        check(marker_data['OriginalHashes']==original and marker_data['SourceRoot']==str(src),'marker source/hash')
        manifest=json.loads(backup.read_bytes().decode('utf-8-sig'))
        check(manifest['SourceSha']==SHA and manifest['MarkerSha256']==sha(marker.read_bytes()),'real receipt')
        for name in ('dinput8.dll','outrun-vr-host.exe'):
            check(sha((backup.parent/name).read_bytes())==original[name],'rollback copy')
            check(sha((d/name).read_bytes())==qa['ContentSha256']['PAYLOAD/'+name],'runtime payload')
        check(snapshot(src)==original and snapshot(car)==before,'original or model changed')
        check(sha((d/'OutRun2006Tweaks.ini').read_bytes())==original['OutRun2006Tweaks.ini'],'settings changed')
        check(len(list(src.parent.iterdir()))==2,'another copy created')
    selection=['-Car',MODEL,'-Slot','2','-Skin','01 Red']
    check(manager(d,'-List')['Cars']==[MODEL],'model discovery')
    check(manager(d,*selection)['Checked']=='FILES_ONLY','model preflight')
    manager(d,*selection,'-Launch')
    game=d/'OR2006C2C.exe.probe'; host=d/'outrun-vr-host.exe.probe'
    for i in range(100):
        if game.exists() and host.exists(): break
        time.sleep(.1)
    for p in (game,host):
        text=p.read_text(encoding='utf-8-sig')
        for t in ['TEST=1','CAR='+MODEL,'SLOT=2','SKIN=01 Red']:
            check(t in text.splitlines(),'missing '+t+' in '+text)
    check('-VR.ExternalFerrariTestCarId=2' in game.read_text(encoding='utf-8-sig'),'bad slot')
    check(original==snapshot(src) and before==snapshot(car),'source or model changed')
    backup.write_bytes(b'{}')
    rc,out=run_bat(d,SET,None,False)
    check(rc!=0 and snapshot(src)==original,'tampered receipt')
    print('PASS: one direct BAT at I:/game/OutRun_vr_1, two real manager GUI launches, real installer and backups, '
          'no new game directory, synthetic model/skin and two dummy programs. No retail game, real VR DLL, headset or KN5 decoder tested.')

if __name__=='__main__':
    check(os.name=='nt' and os.environ.get('RUNNER_TEMP') and os.environ.get('GITHUB_ACTIONS')=='true',
          'disposable Windows Actions only')
    check(not (c.windll.kernel32.GetLogicalDrives() & (1<<8)),'refuse to use existing I:')
    with tempfile.TemporaryDirectory(dir=os.environ['RUNNER_TEMP'],prefix='ACdirect') as tmp:
        mapping=Path(tmp)/'volume'; mapping.mkdir()
        sp.run(['subst','I:',str(mapping)],check=True)
        try:
            smoke(Path(sys.argv[1]).resolve(),Path(sys.argv[2]).resolve(),Path(tmp).resolve())
        finally:
            sp.run(['subst','I:','/d'],check=True)
