#!/usr/bin/env python3
"""Exercise production game windows and final host receipts through a long race."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
# cmkr regenerates CMakeLists at configure time; the source manifest must
# own the same stamp as the checked-in generated form.
stamp = 'OUTRUN_VR_BUILD_SHA="${OUTRUN_VR_GIT_SHA}"'
for name in ("cmake.toml", "CMakeLists.txt"):
    assert stamp in (root/name).read_text(encoding="utf-8"), f"{name} loses build identity"
host = (root/"vrhost/src/main_r23.cpp").read_text(encoding="utf-8")
marker = "// Whole-race sky receipt."
has_host = marker in host
host_receipt = host[host.index(marker):host.index("R23FieldHostLog() noexcept")] if has_host else ""
code = r'''
#include "src/vr/game/field_start_evidence.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <cstdint>

unsigned long long GetTickCount64() noexcept { return 9; }
struct Host {
    struct Sink : std::ostringstream { bool is_open() const noexcept { return true; } } sink;
#ifdef HAVE_HOST
''' + host_receipt + r'''
#endif
};
int main() {
    OutRunVR::FieldSky::StartEvidence recorder;
    std::string text;
    auto flush=[&](const char* p,std::size_t n){ assert(n<=4096);text.append(p,n); };
    auto tick=[&](unsigned i,unsigned mode,unsigned phase=1) {
        if(mode!=9) recorder.Source(mode,phase,2,3,4,5,6,7);
        if(recorder.Active()) recorder.Published(i+10);
        recorder.Finish(i,i,mode,i+10,i+50,0,0,true,true,false,false,"fixture",flush);
    };
    for(unsigned i=0;i<40;++i) tick(i,9);
    assert(text.empty());
    for(unsigned i=40;i<80;++i) tick(i,13);
    for(unsigned i=80;i<16001;++i) tick(i,16);
    for(unsigned i=16001;i<16017;++i) tick(i,16,3);  // in-GAME crossfade edge
    for(unsigned i=16017;i<16501;++i) tick(i,16);
    for(unsigned i=16501;i<16533;++i) tick(i,14);    // WARP
    for(unsigned i=16533;i<17601;++i) tick(i,16);
    for(unsigned i=17601;i<17620;++i) tick(i,19);    // GOAL
    for(unsigned i=17620;i<17760;++i) tick(i,9);     // return to theater
    const auto has=[&](unsigned epoch,unsigned mode){
        return text.find("sky_start epoch="+std::to_string(epoch)+" mode="+std::to_string(mode)+" ")!=std::string::npos;
    };
    assert(has(40,13) && has(359,16));
    assert(has(16001,16) && has(16004,16) && "lost crossfade after START limit");
    assert(has(16501,14) && has(17601,19) && has(17620,9));
    assert(text.size()<2000000u);

#ifdef HAVE_HOST
    Host h;
    assert(Host::FreshSkyReceipt(true,true,true,true,false,7,7,true));
    assert(!Host::FreshSkyReceipt(true,true,true,true,true,7,7,true));
    assert(!Host::FreshSkyReceipt(true,true,true,true,false,0,7,true));
    assert(!Host::FreshSkyReceipt(true,true,true,true,false,7,8,true));
    assert(!Host::FreshSkyReceipt(true,true,true,true,false,7,7,false));
    assert(!Host::FreshSkyReceipt(true,false,true,true,false,7,7,true));
    h.SkyReceipt(9,false,0,0,0,true,999,12,true,"menu",0,false,false);
    assert(h.sink.str().empty());
    h.SkyReceipt(13,false,0,1,0,true,100,12,true,"start",0,false,false);
    for(unsigned i=2;i<30000;++i)
        h.SkyReceipt(16,true,0,i,0,true,i,12,true,"direct",0,true,false);
    h.SkyReceipt(19,true,0,30001,0,false,48888,12,true,"failed",-2,false,false);
    h.SkyReceipt(19,true,0,30002,0,true,7777,12,true,"goal",0,true,false);
    h.SkyReceipt(9,false,0,30003,0,true,5555,1,true,"menu",0,false,false);
    for(unsigned i=0;i<400;++i)
        h.SkyReceipt(9,false,0,30004+i,0,true,0,1,true,"menu",0,false,false);
    const auto result=h.sink.str();
    assert(result.find("\t30001\t0\t0\t0\t0\t0\tfailed\t-2\t0\t0")!=std::string::npos);
    assert(result.find("\t30002\t0\t1\t7777\t12\t1\tgoal\t0\t1\t0")!=std::string::npos);
    assert(result.find("\t30003\t0\t1\t5555\t1\t1\tmenu\t0\t0\t0")!=std::string::npos);
    assert(result.find("\t30403\t")==std::string::npos);
    assert(result.find("\t48888\t12\t")==std::string::npos);
#else
    assert(false && "whole-race host receipt missing");
#endif
    std::cout<<"PASS whole-race game windows and exact-success-only host receipts\n";
}
'''
if has_host:
    work = host[host.index("const XrResult endResult ="):]
    assert work.index("const std::uint64_t submissionSerialAfter") < work.index("fieldHost.SkyReceipt(")
    assert "endResult == XR_SUCCESS &&\n                    submissionSerialAfter == submissionSerialBefore + 1" in work
with tempfile.TemporaryDirectory() as d:
    cpp,exe=Path(d)/"test.cpp",Path(d)/"test"
    cpp.write_text(code,encoding="utf-8")
    flags=["-DHAVE_HOST"] if has_host else []
    subprocess.run([os.environ.get("CXX","c++"),"-std=c++17","-O2","-Wall","-Wextra","-Werror",*flags,"-I",str(root),str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

from audit_v003_sky_receipts import audit

stamp = "fabcde012345"
game = "tick=100 sky_start epoch=1 mode=13 published=7 rot=0 flat=4 single=0 bad=0 build=" + stamp
head = "95\tstart\t" + stamp + "\n"
route = "projection-direct-r32-fast"
row = lambda serial,frame,layer,kind,result: f"110\tsky_receipt\t13\t0\t1\t1\t{serial}\t{frame}\t12\t{layer}\t{kind}\t{result}\n"
assert not audit(game, head+row(0,7,1,route,0))["matched_per_game_mode"]
assert not audit(game, head+row(1,7,1,route,-1))["matched_per_game_mode"]
assert not audit(game, head+row(1,7,1,"fallback-cached-image",0))["matched_per_game_mode"]
assert not audit(game+"\n"+game, head+row(1,7,1,route,0))["matched_per_game_mode"]
assert audit(game, head+row(1,7,1,route,0))["legacy_freshness_unproven"][13]["flat"]==1
try:
    audit(game,head.replace(stamp,"012345abcdef")+row(1,7,1,route,0))
except ValueError:
    pass
else:
    raise AssertionError("mismatched binaries allowed")
print("PASS receipt join rejects failed, cached, reused-ID and mismatched-build evidence")

v2 = lambda fresh, cached, kind: (
    f"99\tsky_receipt_v2\t13\t0\t1\t1\t1\t7\t{kind}\t1\t{route}\t0\t{fresh}\t{cached}\n"
)
assert not audit(game, head+row(1,7,1,route,0)+v2(0,1,2))["matched_per_game_mode"], "cached serial claims fresh sky"
assert not audit(game, head+v2(1,0,1))["matched_per_game_mode"], "non-DirectGpu claims fresh sky"
assert audit(game, head+v2(1,0,2))["matched_per_game_mode"].get(13,{}).get("flat") == 1, "fresh XR just before Present finishes is lost"
print("PASS fresh v2 receipt vs reused, wrong source, duplicate legacy row and adjacent tick")
