#pragma once
#include <array>
#include <cstdint>
#include <string_view>
namespace KoDesktop::MenuCopies {
// No string -> ID dictionary; entries exist ONLY for a witnessed object's
// lifetime. Collision/eviction reduces coverage; it cannot transfer authority.
enum class Button: unsigned char { None, Left960, RightDEC, MissionFirst, MissionSecond, ScoreA, ScoreB, ScoreC, ScoreD, ScoreE };
struct Producer {std::uintptr_t returnRva;unsigned id;Button role;};
inline constexpr Producer producers[]={
    {0xc75e2, 528, Button::RightDEC},
    {0xdcd3f, 528, Button::RightDEC},
    {0xde833, 528, Button::RightDEC},
    {0xeb247, 528, Button::RightDEC},
    {0xeb3bd, 528, Button::RightDEC},
    {0xeb672, 528, Button::RightDEC},
    {0xeb9a4, 528, Button::RightDEC},
    {0xebac3, 528, Button::RightDEC},
    {0xebe24, 528, Button::RightDEC},
    {0xd6056, 661, Button::RightDEC},
    {0xd7ef0, 661, Button::RightDEC},
    {0xd606b, 662, Button::Left960},
    {0xd7669, 662, Button::Left960},
    {0xd78b5, 662, Button::Left960},
    {0xd7a7f, 662, Button::Left960},
    {0xd7f05, 662, Button::Left960},
    {0xe3d11, 665, Button::RightDEC},
    {0xe4e9d, 665, Button::RightDEC}
};
inline constexpr unsigned assignedId(std::uintptr_t ret,Button role){
    for(auto q:producers)if(q.returnRva==ret&&q.role==role)return q.id;
    return 0;
}

constexpr bool rewardPhase(int mode,int localMode,bool gameplay){
    return !gameplay&&mode==0x24&&localMode==2;
}
inline constexpr unsigned rewardFirst[]={947,949,951,953,955,957,959,960,962};
inline constexpr unsigned rewardSecond[]={948,950,952,954,956,958,0,961,0};
constexpr unsigned rewardId(int index,Button role){
    if(index<0||index>=9)return 0;
    return role==Button::MissionFirst?rewardFirst[index]:
           role==Button::MissionSecond?rewardSecond[index]:0;
}
constexpr Button styledRole(std::uintptr_t ret){
    return ret==0x8d2e6?Button::Left960:ret==0x8d365?Button::RightDEC:Button::None;
}
constexpr unsigned styledId(std::uintptr_t ret){return ret==0x8d2e6?498:ret==0x8d365?497:0;}
struct ScoreWrite {std::uintptr_t ret,resolver,imm;Button role;};
inline constexpr ScoreWrite scoreWrites[]={
    {0xcb749,0xcb737,0xcb732,Button::ScoreA},
    {0xcd4a3,0xcd491,0xcd48c,Button::ScoreA},
    {0xcf1bc,0xcf1aa,0xcf1a5,Button::ScoreB},
    {0xd0b6f,0xd0b5d,0xd0b58,Button::ScoreC},
    {0xd2e76,0xd2e64,0xd2e5f,Button::ScoreD},
    {0xda762,0xda750,0xda74b,Button::ScoreE},
    {0xdb8ab,0xdb899,0xdb894,Button::ScoreB}
};
struct ScoreDraw {std::uintptr_t ret,offset;Button role;};
inline constexpr ScoreDraw scoreDraws[]={
    {0xcc3ad,0x271e4,Button::ScoreA},{0xce3cd,0x27144,Button::ScoreB},
    {0xcfb2d,0x27288,Button::ScoreC},{0xd1c6d,0x273c8,Button::ScoreD},
    {0xd944d,0x271e8,Button::ScoreE}
};
constexpr Button scoreWriteRole(std::uintptr_t ret){
    for(auto v:scoreWrites)if(v.ret==ret)return v.role;
    return Button::None;
}
constexpr Button scoreDrawRole(std::uintptr_t ret){
    for(auto v:scoreDraws)if(v.ret==ret)return v.role;
    return Button::None;
}
struct Lines {std::array<std::string_view,3> rows{};unsigned count=0;};
inline std::string_view rightTrim(std::string_view s){
    while(!s.empty()&&s.back()==' ')s.remove_suffix(1);
    return s;
}
inline bool splitLines(std::string_view text,Lines& out){
    out={};
    for(;;){
        const auto n=text.find('\n');
        const auto line=rightTrim(text.substr(0,n));
        if(line.empty()||line.find_first_of("\r\t%")!=line.npos||out.count>=out.rows.size())return false;
        out.rows[out.count++]=line;
        if(n==text.npos)return true;
        text.remove_prefix(n+1);
    }
}
// Only exact source-backed full line sets, not a dictionary of substrings.
// Never collapse a stock row, add an extra row, or use stale scratch slots.
inline bool wrappedLines(std::string_view native,std::string_view translated,
                         const std::array<std::string_view,16>& observed,Lines& output){
    Lines n,t;
    if(!splitLines(native,n)||!splitLines(translated,t)||n.count!=t.count)return false;
    for(unsigned i=0;i<observed.size();++i){
        if(i<n.count){if(rightTrim(observed[i])!=n.rows[i])return false;}
        else if(!observed[i].empty())return false;
    }
    output=t;return true;
}
struct Entry {
    std::uintptr_t object=0, source=0;
    unsigned id=0;
    Button role=Button::None;
    bool exposed=false;
};
template<unsigned Count=256> struct Book {
    std::array<Entry,Count> slots{};
    Entry& at(std::uintptr_t obj){return slots[(obj>>4)%Count];}
    void born(std::uintptr_t o){if(o)at(o)=Entry{o};}
    void dead(std::uintptr_t o){if(o&&at(o).object==o)at(o)={};}
    void invalidate(std::uintptr_t o){
        if(o&&at(o).object==o){auto& e=at(o);e.source=0;e.id=0;e.role=Button::None;}
    }
    void escape(std::uintptr_t o){invalidate(o);if(o&&at(o).object==o)at(o).exposed=true;}
    void assign(std::uintptr_t o,Button b,unsigned id,std::uintptr_t src){
        invalidate(o);
        if(!o||!src||b==Button::None||at(o).object!=o||at(o).exposed)return;
        auto& e=at(o);e.role=b;e.id=id;e.source=src;
    }
    Entry get(std::uintptr_t o,Button b){
        if(!o||b==Button::None)return {};
        auto e=at(o);return (e.object==o&&!e.exposed&&e.source&&e.role==b)?e:Entry{};
    }
};
}
