"""Disposable Windows end-to-end QA, intentionally separate from production.
Only the fixture build substitutes game, host and DLL pins; it is never published.
The actual game-shaped witness dynamically loads its paired test DLL, resolves
the live process environment through the native KN5 resolver and parses a valid
synthetic visual model. Rendering, user assets and headsets are outside this test.
"""
from compile import compile_fixture, check, DLL, HOST, GAME, INI
from pathlib import Path
import ctypes as c, ctypes.wintypes as w
import hashlib, json, os, shutil, subprocess as sp, sys, tempfile, time, zipfile

CONTROL='07276ab33fbf7dd5c3164991bb35152169597259'
LAUNCHER='00-AC-MANAGER.exe'
MODEL='ferrari_f50_1995'
CARS=Path('ExternalCars/AssettoCorsa/Cars')
LIB=CARS/MODEL
DATA=Path('AC-Portable')
def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
def snap(d):
    return {p.relative_to(d).as_posix():digest(p) for p in d.rglob('*') if p.is_file()}
def receipt(d):
    return {f:digest(d/f) for f in [DLL,HOST,GAME,INI]}
def check_src(src,expected):
    check(sp.check_output(['git','rev-parse','HEAD'],cwd=src,text=True).strip()==expected,'wrong source SHA')
    print('QA source',expected,flush=True)
def sterile():
    env={k:v for k,v in os.environ.items() if not k.startswith('OUTRUN_')}
    env.update(PATH=str(Path(os.environ['SystemRoot'])/'System32'),PSExecutionPolicyPreference='Restricted',
               OUTRUN_AC_MODE='stale',OUTRUN_AC_DEBUG='1',OUTRUN_AC_ALL_VIEWS='1',
               OUTRUN_VR_ASSETTO_KN5_TEST='1',OUTRUN_VR_ASSETTO_KN5_CAR='wrong_leaf',
               OUTRUN_VR_ASSETTO_KN5_SLOT='14',OUTRUN_VR_ASSETTO_KN5_SKIN='wrong_skin',
               OUTRUN_EXT16_REQUEST_SLOT='6',OUTRUN_EXT16_SLOT_2='other_entry',
               OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST='1',OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST='1',
               OUTRUN_VR_LAUNCH='1',OUTRUN_VR_FILE_LOG='1')
    check(not shutil.which('powershell.exe',path=env['PATH']),'unclean PATH for test')
    return env

def run(root,*args,negative=False):
    # Wrong working directory is deliberate: double-click should resolve the exe directory.
    start=time.monotonic()
    with tempfile.TemporaryFile() as console:
        result=sp.run([str(root/LAUNCHER),*args],cwd=root.parent,env=sterile(),stdin=sp.DEVNULL,
                      stdout=console,stderr=sp.STDOUT,timeout=15)
        console.seek(0); msg=console.read(1500)
    elapsed=time.monotonic()-start
    print('command',args,'exit',result.returncode,'seconds',round(elapsed,2),repr(msg),flush=True)
    check((result.returncode!=0)==negative,('CLI exit did not match contract',args,result.returncode,negative))
    return msg
def gui(root):
    # Close only our own top-level visible WinForms window, never by image name.
    titles=[]
    u=c.windll.user32
    @c.WINFUNCTYPE(w.BOOL,w.HWND,w.LPARAM)
    def visit(handle,_):
        h=w.HWND(handle); pid=w.DWORD()
        u.GetWindowThreadProcessId(h,c.byref(pid))
        if pid.value!=p.pid or not u.IsWindowVisible(h):return True
        buf=c.create_unicode_buffer(300)
        u.GetWindowTextW(h,buf,len(buf))
        cls=c.create_unicode_buffer(160)
        u.GetClassNameW(h,cls,len(cls))
        if buf.value and 'WindowsForms' in cls.value:
            titles.append(buf.value)
            u.PostMessageW(h,0x10,0,0)
            return False
        return True
    start=time.monotonic()
    p=sp.Popen([str(root/LAUNCHER)],cwd=root.parent,env=sterile(),stdin=sp.DEVNULL,
               stdout=sp.DEVNULL,stderr=sp.DEVNULL)
    try:
        while p.poll() is None and time.monotonic()-start<12:
            if time.monotonic()-start>.9:u.EnumWindows(visit,0)
            time.sleep(.1)
        check(p.poll()==0 and titles,('empty/hung/error window or silent exit',p.poll(),titles))
    finally:
        if p.poll() is None:p.kill();p.wait(timeout=5)
    print('PASS: actual zero-argument WinForms opened and exited in',round(time.monotonic()-start,2),'s',ascii(titles),flush=True)

def build(src,sha,tmp,stock,patch,production=False):
    out=tmp/('production' if production else 'fixture')
    out.mkdir()
    script=src/'tools/ac_portable/build.py'
    check(script.is_file(),'native build tool absent')
    args=[sys.executable,str(script),'--dll',str(patch/DLL),'--host',str(patch/HOST),
        '--sha',sha,'--out',str(out)]
    if not production:args+=['--fixture',str(stock)]
    sp.run(args,cwd=src,check=True,timeout=80)
    found=list(out.rglob(LAUNCHER))
    if not found:
        archives=list(out.rglob('*.zip'))
        check(len(archives)==1,'expected one output archive')
        with zipfile.ZipFile(archives[0]) as z:
            check(z.testzip() is None,'damaged zip')
            for name in z.namelist():
                check(not name.lower().endswith(('.ps1','.bat','.cmd','.vbs','.kn5','.ovc')),'forbidden payload '+name)
            z.extractall(out/'staged')
        found=list(out.rglob(LAUNCHER))
    check(len(found)==1,'need exactly one portable manager')
    check(found[0].read_bytes()[:2]==b'MZ','not PE')
    print('Launcher fixture SHA256',digest(found[0]),'production pins',production)
    return found[0]
def legacy(root,base):
    # Prior Direct-v2 installation: preserve old marker AND independent backup.
    # Only fixture pins differ; no previous script is ever executed here.
    backup=root/'FERRARI16_BACKUP_20261212_162100_0000_abcdef12'
    backup.mkdir()
    kit=root/'AC-KIT-07276ab'; kit.mkdir()
    for f in [DLL,HOST]:
        (backup/f).write_bytes(('original rollback '+f).encode())
    old={f:digest(root/f) for f in [GAME,INI]}
    old.update({f:digest(backup/f) for f in [DLL,HOST]})
    mark=root/'.ferrari16-isolated.json'
    mark.write_text(json.dumps(dict(Schema=1,Purpose='FERRARI16_ISOLATED_V003_TEST_COPY',
        Proof='MANUAL_COPY_PAIR_VERIFIED_07276ab',SourceRoot=str(root.parent/'OutRun_vr'),
        TestRoot=str(root),OriginalHashes=old,RuntimePair='STOCK',ComparedSourceDll=None,
        ComparedSourceHost=None,CreatedUtc='2026-12-12T16:21:00Z')),encoding='utf-8-sig')
    scripts=[*base.glob('RUN-FERRARI16-V003-*.cmd'),base/'OPEN-ASSETTO-MANAGER.cmd',base/'MANAGE-ASSETTO-CARS.ps1']
    check(len(scripts)==8,'unsupported legacy script set')
    for src in scripts:
        (root/src.name).write_bytes(src.read_bytes().replace(b'\r\n',b'\n').replace(b'\n',b'\r\n'))
    (backup/'manifest.json').write_text(json.dumps(dict(Schema=1,Purpose='FERRARI16_ISOLATED_ROLLBACK',
        TestRoot=str(root),MarkerSha256=digest(mark),SourceSha=CONTROL,OriginalDll=old[DLL],OriginalHost=old[HOST],
        PatchedDll=digest(root/DLL),PatchedHost=digest(root/HOST),Launchers={s.name:digest(root/s.name) for s in scripts})),
        encoding='utf-8-sig')
    (kit/'AC-previous.log').write_text('unchanged')
def read_probe(root,kind):
    p=root/(kind+'.probe')
    end=time.monotonic()+8
    while not p.is_file() and time.monotonic()<end:time.sleep(.06)
    check(p.is_file(),kind+' did not start')
    items=[line.split('=',1) for line in p.read_text(encoding='utf-8').splitlines() if '=' in line]
    args=[v for k,v in items if k=='arg']
    values=dict(items)
    check(Path(values['cwd'])==root,'unexpected '+kind+' working directory')
    return values,args
def reset(root):
    (root/'qa.release').touch()
    until=time.monotonic()+4
    # Wait only for processes that have left an independently-written witness.
    for kind in ('game','host'):
        if not (root/(kind+'.probe')).exists() or (root/(kind+'.early')).exists():continue
        while time.monotonic()<until and not (root/(kind+'.exited')).exists():time.sleep(.04)
    time.sleep(.15)
    for name in ['qa.release','game.early','host.early','game.probe','host.probe','game.exited','host.exited']:
        (root/name).unlink(missing_ok=True)
def launch(root,mode,debug,stock=False,skin=False,slot=2):
    params=['--launch',mode,'--debug','on' if debug else 'off']
    params+=['--stock'] if stock else ['--car',MODEL,'--slot',str(slot)]
    if skin:params+=['--skin','red_01']
    vr=mode=='vr'
    oldlog=snap(root/'AC-Logs')
    trace=root/DATA/'launch.log'
    oldtrace=trace.read_bytes() if trace.is_file() else None
    try:
        run(root,*params)
        game,args=read_probe(root,'game')
        check(game.get('dll')=='11','game did not load installed x86 DLL witness')
        check(game.get('source')==('STOCK' if stock else 'KN5'),('silent model fallback',game))
        required={'OUTRUN_AC_MODE':mode.upper(),'OUTRUN_AC_DEBUG':'1' if debug else '',
                  'OUTRUN_AC_ALL_VIEWS':'' if stock else '1','OUTRUN_VR_LAUNCH':'1' if vr else '0',
                  'OUTRUN_VR_ASSETTO_KN5_CAR':'' if stock else MODEL,
                  'OUTRUN_VR_ASSETTO_KN5_SKIN':'red_01' if skin else '',
                  'OUTRUN_VR_ASSETTO_KN5_TEST':'' if stock else '1',
                  'OUTRUN_VR_ASSETTO_KN5_SLOT':'' if stock else str(slot),
                  'OUTRUN_EXT16_REQUEST_SLOT':'','OUTRUN_EXT16_SLOT_2':'',
                  'OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST':'0',
                  'OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST':'0' if stock else '1',
                  'OUTRUN_VR_FORCE_DISABLED':'0' if vr else '1',
                  'OUTRUN_VR_FILE_LOG':'1' if debug else '0'}
        for key,want in required.items():check(game.get(key)==want,(key,game.get(key),want))
        expected={'VR.Enabled':vr,'VR.AutoLaunchHost':vr,'VR.FileLogging':debug,
                  'VR.ExternalFerrariTest':not stock,'VR.ExternalFerrariNativeCallbackReplacement':not stock}
        if not vr:expected.update({'VR.Stereo':False,'VR.AutoEnableWhenHostPresent':False})
        if not stock:expected['VR.ExternalFerrariTestCarId']=slot
        for key,value in expected.items():
            vals=[s.split('=',1)[1].lower() for s in args if s.lower().startswith('-'+key.lower()+'=')]
            check(vals==[str(value).lower()],('missing/wrong/duplicate option',key,vals,args))
        check(not any(MODEL in s for s in args),'raw car folder present in command line')
        if vr:
            host=read_probe(root,'host')[0]
            check(host.get('host')=='11','wrong x64 VR host started')
            check(not any(host[k] for k in ('OUTRUN_AC_DEBUG','OUTRUN_AC_ALL_VIEWS','OUTRUN_VR_ASSETTO_KN5_TEST',
                  'OUTRUN_VR_ASSETTO_KN5_CAR','OUTRUN_VR_ASSETTO_KN5_SLOT','OUTRUN_VR_ASSETTO_KN5_SKIN')),
                  'game-only AC flags leaked into the host')
        else:check(not (root/'host.probe').exists(),'2D wrongly started a VR host')
        if debug:
            check(trace.is_file() and trace.stat().st_size>0,'no launcher progress log with debug on')
            if game.get('debug_helper')=='1':
                add=set(snap(root/'AC-Logs'))-set(oldlog)
                check(len(add)==1,('new diagnostic files',add))
                data=(root/'AC-Logs'/next(iter(add))).read_text('utf-8-sig')
                check('event=begin' in data and ('route='+mode.upper()) in data,'missing real diagnostic begin row')
                if not stock:
                    for key in ('car='+MODEL,'slot='+str(slot),'skin='+('red_01' if skin else 'NONE'),'allViews=1','kn5=1'):
                        check(key in data.splitlines()[0].split(),('diagnostic selection mismatch',key))
                print('PASS: game-side diagnostic',data.splitlines()[0])
        else:
            check(oldlog==snap(root/'AC-Logs'),'runtime wrote log while off')
            check(oldtrace==(trace.read_bytes() if trace.is_file() else None),'manager wrote log while off')
        print('PASS: game + dynamic DLL, parsed selection, launch contract, host presence, log toggle',mode,debug,stock,skin,flush=True)
    finally:reset(root)

VALID=['--launch','2d','--car',MODEL,'--slot','2','--debug','off']

def reject(root,*args):
    before=snap(root)
    try:
        run(root,*args,negative=True)
        check(not any((root/(kind+'.probe')).exists() for kind in ('host','game')),
              ('rejected request started child',args))
        after=snap(root)
        check(after==before,('rejected request mutated files',args,set(after.items())^set(before.items())))
    finally:
        if list(root.glob('*.probe')):reset(root)

def verify_pair(root,origin,patch,sha):
    state=root/DATA/'state.txt'
    lines=state.read_text(encoding='ascii').splitlines()
    check(sha in lines,'unbound build in installation receipt')
    for name in (HOST,DLL):
        check(digest(root/name)==digest(patch/name),name+' not updated')
        check(digest(root/DATA/'backup'/name)==origin[name],name+' not backed up')
        check(origin[name] in lines and digest(patch/name) in lines,'hash absent from receipt')
    for name in (GAME,INI):check(digest(root/name)==origin[name],name+' changed')

def upgrade(root,patch,sha,prior):
    original=snap(root)
    origin=receipt(root)
    gui(root)
    check(snap(root)==original,'opening the manager applied changes')
    if prior:run(root,'--install')
    else:launch(root,'2d',False) # No separate --install on first use.
    verify_pair(root,origin,patch,sha)
    run(root,'--check')
    run(root,'--install')
    verify_pair(root,origin,patch,sha)
    check(not (root/DATA/'launch.log').exists(),'default log should be off')
    launch(root,'vr',True,skin=True)
    launch(root,'2d',True)
    launch(root,'vr',False,stock=True)
    launch(root,'2d',False,stock=True)
    verify_pair(root,origin,patch,sha)
    (root/INI).write_bytes((root/INI).read_bytes()+b'UserEditedAfterInstall=1\r\n')
    original[INI]=digest(root/INI)
    run(root,'--restore')
    check({k:digest(root/k) for k in original}==original,'restore did not preserve original tree / edited settings')
    run(root,'--install')
    run(root,'--restore')
    check({k:digest(root/k) for k in original}==original,'second install/restore cycle changed original files')
    print('PASS: immutable settings, host+DLL backup, install/restore, source model and legacy files preserved, prior v2:',prior)

def refuse_input(root):
    reject(root,'--check')
    reject(root,'--launch','2d','--stock','--car',MODEL)
    reject(root,*VALID,'--stock')
    reject(root,*VALID,'--debug','on')
    reject(root,*VALID,'--skin','missing')
    for car,slot in [(MODEL,'29'),('..\\'+MODEL,'2'),('missing','2')]:
        reject(root,'--launch','2d','--car',car,'--slot',slot)
    kn5=root/LIB/(MODEL+'.kn5')
    gauge=root/LIB/'data'/'analog_instruments.ini'
    for file,alternate in [(kn5,'collider.kn5'),(gauge,'gauge.off')]:
        rename=file.with_name(alternate)
        file.rename(rename)
        reject(root,*VALID)
        rename.rename(file)
    size=kn5.read_bytes()
    kn5.write_bytes(b'')
    reject(root,*VALID)
    kn5.write_bytes(size)
    print('PASS: bad slot, bad skin, missing/traversal/collider-only/empty models, missing gauges, conflicting options refused before patch')

def refuse_pair(root,patch):
    for name in (GAME,DLL,HOST,INI):
        file=root/name
        content=file.read_bytes()
        file.unlink()
        reject(root,*VALID)
        file.write_bytes(b'')
        reject(root,*VALID)
        file.write_bytes(content)
    for name in (GAME,DLL,HOST):
        file=root/name
        content=file.read_bytes()
        file.write_bytes(content+b'corrupt')
        reject(root,*VALID)
        if name!=GAME:
            shutil.copyfile(patch/name,file)
            reject(root,*VALID)
        file.write_bytes(content)
        link=root/(name+'.other')
        os.link(file,link)
        reject(root,*VALID)
        link.unlink()
    print('PASS: absent, empty, unexpected, linked or mismatched pair refused; no partial update')

def refuse_bad_header(root):
    kn5=root/LIB/(MODEL+'.kn5')
    expected=kn5.read_bytes()
    check(expected[:10]==b'sc6969\x06\0\0\0','fixture must be a complete KN5 v6')
    failed=[]
    for name,invalid in [('garbage',bytes(32)),('version',b'sc6969\x07\0\0\0'+bytes(32)),
                         ('truncated v6',expected[:12]),('short body',expected[:35]),
                         ('over 128 MiB',expected),('wrong name without LOD',None),
                         ('wrong name blank LOD',None)]:
        here=shutil.copytree(root,root.parent/('bad '+name))
        model=here/LIB/kn5.name
        if invalid is None:model.rename(model.with_name('wrong_name.kn5'))
        else:model.write_bytes(invalid)
        if name=='over 128 MiB':
            with open(model,'ab') as f:f.truncate(128*1024*1024+1)
        if name=='wrong name blank LOD':
            (model.parent/'data'/'lods.ini').write_bytes(b'\xef\xbb\xbf \r\n')
        try:reject(here,*VALID)
        except RuntimeError as ex:
            failed.append(name)
            print('FAILED preflight:',name,ex,flush=True)
        else:print('PASS: refused',name,flush=True)
    check(not failed,('unsupported files accepted by launcher',failed))

def tamper(root,stock):
    run(root,'--install')
    for item in (root/DATA/'state.txt',root/DATA/'backup'/HOST,root/DATA/'backup'/DLL,root/HOST,root/DLL):
        expected=item.read_bytes()
        item.write_bytes(expected+b'changed')
        for args in [('--check',),('--restore',),VALID]:reject(root,*args)
        item.write_bytes(expected)
    shutil.copyfile(stock/DLL,root/DLL)
    reject(root,'--check')
    reject(root,*VALID)
    run(root,'--restore')
    check(receipt(root)==receipt(stock),'recognized torn install did not restore')
    print('PASS: corrupted receipt, backup or live bytes block mutation; torn recognized pair explicit restore only')

def rollback(root):
    import stat
    before=receipt(root)
    (root/HOST).chmod(stat.S_IREAD)
    try:
        run(root,'--install',negative=True)
        check(receipt(root)==before,'second-file failure left a mixed pair!')
        check(digest(root/DATA/'backup'/DLL)==before[DLL],'no rollback witness on second-file failure')
        check(not list((root/DATA).glob('*.tmp')),'temporary data left behind')
    finally:
        (root/HOST).chmod(stat.S_IWRITE)
        if (root/DATA/'backup'/HOST).exists():(root/DATA/'backup'/HOST).chmod(stat.S_IWRITE)
    run(root,'--install')
    run(root,'--restore')
    check(receipt(root)==before,'retry did not restore previous pair')
    print('PASS: real second-file read-only failure rolls back the first replacement; retry succeeds')

def process_failures(root):
    run(root,'--install')
    for kind in ('game','host'):
        (root/(kind+'.early')).touch()
        try:
            run(root,'--launch','vr' if kind=='host' else '2d','--stock',negative=True)
            read_probe(root,kind)
            other='host' if kind=='game' else 'game'
            check(not (root/(other+'.probe')).exists(),'other process started unexpectedly')
        finally:reset(root)
    try:
        run(root,*VALID)
        p=read_probe(root,'game')[0]['pid']
        run(root,'--restore',negative=True)
        run(root,*VALID,negative=True)
        check(p==read_probe(root,'game')[0]['pid'],'launched second game')
    finally:reset(root)
    run(root,'--restore')
    print('PASS: host/game immediate exit, concurrent game launch and restore-while-live refused')

def catalog(root):
    # Use an alternate model selected via LOD_0, not the fallback basename.
    (root/LIB/(MODEL+'.kn5')).rename(root/LIB/'main_body.kn5')
    (root/LIB/'data'/'lods.ini').write_bytes(b'[LOD_0]\r\nFILE=main_body.kn5\r\nIN=0\r\nOUT=150\r\n')
    for mode in ['2d','vr']:
        for slot in [*range(15),28]:
            launch(root,mode,False,skin=(slot%2==0),slot=slot)
    print('PASS: 2 modes x 16 remaps x 30 retail IDs, LOD_0, both dashboard needles, optional DDS override and embedded fallback')

def gui_play(root):
    from ui_click import exercise
    (root/'ExternalCars').rename(root/'parked')
    exercise(root,LAUNCHER,sterile(),read_probe,reset)

def retry_after_game_exit(root,delayed=False):
    # Match a field failure with no retail window: the prewarmed host has
    # no game to attach to and won't leave by itself before this retry.
    # Crucially, do NOT signal qa.release until after the user's retry.
    run(root,'--install')
    (root/'game.early').touch()
    if delayed:(root/'game.delay').touch()
    try:
        run(root,'--launch','vr','--stock',negative=True)
        read_probe(root,'host')
        read_probe(root,'game')
        (root/'game.early').unlink()
        (root/'game.delay').unlink(missing_ok=True)
        (root/'game.probe').unlink()
        try:run(root,'--launch','2d','--stock')
        except RuntimeError:
            print('FAILED: retry blocked after early game exit; prewarmed host not reaped',flush=True)
            raise
        check(read_probe(root,'game')[0].get('OUTRUN_AC_MODE')=='2D','retry did not start desktop')
    finally:reset(root)
    run(root,'--restore')
    print('PASS: VR game exit before first window -> 2D retry + restore, delayed 1200ms:',delayed,flush=True)

def keep_independent_host(root):
    # A different running host must cause a refusal, never a cleanup.
    other=root.parent/'independent host'
    other.mkdir()
    shutil.copyfile(root/HOST,other/HOST)
    proc=sp.Popen([str(other/HOST)],cwd=other,env=sterile(),stdout=sp.DEVNULL,stderr=sp.DEVNULL)
    try:
        check(read_probe(other,'host')[0]['pid']==str(proc.pid),'unrelated host fixture not running')
        reject(root,'--launch','vr','--stock')
        reject(root,'--launch','2d','--stock')
        check(proc.poll() is None,'manager killed a host it did not start')
    finally:
        reset(other)
        check(proc.wait(timeout=6)==0,'external host did not end normally')
    print('PASS: unrelated existing host remained alive, and no patch or new game launched',flush=True)

def main(src,sha,control):
    check_src(control,CONTROL)
    check_src(src,sha)
    tmp,stock,patch=compile_fixture(src)
    exe=build(src,sha,tmp,stock,patch)
    cases=[]
    def case(name,task,prior=False):
        import traceback
        root=shutil.copytree(stock,tmp/name)
        shutil.copyfile(exe,root/LAUNCHER)
        if prior:legacy(root,control/'tools/ferrari16')
        print('TEST:',ascii(name),flush=True)
        try:
            task(root)
            cases.append([name,True])
        except Exception:
            traceback.print_exc()
            if list(root.glob('*.probe')): reset(root)
            cases.append([name,False])
    case('OutRun_vr',lambda r:reject(r,*VALID))
    case('한글 사용자 & (게임) !',lambda r:upgrade(r,patch,sha,False))
    case('OutRun_vr_1',lambda r:upgrade(r,patch,sha,True),True)
    case('invalid inputs',refuse_input)
    case('pair admission',lambda r:refuse_pair(r,patch))
    case('restore and tamper',lambda r:tamper(r,stock))
    case('transaction rollback',rollback)
    case('process checks',process_failures)
    case('early VR game exit then immediate retry',retry_after_game_exit)
    case('delayed VR game exit then immediate retry',lambda r:retry_after_game_exit(r,True))
    case('unrelated VR host',keep_independent_host)
    case('GUI 실제 실행',gui_play)
    case('invalid KN5 header',refuse_bad_header)
    case('16 slots and 30 aliases',catalog)
    print('RESULTS',json.dumps(cases),flush=True)
    if os.getenv('GITHUB_STEP_SUMMARY'):
        with open(os.environ['GITHUB_STEP_SUMMARY'],'a',encoding='utf8') as stream:
            print('### Windows AC field QA\nCandidate: '+sha+'\n\nSynthetic x86 game / DLL and x64 host. Not real gameplay or VR visibility.\n',file=stream)
            for name,ok in cases: print('- '+('PASS' if ok else 'FAIL')+': '+name,file=stream)
    check(all(ok for name,ok in cases),[name for name,ok in cases if not ok])
    print('PASS: all Windows portable-manager cases',sha)
if __name__=='__main__':
    main(Path(sys.argv[1]).resolve(),sys.argv[2],Path(sys.argv[3]).resolve())
