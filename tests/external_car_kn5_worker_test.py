"""Compile the actual D3D owner CPU worker with Win32 IO/KN5 decoder spies."""
from pathlib import Path
import subprocess
import tempfile

game = Path(__file__).resolve().parents[1] / "src/vr/game"
gpu = (game / "dino_external_d3d9.hpp").read_text()
load = gpu[gpu.index("    bool EnsureLoaded()"):gpu.index("    bool EnsureGpu(")]
assert "ResolveAssettoF50Kn5(" in load, "native CPU worker never considers a KN5"
assert load.index("std::async(") < load.index("ResolveAssettoF50Kn5(")
path_builder = gpu[gpu.index("    bool BuildSidecarPath("):gpu.index("    bool EnsureLoaded()")]
assert path_builder.index("if(kn5Body_)return true;") < path_builder.index("GetFileAttributesW(")
assert "OUTRUN_VR_ASSETTO_KN5_TEST" in gpu
assert "Kn5Source::OpenedExpectedFile(" in gpu
assert "kn5Body_=false;" in gpu[gpu.index("    bool SelectSidecar("):gpu.index("    bool SelectionMatches(")]
test = r'''
#include "external_car_kn5_source.hpp"
#include "external_car_mesh_batch.hpp"
#include "external_car_texture_alias.hpp"
#include "external_car_normal_repair.hpp"
#include "external_car_ground.hpp"
#include "external_car_dds_upload.hpp"
#include <cassert>
#include <future>
#include <thread>
#include <fstream>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
namespace fs=std::filesystem;
constexpr std::size_t MAX_PATH=260;
static bool enabled=true;
static const auto caller=std::this_thread::get_id();
static unsigned reads=0,attempts=0;
static fs::path game,pathRead;
static bool AssettoKn5ProbeActive(){return enabled;}
static bool ParseExternalKn5(const std::uint8_t* data,std::size_t n,Model& model,std::string& error){
    ++attempts;
    assert(std::this_thread::get_id()!=caller);
    assert(n==1);
    if(*data=='!'){error="KN5_PARSE_REFUSED";return false;}
    const float y=*data=='H'?4.f:0.f;
    Mesh m{};m.name="EXT_OPAQUE_BODY";m.indices={0,1,2};
    m.vertices={{0,y,0,0,1,0,0,0},{1,y,0,0,1,0,1,0},{0,y,1,0,1,0,0,1}};
    model.meshes.push_back(m);m.name="EXT_GLASS_BODY";model.meshes.push_back(m);
    model.vertices=6;model.triangles=2;model.highQuality=true;
    return true;
}
enum class SidecarRole {Vehicle,DashboardOverlay};
enum class FerrariModelSlot {F50,GenericId};
struct Owner {
    SidecarRole role_=SidecarRole::Vehicle;
    FerrariModelSlot selectedSlot_=FerrariModelSlot::GenericId;
    unsigned char selectedCarId_=2;
    std::string cpuLoadFailure_{};
    Model cpu_{};
    ExternalTextureAliasPlan textureAliases_{};
    NormalRepairStats normalRepairStats_{};
    float modelMinLocalY_=0;
    bool modelBoundsReady_=false;
    bool BuildSidecarPath(wchar_t (&out)[MAX_PATH]) const {
        const auto path=(kn5Body_?game:game/"default.ovc").wstring();
        assert(path.size()<MAX_PATH);std::wcscpy(out,path.c_str());return true;
    }
    static bool ReadFile(const wchar_t* p,std::vector<std::uint8_t>& bytes,bool strict){
        assert(std::this_thread::get_id()!=caller);
        ++reads;pathRead=p;
        assert(strict==(pathRead.extension()==".kn5"));
        std::ifstream stream(pathRead);char ch;
        if(!stream.get(ch))return false;
        bytes.push_back(ch);
        return true;
    }
''' + gpu[gpu.index("    bool loaded_="):gpu.index("    std::size_t nextTexture_")] + load + \
    gpu[gpu.index("    const char* SourceName()"):gpu.index("    const char* LastLoadFailureName()")] + r'''
    void check(bool success,bool kn5,const char* reason=nullptr){
        attempts=reads=0;pathRead.clear();
        assert(!EnsureLoaded()&&cpuLoad_.valid());
        cpuLoad_.wait();assert(EnsureLoaded()==success);
        assert(loaded_==success&&modelBoundsReady_==success);
        assert(std::string(SourceName())==(kn5?"KN5":"OVC"));
        if(reason)assert(cpuLoadFailure_==reason);
        assert((preparation_==Preparation::CpuReady)==success);
        const auto old=reads;
        for(int i=0;i<50;++i)assert(EnsureLoaded()==success);
        assert(reads==old&&!cpuLoad_.valid());
    }
};
int main(int argc,char** argv){
    assert(argc==2);game=argv[1];
    const auto folder=game/"ExternalCars"/"AssettoCorsa"/"F50"/"my_car";
    fs::create_directories(folder);
    const auto file=folder/"my_car.kn5";
    std::ofstream(game/"default.ovc")<<"O";
    Owner missing;missing.check(false,true,"KN5_MAIN_FILE_MISSING");assert(!reads&&!attempts);
    std::ofstream(file)<<"!";Owner bad;bad.check(false,true,"KN5_PARSE_REFUSED");
    assert(reads==1&&attempts==1&&pathRead==file);
    std::ofstream(file)<<"H";Owner high;high.check(false,true,"KN5_INVALID_FLOOR_ENVELOPE");
    std::ofstream(file)<<"K";
    for(unsigned id:{2u,17u}){
        Owner body;body.selectedCarId_=id;body.check(true,true);
        assert(pathRead==file&&reads==1&&attempts==1);
        assert(body.cpu_.meshes.size()==2&&IsExternalGlassMesh(body.cpu_.meshes[1]));
    }
    Owner dash;dash.role_=SidecarRole::DashboardOverlay;dash.check(false,false);
    assert(pathRead==game/"default.ovc"&&!attempts);
    Owner other;other.selectedCarId_=7;other.check(false,false);assert(!attempts);
    Owner legacy;legacy.selectedSlot_=FerrariModelSlot::F50;legacy.check(false,false);assert(!attempts);
    enabled=false;Owner disabled;disabled.check(false,false);assert(!attempts);
    std::cout<<"Actual GpuOwner CPU worker: source, opt-in, worker thread, stock failure and cold-load checks passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "owner.cpp"
    exe = Path(tmp) / "owner"
    cpp.write_text(test)
    subprocess.run(["g++", "-std=c++17", "-O2", "-pedantic", "-Wall", "-Wextra", "-Werror",
                    "-pthread", "-I", str(game), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe), tmp], check=True)
