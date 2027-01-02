// Included only by KoStock2D inside the existing, exact-image stock renderer.
// Bound identities contain engine addresses, not text copies or game edits.
struct FieldWidget { std::uint32_t widget{},source{},id{},stack{},caller{}; };
static FieldWidget raceField{},confirmField{},denyField{},acceptField{},exitDeny{},exitAccept{};
static std::uint32_t exitSource=0;
static bool exitRecovered=false;
static SafetyHookMid exitDrawHook{};
// Native stock text can be copied into a live 0x48c text widget well before
// it appears in the selector, race intro or result UI. Keep source identity,
// not a content dictionary. Unknown / player / network buffers are excluded.
struct NativeField {std::uint32_t widget{},source{},id{},drawOwner{};const char* localized=nullptr; bool formatted=false;std::array<char,128> expanded{};std::array<char,384> translation{};unsigned expectedLength=0;};
static std::array<NativeField,512> nativeFields{};
struct NativeOption {std::uint32_t widget{},source{},id{};};
static std::array<NativeOption,256> nativeOptions{};
static bool optionResetArmed=false;
static SafetyHookMid optionResetHook{};
static bool presentation_text_mode() noexcept {
    if(!Game::current_mode)return false;
    const auto m=*Game::current_mode;
    return m==4||m==9||m==0xa||m==0xd||m==0x12||(m>=0x13&&m<=0x1b)||m==0x20||m==0x21||(m>=0x22&&m<=0x24);
}
static bool field_menu() noexcept {return Game::current_mode && (*Game::current_mode==STATE_MENU || *Game::current_mode==0x20);}
static bool field_pause() noexcept {return Game::current_mode && *Game::current_mode==0x12;}
static bool field_exit_mode() noexcept {return Game::current_mode && (field_menu() || *Game::current_mode==4 || (*Game::current_mode==0 && exitSource));}
static bool field_mode() noexcept {return presentation_text_mode() || (exitSource && field_exit_mode());}
static bool has_glyphs(const char*);
static std::array<SafetyHookMid,6> field_hooks{};
static std::array<SafetyHookMid,2> exit_hooks{};
static void field_reset() noexcept {raceField={};confirmField={};denyField={};acceptField={};exitDeny={};exitAccept={};exitSource=0;exitRecovered=false;nativeFields.fill({});nativeOptions.fill({});}
static bool field_thread() noexcept {return admitted&&GetCurrentThreadId()==owner.load(std::memory_order_acquire);}
static void field_drop(std::uint32_t w) noexcept{
    for(auto& n:nativeFields)if(w&&n.widget==w)n={};
    for(auto& n:nativeOptions)if(w&&n.widget==w)n={};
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
static void native_option_set(SafetyHookContext& c,std::uintptr_t sp,std::uint32_t w) noexcept;
static void field_exit_option(SafetyHookContext& c) noexcept {
    if(!field_thread()||!field_stack(c.esp,6))return;
    const auto sp=static_cast<uintptr_t>(c.esp);const auto w=static_cast<std::uint32_t>(c.ecx);
    field_drop(w);
    native_option_set(c,sp,w);
    if(!field_stack(c.esp,14)||!exitSource||!field_exit_mode()||!confirmField.widget||confirmField.id!=1203||
       field_word(sp)!=0x4ed20b || c.esi>UINT32_MAX-0xe8 || c.esi+0xe8!=w)return;
    const auto from=field_word(sp+52);
    const unsigned id=(from==0x4929a3||from==0x4929d7)?497u:(from==0x4929b9||from==0x4929ed)?498u:0u;
    const auto* t=textTable();const auto ref=field_word(sp+4);
    if(!id||!t||!w||!ref||t[id]!=(const char*)(uintptr_t)ref||!readable((const void*)0x65e00c,4)||
       field_word(0x65e00c)!=10||t[1203]!=(const char*)(uintptr_t)exitSource||
       !field_equal(t[1203],(const char*)0x65d00c))return;
    (id==497?exitAccept:exitDeny)={w,ref,id,0,0x4edbe7};
}
// Fixed 66-entry course-name list from the exact stock image; the first
// sixty names map to the localization table, the six special routes retain
// their native suffix. The exact 4e7756 setter and 4e7a19 draw own this list.
static constexpr std::array<std::uint32_t,66> stageAddresses{
        0x5a42d0,0x5a42c4,0x5a42b0,0x5a42a8,0x5a4298,0x5a4288,0x5a427c,0x5a426c,0x5a4258,0x5a4250,
        0x5a4240,0x5a4234,0x5a4224,0x5a4218,0x5a4208,0x5a4200,0x5a41f8,0x5a41f0,0x5a41e4,0x5a41dc,
        0x5a41cc,0x5a41bc,0x5a41b4,0x5a41a4,0x5a4198,0x5a4190,0x5a4184,0x5a4174,0x5a416c,0x5a415c,
        0x5a414c,0x5a413c,0x5a4124,0x5a4118,0x5a4104,0x5a40f0,0x5a40e0,0x5a40cc,0x5a40b4,0x5a40a8,
        0x5a4094,0x5a4084,0x5a4070,0x5a4060,0x5a404c,0x5a4040,0x5a4034,0x5a4028,0x5a4018,0x5a400c,
        0x5a3ff8,0x5a3fe4,0x5a3fd8,0x5a3fc4,0x5a3fb4,0x5a3fa8,0x5a3f98,0x5a3f84,0x5a3f78,0x5a3f64,
        0x5a3f54,0x5a3f48,0x5a3f38,0x5a3f2c,0x5a3f1c,0x5a3f10};
static constexpr std::array<std::uint32_t,66> stageFingerprints{
    0x96484626u,0x2d545316u,0x8a41f9f6u,0xd5cd8c5eu,0x5aa014edu,0xd49bd64eu,
    0xa7e0d7bfu,0x3720ecc9u,0x69e9177du,0xbcc4057cu,0x66aedb90u,0x814bfb2du,
    0xb16b8dbcu,0x32402075u,0x4e6c402au,0xcb90ab28u,0x56a19c9au,0x3fc67742u,
    0x4ad7b8b1u,0xcc246570u,0x79f2dd7fu,0xb27f4453u,0x12de86adu,0x9c37b12fu,
    0x8906db1cu,0xb4feb6e5u,0x2518b428u,0x2cc54107u,0x448356beu,0x10be6440u,
    0x45307927u,0x81d9aef7u,0x52397d17u,0xdfb6b25fu,0x69e92aecu,0x8cbbbeefu,
    0x1a28495au,0xc368d2e8u,0x15d4795cu,0xdbae2be1u,0xb5c44765u,0xdd3a69acu,
    0xbf18c3a1u,0x763f52b4u,0xe4603f7bu,0x3f2ee6ddu,0x79583ccbu,0x7a341dd3u,
    0x6df5cc90u,0x0d439385u,0x7b021f9au,0x7fe54aaeu,0x924a2d2cu,0xd2fe96eau,
    0xa65613c1u,0x26dd9304u,0x376e7fddu,0xaca6dbe2u,0x3a5a907fu,0x97b32675u,
    0x292bcfe5u,0xbb34273fu,0xbfd8b61bu,0x1de687ddu,0xa3e79491u,0x99ebc83fu,
};
static std::uint32_t native_fingerprint(std::string_view a) noexcept {
    std::uint32_t h=2166136261u;for(unsigned char c:a)h=(h^c)*16777619u;return h;
}
static constexpr const char* stageSpecial[]{
    "팜 비치 (T)","비치 (T)","팜 비치 (BT)","비치 (BT)","팜 비치 (BR)","비치 (BR)"};
static const StockMenu::Row* native_row(const char*const* table,const char* key) noexcept {
    if(!table||!key)return nullptr;
    const StockMenu::Row* row=nullptr;
    // Alias is safe only if every table member has exactly the same Korean
    // text. No user string equality lookup; identity is the engine pointer.
    for(unsigned id=0;id<1355;++id)if(table[id]==key){
        const auto& entry=StockMenu::catalog().entries[id];
        if(!entry.ko||(row&&std::strcmp(row->ko,entry.ko)))return nullptr;
        if(!row)row=&entry;
    }
    return row;
}
static void native_option_set(SafetyHookContext& c,std::uintptr_t sp,std::uint32_t w) noexcept {
    if(!optionResetArmed||!w||w>UINT32_MAX-0x8c||!field_stack(sp,6))return;
    constexpr std::uint32_t ownedReturns[]{0x49333d,0x4d76c6,0x4e6ba5,0x4ec35b,0x4ec3af,0x4ec403,0x4ec455,0x4ec8ee,0x4ec9ce,0x4ed20b};
    const auto ret=field_word(sp);
    if(std::find(std::begin(ownedReturns),std::end(ownedReturns),ret)==std::end(ownedReturns))return;
    const auto source=field_word(sp+4);const auto* row=native_row(textTable(),(const char*)(uintptr_t)source);
    std::array<char,100> value{};
    if(!row||!readAscii((const char*)(uintptr_t)source,value,false)||!StockMenu::literal(value.data()))return;
    for(auto& n:nativeOptions)if(!n.widget){n={w,source,row->id};return;}
}
static bool native_widget(std::uint32_t w) noexcept {
    return w&&w<=UINT32_MAX-0x48c&&readable((const void*)(uintptr_t)w,0x48c)&&field_word(w)==0x5c18a0;
}
static bool native_literal(const char* ptr) noexcept {
    std::array<char,128> source{};
    return readAscii(ptr,source,false)&&StockMenu::literal(source.data());
}
// Compose, never printf. Native format and its value are verified first.
static bool native_format_expand(const Ko2DFormat::Entry& f,const char* original,std::uint32_t arg,
    std::array<char,128>& expanded,std::array<char,384>& translation) noexcept {
    std::array<char,128> source{};
    if(!readAscii(original,source,false)||!Ko2DFormat::authentic(f,source.data()))return false;
    std::array<char,16> number{};std::array<char,97> ascii{};
    std::string_view param;
    if(f.kind=='d'){if(!Ko2DFormat::number(arg,number))return false;param=number.data();}
    else{if(!readAscii((const char*)(uintptr_t)arg,ascii,false))return false;param=ascii.data();}
    return Ko2DFormat::compose(source.data(),f.kind,param,expanded)&&Ko2DFormat::compose(f.ko,f.kind,param,translation);
}
static void native_set(SafetyHookContext& c,int kind,const char*const* table,std::uint32_t w,std::uint32_t ref) noexcept {
    if(!table||!native_widget(w))return;
    const auto sp=static_cast<uintptr_t>(c.esp);
    const auto ret=field_word(sp);
    if(ret<0x401000||ret>=0x595882)return;
    NativeField item{w,ref,0,0,nullptr};
    if(ref==0x626468){
        // Native variadic setter start indices proved against exact calls:
        // 48ee80: +12, 48f280: +20, 48f1b0: +56.
        const auto ix=kind==0?5u:kind==1?3u:14u;
        if(!field_stack(sp,ix+1))return;
        item.source=field_word(sp+ix*4);
        if(ret==0x4e7756&&kind==0){
            if(c.esi!=w||field_word(sp+12)!=9||field_word(sp+16)!=UINT32_MAX)return;
            auto it=std::find(stageAddresses.begin(),stageAddresses.end(),item.source);
            if(it==stageAddresses.end())return;
            const auto index=static_cast<unsigned>(it-stageAddresses.begin());
            if(!readable((const void*)(uintptr_t)(0x635f40+index*4),4)||
               field_word(0x635f40+index*4)!=item.source)return;
            item.id=index<60?129+index:129+((index-60)%2)*15;
            item.localized=index<60?nullptr:stageSpecial[index-60];
            item.drawOwner=0x4e7a19;
            std::array<char,128> exact{};
            if(!StockMenu::catalog().entries[item.id].ko||!readAscii((const char*)(uintptr_t)item.source,exact,false)||
               !StockMenu::literal(exact.data())||native_fingerprint(exact.data())!=stageFingerprints[index])return;
            if(index<60){
                // Reverse stock name differs from table by an optional space.
                std::array<char,128> name{},catalog{};
                if(!readAscii((const char*)(uintptr_t)item.source,name,false)||!readAscii(table[item.id],catalog,false))return;
                auto a=std::string_view(name.data()),b=std::string_view(catalog.data());
                if(a!=b){
                    if(index<30||!a.ends_with(" (R)")||!b.ends_with("(R)")||a.substr(0,a.size()-4)!=b.substr(0,b.size()-3))return;
                }
            }
        }
    }
    if(!item.drawOwner){
        if(item.source==ref)if(const auto* format=Ko2DFormat::find(table,(const char*)(uintptr_t)ref)){
            auto ix=kind==0?5u:kind==1?3u:14u;
            if(!field_stack(sp,ix+1)||!native_format_expand(*format,(const char*)(uintptr_t)ref,field_word(sp+ix*4),item.expanded,item.translation))return;
            item.id=format->id;item.formatted=true;
            item.expectedLength=kind==0?static_cast<unsigned>(strlen(item.expanded.data())):format->bytes;
            for(auto& n:nativeFields)if(!n.widget){n=item;return;}
            return;
        }
        auto row=native_row(table,(const char*)(uintptr_t)item.source);
        if(!row||!native_literal((const char*)(uintptr_t)item.source))return;
        // Never bypass pre-existing specialized dialog/mission owner gates.
        if(row->id==935||row->id==1203||(row->id>=847&&row->id<=851))return;
        item.id=row->id;
    }
    for(auto& n:nativeFields)if(!n.widget){n=item;return;}
    // Full table: preserve stock, never evict a potentially still-live widget.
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
    native_set(c,kind,t,w,ref);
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
    const char* localized=nullptr; const char* actual=nullptr; unsigned part=0,step=0; bool formatted=false;
};
static bool native_convert(const char*const* table,std::uint32_t w,std::uint32_t caller,
    std::uint32_t shown,std::uint32_t ret,unsigned lineIndex,std::uintptr_t slot,FieldArg& out) noexcept {
    if(!presentation_text_mode()||!native_widget(w)||caller<0x401000||caller>=0x595882||lineIndex)return false;
    const NativeField* match=nullptr;
    for(const auto& n:nativeFields)if(n.widget==w){match=&n;break;}
    if(!match||!match->source||match->id>=1355)return false;
    const auto& m=*match;
    if(m.drawOwner){
        if(caller!=m.drawOwner||!StockMenu::catalog().entries[m.id].ko)return false;
        const auto it=std::find(stageAddresses.begin(),stageAddresses.end(),m.source);
        if(it==stageAddresses.end())return false;
        unsigned index=static_cast<unsigned>(it-stageAddresses.begin());
        std::array<char,128> exact{};
        if(!readable((const void*)(uintptr_t)(0x635f40+index*4),4)||
           field_word(0x635f40+index*4)!=m.source||
           !readAscii((const char*)(uintptr_t)m.source,exact,false)||
           native_fingerprint(exact.data())!=stageFingerprints[index])return false;
    } else if(m.formatted){
        const auto* f=Ko2DFormat::find(table,(const char*)(uintptr_t)m.source);
        std::array<char,128> source{};
        if(!f||f->id!=m.id||!readAscii((const char*)(uintptr_t)m.source,source,false)||!Ko2DFormat::authentic(*f,source.data()))return false;
    } else{
        auto row=native_row(table,(const char*)(uintptr_t)m.source);
        if(!row||row->id!=m.id)return false;
    }
    std::array<char,128> source{},copied{},visible{};
    if(m.formatted){
        const auto expanded=m.expanded.data();
        if(!readAscii((const char*)(uintptr_t)(w+0x4e),copied,false)||strcmp(expanded,copied.data())||
           field_word(w+0x458)!=m.expectedLength||
           !readAscii((const char*)(uintptr_t)shown,visible,false)||strcmp(expanded,visible.data()))return false;
    }else if(!readAscii((const char*)(uintptr_t)m.source,source,false)||!StockMenu::literal(source.data())||
       !readAscii((const char*)(uintptr_t)(w+0x4e),copied,false)||std::strcmp(source.data(),copied.data())||
       field_word(w+0x458)!=std::strlen(source.data())||
       !readAscii((const char*)(uintptr_t)shown,visible,false)||std::strcmp(source.data(),visible.data()))return false;
    if(ret!=0x48f45a)for(unsigned j=1;j<16;++j)if(*reinterpret_cast<const char*>(0x8303e8+j*128))return false;
    int width=0;
    if(ret==0x48f191){
        const auto l=static_cast<std::int32_t>(field_word(w+0x460)),r=static_cast<std::int32_t>(field_word(w+0x468));
        if(r<=l||static_cast<long long>(r)-l>4096)return false;
        width=r-l;
    }
    out={(const char*)(uintptr_t)m.source,m.id,reinterpret_cast<std::uint32_t*>(slot),width,m.formatted?m.translation.data():m.localized,(const char*)(uintptr_t)shown,0,0,m.formatted};
    return true;
}
// No setter receipt is needed for this exact static selector owner: the
// parent object, list slot, index, original native name and vtables agree.
static bool field_course_direct(SafetyHookContext& c,const char*const* t,FieldArg& out) noexcept {
    const auto sp=static_cast<uintptr_t>(c.esp);
    if(!Game::current_mode||(*Game::current_mode!=9&&*Game::current_mode!=10&&*Game::current_mode!=0x20)||
       !field_stack(sp,7)||field_word(sp)!=0x48f45a||field_word(sp+4)!=0x626468||
       field_word(sp+24)!=0x4e7a19||c.edi>=stageAddresses.size())return false;
    const unsigned pos=static_cast<unsigned>(c.edi),stage=pos<60?(pos%2)*30+pos/2:pos;
    const auto parent=static_cast<uintptr_t>(c.ebx);
    if(!parent||parent>UINT32_MAX-0x130e8||!readable((const void*)parent,4)||field_word(parent)!=0x5cdf3c||
       !readable((const void*)0x5cdf48,4)||field_word(0x5cdf48)!=0x4e7a80)return false;
    const auto w=parent+0x38+pos*0x48c,p=w+0x4e,src=uintptr_t(stageAddresses[stage]);
    if(c.esi!=p||field_word(sp+8)!=p||field_word(sp+20)!=w||!native_widget(static_cast<uint32_t>(w))||
       !readable((const void*)0x5c18ac,4)||field_word(0x5c18ac)!=0x48f3c0||
       !readable((const void*)(uintptr_t)(0x635f40+stage*4),4)||field_word(0x635f40+stage*4)!=src)return false;
    std::array<char,128> exact{};
    if(!readAscii((const char*)src,exact,false)||native_fingerprint(exact.data())!=stageFingerprints[stage]||
       !field_equal((const char*)p,(const char*)src))return false;
    const unsigned id=stage<60?129+stage:129+((stage-60)%2)*15;
    if(!t[id]||!StockMenu::catalog().entries[id].ko)return false;
    out={(const char*)src,id,reinterpret_cast<std::uint32_t*>(sp+8),0,stage<60?nullptr:stageSpecial[stage-60],(const char*)p};
    return true;
}
static constexpr std::array<const char*,2> exitLines{"아웃런 2006: 코스트 투 코스트","정말 종료하시겠습니까?"};
static constexpr std::array<const char*,2> uploadLines{"고스트 차량과 점수 데이터를","온라인 순위표에 올릴까요?"};
static constexpr const auto& split_lines(unsigned id){return id==968?uploadLines:exitLines;}
static unsigned score_modal_id(uint32_t w,uint32_t caller,const char*const* table) noexcept {
    constexpr uint32_t p=0x836d30;
    unsigned id=0;
    if(w==p+0x48&&caller==0x48c922)id=969;
    if(w==p+0x4d4&&caller==0x48c931)id=968;
    if(w==p+0x960&&caller==0x48c94a)id=498;
    if(w==p+0xdec&&caller==0x48c9c2)id=497;
    if(!id||!Game::current_mode||*Game::current_mode!=0x21||!table||
       !readable((const void*)0x836d14,4)||field_word(0x836d14)!=0||
       !readable((const void*)(p+0x34),1)||!*reinterpret_cast<const uint8_t*>(p+0x34)||
       !readable((const void*)0x5c18ac,4)||field_word(0x5c18ac)!=0x48f3c0||
       !native_widget(w)||!field_equal(table[969],(const char*)(p+0x48+0x4e))||
       !field_equal(table[968],(const char*)(p+0x4d4+0x4e)))return 0;
    return id;
}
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
    if(Game::current_mode&&*Game::current_mode==0x21&&ret!=0x48f45a&&ret!=0x48f191&&ret!=0x48f096)return false;
    if(ret==0x48f45a&&field_course_direct(c,table,out))return true;
    if((ret==0x4563cb||ret==0x456435)&&presentation_text_mode()&&f==0x626468){
        const auto id=field_word(sp+12),k=field_word(sp+8);
        if(id<1355&&k&&table[id]==(const char*)(uintptr_t)k&&StockMenu::catalog().entries[id].ko&&native_literal(table[id])){
            out={table[id],id,reinterpret_cast<std::uint32_t*>(sp+8),0};return true;
        }
    }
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
    if(ret==0x4edbe7&&f==0x626468&&optionResetArmed&&presentation_text_mode()){
        const auto ptr=field_word(sp+8);
        if(ptr<0x24||c.esi!=ptr)return false;
        const auto w=ptr-0x24;
        if(!readable((const void*)(uintptr_t)w,0x8c)||field_word(w)!=14)return false;
        const auto width=field_word(w+0x14),nativeWidth=field_word(w+0x10);
        if(!width||width>4096||nativeWidth>width)return false; // never alter a scrolling row
        for(const auto& n:nativeOptions)if(n.widget==w&&n.id<1355&&n.source){
            const auto* row=native_row(table,(const char*)(uintptr_t)n.source);
            std::array<char,100> source{},copied{};
            if(!row||row->id!=n.id||!readAscii((const char*)(uintptr_t)n.source,source,false)||
                !StockMenu::literal(source.data())||!readAscii((const char*)(uintptr_t)ptr,copied,false)||
                strcmp(source.data(),copied.data())||field_word(w+0x18)!=strlen(source.data()))return false;
            out={table[n.id],n.id,reinterpret_cast<std::uint32_t*>(sp+8),static_cast<int>(width)};
            return true;
        }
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
    if(!a)return native_convert(table,w,nativeCaller,shown,ret,lineIndex,slot,out);
    if(!a->source||table[a->id]!=(const char*)(uintptr_t)a->source)return false;
    const bool exit=a->id==1203;
    if(exit&&exitRecovered&&(!field_stack(sp,depth/4+7)||field_word(sp+depth+24)!=0x492fe7))return false;
    if(a!=&score&&(exit?(!exitSource||!field_exit_mode()||!field_equal(table[1203],(const char*)0x65d00c)):
       (!(field_menu()||field_pause())|| (a!=&raceField&&a!=&confirmField&&confirmField.id!=935))))return false;
    std::array<char,128> original{},copied{},visible{};
    if(!readAscii(table[a->id],original,false)||!StockMenu::literal(original.data())||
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
    // The new title-mailbox hooks must never disable existing mission widgets on
    // a failed validation/installation. Both are optional and transactional.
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
    constexpr std::uint8_t optionreset[]{0x8b,0xd1,0x33,0xc0,0x57,0xb9,0x19,0,0,0};
    if(matches(0xedc80,optionreset)){
        auto h=safetyhook::create_mid(Module::exe_ptr(0xedc80),field_forget_this);
        if(h){optionResetHook=std::move(h);optionResetArmed=true;}
    }
}
