// Only called at the exact title-message modal render branch (492fcc),
// before the native option list and text box are drawn. Reacquire a live
// owned modal after missed setter receipts or an overlay/device reset. No
// original widget/selection is edited; its original printer guards remain.
static void field_exit_draw(SafetyHookContext& c) noexcept {
    if(!field_thread())return;
    // Draw-time recovery is revalidated each modal draw. Preserve the
    // previously successful setter-owned path if validation is unavailable.
    if(exitRecovered){
        exitRecovered=false;exitSource=0;exitAccept={};exitDeny={};
        if(confirmField.id==1203)confirmField={};
    }
    if(!Game::current_mode||!(*Game::current_mode==0||*Game::current_mode==4||field_menu()))return;
    const auto p=static_cast<uintptr_t>(c.edi);
    if(!p||p>UINT32_MAX-0x1323||!readable((const void*)p,0x1323)||
       field_word(p)!=0x5c1c2c||field_word(p+4)!=UINT32_MAX||field_word(p+8)!=0x2e||
       field_word(p+0x70)!=0x5c1838||!*reinterpret_cast<const uint8_t*>(p+0xa4)||
       *reinterpret_cast<const uint8_t*>(p+0x1322)||field_word(p+0x38)!=2||
       !readable((const void*)0x5c1c38,4)||field_word(0x5c1c38)!=0x492fb0||
       !readable((const void*)0x5c1844,4)||field_word(0x5c1844)!=0x48c5f0||
       !readable((const void*)0x5c18ac,4)||field_word(0x5c18ac)!=0x48f3c0||
       !readable((const void*)0x65d008,4)||field_word(0x65d008)!=UINT32_MAX||
       !readable((const void*)0x65e00c,8)||field_word(0x65e00c)!=10||field_word(0x65e010)!=10)return;
    const auto* t=textTable();if(!t||!t[1203]||!t[497]||!t[498]||t[497]==t[498])return;
    const auto body=static_cast<uint32_t>(p+0x544);
    std::array<char,128> source{};
    if(field_word(body)!=0x5c18a0||!readAscii(t[1203],source,false)||
       field_word(body+0x458)!=strlen(source.data())||!field_equal(t[1203],(const char*)0x65d00c)||
       !field_equal(t[1203],reinterpret_cast<const char*>(uintptr_t(body)+0x4e)))return;
    std::array<FieldWidget,2> labels{};
    auto node=field_word(p+0x3c);
    for(unsigned i=0;i<labels.size();++i){
        if(!node||node>UINT32_MAX-0x178||!readable((const void*)uintptr_t(node),0x178)||
           field_word(node)!=i||field_word(node+8)!=1||field_word(node+0x10)!=UINT32_MAX)return;
        const auto w=node+0xe8,id=497u+i;
        const auto width=field_word(w+0x14),nativeWidth=field_word(w+0x10);
        std::array<char,128> label{};
        if(field_word(w)!=14||!width||width>4096||nativeWidth>width||
           !readAscii(t[id],label,false)||field_word(w+0x18)!=strlen(label.data())||
           !field_equal(t[id],reinterpret_cast<const char*>(uintptr_t(w)+0x24)))return;
        labels[i]={w,static_cast<uint32_t>(uintptr_t(t[id])),id,0,0x4edbe7};
        node=field_word(node+0x174);
    }
    if(node||labels[0].widget==labels[1].widget)return; // exactly two linked native options
    // Keep a complete current setter receipt intact; a stale receipt for a
    // different allocated modal may be replaced only by this exact live one.
    if(exitSource==uintptr_t(t[1203])&&confirmField.id==1203&&confirmField.widget==body&&
       exitAccept.widget==labels[0].widget&&exitDeny.widget==labels[1].widget)return;
    exitSource=static_cast<uint32_t>(uintptr_t(t[1203]));
    confirmField={body,exitSource,1203,0,0x48c931};
    exitAccept=labels[0];exitDeny=labels[1];exitRecovered=true;
}
