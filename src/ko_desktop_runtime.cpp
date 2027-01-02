// Field ZIP owner retains RUN-V003-FIELD-DIAG.cmd and verifies exact game+host identity.
// Exact 9b53dbe field baseline. Opt-in desktop and front-end VR routes only; no player/save/online changes.
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <wincrypt.h>
#include <fstream>
#include <vector>
#pragma comment(lib, "crypt32.lib")
#include <algorithm>
#include <atomic>
#include <iterator>
#include "ko_desktop_runtime.hpp"
#include "ko_desktop_literals.hpp"
#include "ko_single_format.hpp"
#include "ko_menu_status.hpp"
#include "ko_vr_wrap.hpp"
#include "ko_runtime_hud_policy.hpp"
#include "ko_vr_theater_route.hpp"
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
static bool vrOptIn=false,vrTheaterOptIn=false,vrHudOptIn=false;
static HudPolicy::Route armedRoute=HudPolicy::Route::Off;
static ImDrawList* submittedHudList=nullptr;
static thread_local HudPolicy::PairGate hudGate;
static bool marker(const char* name) {
    std::error_code error;
    return std::filesystem::is_regular_file(Module::DllPath.parent_path()/"localization"/name,error);
}
static bool canonicalImage() {
    // This exact image is where literal argument ownership was established.
    // Hashing uses the Windows provider; never modify the mapped image or file.
    // Reject relocated images: the canonical title stores absolute pointers.
    if(reinterpret_cast<uintptr_t>(Module::ExeHandle)!=0x400000u)return false;
    std::ifstream in(Module::ExePath,std::ios::binary|std::ios::ate);
    if(!in)return false;
    const auto n=static_cast<std::streamoff>(in.tellg());
    if(n<0x10000||n>64*1024*1024)return false;
    std::vector<BYTE> exe(static_cast<size_t>(n));
    in.seekg(0);
    if(!in.read(reinterpret_cast<char*>(exe.data()),n))return false;
    std::array<BYTE,32> result{};DWORD length=static_cast<DWORD>(result.size());
    constexpr BYTE expected[]={0x68,0xce,0xb3,0x86,0x82,0x90,0x66,0xf8,0x45,0x5b,0x9d,0x02,0x73,0x20,0xaf,0x96,0x25,0x84,0x32,0x1f,0x3e,0x2e,0x8a,0x79,0xc7,0x28,0x41,0x49,0x5a,0x61,0x34,0xc3};
    return CryptHashCertificate2(L"SHA256",0,nullptr,exe.data(),static_cast<DWORD>(n),result.data(),&length)&&length==sizeof(expected)&&!memcmp(result.data(),expected,length);
}

static bool requested() {
    if(!Settings::OverlayEnabled) return false;
    if(!Settings::VREnabled)return false; // dedicated VR package cannot arm desktop or wheel hooks
    return marker("enable-ko-v003-field-theater.flag")
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        || marker("enable-ko-v003-field-hud.flag")
#endif
        ;
}
static HudPolicy::Route routeNow() {
    using HudPolicy::Route;
    if(!Settings::OverlayEnabled)return Route::Off;
    if(!Settings::VREnabled)return Route::Off;
    if(!vrOptIn||!Game::current_mode||Settings::UIScalingMode<=0)return Route::Off;
    const int state=int(*Game::current_mode);
    const bool gameplay=Game::is_vr_gameplay_presentation();
    if(vrTheaterOptIn&&Settings::UILetterboxing>0&&VrTheater::accepts(state,gameplay))return Route::Theater;
    // RESULT and T_RANKING are mono/letterboxed, unlike GOAL/TIMEUP. Do not inherit
    // the unrestricted frontend dictionary: print() owns only three native labels.
    if(vrTheaterOptIn&&Settings::UILetterboxing>0&&!gameplay&&(state==0x16||state==0x1a))return Route::ResultTheater;
    if(vrTheaterOptIn&&Settings::UILetterboxing>0&&!gameplay&&state==0x21)return Route::ScoreDialogTheater;
    if(vrHudOptIn&&HudPolicy::admitsVrRace(state,gameplay))return Route::Hud;
    return Route::Off;
}
static void field_reset() noexcept;
static void resetFrame() {
    field_reset();
    drawingThread=0;ready=false;queued=0;armedRoute=HudPolicy::Route::Off;submittedHudList=nullptr;hudGate.reset();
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
static bool has_glyphs(const char* s){
    // Every canary text is UTF-8, BMP. Multibyte paths are source-validated.
    for(auto p=reinterpret_cast<const unsigned char*>(s);*p;){
        unsigned cp=*p++;
        if(cp>=0xc2 && cp<=0xdf){cp=((cp&31)<<6)|(*p++&63);}
        else if(cp>=0xe0 && cp<=0xef){cp=((cp&15)<<6)|(*p++&63);cp=(cp<<6)|(*p++&63);}
        else if(cp>=128)return false;
        if(!font->IsGlyphInFont(static_cast<ImWchar>(cp)))return false;
    }
    return true;
}
// For UI text owned by this mod, not a game text decoder. No new game hooks.
ImFont* ui_face_for(const char*const* labels,size_t n) {
    if(!installed||!vrOptIn||!font)return nullptr;
    for(size_t j=0;j<n;++j)if(!has_glyphs(labels[j]))return nullptr;
    return font;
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
#include "ko_vr_frontend_field.inl"
static std::array<std::array<char,240>,1024> blanks{};
static void print(SafetyHookContext& c) {
    const auto route=routeNow();
    if(hudGate.active || !installed || GetCurrentThreadId()!=drawingThread || route==HudPolicy::Route::Off || route!=armedRoute || !ready || queued>=queue.size())return;
    auto stack=uintptr_t(c.esp);
    if(!field_stack(stack,3))return;
    auto slot=reinterpret_cast<std::uint32_t*>(stack+4);
    const char* original=reinterpret_cast<const char*>(uintptr_t(field_word(stack+4)));
    auto table=textTable();
    // The only composite source is the mod-owned synchronous signed-out status
    // printer. Use its native anchor and a single line on the mono theater.
    if(KoMenuStatus::address(field_word(stack+4))){
        if(route!=HudPolicy::Route::Theater||!Game::current_mode||
            !KoMenuStatus::frontend(int(*Game::current_mode))||!field_stack(stack,5)||
            !KoMenuStatus::owns(table,field_word(stack+8),field_word(stack+12),field_word(stack+16))||!font)return;
        std::array<char,97> signedOut{},miles{};
        if(!readAscii(table[KoMenuStatus::statusId],signedOut,false)||
           !readAscii(table[KoMenuStatus::milesId],miles,false))return;
        std::array<char,240> expanded{};
        auto& text=formattedQueue[queued];
        auto& blank=blanks[queued];
        if(!KoMenuStatus::compose(signedOut.data(),miles.data(),field_word(stack+16),expanded,text)||
           !has_glyphs(text.data())||!mask(expanded.data(),blank))return;
        Cmd cmd{KoMenuStatus::statusId,text.data(),*Module::exe_ptr<short>(0x556BB8),*Module::exe_ptr<short>(0x556BBA),
            *Module::exe_ptr<short>(0x556BBE),*Module::exe_ptr<float>(0x556BC8),
            *Module::exe_ptr<unsigned>(0x556BCC),*Module::exe_ptr<unsigned>(0x556BD8)};
        if(!std::isfinite(cmd.scaleY)||cmd.scaleY<=0||cmd.scaleY>8||std::abs(int(cmd.h))>192||
           !(cmd.color>>24)||((cmd.flags&7)!=1&&(cmd.flags&7)!=2&&(cmd.flags&7)!=4))return;
        const auto d=ImGui::GetIO().DisplaySize;
        const auto bounds=OutRunVR::UI::BuildMenuContentBounds(d.x,d.y);
        const float sx=Game::screen_scale?Game::screen_scale->x:d.x/640.f,
            sy=Game::screen_scale?Game::screen_scale->y:d.y/480.f;
        if(!bounds.valid()||!std::isfinite(sx)||!std::isfinite(sy)||sx<=0||sy<=0)return;
        const float mx=bounds.width/640.f,my=bounds.height/480.f,h=cmd.h?float(std::abs(int(cmd.h))):16.f;
        const float size=std::clamp(h*cmd.scaleY*my,8.f,192.f);
        const auto dim=font->CalcTextSizeA(size,FLT_MAX,0,text.data());
        const float x=bounds.x+cmd.x*mx-((cmd.flags&1)?0.f:(cmd.flags&4)?dim.x*.5f:dim.x);
        const float y=bounds.y+(cmd.y-((cmd.flags&8)?h*.5f:(cmd.flags&16)?h:0.f))*my;
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(dim.x)||!std::isfinite(dim.y)||
            !(dim.x>0&&dim.y>0&&x>=bounds.x&&y>=bounds.y&&x+dim.x<=bounds.x+bounds.width&&y+dim.y<=bounds.y+bounds.height))return;
        const auto blankAddress=reinterpret_cast<std::uintptr_t>(blank.data());
        if(blankAddress>UINT32_MAX)return;
        queue[queued++]=cmd;
        *slot=static_cast<std::uint32_t>(blankAddress);
        return;
    }
    const bool scoreDialog=route==HudPolicy::Route::ScoreDialogTheater;
    const auto* row=scoreDialog?nullptr:lookup(table,original);
    if(route==HudPolicy::Route::ResultTheater){
        if(!table||!row||!field_stack(stack,5))return;
        const uint32_t ret=field_word(stack);
        const unsigned id=ret==0x4b4efc?1092u:ret==0x4b4ec5?1093u:ret==0x4b4e8a?1094u:0u;
        if(!id||row->id!=id||table[id]!=original||field_word(stack+8)!=id||
           field_word(stack+12)!=50||field_word(stack+16)!=419||
           *Module::exe_ptr<short>(0x556bb8)!=50||*Module::exe_ptr<short>(0x556bba)!=419)return;
    }
    // The exact local text-object wrapper may forward a table pointer.
    // Never translate copied buffers or arbitrary player-name content.
    FieldArg field{};
    if(!row && (route==HudPolicy::Route::Theater||scoreDialog) && field_convert(c,table,field)){
        const auto* member=lookup(table,field.source);
        const auto it=std::lower_bound(std::begin(rows),std::end(rows),field.id,
            [](const Row& r,unsigned id){return r.id<id;});
        if(!member||it==std::end(rows)||it->id!=field.id||std::strcmp(member->text,it->text)||!field.slot)return;
        row=it;
        slot=field.slot;
        original=field.actual?field.actual:field.source;
    }
    if(scoreDialog&&(!row||(field.id!=969&&field.id!=968&&field.id!=498&&field.id!=497)))return; // never admit arbitrary strings in LIVEUPDATE
    if(!row){
        auto retSlot=reinterpret_cast<const uint32_t*>(stack);
        if(!readable(retSlot,sizeof *retSlot)||!wrapperSite(*retSlot))return;
        std::array<char,3> fmt{};
        if(!readAscii(original,fmt,false)||strcmp(fmt.data(),"%s"))return;
        auto strSlot=reinterpret_cast<const uint32_t*>(stack+8);
        if(!readable(strSlot,sizeof *strSlot))return;
        original=reinterpret_cast<const char*>(uintptr_t(*strSlot));
        row=lookup(table,original);
        if(!row||formatKind(row->text)!=FormatKind::Literal)return;
    }
    if(!glyphsOk[row->id]) return;
    std::array<char,240> native{};
    if(!readAscii(original,native,true))return;
    // Keep multiline field text on its validated stock boundaries. Identical
    // Holly entries can share an address only when the Korean translation agrees.
    if(field.source)if(const auto* layout=KoWrap::by_id(field.id);layout&&!KoWrap::matches(*layout,native.data()))return;
    const auto kind=formatKind(row->text);
    if(kind==FormatKind::Reject || formatKind(native.data())!=kind)return;
    const char* text=field.localized?field.localized:row->text;
    if(field.localized&&!has_glyphs(field.localized))return;
    auto& blank=blanks[queued];
    if(kind==FormatKind::Literal){
        if(field.source && field.clipWidth>0){
            if(!font)return;
            const float h=std::abs(float(*Module::exe_ptr<short>(0x556BBE)));
            const float sy=std::abs(*Module::exe_ptr<float>(0x556BC8));
            const auto px=ImGui::GetIO().DisplaySize;
            const auto bounds=OutRunVR::UI::BuildMenuContentBounds(px.x,px.y);
            if(!bounds.valid()||!std::isfinite(sy))return;
            const float size=std::clamp((h?h:16.f)*sy*bounds.height/480.f,8.f,192.f);
            const auto dim=font->CalcTextSizeA(size,FLT_MAX,0,text);
            if(!(dim.x>0&&dim.x<=field.clipWidth*bounds.width/640.f))return;
            // The validated native split exit message uses two distinct row
            // anchors. Check BOTH translations before suppressing EITHER.
            // Do not invent an overlay position, wrap the native rows anew
            // or change their original line step.
            if(field.localized&&(field.id==1203||field.id==968)){
                if(field.part>1||!field.step||(!field.part&&queued+1>=queue.size()))return;
                const float mx=bounds.width/640.f,my=bounds.height/480.f;
                const float ht=h?h:16.f;
                const auto flags=*Module::exe_ptr<unsigned>(0x556BD8);
                const float axis=bounds.x+*Module::exe_ptr<short>(0x556BB8)*mx;
                const float top=bounds.y+(*Module::exe_ptr<short>(0x556BBA)
                    -((flags&8)?ht*.5f:(flags&16)?ht:0.f)-field.part*field.step)*my;
                const auto& lines=split_lines(field.id);
                for(unsigned i=0;i<2;++i){
                    if(!has_glyphs(lines[i]))return;
                    const auto cell=font->CalcTextSizeA(size,FLT_MAX,0,lines[i]);
                    const float lx=axis-((flags&1)?0.f:(flags&4)?cell.x*.5f:cell.x);
                    const float ly=top+i*field.step*my;
                    if(!std::isfinite(cell.x)||!std::isfinite(cell.y)||!std::isfinite(lx)||!std::isfinite(ly)||
                       cell.x<=0||cell.y<=0||cell.x>field.clipWidth*mx||cell.y>field.step*my||
                       lx<bounds.x||lx+cell.x>bounds.x+bounds.width||ly<bounds.y||ly+cell.y>bounds.y+bounds.height)
                       return;
                }
            }
        }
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
    if(route==HudPolicy::Route::Hud && !HudPolicy::admitsHudId(cmd.id,cmd.h,cmd.scaleY))return;
    const auto blankAddress=reinterpret_cast<uintptr_t>(blank.data());
    if(blankAddress>UINT32_MAX)return;
    queue[queued++]=cmd;
    // Keep native output until the previous independent HUD pass completed
    // both eyes. On route loss the next frame re-arms with a near-invisible probe.
    if(route!=HudPolicy::Route::Hud || hudGate.maySuppress())*slot=static_cast<uint32_t>(blankAddress);
}
void draw() {
    raceField={}; // Immediate widget ownership expires at frame drain.
    const auto route=routeNow();
    submittedHudList=nullptr;
    if(!installed||route==HudPolicy::Route::Off||!font){resetFrame();return;}
    if(route!=armedRoute){resetFrame();armedRoute=route;}
    drawingThread=GetCurrentThreadId();
    const auto pixels=ImGui::GetIO().DisplaySize;
    const auto bounds=OutRunVR::UI::BuildMenuContentBounds(pixels.x,pixels.y);
    const bool theater=route==HudPolicy::Route::Theater||route==HudPolicy::Route::ResultTheater||route==HudPolicy::Route::ScoreDialogTheater;
    if(theater && !bounds.valid()){resetFrame();return;}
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
    const bool hud=route==HudPolicy::Route::Hud;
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
    const bool probe=hud&&!hudGate.maySuppress();
    for(size_t i=0;i<queued;i++){
        const auto& c=queue[i];const float h=c.h?float(std::abs(int(c.h))):16.f;
        float x=dx+c.x*mx, y=dy+(c.y-((c.flags&8)?h*.5f:(c.flags&16)?h:0.f))*my;
        const float size=std::clamp(h*std::abs(c.scaleY)*my,8.f,192.f);
        const auto dimensions=font->CalcTextSizeA(size,FLT_MAX,0,c.text);
        if(!(c.flags&1))x-=(c.flags&4)?dimensions.x*.5f:dimensions.x;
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
    if(theater)list->PopClipRect();
    if(hud&&!submittedHudList)hudGate.reset();
    queued=0;
}
class Hook2D final:public Hook{
    SafetyHookMid a{},b{};
public:
    std::string_view description() override{return "KoreanSafeLiteral2D";}
    bool validate() override{
        try {return requested() && canonicalImage() && matches(resolver,resolverBytes) && matches(spr,sprBytes) && matches(sumo,sumoBytes);} catch(...) {return false;}
    }
    bool apply() override{
        a=safetyhook::create_mid(Module::exe_ptr(spr),print);
        if(!a) return false;
        b=safetyhook::create_mid(Module::exe_ptr(sumo),print);
        if(!b){a.reset();return false;}
        vrOptIn=Settings::VREnabled;
        vrTheaterOptIn=vrOptIn&&marker("enable-ko-v003-field-theater.flag");
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        vrHudOptIn=vrOptIn&&marker("enable-ko-v003-field-hud.flag");
#endif
        if(vrTheaterOptIn)arm_field();
        installed=true;
        spdlog::info("KoreanSafeLiteral: route {} ready for font validation",vrOptIn?"theater-only":"desktop");
        return true;
    }
};
static Hook2D hook;
}
