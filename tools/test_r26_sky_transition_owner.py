#!/usr/bin/env python3
"""Exercise 4521C0's real production probe + lifetime around a synchronous draw.

Synthetic records, not an optical or GPU acceptance test. The active R26+HUD
build must not alpha-switch the selected source during a course transition.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
source = (root / "src/hooks_graphics.cpp").read_text(encoding="utf-8")
first = source.index("class ScopedQuestSkyTransitionProbe final")
last = source.index("static void __cdecl RaceSkyObjectQueueDest", first)
owner = source[first:last]
call = source[source.index("static void __cdecl RaceSkyDisplayDest", last):]
assert (call.index("ScopedQuestSkyTransitionProbe transitionProbe(work)") <
        call.index("ScopedQuestTransitionSkySingleLayer transitionSingleLayer(work)") <
        call.index("RaceSkyDisplayHook.ccall<void>(work)"))
assert "add_compile_definitions(OUTRUN_VR_R26_HUD_COMPARE=1)" in (root / "CMakeLists.txt").read_text()
stubs = r"""
#include "src/vr/game/quest_cockpit_v2_sky_transition.hpp"
#include "src/vr/game/field_sky_budget.hpp"
#include "src/vr/game/field_start_evidence.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
enum : unsigned { STATE_START=13, STATE_WARP=14, STATE_RESTART=15,
    STATE_GAME=16, STATE_GOAL=19, STATE_TIMEUP=20, STATE_LINK_TIMEUP=21 };
namespace Settings {
    bool VREnabled=true, VRStereo=true, VRQuestCockpitV2Enabled=true;
    bool VRQuestCockpitV2SkyProbe=false;
}
namespace Game {
    unsigned phase=0;
    unsigned* current_mode=&phase;
    struct Cam { int cam_mode_34A; };
    Cam* camera() { return nullptr; }
}
namespace QuestCockpitGlassLive {
    bool writable=true;
    bool Memory(const void*,size_t bytes,bool write=false) {
        return bytes==0x120u && (!write || writable);
    }
}
namespace spdlog { template<class... T> void info(const char*,T...) {} }
std::uint64_t GetTickCount64() { static std::uint64_t tick=0; return tick+=1100; }
namespace OutRunVR::FieldSky {
    unsigned sources=0,plans=0;
    bool enabled=true;
    bool Enabled(){return enabled;}
    template<class... T> void Write(const char* fmt,T...) {
        if (std::strstr(fmt,"sky_source ")) ++sources;
        else if (std::strstr(fmt,"sky_plan ")) ++plans;
        else assert(false);
    }
}
"""
tests = r"""
using Bytes = std::array<std::uint8_t,0x120>;
template<class T> void put(Bytes& b,unsigned offset,T value) {
    static_assert(sizeof(T)==4);
    std::memcpy(b.data()+offset,&value,sizeof(value));
}
void fill(Bytes& b,unsigned at,unsigned slots,float alpha) {
    for (unsigned j=0;j<3;++j)
        put(b,at+4*j,(slots & (1u<<j)) ? (100u+at+j) : 0xffffffffu);
    put(b,at+0x30,alpha); put(b,at+0x34,1.f-alpha);
    put(b,at+0x38,0x841u+at); put(b,at+0x3c,0x321u+at);
}
int main() {
    unsigned badStart=0,badElsewhere=0,badRestore=0,total=0;
    // All three object slots, including complementary A slots and a shared
    // flag, crossed alphas and alternating which side wins at the midpoint.
    for (unsigned state=0;state<=0x24;++state)
    for (unsigned in=0;in<8;++in)
    for (unsigned out=0;out<8;++out)
    for (float a : {0.49f,0.51f,0.49f,0.51f,0.50f,0.25f,0.75f}) {
        Game::phase=state;
        Bytes b{}; fill(b,0,in,a); fill(b,0x90,out,1.f-a);
        const auto original=b;
        auto expected=original;
        // START may only clear outgoing flags that are fully covered.
        if (state==STATE_START) {
            if ((out&3u) && !(out&3u&~in)) put(expected,0xc8,0u);
            if (out&in&4u) put(expected,0xcc,0u);
        }
        {
            ScopedQuestSkyTransitionProbe probe(b.data());
            assert(b==original);
            ScopedQuestTransitionSkySingleLayer scope(b.data());
            if (b!=expected) ++(state==STATE_START ? badStart : badElsewhere);
        }
        if (b!=original) ++badRestore;
        ++total;
    }
    using namespace OutRunVR::FieldSky;
    assert(sources==240 && plans==240);
    // Disable diagnostics; guards must not turn into hidden render switches.
    enabled=false;
    Game::phase=STATE_START;
    Bytes b{}; fill(b,0,7,0.49f); fill(b,0x90,7,0.51f);
    const auto original=b;
    for (bool* gate : {&Settings::VREnabled, &Settings::VRStereo,
                       &Settings::VRQuestCockpitV2Enabled, &QuestCockpitGlassLive::writable}) {
        *gate=false;
        { ScopedQuestTransitionSkySingleLayer scope(b.data()); assert(b==original); }
        *gate=true;
    }
    for (float a : {0.10f,std::numeric_limits<float>::quiet_NaN()}) {
        Bytes invalid=original;
        put(invalid,0x30,a); put(invalid,0x34,a);
        auto keep=invalid;
        ScopedQuestTransitionSkySingleLayer scope(invalid.data());
        assert(invalid==keep);
    }
    auto covered=original; put(covered,0xc8,0u); put(covered,0xcc,0u);
    { ScopedQuestTransitionSkySingleLayer scope(b.data()); if (b!=covered) ++badStart; }
    assert(b==original);
    std::printf("R26+HUD 4521C0: %u matrix cases + field-off check, "
        "wrong START=%u, non-START mutations=%u, failed restores=%u, "
        "bounded source/plan samples=%u/%u\n",total,badStart,badElsewhere,
        badRestore,sources,plans);
    return badStart || badElsewhere || badRestore;
}
"""
with tempfile.TemporaryDirectory() as temp:
    cpp, exe = Path(temp) / "owner.cpp", Path(temp) / "owner"
    cpp.write_text(stubs+owner+tests, encoding="utf-8")
    subprocess.run([os.environ.get("CXX","c++"), "-std=c++17", "-O2", "-Wall",
                    "-Wextra", "-Werror", "-pedantic", "-DOUTRUN_VR_R26_HUD_COMPARE=1",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
