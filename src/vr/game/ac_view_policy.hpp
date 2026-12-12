#pragma once
#include <atomic>
#include <string_view>
#include "external_car_selection.hpp"
#include "external_car_native_stock_replay.hpp"

namespace OutRunVR::DinoSidecar {
// AC launch is an explicit opt-in, never inferred from an installed file,
// a headset going away, the legacy diagnostics switch or a desktop fallback.
enum class AcMode { Off, Desktop, Stereo };
inline AcMode AcRequested(const wchar_t* mode,const wchar_t* all) noexcept {
    if(!mode||!all||std::wstring_view(all)!=L"1")return AcMode::Off;
    const std::wstring_view value(mode);
    return value==L"2D"?AcMode::Desktop:value==L"VR"?AcMode::Stereo:AcMode::Off;
}
inline std::atomic<bool> AcDesktopResetCovered{false};
// Retail creation queue: +10 is the player/lane index, +11 is the signed
// vehicle model argument used at the display edge. Never alias a PMT layout.
constexpr unsigned char AcModel(bool all,int model,unsigned char legacy) noexcept {
    return !all?legacy:static_cast<unsigned char>(model>=0&&model<30?model:255);
}
constexpr bool AcSelected(int model,int signedKind,int selected) noexcept {
    return model==signedKind&&model>=0&&model<30&&selected>=0&&selected<=29&&
        MatchesFerrariSelection(static_cast<unsigned char>(model),selected);
}
constexpr bool AcView(bool all,int camera) noexcept {
    return all?(camera>=0&&camera<=2):camera==1;
}
// Canonical EXE metadata verified in 49001258248. Only the exact alternate
// (+04) body and the independently observed optional +14 part may be added.
// No guessed ranges, guessed low bits, or aliasing tuned IDs to base banks.
constexpr std::uint32_t AcAlternateId(int model) noexcept {
    const auto* p=NativeModelProfileFor(model);
    return p?p->prefix|((model==1||model==9||model==16||model==24)?4u:16u):0u;
}
constexpr std::uint32_t AcAuxId(int model) noexcept {
    return model==0?0x1001au:model==8?0x9001bu:model==15?0x14e001au:0xffffffffu;
}
inline std::uint32_t AcAlternateParts(const std::uint32_t* layout) noexcept {
    std::uint32_t bits=0;
    for(const auto index:{0x18u,0x19u})if(layout[index]!=0xffffffffu)
        bits|=std::uint32_t{1}<<(layout[index]&31u);
    return bits; // caller has already checked exact bank and body masks
}
// A desktop leaf is NEVER a stereo replay owner. A real mesh receipt must
// precede the first omission. Unknown groups and nested scopes fail closed.
struct AcMonoGroups {
    int model=-1;
    bool c2c=false;
    std::uint32_t alternate=0;
    bool active=false,started=false,failed=false,rendering=false,drawn=false;
    unsigned opened=0,closed=0,omissions=0;
    unsigned Expected() const noexcept {return c2c||alternate?2u:3u;}
    void Begin(bool empty) noexcept {
        if(active||!empty||opened!=closed||opened>=Expected())failed=true;
        ++opened;active=true;started=false;
    }
    void Started(bool ok) noexcept {
        if(!active||started||!ok)failed=true;
        started=true;
    }
    void End(bool empty) noexcept {
        if(!active||!started||!empty||opened!=closed+1)failed=true;
        ++closed;active=false;started=false;
    }
    bool Owns(std::uint32_t object) const noexcept {
        const auto* profile=NativeModelProfileFor(model);
        if(!profile||!active||!started||!opened||opened>Expected())return false;
        if(alternate&&opened==2&&object==alternate)return true;
        if(!alternate&&opened==1&&object!=0xffffffffu&&object==AcAuxId(model))return true;
        if((object&0xffff0000u)!=profile->prefix||(object&0xffffu)>=32)return false;
        unsigned parts=profile->parts[opened-1];
        if(c2c)parts=opened==1?(profile->parts[0]|profile->parts[1]):profile->parts[2];
        if(alternate)parts=opened==2?alternateParts:0;
        return (parts&(1u<<(object&0xffffu)))!=0;
    }
    std::uint32_t alternateParts=0;
    template<class Draw>
    bool Admit(bool owned,bool current,Draw&& draw) noexcept {
        if(!active)return false;
        if(!started||!owned||!current||rendering)failed=true;
        if(failed)return false;
        if(!drawn){
            rendering=true;
            const bool complete=draw();
            rendering=false;
            if(!complete||failed){failed=true;return false;}
            drawn=true;
        }
        ++omissions;return true;
    }
    bool Complete() const noexcept {
        return !failed&&!active&&!rendering&&drawn&&omissions&&opened==Expected()&&closed==opened;
    }
};
} // OutRunVR::DinoSidecar
