#pragma once
#include <array>
#include <string_view>
#include <cstdint>
#include <cmath>
namespace KoWrap {
struct Entry {unsigned id;std::uint32_t check;unsigned bytes,n;std::array<const char*,3> lines;};
inline constexpr Entry entries[]{
 {909,0x0271f8d5u,55,2,{"교통 미션을 완수해","클라리사의 마음을 사로잡으세요!",nullptr}},
 {910,0xbd808a6fu,57,2,{"기술 미션을 완수해","제니퍼의 마음을 사로잡으세요!",nullptr}},
 {911,0x36dd1218u,52,2,{"퍼즐 미션을 완수해","홀리의 마음을 사로잡으세요!",nullptr}},
 {912,0x36dd1218u,52,2,{"퍼즐 미션을 완수해","홀리의 마음을 사로잡으세요!",nullptr}},
 {954,0x3785e17au,49,2,{"레이스 미션 통과!","모두 완벽하게 해낼 수 있을까요?",nullptr}},
 {962,0xcd083e01u,33,3,{"축하합니다!","코스트 투 코스트","챔피언입니다!"}}
};
inline constexpr const Entry* by_id(unsigned id) noexcept {
 for(auto& e:entries) if(e.id==id)return &e;return nullptr;
}
inline bool matches(const Entry& e,std::string_view source) noexcept {
 if(source.size()!=e.bytes)return false;
 std::uint32_t h=2166136261u;unsigned lines=1;
 for(unsigned char c:source){if(c=='\n')++lines;else if(c<32||c>=127||c=='%')return false;h=(h^c)*16777619u;}
 return lines==e.n && h==e.check;
}
// Preserve native ID identity. Only the two proven equal Holly entries may alias.
// Never fall through to content matching for non-native/stack/copied format strings.
inline const Entry* find(const char* const* t,const char* key) noexcept {
 if(!t||!key)return nullptr;
 const Entry* hit=nullptr;for(auto& e:entries)if(t[e.id]==key){hit=&e;break;}if(!hit)return nullptr;
 for(unsigned i=0;i<1356;++i)if(t[i]==key&&i!=hit->id)
   if(!((i==911||i==912)&&(hit->id==911||hit->id==912)))return nullptr;
 return hit;
}
struct Line{const char* text{};float x{},y{};};
struct Layout{std::array<Line,3> lines{};unsigned n{};};
template<class Measure>
bool layout(const Entry& e,float anchorX,float topY,float size,unsigned flags,float sw,float sh,
            Measure measure,Layout& out) {
 out={};
 if(!(size>0 && sw>0 && sh>0) || (flags!=1&&flags!=2&&flags!=4))return false;
 Layout v;
 for(unsigned j=0;j<e.n;++j){
   const auto d=measure(e.lines[j]);const float x=anchorX-((flags==4)?d.x/2.f:(flags==2)?d.x:0.f);
   const float y=topY+size*j;
   if(!(d.x>0 && d.y>0 && x>=0 && y>=0 && x+d.x<=sw && y+d.y<=sh))return false;
   v.lines[j]={e.lines[j],x,y};++v.n;
 }
 out=v;return true;
}
inline void blank_shape(char* out,std::string_view source) noexcept{
 for(std::size_t i=0;i<source.size();++i)out[i]=(source[i]=='\n'?'\n':' ');
 out[source.size()]='\0';
}
}
