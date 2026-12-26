#include "../src/ko_desktop_literals.hpp"
#include "../src/ko_ac_menu_route.hpp"
#include <cassert>
#include <string>
int main(){
 using namespace KoDesktop;
 for(int state=-1;state<=0x25;++state){
  assert(!AcMenu::accepts(true,state,false));
  assert(!AcMenu::accepts(false,state,true));
  assert(AcMenu::accepts(false,state,false)==(state==4||state==9||state==10||state==32));
 }
 for(size_t i=0;i<std::size(rows);++i) {
    assert(rows[i].id<1355 && (i==0 || rows[i-1].id<rows[i].id));
    assert(rows[i].text[0] && !strchr(rows[i].text,'%'));
 }
 std::array<const char*,1356> table{};char a[]="Screen Position",copy[]="Screen Position";
 table[0]=a;assert(lookup(table.data(),a)->id==0);assert(!lookup(table.data(),copy));
 table[1]=a;assert(!lookup(table.data(),a));table[1]=nullptr;
 table[1355]=a;assert(!lookup(table.data(),a));assert(!lookup(nullptr,a));assert(!lookup(table.data(),nullptr));
 std::array<char,240> buf{};
 assert(mask("First\nSecond",buf) && std::string(buf.data())=="     \n      ");
 assert(mask(std::string(239,'x').c_str(),buf));assert(!mask(std::string(240,'x').c_str(),buf));
 assert(!mask("%s",buf) && !mask("%n",buf) && !mask("100%%",buf) && !mask("\x1b",buf));
 assert(!mask("\x80",buf) && !mask("",buf) && !mask(nullptr,buf));
}
