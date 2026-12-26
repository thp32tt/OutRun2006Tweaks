"""Actual Windows manager/child processes; synthetic KN5 headers, not rendered assets."""
import ast
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

here=Path(__file__).resolve().parent
old_sha='a8c3867acaf87360d7e244a6cabd230438396aed'
prior=(b'previous fixture dll',b'previous fixture host')
large_sha='cd52cd81bae1bacd6a7343d7668d44df63547691'
large=(b'large fixture dll',b'large fixture host')
slot_sha='22233dda930f93e3af0db7a39fd659779202dbc0'
slot=(b'physical fixture dll',b'physical fixture host')
visual_sha='f8f8481174a7db686578b5fe30b4392fe3a6cd1c'
visual=(b'visual fixture dll',b'visual fixture host')
scene_sha='505e741da50babe30b6d39813ac5a7e55ebb5c3e'
scene=(b'scene fixture dll',b'scene fixture host')
stock=(b'initial fixture dll',b'initial fixture host')
names=('dinput8.dll','outrun-vr-host.exe')
lo=128*1024**2

def need(v,msg):
    if not v: raise RuntimeError(msg)

def pins(pair): return [hashlib.sha256(b).hexdigest() for b in pair]
def receipt(pair,sha): return ('\n'.join(['OutRun-AC-v1',*pins(stock),*pins(pair),sha,''])).encode()
def put(directory,pair):
    for n,b in zip(names,pair): (directory/n).write_bytes(b)
def read(directory): return tuple((directory/n).read_bytes() for n in names)

def sample(body,size,version=5):
    with body.open('wb') as f:
        f.write(b'sc6969'+version.to_bytes(4,'little')+bytes(26))
        f.truncate(size)

def run(*args,bad=False):
    p=sp.run([exe,*args],cwd=temp,env=env,stdin=sp.DEVNULL,capture_output=True,timeout=20)
    err=p.stderr.decode('utf-8','replace')
    need(p.returncode==int(bad),repr((args,p.returncode,err)))
    if bad: need(err.strip(),'failed silently')
    return err

def win_click():
    # Drive the shipped WinForms handler rather than just a helper or CLI.
    u=ct.windll.user32
    enum=ct.WINFUNCTYPE(wt.BOOL,wt.HWND,wt.LPARAM)
    windows=[]
    buttons=[]
    @enum
    def find(h,_):
        pid=wt.DWORD()
        u.GetWindowThreadProcessId(wt.HWND(h),ct.byref(pid))
        if pid.value==p.pid and u.IsWindowVisible(wt.HWND(h)):
            title=ct.create_unicode_buffer(256)
            u.GetWindowTextW(wt.HWND(h),title,len(title))
            if 'OutRun' in title.value and 'AC' in title.value: windows.append(h)
        return True
    @enum
    def child(h,_):
        b=ct.create_unicode_buffer(256)
        u.GetWindowTextW(wt.HWND(h),b,len(b))
        if b.value.startswith('2D ') and u.IsWindowEnabled(wt.HWND(h)): buttons.append(h)
        return True
    with sp.Popen([exe],cwd=temp,env=env) as p:
        try:
            for _ in range(130):
                if not windows: u.EnumWindows(find,0)
                if windows: u.EnumChildWindows(wt.HWND(windows[0]),child,0)
                if buttons: break
                time.sleep(.1)
            need(buttons,'no enabled 2D launch button')
            time.sleep(.45)
            need(u.PostMessageW(wt.HWND(buttons[0]),0x00f5,0,0),'BM_CLICK failed')
            for _ in range(100):
                if mark.is_file(): break
                time.sleep(.1)
            need(mark.is_file(),'GUI rejected >128 MiB or did not launch fixture')
            time.sleep(1.6)
            u.PostMessageW(wt.HWND(windows[0]),0x10,0,0)
            need(p.wait(timeout=8)==0,'GUI did not close')
        finally:
            if p.poll() is None: p.kill()

# Independent pin expectations from QA.json in the shipped Windows artifacts.
releases=[
    ('c5778e9baee91b6f3ee9a2ce3d649bad86292807',
     '0b51ad215acf62fc13e38d3010c8ec5417f7e407f6ce2ece647d763a2e2c05ff',
     '5372f4e2deb714fef27213aa5b453e295c152cac7efd41edd2d975ae596539df','provenance'),
    ('e3722722a4a7c7cb49d2b69b790ec92691f46d5b',
     '4907c61da066cf928d3aa3dc73e6bfa2a4220faf05c5333ac1d223c25c6b1531',
     '85332ed09c2954c0ae9feeddbecfb1083e0d3937e387b50e53f4f1ea3881968b','needle'),
    ('036ac7ad7e6cc774165fda480c323a4c53f342dc',
     'd004896492b1df1ba7e187291be41bb622551181399ce32c57732573dabea127',
     '39bdd0c57cc8d980cb4458b47b833457d8b5a18c92e780cee3cabe5baa626c78','first-036'),
    ('036ac7ad7e6cc774165fda480c323a4c53f342dc',
     '16a61d17254e080e29506735b45ef89acb2f0c4fb08437bdf3a6e1ebec3a337a',
     '0d8a4a05232b542e410d0cff4a1eec9ff8af23e00b884fdf00adc45c40166315','rebuilt-036'),
    ('204d29b303f827a0f50814e93ba20221881eece4',
     '38c888c1b098854a19f85ae968ef88cd8ddd4a19ab5fe607c8e0e4bca611341a',
     '20737366c900502bb1b01ccb222b4ba893b242edf9f652a7b88ef1e6365e9d36','receipt-204d'),
    ('690568edd51df04da08ca0e40be7e6f1ec41fb53',
     '849ae22dce6004c423d1d685004fe107853b1e69f7aafac50d9b4dce4a4aa70d',
     'f25f9efba553ed9ed37ae194be8cd485f60d148c3e247f47c19f6c494464bb0e','receipt-690568e'),
    ('3774535cd1b6cb3701ac5ac6c818f1bd678927f6',
     '5edbf645a66b77f248443f921a72c845fd5df59f2c11b303417cbcdd62aa639f',
     'df88d3dfdf9310c0dc6270ade55fca60e8081a0d4b23d638acfb881bbb2f7b33','receipt-3774535c'),
    ('e90d36169c95d347ce759aa283bbbe186106b324',
     '00d47202c1430d1eaa53ee2ebd13cdca1f9e9e10ae368d794e989c06a8bc4d17',
     '3f397b5f6dfcafb5ff2cbccb796bb005f15bc0fa5c478c5ec3c55d549edfb131','receipt-e90d3616'),
    ('6e10a520c6b1750357efd3c44c12a6319aab6753',
     'be960559c62e1f824f135aa91849e5ecf97c369b4689c60921a1a1f7ac52e7f6',
     '40ac1b6118138a43a166db636503ab14bd9865575aac6b494b8a6774f448b7c3','receipt-6e10a520'),
]
module=ast.parse((here/'build.py').read_text(encoding='utf-8'))
history=ast.literal_eval(next(n.value for n in module.body if isinstance(n,ast.Assign)
                              and any(getattr(t,'id',None)=='PREVIOUS' for t in n.targets)))
for sha,dll,host,label in releases:
    need((sha,dll,host) in history,'missing delivered AC release tuple: '+label)
for a in releases:
    for b in releases:
        if a!=b: need((a[0],a[1],b[2]) not in history,'mixed delivered pair allowed')
print('AC_SHIPPED_RELEASE_PINS_PASS',flush=True)
if sys.platform!='win32':
    # Portable source regression. The full black box is mandatory on Windows.
    src=(here/'Manager.cs').read_text(encoding='utf-8')
    probe=src[src.index('    // Match the existing production reader'):src.index('    internal sealed class Options')]
    need('134217728' not in probe and '128 MiB' not in probe,'legacy KN5 size cutoff')
    build=(here/'build.py').read_text(encoding='utf-8')
    need('Build.Previous' in src and all(release in build for release in (old_sha,large_sha,slot_sha,visual_sha,scene_sha)), 'upgrade missing')
    print('AC_MANAGER_LARGE_SOURCE_PASS (Windows execution pending)')
    sys.exit(0)

sys.stdout.reconfigure(encoding='utf-8',errors='replace')
with tempfile.TemporaryDirectory() as tmp:
    temp=Path(tmp)
    root=temp/'OutRun_vr_1'
    root.mkdir()
    env=dict(os.environ,PATH=str(temp),PSModulePath=str(temp),ComSpec=str(temp/'missing.exe'))
    csc=Path(os.environ['SystemRoot'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    probe=temp/'child.cs'
    probe.write_text('''
using System;
using System.IO;
using System.Threading;
class Child {
    static void Main(){
        string name=Path.GetFileName(System.Reflection.Assembly.GetExecutingAssembly().Location);
        File.WriteAllText(name+".probe",(Environment.GetEnvironmentVariable("OUTRUN_AC_MODE")??"-")+":"+
            (Environment.GetEnvironmentVariable("OUTRUN_VR_ASSETTO_KN5_CAR")??"-"));
        Thread.Sleep(Environment.GetEnvironmentVariable("OUTRUN_AC_MODE")=="VR"?4400:1200);
    }
}''')
    game=root/'OR2006C2C.exe'
    mark=root/'OR2006C2C.exe.probe'
    dll=temp/names[0]
    host=temp/names[1]
    dll.write_bytes(b'new fixture dll')
    for target,platform in ((game,'x86'),(host,'x64')):
        sp.check_call([csc,'/nologo','/target:winexe','/platform:'+platform,'/out:'+str(target),str(probe)],timeout=45)
    current=(dll.read_bytes(),host.read_bytes())
    ini=root/'OutRun2006Tweaks.ini'
    ini.write_bytes(b'preserve settings')
    put(root,stock)
    car=root/'ExternalCars'/'AssettoCorsa'/'Cars'/'ferrari_f50_1995'
    data=car/'data'
    data.mkdir(parents=True)
    (data/'analog_instruments.ini').write_bytes(b'gauge fixture')
    body=car/(car.name+'.kn5')
    lod=data/'lods.ini'
    source=os.environ.get('GITHUB_SHA','4'*40)
    sp.check_call([sys.executable,here/'build.py','--dll',dll,'--host',host,'--sha',source,
                   '--out',root,'--fixture',root],timeout=60)
    exe=root/'00-AC-MANAGER.exe'
    work=root/'AC-Portable'
    backup=work/'backup'
    state=work/'state.txt'
    log=work/'launch.log'
    args=['--car',car.name,'--slot','2','--debug','on']
    sample(body,lo+1)
    win_click()
    need(mark.read_text(encoding='utf-8-sig')=='2D:'+car.name,'wrong GUI mode/car')
    mark.unlink()
    need(read(root)==current and read(backup)==stock,'first install and backup mismatch')
    run('--restore')
    print('LARGE_GUI_2D_PASS',body.stat().st_size)
    # Stand in for the preexisting 2026-12-13 manager with a fixture-only pair.
    put(root,prior)
    old=receipt(prior,old_sha)
    state.write_bytes(old)
    sample(body,lo+1,7)
    e=run('--launch','2d',*args,bad=True)
    need(body.name in e and str(lo+1) in e and 'KN5_VERSION' in e,'incomplete rejection '+e)
    need('KN5_VERSION' in log.read_text(encoding='utf-8-sig'),'failed preflight not logged')
    need(read(root)==prior and state.read_bytes()==old and not mark.exists(),'bad file modified install')
    low=car/'other.kn5'
    sample(low,128)
    lod.write_text('[LOD_0]\nFILE='+body.name+'\n')
    need('KN5_VERSION' in run('--launch','2d',*args,bad=True),'ignored corrupt selected LOD0')
    lod.write_text('[LOD_0]\nFILE=../other.kn5\n')
    run('--launch','2d',*args,bad=True)
    lod.write_bytes(b'\xef\xbb\xbf[LOD_0]\r\nFILE='+body.name.encode()+b' ;selected\r\n')
    sample(body,lo*2+23,6)
    state.write_bytes(old+b'?')
    run('--install',bad=True)
    need(state.read_bytes()==old+b'?' and read(root)==prior,'overwrote unknown receipt')
    state.write_bytes(old)
    put(root,(prior[0],b'foreign host'))
    run('--install',bad=True)
    run('--restore',bad=True)
    need(state.read_bytes()==old and read(root)[1]==b'foreign host','overwrote unknown host')
    put(root,prior)
    run('--launch','vr',*args)
    need(mark.read_text(encoding='utf-8-sig')=='VR:'+car.name and (root/(names[1]+'.probe')).exists(),'VR did not reach game and host')
    need(state.read_bytes()==receipt(current,source) and read(root)==current and read(backup)==stock,'upgrade lost backup/identity')
    need(str(lo*2+23) in log.read_text(encoding='utf-8-sig'),'missing size from debug log')
    print('LARGE_VR_AND_UPGRADE_PASS',body.stat().st_size)
    time.sleep(5)
    run('--restore')
    state.write_bytes(old)
    put(root,(stock[0],prior[1]))
    run('--install',bad=True)
    need(state.read_bytes()==old and read(root)==(stock[0],prior[1]),'silent mixed migration')
    run('--restore')
    need(read(root)==stock,'old torn recovery failed')
    state.write_bytes(old)
    run('--install')
    run('--check')
    run('--restore')
    need(read(root)==stock and read(backup)==stock and ini.read_bytes()==b'preserve settings','lost original state')
    need(body.stat().st_size==lo*2+23,'modified car')
    # Upgrade the immediately preceding large-file build in the same copy.
    # Its backup may itself date from a8c3867. A receipt is never transferable
    # between known releases, or reusable with a cross-release DLL/host pair.
    large_state=receipt(large,large_sha)
    target_state=receipt(current,source)
    mark.unlink(missing_ok=True)
    def unchanged(pair,metadata):
        need(read(root)==pair and read(backup)==stock and state.read_bytes()==metadata,
             'unsafe migration or lost original backup')
    def reset(pair,metadata):
        put(root,pair)
        state.write_bytes(metadata)
    reset(large,large_state)
    run('--check',bad=True)
    unchanged(large,large_state)
    run('--launch','2d',*args)
    unchanged(current,target_state)
    need(mark.read_text(encoding='utf-8-sig')=='2D:'+car.name,'cd52cd81 did not launch game')
    time.sleep(1.6)
    mark.unlink()
    run('--check')
    run('--restore')
    unchanged(stock,target_state)
    slot_state=receipt(slot,slot_sha)
    reset(slot,slot_state)
    run('--launch','2d',*args)
    unchanged(current,target_state)
    need(mark.read_text(encoding='utf-8-sig')=='2D:'+car.name,'22233dda did not launch game')
    time.sleep(1.6)
    mark.unlink()
    run('--check')
    run('--restore')
    unchanged(stock,target_state)
    print('MANAGER_22233DDA_LAUNCH_RESTORE_PASS',flush=True)
    visual_state=receipt(visual,visual_sha)
    reset(visual,visual_state)
    run('--launch','2d',*args)
    unchanged(current,target_state)
    need(mark.read_text(encoding='utf-8-sig')=='2D:'+car.name,'f8f84811 did not launch game')
    time.sleep(1.6)
    mark.unlink()
    run('--check')
    run('--restore')
    unchanged(stock,target_state)
    print('MANAGER_F8F84811_LAUNCH_RESTORE_PASS',flush=True)
    scene_state=receipt(scene,scene_sha)
    reset(scene,scene_state)
    run('--launch','2d',*args)
    unchanged(current,target_state)
    need(mark.read_text(encoding='utf-8-sig')=='2D:'+car.name,'505e741d did not launch game')
    time.sleep(1.6)
    mark.unlink()
    run('--check')
    run('--restore')
    unchanged(stock,target_state)
    print('MANAGER_505E741D_LAUNCH_RESTORE_PASS',flush=True)
    variants=[(sha,((label+' fixture dll').encode(),(label+' fixture host').encode()),label)
              for sha,_,_,label in releases]
    for sha,pair,label in variants:
        metadata=receipt(pair,sha)
        reset(pair,metadata)
        run('--check',bad=True)
        unchanged(pair,metadata)
        run('--launch','2d',*args)
        unchanged(current,target_state)
        need(mark.read_text(encoding='utf-8-sig')=='2D:'+car.name,'launch failed: '+label)
        time.sleep(1.6)
        mark.unlink()
        run('--check')
        run('--restore')
        unchanged(stock,target_state)
        print('MANAGER_SHIPPED_MIGRATION_PASS '+label,flush=True)
    # Authentic receipts from either same-commit build must not authorize the
    # other binary pair; fabricated same-SHA mixed receipts must also fail.
    for sa,pa,_ in variants:
        for sb,pb,_ in variants:
            if sa!=sb or pa==pb: continue
            mixed=(pa[0],pb[1])
            for live,meta in ((pa,receipt(pb,sb)),(mixed,receipt(pa,sa)),(mixed,receipt(mixed,sa))):
                reset(live,meta)
                run('--install',bad=True)
                run('--restore',bad=True)
                unchanged(live,meta)
    print('MANAGER_SAME_SHA_CROSS_BUILD_REJECT_PASS',flush=True)
    # The latest three delivered receipts are exact-only. Preserve their original backup,
    # refuse cross-release bytes, missing/forged receipts, damaged backups.
    for selected in variants[-3:]:
        migrated_sha,migrated_pair,migrated_label=selected
        for prior_sha,prior_pair,_ in variants:
            if (prior_sha,prior_pair)==(migrated_sha,migrated_pair): continue
            for live,meta in ((migrated_pair,receipt(prior_pair,prior_sha)),
                              (prior_pair,receipt(migrated_pair,migrated_sha)),
                              ((migrated_pair[0],prior_pair[1]),receipt(migrated_pair,migrated_sha)),
                              ((prior_pair[0],migrated_pair[1]),receipt(migrated_pair,migrated_sha))):
                reset(live,meta)
                run('--install',bad=True)
                run('--restore',bad=True)
                unchanged(live,meta)
        reset(migrated_pair,receipt(migrated_pair,migrated_sha)+'!'.encode())
        run('--install',bad=True)
        unchanged(migrated_pair,receipt(migrated_pair,migrated_sha)+'!'.encode())
        reset(migrated_pair,receipt(migrated_pair,migrated_sha))
        state.unlink()
        run('--install',bad=True)
        need(not state.exists() and read(root)==migrated_pair and read(backup)==stock,
             'regenerated missing '+migrated_label+' receipt')
        state.write_bytes(receipt(migrated_pair,migrated_sha))
        put(backup,(stock[0],migrated_pair[1]))
        run('--install',bad=True)
        run('--restore',bad=True)
        need(read(root)==migrated_pair and state.read_bytes()==receipt(migrated_pair,migrated_sha)
             and read(backup)==(stock[0],migrated_pair[1]),'mutated damaged '+migrated_label+' backup')
        put(backup,stock)
        print('MANAGER_'+migrated_sha[:8].upper()+'_MIXED_PAIR_REJECT_PASS',flush=True)
    transcript=log.read_text(encoding='utf-8-sig')
    for key in (old_sha,large_sha,slot_sha,visual_sha,scene_sha,*(r[0] for r in releases)):
        need('MIGRATE_READY from='+key+' to='+source in transcript,'missing upgrade evidence '+key)
    need('slot=2 slot_kind=menu' in transcript,'manager menu slot lost')
    print('MANAGER_CD52CD81_LAUNCH_LOG_PASS',flush=True)
    for pair,metadata in [
            (scene,visual_state),(visual,scene_state),((scene[0],visual[1]),scene_state),
            ((visual[0],scene[1]),scene_state),((current[0],scene[1]),scene_state),
            (visual,slot_state),(slot,visual_state),((visual[0],slot[1]),visual_state),
            ((slot[0],visual[1]),visual_state),((current[0],visual[1]),visual_state),
            (slot,large_state),(large,slot_state),((slot[0],large[1]),slot_state),
            (large,receipt(large,old_sha)), (prior,receipt(prior,large_sha)),
            (large,receipt(large,'b'*40)), (large,large_state+b'!'),
            (large,large_state.replace(b'\n',b'\r\n')), (prior,large_state),
            (large,old), ((large[0],prior[1]),large_state),
            ((prior[0],large[1]),old), ((current[0],large[1]),large_state),
            ((large[0],b'foreign'),large_state), ((b'foreign',large[1]),large_state)]:
        reset(pair,metadata)
        run('--install',bad=True)
        run('--restore',bad=True)
        unchanged(pair,metadata)
    reset(large,large_state)
    state.unlink()
    run('--install',bad=True)
    need(not state.exists() and read(root)==large and read(backup)==stock,'regenerated missing prior receipt')
    state.write_bytes(large_state)
    put(backup,(stock[0],large[1]))
    run('--install',bad=True)
    run('--restore',bad=True)
    need(read(root)==large and state.read_bytes()==large_state and read(backup)==(stock[0],large[1]),'mutated damaged backup')
    put(backup,stock)
    for pair in ((large[0],stock[1]),(stock[0],large[1])):
        reset(pair,large_state)
        run('--launch','2d',*args,bad=True)
        need(not mark.exists(),'launched known torn pair')
        unchanged(pair,large_state)
        run('--restore')
        need(read(root)==stock and read(backup)==stock,'explicit known torn restore failed')
    # Partial extraction must never invent either missing live component,
    # change a previous receipt or disturb the independent original backup.
    for i in (0,1):
        reset(visual,visual_state)
        (root/names[i]).unlink()
        run('--launch','2d',*args,bad=True)
        run('--restore',bad=True)
        need(not mark.exists() and not (root/names[i]).exists() and
             (root/names[1-i]).read_bytes()==visual[1-i] and read(backup)==stock and
             state.read_bytes()==visual_state,'partial visual install mutated')
    for pair in ((visual[0],stock[1]),(stock[0],visual[1])):
        reset(pair,visual_state)
        run('--launch','2d',*args,bad=True)
        unchanged(pair,visual_state)
        need(not mark.exists(),'launched torn visual pair')
        run('--restore')
        unchanged(stock,target_state)
    # Deny delete sharing on the host: DLL restoration will succeed first, then
    # the host replacement must fail. Require rollback to the byte-identical
    # previous installation and receipt and a diagnostic before safe retry.
    kernel=ct.WinDLL('kernel32',use_last_error=True)
    kernel.CreateFileW.restype=wt.HANDLE
    kernel.CreateFileW.argtypes=(wt.LPCWSTR,wt.DWORD,wt.DWORD,wt.LPVOID,wt.DWORD,wt.DWORD,wt.HANDLE)
    kernel.CloseHandle.argtypes=(wt.HANDLE,)
    def reject_locked(index,*command):
        lock=kernel.CreateFileW(str(root/names[index]),0x80000000,1,None,3,0,None)
        need(lock!=ct.c_void_p(-1).value,'cannot lock '+names[index]+': '+str(ct.get_last_error()))
        try:
            run(*command,bad=True)
        finally:
            kernel.CloseHandle(lock)
    for pair,metadata in ((large,large_state),(prior,old),(slot,slot_state),(visual,visual_state),(scene,scene_state)):
        reset(pair,metadata)
        reject_locked(1,'--launch','2d',*args)
        unchanged(pair,metadata)
        need(not mark.exists(),'game started during failed migration')
    transcript=log.read_text(encoding='utf-8-sig')
    for key in (old_sha,large_sha,slot_sha,visual_sha,scene_sha):
        need('MIGRATE_ROLLED_BACK from='+key in transcript,'missing rollback detail '+key)
    for pair,metadata in ((large,large_state),(stock,large_state),(visual,visual_state),(stock,visual_state),
                          (scene,scene_state),(stock,scene_state)):
        reset(pair,metadata)
        run('--install')
        run('--check')
        unchanged(current,target_state)
        run('--restore')
        unchanged(stock,target_state)
    need(log.read_text(encoding='utf-8-sig')==transcript,'logged with debug disabled')
    # A current installation uses Patch(), not UpgradeKnown(). Losing delete
    # sharing on the host after the DLL swap must leave a complete pair, in
    # both directions. The next launch must not require a manual repair.
    for verb,pair in (('--restore',current),('--install',stock)):
        for i in (0,1):
            reset(pair,target_state)
            reject_locked(i,verb)
            unchanged(pair,target_state)
            need(not mark.exists(),'game started during failed swap')
            if verb=='--restore': run('--check')
            run(verb)
            unchanged(stock if verb=='--restore' else current,target_state)
    need(log.read_text(encoding='utf-8-sig')==transcript,'logged silent restore or install')
    # Repeat the user path: a working 2D session, a refused restore, then VR
    # using the same copy and receipt. One child and one host, no stale markers.
    run('--launch','2d',*args)
    time.sleep(1.6)
    need(mark.read_text(encoding='utf-8-sig')=='2D:'+car.name,'2D retry failed')
    mark.unlink()
    host_mark=root/(names[1]+'.probe')
    host_mark.unlink(missing_ok=True)
    reject_locked(1,'--restore')
    unchanged(current,target_state)
    run('--launch','vr',*args)
    need(mark.read_text(encoding='utf-8-sig')=='VR:'+car.name and host_mark.read_text(encoding='utf-8-sig')=='VR:-',
         '2D to VR retry after restore refusal failed')
    time.sleep(5)
    run('--restore')
    unchanged(stock,target_state)
    print('AC_MANAGER_CURRENT_SWAP_ROLLBACK_PASS: locked DLL and host, restore/install, 2D to VR retry',flush=True)
    need(ini.read_bytes()==b'preserve settings' and body.stat().st_size==lo*2+23,'changed INI or car')
    need(not list(work.glob('ac-*.tmp')),'orphaned temporary file')
    print('AC_MANAGER_MIGRATION_PASS: a8c3867, cd52cd81, 22233dda, f8f84811 and 505e741d, partial extraction, wrong receipts/pairs, rollback on locked host, restore, logs')
    print('AC_MANAGER_LARGE_PASS: GUI, slots, 2D, VR, v5/v6, wrong LOD, rollback, a8c3867 migration; no game render claim')
