#include "../src/vr/game/ac_diagnostic_policy.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace OutRunVR::AcDebug::Policy;
int main() {
    Budget budget;
    assert(budget.Admit(1,0));
    assert(!budget.Admit(1,1));
    assert(budget.Admit(2,1));
    // Pending and published can alternate once per frame. No log storm.
    for (unsigned i=2;i<10000;++i) {
        assert(!budget.Admit(1,i));
        assert(!budget.Admit(2,i));
    }
    assert(budget.Admit(1,10000));
    assert(!budget.Admit(2,10000));
    assert(budget.Admit(2,10001));
    Budget pressure;
    unsigned received=0;
    for (unsigned i=1;i<1000000;++i) received+=pressure.Admit(i,i/10000);
    assert(received==Budget::Burst);
    assert(pressure.Admit(9999,1000));
    for (unsigned i=0;i<10000;++i) pressure.Admit(i,2000ULL+i*10000ULL);
    assert(pressure.written==Budget::Limit);
    Budget separate;
    assert(separate.Admit(1,0)); // device errors are independent of draw budget
    char out[97]{};
    assert(!std::strcmp(Leaf(out,L"car_22-A"),"car_22-A"));
    assert(!std::strcmp(Leaf(out,L"Red. 01"),"INVALID")); // other fields stay strict
    assert(!std::strcmp(Leaf(out,L"Red. 01",true),"Red.+01"));
    assert(!std::strcmp(Leaf(out,L"01 - red",true),"01+-+red"));
    assert(!std::strcmp(Leaf(out,L"a.b",true),"a.b"));
    assert(!std::strcmp(Leaf(out,L"",true),"NONE"));
    const wchar_t* badSkins[]={L"../red",L"red\\blue",L"private:secret",L"red\nslot=3",
        L"red+white",L".red",L"red.",L" red",L"red ",L"bad\tname",L"red=1"};
    for(const auto* skin:badSkins)assert(!std::strcmp(Leaf(out,skin,true),"INVALID"));
    assert(!std::strcmp(Leaf(out,L"I:\\Users\\secret"),"INVALID"));
    assert(!std::strcmp(Leaf(out,L"bad\nrow"),"INVALID"));
    assert(!std::strcmp(Leaf(out,L""),"NONE"));
    wchar_t longName[98]{};
    for (int i=0;i<97;++i) longName[i]=L'x';
    assert(!std::strcmp(Leaf(out,longName),"INVALID"));
    assert(!std::strcmp(Leaf(out,longName,true),"INVALID"));
    longName[96]=0;
    assert(std::strlen(Leaf(out,longName))==96);
    longName[94]=L' ';
    assert(std::strlen(Leaf(out,longName,true))==96 && out[94]=='+');
    assert(!std::strcmp(Token(out,"GOOD-01.4"),"GOOD-01.4"));
    assert(!std::strcmp(Token(out,"bad\r\nevent=begin"),"bad__event_begin"));
    assert(!std::strcmp(Token(out,nullptr),"NONE"));
    assert(!std::strcmp(Token(out,"C:\\a\\private"),"REDACTED"));
    assert(!std::strcmp(Token(out,"KN5_VISUAL_UNSUPPORTED_DDS: C:\\private\\image.dds"),"KN5_VISUAL_UNSUPPORTED_DDS"));
    assert(!std::strcmp(Token(out,"KN5_VISUAL_UNSUPPORTED_PNG: private.png"),"KN5_VISUAL_UNSUPPORTED_PNG"));
    assert(!std::strcmp(Token(out,"KN5_X/secret: private.png"),"REDACTED"));
    assert(!std::strcmp(Token(out,"KN5_SECRET: secret"),"REDACTED"));
    std::puts("AC_DIAG_POLICY_PASS rate, cap, independent channels, leaf sanitization");
}
