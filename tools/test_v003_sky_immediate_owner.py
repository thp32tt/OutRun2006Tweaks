#!/usr/bin/env python3
"""Exact native immediate flush ordering: 4521C0 -> 4056D0 synchronous
405890 matrix upload, then untagged 404700 PMT call (tagging is after return).
Compile production late receipt and completion, compare RC4 and candidate."""
from test_v003_sky_siblings import stubs,native,body,extra,root
import subprocess,tempfile,os
from pathlib import Path
header=(root/'src/vr/game/sky_sibling_batch.hpp').read_text()
hooks=(root/'src/hooks_graphics.cpp').read_text()
updated='class QueueCall' in header
if updated:
    queue=hooks.split('static void __cdecl RaceSkyObjectQueueDest',1)[1].split('static void __cdecl RaceSkyDisplayDest',1)[0]
    pmt=hooks.split('static void __cdecl TraceLensOpaquePmtEntry',1)[1].split('const bool passengerPhysicalPmt=',1)[0]
    assert queue.index('queueSnapshotValid && beforeCount==0')<queue.index('Scope::QueueCall')<queue.index('RaceSkyObjectQueueHook.ccall<void>')
    assert queue.index('0x4999B0')<queue.index('Scope::QueueCall')
    assert pmt.index('Scope::QueueOpen()')<pmt.index('Scope skyBatch(')
    assert 'QuestCockpitGlassLive::Memory(entry,0x3cu)' in pmt and 'immediateSky?entry[14]:0u' in pmt
core=extra[:extra.index('int main(){')]
scenario=r"""
void freshAt(unsigned ordinal){
    CurrentVertexShaderIdentity=0;++VertexShaderSerial;R28StockDepth=1;
    OutRunVRStereo::draw=ordinal;++R28StockSerial;++LensCentreUploadGeneration;
    InvalidateVerifiedWvp();float patched[16]{5};
    OutRunVR::HudNativeSource::SourceStamp stamp{};
    stamp.drawSerial=ordinal;stamp.shaderEpoch=VertexShaderSerial;stamp.poseEpoch=LatchedPoseEpoch;
    submit(true,true,&device,stamp,patched,R28RawWvp);
    CurrentVertexShaderIdentity=id();++VertexShaderSerial;R28StockDepth=0;
}
int main(){
    using OutRunVR::SkySibling::Scope;
    [[maybe_unused]] constexpr unsigned object=0x001234u;
    for(unsigned c=0;c<15;++c){
        Scope outer(true);
        // Native upload before the physical entry, within synchronous call.
#if UPDATED
        if(c==5 || c==14)reset(); // stale pre-queue receipt may not transfer
        Scope::QueueCall queued(c!=1 && c!=2,object);
        if(c!=5 && c!=14)reset();
#else
        reset();
#endif
        {
    #if UPDATED
            Scope pmt(c==6,c!=3,c==4?object+1:object);
    #else
            Scope pmt(c==6); // actual RC4 unmatched PMT hides outer owner
    #endif
            if(c==14)freshAt(80); // authentic upload inside the newly owned PMT
#if UPDATED
            if(c==0 || c==14) {
                const auto info=Scope::Inspect(R26UnboundSky.generation,80,81);
                assert((info&0xc0u)==(c==0?0xc0u:0x40u));
            }
#endif
            one(81,true,c==9?2:0);
            if(c==7)++VertexShaderSerial;
            if(c==8)++LensCentreUploadGeneration;
            for(unsigned d=82;d<=84;++d)
                one(c==10?d+1:d,c==0 || c==11 || c==12 || c==13 || c==14);
        }
        // A new entry cannot inherit the prior entry's successful pairs.
        {
#if UPDATED
            Scope otherEntry(false,true,object);
#else
            Scope otherEntry(false);
#endif
            one(85,false);
        }
        if(c==11) {
            // New accepted upload within the same original queue call,
            // a new independent entry can consume its own fresh receipt.
            freshAt(85);
#if UPDATED
            Scope entry2(false,true,object);
#else
            Scope entry2(false);
#endif
            one(86,true);one(87,true);
        }
        if(c==12) {
            // Nested queue call inside exact owner must not steal receipt.
            freshAt(85);
#if UPDATED
            Scope::QueueCall nested(true,object);Scope pmt(false,true,object);
#else
            Scope pmt(false);
#endif
            one(86,true);one(87,false);
        }
        if(c==13) {
            // Untagged unknown object never inherits even a current receipt.
            freshAt(85);
#if UPDATED
            Scope wrong(false,true,object+99);
#else
            Scope wrong(false);
#endif
            one(86,true);one(87,false);
        }
    }
    std::printf("immediate PMT entry actual=%u rotated=%u mismatches=%u\n",nativeCalls,got,fails);
    return fails!=0;
}
"""
with tempfile.TemporaryDirectory() as td:
    cpp=Path(td)/'immediate.cpp';exe=cpp.with_suffix('')
    cpp.write_text(stubs+native+body+core+scenario)
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-DOUTRUN_VR_R26_HUD_COMPARE=1',f'-DUPDATED={int(updated)}','-I',str(root/'src'),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([exe],check=True)
