// Private source candidate; include only in upstream overlay.cpp. No additional
// proxy DLL, executable, config/SaveGame writes, VR host, or custom D3D device.
#pragma once
#include <wincrypt.h>
#include <imgui.h>
#include <atomic>
#include <cfloat>
#include <cstring>
#include <utility>
#include <cstdio>
#include <array>
#include "ko_2d_policy.hpp"
#include "ko_2d_wrap.hpp"
#include "ko_2d_format.hpp"
#include "ko_menu_status.hpp"
#pragma comment(lib, "crypt32.lib")
namespace KoStock2D {
using StockMenu::Row;
struct Item { const char* ko; short x,y,h; float sy; unsigned color,flags; const KoWrap::Entry* wrap=nullptr; };
static std::array<Item,128> frame{};
static unsigned count=0;
static bool catalogAttempted=false;
static bool checked=false,admitted=false,tried=false,active=false,drawn=false;
static bool marker_ok() noexcept {
    try {std::error_code ec;return std::filesystem::is_regular_file(Module::DllPath.parent_path()/"localization"/"enable-ko-stock-2d.flag",ec);}catch(...){return false;}
}
static std::atomic<DWORD> owner{0};
static ImFont* face=nullptr;
static std::array<bool,1356> can_render{};
static SafetyHookMid spr_hook{},sumo_hook{};

static bool allow(){
    if(checked)return admitted;
    checked=true;
    if(!marker_ok())return false;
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
    admitted=CryptHashCertificate2(L"SHA256",0,nullptr,exe.data(),static_cast<DWORD>(n),result.data(),&length)&&length==sizeof(expected)&&!memcmp(result.data(),expected,length);
    return admitted;
}
static void field_reset() noexcept;
void device_lost() noexcept { active=false;drawn=false;count=0;field_reset(); }
static void invalidate() noexcept { device_lost();face=nullptr;can_render.fill(false); }
static void add_font() noexcept {
    try{
        if(!allow())return;
        if(!catalogAttempted) {
            catalogAttempted=true;
            const auto path=Module::DllPath.parent_path()/"localization"/"ko-menu-2d.tsv";
            std::error_code ec;auto bytes=std::filesystem::file_size(path,ec);
            if(!ec&&bytes<=512*1024){std::ifstream input(path,std::ios::binary);if(input)StockMenu::catalog().load(input);}
        }
        wchar_t wd[MAX_PATH]{};const auto n=GetWindowsDirectoryW(wd,MAX_PATH);
        if(!n||n>=MAX_PATH)return;
        const auto p=std::filesystem::path(wd)/L"Fonts"/L"malgun.ttf";
        std::error_code ec;
        if(!std::filesystem::is_regular_file(p,ec))return;
        const auto utf8=p.u8string();
        face=ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()),20.f);
    }catch(...){invalidate();}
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
#include "ko_2d_field.inl"
// The only temporary write is the argument of a proved stock UI literal call.
// One blank buffer per queue entry avoids aliases between nested calls.
static std::array<std::array<char,128>,128> blanks{};
static std::array<std::array<char,384>,128> formattedFrames{};
static void capture(SafetyHookContext& c) noexcept {
    if(GetCurrentThreadId()!=owner.load(std::memory_order_acquire))return;
    if(!active||!field_mode()||count>=frame.size())return;
    const auto sp=static_cast<uintptr_t>(c.esp);
    if(sp>UINTPTR_MAX-8)return;
    if(!field_stack(sp,2))return;
    auto slot=reinterpret_cast<std::uint32_t*>(sp+4);
    const auto* table=textTable();FieldArg field{};
    const auto ret=field_word(sp);
    const unsigned resultId=ret==0x4b4efc?1092u:ret==0x4b4ec5?1093u:ret==0x4b4e8a?1094u:0u;
    if(resultId&&(*Game::current_mode==0x16||*Game::current_mode==0x1a)&&
       (!table||!field_stack(sp,3)||field_word(sp+8)!=resultId||field_word(sp+4)!=(uintptr_t)table[resultId]))return;
    const bool statusLine=KoMenuStatus::address(field_word(sp+4));
    const bool owned=!statusLine&&field_convert(c,table,field);
    if(*Game::current_mode==0x21&&(!owned||(field.id!=968&&field.id!=969&&field.id!=497&&field.id!=498)))return;
    if(owned)slot=field.slot;
    else if(!presentation_text_mode())return; // non-gameplay stock pointer only
    const auto* key=owned?field.source:reinterpret_cast<const char*>(static_cast<uintptr_t>(field_word(sp+4)));
    const auto* format=(!statusLine&&(!owned||field.formatted))?Ko2DFormat::find(table,key):nullptr;
    const auto* wrap=(statusLine||format)?nullptr:(owned?KoWrap::by_id(field.id):KoWrap::find(table,key));
    const auto* row=(statusLine||format||wrap)?nullptr:(owned?&StockMenu::catalog().entries[field.id]:native_row(table,key));
    std::array<char,128> ascii{};
    const char* ko=nullptr;
    if(statusLine){
        if(!Game::current_mode||!KoMenuStatus::frontend(int(*Game::current_mode))||
            !field_stack(sp,5)||!KoMenuStatus::owns(table,field_word(sp+8),field_word(sp+12),field_word(sp+16)))return;
        std::array<char,97> signedOut{},miles{};
        if(!readAscii(table[KoMenuStatus::statusId],signedOut,false)||
           !readAscii(table[KoMenuStatus::milesId],miles,false))return;
        auto& text=formattedFrames[count];
        if(!KoMenuStatus::compose(signedOut.data(),miles.data(),field_word(sp+16),ascii,text)||
           !face||!has_glyphs(text.data()))return;
        ko=text.data(); // geometry below must pass before suppressing native text
    }else if(format){
        if(!readAscii(key,ascii,false)||!Ko2DFormat::authentic(*format,ascii.data()))return;
        auto& text=formattedFrames[count];
        if(field.formatted){
            if(!field.localized||!field.actual||!readAscii(field.actual,ascii,false))return;
            auto len=std::strlen(field.localized);
            if(len>=text.size())return;
            std::memcpy(text.data(),field.localized,len+1);
        }else{
            if(!field_stack(sp,3)||!native_format_expand(*format,key,field_word(sp+8),ascii,text))return;
        }
        if(!has_glyphs(text.data()))return;
        ko=text.data();
    }else{
        if(row&&!row->ko)return;
        if((!wrap&&!row)||!can_render[wrap?wrap->id:row->id])return;
        if(!readAscii(key,ascii,wrap!=nullptr))return;
        if(wrap?!KoWrap::matches(*wrap,ascii.data()):!StockMenu::literal(ascii.data()))return;
        if(field.localized&&(!has_glyphs(field.localized)||!field.actual))return;
        if(field.actual&&!readAscii(field.actual,ascii,false))return;
        ko=wrap?nullptr:field.localized?field.localized:row->ko;
    }
    if(!readable(Module::exe_ptr(0x556BB8),0x24))return;
    Item i{ko,*Module::exe_ptr<short>(0x556BB8),*Module::exe_ptr<short>(0x556BBA),
        *Module::exe_ptr<short>(0x556BBE),*Module::exe_ptr<float>(0x556BC8),
        *Module::exe_ptr<unsigned>(0x556BCC),*Module::exe_ptr<unsigned>(0x556BD8),wrap};
    if(!std::isfinite(i.sy)||i.sy<=0||i.sy>8||std::abs(int(i.h))>192||
       !(i.color>>24)||((i.flags&7)!=1&&(i.flags&7)!=2&&(i.flags&7)!=4))return;
    if(!Game::screen_scale || !face)return;
    const auto display=ImGui::GetIO().DisplaySize;
    const auto sx=Game::screen_scale->x,sy=Game::screen_scale->y;
    if(!(sx>0 && sy>0 && display.x>0 && display.y>0))return;
    const bool uniform=Settings::UIScalingMode>0;const auto u=(std::min)(sx,sy);
    const float mx=uniform?u:sx,my=uniform?u:sy,dx=uniform?(display.x-640.f*u)/2.f:0.f;
    const float h=i.h?float(std::abs(int(i.h))):16.f,size=std::clamp(h*i.sy*my,8.f,192.f);
    const float axis=dx+i.x*mx;
    const float y=(i.y-((i.flags&8)?h*.5f:(i.flags&16)?h:0.f))*my;
    auto measure=[&](const char* line){return face->CalcTextSizeA(size,FLT_MAX,0,line);};
    if(wrap){
        KoWrap::Layout all{};
        if(!KoWrap::layout(*wrap,axis,y,size,i.flags&7,display.x,display.y,measure,all))return;
    }else{
        const auto dim=measure(i.ko);
        const float x=axis-((i.flags&1)?0.f:(i.flags&4)?dim.x*.5f:dim.x);
        if(field.clipWidth>0&&dim.x>field.clipWidth*mx)return;
        if(field.localized&&(field.id==1203||field.id==968)&&field.clipWidth>0){
            if(field.part>1||!field.step||(!field.part&&count+1>=frame.size()))return;
            const auto& lines=split_lines(field.id);
            const auto top=y-field.part*field.step*my;
            for(unsigned j=0;j<2;++j){
                if(!has_glyphs(lines[j]))return;
                const auto cell=measure(lines[j]);const float lx=axis-((i.flags&1)?0.f:(i.flags&4)?cell.x*.5f:cell.x);
                const float ly=top+j*field.step*my;
                if(!std::isfinite(lx)||!std::isfinite(ly)||!std::isfinite(cell.x)||!std::isfinite(cell.y)||
                   cell.x<=0||cell.y<=0||cell.x>field.clipWidth*mx||cell.y>field.step*my||
                   lx<0||lx+cell.x>display.x||ly<0||ly+cell.y>display.y)return;
            }
        }
        if(!(dim.x>0 && dim.y>0 && x>=0 && y>=0 && x+dim.x<=display.x && y+dim.y<=display.y))return;
    }
    const auto here=count++;frame[here]=i;
    // First batch keeps the game text; render() deliberately skips its duplicate.
    if(!drawn)return;
    auto& b=blanks[here];KoWrap::blank_shape(b.data(),ascii.data());const auto addr=reinterpret_cast<uintptr_t>(b.data());
    *slot=static_cast<std::uint32_t>(addr);
}
static bool arm(){
    if(tried)return bool(spr_hook)&&bool(sumo_hook);
    tried=true;
    if(!matches(resolver,resolverBytes)||!matches(spr,sprBytes)||!matches(sumo,sumoBytes))return false;
    auto a=safetyhook::create_mid(Module::exe_ptr(spr),capture);
    if(!a)return false;
    auto b=safetyhook::create_mid(Module::exe_ptr(sumo),capture);
    if(!b)return false; // local handle also rolls back a partial install
    spr_hook=std::move(a);sumo_hook=std::move(b);arm_field();return true;
}
static bool has_glyphs(const char* s){
    // Every canary text is UTF-8, BMP. Multibyte paths are source-validated.
    for(auto p=reinterpret_cast<const unsigned char*>(s);*p;){
        unsigned cp=*p++;
        if(cp>=0xc2 && cp<=0xdf){cp=((cp&31)<<6)|(*p++&63);}
        else if(cp>=0xe0 && cp<=0xef){cp=((cp&15)<<6)|(*p++&63);cp=(cp<<6)|(*p++&63);}
        else if(cp>=128)return false;
        if(!face->IsGlyphInFont(static_cast<ImWchar>(cp)))return false;
    }
    return true;
}
// For UI text owned by this mod, not a game text decoder. No new game hooks.
ImFont* ui_face_for(const char*const* labels,size_t n) {
    if(!admitted||!face)return nullptr;
    for(size_t j=0;j<n;++j)if(!has_glyphs(labels[j]))return nullptr;
    return face;
}
static void render() noexcept {
    raceField={}; // immediate race-tail ownership never crosses a frame
    if(!face||!admitted)return;
    try{
        const auto display=ImGui::GetIO().DisplaySize;
        auto* dev=Game::D3DDevice_ptr?Game::D3DDevice():nullptr;
        if(!(display.x>0&&display.y>0)||!dev||dev->TestCooperativeLevel()!=D3D_OK||
           !Game::screen_scale||!Game::current_mode){device_lost();return;}
        if(!field_mode()){
            active=false;drawn=false;count=0;raceField={};
            if(exitSource){exitSource=0;exitRecovered=false;exitAccept={};exitDeny={};if(confirmField.id==1203)confirmField={};}
            if(*Game::current_mode!=0x10){confirmField={};denyField={};acceptField={};}
            return;
        }
        const float sx=Game::screen_scale->x,sy=Game::screen_scale->y;
        if(!(sx>0&&sy>0)||!std::isfinite(sx)||!std::isfinite(sy)){device_lost();return;}
        if(!active){
            for(const auto& r:StockMenu::catalog().entries)if(r.ko)can_render[r.id]=has_glyphs(r.ko);
            for(const auto& w:KoWrap::entries){bool ok=true;for(unsigned j=0;j<w.n;++j)ok=ok&&has_glyphs(w.lines[j]);can_render[w.id]=ok;}
            if(std::none_of(can_render.begin(),can_render.end(),[](bool a){return a;})||!arm())return;
            owner.store(GetCurrentThreadId(),std::memory_order_release);active=true;return;
        }
        const bool uniform=Settings::UIScalingMode>0;const auto u=(std::min)(sx,sy);
        const float mx=uniform?u:sx,my=uniform?u:sy,dx=uniform?(display.x-640.f*u)/2.f:0.f;
        // The first admitted batch was *not* blanked in capture(). Do not add Hangul
        // on top of the still-visible native labels. Reset/device loss repeats this probe.
        if(!drawn){if(count)drawn=true;count=0;return;}
        auto* list=ImGui::GetBackgroundDrawList();
        for(unsigned n=0;n<count;n++){
            const auto& i=frame[n];
            const float h=i.h?float(std::abs(int(i.h))):16.f,size=std::clamp(h*i.sy*my,8.f,192.f);
            float x=dx+i.x*mx;const float y=(i.y-((i.flags&8)?h*.5f:(i.flags&16)?h:0.f))*my;
            const auto a=i.color;const auto col=IM_COL32((a>>16)&255,(a>>8)&255,a&255,a>>24);
            if(i.wrap){
                KoWrap::Layout all{};auto measure=[&](const char* l){return face->CalcTextSizeA(size,FLT_MAX,0,l);};
                if(KoWrap::layout(*i.wrap,x,y,size,i.flags&7,display.x,display.y,measure,all))
                    for(unsigned j=0;j<all.n;++j){const auto& line=all.lines[j];list->AddText(face,size,{line.x,line.y},col,line.text);}
            }else{
                const auto dim=face->CalcTextSizeA(size,FLT_MAX,0,i.ko);
                if(!(i.flags&1))x-=(i.flags&4)?dim.x*.5f:dim.x;
                list->AddText(face,size,{x,y},col,i.ko);
            }
        }
        count=0;
    }catch(...){device_lost();}
}
} // namespace KoStock2D
