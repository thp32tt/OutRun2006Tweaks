#pragma once
#define OUTRUN_AC_DEBUG_IDENTITY 1
// Optional, game-process-only AC diagnostics. Independent of the normal
// release logger and all existing probes. Begin at D3DInit, not in DllMain.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include "ac_diagnostic_policy.hpp"
#include "ac_vehicle_identity.hpp"

namespace OutRunVR::AcDebug {
namespace Detail {
struct LastError {
    DWORD saved=GetLastError();
    ~LastError() noexcept {SetLastError(saved);}
};
inline bool Enabled() noexcept {
    static const bool enabled=[]() noexcept {
        LastError restore;
        wchar_t flag[2]{};
        return GetEnvironmentVariableW(L"OUTRUN_AC_DEBUG",flag,2)==1 && flag[0]==L'1';
    }();
    return enabled;
}

enum Channel : unsigned {ViewLog,LoadLog,ResultLog,FallbackLog,PairLog,DeviceLog,IdentityLog,ImageLog,GearLog,MonoDrawLog,StereoDrawLog,StereoStageLog,Count};
inline std::atomic_flag busy=ATOMIC_FLAG_INIT;
struct Guard {
    bool held=!busy.test_and_set(std::memory_order_acquire);
    ~Guard() noexcept {if(held)busy.clear(std::memory_order_release);}
};
// Process lifetime, never schedule cleanup in the DLL loader. WriteFile
// commits each row to the OS; the handle is readable while the game runs.
inline HANDLE file=INVALID_HANDLE_VALUE;
inline bool attempted=false;
// HookManager can reject the selector before D3DInit opens the log. Hold
// just this bit under Guard, never borrowed strings, file paths or handles.
inline bool pendingPreviewRefusal=false;
inline ULONGLONG epoch=0;
inline Policy::Budget channels[Count]{};

inline const char* Field(const wchar_t* key,char (&out)[97],bool skin=false) noexcept {
    wchar_t value[97]{};
    const DWORD n=GetEnvironmentVariableW(key,value,97);
    return n>=97?"INVALID":Policy::Leaf(out,value,skin);
}
inline HANDLE Open() noexcept {
    wchar_t path[1024]{};
    const DWORD n=GetModuleFileNameW(nullptr,path,1024);
    if(!n||n>=1024)return INVALID_HANDLE_VALUE;
    auto* tail=std::wcsrchr(path,L'\\');
    if(!tail || tail-path>900)return INVALID_HANDLE_VALUE;
    ++tail;
    constexpr wchar_t folder[]=L"AC-Logs";
    std::wmemcpy(tail,folder,sizeof(folder)/sizeof(wchar_t));
    if(!CreateDirectoryW(path,nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)
        return INVALID_HANDLE_VALUE;
    const DWORD attr=GetFileAttributesW(path);
    if(attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY) ||
       (attr&FILE_ATTRIBUTE_REPARSE_POINT))return INVALID_HANDLE_VALUE;
    tail+=sizeof(folder)/sizeof(wchar_t)-1;
    FILETIME t{};
    GetSystemTimeAsFileTime(&t);
    for(unsigned i=0;i<16;++i){
        const int size=std::swprintf(tail,96,L"\\AC-%08lX%08lX-%lu-%u.log",
            t.dwHighDateTime,t.dwLowDateTime,GetCurrentProcessId(),i);
        if(size<=0||size>=96)break;
        const HANDLE handle=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,
                                        CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle!=INVALID_HANDLE_VALUE)return handle;
        if(GetLastError()!=ERROR_FILE_EXISTS)break;
    }
    return INVALID_HANDLE_VALUE;
}
inline void Write(const char* row,int size) noexcept {
    DWORD count=0;
    if(size<=0 || size>=768)return;
    if(!WriteFile(file,row,static_cast<DWORD>(size),&count,nullptr) ||
       count!=static_cast<DWORD>(size)){
        CloseHandle(file);
        file=INVALID_HANDLE_VALUE;
        OutputDebugStringA("AC diagnostic log write failed; game continues.\n");
    }
}
inline std::uint64_t Hash(std::uint64_t seed,const char* s) noexcept {
    if(s)for(unsigned i=0;i<96 && s[i];++i)
        seed=(seed^static_cast<unsigned char>(s[i]))*1099511628211ULL;
    return (seed^255u)*1099511628211ULL;
}
template<class... Args>
inline void Event(Channel channel,const char* name,const char* status,const char* detail,
                  const char* source,int id,int code,const char* extra,Args... args) noexcept {
    if(!Enabled())return;
    LastError restore;
    Guard lock;
    if(!lock.held)return;
    if(file==INVALID_HANDLE_VALUE){
        if(!attempted&&channel==ResultLog&&id==-1&&status&&detail&&
            !std::strcmp(status,"STOCK")&&!std::strcmp(detail,"PREVIEW_EDGE_NOT_VERIFIED"))
            pendingPreviewRefusal=true;
        return;
    }
    const auto now=GetTickCount64();
    // A selected car is fixed for this process. One bounded gear note,
    // independent of the normal CPU/GPU status channel's burst budget.
    if(channel==GearLog&&channels[channel].written)return;
    const auto key=(static_cast<std::uint64_t>(static_cast<unsigned>(id))<<32)|
                   static_cast<unsigned>(code);
    const auto signature=Hash(Hash(Hash(key,status),detail),source);
    if(!channels[channel].Admit(signature?signature:1,now))return;
    char fields[384]{},row[768]{},a[97]{},b[97]{},c[97]{};
    if(*extra)std::snprintf(fields,sizeof(fields),extra,args...);
    const int n=std::snprintf(row,sizeof(row),
        "event=%s ms=%llu status=%s detail=%s source=%s carId=%d%s\r\n",
        name,static_cast<unsigned long long>(now-epoch),Policy::Token(a,status),
        Policy::Token(b,detail),Policy::Token(c,source),id,fields);
    Write(row,n);
}
} // namespace Detail

inline void Begin(bool vr) noexcept {
    using namespace Detail;
    if(!Enabled())return;
    LastError restore;
    Guard lock;
    if(!lock.held||attempted)return;
    attempted=true;
    epoch=GetTickCount64();
    file=Open();
    if(file==INVALID_HANDLE_VALUE){
        OutputDebugStringA("AC diagnostics unavailable: cannot create game-local AC-Logs.\n");
        return;
    }
#ifdef OUTRUN_VR_BUILD_SHA
    constexpr const char* build=OUTRUN_VR_BUILD_SHA;
#else
    constexpr const char* build="unknown";
#endif
    char row[768]{},mode[97]{},car[97]{},slot[97]{},skin[97]{},all[97]{},kn5[97]{};
    const int n=std::snprintf(row,sizeof(row),
        "event=begin build=%s route=%s requested=%s car=%s slot=%s skin=%s allViews=%s kn5=%s pid=%lu\r\n",
        build,vr?"VR":"2D",Field(L"OUTRUN_AC_MODE",mode),
        Field(L"OUTRUN_VR_ASSETTO_KN5_CAR",car),Field(L"OUTRUN_VR_ASSETTO_KN5_SLOT",slot),
        Field(L"OUTRUN_VR_ASSETTO_KN5_SKIN",skin,true),Field(L"OUTRUN_AC_ALL_VIEWS",all),
        Field(L"OUTRUN_VR_ASSETTO_KN5_TEST",kn5),GetCurrentProcessId());
    Write(row,n);
    if(file!=INVALID_HANDLE_VALUE&&pendingPreviewRefusal){
        // One fixed startup receipt immediately after begin. The result
        // concerns only the selector; the player's race owner is separate.
        constexpr char refusal[]="event=result ms=0 status=STOCK detail=PREVIEW_EDGE_NOT_VERIFIED source=NONE carId=-1\r\n";
        Write(refusal,static_cast<int>(sizeof(refusal)-1));
        pendingPreviewRefusal=false;
    }
}
// Capture the observed routing tuple, not a claim of replacement. In particular
// requested slot, model, vehicle kind and the lane can legitimately differ.
inline void Identity(int requested,int model,int kind,int lane,int vm,bool preview=false) noexcept {
    if(!Detail::Enabled())return;
    Detail::LastError restore;
    Detail::Guard lock;
    if(!lock.held||Detail::file==INVALID_HANDLE_VALUE)return;
    const int fields[]={requested,model,kind,lane,vm,preview};
    std::uint64_t signature=14695981039346656037ULL;
    for(int field:fields)signature=(signature^static_cast<unsigned>(field))*1099511628211ULL;
    const auto now=GetTickCount64();
    if(!Detail::channels[Detail::IdentityLog].Admit(signature?signature:1,now))return;
    char row[768]{};
    const int n=std::snprintf(row,sizeof(row),
        "event=identity ms=%llu requested=%d model=%d kind=%d lane=%d vm=%d "
        "owner=%s menuVariant=%d assetSlot=%d match=%d\r\n",
        static_cast<unsigned long long>(now-Detail::epoch),requested,model,kind,lane,vm,
        preview?"PREVIEW":"PLAYER",DinoSidecar::AcMenuVariant(model),DinoSidecar::AcAssetSlot(model),
        static_cast<int>(DinoSidecar::AcNativeSelected(model,kind,requested)));
    Detail::Write(row,n);
}
inline void View(bool vr,int camera,int carId,const char* reason) noexcept {
    Detail::Event(Detail::ViewLog,"view",reason,nullptr,vr?"VR":"2D",carId,camera,
                  " route=%s camera=%d",vr?"VR":"2D",camera);
}
inline void Load(const char* status,const char* detail) noexcept {
    const bool gear=status&&(!std::strcmp(status,"GEAR_OMITTED")||!std::strcmp(status,"GEAR_VEC3"));
    Detail::Event(gear?Detail::GearLog:Detail::LoadLog,"load",status,detail,nullptr,-1,0,"");
}
// Numeric mesh/material indexes only; no files, addresses or asset content.
inline void MonoDraw(const char* stage,const char* restoration,const char* api,long hr,
    int mesh,int material,unsigned actualCalls,unsigned successful,unsigned planned,unsigned skipped,
    int firstSkipped,unsigned optionalMaps,const char* rasterStage,const char* bank,int id,
    const char* geo,unsigned delta,unsigned foreign,unsigned stockNull,unsigned returnedNull,
    unsigned stockStride,unsigned observedStride,unsigned returnedStride,unsigned lastStride) noexcept {
    Detail::Event(Detail::MonoDrawLog,"mono_draw",stage,restoration,"KN5",id,0,
        " geo=%s delta=%u foreign=%u nullVB=%u/%u stride=%u/%u/%u/%u api=%s hrKnown=%u hr=0x%08X mesh=%d material=%d dipCalls=%u dipOK=%u planned=%u skipped=%u firstSkip=%d optionalMaps=%u edge=%s restoreBank=%s",
        geo?geo:"NONE",delta,foreign,stockNull,returnedNull,stockStride,observedStride,returnedStride,lastStride,api?api:"NONE",api?1u:0u,static_cast<unsigned>(hr),mesh,material,actualCalls,successful,
        planned,skipped,firstSkipped,optionalMaps,rasterStage,bank?bank:"NONE");
}
// Private stage diagnostics: numeric phase/eye/mesh and witnessed state,
// never resource addresses, model data, or native files.
inline void StereoDraw(unsigned eye,unsigned phase,int id,const char* status,const char* restoration,
    const char* stage,const char* bank,const char* api,long hr,const char* geo,
    unsigned delta,unsigned foreign,unsigned stockNull,unsigned returnedNull,unsigned stockStride,
    unsigned observedStride,unsigned returnedStride,unsigned lastStride,
    unsigned attempted,unsigned submitted,unsigned planned) noexcept {
    Detail::Event(Detail::StereoDrawLog,"vr_draw",status,restoration,"KN5",id,int(eye*4u+phase),
        " eye=%u phase=%u stage=%s restoreBank=%s geo=%s delta=%u foreign=%u nullVB=%u/%u stride=%u/%u/%u/%u api=%s hrKnown=%u hr=0x%08X dipCalls=%u dipOK=%u planned=%u",
        eye,phase,stage,bank?bank:"NONE",geo?geo:"NONE",delta,foreign,stockNull,returnedNull,
        stockStride,observedStride,returnedStride,lastStride,api?api:"NONE",api?1u:0u,static_cast<unsigned>(hr),
        attempted,submitted,planned);
}
inline void StereoStage(unsigned eye,unsigned phase,int id,const char* status) noexcept {
    Detail::Event(Detail::StereoStageLog,"vr_stage",status,"PRIVATE","KN5",id,int(eye*4u+phase),
        " eye=%u phase=%u",eye,phase);
}
// CPU intake only, not a claim that the GPU presented this skin.
inline void Images(bool requested,unsigned total,unsigned hits,unsigned png) noexcept {
    const auto* status=!requested?"EMBEDDED":hits?"SKIN_MATCHED":"SKIN_UNMATCHED";
    Detail::Event(Detail::ImageLog,"images",status,"CPU","KN5",-1,static_cast<int>(hits),
        " references=%u skinMatches=%u embeddedPng=%u",total,hits,png);
}
inline void Result(const char* status,const char* detail,int carId=-1) noexcept {
    Detail::Event(Detail::ResultLog,"result",status,detail,nullptr,carId,0,"");
}
inline void Fallback(const char* reason,const char* detail,const char* source,int carId) noexcept {
    Detail::Event(Detail::FallbackLog,"fallback",reason,detail,source,carId,0,"");
}
inline void Device(const char* status,long hr=0) noexcept {
    Detail::Event(Detail::DeviceLog,"device",status,nullptr,nullptr,-1,static_cast<int>(hr),
                  " hr=0x%08X",static_cast<unsigned>(hr));
}
inline void Pair(const char* phase,long hr,std::uint64_t present,std::uint64_t nativeFrame,
                 std::uint64_t pose,std::uint64_t resource) noexcept {
    Detail::Event(Detail::PairLog,"pair",phase,nullptr,"VR",-1,static_cast<int>(hr),
        " hr=0x%08X present=%llu native=%llu pose=%llu generation=%llu hmd=UNTESTED",
        static_cast<unsigned>(hr),static_cast<unsigned long long>(present),
        static_cast<unsigned long long>(nativeFrame),static_cast<unsigned long long>(pose),
        static_cast<unsigned long long>(resource));
}
// Only final game-side shared-frame receipts may carry view provenance.
// Use the frozen native owner, never the most recent ELIGIBLE/view event.
// This does not call device/owner callbacks or report display in the headset.
template<class Key,class Input,class Raster>
inline void Pair(const char* phase,long hr,const Key& key,const Key& completed,
                 const Key& staged,const Input& input,const Raster& frozen) noexcept {
    if(!Detail::Enabled())return;
    const auto& scene=input.acScene;
    using Phase=decltype(scene.phase);
    const char* route=scene.phase==Phase::Race?"VR_PLAYER":scene.phase==Phase::Start?"VR_START65":
                      scene.phase==Phase::Goal?"VR_GOAL":nullptr;
    if(!hr&&phase&&(!std::strcmp(phase,"CANDIDATE_PAIR_SHARED_FRAME_PUBLISHED")||
                    !std::strcmp(phase,"STOCK_RESERVE_SHARED_FRAME_PUBLISHED"))&&
       key.Same(completed)&&key.Same(staged)&&input.pose==key.pose&&input.nativeFrame==key.nativeFrame&&
       input.player==key.player&&route&&scene.player==key.player&&scene.camera&&
       scene.mode>=0&&scene.mode<=2&&scene.mode==input.acCamera&&
       input.carId<30&&input.carId==DinoSidecar::AcMenuVariant(scene.model)&&frozen.Matches(input)){
        // Rate-limit by outcome, scene, menu variant and view. Frame numbers,
        // model bytes and addresses must never become high-frequency log keys.
        Detail::Event(Detail::PairLog,"pair",phase,route,"VR",input.carId,scene.mode,
            " hr=0x%08X present=%llu native=%llu pose=%llu generation=%llu hmd=UNTESTED"
            " model=%d menuVariant=%d assetSlot=%d camera=%d",
            static_cast<unsigned>(hr),static_cast<unsigned long long>(key.present),
            static_cast<unsigned long long>(key.nativeFrame),static_cast<unsigned long long>(key.pose),
            static_cast<unsigned long long>(key.resource),scene.model,static_cast<int>(input.carId),
            static_cast<int>(DinoSidecar::AcAssetSlot(scene.model)),scene.mode);
        return;
    }
    Pair(phase,hr,key.present,key.nativeFrame,key.pose,key.resource);
}
} // namespace OutRunVR::AcDebug
