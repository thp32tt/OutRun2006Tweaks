"""Compile the actual D3D owner CPU worker and real KN5, OVC, LUT and ACD decoders with Win32 IO spies."""
from pathlib import Path
import subprocess
import tempfile

game = Path(__file__).resolve().parents[1] / "src/vr/game"
gpu = (game / "dino_external_d3d9.hpp").read_text()
load = gpu[gpu.index("    bool EnsureLoaded()"):gpu.index("    bool EnsureGpu(")]
assert "ResolveAssettoKn5(" in load, "native CPU worker never considers a KN5"
assert load.index("std::async(") < load.index("ResolveAssettoKn5(")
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
#include "external_car_kn5_skin.hpp"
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
using DWORD=unsigned;
constexpr DWORD ERROR_SUCCESS=0,ERROR_ENVVAR_NOT_FOUND=203;
static DWORD lastError=0;
static const wchar_t* mode=L"1",*selectedSlot=nullptr,*selectedCar=nullptr,*selectedSkin=nullptr;
static DWORD GetLastError(){return lastError;}
static void SetLastError(DWORD e){lastError=e;}
static DWORD GetEnvironmentVariableW(const wchar_t* name,wchar_t* out,DWORD cap){
    const std::wstring key(name);const wchar_t* value=nullptr;
    if(key==L"OUTRUN_VR_ASSETTO_KN5_TEST")value=mode;
    else if(key==L"OUTRUN_VR_ASSETTO_KN5_SLOT")value=selectedSlot;
    else if(key==L"OUTRUN_VR_ASSETTO_KN5_CAR")value=selectedCar;
    else if(key==L"OUTRUN_VR_ASSETTO_KN5_SKIN")value=selectedSkin;
    else assert(false);
    if(!value){SetLastError(ERROR_ENVVAR_NOT_FOUND);return 0;}
    const auto n=static_cast<DWORD>(std::wcslen(value));
    if(n>=cap)return n+1u;
    std::wcscpy(out,value);return n;
}
static const auto caller=std::this_thread::get_id();
// Spy only the Win32 sink in this portable harness. Observe the production
// loader's status, error and thread, including its no-retry behavior.
namespace OutRunVR::AcDebug {
    static std::string stage,detail,staticGauges,gearNote;
    static std::array<std::string,2> curveNote{};
    static unsigned calls=0;
    static bool skinRequested=false;
    static unsigned references=0,hits=0,embeddedPng=0,imageEvents=0;
    inline void Images(bool selected,unsigned total,unsigned matches,unsigned decoded){
        assert(std::this_thread::get_id()==caller);
        skinRequested=selected;references=total;hits=matches;embeddedPng=decoded;++imageEvents;
    }
    inline void Load(const char* status,const char* message){
        assert(std::this_thread::get_id()==caller && status && message);
        stage=status;detail=message;++calls;
        if(stage=="REQUEST"){staticGauges.clear();curveNote={};gearNote.clear();}
        if(stage=="GEAR_VEC3"||stage=="GEAR_OMITTED"){
            assert(gearNote.empty()&&detail.size()<=96);gearNote=stage+":"+detail;
        }
        if(stage=="GAUGE_SPEED"||stage=="GAUGE_RPM"){
            auto& note=curveNote[stage=="GAUGE_RPM"];
            assert(note.empty()&&detail.size()<=96);note=detail;
        }
        if(detail=="KN5_GAUGE_CURVE"&&stage!="CPU_FAILED"){
            assert(staticGauges.empty());staticGauges=stage;
        }
    }
}
static unsigned reads=0,configs=0;
static fs::path game,pathRead;
static std::uint64_t bodyBytesRead=0,lastRange=0;
static bool failPicture=false;
// Only the native handle is replaced. The worker, bounded range selection,
// DDS lookup, hierarchy and publication still use the production reader.
namespace OutRunVR::DinoSidecar::Kn5Source {
class BodyFile {
    std::ifstream stream;
    std::uint64_t size=0;
    static bool ReadAt(void* owner,std::uint64_t pos,std::uint8_t* to,std::size_t n){
        assert(std::this_thread::get_id()!=caller);
        auto& f=*static_cast<BodyFile*>(owner);
        assert(pos<=f.size&&n<=f.size-pos);
        lastRange=(std::max)(lastRange,pos);
        bodyBytesRead+=n;
        if(failPicture && n==136)return false;
        f.stream.seekg(static_cast<std::streamoff>(pos));
        return bool(f.stream.read(reinterpret_cast<char*>(to),static_cast<std::streamsize>(n)));
    }
public:
    bool Open(const fs::path& p){
        assert(std::this_thread::get_id()!=caller);
        ++reads;pathRead=p;bodyBytesRead=lastRange=0;
        stream.open(p,std::ios::binary|std::ios::ate);
        if(!stream||stream.tellg()<std::streampos{36})return false;
        size=static_cast<std::uint64_t>(stream.tellg());
        return true;
    }
    Kn5Detail::Input Source(){return {size,this,&ReadAt};}
};
}
''' + gpu[gpu.index("template<std::size_t N>\ninline const wchar_t* Kn5LaunchValue"):gpu.index("enum class FerrariModelSlot")] + r'''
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
                         std::size_t minimum=36u,std::size_t maximum=MaxSidecarBytes,
                         std::uint64_t* observedBytes=nullptr){
        assert(std::this_thread::get_id()!=caller);
        const fs::path path(p);
        if(path.extension()==".kn5"||path.extension()==".ovc"){++reads;pathRead=p;}
        else{
            ++configs;
            assert(minimum==0u&&maximum<=
                 ((path.extension()==".dds"||path.extension()==".png")?Kn5Skin::MaxPictureBytes:16u*1024u*1024u));
        }
        assert(strict==(path.extension()!=".ovc"));
        std::error_code ec;
        const auto size=fs::file_size(path,ec);
        if(observedBytes)*observedBytes=ec?0u:size;
        if(ec||size>maximum)return false;
        std::ifstream stream(path,std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
        return bytes.size()>=minimum&&bytes.size()<=maximum;
    }
''' + gpu[gpu.index("    bool loaded_="):gpu.index("    std::size_t nextTexture_")] + load + \
    gpu[gpu.index("    const char* SourceName()"):gpu.index("    const char* LastLoadFailureName()")] + r'''
    void rejected(){
        reads=configs=0;assert(!EnsureLoaded()&& !cpuLoad_.valid());
        assert(!loaded_&&preparation_==Preparation::Failed&&kn5Body_&&
               cpuLoadFailure_=="KN5_MANAGER_SELECTION_INVALID");
        assert(OutRunVR::AcDebug::stage=="CPU_FAILED"&&OutRunVR::AcDebug::detail==cpuLoadFailure_);
        assert(!EnsureLoaded()&&!reads&&!configs);
    }
    void check(bool success,bool kn5,const char* reason=nullptr){
        reads=configs=0;pathRead.clear();
        assert(!EnsureLoaded()&&cpuLoad_.valid());
        assert(OutRunVR::AcDebug::stage=="CPU_READING"&&OutRunVR::AcDebug::detail==SourceName());
        cpuLoad_.wait();
        const bool ready=EnsureLoaded();
        if(ready!=success)std::cerr<<"Unexpected "<<OutRunVR::AcDebug::stage<<": "<<cpuLoadFailure_<<"\n";
        assert(ready==success);
        assert(OutRunVR::AcDebug::stage==(success?"CPU_READY":"CPU_FAILED"));
        assert(OutRunVR::AcDebug::detail==(success?SourceName():cpuLoadFailure_.c_str()));
        const unsigned events=OutRunVR::AcDebug::calls;
        assert(loaded_==success&&modelBoundsReady_==success);
        assert(std::string(SourceName())==(kn5?"KN5":"OVC"));
        if(reason && cpuLoadFailure_!=reason){std::cerr<<cpuLoadFailure_<<" != "<<reason<<"\n";assert(false);}
        assert((preparation_==Preparation::CpuReady)==success);
        const auto old=reads,oldConfigs=configs;
        for(int i=0;i<50;++i)assert(EnsureLoaded()==success);
        assert(reads==old&&configs==oldConfigs&&!cpuLoad_.valid());
        assert(OutRunVR::AcDebug::calls==events);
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
    fs::resize_file(file,MaxSidecarBytes+1u);
    Owner largeBody;largeBody.check(false,true,"KN5_SIGNATURE");
    assert(reads==1&&pathRead==file);
    // Unused embedded images exceed the historical file-size cap. Place the
    // real materials, referenced DDS and geometry beyond those ranges.
    auto saveLarge=[](const fs::path& p,const Fixture& f,bool over4GiB){
        Bytes head(f.b.begin(),f.b.begin()+f.textures);
        const auto imageCount=U32(f.b.data()+f.textures);
        put(head,imageCount+(over4GiB?2u:1u));
        std::ofstream stream(p,std::ios::binary);
        for(unsigned i=0;i<(over4GiB?2u:1u);++i){
            put(head,0);name(head,"unused"+std::to_string(i)+".dds");
            const unsigned extent=over4GiB?0x80000003u:134217729u;
            put(head,extent);
            stream.write(reinterpret_cast<const char*>(head.data()),head.size());
            stream.seekp(extent,std::ios::cur);
            head.clear();
        }
        stream.write(reinterpret_cast<const char*>(f.b.data()+f.textures+4),f.b.size()-f.textures-4);
        assert(stream.good());
    };
    saveLarge(file,fixture,false);
    Owner bigKn5;bigKn5.check(true,true);assert(reads==1&&pathRead==file);
    assert(bigKn5.cpu_.textures.at(0).dds.at(128)==0x55);
    assert(bigKn5.cpu_.dashboardBindings.size()==2);
    assert(bodyBytesRead<100000 && lastRange>MaxSidecarBytes);
    std::cout<<"KN5_LARGE_STREAM_PASS live="<<fs::file_size(file)<<" bytes\n";
    fs::resize_file(file,35u);
    Owner shortFile;shortFile.check(false,true,"KN5_MISSING_OR_READ_FAILED");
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
    mode=nullptr;Owner disabled;disabled.check(true,false);
    const auto library=packed.parent_path().parent_path()/"Cars";
    const auto mapped=library/"Car_A";
    fs::create_directories(mapped/"data");
    std::ofstream(mapped/"data"/"analog_instruments.ini")<<fixture.analog;
    save(mapped/"Car_A.kn5",VisualFixture(6).b);
    fs::create_directory(library/"other_original");
    selectedSlot=L"2";selectedCar=L"Car_A";
    Owner missingMode;missingMode.rejected();
    mode=L"1";
    for(unsigned id=0;id<30;++id){
        const auto label=std::to_wstring(CanonicalFerrariExternalCarId(id));
        selectedSlot=label.c_str();
        Owner current;current.selectedCarId_=id;current.check(true,true);
        assert(reads==1&&configs==1&&pathRead==mapped/"Car_A.kn5"&&current.cpu_.acVisual);
        Owner conflict;conflict.selectedCarId_=(id+1u)%30u;conflict.rejected();
    }
    selectedSlot=L"2";selectedCar=L"Car_A";
    const auto large=mapped/"Car_A.kn5";
    // Same error class as the F50 field report, not the owner's actual INI.
    // Only managed whole-car streams may recover the optional gear vector.
    {
        const auto file=mapped/"data"/"digital_instruments.ini";
        const std::string head="[ITEM_1]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\n";
        const auto item=head+"POSITION=0,0.03,0\nCOLOR=255,128,24,1\n";
        const VisualFixture sample(6);
        Kn5DataFiles files{{"analog_instruments.ini",fixture.analog},{"digital_instruments.ini",item}};
        Model model;std::string why;
        const Kn5Detail::Input strict{sample.b.size(),nullptr,
            [](void*,std::uint64_t,std::uint8_t*,std::size_t){assert(false);return false;}};
        const Kn5TextureOverride visual;
        assert(!ParseExternalKn5Stream(strict,model,why,files,&visual)&&why=="KN5_GEAR_VECTOR");
        assert(!ParseExternalKn5Visual(sample.b.data(),sample.b.size(),model,why,files)&&why=="KN5_GEAR_VECTOR");
        auto accepted=[&](const std::string& ini,bool glyphs,const char* note){
            std::ofstream(file)<<ini;
            Owner owner;owner.check(true,true);
            assert(reads==1&&owner.cpu_.acVisual&&OutRunVR::AcDebug::gearNote==note);
            const auto& bindings=owner.cpu_.dashboardBindings;
            assert(DashboardNeedleMask(bindings.data(),bindings.size())==DashboardBothNeedles);
            assert(DashboardGearMask(bindings.data(),bindings.size())==(glyphs?255u:0u));
            if(glyphs)assert(U32(owner.cpu_.textures.back().dds.data()+128)==0xffff8018u);
        };
        accepted(item,true,"GEAR_VEC3:KN5_GEAR_VECTOR_P3_C4");
        accepted(head+"POSITION=0,0.03,0,\nCOLOR=255,128,24\n",true,"GEAR_VEC3:KN5_GEAR_VECTOR_P4_C3");
        accepted(head+"POSITION=0,0.03\nCOLOR=255,128,24\n",false,"GEAR_OMITTED:KN5_GEAR_VECTOR_P2_C3");
        accepted(head+"COLOR=25\n",false,"GEAR_OMITTED:KN5_GEAR_VECTOR_P0_C1");
        accepted(head+"POSITION=0,0,0,0,0\nCOLOR=20,50\n",false,"GEAR_OMITTED:KN5_GEAR_VECTOR_P5_C2");
        accepted(fixture.digital,true,"");
        auto rejected=[&](const std::string& ini,const char* expected){
            std::ofstream(file)<<ini;
            Owner owner;owner.check(false,true,expected);
            assert(owner.cpu_.meshes.empty()&&OutRunVR::AcDebug::gearNote.empty());
        };
        rejected(item+head,"KN5_GAUGE_SECTION");
        rejected(item+"[ITEM_2]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\n","KN5_GEAR_AMBIGUOUS_ITEM");
        rejected(head+"POSITION=0,nan,0,1\n","KN5_GAUGE_NUMBER");
        rejected(head+"COLOR=256,1,2,3\n","KN5_GEAR_COLOR");
        rejected(head+"POSITION=4,0,0\nCOLOR=255,128\n","KN5_GEAR_STYLE");
        rejected(head+"POSITION=0,0\nSIZE=1\n","KN5_GEAR_STYLE");
        rejected(head+"COLOR="+std::string(4097,','),"KN5_GAUGE_LINE_SIZE");
        rejected("[ITEM_0]\nTYPE=GEAR\nPARENT=BAD\nCOLOR=1,2","KN5_GEAR_PARENT_MISSING");
        std::ofstream(mapped/"data"/"analog_instruments.ini")<<fixture.analog<<"LUT=../bad.lut\n";
        rejected(item,"KN5_GAUGE_LUT_NAME");assert(!reads);
        std::ofstream(mapped/"data"/"analog_instruments.ini")<<fixture.analog;
        // VisualFixture prepends its own texture/material table; rebase
        // GaugeFixture's body offset to the relocated geometry root.
        auto bad=sample.b;bad.at(sample.root+(sample.body.indices-GaugeFixture(6).root))=9;save(large,bad);
        rejected(item,"KN5_INDEX");
        save(large,sample.b);fs::remove(file);
        std::cout<<"AC_MANAGER_GEAR_VECTOR_PASS strict opt-in, RGB, omissions, guards and single-load notes\n";
    }
    saveLarge(large,VisualFixture(6),true);
    Owner wide;wide.check(true,true);
    assert(reads==1&&wide.cpu_.acVisual&&wide.cpu_.meshes.size()>=4);
    assert(bodyBytesRead<150000&&lastRange>0xffffffffull);
    const auto diffuse=wide.cpu_.acMaterials.at(wide.cpu_.meshes[0].material).diffuse;
    assert(wide.cpu_.textures.at(diffuse).dds.at(128)==0x55);
    std::cout<<"KN5_LARGE_STREAM_PASS visual="<<fs::file_size(large)
             <<" read="<<bodyBytesRead<<" highOffset="<<lastRange<<"\n";
    // A bad calibration must not discard a managed whole-car load. The
    // real stream exceeds 4 GiB; never retry it, re-read textures or
    // invent coverage for the static needle. No private mod files used.
    {
        const auto before=bodyBytesRead;
        const std::string curve="[SPEED_INDICATOR]\nLUT=(0=0|75=45|75=60)\n[RPM_INDICATOR]\nSTEP=0.03\n";
        const auto analog=mapped/"data"/"analog_instruments.ini";
        std::ofstream(analog)<<curve;
        const VisualFixture sample(6);Model rejected;std::string why;
        const Kn5DataFiles files{{"analog_instruments.ini",curve}};
        assert(!ParseExternalKn5Visual(sample.b.data(),sample.b.size(),rejected,why,files));
        assert(why=="KN5_GAUGE_CURVE"&&rejected.meshes.empty());
        assert(!ParseExternalKn5(sample.b.data(),sample.b.size(),rejected,why,files));
        assert(why=="KN5_GAUGE_CURVE"&&rejected.meshes.empty());
        // Supplying a visual override alone is not permission to degrade.
        const Kn5Detail::Input strict{sample.b.size(),nullptr,
            [](void*,std::uint64_t,std::uint8_t*,std::size_t){assert(false);return false;}};
        const Kn5TextureOverride visual;
        assert(!ParseExternalKn5Stream(strict,rejected,why,files,&visual));
        assert(why=="KN5_GAUGE_CURVE"&&rejected.meshes.empty());
        assert(!ParseExternalKn5Stream(strict,rejected,why,files));
        assert(why=="KN5_GAUGE_CURVE"&&rejected.meshes.empty());
        {
            // The same unambiguous input map in two encodings. An explicit
            // LUT overrides STEP; preserve negative/counterclockwise motion.
            std::ofstream(analog)<<"[SPEED_INDICATOR]\nLUT=(100=40|0=10|200=100|100=40)\nSTEP=20\n"
                                 <<"[RPM_INDICATOR]\nLUT=Dial.lut\n";
            std::ofstream(mapped/"data"/"Dial.lut")<<"0|0\n3000|-30\n3000|-30\n7000|-90\n";
            Owner canonical;canonical.check(true,true);
            const auto& d=canonical.cpu_.dashboardBindings;
            assert(DashboardNeedleMask(d.data(),d.size())==DashboardBothNeedles);
            assert(reads==1&&bodyBytesRead==before&&OutRunVR::AcDebug::staticGauges.empty());
            const auto& notes=OutRunVR::AcDebug::curveNote;
            assert(notes[0].find("INLINE_SORT_DEDUP_n4_k3")!=std::string::npos);
            assert(notes[1].find("FILE_DEDUP_n4_k3")!=std::string::npos);
            for(const auto& dial:d){
                bool speed=dial.kind==DashboardKind::SpeedNeedle;
                for(unsigned i=0;i<=8000;i+=10){
                    const float x=speed?i/20.f:float(i);
                    const auto sample=SanitizeDashboardTelemetry(i/20.f,i,0);
                    const float degrees=speed?(x<=100?10+.3f*x:x<200?40+.6f*(x-100):100):
                        (x<=3000?-.01f*x:x<7000?-30-.015f*(x-3000):-90);
                    assert(std::abs(DashboardAngle(dial,sample)-degrees*.01745329252f)<2e-6f);
                }
            }
            std::ofstream(analog)<<"[SPEED_INDICATOR]\nLUT=Dial.lut\n[RPM_INDICATOR]\nSTEP=0.03\n";
            for(bool exact:{true,false}){
                std::ofstream lut(mapped/"data"/"Dial.lut");
                for(int i=0;i<=400;++i)lut<<i<<"|"<<(exact?i*.5f:float(i%2))<<"\n";
                lut.close();
                Owner dense;dense.check(true,true);
                if(exact){
                    assert(notes[0].find("FILE_PACK_n401_k2")!=std::string::npos);
                    const auto& speed=dense.cpu_.dashboardBindings.at(0);
                    assert(speed.kind==DashboardKind::SpeedNeedle&&speed.kn5Curve.size()==2);
                    for(int k=0;k<=1000;++k)
                        assert(std::abs(DashboardAngle(speed,SanitizeDashboardTelemetry(.5f*k,0,0))-
                            .25f*(std::min)(800,k)*.01745329252f)<2e-6f);
                }else assert(notes[0].find("FILE_LIMIT_n401_k0")!=std::string::npos);
            }
            std::ofstream(analog)<<"[SPEED_INDICATOR]\nLUT=(0=0|100001=10)\n[RPM_INDICATOR]\nSTEP=.15\n";
            Owner bounds;bounds.check(true,true);
            assert(OutRunVR::AcDebug::staticGauges=="GAUGE_STATIC_BOTH");
            assert(notes[0].find("INLINE_INPUT_n2_k0_x0_")!=std::string::npos);
            assert(notes[1].find("STEP_ANGLE_n2_k0_x0_20000_deg0_3000")!=std::string::npos);
            std::ofstream(analog)<<curve;
            std::cout<<"AC_LIVE_DIAL_CURVE_PASS 1602 signed table and 1001 dense-table samples, 401 non-collinear refused\n";
        }
        auto start=std::chrono::steady_clock::now();
        Owner degraded;degraded.check(true,true);
        const auto us=std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-start).count();
        assert(reads==1&&bodyBytesRead==before&&degraded.cpu_.acVisual);
        assert(OutRunVR::AcDebug::staticGauges=="GAUGE_STATIC_SPEED");
        assert(OutRunVR::AcDebug::curveNote[0].find("INLINE_CONFLICT_n3_k0")!=std::string::npos);
        const auto& bound=degraded.cpu_.dashboardBindings;
        assert(DashboardNeedleMask(bound.data(),bound.size())==DashboardRpmNeedleBit);
        std::cout<<"AC_MANAGED_GAUGE_PASS size="<<fs::file_size(large)<<" rangeBytes="<<before
                 <<" oneOpen us="<<us<<" dynamic=RPM static=SPEED\n";
        failPicture=true;
        Owner failed;failed.check(false,true,"KN5_RANGE_READ_FAILED");
        assert(reads==1&&failed.cpu_.meshes.empty()&&OutRunVR::AcDebug::staticGauges.empty());
        failPicture=false;
        std::ofstream(analog)<<curve<<"LUT=unsafe/other.lut\n";
        Owner path;path.check(false,true,"KN5_GAUGE_LUT_NAME");assert(!reads);
        std::ofstream(analog)<<curve<<"LUT=(0=0|75=45|75=60|bad)\n";
        Owner malformed;malformed.check(false,true,"KN5_GAUGE_LUT_SYNTAX");
        std::ofstream(analog)<<curve<<"OBJECT_NAME=NO_RPM_NODE\n";
        Owner missingNode;missingNode.check(false,true,"KN5_GAUGE_RPM_MESH_MISSING");
        std::ofstream(analog)<<fixture.analog;
    }
    failPicture=true;
    Owner ioFailure;ioFailure.check(false,true,"KN5_RANGE_READ_FAILED");
    failPicture=false;
    fs::resize_file(large,fs::file_size(large)-1);
    Owner truncated;truncated.check(false,true,"KN5_TRUNCATED");
    assert(truncated.cpu_.meshes.empty() && truncated.cpu_.textures.empty());
    save(large,VisualFixture(6).b);
    selectedSkin=L"Rosso Corsa";
    Owner badSkin;badSkin.check(false,true);
    assert(badSkin.cpuLoadFailure_=="KN5_SKINS_DIRECTORY_INVALID");
    fs::create_directories(mapped/"skins"/"Rosso Corsa");
    const Fixture rgb(6); Bytes red(rgb.b.begin()+rgb.dds,rgb.b.begin()+rgb.dds+136); red.at(128)=0xdd;
    save(mapped/"skins"/"Rosso Corsa"/"CAR.dds",red);
    Owner matchedSkin;matchedSkin.check(true,true);
    assert(matchedSkin.cpu_.acVisual);
    const auto paint=matchedSkin.cpu_.acMaterials[matchedSkin.cpu_.meshes[0].material].diffuse;
    assert(matchedSkin.cpu_.textures.at(paint).dds.at(128)==0xdd);
    assert(configs==2);
    {
        using namespace OutRunVR::AcDebug;
        const auto skinFile=mapped/"skins"/"Rosso Corsa"/"car.png";
        for(unsigned version:{5u,6u})for(unsigned edge:{2u,8u}){
            const auto png=samplePng(edge);
            assert((png.size()<128u)==(edge==2u));
            VisualFixture car(version);
            embedded(car,0,png);save(large,car.b);
            auto decoded=[&](Owner& carOwner) {
                const auto& m=carOwner.cpu_;
                const auto& t=m.textures.at(m.acMaterials.at(m.meshes.front().material).diffuse);
                assert(t.width==edge&&t.height==edge&&t.mips==1&&t.format==TextureFormat::ARGB32);
                for(unsigned i=0;i<edge*edge;++i){
                    const auto* texel=t.dds.data()+128+4*i;
                    assert(texel[0]==30+i&&texel[1]==20+i&&texel[2]==10+i&&texel[3]==40+i);
                }
                return t.dds;
            };
            selectedSkin=nullptr;
            Owner builtIn;builtIn.check(true,true);
            const auto reference=decoded(builtIn);
            assert(!skinRequested&&hits==0&&embeddedPng==1&&references==5);
            selectedSkin=L"Rosso Corsa";
            Owner noMatch;noMatch.check(true,true);
            assert(decoded(noMatch)==reference&&skinRequested&&!hits&&embeddedPng==1&&references==5);
            save(skinFile,png);
            Owner sameSkin;sameSkin.check(true,true);
            assert(decoded(sameSkin)==reference&&skinRequested&&hits==1&&!embeddedPng&&references==5);
            auto badImage=png;badImage.back()^=1;
            const unsigned before=imageEvents;
            save(skinFile,badImage);
            Owner denied;denied.check(false,true,"KN5_SKIN_PNG_UNSUPPORTED");
            fs::remove(skinFile);
            VisualFixture corrupt(version);embedded(corrupt,0,badImage);save(large,corrupt.b);
            Owner broken;broken.check(false,true,"KN5_VISUAL_UNSUPPORTED_PNG: car.png");
            assert(imageEvents==before&&broken.cpu_.meshes.empty()&&broken.cpu_.textures.empty());
            save(skinFile,png);
            Owner skinFirst;skinFirst.check(true,true);
            assert(decoded(skinFirst)==reference&&hits==1&&!embeddedPng);
            fs::remove(skinFile);
        }
        selectedSkin=nullptr;
        VisualFixture glass(6);embedded(glass,4,samplePng(2,true));save(large,glass.b);
        Owner opaque;opaque.check(false,true,"KN5_VISUAL_WINDOW_FULLY_OPAQUE");
        VisualFixture pane(5);embedded(pane,4,samplePng());save(large,pane.b);
        Owner clear;clear.check(true,true);assert(embeddedPng==1);
        // Memory and streaming profiles use the same decoder contract.
        // An invalid final image must never publish a partial car or report.
        Kn5VisualImages info{};info.decodePng=&Kn5Skin::DecodePng;
        Model last;std::string why;
        auto parse=[&](VisualFixture& f){
            const Kn5DataFiles config{{"analog_instruments.ini",f.analog}};
            return ParseExternalKn5Visual(f.b.data(),f.b.size(),last,why,config,{},&info);
        };
        assert(parse(pane)&&info.references==5&&info.embeddedPng==1&&last.meshes.size()==6);
        const auto before=last.textures.at(last.acMaterials.at(1).diffuse).dds;
        assert(!parse(glass)&&why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
        for(unsigned edge:{0u,3u,8192u,0xffffffffu}){
            VisualFixture invalid(6);auto bytes=samplePng();
            for(unsigned i=0;i<4;++i)bytes[16+i]=static_cast<std::uint8_t>(edge>>(24-8*i));
            embedded(invalid,0,bytes);
            info.decodePng=[](const std::uint8_t*,std::size_t,Bytes&){assert(false);return false;};
            assert(!parse(invalid)&&why=="KN5_VISUAL_UNSUPPORTED_PNG: car.png");
        }
        assert(info.references==5&&info.embeddedPng==1&&last.meshes.size()==6);
        assert(before==last.textures.at(last.acMaterials.at(1).diffuse).dds);
        std::cout<<"AC_EMBEDDED_PNG_WORKER_PASS 4 pairs, override precedence, no-match, CRC and alpha guards\n";
    }
    selectedSkin=nullptr;
    selectedSlot=L"2";selectedCar=nullptr;Owner half;half.rejected();
    selectedCar=L"";Owner empty;empty.rejected();
    selectedCar=L"Car_A";selectedSlot=L"002";Owner longSlot;longSlot.rejected();
    selectedSlot=L"2";const std::wstring huge(97,L'x');selectedCar=huge.c_str();
    Owner longName;longName.rejected();
    selectedCar=L"other_original";Owner wrongCar;wrongCar.check(false,true);
    assert(!reads&&!configs);
    selectedCar=L"Car_A";Owner wrongMode;wrongMode.selectedSlot_=FerrariModelSlot::F50;
    wrongMode.rejected();
    std::cout<<"KN5 managed library: 30 stock IDs, 16 canonical targets, no fallback passed\n";
    std::cout<<"Actual GpuOwner CPU worker + KN5 v5/v6 live dials, loose + ACD/LUT, OVC v4 and refusal passed\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / "owner.cpp"
    exe = Path(tmp) / "owner"
    cpp.write_text(test)
    mini = Path(tmp) / "miniz.o"
    inc = game.parents[2] / "external/miniz"
    subprocess.run(["gcc", "-O2", "-c", str(inc / "miniz.c"), "-o", str(mini)], check=True)
    subprocess.run(["g++", "-std=c++17", "-O2", "-pedantic", "-Wall", "-Wextra", "-Werror",
                    "-pthread", "-I", str(game), "-I", str(inc), str(cpp), str(mini), "-o", str(exe)], check=True)
    subprocess.run([str(exe), tmp], check=True)
