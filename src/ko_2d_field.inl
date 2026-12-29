// Included only by KoStock2D inside the existing, exact-image stock renderer.
// Bound identities contain engine addresses, not text copies or game edits.
struct FieldWidget { std::uint32_t widget{},source{},id{},stack{},caller{}; };
static FieldWidget raceField{},confirmField{};
static std::array<SafetyHookMid,6> field_hooks{};
static void field_reset() noexcept {raceField={};confirmField={};}
static bool field_thread() noexcept {return active&&GetCurrentThreadId()==owner.load(std::memory_order_acquire);}
static void field_drop(std::uint32_t w) noexcept{
    if(w&&raceField.widget==w)raceField={};
    if(w&&confirmField.widget==w)confirmField={};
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
static void field_set(SafetyHookContext& c,int kind) noexcept{
    if(!field_thread()||!field_stack(c.esp,3))return;
    const auto sp=static_cast<uintptr_t>(c.esp);const auto w=field_word(sp+4),ref=field_word(sp+8);
    field_drop(w);
    if(!w||!ref||!Game::current_mode||*Game::current_mode!=STATE_MENU)return;
    const auto ret=field_word(sp);
    bool dialog=kind==2&&ret==0x48d295 && c.edi==w && c.esi<=UINT32_MAX-0x4d4 && c.esi+0x4d4==w;
    bool race=kind==1&&ret==0x4e9b92&&c.ebx==w&&field_stack(sp,16);
    if(!dialog&&!race)return;
    const auto id=dialog?935u:field_word(sp+12);const auto* t=textTable();
    if(!t||(!dialog&&(id<847||id>851))||t[id]!=(const char*)(uintptr_t)ref)return;
    if(dialog)confirmField={w,ref,id,0,0x48c931};
    else raceField={w,ref,id,static_cast<std::uint32_t>(sp+60),field_word(sp+60)};
}
static void field_text_set(SafetyHookContext& c) noexcept {field_set(c,1);}
static void field_box_set(SafetyHookContext& c) noexcept {field_set(c,2);}
static void field_styled_set(SafetyHookContext& c) noexcept {field_set(c,0);}
struct FieldArg {const char* source=nullptr;std::uint32_t id=0;std::uint32_t* slot=nullptr;int clipWidth=0;};
static bool field_direct(std::uint32_t ret,unsigned id) noexcept{
    if(ret==0x4ead78)return id>=852&&id<=883;
    if(ret==0x4e8e65)return (id>=898&&id<=905)||(id>=909&&id<=911)||(id>=913&&id<=915);
    if(ret==0x4e8f09)return (id>=906&&id<=908)||id==917||id==918;
    return false;
}
static bool field_convert(SafetyHookContext& c,const char*const* table,FieldArg& out) noexcept{
    out={};auto sp=static_cast<uintptr_t>(c.esp);
    if(!table||!field_stack(sp,4))return false;
    const auto ret=field_word(sp),f=field_word(sp+4);
    if(ret==0x4ead78||ret==0x4e8e65||ret==0x4e8f09){
        const auto id=field_word(sp+12),k=field_word(sp+8);
        if(f!=0x626468||!field_direct(ret,id)||!k||table[id]!=(const char*)(uintptr_t)k)return false;
        out={table[id],id,reinterpret_cast<std::uint32_t*>(sp+8),0};return true;
    }
    // Only the three canonical formatter outputs. Never match "Are you sure?"
    // by text alone, never translate a second/partial native wrapped row.
    unsigned depth=0;std::uint32_t w=0;std::uint32_t shown=0;auto slot=sp+4;
    if(ret==0x48f45a){
        if(f!=0x626468||c.esi<0x4e)return false;
        depth=24;w=static_cast<std::uint32_t>(c.esi-0x4e);shown=field_word(sp+8);slot=sp+8;
        if(shown!=c.esi)return false;
    }else if(ret==0x48f191||ret==0x48f096){
        if(f!=0x8303e8||c.edi!=f||c.ebx||!readable((const void*)(uintptr_t)f,16*128))return false;
        for(unsigned line=1;line<16;++line)
            if(*reinterpret_cast<const char*>(uintptr_t{f}+line*128))return false;
        depth=ret==0x48f191?48:36;w=static_cast<std::uint32_t>(c.esi);shown=f;
    }else return false;
    if(!field_stack(sp,depth/4+1)||!w||w>UINT32_MAX-0x490)return false;
    const auto nativeCaller=field_word(sp+depth);
    const FieldWidget* a=nullptr;
    if(confirmField.widget==w&&nativeCaller==0x48c931)a=&confirmField;
    else if(raceField.widget==w&&raceField.stack==sp+depth&&raceField.caller==nativeCaller)a=&raceField;
    if(!a||!a->source||table[a->id]!=(const char*)(uintptr_t)a->source)return false;
    std::array<char,128> original{},copied{},visible{};
    if(!readAscii(table[a->id],original,false)||!StockMenu::literal(original.data())||
       !readAscii((const char*)(uintptr_t)(w+0x4e),copied,false)||strcmp(original.data(),copied.data())||
       !readAscii((const char*)(uintptr_t)shown,visible,false)||strcmp(original.data(),visible.data()))return false;
    int width=0;
    if(ret==0x48f191){if(!readable((const void*)(uintptr_t)(w+0x460),12))return false;
        int l=0,r=0;std::memcpy(&l,(const void*)(uintptr_t)(w+0x460),4);std::memcpy(&r,(const void*)(uintptr_t)(w+0x468),4);
        if(r<=l||static_cast<long long>(r)-l>4096)return false;
        width=static_cast<int>(static_cast<long long>(r)-l);}
    out={table[a->id],a->id,reinterpret_cast<std::uint32_t*>(slot),width};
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
    if(!matches(0x226468,fmt)||!matches(0x8ee80,text)||!matches(0x8f1b0,box)||!matches(0x8f280,styled)||
       !matches(0x8e590,construct)||!matches(0x8e630,destruct)||!matches(0x8e640,reset))return;
    std::array<SafetyHookMid,6> h{};
    constexpr uintptr_t at[]{0x8ee80,0x8f1b0,0x8f280,0x8e590,0x8e630,0x8e640};
    using Fn=void(*)(SafetyHookContext&);constexpr Fn fn[]{field_text_set,field_box_set,field_styled_set,field_forget_this,field_forget_this,field_forget_this};
    for(size_t i=0;i<h.size();++i){h[i]=safetyhook::create_mid(Module::exe_ptr(at[i]),fn[i]);if(!h[i])return;}
    field_hooks=std::move(h);
}
