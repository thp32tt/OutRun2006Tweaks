// Only compiled inside disposable Windows CI. No retail exe, game memory, or real mod.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <sstream>
#include <iostream>
#include <iterator>
namespace fs = std::filesystem;
#if defined(QA_GAME)
#define main SyntheticKn5SelfTest
#include "tests/external_car_kn5_test.cpp"
#undef main
#undef CHECK
#include "src/vr/game/external_car_kn5_source.hpp"
#include "src/vr/game/external_car_kn5_skin.hpp"
#include "src/vr/game/external_car_dashboard.hpp"
#include "src/vr/game/dino_external_original_car_gate.hpp"
#if __has_include("src/vr/game/ac_runtime_diagnostics.hpp")
#include "src/vr/game/ac_runtime_diagnostics.hpp"
#define QA_HAS_DIAGNOSTIC 1
#endif
using namespace OutRunVR::DinoSidecar;
#endif

std::wstring env(const wchar_t* key) {
    wchar_t value[1024]{};
    auto n=GetEnvironmentVariableW(key,value,1024);
    return n>0 && n<1024 ? std::wstring(value,n) : L"";
}
std::string utf8(const std::wstring& s) {
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),static_cast<int>(s.size()),nullptr,0,nullptr,nullptr);
    std::string r(n,0); if(n) WideCharToMultiByte(CP_UTF8,0,s.data(),static_cast<int>(s.size()),r.data(),n,nullptr,nullptr);
    return r;
}
#if defined(QA_GAME)
bool readBytes(const fs::path& path, size_t limit, Bytes& result) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    if(!f||f.tellg()<1||static_cast<size_t>(f.tellg())>limit)return false;
    result.resize(static_cast<size_t>(f.tellg()));f.seekg(0);
    return bool(f.read(reinterpret_cast<char*>(result.data()),result.size()));
}
int generate() {
    const auto dir=fs::current_path()/L"ExternalCars/AssettoCorsa/Cars/ferrari_f50_1995";
    fs::create_directories(dir/L"data");
    fs::create_directories(dir/L"skins"/L"red_01");
    VisualFixture source;
    std::ofstream(dir/L"ferrari_f50_1995.kn5",std::ios::binary).write(
       reinterpret_cast<const char*>(source.b.data()),source.b.size());
    std::ofstream(dir/L"data"/L"analog_instruments.ini",std::ios::binary)<<source.analog;
    std::ofstream(dir/L"data"/L"digital_instruments.ini",std::ios::binary)<<source.digital;
    std::ofstream(dir/L"skins"/L"red_01"/L"skin.ini")<<"[QA]\n";
    Bytes replacement(source.b.begin()+source.dds,source.b.begin()+source.dds+136);
    replacement[128]=0xb7;
    std::ofstream(dir/L"skins"/L"red_01"/L"Base_N.dds",std::ios::binary).write(
        reinterpret_cast<const char*>(replacement.data()),replacement.size());
    return 0;
}
std::string selection(const fs::path& root) {
    const auto mode=env(L"OUTRUN_VR_ASSETTO_KN5_TEST"),car=env(L"OUTRUN_VR_ASSETTO_KN5_CAR"),
        slot=env(L"OUTRUN_VR_ASSETTO_KN5_SLOT"),skin=env(L"OUTRUN_VR_ASSETTO_KN5_SKIN");
    const auto choose=[&](int id){
        return Kn5Source::Choose(mode.empty()?nullptr:mode.c_str(),slot.empty()?nullptr:slot.c_str(),
          car.empty()?nullptr:car.c_str(),true,static_cast<unsigned char>(id),skin.empty()?nullptr:skin.c_str());
    };
    if(mode.empty())return choose(2).kind==Kn5Source::Kind::Ovc?"STOCK":"BAD_STOCK";
    int requested=-1;
    for(int id=0;id<30;++id) {
        // Independent retail mapping: 0..14, 15..27 base aliases, 28 tuned-only and 29 Enzo.
        int canonical=(id>=15&&id<=27)?id-15:(id==29?14:id);
        bool match=std::to_wstring(canonical)==slot;
        if(choose(id).kind!=(match?Kn5Source::Kind::Manager:Kn5Source::Kind::Rejected))
            return "BAD_SLOT";
        if(match)requested=canonical;
    }
    if(requested<0)return "NO_SLOT";
    fs::path selected; Kn5DataFiles files; std::string why; Bytes data; Model model;
    if(!ResolveAssettoKn5(root,selected,files,why,readBytes,choose(requested)))return "SOURCE:"+why;
    if(!readBytes(selected,16*1024*1024,data))return "EMPTY";
    Kn5Skin::Index index;
    if(!Kn5Skin::Open(selected.parent_path(),skin,index,why))return "SKIN:"+why;
    Kn5TextureOverride lookup;
    // Exercise real DDS override lookup. This fixture contains no PNG files.
    if(!skin.empty())lookup=[&](std::string_view name,Bytes& tex,std::string& error) {
        auto noPng=[](const std::uint8_t*,std::size_t,Bytes&){return false;};
        switch(Kn5Skin::ReadOverride(index,name,readBytes,tex,error,noPng)){
            case Kn5Skin::Result::Found:return Kn5OverrideResult::Found;
            case Kn5Skin::Result::Missing:return Kn5OverrideResult::Missing;
            default:return Kn5OverrideResult::Rejected;
        }
    };
    if(!ParseExternalKn5Visual(data.data(),data.size(),model,why,files,lookup))return "PARSE:"+why;
    if(!model.acVisual||model.meshes.size()<6||
       DashboardNeedleMask(model.dashboardBindings.data(),model.dashboardBindings.size())!=DashboardBothNeedles)
        return "UNBOUND";
    if(model.textures.at(model.acMaterials.at(0).normal).dds.at(128)!=(skin.empty()?0x22:0xb7))
        return "BAD_TEXTURE";
    return "KN5";
}
#if defined(QA_RED)
int red() {
    // Original admission gates: exercise both the owner and draw policies
    // on an opt-in, selected F50 with a valid KN5 and fully ready device.
    int missing=0;
    if(selection(fs::current_path())!="KN5")return 80;
    for(bool vr:{false,true})for(int camera:{0,1,2,3,4,5,6,7,-1}) {
        Gate side{};side.optIn=true;side.vr=vr;side.seat=camera==1;side.gameplay=camera!=-1;
        side.stereo=vr;side.playerDraw=true;side.deviceReady=true;side.carId=side.expectedCarId=2;
        OriginalCarGate owner{true,true,camera!=-1,camera==1,vr,true,true,11,11,22,22};
        bool ok=Eligible(side)&&CanReplaceOriginalCar(owner);
        if(!ok)++missing;
        std::cout<<"baseline "<<(vr?"VR":"2D")<<" camera="<<camera<<" accepted="<<int(ok)<<"\n";
        if(ok!=(camera==1 && vr))return 81;
    }
    return missing==17?17:82;
}
#endif
#endif
int wmain(int argc,wchar_t**argv) {
    auto root=fs::current_path();
#ifdef QA_GAME
    if(argc==2&&std::wstring(argv[1])==L"--generate")return generate();
#if defined(QA_RED)
    if(argc==2&&std::wstring(argv[1])==L"--red")return red();
#endif
    const std::string kind="game";
#else
    const std::string kind="host";
#endif
    std::ostringstream out;
    out<<"cwd="<<utf8(root.wstring())<<"\npid="<<GetCurrentProcessId()<<"\n";
    for(int i=1;i<argc;i++)out<<"arg="<<utf8(argv[i])<<"\n";
    for(const auto* key:{L"OUTRUN_AC_MODE",L"OUTRUN_AC_ALL_VIEWS",L"OUTRUN_AC_DEBUG",
        L"OUTRUN_VR_ASSETTO_KN5_TEST",L"OUTRUN_VR_ASSETTO_KN5_CAR",L"OUTRUN_VR_ASSETTO_KN5_SLOT",
        L"OUTRUN_VR_ASSETTO_KN5_SKIN",L"OUTRUN_VR_LAUNCH",L"OUTRUN_VR_FORCE_DISABLED",
        L"OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST",L"OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST",
        L"OUTRUN_VR_FILE_LOG",L"OUTRUN_EXT16_REQUEST_SLOT",L"OUTRUN_EXT16_SLOT_2"})
        out<<utf8(key)<<"="<<utf8(env(key))<<"\n";
#ifdef QA_GAME
    auto module=LoadLibraryW((root/L"dinput8.dll").c_str());
    const auto marker=module?reinterpret_cast<int(__cdecl*)()>(GetProcAddress(module,"QaIdentity")):nullptr;
    out<<"dll="<<(marker?marker():-1)<<"\n";
    if(module)FreeLibrary(module);
#ifdef QA_HAS_DIAGNOSTIC
    OutRunVR::AcDebug::Begin(env(L"OUTRUN_AC_MODE")==L"VR");
    out<<"debug_helper=1\n";
#endif
    out<<"source="<<selection(root)<<"\n";
#else
    out<<"host="<<QA_HOST<<"\n";
#endif
    std::ofstream(root/(kind+".probe.part"),std::ios::binary)<<out.str();
    fs::rename(root/(kind+".probe.part"),root/(kind+".probe"));
    if(fs::exists(root/(kind+".early"))){
        if(fs::exists(root/(kind+".delay")))Sleep(1200);
        return 23;
    }
    for(int i=0;i<360&&!fs::exists(root/"qa.release");++i)Sleep(25);
    std::ofstream(root/(kind+".exited"))<<"OK";
    return 0;
}
