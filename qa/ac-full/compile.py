"""Build tiny, native x86 game and DLL and x64 host as field-test witnesses."""
from pathlib import Path
import os, subprocess as sp, tempfile
HERE=Path(__file__).resolve().parent
DLL='dinput8.dll'; HOST='outrun-vr-host.exe'; GAME='OR2006C2C.exe'; INI='OutRun2006Tweaks.ini'
def check(ok,reason):
    if not ok: raise RuntimeError(str(reason))
def compile_fixture(src,red=False):
    check(os.name=='nt' and os.getenv('GITHUB_ACTIONS')=='true' and os.getenv('RUNNER_ENVIRONMENT')=='github-hosted','hosted Windows only')
    tmp=Path(tempfile.mkdtemp(prefix='acfield-',dir=os.environ['RUNNER_TEMP']))
    stock,patch=tmp/'stock',tmp/'new'
    stock.mkdir();patch.mkdir()
    vswhere=Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs=sp.check_output([str(vswhere),'-latest','-products','*','-requires',
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-property','installationPath'],text=True).strip()
    vc=Path(vs)/'VC/Auxiliary/Build/vcvarsall.bat'
    check(vc.is_file(),'missing MSVC')
    (tmp/'pair.cpp').write_text('extern "C" int __cdecl QaIdentity() {return QA_PAIR;}\n',encoding='ascii')
    (tmp/'pair.def').write_text('LIBRARY dinput8\nEXPORTS\n  QaIdentity\n',encoding='ascii')
    for arch in ('x86','x64'):
        cl=f'cl /nologo /EHsc /utf-8 /std:c++20 /MT /bigobj /I"{src}" /D_CRT_SECURE_NO_WARNINGS'
        probe=f'"{HERE/"probe.cpp"}"'
        lines=['@echo off',f'call "{vc}" {arch} >nul || exit /b 2']
        if arch=='x86':
            # A game witness creates no window; exclude any temporary console
            # from the launcher's first-window/early-exit detection.
            subsystem='' if red else '/link /SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup'
            lines+=[f'{cl} /DQA_GAME {" /DQA_RED" if red else ""} {probe} /Fe:stock\\{GAME} {subsystem} || exit /b 3']
            lines += [f'{cl} /LD /DQA_PAIR={n} pair.cpp /Fe:{folder}\\{DLL} /link /DEF:pair.def || exit /b 4'
                      for folder,n in [('stock',7),('new',11)]]
        else:
            lines += [f'{cl} /DQA_HOST={n} {probe} /Fe:{folder}\\{HOST} || exit /b 5'
                      for folder,n in [('stock',7),('new',11)]]
        (tmp/'compile_fixture.cmd').write_text('\n'.join(lines+['exit /b 0','']),encoding='ascii')
        sp.run([os.environ['COMSPEC'],'/d','/v:off','/c','compile_fixture.cmd'],cwd=tmp,check=True,timeout=125)
    (stock/INI).write_bytes(b'[VR]\r\nWorldScale=1.125\r\nFileLogging=false\r\n')
    sp.run([str(stock/GAME),'--generate'],cwd=stock,check=True,timeout=10)
    if red:
        probe_env=dict(os.environ,OUTRUN_VR_ASSETTO_KN5_TEST='1',OUTRUN_VR_ASSETTO_KN5_SLOT='2',
                       OUTRUN_VR_ASSETTO_KN5_CAR='ferrari_f50_1995')
        r=sp.run([str(stock/GAME),'--red'],cwd=stock,env=probe_env,capture_output=True,timeout=15)
        print(r.stdout.decode('utf8','replace'))
        check(r.returncode==17 and r.stdout.count(b'accepted=0')==17 and r.stdout.count(b'accepted=1')==1,
              ('baseline control mismatch',r.returncode,r.stderr))
        hooks=(src/'src/hooks_graphics.cpp').read_text(encoding='utf-8-sig')
        check('camera->cam_mode_34A==1' in hooks and 'NATIVE_MODE_NOT_ONE' in hooks,'wrong control hook')
        check(not (src/'tools/ac_portable/build.py').exists(),'wrong baseline')
        print('EXPECTED_RED: 17/18 policy requests denied on the old path despite a parsed KN5; no native launcher. Camera codes 0..7 are input probes, -1 is menu; not an assertion that every code is used by this game.')
    return tmp,stock,patch
if __name__=='__main__':
    import sys
    compile_fixture(Path(sys.argv[1]).resolve(),red=True)
