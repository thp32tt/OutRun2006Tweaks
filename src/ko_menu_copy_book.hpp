#pragma once
#include <array>
#include <cstdint>
namespace KoDesktop::MenuCopies {
// No string -> ID dictionary; entries exist ONLY for a witnessed object's
// lifetime. Collision/eviction reduces coverage; it cannot transfer authority.
enum class Button: unsigned char { None, Left960, RightDEC };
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
