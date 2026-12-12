// Minimal fake engine; header below is the unmodified production adapter.
// Native entrypoints are never executed. Optional Windows input consists only
// of the pinned, in-memory proof windows copied by verify_ac_preview.py.
#include <cassert>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <vector>
#include <array>
#include <algorithm>
#ifndef _MSC_VER
#define __cdecl
#else
#include <fcntl.h>
#include <io.h>
#endif

enum { STATE_GAME=16, STATE_SELECTOR=10, STATE_MENU=9, STATE_SUMO_FE=32 };
struct EVWORK_CAR {
    unsigned dword0=8,flags_4=0x40a1;
    unsigned char car_id_10=0;
    signed char car_kind_11=2;
};
struct Event {
    struct { void (*Disp)(void*)=nullptr; } EventFunc;
    EVWORK_CAR* work=nullptr;
    template<class T>T* data(){return work;}
};
namespace Game {
    static Event slot;
    static unsigned state=STATE_SELECTOR;
    static auto* current_mode=&state;
    static std::uint8_t flags[10]{};
    inline auto* g_EventIsOpenFlag=flags;
    inline Event* event(int id){return id==8?&slot:nullptr;}
}
namespace OutRunVR::QuestCockpitV2 {
    inline bool effect=false;
    inline bool InSceneEffect(){return effect;}
}
namespace QuestCockpitGlassLive {
    inline const void* unreadable=nullptr;
    inline bool Memory(const void* p,std::size_t n){return p&&n&&p!=unreadable;}
}
static std::array<unsigned char,0x250000> image{};
static int stock=0,rendered=0;
static bool nested=false,mutate=false;
static void __cdecl Native(EVWORK_CAR*,int,int){++stock;}
namespace Module {
    template<class T=unsigned char>T* exe_ptr(std::uintptr_t rva){
        assert(rva<image.size());return reinterpret_cast<T*>(&image[rva]);
    }
    template<class T>T fn_ptr(std::uintptr_t rva){
        assert(rva==0x6a560||rva==0x6ae70);return static_cast<T>(&Native);
    }
}
namespace Memory {
    enum class HookType { Call };
    namespace VP {
        static std::vector<std::uintptr_t> sites;
        template<class T>void InjectHook(unsigned char* p,T dest,HookType mode) {
            assert(mode==HookType::Call&&*p==0xe8);
            sites.push_back(static_cast<std::uintptr_t>(p-image.data()));
            auto disp=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(dest)-
                reinterpret_cast<std::uintptr_t>(p+5));
            std::memcpy(p+1,&disp,4);
        }
    }
}

#include "../src/vr/game/ac_preview.hpp"

namespace AP=OutRunVR::AcPreview;
static void __cdecl Begin(){}
static void __cdecl End(){}
static void __cdecl Render(EVWORK_CAR* p,int model,int variant,bool c2c,AP::Original orig){
    ++rendered;
    assert(variant==0&&AP::Current(p,model,c2c));
    assert(!AP::Current(p,model,!c2c));
    assert(!AP::Current(p,model==0?15:0,c2c));
    if(mutate){
        Game::flags[8]=3;
        assert(!AP::Current(p,model,c2c));
        Game::flags[8]=2;
        assert(!AP::Current(p,model,c2c)); // cannot resurrect a retired owner
    }
    if(nested){
        AP::Dispatch(p,model,variant,c2c);
        assert(!AP::Current(p,model,c2c));
    }
    orig(p,model,variant);
}
static void exercise(bool c2c){
    EVWORK_CAR c{},other{};
    auto& s=Game::slot;
    auto* expected=Module::exe_ptr(c2c?0x9f500:0x9f4d0);
    s.EventFunc.Disp=reinterpret_cast<decltype(s.EventFunc.Disp)>(expected);
    s.work=&c;Game::flags[8]=2;
    Game::state=c2c?STATE_SUMO_FE:STATE_SELECTOR;
    auto run=[&](bool ok,int model=2,int variant=0){
        int before=rendered,count=stock;
        AP::Dispatch(&c,model,variant,c2c);
        assert(rendered-before==int(ok)&&stock-count==(nested?2:1));
        assert(!AP::Current(&c,model,c2c));
    };
    for(int i=0;i<30;++i)for(int lane=0;lane<8;++lane){
        c.car_kind_11=static_cast<signed char>(i);
        c.car_id_10=static_cast<unsigned char>(lane);
        run(true,i);
    }
    c.car_kind_11=2;
    run(false,-1);run(false,30);run(false,2,1);run(false,17);
    c.car_kind_11=-1;run(false);c.car_kind_11=2;
    s.work=&other;run(false);s.work=&c;
    Game::flags[8]=3;run(false);Game::flags[8]=0;run(false);Game::flags[8]=2;
    const auto cb=s.EventFunc.Disp;s.EventFunc.Disp=nullptr;run(false);s.EventFunc.Disp=cb;
    auto state=Game::state;Game::state=STATE_GAME;run(false);Game::state=state;
    auto mode=Game::current_mode;Game::current_mode=nullptr;run(false);Game::current_mode=mode;
    c.flags_4=0x8000;run(false);c.flags_4=0;run(false);c.flags_4=0x40a1;
    OutRunVR::QuestCockpitV2::effect=true;run(false);OutRunVR::QuestCockpitV2::effect=false;
    QuestCockpitGlassLive::unreadable=&c;run(false);QuestCockpitGlassLive::unreadable=nullptr;
    if(c2c){
        c.flags_4|=0x40;run(false);c.flags_4&=~0x40u;
        int alt=1;std::memcpy(Module::exe_ptr(0x24d198),&alt,4);run(false);
        alt=-1;std::memcpy(Module::exe_ptr(0x24d198),&alt,4);
    }
    mutate=true;run(true);mutate=false;
    nested=true;run(true);nested=false;run(true);
}

int main(int argc,char**){
    std::memset(Module::exe_ptr(0x24d198),0xff,4);
    assert(!AP::Install(Render,Begin,End));
    assert(Memory::VP::sites.empty());
    if(argc>1){
#ifdef _MSC_VER
        assert(_setmode(_fileno(stdin),_O_BINARY)!=-1);
#endif
        // The Windows runner provides only the checked windows through stdin.
        for(auto range:std::array<std::array<unsigned,2>,4>{{
                {{0x6a560,0x6ba20}},{{0x6c0fa,0x6c1bf}},{{0x9f4d0,0x9f510}},{{0x52b0,0x52bb}}
        }}){
            const auto bytes=range[1]-range[0];
            assert(std::fread(Module::exe_ptr(range[0]),1,bytes,stdin)==bytes);
        }
        for(unsigned rva:{0x6a560,0x6a641,0x6a6c3,0x6ac7b,0x6ae70,0x6b02c,
                          0x6b76b,0x6b9f8,0x6c102,0x6c1b2,0x9f4d0,0x9f500,0x52b0}){
            image[rva]^=1;
            assert(!AP::Install(Render,Begin,End)&&Memory::VP::sites.empty());
            image[rva]^=1;
        }
        assert(AP::Install(Render,Begin,End));
        auto& sites=Memory::VP::sites;std::sort(sites.begin(),sites.end());
        assert((sites==std::vector<std::uintptr_t>{0x6a640,0x6a6c3,0x6a71d,0x6ab76,
            0x6acb7,0x6ae5d,0x6b02c,0x6b657,0x6b7a3,0x6b9f8,0x6c102,0x6c1b2}));
    }else{
        // Synthetic tests never forge a production image.
        AP::Installed.store(Render);
    }
    exercise(false);exercise(true);
    std::printf("AC_PREVIEW_OWNERSHIP_PASS profiles=%d stock=%d installed=%zu\n",rendered,stock,Memory::VP::sites.size());
}
