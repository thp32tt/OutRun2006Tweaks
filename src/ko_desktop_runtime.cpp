// Exact 3774535c AC parent. Menu-only desktop Korean literals; no VR/AC scene drawing changes.
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <iterator>
#include "ko_desktop_runtime.hpp"
#include "ko_desktop_literals.hpp"
#include "ko_single_format.hpp"
#include "ko_runtime_hud_policy.hpp"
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
struct Cmd { uint16_t id; const char* text; short x,y,h; float scaleY; unsigned color, flags; };
static std::array<Cmd,1024> queue{};
// Dynamic text is owned by its frame queue slot until the draw drains it.
static std::array<std::array<char,768>,1024> formattedQueue{};
static bool menuOptIn=false,hudOptIn=false;
static int armedState=-1;
static bool marker(const char* name) {
    std::error_code error;
    return std::filesystem::is_regular_file(Module::DllPath.parent_path()/"localization"/name,error);
}
static bool requested() {
    return !Settings::VREnabled&&Settings::OverlayEnabled&&
        (marker("enable-ko-ac2d-menu.flag")||marker("enable-ko-ac2d-hud.flag"));
}
static int routeState() {
    if(Settings::VREnabled||!Settings::OverlayEnabled||!Game::current_mode)return -1;
    const int state=int(*Game::current_mode);
    const bool gameplay=Game::is_vr_gameplay_presentation();
    if(menuOptIn&&AcMenu::accepts(false,state,gameplay))return state;
    if(hudOptIn&&HudPolicy::admitsVrRace(state,gameplay))return state;
    return -1;
}
static void resetFrame(){ready=false;queued=0;armedState=-1;}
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
static void print(SafetyHookContext& c) {
    const int route=routeState();
    if(!installed||route<0||route!=armedState||GetCurrentThreadId()!=drawingThread||!ready||queued>=queue.size())return;
    auto stack=uintptr_t(c.esp);
    if(stack>UINTPTR_MAX-12)return;
    auto slot=reinterpret_cast<const char**>(stack+4);
    if(!readable(slot,sizeof *slot))return;
    const char* original=*slot;
    auto table=textTable();
    const auto* row=lookup(table,original);
    // The exact local text-object wrapper may forward a table pointer.
    // Never translate copied buffers or arbitrary player-name content.
    if(!row){
        auto retSlot=reinterpret_cast<const uintptr_t*>(stack);
        if(!readable(retSlot,sizeof *retSlot)||!wrapperSite(*retSlot))return;
        std::array<char,3> fmt{};
        if(!readAscii(original,fmt,false)||strcmp(fmt.data(),"%s"))return;
        auto strSlot=reinterpret_cast<const char*const*>(stack+8);
        if(!readable(strSlot,sizeof *strSlot))return;
        original=*strSlot;
        row=lookup(table,original);
        if(!row||formatKind(row->text)!=FormatKind::Literal)return;
    }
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
    if(route==0x10&&!HudPolicy::admitsHudId(cmd.id,cmd.h,cmd.scaleY))return;
    queue[queued++]=cmd;
    *slot=blank.data();
}
void draw() {
    const int route=routeState();
    if(!installed||route<0||!font){resetFrame();return;}
    if(route!=armedState){resetFrame();armedState=route;}
    drawingThread=GetCurrentThreadId();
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
    const float mx=uniform?(std::min)(sx,sy):sx,my=uniform?mx:sy;
    const float dx=uniform?(d.x-640.f*mx)*.5f:0.f;
    for(size_t i=0;i<queued;i++){
        const auto& c=queue[i];const float h=c.h?float(std::abs(int(c.h))):16.f;
        float x=dx+c.x*mx, y=(c.y-((c.flags&8)?h*.5f:(c.flags&16)?h:0.f))*my;
        const float size=std::clamp(h*std::abs(c.scaleY)*my,8.f,192.f);
        const auto dimensions=font->CalcTextSizeA(size,FLT_MAX,0,c.text);
        if(!(c.flags&1))x-=(c.flags&4)?dimensions.x*.5f:dimensions.x;
        const auto argb=c.color,alpha=(argb>>24)&255;
        if(route==0x10&&HudPolicy::compact(c.id,c.h,c.scaleY)){
            const float stroke=std::clamp(size*.055f,1.f,2.f);
            const auto outline=IM_COL32(((argb>>16)&255)/5,((argb>>8)&255)/5,(argb&255)/5,alpha);
            const ImVec4 clip(x,y,x+dimensions.x,y+dimensions.y);
            for(const auto& delta : {ImVec2(-stroke,0),ImVec2(stroke,0),ImVec2(0,-stroke),ImVec2(0,stroke),ImVec2(-stroke,-stroke),ImVec2(stroke,-stroke),ImVec2(-stroke,stroke),ImVec2(stroke,stroke)})
                list->AddText(font,size,ImVec2(x+delta.x,y+delta.y),outline,c.text,nullptr,0,&clip);
        }
        list->AddText(font,size,ImVec2(x,y),IM_COL32((argb>>16)&255,(argb>>8)&255,argb&255,alpha),c.text);
        if(reportCount<16 && !reported[c.id]){
            reported[c.id]=true;++reportCount;
            spdlog::info("KoreanSafeLiteral2D: queued overlay draw id={} (not frame capture)",c.id);
        }
    }
    queued=0;
}
class Hook2D final:public Hook{
    SafetyHookMid a{},b{};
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
        menuOptIn=marker("enable-ko-ac2d-menu.flag");
        hudOptIn=marker("enable-ko-ac2d-hud.flag");
        installed=true; spdlog::info("KoreanSafeLiteral2D: AC desktop menu/HUD candidate ready for font validation");return true;
    }
};
static Hook2D hook;
}
