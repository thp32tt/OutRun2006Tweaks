// Adapted from the independently reviewed wheel field identities; this file is admitted only by VR theater ownership.
// Bound identities contain engine addresses, not text copies or game edits.
struct FieldWidget { std::uint32_t widget{},source{},id{},stack{},caller{}; };
static FieldWidget raceField{},confirmField{},denyField{},acceptField{},exitDeny{},exitAccept{};
static std::uint32_t exitSource=0;
static bool exitRecovered=false;
static SafetyHookMid exitDrawHook{};
static bool field_menu() noexcept {return Game::current_mode && (*Game::current_mode==STATE_MENU || *Game::current_mode==0x20);}
static bool field_pause() noexcept {return Game::current_mode && *Game::current_mode==0x12;}
static bool field_exit_mode() noexcept {return Game::current_mode && (field_menu() || *Game::current_mode==4 || (*Game::current_mode==0 && exitSource));}
static bool field_mode() noexcept {return field_menu() || field_pause() || (Game::current_mode&&*Game::current_mode==4) || (exitSource && field_exit_mode());}
static bool has_glyphs(const char*);
static std::array<SafetyHookMid,6> field_hooks{};
static std::array<SafetyHookMid,2> exit_hooks{};
static void field_reset() noexcept {raceField={};confirmField={};denyField={};acceptField={};exitDeny={};exitAccept={};exitSource=0;exitRecovered=false;}
static bool field_thread() noexcept {return installed && ready && vrTheaterOptIn && armedRoute==HudPolicy::Route::Theater && routeNow()==armedRoute && GetCurrentThreadId()==drawingThread.load(std::memory_order_acquire);}
static void field_drop(std::uint32_t w) noexcept{
    if(w&&raceField.widget==w)raceField={};
    if(w&&confirmField.widget==w){
        if(confirmField.id==1203){exitSource=0;exitRecovered=false;exitAccept={};exitDeny={};}
        confirmField={};acceptField={};denyField={};
    }
    for(auto* f:{&denyField,&acceptField,&exitDeny,&exitAccept})if(w&&f->widget==w)*f={};
}
static void field_forget_this(SafetyHookContext& c) noexcept{
    if(field_thread())field_drop(static_cast<std::uint32_t>(c.ecx));
}
// Native keys/arguments are 32-bit, irrespective of the host-side fixture ABI.
static bool field_stack(uintptr_t p,size_t count) noexcept{
    return p && p<=UINT32_MAX && count<=64 && p<=UINT32_MAX-count*4 && readable((const void*)p,count*4);
}
static std::uint32_t field_word(uintptr_t p) noexcept{
    std::uint32_t v{};std::memcpy(&v,reinterpret_cast<const void*>(p),4);return v;
}
// Global modal mailbox is assigned by the proved exit producer only.
// Any other mailbox setter immediately invalidates the previous exit owner.
static bool field_equal(const char* a,const char* b) noexcept {
    std::array<char,128> x{},y{};
    return readAscii(a,x,false)&&readAscii(b,y,false)&&!strcmp(x.data(),y.data());
}
#include "ko_exit_modal_recovery.inl"
static void field_exit_begin(SafetyHookContext& c) noexcept {
    if(!field_thread())return;
    exitSource=0;exitRecovered=false;exitDeny={};exitAccept={};
    if(confirmField.id==1203)confirmField={};
    if(!field_stack(c.esp,6))return;
    const auto sp=static_cast<uintptr_t>(c.esp);
    const auto* t=textTable();
    if(field_word(sp)!=0x4c52a0||field_word(sp+4)!=23||field_word(sp+12)!=UINT32_MAX||
       field_word(sp+16)!=10||field_word(sp+20)!=1203||!t||t[1203]!=(const char*)(uintptr_t)field_word(sp+8))return;
    if(Game::current_mode&&(*Game::current_mode==0||*Game::current_mode==4||field_menu()))
        exitSource=field_word(sp+8);
}
static void field_exit_option(SafetyHookContext& c) noexcept {
    if(!field_thread()||!field_stack(c.esp,14))return;
    const auto sp=static_cast<uintptr_t>(c.esp);const auto w=static_cast<std::uint32_t>(c.ecx);
    field_drop(w);
    if(!exitSource||!field_exit_mode()||!confirmField.widget||confirmField.id!=1203||
       field_word(sp)!=0x4ed20b || c.esi>UINT32_MAX-0xe8 || c.esi+0xe8!=w)return;
    const auto from=field_word(sp+52);
    const unsigned id=(from==0x4929a3||from==0x4929d7)?497u:(from==0x4929b9||from==0x4929ed)?498u:0u;
    const auto* t=textTable();const auto ref=field_word(sp+4);
    if(!id||!t||!w||!ref||t[id]!=(const char*)(uintptr_t)ref||!readable((const void*)0x65e00c,4)||
       field_word(0x65e00c)!=10||t[1203]!=(const char*)(uintptr_t)exitSource||
       !field_equal(t[1203],(const char*)0x65d00c))return;
    (id==497?exitAccept:exitDeny)={w,ref,id,0,0x4edbe7};
}
static void field_set(SafetyHookContext& c,int kind) noexcept{
    if(!field_thread()||!field_stack(c.esp,3))return;
    const auto sp=static_cast<uintptr_t>(c.esp);const auto w=field_word(sp+4),ref=field_word(sp+8);
    field_drop(w);
    if(!w||!ref||!Game::current_mode)return;
    const auto ret=field_word(sp);
    const bool dialog=kind==2&&ret==0x48d295&&c.edi==w&&c.esi<=UINT32_MAX-0x4d4&&c.esi+0x4d4==w;
    const bool race=kind==1&&ret==0x4e9b92&&c.ebx==w&&field_stack(sp,16);
    const auto* t=textTable();if(!t)return;
    // Exact child widgets of the bound message, plus their own copied table IDs.
    if(kind==0&&confirmField.widget&&confirmField.id==935&&(field_menu()||field_pause()||*Game::current_mode==0x10)){
        const unsigned id=ret==0x48d2e6?498u:ret==0x48d365?497u:0u;
        const unsigned off=id==498?0x960:0xdec;
        if(id&&c.edi==w&&c.esi<=UINT32_MAX-off&&c.esi+off==w&&
           c.esi<=UINT32_MAX-0x4d4&&c.esi+0x4d4==confirmField.widget&&t[id]==(const char*)(uintptr_t)ref)
            (id==497?acceptField:denyField)={w,ref,id,0,id==497?0x48c9c2u:0x48c94au};
        return;
    }
    if(dialog){
        if(field_menu()||field_pause()||(*Game::current_mode==0x10&&field_stack(sp,21)&&
           (field_word(sp+80)==0x4d6626||field_word(sp+80)==0x4e16f8))){
            if(t[935]==(const char*)(uintptr_t)ref){confirmField={w,ref,935,0,0x48c931};return;}
        }
        if(exitSource&&field_exit_mode()&&ref==0x65d00c&&field_stack(sp,21)&&field_word(sp+80)==0x49286d&&
           t[1203]==(const char*)(uintptr_t)exitSource&&field_equal(t[1203],(const char*)(uintptr_t)ref)){
            confirmField={w,exitSource,1203,0,0x48c931};return;}
    }
    if(kind==1&&field_menu()&&(ret==0x4eada8||ret==0x4eae55)){
        if(!field_stack(sp,17)||!c.ebp||c.ebp>UINT32_MAX-0x1f7c||
           c.ebp+0x1f7c!=w||c.esi!=w||!readable((const void*)(uintptr_t)w,4)||
           field_word(w)!=0x5c18a0||!readable((const void*)(uintptr_t)c.ebp,4)||field_word(c.ebp)!=0x5cec1c||
           !readable((const void*)0x5cec28,4)||field_word(0x5cec28)!=0x4ea610||
           !readable((const void*)0x5c18ac,4)||field_word(0x5c18ac)!=0x48f3c0)return;
        const auto id=field_word(sp+12),caller=field_word(sp+64);
        const bool allowed=ret==0x4eada8?id==1122:(id==1123||id==897);
        if(allowed&&t[id]==(const char*)(uintptr_t)ref&&caller>=0x401000&&caller<0x595881)
            raceField={w,ref,id,static_cast<std::uint32_t>(sp+64),caller};
        return;
    }
    if(race&&field_menu()){
        const auto id=field_word(sp+12);
        if(id>=847&&id<=851&&t[id]==(const char*)(uintptr_t)ref)
            raceField={w,ref,id,static_cast<std::uint32_t>(sp+60),field_word(sp+60)};
    }
}
static void field_text_set(SafetyHookContext& c) noexcept {field_set(c,1);}
static void field_box_set(SafetyHookContext& c) noexcept {field_set(c,2);}
static void field_styled_set(SafetyHookContext& c) noexcept {field_set(c,0);}
struct FieldArg {
    const char* source=nullptr;std::uint32_t id=0;std::uint32_t* slot=nullptr;int clipWidth=0;
    const char* localized=nullptr; const char* actual=nullptr; unsigned part=0,step=0;
};
// Exact stock course-selector member identities. These are RVA-relative offsets
// within the original read-only stage-name pool, not copies of its text.
static constexpr std::uint16_t courseOffsets[]{
    0x3c0,0x3b4,0x3a0,0x398,0x388,0x378,0x36c,0x35c,0x348,0x340,0x330,0x324,
    0x314,0x308,0x2f8,0x2f0,0x2e8,0x2e0,0x2d4,0x2cc,0x2bc,0x2ac,0x2a4,0x294,
    0x288,0x280,0x274,0x264,0x25c,0x24c,0x23c,0x22c,0x214,0x208,0x1f4,0x1e0,
    0x1d0,0x1bc,0x1a4,0x198,0x184,0x174,0x160,0x150,0x13c,0x130,0x124,0x118,
    0x108,0xfc,0xe8,0xd4,0xc8,0xb4,0xa4,0x98,0x88,0x74,0x68,0x54,
    0x44,0x38,0x28,0x1c,0xc,0x0,
};
static_assert(std::size(courseOffsets)==66);
static bool field_course(SafetyHookContext& c,const char*const* t,FieldArg& out) noexcept{
    const uintptr_t sp=c.esp;
    if(!Game::current_mode||(*Game::current_mode!=9&&*Game::current_mode!=10&&*Game::current_mode!=0x20)||
       !field_stack(sp,7)||field_word(sp)!=0x48f45a||field_word(sp+4)!=0x626468||
       field_word(sp+24)!=0x4e7a19||c.edi>=std::size(courseOffsets))return false;
    const auto pos=static_cast<unsigned>(c.edi),stage=pos<60?(pos%2)*30+pos/2:pos;
    const auto parent=static_cast<uintptr_t>(c.ebx);
    if(!parent||parent>UINT32_MAX-0x130e8||!readable((const void*)parent,4)||field_word(parent)!=0x5cdf3c||
       !readable((const void*)0x5cdf48,4)||field_word(0x5cdf48)!=0x4e7a80)return false;
    const auto w=parent+0x38+pos*0x48c,p=w+0x4e;
    if(c.esi!=p||field_word(sp+8)!=p||field_word(sp+20)!=w||!readable((const void*)w,4)||
       field_word(w)!=0x5c18a0||!readable((const void*)0x5c18ac,4)||field_word(0x5c18ac)!=0x48f3c0)return false;
    const auto cell=0x635f40+stage*4,source=0x5a3f10u+courseOffsets[stage];
    if(!readable((const void*)(uintptr_t)cell,4)||field_word(cell)!=source||
       !field_equal((const char*)p,(const char*)(uintptr_t)source))return false;
    // The last six variants have no corresponding language-table IDs.
    // Reuse the known Korean base name and keep the stock T/BT/BR suffix.
    constexpr const char* extras[]{"팜 비치 (T)","비치 (T)","팜 비치 (BT)","비치 (BT)","팜 비치 (BR)","비치 (BR)"};
    const unsigned id=stage<60?129+stage:((stage&1)?144u:129u);
    out={t[id],id,reinterpret_cast<std::uint32_t*>(sp+8),0,stage<60?nullptr:extras[stage-60],(const char*)p};
    return true;
}
static bool field_direct(std::uint32_t ret,unsigned id) noexcept{
    if(ret==0x4465d3)return id==661||id==662||id==663||id==664||id==666||id==921||id==1233;
    if(ret==0x4ead78)return id>=852&&id<=883;
    if(ret==0x4e8e65)return (id>=898&&id<=905)||(id>=909&&id<=911)||(id>=913&&id<=915);
    if(ret==0x4e8f09)return (id>=906&&id<=908)||id==917||id==918;
    return false;
}
static constexpr std::array<const char*,2> exitLines{"아웃런 2006: 코스트 투 코스트","정말 종료하시겠습니까?"};
static constexpr std::array<const char*,2> uploadLines{"고스트 차량과 점수 데이터를","온라인 순위표에 올릴까요?"};
static constexpr const auto& split_lines(unsigned id){return id==968?uploadLines:exitLines;}
// LIVEUPDATE has one proved post-score question; other screens retain native text.
// Require its native singleton mailbox state and complete retained source copy of
// both labels. Never authorize a button from an arbitrary Yes/No/player string.
static unsigned score_modal_id(uint32_t w,uint32_t caller,const char*const* table) noexcept{
    constexpr uint32_t p=0x836d30;
    unsigned id=0;
    if(w==p+0x48&&caller==0x48c922)id=969;
    if(w==p+0x4d4&&caller==0x48c931)id=968;
    if(w==p+0x960&&caller==0x48c94a)id=498;
    if(w==p+0xdec&&caller==0x48c9c2)id=497;
    if(!id)return 0;
    if(!Game::current_mode||*Game::current_mode!=0x21||!table||
       !readable((const void*)0x836d14,4)||field_word(0x836d14)!=0||
       !readable((const void*)(p+0x34),1)||!*reinterpret_cast<const uint8_t*>(p+0x34)||
       !readable((const void*)0x5c18ac,4)||field_word(0x5c18ac)!=0x48f3c0||
       !readable((const void*)(uintptr_t)w,4)||field_word(w)!=0x5c18a0||
       !field_equal(table[969],(const char*)(p+0x48+0x4e))||
       !field_equal(table[968],(const char*)(p+0x4d4+0x4e)))return 0;
    return id;
}
static bool field_convert(SafetyHookContext& c,const char*const* table,FieldArg& out) noexcept{
    out={};auto sp=static_cast<uintptr_t>(c.esp);
    if(!table||!field_stack(sp,4))return false;
    const auto ret=field_word(sp),f=field_word(sp+4);
    if(ret==0x48f45a&&field_course(c,table,out))return true;
    if(ret==0x4413e7 && field_menu() && f==(uintptr_t)table[1140] && field_word(sp+8)==1140){
        out={table[1140],1140,reinterpret_cast<std::uint32_t*>(sp+4),0};return true;
    }
    if(ret==0x4edbe7 && exitSource && field_exit_mode() && f==0x626468){
        const auto ptr=field_word(sp+8);if(ptr<0x24||c.esi!=ptr)return false;const auto w=ptr-0x24;
        if(exitRecovered&&(!field_stack(sp,8)||field_word(sp+28)!=0x4ed5a4||c.edi!=w-0xe8))return false;
        for(auto* a:{&exitAccept,&exitDeny})if(a->widget==w&&a->source&&table[a->id]==(const char*)(uintptr_t)a->source&&
            confirmField.id==1203&&table[1203]==(const char*)(uintptr_t)exitSource&&field_equal(table[1203],(const char*)0x65d00c)&&
            field_equal(table[a->id],(const char*)(uintptr_t)ptr)&&readable((const void*)(uintptr_t)w,0x89)&&field_word(w)==14){
            out={table[a->id],a->id,reinterpret_cast<std::uint32_t*>(sp+8),0};return true;}
        return false;
    }
    if(ret==0x4ead78||ret==0x4e8e65||ret==0x4e8f09||ret==0x4465d3){
        if(!field_menu())return false;
        const auto id=field_word(sp+12),k=field_word(sp+8);
        if(f!=0x626468||!field_direct(ret,id)||!k||table[id]!=(const char*)(uintptr_t)k)return false;
        out={table[id],id,reinterpret_cast<std::uint32_t*>(sp+8),0};return true;
    }
    // Only the three canonical formatter outputs. Never match "Are you sure?"
    // by text alone, never translate a second/partial native wrapped row.
    unsigned lineIndex=0; unsigned depth=0;std::uint32_t w=0;std::uint32_t shown=0;auto slot=sp+4;
    if(ret==0x48f45a){
        if(f!=0x626468||c.esi<0x4e)return false;
        depth=24;w=static_cast<std::uint32_t>(c.esi-0x4e);shown=field_word(sp+8);slot=sp+8;
        if(shown!=c.esi)return false;
    }else if(ret==0x48f191||ret==0x48f096){
        if(c.ebx>=16||f!=0x8303e8+c.ebx*128||c.edi!=f||!readable((const void*)0x8303e8,16*128))return false;
        lineIndex=static_cast<unsigned>(c.ebx);
        depth=ret==0x48f191?48:36;w=static_cast<std::uint32_t>(c.esi);shown=f;
    }else return false;
    if(!field_stack(sp,depth/4+1)||!w||w>UINT32_MAX-0x490)return false;
    const auto nativeCaller=field_word(sp+depth);
    FieldWidget score{};
    const FieldWidget* a=nullptr;
    if(Game::current_mode&&*Game::current_mode==0x21){
        const unsigned id=score_modal_id(w,nativeCaller,table);if(!id)return false;
        score={w,static_cast<uint32_t>((uintptr_t)table[id]),id,0,nativeCaller};a=&score;
    }
    else if(confirmField.widget==w&&nativeCaller==0x48c931)a=&confirmField;
    else if(raceField.widget==w&&raceField.stack==sp+depth&&raceField.caller==nativeCaller&&field_menu())a=&raceField;
    else if(denyField.widget==w&&nativeCaller==denyField.caller)a=&denyField;
    else if(acceptField.widget==w&&nativeCaller==acceptField.caller)a=&acceptField;
    if(!a||!a->source||table[a->id]!=(const char*)(uintptr_t)a->source)return false;
    const bool exit=a->id==1203;
    if(exit&&exitRecovered&&(!field_stack(sp,depth/4+7)||field_word(sp+depth+24)!=0x492fe7))return false;
    if(a!=&score&&(exit?(!exitSource||!field_exit_mode()||!field_equal(table[1203],(const char*)0x65d00c)):
       (!(field_menu()||field_pause())|| (a!=&raceField&&a!=&confirmField&&confirmField.id!=935))))return false;
    std::array<char,128> original{},copied{},visible{};
    if(!readAscii(table[a->id],original,false)||std::strchr(original.data(),'%')!=nullptr||
       !readAscii((const char*)(uintptr_t)(w+0x4e),copied,false)||strcmp(original.data(),copied.data())||
       !readAscii((const char*)(uintptr_t)shown,visible,false))return false;
    const char* translated=nullptr;
    if(ret!=0x48f45a){
        const auto* raw=(const char*)0x8303e8;
        std::array<char,128> first{},second{};
        if(!readAscii(raw,first,false))return false;
        const bool split=raw[128]!=0;
        for(unsigned j=split?2:1;j<16;++j)if(raw[j*128])return false;
        if(split){
            // Only the owned long exit or score-upload body may reconstruct the exact original
            // from its two native lines. The two Hangul lines use those anchors.
            if((!exit&&a->id!=968)||ret!=0x48f191||lineIndex>1||!readAscii(raw+128,second,false))return false;
            auto f=std::string_view(first.data()),g=std::string_view(second.data());
            auto whole=std::string_view(original.data());
            if(whole.size()!=f.size()+g.size()&&whole.size()!=f.size()+g.size()+1)return false;
            if(!whole.starts_with(f)||!whole.ends_with(g))return false;
            if(whole.size()==f.size()+g.size()+1&&whole[f.size()]!=' ')return false;
            translated=split_lines(a->id)[lineIndex];
        }else if(lineIndex||strcmp(original.data(),visible.data()))return false;
    }else if(strcmp(original.data(),visible.data()))return false;
    int width=0;
    if(ret==0x48f191){if(!readable((const void*)(uintptr_t)(w+0x460),12))return false;
        int l=0,r=0;std::memcpy(&l,(const void*)(uintptr_t)(w+0x460),4);std::memcpy(&r,(const void*)(uintptr_t)(w+0x468),4);
        if(r<=l||static_cast<long long>(r)-l>4096)return false;
        width=static_cast<int>(static_cast<long long>(r)-l);}
    unsigned step=0;
    if(translated){if(!readable((const void*)(uintptr_t)(w+0x484),4))return false;
        step=field_word(w+0x484);if(!step||step>192)return false;}
    out={table[a->id],a->id,reinterpret_cast<std::uint32_t*>(slot),width,translated,(const char*)(uintptr_t)shown,lineIndex,step};
    if(a==&raceField)raceField={}; // immediate tail call; no subsequent same-stack reuse
    return true;
}
static void arm_field() {
    constexpr std::uint8_t fmt[]{0x25,0x73,0};
    constexpr std::uint8_t text[]{0x8b,0x4c,0x24,0x08,0x56,0x8b,0x74,0x24,0x08};
    constexpr std::uint8_t box[]{0x56,0x8b,0x74,0x24,0x08,0x57,0x8b,0x7c,0x24,0x10};
    constexpr std::uint8_t styled[]{0x8b,0x4c,0x24,0x08,0x56,0x8b,0x74,0x24,0x08,0x57};
    constexpr std::uint8_t construct[]{0x56,0x8b,0xf1,0xe8,0x38,0xff,0xff,0xff};
    constexpr std::uint8_t destruct[]{0xc7,0x01,0xa0,0x18,0x5c,0x00};
    constexpr std::uint8_t reset[]{0xf3,0x0f,0x10,0x05,0x6c,0x80,0x62,0x00};
    constexpr std::uint8_t exitmail[]{0x8b,0x44,0x24,0x08,0x56,0x8b,0x74,0x24,0x10};
    constexpr std::uint8_t exitoption[]{0x8b,0x44,0x24,0x08,0x53,0x56,0x8b,0xf1};
    if(!matches(0x226468,fmt)||!matches(0x8ee80,text)||!matches(0x8f1b0,box)||!matches(0x8f280,styled)||
       !matches(0x8e590,construct)||!matches(0x8e630,destruct)||!matches(0x8e640,reset))return;
    std::array<SafetyHookMid,6> h{};
    constexpr uintptr_t at[]{0x8ee80,0x8f1b0,0x8f280,0x8e590,0x8e630,0x8e640};
    using Fn=void(*)(SafetyHookContext&);constexpr Fn fn[]{field_text_set,field_box_set,field_styled_set,field_forget_this,field_forget_this,field_forget_this};
    for(size_t i=0;i<h.size();++i){h[i]=safetyhook::create_mid(Module::exe_ptr(at[i]),fn[i]);if(!h[i])return;}
    field_hooks=std::move(h);
    // Title exit is optional. Failure to validate/install its two new hooks
    // cannot remove the established mission/dialog field ownership.
    if(!matches(0x92690,exitmail)||!matches(0xedaf0,exitoption))return;
    std::array<SafetyHookMid,2> x{};
    x[0]=safetyhook::create_mid(Module::exe_ptr(0x92690),field_exit_begin);if(!x[0])return;
    x[1]=safetyhook::create_mid(Module::exe_ptr(0xedaf0),field_exit_option);if(!x[1])return;
    exit_hooks=std::move(x);
    // Optional independent draw-time recovery, retaining the two original setter hooks.
    constexpr std::uint8_t exitdraw[]{0x56,0x8d,0x4f,0x34,0xe8,0x0b,0xa4,0x05,0x00};
    if(matches(0x92fcc,exitdraw)){
        auto h=safetyhook::create_mid(Module::exe_ptr(0x92fcc),field_exit_draw);
        if(h)exitDrawHook=std::move(h);
    }
}
