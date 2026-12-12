"""Compile the actual D3D owner CPU worker and real KN5, OVC, LUT and ACD decoders with Win32 IO spies."""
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
# Reuse the parsers' original synthetic inputs. No shipped or private files.
tests = Path(__file__).resolve().parent
kn5 = (tests / "external_car_kn5_test.cpp").read_text()
ovc = (tests / "external_car_sidecar_v4_test.cpp").read_text()
acd = (tests / "external_car_kn5_acd_test.cpp").read_text()
fixtures = (kn5[kn5.index("namespace {"):kn5.index("unsigned checks=0;")] + "}\n" +
            acd[acd.index("static void Word("):acd.index("int main()")] +
            ovc[ovc.index("static void PutU32"):ovc.index("static std::vector<std::uint8_t> Dds1x1Dxt5")] +
            ovc[ovc.index("static std::vector<std::uint8_t> Make("):ovc.index("int main()")])
test = r'''
#include "external_car_kn5.hpp"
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
static unsigned reads=0,configs=0;
static fs::path game,pathRead;
static bool AssettoKn5ProbeActive(){return enabled;}
''' + fixtures + r'''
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
    static bool ReadFile(const wchar_t* p,std::vector<std::uint8_t>& bytes,bool strict,
                         std::size_t minimum=36u,std::size_t maximum=MaxSidecarBytes){
        assert(std::this_thread::get_id()!=caller);
        const fs::path path(p);
        if(path.extension()==".kn5"||path.extension()==".ovc"){++reads;pathRead=p;}
        else{++configs;assert(minimum==0u&&maximum<=16u*1024u*1024u);}
        assert(strict==(path.extension()!=".ovc"));
        std::ifstream stream(path,std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
        return bytes.size()>=minimum&&bytes.size()<=maximum;
    }
''' + gpu[gpu.index("    bool loaded_="):gpu.index("    std::size_t nextTexture_")] + load + \
    gpu[gpu.index("    const char* SourceName()"):gpu.index("    const char* LastLoadFailureName()")] + r'''
    void check(bool success,bool kn5,const char* reason=nullptr){
        reads=configs=0;pathRead.clear();
        assert(!EnsureLoaded()&&cpuLoad_.valid());
        cpuLoad_.wait();assert(EnsureLoaded()==success);
        assert(loaded_==success&&modelBoundsReady_==success);
        assert(std::string(SourceName())==(kn5?"KN5":"OVC"));
        if(reason)assert(cpuLoadFailure_==reason);
        assert((preparation_==Preparation::CpuReady)==success);
        const auto old=reads,oldConfigs=configs;
        for(int i=0;i<50;++i)assert(EnsureLoaded()==success);
        assert(reads==old&&configs==oldConfigs&&!cpuLoad_.valid());
    }
};
int main(int argc,char** argv){
    assert(argc==2);game=argv[1];
    const auto folder=game/"ExternalCars"/"AssettoCorsa"/"F50"/"my_car";
    fs::create_directories(folder);
    const auto file=folder/"my_car.kn5";
    auto save=[](const fs::path& p,const Bytes& b){
        std::ofstream out(p,std::ios::binary);
        out.write(reinterpret_cast<const char*>(b.data()),b.size());assert(out.good());
    };
    save(game/"default.ovc",Make());  // valid OVC must NOT hide a missing/bad KN5
    const auto data=folder/"data";
    fs::create_directory(data);
    const GaugeFixture fixture;
    std::ofstream(data/"analog_instruments.ini")<<fixture.analog;
    Owner missing;missing.check(false,true,"KN5_MAIN_FILE_MISSING");assert(!reads);
    save(file,Make());Owner bad;bad.check(false,true,"KN5_SIGNATURE");
    assert(reads==1&&pathRead==file);
    auto high=fixture.b;
    set(high,fixture.root+17u+13u*4u,0x40800000u); // +4m in Y
    save(file,high);Owner elevated;elevated.check(false,true,"KN5_FLOOR_ENVELOPE");
    for(unsigned id:{2u,17u}){
        save(file,GaugeFixture(id==2u?5:6).b);
        Owner body;body.selectedCarId_=id;body.check(true,true);
        assert(pathRead==file&&reads==1);
        assert(body.cpu_.meshes.size()==4&&IsExternalGlassMesh(body.cpu_.meshes[1]));
        assert(body.cpu_.textures.size()==2&&body.cpu_.dashboardBindings.size()==2);
        const auto& bindings=body.cpu_.dashboardBindings;
        assert(DashboardNeedleMask(bindings.data(),bindings.size())==DashboardBothNeedles);
        assert(!DashboardGearMask(bindings.data(),bindings.size()));
        DashboardFrameLatch latch;
        const auto left=latch.Capture(101,42,30,1100,1);
        const auto right=latch.Capture(101,42,100,5000,4);
        const auto next=latch.Capture(102,42,100,5000,4);
        for(const auto& binding:bindings){
            assert(binding.meshIndex>=2u&&binding.meshIndex<body.cpu_.meshes.size());
            const auto world=DashboardIdentity();
            auto a=DashboardWorldMatrix(world,&binding,left);
            assert(a==DashboardWorldMatrix(world,&binding,right));
            assert(a!=DashboardWorldMatrix(world,&binding,next));
        }
        assert(configs==1);
    }
    std::ofstream(data/"digital_instruments.ini")<<"";
    std::ofstream(data/"lods.ini")<<" \t\r\n";
    Owner blank;blank.check(true,true);assert(reads==1&&configs==3&&pathRead==file);
    std::ofstream(data/"lods.ini")<<"[LOD_0]\nFILE=other.kn5\n";
    std::ofstream(data/"digital_instruments.ini")<<fixture.digital;
    save(folder/"other.kn5",fixture.b);save(file,Make());
    Owner digital;digital.check(true,true);assert(pathRead==folder/"other.kn5"&&reads==1);
    assert(configs==3);
    auto& bound=digital.cpu_.dashboardBindings;
    assert(DashboardGearMask(bound.data(),bound.size())==0xffu);
    for(unsigned gear=0;gear<8;++gear){
        unsigned shown=0;
        for(auto& binding:bound)if(binding.kind==DashboardKind::GearVisible)
            shown+=DashboardMeshVisible(&binding,SanitizeDashboardTelemetry(55,4000,gear));
        assert(shown==1u);
    }
    const std::string curves="[SPEED_INDICATOR]\nLUT=My_Speed.lut\n[RPM_INDICATOR]\nSTEP=0.03\n";
    std::ofstream(data/"analog_instruments.ini")<<curves;
    Owner missingLut;missingLut.check(false,true,"KN5_GAUGE_LUT_MISSING_OR_UNSAFE");assert(!reads);
    std::ofstream(data/"My_Speed.lut")<<"0|0\n200|225\n";
    Owner looseLut;looseLut.check(true,true);assert(configs==4&&reads==1);
    fs::remove(data/"analog_instruments.ini");
    Owner absent;absent.check(false,true);assert(!reads);
    // Standard in-memory archive, same real reader and parser. Existing
    // but incomplete loose data always wins; never merge two calibrations.
    const auto packed=folder.parent_path()/"arf_crv";
    fs::rename(folder,packed);
    Bytes archive;
    Member(archive,"analog_instruments.ini",curves);
    Member(archive,"lods.ini","[LOD_0]\nFILE=other.kn5\n");
    Member(archive,"my_speed.lut","0|0\n200|225\n");
    save(packed/"data.acd",archive);
    Owner cannotMix;cannotMix.check(false,true,"KN5_GAUGE_ANALOG_MISSING_OR_UNSAFE");
    assert(!reads&&!configs);
    fs::rename(packed/"data",packed/"inactive_data");
    Owner pack;pack.check(true,true);
    assert(reads==1&&configs==1&&pathRead==packed/"other.kn5");
    assert(pack.cpu_.dashboardBindings.size()==2);
    assert(!fs::exists(packed/"data"));
    Owner dash;dash.role_=SidecarRole::DashboardOverlay;dash.check(true,false);
    assert(pathRead==game/"default.ovc"&&dash.cpu_.dashboardBindings.size()==1);
    Owner other;other.selectedCarId_=7;other.check(true,false);
    Owner legacy;legacy.selectedSlot_=FerrariModelSlot::F50;legacy.check(true,false);
    enabled=false;Owner disabled;disabled.check(true,false);
    std::cout<<"Actual GpuOwner CPU worker + KN5 v5/v6 live dials, loose + ACD/LUT, OVC v4 and refusal passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "owner.cpp"
    exe = Path(tmp) / "owner"
    cpp.write_text(test)
    subprocess.run(["g++", "-std=c++17", "-O2", "-pedantic", "-Wall", "-Wextra", "-Werror",
                    "-pthread", "-I", str(game), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe), tmp], check=True)
