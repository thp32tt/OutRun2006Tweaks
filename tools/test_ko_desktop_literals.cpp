#include "../src/ko_desktop_literals.hpp"
#include "../src/ko_single_format.hpp"
#include "../src/ko_runtime_hud_policy.hpp"
#include <limits>
#include "../src/ko_dnf_call.hpp"
#include "../src/ko_menu_copy_book.hpp"
#include "../src/ko_vr_theater_route.hpp"
#include "../src/ko_ac_menu_route.hpp"
#include <cassert>
#include <string>
int main(){
 using namespace KoDesktop;
 constexpr auto L=MenuCopies::Button::Left960,R=MenuCopies::Button::RightDEC;
 static_assert(std::size(MenuCopies::producers)==18);
 for(const auto& p:MenuCopies::producers){
   assert(MenuCopies::assignedId(p.returnRva,p.role)==p.id);
   assert(!MenuCopies::assignedId(p.returnRva,p.role==L?R:L));
   assert(!MenuCopies::assignedId(p.returnRva+1,p.role));
 }
 MenuCopies::Book<2> mb; constexpr uintptr_t aobj=0x1100;
 assert(!mb.get(aobj,L).source);mb.assign(aobj,L,528,42);assert(!mb.get(aobj,L).source);
 mb.born(aobj);mb.assign(aobj,L,528,42);assert(mb.get(aobj,L).id==528 && !mb.get(aobj,R).source);
 mb.invalidate(aobj);assert(!mb.get(aobj,L).source); // free text, even identical bytes, has no source
 mb.assign(aobj,L,528,42);mb.escape(aobj);mb.assign(aobj,L,528,42);assert(!mb.get(aobj,L).source);
 mb.dead(aobj);mb.born(aobj);assert(!mb.get(aobj,L).source); // recycled address
 mb.assign(aobj,R,528,42);mb.born(aobj+32);assert(!mb.get(aobj,R).source); // bounded collision
 Dnf::CallSlot one{};assert(!one.take(0));
 one.enter(0x1000);assert(!one.take(0x1004));
 assert(one.take(0x1000));assert(!one.take(0x1000));
 one.enter(0x1000);one.leave();assert(!one.take(0x1000));
 for(int s=-1;s<0x30;++s)assert(Dnf::resultPhase(s)==(s>=0x13&&s<=0x15));
 assert(Dnf::accepts(true,1080)&&!Dnf::accepts(false,1080)&&!Dnf::accepts(true,1079));
 for(int state=-1;state<=0x25;++state){
    assert(!AcMenu::accepts(true,state,false));
    assert(!AcMenu::accepts(false,state,true));
    assert(AcMenu::accepts(false,state,false)==VrTheater::accepts(state,false));
    assert(!VrTheater::accepts(state,true));
    assert(VrTheater::accepts(state,false)==(state==4||state==9||state==10||state==32));
 }
 constexpr auto wide=OutRunVR::UI::BuildMenuContentBounds(3440,1440);
 static_assert(wide.valid() && wide.x>700 && wide.width<2000 && wide.y==0);
 constexpr auto eye=OutRunVR::UI::BuildMenuContentBounds(2496,2688);
 static_assert(eye.valid() && eye.x==0 && eye.y>400 && eye.width==2496);
 static_assert(!OutRunVR::UI::BuildMenuContentBounds(0,0).valid());
 for(int state=-1;state<=0x25;++state){
  assert(HudPolicy::admitsVrRace(state,true)==(state==0x10));
  assert(!HudPolicy::admitsVrRace(state,false));
 }
 for(unsigned id=0;id<1356;++id)
  assert(HudPolicy::admitsHudId(uint16_t(id),16,1.f)==((id>=847&&id<=883)||id==539||id==983||id==1093||id==1094));
 assert(!HudPolicy::admitsHudId(847,25,1.f));
 assert(!HudPolicy::admitsHudId(847,16,std::numeric_limits<float>::infinity()));
 assert(!HudPolicy::compact(935,16,1.f));
 assert(HudPolicy::compact(847,16,1.f));
 HudPolicy::PairGate gate;
 assert(!gate.maySuppress());gate.record(true);assert(!gate.maySuppress());
 gate.begin();gate.end();assert(!gate.maySuppress());
 gate.begin();gate.record(true);gate.record(false);gate.end();assert(!gate.maySuppress());
 gate.begin();gate.record(true);gate.record(true);gate.end();assert(gate.maySuppress());
 gate.begin();gate.record(false);gate.end();assert(!gate.maySuppress());
 gate.begin();gate.record(true);gate.end();gate.reset();assert(!gate.maySuppress());
 assert(HudPolicy::validSource(1920,1080,3440,1440));
 assert(HudPolicy::validSource(2496,2688,1920,1080));
 assert(!HudPolicy::validSource(0,1080,1920,1080));
 unsigned decimal=0,strings=0;
 for(size_t i=0;i<std::size(rows);++i) {
    assert(rows[i].id<1355 && (i==0 || rows[i-1].id<rows[i].id));
    assert(rows[i].text[0]);
    const auto k=formatKind(rows[i].text); assert(k!=FormatKind::Reject);
    decimal+=k==FormatKind::Integer; strings+=k==FormatKind::AsciiText;
 }
 assert(decimal==21 && strings==20);
 assert(std::find_if(std::begin(rows),std::end(rows),[](const Row& r){return r.id==452&&std::string_view(r.text)=="자동";})!=std::end(rows));
 assert(std::find_if(std::begin(rows),std::end(rows),[](const Row& r){return r.id==453&&std::string_view(r.text)=="수동";})!=std::end(rows));
 assert(std::find_if(std::begin(rows),std::end(rows),[](const Row& r){return r.id==1080&&std::string_view(r.text)=="미완주";})!=std::end(rows));
 assert(formatKind("plain")==FormatKind::Literal);
 for(auto s:{"%n","%08d","%ld","%d %s","%%","%1$s","%","%.3s","%i","%p"})assert(formatKind(s)==FormatKind::Reject);
 std::array<char,16> arg{};assert(integerArg((std::numeric_limits<int32_t>::min)(),arg)&&std::string(arg.data())=="-2147483648");
 std::array<char,240> nt{};std::array<char,768> ko{};
 assert(compose("Button %d",FormatKind::Integer,arg.data(),nt));
 assert(compose("버튼 %d",FormatKind::Integer,arg.data(),ko));
 assert(std::string(nt.data())=="Button -2147483648" && std::string(ko.data())=="버튼 -2147483648");
 assert(!compose("Button %s",FormatKind::Integer,arg.data(),nt));
 assert(!compose("Button %d",FormatKind::Integer,"name",nt));
 assert(!compose("Button %d",FormatKind::Integer,"2147483648",nt));
 assert(compose("Press %s to continue",FormatKind::AsciiText,"Enter",nt));
 assert(compose("계속하려면 %s을(를) 누르십시오.",FormatKind::AsciiText,"Enter",ko));
 assert(std::string(nt.data())=="Press Enter to continue" && std::string(ko.data())=="계속하려면 Enter을(를) 누르십시오.");
 assert(!compose("%s",FormatKind::AsciiText,"name%p",nt));
 assert(!compose("%s",FormatKind::AsciiText,"name\n",nt));
 assert(!compose("%s",FormatKind::AsciiText,"한글",nt));
 assert(!compose("%s",FormatKind::AsciiText,std::string(97,'a'),nt));
 std::array<char,3> tiny{}; assert(!compose("a %d",FormatKind::Integer,"10",tiny));
 std::array<const char*,1356> table{};char a[]="Screen Position",copy[]="Screen Position";
 table[0]=a;assert(lookup(table.data(),a)->id==0);assert(!lookup(table.data(),copy));
 table[1]=a;assert(!lookup(table.data(),a));table[1]=nullptr;
 table[1184]=a;assert(!lookup(table.data(),a));table[1184]=nullptr;
 char typed[]="Button %d";table[1184]=typed;assert(lookup(table.data(),typed)->id==1184);
 table[1355]=a;assert(!lookup(table.data(),a));assert(!lookup(nullptr,a));assert(!lookup(table.data(),nullptr));
 std::array<char,240> buf{};
 assert(mask("First\nSecond",buf) && std::string(buf.data())=="     \n      ");
 assert(mask(std::string(239,'x').c_str(),buf));assert(!mask(std::string(240,'x').c_str(),buf));
 assert(!mask("%s",buf) && !mask("%n",buf) && !mask("100%%",buf) && !mask("\x1b",buf));
 assert(!mask("\x80",buf) && !mask("",buf) && !mask(nullptr,buf));
 {
namespace M=KoDesktop::MenuCopies;
 using R=M::Button;
 for(int s=0;s<48;++s){
   assert(M::rewardPhase(s,2,false)==(s==0x24));
   assert(!M::rewardPhase(s,2,true));assert(!M::rewardPhase(s,1,false));
 }
 assert(M::rewardId(0,R::MissionFirst)==947);
 assert(M::rewardId(3,R::MissionSecond)==954);
 assert(M::rewardId(7,R::MissionSecond)==961);
 assert(M::rewardId(8,R::MissionFirst)==962);
 assert(!M::rewardId(8,R::MissionSecond)&&!M::rewardId(6,R::MissionSecond));
 assert(!M::rewardId(-1,R::MissionFirst)&&!M::rewardId(9,R::MissionFirst)&&!M::rewardId(1,R::Left960));
 assert(M::styledId(0x8d2e6)==498 && M::styledRole(0x8d2e6)==R::Left960);
 assert(M::styledId(0x8d365)==497 && M::styledRole(0x8d365)==R::RightDEC);
 assert(!M::styledId(0x8d2e7));
 for(auto p:M::scoreWrites)assert(M::scoreWriteRole(p.ret)==p.role);
 for(auto p:M::scoreDraws)assert(M::scoreDrawRole(p.ret)==p.role);
 assert(M::scoreWriteRole(0xcb749)==M::scoreDrawRole(0xcc3ad));
 assert(M::scoreWriteRole(0xcf1bc)!=M::scoreDrawRole(0xcc3ad));
 assert(M::scoreWriteRole(0xcb74a)==R::None && M::scoreDrawRole(0xcc3ae)==R::None);
 std::array<std::string_view,16> slots{};
 M::Lines ln;slots[0]="First";slots[1]="Second";
 assert(M::wrappedLines("First \nSecond","첫째\n둘째",slots,ln) && ln.count==2 && ln.rows[1]=="둘째");
 slots[2]="Third";assert(!M::wrappedLines("First\nSecond","첫째\n둘째",slots,ln));
 assert(M::wrappedLines("First\nSecond\nThird","첫째\n둘째\n셋째",slots,ln)&&ln.count==3);
 slots[2]={};assert(!M::wrappedLines("First\nSecond","오직 하나",slots,ln));
 assert(!M::wrappedLines("First\nOther","첫째\n둘째",slots,ln));
 slots[1]={};slots[2]="Second";assert(!M::wrappedLines("First\nSecond","첫째\n둘째",slots,ln));
 assert(!M::rewardPhase(0x12,2,false)); // pause not reward

 }

}
