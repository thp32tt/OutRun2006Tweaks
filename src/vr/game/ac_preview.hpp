#pragma once
// Include in hooks_graphics.cpp after QuestCockpitGlassLive::Memory.
// Bounds and CALL metadata are SHA-pinned by verify_ac_preview.py.
// O2SP's direct 49F4D0 can follow 448E40 (the native FrameEnd), so use
// the exact current event and model leaf, not an XR pose or a race ticket.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace OutRunVR::AcPreview {
using Original=void(__cdecl*)(EVWORK_CAR*,int,int);
using Renderer=void(__cdecl*)(EVWORK_CAR*,int,int,bool,Original);
using Queue=void(__cdecl*)();
inline std::atomic<Renderer> Installed{nullptr};

struct Owner {
    EVWORK_CAR* car;
    int model;
    bool c2c;
    unsigned mode;
    bool revoked=false;
};
inline thread_local Owner* Active=nullptr;

// +10 is a lane, not a vehicle model. The verified caller pushes the
// sign-extended +11, and passes 0 for variant. Resolve tuned aliases only
// when selecting assets, never when validating the native queue bank.
inline bool Live(const Owner& owner) noexcept {
    const auto* p=owner.car;
    if(!p||owner.model<0||owner.model>=30||!Game::current_mode||
       static_cast<unsigned>(*Game::current_mode)!=owner.mode||
       (owner.mode!=STATE_MENU&&owner.mode!=STATE_SELECTOR&&owner.mode!=STATE_SUMO_FE)||
       QuestCockpitV2::InSceneEffect()||!Game::g_EventIsOpenFlag||
       (Game::g_EventIsOpenFlag[8]&3u)!=2u)return false;
    auto* slot=Game::event(8);
    if(!slot||slot->data<EVWORK_CAR>()!=p||
       slot->EventFunc.Disp!=reinterpret_cast<decltype(slot->EventFunc.Disp)>(
           Module::exe_ptr(owner.c2c?0x9f500:0x9f4d0))||
       !QuestCockpitGlassLive::Memory(p,sizeof(*p))||
       p->dword0!=8u||static_cast<int>(p->car_kind_11)!=owner.model||
       (p->flags_4&0xc000u)!=0x4000u)return false;
    if(!owner.c2c)return true;
    // No C2C hidden/locked alternate, nor a forced debug draw mode.
    const auto* alt=Module::exe_ptr<const std::int32_t>(0x24d198);
    if((p->flags_4&0x40u)||!QuestCockpitGlassLive::Memory(alt,sizeof(*alt)))return false;
    std::int32_t value;
    std::memcpy(&value,alt,sizeof(value));
    return value==-1;
}
inline bool Current(EVWORK_CAR* p,int model,bool c2c) noexcept {
    auto* a=Active;
    if(!a||a->revoked||a->car!=p||a->model!=model||a->c2c!=c2c)return false;
    if(!Live(*a))a->revoked=true;
    return !a->revoked;
}
inline void Dispatch(EVWORK_CAR* p,int model,int variant,bool c2c) {
    const auto original=Module::fn_ptr<Original>(c2c?0x6ae70:0x6a560);
    const auto render=Installed.load(std::memory_order_acquire);
    if(Active)Active->revoked=true;
    if(Active||!render||variant!=0||!Game::current_mode){
        original(p,model,variant);return;
    }
    Owner owner{p,model,c2c,static_cast<unsigned>(*Game::current_mode)};
    if(!Live(owner)){original(p,model,variant);return;}
    struct Scope {
        explicit Scope(Owner& v){Active=&v;}
        ~Scope(){Active=nullptr;}
    } scope(owner);
    // The renderer owns exactly one original invocation, even on fallback.
    // It is also responsible for the selected asset, model layout, private
    // raster/attachment and matching PMT evidence. No suppression here.
    render(p,model,variant,c2c,original);
}
inline void __cdecl O2sp(EVWORK_CAR* p,int m,int v){Dispatch(p,m,v,false);}
inline void __cdecl C2c(EVWORK_CAR* p,int m,int v){Dispatch(p,m,v,true);}

struct Fingerprint {unsigned first,last;std::uint64_t digest;};
inline constexpr Fingerprint Windows[]={
    {0x9f4d0,0x9f4e0,0x3bf1bebe856365b3ull},
    {0x9f500,0x9f510,0xb57ca7a06daa892cull},
    {0x6c0fa,0x6c10f,0x0635253dadcf184cull},
    {0x6c1aa,0x6c1bf,0x45562f052e464afbull},
    // Skip only the existing CalcPeraShadow nullsub replacements.
    {0x6a560,0x6ac76,0x1022fdaf72dd3ceeull},
    {0x6ac7b,0x6ae70,0xf9d575fa0c597ac4ull},
    {0x6ae70,0x6b766,0xf35b1b510d4972dcull},
    {0x6b76b,0x6ba20,0xba18f9bf3ea48c15ull},
    {0x052b0,0x052bb,0x097648dee5a37d8eull}
};
inline constexpr unsigned Begins[]={0x6a640,0x6a71d,0x6acb7,0x6b02c,0x6b7a3};
inline constexpr unsigned Ends[]={0x6a6c3,0x6ab76,0x6ae5d,0x6b657,0x6b9f8};
inline bool Match(Fingerprint range) noexcept {
    const auto* code=Module::exe_ptr<const std::uint8_t>(range.first);
    const auto count=range.last-range.first;
    if(!QuestCockpitGlassLive::Memory(code,count))return false;
    std::uint64_t h=1469598103934665603ull;
    for(unsigned i=0;i<count;++i){h^=code[i];h*=1099511628211ull;}
    return h==range.digest;
}
template<class Ptr>
inline bool Targets(unsigned rva,Ptr target) noexcept {
    const auto* call=Module::exe_ptr<const std::uint8_t>(rva);
    if(!target||!QuestCockpitGlassLive::Memory(call,5)||call[0]!=0xe8)return false;
    std::uint32_t delta;
    std::memcpy(&delta,call+1,4);
    return delta==static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(target)-
        reinterpret_cast<std::uintptr_t>(call+5));
}
inline bool Install(Renderer render,Queue begin,Queue end) noexcept {
    if(!render||!begin||!end||Installed.load(std::memory_order_acquire))return false;
    for(auto w:Windows)if(!Match(w))return false;
    for(auto rva:Begins)if(!Targets(rva,Module::exe_ptr(0x52b0)))return false;
    for(auto rva:Ends)if(!Targets(rva,Module::exe_ptr(0x52c0)))return false;
    if(!Targets(0x6c102,Module::exe_ptr(0x6a560))||
       !Targets(0x6c1b2,Module::exe_ptr(0x6ae70)))return false;

    // HookManager startup only. Publish the renderer last. Installed
    // pass-throughs remain native on incomplete installation.
    const auto bind=[](unsigned rva,auto fn){
        Memory::VP::InjectHook(Module::exe_ptr(rva),fn,Memory::HookType::Call);
        return Targets(rva,fn);
    };
    for(auto rva:Begins)if(!bind(rva,begin))return false;
    for(auto rva:Ends)if(!bind(rva,end))return false;
    if(!bind(0x6c102,&O2sp)||!bind(0x6c1b2,&C2c))return false;
    Installed.store(render,std::memory_order_release);
    return true;
}
} // namespace OutRunVR::AcPreview
