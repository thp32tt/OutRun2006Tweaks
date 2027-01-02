// Portable Win32-ABI printer fixture. Exercises the real capture/render code with
// fabricated localized text, not a game process, executable, or game data.
#define KOFIELD_FIXTURE
#define main original_canary
#include "canary.cpp"
#undef main
#ifdef _WIN32
// The mock must exercise the canonical game addresses. A broad VirtualAlloc
// can collide with unrelated pre-existing runner allocations. This executable
// owns the full fixture interval at link time instead; never touch another mapping.
alignas(4096) static unsigned char owned_field_memory[12u<<20];
#else
#include <sys/mman.h>
#endif
#include <cstdio>
#include <cstdlib>
static_assert(sizeof(std::uint32_t)==4);
#ifdef KO_FIELD_V55_CONTROL
static void field_box_set(SafetyHookContext&){} static void field_text_set(SafetyHookContext&){} static void field_forget_this(SafetyHookContext&){}
#endif
int main(){
 using namespace KoStock2D;
#ifdef _WIN32
 const auto begin=reinterpret_cast<std::uintptr_t>(&owned_field_memory[0]);
 const auto end=begin+sizeof(owned_field_memory);
 if(begin>0x500000 || end<0x980000){std::fprintf(stderr,"mock storage interval unavailable: %p..%p\n",(void*)begin,(void*)end);return 2;}
 auto* region=static_cast<void*>(&owned_field_memory[0]+(0x500000-begin));
#else
 auto* region=mmap((void*)0x500000,0x480000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
#endif
 assert(region==(void*)0x500000); mock_field_memory=true;
 auto ptr=[](std::uintptr_t a){return reinterpret_cast<char*>(a);};
 auto u=[](std::uintptr_t a)->std::uint32_t&{return *reinterpret_cast<std::uint32_t*>(a);};
 auto* tab=(const char**)0x700000;*(const char***)0x7f8d74=tab;
 constexpr std::uint32_t sp=0x820400,w=0x810000,fmt=0x626468,scratch=0x8303e8;
 strcpy(ptr(fmt),"%s");std::stringstream ss;
 for(unsigned n:{497u,498u,541u,661u,662u,664u,666u,1140u,1203u}){tab[n]=ptr(0x720000+n*128);std::snprintf(ptr(0x720000+n*128),128,"Synthetic row %u!",n);ss<<n<<"\t가족\n";}
 for(unsigned n=845;n<=936;++n){tab[n]=ptr(0x720000+n*128);std::snprintf(ptr(0x720000+n*128),128,"Synthetic row %u!",n);ss<<n<<"\t가족\n";}
 assert(StockMenu::catalog().load(ss)); ImFont font;face=&font;admitted=true;active=true;drawn=true;
 owner.store(2);can_render.fill(true);u(0x956bcc)=0xffffffff;u(0x956bd8)=1;*(short*)0x956bb8=72;*(short*)0x956bba=32;*(short*)0x956bbe=16;*(float*)0x956bc8=1;
 auto inv=[&](unsigned ret,unsigned id,unsigned key,unsigned f=0x626468){u(sp)=ret;u(sp+4)=f;u(sp+8)=key;u(sp+12)=id;SafetyHookContext c{};c.esp=sp;capture(c);};
 auto p=[&](unsigned id){return(std::uintptr_t)tab[id];};
 unsigned checks=0;auto test=[&](bool v){++checks;if(!v){std::fprintf(stderr,"field check %u failed\n",checks);std::abort();}};
 for(unsigned id=852;id<=883;++id){auto n=count;inv(0x4ead78,id,p(id));test(count==n+1&&u(sp+4)==fmt&&u(sp+8)!=p(id));test(frame[n].ko==StockMenu::catalog().entries[id].ko);}
 for(unsigned id:{898u,899u,900u,901u,902u,903u,904u,905u,913u,914u,915u}){auto n=count;inv(0x4e8e65,id,p(id));test(count==n+1);}
 for(unsigned id:{906u,907u,908u,917u,918u}){auto n=count;inv(0x4e8f09,id,p(id));test(count==n+1);}
 for(unsigned id:{909u,910u,911u}){auto n=count;inv(0x4e8e65,id,p(id));test(count==n);}// synthetic non-matching multiline must fall through
 for(unsigned ret:{0x4ead78u,0x4e8e65u,0x4e8f09u,0x400123u}){auto n=count;inv(ret,935,p(935));test(count==n);}
 for(auto k:{std::uint32_t(p(853)),std::uint32_t(0)}){auto n=count;inv(0x4ead78,852,k);test(count==n);}
 auto n=count;inv(0x4ead78,852,p(852),fmt+3);test(count==n);
 // Add direct two-line fixtures only when supplied by owner-derived test fixture
 // named by the test job; native spelling is not stored in this code.
 if(const char* fixture=std::getenv("KOFIELD_WRAP_SRC")){std::ifstream in(fixture);std::string line;
 for(unsigned id:{909u,910u,911u}){assert(std::getline(in,line));auto b=line.find("\\n");assert(b!=std::string::npos);line.replace(b,2,"\n");assert(line.size()<128);std::strcpy(ptr(p(id)),line.c_str());n=count;inv(0x4e8e65,id,p(id));test(count==n+1&&frame[n].wrap&&frame[n].wrap->id==id&&u(sp+4)==fmt);}}
 auto setup=[&](bool dlg,unsigned id,unsigned caseRet=0){SafetyHookContext c{};c.esp=sp;c.ebx=w;c.edi=w;c.esi=w-0x4d4;u(sp)=caseRet?caseRet:(dlg?0x48d295:0x4e9b92);u(sp+4)=w;u(sp+8)=p(id);u(sp+12)=id;u(sp+60)=0x4e1234;
   u(w+0x460)=40;u(w+0x468)=360;strcpy(ptr(w+0x4e),tab[id]);if(dlg)field_box_set(c);else field_text_set(c);};
 auto draw=[&](bool dlg,unsigned branch,unsigned id,int fault,bool expected=true){
 const unsigned depth=branch==0x48f45a?24:branch==0x48f191?48:36;
 const unsigned s=dlg?sp+240:sp+60;const unsigned q=s-depth;u(s)=dlg?0x48c931:0x4e1234;
 SafetyHookContext c{};c.esi=branch==0x48f45a?w+0x4e:w;c.esp=q;
 u(q)=branch;if(branch==0x48f45a){u(q+4)=fmt;u(q+8)=w+0x4e;}else{u(q+4)=scratch;c.edi=scratch;c.ebx=0;strcpy(ptr(scratch),tab[id]);ptr(scratch)[128]=0;}
 if(fault==1)u(s)=0x12345678;if(fault==2)++c.esi;if(fault==3)strcpy(ptr(w+0x4e),"Other");if(fault==4)strcpy(ptr(scratch),"partial");if(fault==5)ptr(scratch)[128]='a';
 n=count;capture(c);test(count==n+(!fault&&expected?1:0));if(!fault&&expected)test(frame[n].ko==StockMenu::catalog().entries[id].ko);
 };
 for(unsigned id=847;id<=851;++id)for(auto branch:{0x48f45au,0x48f191u,0x48f096u}){setup(false,id);draw(false,branch,id,0);}
 for(auto branch:{0x48f45au,0x48f191u,0x48f096u}){setup(true,935);draw(true,branch,935,0);}
 for(int k=1;k<=5;++k){setup(true,935);draw(true,0x48f191,935,k);}
 for(int k=1;k<=5;++k){setup(false,847);draw(false,0x48f191,847,k);}
 setup(true,935);setup(true,935,0x499999);draw(true,0x48f191,935,0,false);
 setup(true,935);setup(false,847);draw(true,0x48f191,935,0,false);
 setup(true,935);SafetyHookContext dtor{};dtor.ecx=w;field_forget_this(dtor);draw(true,0x48f191,935,0,false);
 setup(false,847);draw(false,0x48f191,847,0);draw(false,0x48f191,847,0,false);
 setup(true,935);u(w+0x468)=41;draw(true,0x48f191,935,0,false);
 setup(true,935);auto keep=tab[935];tab[935]=tab[934];draw(true,0x48f191,935,0,false);tab[935]=keep;
 setup(true,935);can_render[935]=false;draw(true,0x48f191,935,0,false);can_render[935]=true;
 setup(false,847);field_reset();draw(false,0x48f191,847,0,false);
 setup(false,847);SafetyHookContext c{};c.ecx=w;field_forget_this(c);draw(false,0x48f191,847,0,false);
 Game::state=0;n=count;inv(0x4ead78,852,p(852));test(n==count);Game::state=9;
 const unsigned submitted=count;render();test(!count&&ImGui::dl.count>=submitted);
 // Screenshot 394–396 mission UI in SUMO_FE and the four footer actions.
 Game::state=0x20;auto q=count;inv(0x4e8e65,898,p(898));test(count==q+1);
 for(unsigned id:{661u,662u,664u,666u}){q=count;inv(0x4465d3,id,p(id));test(count==q+1);}
 q=count;inv(0x4465d3,935,p(935));test(count==q);
 Game::state=0x10;q=count;inv(0x4e8e65,898,p(898));test(count==q);
 Game::state=0x12;q=count;inv(0x4e8e65,898,p(898));test(count==q);
 // Exact status direct native literal (no format guessed from copied data).
 Game::state=0x20;n=count;u(sp)=0x4413e7;u(sp+4)=p(1140);u(sp+8)=1140;SafetyHookContext status{};
 status.esp=sp;capture(status);test(count==n+1);
 n=count;u(sp+8)=1141;capture(status);test(count==n);

 // Screenshot 428: enter the same mod-owned producer wrapper and the
 // actual renderer with guest vararg stack and exact table identities.
 {
  tab[1141]=ptr(0x720000+1141*128);std::strcpy((char*)tab[1141],"Synthetic user");
  std::strcpy((char*)tab[1140],"Not Signed In");std::strcpy((char*)tab[541],"OutRun Miles:");
  const auto report=[&](int value,bool expectKorean,int fault=0){
   const auto before=count;const auto* text_NotSignedIn=tab[fault==4?1141:1140];const auto* text_OutRunMiles=tab[541];const int numMiles=value;
   auto native=[&](const char* f,const char* a,const char* b,int amount){
    u(sp)=0x10002000;u(sp+4)=uint32_t(uintptr_t(f));u(sp+8)=uint32_t(uintptr_t(a));u(sp+12)=uint32_t(uintptr_t(b));u(sp+16)=uint32_t(amount);u(sp+20)=0x12345678;
    if(fault==1)u(sp+8)=p(1141);
    if(fault==2)u(sp+12)=p(1141);
    if(fault==3)u(sp+16)^=1u;
    const uint32_t a0=u(sp+8),b0=u(sp+12),c0=u(sp+16);
    SafetyHookContext statusCall{};statusCall.esp=sp;capture(statusCall);
    if(count==before+1) {
      const auto* suppressed=(const char*)(uintptr_t)u(sp+4);
      test(std::string_view(frame[before].ko)==std::string("로그인되지 않음 - 아웃런 마일: ")+std::to_string(value));
      test(std::string_view(suppressed)==std::string(std::string(a).size()+3+std::string(b).size()+1+std::to_string(value).size(),' '));
    }else test(u(sp+4)==uint32_t(uintptr_t(f)));
    test(u(sp+8)==a0&&u(sp+12)==b0&&u(sp+16)==c0&&u(sp+20)==0x12345678);
   };
#if __has_include("ko_menu_status.hpp")
   KoMenuStatus::print(native,text_NotSignedIn,text_OutRunMiles,numMiles);
#else
   native("%s - %s %d",text_NotSignedIn,text_OutRunMiles,numMiles);
#endif
   test(count==before+(expectKorean?1:0));
  };
  // Original native anchor; live amount and both signed int limits.
  *(short*)0x956bb8=60;*(short*)0x956bba=70;
  report(2592,true);report(0,true);report(2147483647,true);report(-2147483647-1,true);
  // Unowned argument substitutions, wrong live pointers, and clip fallback.
  report(2592,false,1);report(2592,false,2);report(2592,false,3);report(2592,false,4);
  Game::state=0x0a;report(2592,true);Game::state=0x10;report(2592,false);Game::state=0x21;report(2592,false);Game::state=0x20;
  std::strcpy((char*)tab[541],"invalid %s");report(2592,false);std::strcpy((char*)tab[541],"OutRun Miles:");
  font.available=false;report(2592,false);font.available=true;

  *(short*)0x956bb8=1024;report(2592,false);*(short*)0x956bb8=60;
  // Copy of the same words, outside the exact producer and stack owner.
  u(sp)=0x10002000;u(sp+4)=uint32_t(uintptr_t("%s - %s %d"));u(sp+8)=p(1140);u(sp+12)=p(541);u(sp+16)=2592;
  SafetyHookContext forged{};forged.esp=sp;auto unchanged=count;capture(forged);test(count==unchanged);
  *(short*)0x956bb8=72;*(short*)0x956bba=32;
  render();
 }

 // Pause popup is constructed before the state flips. Never emit Hangul in live race.
 render();spr_hook.on=sumo_hook.on=true;tried=true;Game::state=0x10;render();test(!active);
 const unsigned parent=w-0x4d4;const unsigned yes=parent+0xdec,no=parent+0x960;
 auto box=[&](unsigned src,unsigned outer){SafetyHookContext c{};c.esp=sp;c.edi=w;c.esi=parent;
    u(sp)=0x48d295;u(sp+4)=w;u(sp+8)=src;u(sp+80)=outer;u(w+0x460)=40;u(w+0x468)=360;u(w+0x484)=16;
    field_box_set(c);strcpy(ptr(w+0x4e),ptr(src));};
 auto style=[&](unsigned widget,unsigned id,unsigned ret){SafetyHookContext c{};c.esp=sp;c.edi=widget;c.esi=parent;
   u(sp)=ret;u(sp+4)=widget;u(sp+8)=p(id);field_styled_set(c);strcpy(ptr(widget+0x4e),tab[id]);};
 auto widgetDraw=[&](unsigned widget,unsigned ret,unsigned branch,unsigned line=0){
    const unsigned depth=branch==0x48f45a?24:branch==0x48f191?48:36;
    const unsigned q=sp+240-depth;u(sp+240)=ret;SafetyHookContext c{};c.esp=q;c.esi=branch==0x48f45a?widget+0x4e:widget;
    u(q)=branch;if(branch==0x48f45a){u(q+4)=fmt;u(q+8)=widget+0x4e;}else{c.edi=scratch+line*128;c.ebx=line;u(q+4)=c.edi;}
    capture(c); };
 box(p(935),0x12345);test(!confirmField.widget);
 box(p(935),0x4d6626);test(confirmField.widget==w&&confirmField.id==935);
 style(no,498,0x48d2e6);style(yes,497,0x48d365);
 test(denyField.widget==no&&acceptField.widget==yes);
 n=count;widgetDraw(w,0x48c931,0x48f45a);test(count==n); // game frame
 Game::state=0x12;render();test(active&&!drawn);n=count;
 widgetDraw(w,0x48c931,0x48f45a);test(count==n+1);render();test(drawn);
 n=count;widgetDraw(yes,0x48c9c2,0x48f45a);test(count==n+1);
 n=count;widgetDraw(no,0x48c94a,0x48f45a);test(count==n+1);
 n=count;widgetDraw(no,0x48c9c2,0x48f45a);test(count==n);
 n=count;inv(0x4465d3,661,p(661));test(count==n);
 render();Game::state=4;render();field_reset();
 // Real title-exit producer, copied mailbox body, 2-line native wrapping.
 const unsigned mailbox=0x65d00c;strcpy(ptr(p(1203)),"Synthetic exit body with two rows");strcpy(ptr(mailbox),tab[1203]);u(0x65e00c)=10;
 auto startExit=[&](unsigned ret){SafetyHookContext c{};c.esp=sp;u(sp)=ret;u(sp+4)=23;u(sp+8)=p(1203);u(sp+12)=UINT32_MAX;u(sp+16)=10;u(sp+20)=1203;field_exit_begin(c);};
 startExit(0x1234);test(!exitSource);startExit(0x4c52a0);test(exitSource==p(1203));
 box(mailbox,0x123456);test(!confirmField.widget);
 box(mailbox,0x49286d);test(confirmField.widget==w&&confirmField.id==1203);
 strcpy(ptr(scratch),"Synthetic exit body");strcpy(ptr(scratch+128),"with two rows");ptr(scratch)[256]=0;
 n=count;widgetDraw(w,0x48c931,0x48f191,0);test(count==n+1);test(!strcmp(frame[n].ko,"아웃런 2006: 코스트 투 코스트"));
 n=count;widgetDraw(w,0x48c931,0x48f191,1);test(count==n+1);test(!strcmp(frame[n].ko,"정말 종료하시겠습니까?"));
 strcpy(ptr(scratch+128),"changed ending");n=count;widgetDraw(w,0x48c931,0x48f191,0);test(count==n);
 strcpy(ptr(scratch+128),"with two rows");ptr(scratch)[256]='x';n=count;widgetDraw(w,0x48c931,0x48f191,0);test(count==n);ptr(scratch)[256]=0;
 n=count;widgetDraw(w,0x48c94a,0x48f191,0);test(count==n);
 auto option=[&](unsigned widget,unsigned id,unsigned outer){SafetyHookContext c{};c.esp=sp;c.esi=widget-0xe8;c.ecx=widget;
   u(sp)=0x4ed20b;u(sp+4)=p(id);u(sp+52)=outer;field_exit_option(c);u(widget)=14;strcpy(ptr(widget+0x24),tab[id]);};
 auto optionDraw=[&](unsigned widget){SafetyHookContext c{};c.esp=sp;c.esi=widget+0x24;u(sp)=0x4edbe7;u(sp+4)=fmt;u(sp+8)=widget+0x24;capture(c);};
 option(yes,497,0x4929a3);option(no,498,0x4929b9);test(exitAccept.widget==yes&&exitDeny.widget==no);
 n=count;optionDraw(yes);test(count==n+1);n=count;optionDraw(no);test(count==n+1);
 option(no,498,0x1234);n=count;optionDraw(no);test(count==n);
 startExit(0x1234);n=count;optionDraw(yes);test(count==n);
 // Screenshot 429 recovery: actual native title modal already exists, and
 // the admission/device-reset boundary has thrown away all setter receipts.
 // Fixtures are synthetic; parent, child, option list, mailbox and outer
 // draw returns are the observed exact guest addresses/offsets.
 {
   constexpr unsigned modal=0x860000,body=modal+0x544,yesNode=0x862000,noNode=0x862200;
   const auto yn=yesNode+0xe8,nn=noNode+0xe8;
   // The exact visible words and line split come from the owner's screenshot.
   strcpy(ptr(p(1203)),"Are you sure you want to quit OutRun2006: Coast2Coast?");
   strcpy(ptr(p(497)),"Yes");strcpy(ptr(p(498)),"No");strcpy(ptr(mailbox),tab[1203]);
   u(0x65d008)=UINT32_MAX;u(0x65e00c)=10;u(0x65e010)=10;
   u(0x5c1c38)=0x492fb0;u(0x5c1844)=0x48c5f0;u(0x5c18ac)=0x48f3c0;
   u(modal)=0x5c1c2c;u(modal+4)=UINT32_MAX;u(modal+8)=0x2e;
   u(modal+0x38)=2;u(modal+0x3c)=yesNode;u(modal+0x70)=0x5c1838;ptr(modal+0xa4)[0]=1;
   u(body)=0x5c18a0;u(body+0x458)=strlen(tab[1203]);u(body+0x460)=40;u(body+0x468)=360;u(body+0x484)=16;
   strcpy(ptr(body+0x4e),tab[1203]);
   u(yesNode)=0;u(noNode)=1;u(yesNode+8)=u(noNode+8)=1;u(yesNode+0x10)=u(noNode+0x10)=UINT32_MAX;
   u(yesNode+0x174)=noNode;u(noNode+0x174)=0;u(yn)=u(nn)=14;
   strcpy(ptr(yn+0x24),tab[497]);strcpy(ptr(nn+0x24),tab[498]);
   u(yn+0x18)=strlen(tab[497]);u(nn+0x18)=strlen(tab[498]);u(yn+0x10)=u(nn+0x10)=32;u(yn+0x14)=u(nn+0x14)=240;
   strcpy(ptr(scratch),"Are you sure you want to quit");strcpy(ptr(scratch+128),"OutRun2006: Coast2Coast?");ptr(scratch)[256]=0;
   auto rebind=[&](){SafetyHookContext c{};c.edi=modal;
#if __has_include("ko_exit_modal_recovery.inl")
       field_exit_draw(c);
#endif
   };
   auto drawRow=[&](unsigned line,bool accepted,unsigned outer=0x492fe7){const unsigned q=sp+240-48;u(q)=0x48f191;u(q+4)=scratch+128*line;u(q+48)=0x48c931;u(q+72)=outer;
     SafetyHookContext c{};c.esp=q;c.esi=body;c.edi=scratch+128*line;c.ebx=line;auto before=count;capture(c);
     test(count==before+(accepted?1:0));if(accepted){test(!strcmp(frame[before].ko,exitLines[line]));test((u(q+4)!=scratch+128*line)==drawn);}else test(u(q+4)==scratch+128*line);};
   auto drawChoice=[&](unsigned node,unsigned id,bool accepted,unsigned outer=0x4ed5a4){const unsigned widget=node+0xe8;u(sp)=0x4edbe7;u(sp+4)=fmt;u(sp+8)=widget+0x24;u(sp+28)=outer;
      SafetyHookContext c{};c.esp=sp;c.esi=widget+0x24;c.edi=node;auto before=count;capture(c);
      test(count==before+(accepted?1:0));if(accepted){test(frame[before].ko==StockMenu::catalog().entries[id].ko);test((u(sp+8)!=widget+0x24)==drawn);}else test(u(sp+8)==widget+0x24);};
   // A stale complete receipt of a previously allocated native modal must
   // not mask the currently visible exact owner even without a fresh setter.
   Game::state=4;startExit(0x4c52a0);box(mailbox,0x49286d);
   option(yes,497,0x4929a3);option(no,498,0x4929b9);test(confirmField.widget==w);
   rebind();drawChoice(yesNode,497,true);drawRow(0,true);render();
   Game::state=4;render();device_lost();test(!exitSource&&!active&&!drawn);
   rebind();drawRow(0,false); // device lost: never suppress before active probe
   render();test(active&&!drawn);
   rebind();drawChoice(yesNode,497,true);drawChoice(noNode,498,true);drawRow(0,true);drawRow(1,true);
   auto before=ImGui::dl.count;render();test(ImGui::dl.count==before&&drawn); // native warm-up only
   rebind();drawChoice(yesNode,497,true);drawChoice(noNode,498,true);drawRow(0,true);drawRow(1,true);
   before=ImGui::dl.count;render();test(ImGui::dl.count==before+4); // precisely one overlay per native print
   for(unsigned fault=0;fault<11;++fault){
      auto oldVis=ptr(modal+0xa4)[0];auto oldMode=Game::state;auto oldSource=tab[1203];auto oldOwner=owner.load();
      switch(fault){case 0:ptr(modal+0xa4)[0]=0;break;case 1:u(0x65e00c)=9;break;case 2:u(modal)=0;break;case 3:u(body)=0;break;case 4:u(yesNode+0x174)=yesNode;break;case 5:ptr(nn+0x24)[0]='?';break;case 6:tab[1203]=tab[935];break;case 7:Game::state=0x10;break;case 8:u(yn+0x18)=99;break;case 9:u(modal+0x38)=3;break;case 10:owner.store(77);break;}
      rebind();drawChoice(yesNode,497,false);drawRow(0,false);
      ptr(modal+0xa4)[0]=oldVis;Game::state=oldMode;owner.store(oldOwner);u(0x65e00c)=10;u(modal)=0x5c1c2c;u(body)=0x5c18a0;u(yesNode+0x174)=noNode;strcpy(ptr(nn+0x24),tab[498]);tab[1203]=oldSource;u(yn+0x18)=strlen(tab[497]);u(modal+0x38)=2;
   }
   rebind();drawChoice(yesNode,497,false,0x123456);drawRow(0,false,0x123456);
   // A title-system transition can remain in mode 0 while the native modal
   // survives. Previously installed draw hook may recover ownership, not arm
   // other arbitrary system strings. Same no-double-warm-up behavior.
   Game::state=0;device_lost();rebind();drawRow(0,false);render();test(active&&!drawn);
   rebind();drawRow(0,true);drawRow(1,true);render();test(drawn);
   rebind();drawChoice(yesNode,497,true);drawChoice(noNode,498,true);drawRow(0,true);drawRow(1,true);render();
   Game::state=4;
   // Native mailbox replacement drops recovered owner; no dialog survives it.
   startExit(0x1234);drawRow(0,false);drawChoice(yesNode,497,false);
   render();field_reset();
 }
 render();field_reset();active=true;drawn=true;
 // Native result labels and ghost/result confirmation text never belonged only
 // to the menu. Preserve an actual table identity and copied widget ownership.
 Game::state=0x16;
 tab[967]=ptr(0x720000+967*128);std::strcpy(ptr(p(967)),"Synthetic ghost record question");
 tab[1092]=ptr(0x720000+1092*128);std::strcpy(ptr(p(1092)),"Synthetic your time");std::stringstream fuller;fuller<<"967\t기록 및 고스트를 등록하시겠습니까?\n129\t팜 비치\n1092\t내 기록\n";
 test(StockMenu::catalog().load(fuller));
 // Exact table literal outside menu; arbitrary copied/user text must not match.
 n=count;u(sp)=0x4b4efc;u(sp+4)=p(1092);u(sp+8)=1092;SafetyHookContext direct{};direct.esp=sp;capture(direct);test(count==n+1);
 n=count;std::strcpy(ptr(0x813000),tab[1092]);u(sp+4)=0x813000;capture(direct);test(count==n);
 // Canonical widget with an exact stock-table source and one full copied row.
 u(w)=0x5c18a0;u(w+0x458)=std::strlen(tab[967]);ptr(w+0x4c)[0]=1;
 box(p(967),0x4e1234);n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n+1);
 std::strcpy(ptr(w+0x4e),"Different content");n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n);
 box(p(967),0x4e1234);field_forget_this(dtor);n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n);
 // A source-authenticated course selector takes a native static string, not
 // textTable[129]. Exercise its exact setter / output owner and table index.
 Game::state=0x9;field_reset();tab[129]=ptr(0x720000+129*128);std::strcpy(ptr(p(129)),"PALM BEACH");
 auto stageSetter=[&](unsigned source){SafetyHookContext c{};c.esp=sp;c.esi=w;u(sp)=0x4e7756;u(sp+4)=w;u(sp+8)=fmt;u(sp+12)=9;u(sp+16)=UINT32_MAX;u(sp+20)=source;field_styled_set(c);std::strcpy(ptr(w+0x4e),ptr(source));u(w+0x458)=std::strlen(ptr(source));};
 u(0x635f40)=0x5a42d0;std::strcpy(ptr(0x5a42d0),"PALM BEACH");u(w)=0x5c18a0;
 stageSetter(0x5a42d0);n=count;widgetDraw(w,0x4e7a19,0x48f45a);test(count==n+1&&std::strcmp(frame[n].ko,"팜 비치")==0);
 n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n);
 stageSetter(0x813000);n=count;widgetDraw(w,0x4e7a19,0x48f45a);test(count==n);
 // The original selector may have initialized before the overlay. Its
 // exact parent/slot/index/vtable and original source prove ownership
 // independently of a live setter receipt.
 constexpr unsigned courseParent=0x850000,courseWidget=courseParent+0x38;
 u(courseParent)=0x5cdf3c;u(0x5cdf48)=0x4e7a80;u(0x5c18ac)=0x48f3c0;u(courseWidget)=0x5c18a0;
 strcpy(ptr(courseWidget+0x4e),"PALM BEACH");u(sp)=0x48f45a;u(sp+4)=fmt;u(sp+8)=courseWidget+0x4e;
 u(sp+20)=courseWidget;u(sp+24)=0x4e7a19;SafetyHookContext course{};course.esp=sp;course.ebx=courseParent;course.esi=courseWidget+0x4e;course.edi=0;
 n=count;capture(course);test(count==n+1&&strcmp(frame[n].ko,"팜 비치")==0);
 n=count;u(sp+8)=courseWidget+0x4e;course.ebx++;capture(course);test(count==n);course.ebx--;
 n=count;u(sp+8)=courseWidget+0x4e;u(0x635f40)=0x813000;capture(course);test(count==n);u(0x635f40)=0x5a42d0;

 // Native PC dynamic values must survive translation without a translated
 // printf, slot rewriting of the argument, or matching arbitrary player text.
 tab[836]=ptr(0x720000+836*128);strcpy(ptr(p(836)),"Rank: %d");
 tab[1142]=ptr(0x720000+1142*128);strcpy(ptr(p(1142)),"Signed In: %s");
 Game::state=0x16;u(sp)=0x4a1234;u(sp+4)=p(836);u(sp+8)=17;
 n=count;capture(direct);test(count==n+1&&strcmp(frame[n].ko,"랭크: 17")==0&&u(sp+8)==17);
 Game::state=0x20;u(w)=0x5c18a0;
 // Source-authenticated front-end actual course/stage briefing setter
 // return sites; they tail-draw via the same stock text widget.
 // An existing integrated installation might have a stale or missing row.
 std::stringstream briefing;briefing<<"129\t스테이지\n";
 test(StockMenu::catalog().load(briefing));
 for(unsigned id:{1122u,1123u,897u})test(StockMenu::catalog().entries[id].ko!=nullptr);
 for(unsigned id:{1122u,1123u,897u}){
    tab[id]=ptr(0x720000+id*128);snprintf(ptr(p(id)),128,"Synthetic briefing %u",id);
    u(sp)=id==1122?0x4eada8:0x4eae55;u(sp+4)=w;u(sp+8)=p(id);
    SafetyHookContext set{};set.esp=sp;set.esi=w;field_text_set(set);
    strcpy(ptr(w+0x4e),tab[id]);u(w+0x458)=strlen(tab[id]);
    n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n+1&&frame[n].ko==StockMenu::catalog().entries[id].ko);
    n=count;Game::state=0x10;widgetDraw(w,0x4e1234,0x48f45a);test(count==n);Game::state=0x20;
    field_forget_this(dtor);n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n);
 }
 Game::state=0x9;
 // Exact native type-14 selector text stores its own copy at +0x24.
 // Existing exit-only owners don't cover this general option producer.
 tab[129]=ptr(0x720000+129*128);strcpy(ptr(p(129)),"Synthetic stage");std::stringstream optionCatalog;optionCatalog<<"129\t스테이지\n";
 test(StockMenu::catalog().load(optionCatalog));
 optionResetArmed=true;SafetyHookContext opt{};opt.esp=sp;opt.ecx=w;u(sp)=0x4ec35b;u(sp+4)=p(129);u(sp+8)=48;u(sp+12)=80;u(sp+16)=240;u(sp+20)=UINT32_MAX;
 field_exit_option(opt);u(w)=14;u(w+0x10)=96;u(w+0x14)=240;u(w+0x18)=strlen(tab[129]);strcpy(ptr(w+0x24),tab[129]);
 n=count;optionDraw(w);test(count==n+1&&strcmp(frame[n].ko,"스테이지")==0);
 strcpy(ptr(w+0x24),"Different");n=count;optionDraw(w);test(count==n);
 field_forget_this(dtor);strcpy(ptr(w+0x24),tab[129]);n=count;optionDraw(w);test(count==n);
 Game::state=0x9;u(w)=0x5c18a0;
 strcpy(ptr(0x813000),"Gamer");u(sp+56)=0x813000;box(p(1142),0x4e1234);strcpy(ptr(w+0x4e),"Signed In: Gamer");u(w+0x458)=strlen(tab[1142]);
 n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n+1&&strcmp(frame[n].ko,"로그인: Gamer")==0);
 strcpy(ptr(w+0x4e),"Signed In: Other");n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n);
 strcpy(ptr(0x813000),"bad%name");u(sp+56)=0x813000;box(p(1142),0x4e1234);strcpy(ptr(w+0x4e),"Signed In: bad%name");u(w+0x458)=strlen(tab[1142]);
 n=count;widgetDraw(w,0x4e1234,0x48f45a);test(count==n);
 // Post-Time-Attack score-upload modal is LIVEUPDATE (0x21).
 // The exact visible singleton, both source labels, and native parent
 // callback distinguish it from arbitrary dialogs.
 tab[968]=ptr(0x720000+968*128);strcpy(ptr(p(968)),"Synthetic online upload question");
 tab[969]=ptr(0x720000+969*128);strcpy(ptr(p(969)),"Synthetic ranking header");
 std::stringstream scoreCatalog;scoreCatalog<<"968\t온라인 순위표에 올릴까요?\n969\t랭킹 업데이트\n497\t예\n498\t아니오\n";test(StockMenu::catalog().load(scoreCatalog));
 constexpr unsigned score=0x836d30,body=score+0x4d4,header=score+0x48;
 u(0x836d14)=0;ptr(score+0x34)[0]=1;u(0x5c18ac)=0x48f3c0;u(body)=u(header)=0x5c18a0;
 strcpy(ptr(body+0x4e),tab[968]);strcpy(ptr(header+0x4e),tab[969]);
 u(body+0x460)=40;u(body+0x468)=360;u(body+0x484)=16;
 Game::state=0x21;n=count;widgetDraw(body,0x48c931,0x48f45a);test(count==n+1);
 strcpy(ptr(scratch),"Synthetic online");strcpy(ptr(scratch+128),"upload question");ptr(scratch)[256]=0;
 n=count;widgetDraw(body,0x48c931,0x48f191,0);test(count==n+1&&strcmp(frame[n].ko,"고스트 차량과 점수 데이터를")==0);
 n=count;widgetDraw(body,0x48c931,0x48f191,1);test(count==n+1&&strcmp(frame[n].ko,"온라인 순위표에 올릴까요?")==0);
 ptr(score+0x34)[0]=0;n=count;widgetDraw(body,0x48c931,0x48f45a);test(count==n);
 n=count;u(sp+4)=p(969);capture(direct);test(count==n);
 ptr(score+0x34)[0]=1;u(sp)=0x4563cb;u(sp+4)=fmt;u(sp+8)=p(968);u(sp+12)=968;
 n=count;capture(direct);test(count==n);
 render();
 std::printf("field fixture: %u assertions, %u accepted, %u drawn; stock/table/format/ownership negative gates\n",checks,submitted,ImGui::dl.count);
}
