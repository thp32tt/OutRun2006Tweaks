// AC native portable parent cef3f95d. Explicit, independent 2D and VR routes; no vehicle owner or manager mutation.
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <iterator>
#include "ko_desktop_runtime.hpp"
#include "ko_desktop_literals.hpp"
#include "ko_single_format.hpp"
#include "ko_runtime_hud_policy.hpp"
#include "ko_dnf_call.hpp"
#include "ko_menu_copy_book.hpp"
#include "ko_vr_theater_route.hpp"
#include "ko_ac_menu_route.hpp"
#include <array>
#include <cmath>
#include <cstring>
#include <cfloat>
#include <cstdint>
#include <filesystem>
#include <imgui.h>
#include "hook_mgr.hpp"
#include "plugin.hpp"
#include "game_addrs.hpp"

static_assert(STATE_TITLE==0x04 && STATE_MENU==0x09 && STATE_SELECTOR==0x0a && STATE_SUMO_FE==0x20 && STATE_GAME==0x10);
namespace KoDesktop {
static std::atomic_bool installed{false};
static std::atomic<DWORD> drawingThread{0};
static ImFont* font=nullptr;
static std::atomic_bool ready{false};
static size_t queued=0;
static std::array<bool,1356> glyphsOk{};
static std::array<bool,1356> reported{};
static unsigned reportCount=0;
struct Cmd { uint16_t id; const char* text; short x,y,h; float scaleY; unsigned color, flags; int dnfWidth=0; };
static std::array<Cmd,1024> queue{};
// Dynamic text is owned by its frame queue slot until the draw drains it.
static std::array<std::array<char,768>,1024> formattedQueue{};
static bool vrOptIn=false,vrTheaterOptIn=false,vrHudOptIn=false;
static bool menuOptIn=false,hudOptIn=false;
static int armedDesktopState=-1;
static HudPolicy::Route armedRoute=HudPolicy::Route::Off;
static ImDrawList* submittedHudList=nullptr;
static thread_local HudPolicy::PairGate hudGate;
static bool dnfLayoutVerified=false;
static bool stereoRoute(HudPolicy::Route r){
    return r==HudPolicy::Route::Hud || r==HudPolicy::Route::ResultHud;
}
static bool marker(const char* name) {
    std::error_code error;
    return std::filesystem::is_regular_file(Module::DllPath.parent_path()/"localization"/name,error);
}
static bool requested() {
    if(!Settings::OverlayEnabled) return false;
    if(!Settings::VREnabled)return marker("enable-ko-ac2d-menu.flag")||marker("enable-ko-ac2d-hud.flag");
    return marker("enable-ko-acvr-theater.flag")
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        || marker("enable-ko-acvr-hud.flag")
#endif
        ;
}
static HudPolicy::Route routeNow() {
    using HudPolicy::Route;
    if(!Settings::OverlayEnabled||!Game::current_mode)return Route::Off;
    const int state=int(*Game::current_mode);
    const bool gameplay=Game::is_vr_gameplay_presentation();
    if(!Settings::VREnabled){
        if(vrOptIn)return Route::Off;
        if(menuOptIn && state==STATE_SMPAUSEMENU)return Route::DialogDesktop;
        if(hudOptIn && Dnf::resultPhase(state))return Route::ResultDesktop;
        return (menuOptIn&&AcMenu::accepts(false,state,gameplay))||
               (hudOptIn&&HudPolicy::admitsVrRace(state,gameplay))?Route::Desktop:Route::Off;
    }
    if(!vrOptIn||Settings::UIScalingMode<=0)return Route::Off;
    if(vrTheaterOptIn&&Settings::UILetterboxing>0&&VrTheater::accepts(state,gameplay))return Route::Theater;
    if(vrHudOptIn&&gameplay&&Dnf::resultPhase(state))return Route::ResultHud;
    if(vrHudOptIn&&HudPolicy::admitsVrRace(state,gameplay))return Route::Hud;
    return Route::Off;
}
static void resetFrame() {
    ready=false;queued=0;armedRoute=HudPolicy::Route::Off;armedDesktopState=-1;submittedHudList=nullptr;hudGate.reset();
}
bool hudRenderActive(){return hudGate.active;}
void hudStereoResult(bool success){hudGate.record(success);}
void beginHudStereoPass(){hudGate.begin();}
void endHudStereoPass(){hudGate.end();}
static void copyDrawDataShell(ImDrawData& dst,const ImDrawData& src){
    dst.Clear();dst.Valid=src.Valid;dst.FrameCount=src.FrameCount;
    dst.DisplayPos=src.DisplayPos;dst.DisplaySize=src.DisplaySize;
    dst.FramebufferScale=src.FramebufferScale;dst.OwnerViewport=src.OwnerViewport;dst.Textures=src.Textures;
}
bool splitHudDrawData(ImDrawData* src,ImDrawData& hud,ImDrawData& main){
    if(!src||!submittedHudList)return false;
    ImDrawList* owned=submittedHudList;submittedHudList=nullptr;
    bool found=false;
    for(auto* list:src->CmdLists)found|=list==owned;
    if(!found){hudGate.reset();return false;}
    copyDrawDataShell(hud,*src);copyDrawDataShell(main,*src);
    for(auto* list:src->CmdLists){
        if(list==owned)hud.AddDrawList(list);
        else main.AddDrawList(list);
    }
    return true;
}
void deviceLost(){ resetFrame(); }
void addFont() {
    resetFrame(); font=nullptr;
    if(!requested()) return;
    wchar_t windir[MAX_PATH]{};
    const auto n=GetWindowsDirectoryW(windir, MAX_PATH);
    if(!n || n>=MAX_PATH) return;
    // Use a separate system font. Never replace the existing F11 font.
    for (const wchar_t* f : {L"malgunsl.ttf",L"malgun.ttf"}) {
        auto path=std::filesystem::path(windir)/L"Fonts"/f;
        std::error_code ec;
        if(!std::filesystem::is_regular_file(path,ec)) continue;
        auto utf8=path.u8string();
        font=ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()),20.f);
        if(font) break;
    }
}
static bool readable(const void* address, size_t bytes) {
    MEMORY_BASIC_INFORMATION m{};
    if(!address || !VirtualQuery(address,&m,sizeof m) || m.State!=MEM_COMMIT ||
       (m.Protect&(PAGE_GUARD|PAGE_NOACCESS))) return false;
    const auto prot=m.Protect&0xff;
    if(prot!=PAGE_READONLY && prot!=PAGE_READWRITE && prot!=PAGE_WRITECOPY &&
       prot!=PAGE_EXECUTE_READ && prot!=PAGE_EXECUTE_READWRITE && prot!=PAGE_EXECUTE_WRITECOPY) return false;
    const auto begin=reinterpret_cast<uintptr_t>(address), region=reinterpret_cast<uintptr_t>(m.BaseAddress);
    return begin>=region && begin-region<=m.RegionSize && bytes<=m.RegionSize-(begin-region);
}
static constexpr uintptr_t resolver=0x65EB0, spr=0x2CCE0, sumo=0x2CDD0;
static constexpr uint8_t resolverBytes[]={0x8B,0x44,0x24,0x04,0x8B,0x0D,0x74,0x8D,0x7F,0,0x8B,0x04,0x81,0xC3};
static constexpr uint8_t sprBytes[]={0x81,0xEC,0x08,1,0,0,0xA1,0,0x5A,0x73,0,0x8B,0x8C,0x24,0x0C,1};
static constexpr uint8_t sumoBytes[]={0x81,0xEC,4,1,0,0,0xA1,0,0x5A,0x73,0,0x8B,0x8C,0x24,8,1};
template<size_t N> bool matches(uintptr_t offset,const uint8_t(&pattern)[N]){
    const auto* p=Module::exe_ptr(offset);return readable(p,N) && !memcmp(p,pattern,N);
}
// This exact resolver executes "mov ecx,[0x7f8d74]; mov eax,[ecx+eax*4]; ret".
// No resolver detour, no content-based fallback and no translation-fed printf.
static const char*const* textTable() {
    auto link=reinterpret_cast<const char*const*const*>(uintptr_t{0x7f8d74});
    if(!readable(link,sizeof(*link))) return nullptr;
    auto t=*link; return readable(t,sizeof(*t)*1356)?t:nullptr;
}
// Historical local-text object return 0x8F45A: require the actual direct
// E8 call to Sumo_Printf too. Do not use content lookup or copied buffers.
static bool wrapperSite(uintptr_t ret) {
    constexpr uintptr_t localReturn=0x8F45A;
    if(ret!=reinterpret_cast<uintptr_t>(Module::exe_ptr(localReturn)))return false;
    const auto* call=Module::exe_ptr<uint8_t>(localReturn-5);
    if(!readable(call,5)||call[0]!=0xe8)return false;
    int32_t rel{};std::memcpy(&rel,call+1,sizeof rel);
    return ret+static_cast<uintptr_t>(rel)==reinterpret_cast<uintptr_t>(Module::exe_ptr(sumo));
}
template<size_t N> static bool readAscii(const char* ptr,std::array<char,N>& out,bool controls) {
    if(!ptr)return false;
    const auto addr=reinterpret_cast<uintptr_t>(ptr);
    const bool contiguous=readable(ptr,N); // usual case: one memory-region query, not one per glyph
    for(size_t i=0;i<N;++i){
        if(addr+i<addr || (!contiguous && !readable(reinterpret_cast<const void*>(addr+i),1)))return false;
        const auto ch=*reinterpret_cast<const unsigned char*>(addr+i);
        if(!ch){out[i]=0;return i>0;}
        if(ch>=127 || (ch<32&&(!controls||(ch!='\n'&&ch!='\r'&&ch!='\t'))))return false;
        out[i]=static_cast<char>(ch);
    }
    return false;
}
// SHA-verified canonical x86 parent: get original width, subtract from EDI,
 // locate, resolve same text a second time, then enter the bracketed Sumo_Printf.
 // Fingerprint only untouched bytes before the midhook, and check direct targets.
static constexpr uint8_t dnfLayoutBytes[]={0x68,0x38,0x04,0,0};
static bool callTarget(uintptr_t rva,uintptr_t expected){
    auto* p=Module::exe_ptr<uint8_t>(rva);
    if(!readable(p,5)||p[0]!=0xE8)return false;
    int32_t rel{};std::memcpy(&rel,p+1,4);
    return reinterpret_cast<uintptr_t>(p)+5+rel==reinterpret_cast<uintptr_t>(Module::exe_ptr(expected));
}
static bool verifyDnfLayout(){
    static constexpr uint8_t position[]={0x2b,0xf8,0x53,0x57};
    static constexpr uint8_t pushed[]={0x50};
    return matches(0x97703,dnfLayoutBytes) && callTarget(0x97708,resolver) &&
        matches(0x9770d,pushed) && callTarget(0x9770e,0x2c370) &&
        matches(0x97713,position) && callTarget(0x97717,0x2cc00) &&
        matches(0x9771c,dnfLayoutBytes) && callTarget(0x97721,resolver) && matches(0x97726,pushed);
}
// Buttons at Window+960/DEC copy stock strings into a Text object's buffer.
// Track only these two witnessed roles; all generic copied/player/formatted
// strings and the 16 shared wrapping buffers stay native.
namespace MC=MenuCopies;
static std::atomic_bool menuHooks{false};
static MC::Book<> menuBook{};
static SRWLOCK menuLock=SRWLOCK_INIT;
struct MenuWrite{MenuWrite(){AcquireSRWLockExclusive(&menuLock);}~MenuWrite(){ReleaseSRWLockExclusive(&menuLock);}};
static void menuBorn(SafetyHookContext& c){MenuWrite g;menuBook.born(c.esi);}
static void menuDead(SafetyHookContext& c){MenuWrite g;menuBook.dead(c.ecx);}
static void menuReset(SafetyHookContext& c){MenuWrite g;menuBook.invalidate(c.ecx);}
static void menuOther(SafetyHookContext& c){MenuWrite g;menuBook.invalidate(c.esi);}
static void menuExpose(SafetyHookContext& c){MenuWrite g;menuBook.escape(c.ecx);}
static void menuWriteStart(SafetyHookContext& c){
    auto* obj=reinterpret_cast<const uint32_t*>(uintptr_t(c.esp)+4u);
    if(readable(obj,4)){MenuWrite g;menuBook.invalidate(*obj);}
}
static const Row* rowById(unsigned id){
    const auto it=std::lower_bound(std::begin(rows),std::end(rows),id,[](const Row& a,unsigned k){return a.id<k;});
    return it!=std::end(rows)&&it->id==id?it:nullptr;
}
static void menuWriteEnd(SafetyHookContext& c){
    if(!menuHooks.load()||!c.esi||c.esi>UINTPTR_MAX-0x4e||c.eax<1||c.eax>=240)return;
    const auto sp=uintptr_t(c.esp);
    if(sp>UINTPTR_MAX-0x24u||!readable(reinterpret_cast<const void*>(sp+0x14),16))return;
    const uintptr_t ret=*reinterpret_cast<const uintptr_t*>(sp+0x14);
    const auto role=ret==reinterpret_cast<uintptr_t>(Module::exe_ptr(0x8cbd1))?MC::Button::RightDEC:
                    ret==reinterpret_cast<uintptr_t>(Module::exe_ptr(0x8cbf1))?MC::Button::Left960:MC::Button::None;
    if(role==MC::Button::None)return;
    const char* source=*reinterpret_cast<const char*const*>(sp+0x1c);
    const auto outer=*reinterpret_cast<const uintptr_t*>(sp+0x20);
    const unsigned id=MC::assignedId(outer-reinterpret_cast<uintptr_t>(Module::exe_ptr(0)),role);
    const auto table=textTable();
    if(!id||!table||table[id]!=source)return;
    const auto* row=rowById(id);
    if(!row||formatKind(row->text)!=FormatKind::Literal)return;
    std::array<char,240> original{};
    if(!readAscii(source,original,true)||formatKind(original.data())!=FormatKind::Literal||std::strlen(original.data())!=c.eax)return;
    const char* dst=reinterpret_cast<const char*>(uintptr_t(c.esi)+0x4eu);
    if(!readable(dst,c.eax+1u)||std::memcmp(dst,original.data(),c.eax+1u))return;
    MenuWrite g;menuBook.assign(c.esi,role,row->id,reinterpret_cast<uintptr_t>(source));
}
static const Row* copiedButton(const char*const* table,const char* copy,uintptr_t stack){
    if(!menuHooks.load()||!table||!copy||stack>UINTPTR_MAX-28u||
       !readable(reinterpret_cast<const void*>(stack+24),4))return nullptr;
    const auto caller=*reinterpret_cast<const uintptr_t*>(stack+24);
    const auto role=caller==reinterpret_cast<uintptr_t>(Module::exe_ptr(0x8c94a))?MC::Button::Left960:
                    caller==reinterpret_cast<uintptr_t>(Module::exe_ptr(0x8c9c2))?MC::Button::RightDEC:MC::Button::None;
    const auto a=reinterpret_cast<uintptr_t>(copy);
    if(role==MC::Button::None||a<0x4e)return nullptr;
    MC::Entry e;{MenuWrite g;e=menuBook.get(a-0x4eu,role);}
    if(!e.source||e.id>=1355||table[e.id]!=reinterpret_cast<const char*>(e.source))return nullptr;
    const auto* row=rowById(e.id);
    if(!row||row->id!=e.id||formatKind(row->text)!=FormatKind::Literal)return nullptr;
    std::array<char,240> original{};
    if(!readAscii(table[e.id],original,true))return nullptr;
    const auto n=std::strlen(original.data())+1;
    return readable(copy,n)&&std::memcmp(copy,original.data(),n)==0?row:nullptr;
}
static bool verifyMenuWriters(){
    constexpr uint8_t born[]={0x88,0x46,0x4e,0x89,0x86,0x58,0x04,0,0},
     dead[]={0xc7,0x01,0xa0,0x18,0x5c,0}, clear[]={0x88,0x51,0x4e,0xc7,0x81,0x50,4,0,0},
     begin[]={0x8b,0x4c,0x24,0x08,0x56,0x8b,0x74,0x24,0x08},
     end[]={0x8b,0x44,0x24,0x1c,0x83,0xc4,0x10}, writer1[]={0x8d,0x4e,0x4e,0x68,0,4,0,0},
     writer2[]={0x8d,0x7e,0x4e,0x68,0,4,0,0}, l[]={0xff,0x52,0x0c},r[]={0xff,0x50,0x0c},
     wrap[]={0x83,0xc6,0x4e,0x56,0x68,0x68,0x64,0x62,0};
    for(const auto& p:MC::producers){
        const auto id=p.id;
        const uint8_t idPush[]={0x68,uint8_t(id),uint8_t(id>>8),0,0};
        if(!matches(p.returnRva-21,idPush)||!callTarget(p.returnRva-16,resolver)||
           !callTarget(p.returnRva-5,p.role==MC::Button::RightDEC?0x8cbc0:0x8cbe0))return false;
    }
    return matches(0x8e5a7,born)&&matches(0x8e630,dead)&&matches(0x8e64f,clear)&&
       matches(0x8ee80,begin)&&matches(0x8ee9d,end)&&matches(0x8f1c0,writer1)&&matches(0x8f290,writer2)&&
       matches(0x8c947,l)&&matches(0x8c9bf,r)&&matches(0x8f44c,wrap)&&
       callTarget(0x8ee98,0x180265)&&callTarget(0x8cbcc,0x8ee80)&&callTarget(0x8cbec,0x8ee80)&&
       callTarget(0xddb64,0x8eec0)&&callTarget(0xddbd9,0x8eec0)&&callTarget(0x11eed7,0x8eec0);
}

static void print(SafetyHookContext& c) {
    const auto route=routeNow();
    if(hudGate.active || !installed || GetCurrentThreadId()!=drawingThread || route==HudPolicy::Route::Off || route!=armedRoute || !ready || queued>=queue.size())return;
    if(route==HudPolicy::Route::Desktop&&int(*Game::current_mode)!=armedDesktopState)return;
    auto stack=uintptr_t(c.esp);
    if(stack>UINTPTR_MAX-12)return;
    auto slot=reinterpret_cast<const char**>(stack+4);
    const bool resultOnly=route==HudPolicy::Route::ResultHud || route==HudPolicy::Route::ResultDesktop;
    const auto* retSlot=reinterpret_cast<const uintptr_t*>(stack);
    // When UI scaling is disabled the stage midhook is not installed. In
    // that case *only* the untouched E8 and exact native return prove DNF.
    // Relocated midhook calls use the synchronous one-shot argument slot.
    const bool bracketed=Dnf::pending.take(reinterpret_cast<uintptr_t>(slot));
    const bool direct=!Settings::VREnabled && readable(retSlot,sizeof *retSlot) &&
        *retSlot==reinterpret_cast<uintptr_t>(Module::exe_ptr(0x9772c)) &&
        callTarget(0x97727,sumo);
    const bool dnfOwned=dnfLayoutVerified && (bracketed || direct);
    if(resultOnly && !dnfOwned)return;
    if(!readable(slot,sizeof *slot))return;
    const char* original=*slot;
    auto table=textTable();
    // A canonical resolver+slot identifies ID 1080 even if two language
    // rows alias the same address. Never relax lookup for other callers.
    const Row* row=nullptr;
    if(dnfOwned && table && original && table[1080]==original){
        const auto it=std::lower_bound(std::begin(rows),std::end(rows),1080,
            [](const Row& r,int id){return r.id<id;});
        if(it!=std::end(rows) && it->id==1080)row=it;
    }
    if(!row)row=lookup(table,original);
    // The exact local text-object wrapper may forward a table pointer.
    // Never translate copied buffers or arbitrary player-name content.
    bool fromButton=false;
    if(!row){
        auto retSlot=reinterpret_cast<const uintptr_t*>(stack);
        if(!readable(retSlot,sizeof *retSlot)||!wrapperSite(*retSlot))return;
        std::array<char,3> fmt{};
        if(!readAscii(original,fmt,false)||strcmp(fmt.data(),"%s"))return;
        auto strSlot=reinterpret_cast<const char*const*>(stack+8);
        if(!readable(strSlot,sizeof *strSlot))return;
        original=*strSlot;
        row=lookup(table,original);
        if(!row && !stereoRoute(route)){
            row=copiedButton(table,original,stack);fromButton=(row!=nullptr);
        }
        if(!row||formatKind(row->text)!=FormatKind::Literal)return;
    }
    if(route==HudPolicy::Route::DialogDesktop && !fromButton)return;
    if(resultOnly && !Dnf::accepts(dnfOwned,row->id))return;
    if(!glyphsOk[row->id]) return;
    std::array<char,240> native{};
    if(!readAscii(original,native,true))return;
    const auto kind=formatKind(row->text);
    if(kind==FormatKind::Reject || formatKind(native.data())!=kind)return;
    const char* text=row->text;
    thread_local std::array<char,240> blank{};
    if(kind==FormatKind::Literal){
        if(!mask(native.data(),blank))return;
    }else{
        // Exact stock printf signature and one typed x86 argument only.
        // We do not call printf, modify this argument, or reconstruct va_list.
        auto argSlot=reinterpret_cast<const uint32_t*>(stack+8);
        if(!readable(argSlot,sizeof *argSlot))return;
        const uint32_t raw=*argSlot;
        std::array<char,16> integer{};
        std::array<char,97> ascii{};
        std::string_view param;
        if(kind==FormatKind::Integer){
            int32_t value{};std::memcpy(&value,&raw,sizeof value);
            if(!integerArg(value,integer))return;
            param=integer.data();
        }else{
            if(!readAscii(reinterpret_cast<const char*>(uintptr_t(raw)),ascii,false))return;
            param=ascii.data();
        }
        if(!plainAscii(param))return;
        for(unsigned char ch:param)if(!font || !font->IsGlyphInFont(ImWchar(ch)))return;
        std::array<char,240> nativeExpanded{};
        auto& translated=formattedQueue[queued];
        if(!compose(native.data(),kind,param,nativeExpanded) ||
           !compose(row->text,kind,param,translated) ||
           !mask(nativeExpanded.data(),blank))return;
        text=translated.data();
    }
    Cmd cmd{row->id,text,*Module::exe_ptr<short>(0x556BB8),*Module::exe_ptr<short>(0x556BBA),
            *Module::exe_ptr<short>(0x556BBE),*Module::exe_ptr<float>(0x556BC8),
            *Module::exe_ptr<unsigned>(0x556BCC),*Module::exe_ptr<unsigned>(0x556BD8)};
    if(!std::isfinite(cmd.scaleY) || std::abs(cmd.scaleY)>32 || std::abs(int(cmd.h))>512) return;
    if((route==HudPolicy::Route::Hud||(route==HudPolicy::Route::Desktop&&armedDesktopState==0x10)) && !Dnf::accepts(dnfOwned,row->id) && !HudPolicy::admitsHudId(cmd.id,cmd.h,cmd.scaleY))return;
    if(Dnf::accepts(dnfOwned,row->id)){
        if((cmd.flags&7u)!=1u || cmd.scaleY!=1.f ||
           *Module::exe_ptr<float>(0x556BC4)!=1.f)return;
        using StockWidth=int(__cdecl*)(const char*);
        // Only the exact resolver pointer is measured. No substituted text
        // is ever passed to the game's narrow-byte native width routine.
        cmd.dnfWidth=reinterpret_cast<StockWidth>(Module::exe_ptr(0x2c370))(original);
        if(cmd.dnfWidth<1 || cmd.dnfWidth>640)return;
    }
    queue[queued++]=cmd;
    // Keep native output until the previous independent HUD pass completed
    // both eyes. On route loss the next frame re-arms with a near-invisible probe.
    if(!stereoRoute(route) || hudGate.maySuppress())*slot=blank.data();
}
void draw() {
    const auto route=routeNow();
    submittedHudList=nullptr;
    if(!installed||route==HudPolicy::Route::Off||!font){resetFrame();return;}
    const int desktopState=route==HudPolicy::Route::Desktop?int(*Game::current_mode):-1;
    if(route!=armedRoute||desktopState!=armedDesktopState){resetFrame();armedRoute=route;armedDesktopState=desktopState;}
    drawingThread=GetCurrentThreadId();
    const auto pixels=ImGui::GetIO().DisplaySize;
    const auto bounds=OutRunVR::UI::BuildMenuContentBounds(pixels.x,pixels.y);
    if(route==HudPolicy::Route::Theater && !bounds.valid()){resetFrame();return;}
    if(!ready) {
        if(ImGui::GetIO().DisplaySize.x<=0 || ImGui::GetIO().DisplaySize.y<=0 || !font->IsGlyphInFont(0xd55c)) return;
        // Built-in rows contain verified UTF-8 BMP text, no arbitrary paths/input.
        // Keep stock if this exact font lacks even one visible glyph in the row.
        for (const Row& row:rows) {
            bool ok=true;
            for(auto p=reinterpret_cast<const unsigned char*>(row.text);*p;) {
                unsigned cp=*p++;
                if(cp>=0xc0 && cp<0xe0){cp=((cp&31)<<6)|(*p++&63);}
                else if(cp>=0xe0 && cp<0xf0){cp=((cp&15)<<6)|(*p++&63);cp=(cp<<6)|(*p++&63);}
                else if(cp>=0x80){ok=false;break;}
                if(cp>=32 && !font->IsGlyphInFont(static_cast<ImWchar>(cp))){ok=false;break;}
            }
            glyphsOk[row.id]=ok;
        }
        ready=true;
        return; // start suppressing originals only after first Korean-capable frame
    }
    const auto d=ImGui::GetIO().DisplaySize;
    if(d.x<=0 || d.y<=0) {resetFrame();return;}
    auto* list=ImGui::GetBackgroundDrawList(); // below F11, above the game framebuffer
    const float sx=Game::screen_scale?Game::screen_scale->x:d.x/640.f;
    const float sy=Game::screen_scale?Game::screen_scale->y:d.y/480.f;
    if(!std::isfinite(sx)||!std::isfinite(sy)||sx<=0||sy<=0){resetFrame();return;}
    const bool uniform=Settings::UIScalingMode>0;
    const bool hud=stereoRoute(route);
    const bool theater=route==HudPolicy::Route::Theater;
    float nativeW=d.x,nativeH=d.y;
    if(hud){
        if(!Game::screen_scale){resetFrame();return;}
        const auto* size=Game::screen_resolution;
        if(!size||!HudPolicy::validSource(size->x,size->y,d.x,d.y)){resetFrame();return;}
        nativeW=size->x;nativeH=size->y;
    }
    const float scaleX=hud?d.x/nativeW:1.f,scaleY=hud?d.y/nativeH:1.f;
    const float uniformScale=(std::min)(sx,sy);
    const float mx=theater?bounds.width/640.f:(uniform?uniformScale:sx)*scaleX;
    const float my=theater?bounds.height/480.f:(uniform?uniformScale:sy)*scaleY;
    const float dx=theater?bounds.x:(uniform?(nativeW-640.f*uniformScale)*.5f*scaleX:0.f);
    const float dy=theater?bounds.y:0.f;
    if(theater)list->PushClipRect(ImVec2(bounds.x,bounds.y),ImVec2(bounds.x+bounds.width,bounds.y+bounds.height),true);
    // Never submit unrelated background commands as a result label.
    const bool ownResultList=route==HudPolicy::Route::ResultHud && queued!=0;
    if(ownResultList){
        ImGui::SetNextWindowPos(ImVec2(0,0));
        ImGui::SetNextWindowSize(d);
        ImGui::Begin("###KoExactDnf",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|
            ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoFocusOnAppearing|
            ImGuiWindowFlags_NoBringToFrontOnFocus);
        list=ImGui::GetWindowDrawList();
        list->PushClipRect(ImVec2(0,0),d,false);
    }
    const bool probe=hud&&!hudGate.maySuppress();
    for(size_t i=0;i<queued;i++){
        const auto& c=queue[i];const float h=c.h?float(std::abs(int(c.h))):16.f;
        float x=dx+c.x*mx, y=dy+(c.y-((c.flags&8)?h*.5f:(c.flags&16)?h:0.f))*my;
        const float size=std::clamp(h*std::abs(c.scaleY)*my,8.f,192.f);
        const auto dimensions=font->CalcTextSizeA(size,FLT_MAX,0,c.text);
        if(c.dnfWidth>0)x=dx+(c.x+c.dnfWidth)*mx-dimensions.x;
        else if(!(c.flags&1))x-=(c.flags&4)?dimensions.x*.5f:dimensions.x;
        const auto argb=c.color;
        const auto alpha=(argb>>24)&255;
        const auto color=IM_COL32((argb>>16)&255,(argb>>8)&255,argb&255,probe&&alpha?1:alpha);
        // Prior IGR-006/007 compact native HUD styling; confirmation/menu text
        // stays the clean base face. The stroke never expands its text bounds.
        const bool compact=(hud||(!vrOptIn&&Game::current_mode&&int(*Game::current_mode)==0x10))&&
             HudPolicy::compact(c.id,c.h,c.scaleY)&&!probe;
        if(compact){
            const float stroke=std::clamp(size*.055f,1.f,2.f);
            const auto outline=IM_COL32(((argb>>16)&255)/5,((argb>>8)&255)/5,(argb&255)/5,alpha);
            const ImVec4 clip(x,y,x+dimensions.x,y+dimensions.y);
            for(const auto& delta : {ImVec2(-stroke,0),ImVec2(stroke,0),ImVec2(0,-stroke),ImVec2(0,stroke),ImVec2(-stroke,-stroke),ImVec2(stroke,-stroke),ImVec2(-stroke,stroke),ImVec2(stroke,stroke)})
                list->AddText(font,size,ImVec2(x+delta.x,y+delta.y),outline,c.text,nullptr,0,&clip);
        }
        list->AddText(font,size,ImVec2(x,y),color,c.text);
        if(hud&&alpha)submittedHudList=list;
        if(reportCount<16 && !reported[c.id]){
            reported[c.id]=true;++reportCount;
            spdlog::info("KoreanSafeLiteral2D: queued overlay draw id={} (not frame capture)",c.id);
        }
    }
    if(ownResultList){list->PopClipRect();ImGui::End();}
    if(theater)list->PopClipRect();
    if(hud&&!submittedHudList)hudGate.reset();
    queued=0;
}
class Hook2D final:public Hook{
    SafetyHookMid a{},b{};
    std::array<SafetyHookMid,10> owners{};
    bool installMenu(){
        if(!verifyMenuWriters())return false;
        struct Source {uintptr_t off;void (*fn)(SafetyHookContext&);};
        const Source src[]={{0x8e5a7,menuBorn},{0x8e630,menuDead},{0x8e64f,menuReset},{0x8ee80,menuWriteStart},
          {0x8ee9d,menuWriteEnd},{0x8f1c0,menuOther},{0x8f290,menuOther},
          {0xddb64,menuExpose},{0xddbd9,menuExpose},{0x11eed7,menuExpose}};
        static_assert(std::size(src)==10);
        for(size_t i=0;i<std::size(src);++i){
            owners[i]=safetyhook::create_mid(Module::exe_ptr(src[i].off),src[i].fn);
            if(!owners[i]){for(auto& hook:owners)hook.reset();return false;}
        }
        return true;
    }
public:
    std::string_view description() override{return "KoreanSafeLiteral2D";}
    bool validate() override{
        return requested() && matches(resolver,resolverBytes) && matches(spr,sprBytes) && matches(sumo,sumoBytes);
    }
    bool apply() override{
        a=safetyhook::create_mid(Module::exe_ptr(spr),print);
        if(!a) return false;
        b=safetyhook::create_mid(Module::exe_ptr(sumo),print);
        if(!b){a.reset();return false;}
        vrOptIn=Settings::VREnabled;
        menuOptIn=!vrOptIn&&marker("enable-ko-ac2d-menu.flag");
        hudOptIn=!vrOptIn&&marker("enable-ko-ac2d-hud.flag");
        vrTheaterOptIn=vrOptIn&&marker("enable-ko-acvr-theater.flag");
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        vrHudOptIn=vrOptIn&&marker("enable-ko-acvr-hud.flag");
#endif
        dnfLayoutVerified=verifyDnfLayout();
        menuHooks.store(installMenu());
        spdlog::info("Korean button copy ownership: {}",menuHooks.load()?"armed":"stock fallback");
        installed=true;
        spdlog::info("KoreanSafeLiteral: AC {} route ready for font validation",vrOptIn?"VR opt-in":"desktop opt-in");
        return true;
    }
};
static Hook2D hook;
}
