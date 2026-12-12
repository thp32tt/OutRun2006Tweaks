"""Cold-start liveness and ownership, using actual selected production methods.
Compile unchanged game-facing AcRenderMono, AcOwnerCurrent, AcPreviewWorld,
PrepareManagedMono and AcMonoRaster against bounded in-memory substitutes.
The fake GPU signals one three-vertex draw; this is not a pixel or device test.
"""
import subprocess as sp, tempfile, sys
from pathlib import Path

CONTROL='222506f7f383b610c73aa41e17d4b7f32776e50c'
PARTIAL_CONTROL='d74e614a4ed124bc8a16bd2b8b61cc7c5ce69861'
def member(src,name):
    start=src.index(name)
    level=0
    for i in range(src.index('{',start),len(src)):
        if src[i]=='{':level+=1
        if src[i]=='}':
            level-=1
            if not level:return src[start:i+1]
    raise ValueError(name)
def compile_and_run(root,sha,red):
    assert sp.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip()==sha
    graphics=(root/'src/hooks_graphics.cpp').read_text('utf8')
    headers=root/'src/vr/game'
    gpu=(headers/'dino_external_d3d9.hpp').read_text('utf8')
    mono=(headers/'ac_mono_raster.hpp').read_text('utf8')
    body=member(graphics,'static void AcRenderMono(')
    prepare=member(gpu,'bool PrepareManagedMono(') if 'bool PrepareManagedMono(' in gpu else ''
    if not red and (not prepare or 'body.PrepareManagedMono(' not in body):
        raise ValueError('candidate no longer exercises shared cold prepare method')
    code=Path(__file__).with_name('mono.cpp.in').read_text('utf8')
    for tag,fragment in [('RASTER',mono[mono.index('namespace OutRunVR::'):]),
                         ('PREPARE',prepare),('HOOK',body),
                         ('OWNER',member(graphics,'static bool AcOwnerCurrent(')),
                         ('WORLD',member(graphics,'static D3DMATRIX AcPreviewWorld(')),
                         ('ENABLED',member(graphics,'static bool AcEnabled(')),
                         ('TICKET',member(gpu,'struct ExternalVehicleStageInput {')+';'),
                         ('PUBLISH',member(graphics,'static bool NativePublicationTicketCurrent(')),
                         ('CURRENT',member(graphics,'static bool NativeReplacementTicketCurrent(')),
                         ('EYE',member(gpu,'struct IsolatedEyeRaster {')+';')]:
        assert '@'+tag+'@' in code
        code=code.replace('@'+tag+'@',fragment)
    with tempfile.TemporaryDirectory() as d:
        src=Path(d)/'unit.cpp'
        src.write_text(code,'utf8')
        unit=Path(d)/'unit'
        sp.run(['g++','-std=c++20','-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all',
                '-I',str(root/'src'),str(src),'-o',str(unit)],timeout=90,check=True)
        p=sp.run([str(unit)],timeout=15,capture_output=True,text=True)
        print(sha,p.returncode,p.stdout,p.stderr,flush=True)
        if red=='partial':
            assert p.returncode==18 and 'cooldown=120' in p.stdout
            print('EXPECTED_RED: partial mono mesh failure lost its quarantine despite unchanged resources')
        elif red:
            assert p.returncode==17 and 'reads=0' in p.stdout and 'stock=8' in p.stdout
            print('EXPECTED_RED: cold AcRenderMono made no loader progress in eight callbacks')
        elif p.returncode!=0 or 'PASS: AcRenderMono' not in p.stdout:raise RuntimeError('mono contract rejected')
if __name__=='__main__':
    compile_and_run(Path(sys.argv[1]).resolve(),CONTROL,True)
    compile_and_run(Path(sys.argv[4]).resolve(),PARTIAL_CONTROL,'partial')
    compile_and_run(Path(sys.argv[2]).resolve(),sys.argv[3],False)
