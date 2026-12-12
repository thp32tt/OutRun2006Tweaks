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
    const auto game=fs::temp_directory_path()/("outrun-ac-source-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(game));
    const auto root=game/"ExternalCars"/"AssettoCorsa"/"F50";
    const auto folder=root/"my_F50";
    const auto body=folder/"my_F50.kn5";
    auto touch=[](const fs::path& p){std::ofstream f(p);f<<"fixture";assert(f.good());};
    auto expect=[&](fs::path target={}){
        fs::path out="must-clear-stale-selection";std::string error="stale-error";
        assert(ResolveAssettoF50Kn5(game,out,error)==!target.empty());
        assert(out==target);
        assert(error.empty()==!target.empty());
    };
    expect();
    fs::create_directories(folder/"skins"/"my_skin");
    touch(folder/"collider.kn5");touch(folder/"my_F50_LOD_B.kn5");
    expect(); // never select arbitrary nested LOD or collider
    touch(body);expect(body);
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
    fs::remove(body);fs::create_symlink(outside,body);expect();fs::remove(body);
    fs::create_hard_link(outside,body);expect();fs::remove(body);
    fs::create_directory_symlink(game,root/"redirect");expect();fs::remove(root/"redirect");
#endif
    fs::remove_all(folder);
    touch(root/"COLLIDER.KN5");expect();
    const auto flat=root/"My car.Kn5";touch(flat);expect(flat);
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
    fs::remove(root);fs::rename(game/"redirect-target",root);expect(root/"car.kn5");
    fs::remove(root/"car.kn5");
#endif
    touch(flat);
    for(int i=0;i<127;++i)touch(root/("readme"+std::to_string(i)));
    expect(); // bounded top-level enumeration
    fs::remove_all(game);
    std::cout<<"Assetto F50 KN5 slot and unmodified folder selection passed\n";
}
