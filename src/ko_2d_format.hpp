#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <string_view>
namespace Ko2DFormat {
struct Entry { unsigned id;std::uint32_t fingerprint;unsigned bytes;char kind;const char* ko;};
inline constexpr Entry entries[]{
    {652,0x8c9fe1acu,21,'s',"계속하려면 %s을(를) 누르십시오."},
    {653,0xd3a19aaeu,36,'s',"%s님이 친구 요청을 수락했습니다."},
    {654,0x899f777bu,36,'s',"%s님이 친구 요청을 거절했습니다."},
    {655,0xe6826a3du,26,'s',"%s님의 초대를 수락하시겠습니까?"},
    {658,0x430f47edu,89,'s',"%s님의 게임에 참가하시겠습니까? 참가하면 현재 진행 상황이 모두 사라집니다."},
    {659,0x9dd6793fu,123,'s',"%s 플레이 초대를 받았습니다. 현재 게임이 종료되고 저장하지 않은 진행 상황이 모두 사라집니다. 게임 초대를 수락하시겠습니까?"},
    {832,0x7647c6b1u,34,'s',"%s님과 친구가 되시겠습니까?"},
    {833,0x5e7bf350u,51,'s',"%s님의 멀티플레이 세션에 참가하시겠습니까?"},
    {835,0xd466dc04u,17,'d',"총 플레이어: %d"},
    {836,0xf33a6decu,8,'d',"랭크: %d"},
    {938,0xc6c63685u,58,'d',"계정 이름은 최소 %d자 이상이어야 합니다."},
    {941,0xce5166b3u,62,'d',"계정 비밀번호는 최소 %d자 이상이어야 합니다."},
    {943,0x0d2ee0d6u,58,'d',"온라인 계정 이름을 입력하십시오(최소 %d자)."},
    {944,0xf20608e4u,68,'d',"온라인 계정 비밀번호를 입력하십시오(최소 %d자)."},
    {973,0xfd0f1101u,22,'s',"%s님에 대한 피드백을 남기시겠습니까?"},
    {1056,0xada5b155u,34,'s',"%s의 암호를 입력하십시오."},
    {1057,0x8edd7a65u,42,'s',"%s에 입력한 암호가 올바르지 않습니다."},
    {1068,0x913c4efcu,61,'s',"%s님의 친구 요청을 차단하시겠습니까?"},
    {1118,0xb340acb0u,46,'s',"%s님에게 부정적인 피드백을 남기시겠습니까?"},
    {1125,0x6196d0c2u,64,'s',"친구 목록에서 %s님을 삭제하시겠습니까?"},
    {1132,0x4b02146cu,75,'s',"온라인 계정 목록에서 %s 계정을 삭제하시겠습니까?"},
    {1142,0xb48949f6u,13,'s',"로그인: %s"},
    {1184,0x72472622u,9,'d',"버튼 %d"},
    {1189,0x0e7dede9u,87,'s',"이 동작에 할당할 축을 움직이십시오. 현재 할당 예정: %s"},
};
inline const Entry* find(const char*const* t,const char* p) noexcept {
    if(!t||!p)return nullptr;
    const Entry* hit=nullptr;
    for(unsigned i=0;i<1355;++i)if(t[i]==p){
        const Entry* current=nullptr;for(const auto& e:entries)if(e.id==i){current=&e;break;}
        if(!current||(hit&&(hit->fingerprint!=current->fingerprint||std::strcmp(hit->ko,current->ko))))return nullptr;
        hit=current;
    }
    return hit;
}
inline bool authentic(const Entry& e,std::string_view s) noexcept {
    if(s.size()!=e.bytes)return false;
    std::uint32_t h=2166136261u;unsigned conversions=0;
    for(size_t i=0;i<s.size();++i){
        const auto c=static_cast<unsigned char>(s[i]);if(c<32||c>=127)return false;
        if(c=='%'&&(i+1>=s.size()||s[i+1]!=e.kind||++conversions!=1))return false;
        h=(h^c)*16777619u;
    }
    return conversions==1&&h==e.fingerprint;
}
inline bool ascii_arg(std::string_view a) noexcept {
    if(a.empty()||a.size()>96)return false;
    for(unsigned char c:a)if(c<32||c>=127||c=='%')return false;return true;
}
inline bool number(std::uint32_t raw,std::array<char,16>& out) noexcept {
    std::int32_t value{};std::memcpy(&value,&raw,4);
    auto r=std::to_chars(out.data(),out.data()+out.size()-1,value);
    if(r.ec!=std::errc{})return false;*r.ptr=0;return true;
}
template<std::size_t N> inline bool compose(std::string_view fmt,char kind,std::string_view arg,std::array<char,N>& out) noexcept {
    if(!ascii_arg(arg))return false;
    if(kind=='d'){std::int32_t v=0;const auto r=std::from_chars(arg.data(),arg.data()+arg.size(),v);if(r.ec!=std::errc{}||r.ptr!=arg.data()+arg.size())return false;}
    else if(kind!='s')return false;
    unsigned n=0,found=0;
    for(size_t i=0;i<fmt.size();++i){
        if(fmt[i]=='%'){
            if(++found!=1||i+1>=fmt.size()||fmt[++i]!=kind||arg.size()>N-1-n)return false;
            std::memcpy(out.data()+n,arg.data(),arg.size());n+=unsigned(arg.size());
        }else{if(n>=N-1)return false;out[n++]=fmt[i];}
    }
    out[n]=0;return found==1&&n;
}
}
