"""Windows CI, Win32 MSVC environment: native launch -> real KN5 file reader.

The manager is built via --fixture to pin this disposable x86 probe as the
game. Only production headers do model selection, file checks and decoding.
Does not use, package or pretend to test the retail game, D3D9 or a headset.
"""
from pathlib import Path
import hashlib
import os
import subprocess as sp
import sys
import tempfile
import time


TESTS = Path(__file__).resolve().parent
REPO = TESTS.parent
INCLUDE = REPO / "src/vr/game"


def driver():
    # Use exactly the analytical geometry/DDS generator used by the worker and
    # mock GPU smoke. Do not link its I/O overrides into this Windows test.
    common = (TESTS / "external_car_kn5_test.cpp").read_text(encoding="utf8")
    whole = (TESTS / "kn5_wholecar_fixture.inc").read_text(encoding="utf8")
    return (PRELUDE + common[common.index("namespace {"):common.index("unsigned checks=0;")]
            + "}\n" + whole[whole.index("namespace TestCar {"):whole.index("struct Seen {")]
            + whole[whole.index("std::uintmax_t saveLarge("):whole.index("void run() {")]
            + "}\n" + MAIN)


PRELUDE = r"""
#include "external_car_kn5_source.hpp"
#include "external_car_kn5_skin.hpp"
#include "ac_vehicle_identity.hpp"
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <cstdlib>
using namespace OutRunVR::DinoSidecar;
namespace fs=std::filesystem;
#undef assert
#define assert(check) do { if(!(check)) throw std::runtime_error(#check); } while(false)
"""

MAIN = r"""
static bool ini(const fs::path& path,std::size_t max,Bytes& data){
    if(path.extension()!=".ini"||fs::file_size(path)>max)return false;
    std::ifstream f(path,std::ios::binary);
    data.resize(static_cast<std::size_t>(fs::file_size(path)));
    f.read(reinterpret_cast<char*>(data.data()),static_cast<std::streamsize>(data.size()));
    return f.good();
}
int main(int argc,char** argv) try {
    static_assert(sizeof(void*)==4,"run vcvars32 before this test");
    const auto game=fs::current_path();
    const auto car=game/"ExternalCars"/"AssettoCorsa"/"Cars"/"qa_wholecar";
    const auto expected=car/"qa_wholecar.kn5";
    const std::string flag=argc>1?argv[1]:"";
    if(flag=="--write-v5" || flag=="--write-v6"){
        const bool selected=flag=="--write-v6";
        fs::create_directories(car/"data");
        TestCar::Shape shape(selected?6:5,true,!selected);
        if(!selected)embedded(shape,3,samplePng()); // v5: dual cabin and embedded detail after 128 MiB
        // v5 remains a clean control. v6 uses two recoverable manager LUTs.
        if(selected)shape.analog="[SPEED_INDICATOR]\nLUT=(200=100|0=10|100=40|100=40)\n"
                                 "[RPM_INDICATOR]\nLUT=(0=20|3000=50|3000=50|7500=140)\n";
        std::ofstream(car/"data"/"analog_instruments.ini",std::ios::binary)<<shape.analog;
        if(selected)std::ofstream(car/"data"/"digital_instruments.ini",std::ios::binary)
            <<"[ITEM_0]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\nPOSITION=0,0.03\nCOLOR=255,128,24,255\n";
        const auto bytes=selected?TestCar::saveSelected4K(expected,shape):TestCar::saveLarge(expected,shape);
        assert(bytes>134217728u);
        return 0;
    }
    const bool negative=flag=="--trailing"||flag=="--truncated";
    for(int native:{0,15,1,16,2,17,27,28}){
        const bool f50=native==0||native==15;
        const auto variant=AcMenuVariant(native);
        const auto source=Kn5Source::Choose(L"1",L"2",L"qa_wholecar",true,variant);
        assert(AcNativeSelected(native,native,2)==f50);
        assert(source.kind==(f50?Kn5Source::Kind::Manager:Kn5Source::Kind::Rejected));
    }
    const auto launch=negative?Kn5Source::Choose(L"1",L"2",L"qa_wholecar",true,AcMenuVariant(15)):
        Kn5Source::Choose(_wgetenv(L"OUTRUN_VR_ASSETTO_KN5_TEST"),_wgetenv(L"OUTRUN_VR_ASSETTO_KN5_SLOT"),
                          _wgetenv(L"OUTRUN_VR_ASSETTO_KN5_CAR"),true,AcMenuVariant(0),_wgetenv(L"OUTRUN_VR_ASSETTO_KN5_SKIN"));
    assert(launch.kind==Kn5Source::Kind::Manager);
    if(!negative){
        assert(_wgetenv(L"OUTRUN_AC_MODE")&&std::wstring(_wgetenv(L"OUTRUN_AC_MODE"))==L"2D");
        assert(_wgetenv(L"OUTRUN_AC_DEBUG")&&std::wstring(_wgetenv(L"OUTRUN_AC_DEBUG"))==L"1");
        assert(_wgetenv(L"OUTRUN_AC_ALL_VIEWS")&&std::wstring(_wgetenv(L"OUTRUN_AC_ALL_VIEWS"))==L"1");
    }
    fs::path body;Kn5DataFiles config;std::string error;
    if(!ResolveAssettoKn5(game,body,config,error,ini,launch))throw std::runtime_error(error);
    assert(body==expected&&fs::file_size(body)>134217728u);
    Kn5Source::BodyFile input;
    assert(input.Open(body));
    assert(input.Source().length==fs::file_size(body));
    Kn5TextureOverride visual;Model model;
    Kn5VisualImages images{};images.decodePng=&Kn5Skin::DecodePng;
    Kn5Gauges::ManagerDials dials;
    const bool ok=ParseExternalKn5Stream(input.Source(),model,error,config,&visual,&images,&dials);
    if(negative){
        assert(!ok&&model.meshes.empty()&&model.textures.empty());
        assert(error==(flag=="--trailing"?"KN5_TRAILING_DATA":"KN5_TRUNCATED"));
        return 0;
    }
    if(!ok)throw std::runtime_error(error);
    assert(model.acVisual&&model.dashboardEnabled&&model.meshes.size()==17u);
    assert(images.references==5u&&!images.skinMatches);
    assert(!dials.staticMask&&DashboardNeedleMask(model.dashboardBindings.data(),model.dashboardBindings.size())==DashboardBothNeedles);
    if(!images.embeddedPng){
        assert(dials.gear.omitted&&dials.gear.position==2&&dials.gear.color==4);
        assert(dials.notes[0][0]&&dials.notes[1][0]&&model.dashboardBindings.size()==2u);
        const auto sample=SanitizeDashboardTelemetry(150.f,5250,4);
        for(const auto& dial:model.dashboardBindings){
            const float degrees=dial.kind==DashboardKind::SpeedNeedle?70.f:95.f;
            assert(std::abs(DashboardAngle(dial,sample)-degrees*.01745329252f)<2e-6f);
        }
    }else assert(!dials.gear.report()&&!dials.notes[0][0]&&!dials.notes[1][0]);
    if(images.embeddedPng){
        const auto& material=model.acMaterials.at(model.meshes.at(0).material);
        const auto& png=model.textures.at(material.detail);
        assert(png.width==2&&png.height==2&&png.mips==1&&png.format==TextureFormat::ARGB32);
        assert(U32(png.dds.data()+128)==0x280a141eu&&U32(png.dds.data()+140)==0x2b0d1721u);
    }
    assert(model.vertices==228u&&model.triangles==274u&&model.textures.size()==5u);
    unsigned mask=0,large=0;
    for(const auto& mesh:model.meshes)for(const auto& v:mesh.vertices){
        const auto tag=unsigned(std::lround(v.u*64));assert(tag>=1&&tag<=17);
        mask|=1u<<tag;
    }
    assert(mask==0x3fffeu);
    for(const auto& t:model.textures)if(t.width==4096u){
        assert(t.height==4096u&&t.format==TextureFormat::ARGB32&&t.dds.size()==67108992u);
        ++large;
    }
    // Stay alive through the manager's healthy-child gate, then publish a
    // receipt only after the production reader completed and all checks held.
    Sleep(1200);
    std::ofstream("decoded.tmp")<<input.Source().length<<" "<<large<<" "<<mask<<" "<<images.embeddedPng<<"\n";
    fs::rename("decoded.tmp","decoded.txt");
    return 0;
} catch(const std::exception& e) {
    std::ofstream("failed.txt")<<e.what();
    return 2;
}
"""


def need(condition, text):
    if not condition:
        raise RuntimeError(text)


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.digest()


def test(temp):
    game = temp / "OutRun_vr_1"
    game.mkdir()
    child = game / "OR2006C2C.exe"
    source = temp / "large.cpp"
    source.write_text(driver(), encoding="utf8")
    mini = temp / "miniz.obj"
    sp.check_call(["cl.exe", "/nologo", "/TC", "/O2", "/MT", "/c", str(REPO / "external/miniz/miniz.c"),
                   "/Fo" + str(mini)], cwd=temp, timeout=90)
    sp.check_call(["cl.exe", "/nologo", "/std:c++17", "/utf-8", "/EHsc", "/O2", "/MT",
                   "/D_CRT_SECURE_NO_WARNINGS", "/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN",
                   "/I" + str(INCLUDE), str(source), str(mini), "/Fe:" + str(child)], cwd=temp, timeout=90)
    ini = game / "OutRun2006Tweaks.ini"
    ini.write_bytes(b"keep user settings")
    dll, host = "dinput8.dll", "outrun-vr-host.exe"
    for name in (dll, host):
        (game / name).write_bytes(("original " + name).encode())
        (temp / name).write_bytes(("replacement " + name).encode())
    sp.check_call([sys.executable, REPO / "tools/ac_portable/build.py", "--fixture", game,
                   "--out", game, "--dll", temp / dll, "--host", temp / host,
                   "--sha", os.environ.get("GITHUB_SHA", "3" * 40)], cwd=temp, timeout=90)
    env = dict(os.environ, PATH=str(temp), PSModulePath=str(temp), ComSpec=str(temp / "absent.exe"))
    manager = game / "00-AC-MANAGER.exe"
    kn5 = game / "ExternalCars/AssettoCorsa/Cars/qa_wholecar/qa_wholecar.kn5"
    done, error = game / "decoded.txt", game / "failed.txt"
    for version, selected in ((5, 0), (6, 2)):
        sp.check_call([child, "--write-v" + str(version)], cwd=game, env=env, timeout=45)
        size, before = kn5.stat().st_size, digest(kn5)
        need(size > 134217728, "not exercising the historical file cap")
        try:
            sp.check_call([manager, "--launch", "2d", "--car", "qa_wholecar", "--slot", "2",
                           "--debug", "on"], cwd=temp, env=env, timeout=30)
            for _ in range(200):
                if done.exists() or error.exists():
                    break
                time.sleep(.1)
            need(done.exists(), "missing x86 model decode receipt")
            need(done.read_text().split() == [str(size), str(selected), str(0x3fffe), str(int(version == 5))], "bad model receipt")
            done.unlink()
            # Receipt is published immediately before child exit. The
            # manager refuses restoration until the probe has exited.
            for _ in range(15):
                rc = sp.call([manager, "--restore"], cwd=temp, env=env, timeout=20)
                if rc == 0:
                    break
                time.sleep(.2)
            need(rc == 0, "manager restore failed")
            for name in (dll, host):
                need((game / name).read_bytes() == ("original " + name).encode(), "pair not restored")
            need(ini.read_bytes() == b"keep user settings" and digest(kn5) == before, "modified user data")
            # Both malformed files still have a plausible header and are over
            # the historical cap. Test their precise errors in the x86 reader.
            with kn5.open("ab") as f:
                f.write(b"x")
            sp.check_call([child, "--trailing"], cwd=game, env=env, timeout=30)
            with kn5.open("r+b") as f:
                f.truncate(size - 1)
            sp.check_call([child, "--truncated"], cwd=game, env=env, timeout=30)
            print("AC_X86_LARGE_KN5_PASS", "version", version, "bytes", size,
                  "selected_4K", selected, "embeddedPNG", int(version == 5), "tags 17 triangles 274 negatives 2", flush=True)
        finally:
            if error.exists():
                print("x86 probe:", error.read_text(errors="replace"), flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as td:
        test(Path(td).resolve())
