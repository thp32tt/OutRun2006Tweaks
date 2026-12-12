#include "../src/vr/game/external_car_kn5_source.hpp"
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>

using namespace OutRunVR::DinoSidecar;
namespace fs=std::filesystem;
int main() {
    for(unsigned id=0;id<256;++id){
        assert(UseAssettoF50Kn5(true,true,true,id)==(id==2||id==17));
        assert(!UseAssettoF50Kn5(false,true,true,id));
        assert(!UseAssettoF50Kn5(true,false,true,id)); // dashboard
        assert(!UseAssettoF50Kn5(true,true,false,id)); // legacy body
    }
    using Kn5Source::Choose;
    using Kn5Source::Kind;
    using Kn5Source::Launch;
    const auto fixed=Choose(L"1",nullptr,nullptr,true,17);
    assert(fixed.kind==Kind::F50Folder);
    assert(Choose(nullptr,nullptr,nullptr,true,2).kind==Kind::Ovc);
    assert(Choose(L"0",nullptr,nullptr,true,2).kind==Kind::Ovc);
    unsigned accepted=0;
    for(unsigned slot=0;slot<=30;++slot){
        const auto label=std::to_wstring(slot);
        for(unsigned id=0;id<256;++id){
            const auto sel=Choose(L"1",label.c_str(),L"Test_2-F",true,id);
            const bool ok=id<30u&&IsFerrari16CanonicalCarId(slot)&&
                CanonicalFerrariExternalCarId(id)==slot;
            assert(sel.kind==(ok?Kind::Manager:Kind::Rejected));
            assert(Choose(L"1",label.c_str(),L"Test_2-F",false,id).kind==Kind::Rejected);
            if(ok){
                assert(std::wstring(sel.car.data())==L"Test_2-F");
                ++accepted;
            }
        }
    }
    assert(accepted==30u);
    for(const auto* bad:{L"-1",L"29",L"17",L"+2",L"02",L"2 ",L"2.0",L"",L" 2",L"\uff12"})
        assert(Choose(L"1",bad,L"car",true,2).kind==Kind::Rejected);
    for(const auto* bad:{L"",L".",L"..",L"evil\\file",L"/x",L"abc.1",L"c:ads",L"car ",
            L"NUL",L"Con",L"prN",L"aux",L"COM0",L"cOM9",L"LPT0",L"LpT9",L"COLLIDER",
            L"%BAD%",L"x&y",L"\u00e9"})
        assert(Choose(L"1",L"2",bad,true,2).kind==Kind::Rejected);
    assert(Choose(L"1",L"2",std::wstring(96,L'A').c_str(),true,2).kind==Kind::Manager);
    assert(Choose(L"1",L"2",std::wstring(97,L'A').c_str(),true,2).kind==Kind::Rejected);
    assert(Choose(L"1",nullptr,L"car",true,2).kind==Kind::Rejected);
    assert(Choose(L"1",L"2",nullptr,true,2).kind==Kind::Rejected);
    assert(Choose(nullptr,L"2",L"car",true,2).kind==Kind::Rejected);
    assert(Choose(L"0",L"2",L"car",true,2).kind==Kind::Rejected);
    const auto game=fs::temp_directory_path()/("outrun-ac-source-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(game));
    const auto root=game/"ExternalCars"/"AssettoCorsa"/"F50";
    const auto folder=root/"my_F50";
    const auto body=folder/"my_F50.kn5";
    auto touch=[](const fs::path& p){std::ofstream f(p);f<<"fixture";assert(f.good());};
    const auto data=folder/"data";
    const auto analog=data/"analog_instruments.ini";
    const auto lods=data/"lods.ini";
    auto save=[](const fs::path& p,const std::string& text){
        std::ofstream out(p,std::ios::binary);out<<text;assert(out.good());
    };
    const std::string config="[SPEED_INDICATOR]\nOBJECT_NAME=ARROW_SPEED\nZERO=0\nSTEP=0.8\n"
        "[RPM_INDICATOR]\nOBJECT_NAME=ARROW_RPM\nZERO=-3\nSTEP=0.03\n";
    auto expect=[&](fs::path target={},Launch selection={Kind::F50Folder,{}}){
        fs::path out="must-clear-stale-selection";std::string error="stale-error";
        Kn5DataFiles files{{"stale","stale"}};
        auto read=[](const fs::path& file,std::size_t limit,std::vector<std::uint8_t>& text){
            assert(limit==65536u||limit==16384u||limit==Kn5AcdMaxBytes);
            std::ifstream input(file,std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
            return !input.bad()&&text.size()<=limit;
        };
        assert(ResolveAssettoKn5(game,out,files,error,read,selection)==!target.empty());
        assert(files.empty()==target.empty());
        if(!target.empty())assert(files.count("analog_instruments.ini")==1&&!files.count("stale"));
        assert(out==target);
        assert(error.empty()==!target.empty());
    };
    expect();
    fs::create_directories(folder/"skins"/"my_skin");
    touch(folder/"collider.kn5");touch(folder/"my_F50_LOD_B.kn5");
    expect(); // never select arbitrary nested LOD or collider
    touch(body);expect(); // a bare KN5 does not contain a live instrument calibration
    touch(folder/"data.acd");expect();
    fs::create_directory(data);expect();
    save(analog,"");expect();
    save(analog,std::string(65537,'A'));expect();
    save(analog,config);expect(body);
    const auto central=root.parent_path()/"Cars";
    const auto managed=central/"Test_2-F";
    const auto selected=Choose(L"1",L"28",L"Test_2-F",true,28);
    expect({},selected); // even with a valid legacy F50 folder
    fs::create_directories(managed/"data");
    save(managed/"data"/"analog_instruments.ini",config);
    fs::create_directory(central/"Test_2-F_OTHER"); // unrelated, no ambiguity
    touch(managed/"Test_2-F.kn5");expect(managed/"Test_2-F.kn5",selected);
    expect(body); // old F50 still has its own fixed route
    expect({},Choose(L"1",L"28",L"Test_2-F_OTHER",true,28));
    expect({},Choose(L"1",L"28",L"Test_2-F",true,2));
#ifndef _WIN32
    fs::create_directory_symlink(managed,central/"redirect");
    expect({},Choose(L"1",L"28",L"redirect",true,28));
    fs::rename(central,game/"redirected-cars");
    fs::create_directory_symlink(game/"redirected-cars",central);expect({},selected);
    fs::remove(central);fs::rename(game/"redirected-cars",central);
#endif
    const auto lut=data/"speed.lut";
    save(analog,"[SPEED_INDICATOR]\nLUT=speed.lut\n[RPM_INDICATOR]\nSTEP=0.03\n");
    expect();save(lut,"0|0\n100|120\n");expect(body);
    save(lut,std::string(16385,'A'));expect();fs::remove(lut);
#ifndef _WIN32
    fs::create_symlink(analog,lut);expect();fs::remove(lut);
#endif
    save(analog,"[SPEED_INDICATOR]\nLUT=../speed.lut\n");expect();
    save(analog,config);
    const auto lod0=folder/"another-model.kn5";touch(lod0);
    save(lods,"[LOD_0]\nFILE=another-model.kn5\n[LOD_1]\nFILE=my_F50_LOD_B.kn5\n");
    expect(lod0);
    for(const auto* bad:{"not-there.kn5","COLLIDER.kn5","..\\outside.kn5","../outside.kn5",
        "readme.txt","EVIL:ads.kn5","D:\\car.kn5","NUL.kn5",".hidden.kn5","car.kn5 x"}){
        save(lods,std::string("[LOD_0]\nFILE=")+bad+"\n");expect();
    }
    save(lods,"[LOD_1]\nFILE=another-model.kn5\n");expect();
    fs::remove(lods);expect(body);
    const auto digital=data/"digital_instruments.ini";
    save(digital,"");save(lods," \t\r\n");expect(body);
    save(digital,"\xef\xbb\xbf \n");save(lods,"");expect(body);
    fs::remove(lods);
    save(digital,std::string(65537,'A'));expect();fs::remove(digital);
    fs::remove(lod0);
#ifdef _WIN32
    const auto resolved=fs::canonical(body);
    const HANDLE handle=CreateFileW(resolved.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    assert(handle!=INVALID_HANDLE_VALUE);
    assert(Kn5Source::OpenedExpectedFile(handle,resolved.c_str()));
    assert(!Kn5Source::OpenedExpectedFile(handle,(folder/"different.kn5").c_str()));
    CloseHandle(handle);
#endif
    fs::create_directory(root/"other");expect();fs::remove(root/"other");
    touch(root/"other.kn5");expect();fs::remove(root/"other.kn5");
#ifndef _WIN32
    const auto outside=game/"outside";touch(outside);
    fs::create_symlink(outside,lods);expect();fs::remove(lods);
    fs::create_symlink(game/"missing",digital);expect();fs::remove(digital);
    fs::create_hard_link(outside,digital);expect();fs::remove(digital);
    fs::rename(data,game/"else");fs::create_directory_symlink(game/"else",data);expect();
    fs::remove(data);fs::rename(game/"else",data);
    fs::remove(body);fs::create_symlink(outside,body);expect();fs::remove(body);
    fs::create_hard_link(outside,body);expect();fs::remove(body);
    fs::create_directory_symlink(game,root/"redirect");expect();fs::remove(root/"redirect");
#endif
    fs::remove_all(folder);
    touch(root/"COLLIDER.KN5");expect();
    const auto flat=root/"My car.Kn5";touch(flat);expect();
    touch(root/"extra.kn5");expect();fs::remove(root/"extra.kn5");
    fs::remove(flat);
    fs::create_directory(root/"collider");touch(root/"collider"/"collider.kn5");expect();
    fs::remove_all(root/"collider");
#ifndef _WIN32
    for(const char* bad:{"NUL.kn5",".bad.kn5","vehicle:stream.kn5","..\\bad.kn5"}){
        touch(root/bad);expect();fs::remove(root/bad);
    }
    fs::rename(root,game/"redirect-target");touch(game/"redirect-target"/"car.kn5");
    fs::create_directory_symlink(game/"redirect-target",root);expect();
    fs::remove(root);fs::rename(game/"redirect-target",root);expect();
    fs::remove(root/"car.kn5");
#endif
    fs::create_directories(data);touch(body);save(analog,config);expect(body);
    for(int i=0;i<127;++i)touch(root/("readme"+std::to_string(i)));
    expect(); // bounded top-level enumeration
    fs::remove_all(game);
    std::cout<<"Assetto F50 KN5 slot and unmodified folder selection passed\n";
}
