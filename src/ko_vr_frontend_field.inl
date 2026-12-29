// Adapted from the independently reviewed wheel field identities; this file is admitted only by VR theater ownership.
// Bound identities contain engine addresses, not text copies or game edits.
struct FieldWidget { std::uint32_t widget{},source{},id{},stack{},caller{}; };
static FieldWidget raceField{},confirmField{},denyField{},acceptField{},exitDeny{},exitAccept{};
static std::uint32_t exitSource=0;
static bool field_menu() noexcept {return Game::current_mode && (*Game::current_mode==STATE_MENU || *Game::current_mode==0x20);}
static bool field_pause() noexcept {return Game::current_mode && *Game::current_mode==0x12;}
static bool field_exit_mode() noexcept {return Game::current_mode && (field_menu() || *Game::current_mode==4 || (*Game::current_mode==0 && exitSource));}
static bool field_mode() noexcept {return field_menu() || field_pause() || (Game::current_mode&&*Game::current_mode==4) || (exitSource && field_exit_mode());}
static bool has_glyphs(const char*);
static std::array<SafetyHookMid,6> field_hooks{};
static std::array<SafetyHookMid,2> exit_hooks{};
static void field_reset() noexcept {raceField={};confirmField={};denyField={};acceptField={};exitDeny={};exitAccept={};exitSource=0;}
static bool field_thread() noexcept {return installed && ready && vrTheaterOptIn && armedRoute==HudPolicy::Route::Theater && routeNow()==armedRoute && GetCurrentThreadId()==drawingThread.load(std::memory_order_acquire);}
static void field_drop(std::uint32_t w) noexcept{
    if(w&&raceField.widget==w)raceField={};
    if(w&&confirmField.widget==w){
        if(confirmField.id==1203){exitSource=0;exitAccept={};exitDeny={};}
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
static void field_exit_begin(SafetyHookContext& c) noexcept {
    if(!field_thread())return;
    exitSource=0;exitDeny={};exitAccept={};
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
static bool field_direct(std::uint32_t ret,unsigned id) noexcept{
    if(ret==0x4465d3)return id==661||id==662||id==663||id==664||id==666||id==921||id==1233;
    if(ret==0x4ead78)return id>=852&&id<=883;
    if(ret==0x4e8e65)return (id>=898&&id<=905)||(id>=909&&id<=911)||(id>=913&&id<=915);
    if(ret==0x4e8f09)return (id>=906&&id<=908)||id==917||id==918;
    return false;
}
static bool field_convert(SafetyHookContext& c,const char*const* table,FieldArg& out) noexcept{
    out={};auto sp=static_cast<uintptr_t>(c.esp);
    if(!table||!field_stack(sp,4))return false;
    const auto ret=field_word(sp),f=field_word(sp+4);
    if(ret==0x4413e7 && field_menu() && f==(uintptr_t)table[1140] && field_word(sp+8)==1140){
        out={table[1140],1140,reinterpret_cast<std::uint32_t*>(sp+4),0};return true;
    }
    if(ret==0x4edbe7 && exitSource && field_exit_mode() && f==0x626468){
        const auto ptr=field_word(sp+8);if(ptr<0x24||c.esi!=ptr)return false;const auto w=ptr-0x24;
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
    const FieldWidget* a=nullptr;
    if(confirmField.widget==w&&nativeCaller==0x48c931)a=&confirmField;
    else if(raceField.widget==w&&raceField.stack==sp+depth&&raceField.caller==nativeCaller&&field_menu())a=&raceField;
    else if(denyField.widget==w&&nativeCaller==denyField.caller)a=&denyField;
    else if(acceptField.widget==w&&nativeCaller==acceptField.caller)a=&acceptField;
    if(!a||!a->source||table[a->id]!=(const char*)(uintptr_t)a->source)return false;
    const bool exit=a->id==1203;
    if(exit?(!exitSource||!field_exit_mode()||!field_equal(table[1203],(const char*)0x65d00c)):
       (!(field_menu()||field_pause())|| (a!=&raceField&&a!=&confirmField&&confirmField.id!=935)))return false;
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
            // Only the owned long exit body may reconstruct the exact original
            // from its two native lines. The two Hangul lines use those anchors.
            if(!exit||ret!=0x48f191||lineIndex>1||!readAscii(raw+128,second,false))return false;
            auto f=std::string_view(first.data()),g=std::string_view(second.data());
            auto whole=std::string_view(original.data());
            if(whole.size()!=f.size()+g.size()&&whole.size()!=f.size()+g.size()+1)return false;
            if(!whole.starts_with(f)||!whole.ends_with(g))return false;
            if(whole.size()==f.size()+g.size()+1&&whole[f.size()]!=' ')return false;
            translated=lineIndex?"정말 종료하시겠습니까?":"아웃런 2006: 코스트 투 코스트";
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
}
