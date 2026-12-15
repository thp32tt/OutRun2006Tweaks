#include "../src/vr/game/ac_runtime_diagnostics.hpp"
#include <cstring>
#include <thread>
#include "../src/vr/game/external_car_native_stock_replay.hpp"

// Keep the real immutable input comparison; no D3D objects or game pointers.
static void checkViews(){
    using namespace OutRunVR::DinoSidecar;
    struct Input {
        float world[16]{},centerView[16]{},centerProjection[16]{};
        std::uint64_t bodyGeneration=9,dashboardGeneration=0,nativeFrame=3,pose=4;
        std::uintptr_t player=42;
        decltype(nullptr) nativeCurrent=nullptr,publishCurrent=nullptr;
        unsigned slot=1,carId=2;
        int acCamera=0;
        AcSceneWitness acScene{AcSceneWitness::Phase::Race,42,43,0,0};
        bool acAlternate=false,includeDashboard=false;
        struct {bool valid=false;float speedKph=0,rpm=0;unsigned gear=0;} dashboard;
    } in;
    const IsolatedVehicleKey key{5,0,2,3,4,42};
    constexpr auto candidate="CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED";
    auto report=[&](const char* status){
        OutRunVR::AcDebug::Pair(status,0,key,key,key,in,NativeVehicleStageRaster::Capture(in));
    };
    for(int camera:{0,1,2}){
        in.acCamera=in.acScene.mode=camera;
        report(candidate);report(candidate);
        if(camera==1)report("STOCK_RESERVE_SHARED_FRAME_PUBLISHED");
    }
    in.acScene.model=15;in.carId=17;report(candidate);
    auto stale=key;++stale.present;
    in.acCamera=in.acScene.mode=0;
    OutRunVR::AcDebug::Pair(candidate,0,key,stale,key,in,NativeVehicleStageRaster::Capture(in));
}

int main(int argc, char** argv) {
    using namespace OutRunVR::AcDebug;
    const bool vr=argc>=2 && std::strcmp(argv[1],"VR")==0;
    SetLastError(8921);
    // Mirror the one selector refusal reported by HookManager before D3DInit.
    // Repeated attempts coalesce; unrelated early events must never be replayed.
    Result("STOCK","OTHER_EARLY_DETAIL",-1);
    if(argc==3 && std::strcmp(argv[2],"reject-preview")==0){
        for(int i=0;i<2;++i){
            View(vr,-1,-1,"PREVIEW_EDGE_NOT_VERIFIED");
            Result("STOCK","PREVIEW_EDGE_NOT_VERIFIED",-1);
        }
    }
    if(GetLastError()!=8921 || Detail::attempted) return 12;
    Begin(vr);
    if(GetLastError()!=8921) return 10;
    Begin(vr);
    Identity(2,0,0,0,1);
    Identity(2,0,0,0,1,true);
    Identity(0,0,0,0,1);
    Identity(2,15,15,3,1);
    Identity(2,0,15,0,1);
    Identity(2,2,2,0,1);
    Identity(2,0,0,2,1);
    Identity(2,0,0,0,2);
    Load("REQUEST","KN5");
    Load("GEAR_VEC3","KN5_GEAR_VECTOR_P3_C4");
    Load("GEAR_OMITTED","KN5_GEAR_VECTOR_P2_C3");
    Load("CPU_FAILED","KN5_VISUAL_UNSUPPORTED_DDS: private.dds");
    Load("CPU_FAILED","KN5_VISUAL_UNSUPPORTED_PNG: private.png");
    Images(true,5,0,1);
    Images(true,5,1,0);
    Images(false,5,0,1);
    Load("GPU_READY","AC_VISUAL");
    View(vr,1,17,"PLAYER");
    Fallback("DIRECTGPU_NOT_READY","WAIT","KN5",17);
    View(vr,2,17,"CHASE");
    Result("REPLACED","NATIVE_MODEL",17);
    if(vr)checkViews();
    Pair("CANDIDATE_EVENT_QUEUED",0,1,2,3,4);
    Pair("CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED",0,2,3,4,5);
    Result("BAD\nevent=begin","X:\\private\\folder");
    if(GetLastError()!=8921) return 11;
    const auto spam=[vr]{
        for(unsigned i=0;i<20000;++i){
            View(vr,static_cast<int>(i%4),17,"PLAYER");
            Identity(2,0,0,0,1);
            Pair("CANDIDATE_EVENT_QUEUED",0,i,i+1,i+2,i+3);
            Pair("CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED",0,i,i+1,i+2,i+3);
            Result("REPLACED","NATIVE_MODEL",static_cast<int>(i));
        }
    };
    std::thread t(spam);
    spam();
    t.join();
    Device("DEVICE_LOST",static_cast<long>(0x88760868u));
    Device("RESET_BEGIN");
    Device("RESOURCES_RECREATED");
    Load("CPU_FAILED","KN5_GAUGE_MISSING_BINDINGS");
    return 0;
}
