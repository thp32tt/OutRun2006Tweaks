#include <cassert>
#include <cstdlib>
#include <iostream>
#include <string>
#include <array>
#include "ko_2d_wrap.hpp"
struct D{float x,y;};
int main(){
 std::array<const char*,1356> t{};std::string src;int n=0;
 for(auto& e:KoWrap::entries){assert(std::getline(std::cin,src)); for(char& c:src) if(c=='|')c='\n';
 auto* p=src.c_str();t.fill(nullptr);t[e.id]=p;assert(KoWrap::find(t.data(),p)==&e);assert(KoWrap::matches(e,src));
 auto changed=src;changed[0]='%';assert(!KoWrap::matches(e,changed));changed=src;changed[0]='?';assert(!KoWrap::matches(e,changed));
 std::string copy=src;assert(!KoWrap::find(t.data(),copy.c_str()));
 t[33]=p;assert(!KoWrap::find(t.data(),p));t[33]=nullptr;
 if(e.id==911||e.id==912){t[911]=t[912]=p;assert(KoWrap::find(t.data(),p));}
 auto measure=[](const char*x){return D{float(std::char_traits<char>::length(x)),20};};
 for(auto f:{1,2,4}){KoWrap::Layout v;assert(KoWrap::layout(e,500,80,20,f,1280,720,measure,v)&&v.n==e.n);
 for(unsigned j=0;j<v.n;++j){float width=measure(v.lines[j].text).x;assert(v.lines[j].y==80+20*j);
 assert(v.lines[j].x==500.f-(f==4?width*.5f:f==2?width:0.f));}}
 KoWrap::Layout v;assert(!KoWrap::layout(e,80,710,20,1,1280,720,measure,v)&&v.n==0);
 std::array<char,128> b{};KoWrap::blank_shape(b.data(),src);for(size_t i=0;i<src.size();++i) assert(b[i]==(src[i]=='\n'?'\n':' '));assert(!b[src.size()]);++n;
 } assert(n==6);std::cout<<"six source fingerprints, three alignments, bounds, safe aliases, copied-pointer rejection, blank/newline preservation PASS\n";
}