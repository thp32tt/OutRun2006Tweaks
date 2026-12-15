"""Isolated source wiring and real Win32 process test. No game, GPU or mods required."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
def source(file):
    return (ROOT / "src" / file).read_text(encoding="utf-8-sig")

def release(dll,sha):
    # The smoke fixture defines a build ID explicitly. Ensure cmkr also puts
    # the actual checked-out identity into the shipped DLL, not "unknown".
    raw=Path(dll).read_bytes()
    assert len(sha)==40 and set(sha)<=set("0123456789abcdef")
    for text in (sha[:12],"event=begin build=","route=%s","D3D_INIT_FAILED",
                 "KN5_NO_EXTERIOR_BODY","KN5_VISUAL_UNSUPPORTED_PNG","SKIN_UNMATCHED",
                 "GEAR_VEC3","GEAR_OMITTED","KN5_GEAR_VECTOR_P%u_C%u",
                 "CPU_READY","GPU_FAILED","GPU_READY","PRIVATE_STAGE_COMPLETE",
                 "VR_START65","VR_GOAL","PREVIEW_EDGE_NOT_VERIFIED",
                 "CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED","KN5_RANGE_READ_FAILED",
                 "KN5_MEMORY_BUDGET_USED_","KN5_D3D9_OUT_OF_VIDEO_MEMORY",
                 "model=%d menuVariant=%d assetSlot=%d camera=%d",
                 "owner=%s menuVariant=%d assetSlot=%d match=%d"):
        assert text.encode("ascii") in raw, "missing game diagnostic marker: "+text
    assert b"KN5_BODY_TOO_LARGE_BYTES_" not in raw, "old KN5 file-size rejection leaked into release"
    for key in ("OUTRUN_AC_DEBUG","OUTRUN_AC_MODE","OUTRUN_AC_ALL_VIEWS",
                "OUTRUN_VR_ASSETTO_KN5_CAR","OUTRUN_VR_ASSETTO_KN5_SLOT","OUTRUN_VR_ASSETTO_KN5_SKIN"):
        assert key.encode("utf-16le") in raw,key
    print("AC_DIAG_RELEASE_BINARY_PASS",sha[:12])

def wiring():
    assert "#define OUTRUN_AC_DEBUG_IDENTITY 1" in source("vr/game/ac_runtime_diagnostics.hpp")
    overlay = source("overlay/hooks_overlay.cpp")
    overlay = overlay.split("static void D3DInit(",1)[1].split("inline static SafetyHookMid",1)[0]
    assert overlay.index("AcDebug::Begin(") < overlay.index("if (ctx.eax == 0)")
    assert "AcDebug::" not in source("dllmain.cpp")
    loader = source("vr/game/dino_external_d3d9.hpp")
    for stage in ("REQUEST","CPU_FAILED","CPU_READY","GPU_FAILED","GPU_READY"):
        assert 'AcDebug::Load("'+stage+'"' in loader, stage
    hok = source("hooks_graphics.cpp")
    preview=hok.split("if(AcEnabled()&&!OutRunVR::AcPreview::Install(",1)[1].split("#endif",1)[0]
    assert 'AcEvent(-1,-1,"STOCK","PREVIEW_EDGE_NOT_VERIFIED")' in preview
    block = hok.split("auto fallback=[&](const char* reason",1)[1].split("original(player",1)[0]
    assert block.index("AcDebug::Fallback(")<block.index("if(Settings::VRExternalFerrariDiag)")
    assert "AcDebug::View(" in hok and "AcDebug::Result(" in hok
    r7 = source("vr/d3d9/stereo_renderer_r7.inc")
    pair = r7.split("void R7ReportNativePair(",1)[1].split("template<class T>",1)[0]
    assert pair.index("AcDebug::Pair(")<pair.index("if(!Settings::VRExternalFerrariDiag")
    assert "R7NativeCompletedVehicle" in pair and "R7StagedVehicle,R7NativePublicationInput,R7NativePublicationRaster" in pair
    assert "AcDebug::Device(" in r7 and "D3DERR_DEVICELOST" in r7 and "TEMPORARIES_RELEASE" in source("overlay/hooks_overlay.cpp")
    print("AC_DIAG_RUNTIME_WIRING_PASS")

def file_gate():
    """Compile the production reader, including its real handle checks, for x86."""
    gpu=source("vr/game/dino_external_d3d9.hpp")
    reader=gpu[gpu.index("    static bool ReadFile("):gpu.index("    template<class Current>",gpu.index("    static bool ReadFile("))]
    cpp=r'''
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cassert>
#include <cstdlib>
#include "external_car_kn5_source.hpp"
using namespace OutRunVR::DinoSidecar;
struct AcDiagnosticReadFixture {
''' + reader + r'''
};
int wmain(int argc,wchar_t** argv){
    assert(argc==5);
    std::vector<std::uint8_t> bytes{42};
    std::uint64_t observed=777;
    const auto limit=std::wcstoul(argv[2],nullptr,10);
    const bool ok=AcDiagnosticReadFixture::ReadFile(argv[1],bytes,true,36u,limit,&observed);
    assert(observed==std::wcstoull(argv[3],nullptr,10));
    assert(ok==(argv[4][0]==L'1'));
    if(ok)assert(bytes.size()==observed);
    else assert(bytes.size()==1&&bytes.front()==42);
}
'''
    with tempfile.TemporaryDirectory(prefix="AC size ") as base:
        app=Path(base).resolve()
        (app/"read.cpp").write_text(cpp,encoding="utf-8")
        subprocess.run(["cl","/nologo","/std:c++17","/EHsc","/W4",
                        "/I"+str(ROOT/"src/vr/game"),"read.cpp","/Fe:read.exe"],
                        cwd=app,check=True)
        path=app/"synthetic.kn5"
        cap=128*1024*1024
        def check(limit,observed,accepted):
            subprocess.run([str(app/"read.exe"),str(path),str(limit),str(observed),str(int(accepted))],
                           cwd=app,check=True,timeout=10)
        check(cap,0,False)  # missing path
        for length,limit,accepted in ((35,cap,False),(36,cap,True),(4096,4096,True),
                                      (4097,4096,False),(cap+1,cap,False)):
            with path.open("wb") as handle:
                handle.truncate(length)
            check(limit,length,accepted)
        os.link(path,app/"alias.kn5")
        check(cap,0,False)  # hard link fails before exposing a size
        print("AC_DIAG_WIN32_SIZE_PASS missing, 35/36, exact +1, 128MiB+1, hard-link refusal")


def smoke(exe):
    with tempfile.TemporaryDirectory(prefix="AC diagnostic ") as temp:
        work = Path(temp)
        app = work/"game code"
        app.mkdir()
        child = app/"ACGameSmoke.exe"
        shutil.copy2(exe,child)
        logs = app/"AC-Logs"
        def invoke(value=None, route="2D", car="f50_red", mode=None, skin="red-white", reject=True):
            env = {k:v for k,v in os.environ.items() if not k.upper().startswith("OUTRUN_")}
            if value is not None:
                env["OUTRUN_AC_DEBUG"]=value
            env.update(OUTRUN_AC_MODE=mode or route, OUTRUN_VR_LAUNCH="1" if route=="VR" else "0",
                       OUTRUN_AC_ALL_VIEWS="1", OUTRUN_VR_ASSETTO_KN5_TEST="1",
                       OUTRUN_VR_ASSETTO_KN5_CAR=car, OUTRUN_VR_ASSETTO_KN5_SLOT="2",
                       OUTRUN_VR_ASSETTO_KN5_SKIN=skin)
            args=[str(child),route]+(["reject-preview"] if reject else [])
            subprocess.run(args,cwd=work,env=env,check=True,timeout=20)
            assert not (work/"AC-Logs").exists(), "must not use current directory"
        for v in (None,"","0","10","yes","1 "):
            invoke(v)
            assert not logs.exists(),v
        logs.write_text("sentinel")
        invoke("1")
        assert logs.read_text()=="sentinel"
        logs.unlink()
        # A directory junction below the game must not redirect saved logs.
        outside=work/"elsewhere"
        outside.mkdir()
        subprocess.run(["cmd.exe","/d","/c","mklink","/J",str(logs),str(outside)],check=True)
        invoke("1")
        assert not list(outside.iterdir())
        logs.rmdir()
        previous={}
        for route,car,mode,skin,encoded in (
            ("2D","f50_red","2D","red-white","red-white"),
            ("2D","f50_red","2D","01 - red","01+-+red"),
            ("VR","f50_red","VR","Red. 01","Red.+01"),
            ("2D","private/secret","VR","private/secret","INVALID"),
        ):
            invoke("1",route,car,mode,skin)
            added=set(logs.glob("AC-*.log"))-set(previous)
            assert len(added)==1
            log=added.pop()
            raw=log.read_bytes()
            assert len(raw)<128*1024
            text=raw.decode("ascii")
            assert text.count("event=begin")==1 and text.startswith("event=begin build=")
            assert "build=UNKNOWN" not in text and "build=unknown" not in text
            refusal=[row for row in text.splitlines() if row.startswith("event=result ") and
                     "status=STOCK detail=PREVIEW_EDGE_NOT_VERIFIED source=NONE carId=-1" in row]
            assert len(refusal)==1 and text.splitlines()[1]==refusal[0]
            assert "OTHER_EARLY_DETAIL" not in text
            assert text.count("status=GEAR_")==1 and "status=GEAR_VEC3 detail=KN5_GEAR_VECTOR_P3_C4 " in text
            first=text.splitlines()[0]
            for term in ("route="+route,"requested="+mode,"car="+("INVALID" if "/" in car else car),
                         "slot=2","skin="+encoded,"allViews=1","kn5=1"):
                assert term in first,(term,first)
            for term in ("event=view","camera=1","camera=2","event=fallback","DIRECTGPU_NOT_READY",
                         "event=result","REPLACED","CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED",
                         "event=pair","event=device","DEVICE_LOST","hr=0x88760868","RESET_BEGIN",
                         "event=images","status=SKIN_UNMATCHED","status=SKIN_MATCHED","status=EMBEDDED",
                         "references=5 skinMatches=0 embeddedPng=1","references=5 skinMatches=1 embeddedPng=0",
                         "detail=KN5_VISUAL_UNSUPPORTED_PNG ","detail=KN5_VISUAL_UNSUPPORTED_DDS ",
                         "event=load","GPU_READY","KN5_GAUGE_MISSING_BINDINGS","REDACTED"):
                assert term in text, (term,text)
            views=[dict(field.split("=",1) for field in row.split()) for row in text.splitlines()
                   if row.startswith("event=pair ") and " camera=" in row]
            assert all(row["hmd"]=="UNTESTED" and row["detail"]=="VR_PLAYER" and
                       row["carId"]==row["menuVariant"] and row["assetSlot"]=="2" for row in views)
            assert [(row["status"],row["model"],row["menuVariant"],row["camera"]) for row in views]==([
                ("CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED","0","2","0"),
                ("CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED","0","2","1"),
                ("STOCK_RESERVE_SHARED_FRAME_PUBLISHED","0","2","1"),
                ("CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED","0","2","2"),
                ("CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED","15","17","2"),
            ] if route=="VR" else []),views
            identity=[row.split(" requested=")[-1] for row in text.splitlines() if row.startswith("event=identity ")]
            assert identity==[
                "2 model=0 kind=0 lane=0 vm=1 owner=PLAYER menuVariant=2 assetSlot=2 match=1",
                "2 model=0 kind=0 lane=0 vm=1 owner=PREVIEW menuVariant=2 assetSlot=2 match=1",
                "0 model=0 kind=0 lane=0 vm=1 owner=PLAYER menuVariant=2 assetSlot=2 match=0",
                "2 model=15 kind=15 lane=3 vm=1 owner=PLAYER menuVariant=17 assetSlot=2 match=1",
                "2 model=0 kind=15 lane=0 vm=1 owner=PLAYER menuVariant=2 assetSlot=2 match=0",
                "2 model=2 kind=2 lane=0 vm=1 owner=PLAYER menuVariant=7 assetSlot=7 match=0",
                "2 model=0 kind=0 lane=2 vm=1 owner=PLAYER menuVariant=2 assetSlot=2 match=1",
                "2 model=0 kind=0 lane=0 vm=2 owner=PLAYER menuVariant=2 assetSlot=2 match=1"],identity
            assert "private" not in text and "secret" not in text and "event_begin" in text
            assert len(text.splitlines())<80
            assert all(row.startswith("event=") for row in text.splitlines())
            previous[log]=raw
        invoke("1",reject=False)
        added=set(logs.glob("AC-*.log"))-set(previous)
        assert len(added)==1
        log=added.pop()
        raw=log.read_bytes()
        assert b"event=begin" in raw and b"PREVIEW_EDGE_NOT_VERIFIED" not in raw and b"OTHER_EARLY_DETAIL" not in raw
        previous[log]=raw
        invoke("0")
        assert set(logs.iterdir())==set(previous)
        assert all(path.read_bytes()==value for path,value in previous.items())
        print("AC_DIAG_WIN32_PROCESS_PASS off/malformed, blocked path/junction, VR/2D, privacy, persistence, bounded concurrency")

if __name__=="__main__":
    if len(sys.argv)==4 and sys.argv[1]=="--release":
        release(sys.argv[2],sys.argv[3])
    else:
        wiring()
        if len(sys.argv)>1:
            smoke(Path(sys.argv[1]).resolve(strict=True))
            file_gate()
