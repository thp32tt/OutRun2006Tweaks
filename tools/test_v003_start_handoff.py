#!/usr/bin/env python3
"""Executable bounded start-window + actual host sink tests. No headset required."""
import os
from pathlib import Path
import subprocess as sp
import tempfile

root = Path(__file__).resolve().parents[1]
def read(path):
    return (root/path).read_text(encoding='utf-8')

sky = read('src/hooks_graphics.cpp')
r7 = read('src/vr/d3d9/stereo_renderer_r7.inc')
r9 = read('src/vr/d3d9/stereo_renderer.cpp')
host = read('vrhost/src/main_r23.cpp')
assert 'StartTrace.Source(' in sky, 'no frame-resolved 4521C0 source evidence'
assert sky.index('StartTrace.Source(') < sky.index('static thread_local OutRunVR::FieldSky::SampleBudget budget{};', sky.index('const int phase=(newLayerDraw'))
assert 'StartTrace.Plan(' in sky and 'StartTrace.Tag(' in sky and 'StartTrace.Match(' in sky
assert 'StartTrace.Rejected(' in sky and 'StartTrace.Queued(' in sky
section = r7[r7.index("void R7TraceVisualEyes("):r7.index("HRESULT ExecuteStereoDraw(")]
assert section.index("RenderScope::WorldSky") < section.index("StartTrace.Draw(") < section.index("if(!trace.enabled)return;")
pub = r7[r7.index("void PublishRenderFrame("):r7.index("struct ScreenVertex")]
assert pub.rindex("RenderFrameRing->publishSequence") < pub.index('StartTrace.Published(')
assert 'state==OutRunVR::StereoSbsActive' in pub and '!presentInFlight' in pub
assert r9.index("const bool directDeferred") < r9.index("StartTrace.Finish(") < r9.index("FrameHadDuplicatedDraw = false;",r9.index("const bool directDeferred"))
assert host.index("const XrResult endResult =") < host.index("fieldHost.StartHandoff(") < host.index('fieldHost.Row("pose_basis"')
assert 'submissionSerialAfter != submissionSerialBefore' in host
assert 'OUTRUN_VR_FIELD_DIAG' in read("src/vr/game/field_sky_diagnostics.hpp")

hostFn = host[host.index('// First gameplay request through initial XR handoff'):host.index('// Whole-race sky receipt.' if '// Whole-race sky receipt.' in host else 'R23FieldHostLog() noexcept')]
cpp = r'''
#include "src/vr/game/field_start_evidence.hpp"
#include <cassert>
#include <sstream>
#include <string>
#include <vector>
#include <iostream>
unsigned long long GetTickCount64() noexcept { return 99; }
struct Host {
    std::ostringstream sink;
    bool enabled = true;
    unsigned rows = 0;
    explicit operator bool() const noexcept { return enabled && rows < 512; }
''' + hostFn + r'''
};
int main() {
    using namespace OutRunVR::FieldSky;
    std::vector<std::string> chunks;
    auto flush = [&](const char* p, std::size_t n) { chunks.emplace_back(p, n); };
    auto present = [&](unsigned i) {
        StartTrace.Finish(228984+i,3379+i,13u,100+i,11020+i,0u,0u,true,true,false,false,"test-build",flush);
    };
    for (unsigned i = 0;i<5000;++i) { StartTrace.Source(16,1,2,3,4,5,6,7); present(i); }
    assert(chunks.empty());
    for (unsigned i=0;i<1000;++i) {
        if (i!=1) StartTrace.Source(13,1,2,3,4,5,6,7);
        if (i==0) {
            StartTrace.Plan(1,0,0,0);
            StartTrace.Queued(2);
            StartTrace.Tag(2,3);
            StartTrace.Match(2,0);
            StartTrace.Draw("STEREO_PAIR",true,true,false,11020,true,0,true,0,true,42);
            StartTrace.Published(100);
        }
        if (i==2) {
            StartTrace.Rejected();
            StartTrace.Draw("PREPARE_REJECT_SINGLE",false,false,false,0,true,0,false,0x8000000a,true,0);
        }
        if (i==3) StartTrace.Draw("STEREO_PAIR",true,false,false,0,true,0,true,0,false,0);
        if (i==4) StartTrace.Draw("STEREO_PAIR",true,true,true,11024,true,0,true,0x80004005,true,55);
        if (i==5) for (unsigned j=0;j<2000;++j) StartTrace.Draw("STEREO_PAIR",true,true,false,11025,true,0,true,0,true,55);
        present(i);
    }
    assert(chunks.size()==40);
    std::string bytes;
    for(auto const& chunk:chunks) { assert(chunk.size()<=4096);bytes+=chunk; }
    std::istringstream input(bytes);
    std::vector<std::string> rows;
    for(std::string row;std::getline(input,row);) rows.push_back(row);
    assert(rows.size()==320);
    auto has=[&](unsigned i,const char* c){if(rows.at(i).find(c)==std::string::npos) {std::cerr<<rows.at(i)<<" missing "<<c<<'\n';std::abort();}};
    has(0,"tick=228984 sky_start");has(0,"epoch=3379");has(0,"pending=100 published=100");
    has(0,"src=1 phase=1 mask=1/0 drop=0/0");has(0,"queue=1 tag=1 match=1 reject=0");
    has(0,"rot=1 flat=0 single=0 bad=0");has(0,"build=test-build");
    has(1,"pending=101 published=0");has(1,"src=0 phase=0");has(1,"rot=0 flat=0 single=0 bad=0");
    has(2,"reject=1");has(2,"single=1 bad=0");has(3,"flat=1 single=0 bad=1");
    has(4,"right=80004005");has(5,"rot=2000");has(319,"epoch=3698");
    assert(bytes.size()<320*512);
    Host h;
    for (int i=0;i<600;++i) h.StartHandoff(false,0,"menu");
    assert(h.sink.str().empty());
    h.enabled=false; h.StartHandoff(true,99,"disabled");
    h.enabled=true;
    for (int i=0;i<500;++i) h.StartHandoff(i==0,i,i<2?"bootstrap":"direct");
    std::istringstream in(h.sink.str());
    rows.clear();
    for(std::string row;std::getline(in,row);) rows.push_back(row);
    assert(rows.size()==384 && h.rows==0);
    has(0,"99\tsky_handoff\t0\tbootstrap");has(383,"\t383\tdirect");
    std::cout<<"PASS: 5000 pre-start frames ignored; 320 game frames in 40 writes + 384 host frames, no ordinary pose budget spent; missing sky, queue miss, single, flat, restore failure and right failure distinguished\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    file = Path(td)/'test.cpp'
    file.write_text(cpp,encoding='utf-8')
    exe = Path(td)/'test'
    sp.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-Werror','-Wall','-Wextra',
            '-pedantic','-fsanitize=undefined','-fno-sanitize-recover=all',
            '-I',str(root),str(file),'-o',str(exe)],check=True)
    sp.run([str(exe)],check=True)
