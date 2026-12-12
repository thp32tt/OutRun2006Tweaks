#include "../src/vr/game/external_car_kn5_acd.hpp"
#include <cassert>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
using Bytes=std::vector<std::uint8_t>;

static void Word(Bytes& data,std::uint32_t n) {
    for(unsigned i=0;i<4u;++i)data.push_back(static_cast<std::uint8_t>(n>>(i*8u)));
}
static void Member(Bytes& data,std::string_view name,std::string_view text) {
    constexpr std::string_view golden="227-13-132-1-246-59-74-119";
    Word(data,static_cast<std::uint32_t>(name.size()));
    data.insert(data.end(),name.begin(),name.end());
    Word(data,static_cast<std::uint32_t>(text.size()));
    for(std::size_t i=0;i<text.size();++i)
        Word(data,static_cast<std::uint8_t>(text[i]+golden[i%golden.size()]));
}
int main() {
    Bytes sample;
    Member(sample,"ANALOG_INSTRUMENTS.INI","[SPEED_INDICATOR]\nSTEP=1\n");
    Member(sample,"gauge.lut","0|0\n200|235\n");
    Member(sample,"../ignored.ini","nothing read outside");
    Member(sample,"tyres.ini","unrelated physics");
    Member(sample,"digital_instruments.ini"," \t\r\n");
    Member(sample,"suspension.lut",std::string_view("\x01",1));
    std::map<std::string,std::string> files;
    std::string error;
    auto read=[&](const Bytes& b,std::string_view folder="ARF_CRV"){
        return ReadKn5Acd(b.data(),b.size(),folder,files,error);
    };
    assert(read(sample));
    assert(error.empty()&&files.size()==2&&files.at("gauge.lut")=="0|0\n200|235\n" &&
           files.at("analog_instruments.ini")=="[SPEED_INDICATOR]\nSTEP=1\n");
    Bytes prefixed;
    Word(prefixed,static_cast<std::uint32_t>(-1111));Word(prefixed,0);
    prefixed.insert(prefixed.end(),sample.begin(),sample.end());
    assert(read(prefixed));
    assert(!read(sample,"other_directory")&&files.size()==2);
    assert(!read(sample,"bad/path"));
    for(std::size_t chop=1;chop<20u;++chop){
        auto bad=sample;bad.resize(bad.size()-chop);
        assert(!read(bad));
    }
    Bytes twice=sample;
    Member(twice,"Analog_Instruments.ini","[duplicate]\n");
    assert(!read(twice)&&error=="KN5_ACD_DUPLICATE");
    Bytes noAnalog;
    Member(noAnalog,"gauge.lut","0|0\n");
    assert(!read(noAnalog)&&error=="KN5_ACD_NO_ANALOG");
    Bytes tooBig;
    Member(tooBig,"analog_instruments.ini",std::string(65537u,'A'));
    assert(!read(tooBig)&&error=="KN5_ACD_MEMBER_SIZE");
    std::cout<<"KN5 packed standard instrument fixture passed\n";
}
