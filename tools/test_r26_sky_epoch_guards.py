#!/usr/bin/env python3
"""Execute the production R28/R27/R13 boundaries with independently varied source hazards.
A downstream draw attempt may return a failure HRESULT such as E_NOTIMPL.
This harness proves routing/dispatch, not game- or HMD-visible improvement.
"""
from pathlib import Path
import os
import subprocess
import tempfile
from test_v003_sky_route import stubs, body, root, r7, extract

# Distinguish the bound B/7 from the fault injected into pose or block state.
old = 'fault==WrongShader?&other:&vs'
assert stubs.count(old) == 1
stubs = stubs.replace(old, 'bindB?&other:&vs').replace(
    'bool bumpOnRead=false;', 'bool bindB=true;bool bumpOnRead=false;')
program = r"""
int main(){
    using namespace OutRunVR::GameSemantic;
    unsigned count=0,wrong=0;
    for(bool traced:{false,true}) for(bool sky:{false,true})
    for(int hazard=0;hazard!=4;++hazard)
    for(int result:{0,23,-37,E_NOTIMPL}){
        trace=traced;cmd={};cmd.scope=sky?RenderScope::WorldSky:RenderScope::None;
        ++PresentEpoch;
        const auto real=reinterpret_cast<std::uintptr_t>(&other);
        CurrentVertexShaderIdentity=real;VertexShaderSerial=7;
        effect={};fault=hazard==1?Recording:hazard==3?MissingHead:Good;
        FrameStereoPoseSequence=hazard==2?7745u:7746u;
        unsigned replays=0,legacy=0,calls=0,left=0,right=0;
        // Model lower R7 contractual shape: a failed left draw may have
        // been attempted but the right eye is not drawn; otherwise the
        // pair is attempted. R28 must not retry either via fallback.
        const auto drawPair=[&](){++calls;++left;if(result>=0)++right;return result;};
        const int got=R27GuardWorldEffect(&device,[&]{
            ++replays;return drawPair();
        },[&]{
            ++legacy;
            return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,[&]{
                return drawPair();
            });
        });
        const bool wanted=!sky || !hazard;
        if(calls!=1 || left!=1 || right!=unsigned(result>=0) || replays!=unsigned(wanted) || legacy!=unsigned(!wanted)
            || got!=result || CurrentVertexShaderIdentity!=real || VertexShaderSerial!=7
            || vs.refs || other.refs){
            ++wrong;
            if(wrong<12)std::fprintf(stderr,
                "changed VS: trace=%d sky=%d hazard=%d hr=%d rebind=%u legacy=%u calls=%u\n",
                traced,sky,hazard,got,replays,legacy,calls);
        }
        ++count;
    }
    std::printf("changed-shader guarded sky and exact-once HRESULT: %u cases, %u mismatches (mock D3D)\n",count,wrong);
    return wrong!=0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    exe=Path(directory)/"sky_epoch"
    cpp=exe.with_suffix(".cpp")
    cpp.write_text(stubs+body+program,encoding="utf-8")
    subprocess.run([os.environ.get("CXX","c++"),"-std=c++17","-O2","-Wall",
                    "-Wextra","-Werror","-fsanitize=undefined","-fno-sanitize-recover=all",
                    "-DOUTRUN_VR_R26_HUD_COMPARE=1","-I",str(root/"src"),str(cpp),
                    "-o",str(exe)],check=True)
    subprocess.run([exe],check=True)

# Independently compile the real consumer and real MatrixFinite; the producer
# normally supplies finite matrices, so this is boundary fault injection.
matrix_program = r"""
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <limits>
struct D3DMATRIX { float m[4][4]{}; };
std::uint64_t PresentEpoch=1;
std::uint32_t producerSequence=12;
float buffer[16]={};
bool readable=true;
unsigned reads=0;
namespace OutRunVRRenderer {
bool GetLatchedHeadInverse(float* out,std::uint32_t& seq){
    ++reads;seq=producerSequence;std::memcpy(out,buffer,sizeof buffer);return readable;
}
}
""" + r7[r7.index('using QuestNativeEyePairMatrices ='):r7.index('bool FirstFixedFunctionWorldLogged')] + extract(r7,'bool MatrixFinite(const D3DMATRIX& matrix)') + extract(r7,'const D3DMATRIX* GetQuestHeadInverseForPresent(') + r"""
int main(){
    unsigned checks=0,failures=0;
    const auto check=[&](bool passed){++checks;failures+=!passed;};
    const float inf=std::numeric_limits<float>::infinity();
    for(float v:{std::numeric_limits<float>::quiet_NaN(),inf,-inf})
        for(int i=0;i<16;++i){
            ++PresentEpoch;buffer[i]=v;unsigned old=reads;
            check(!GetQuestHeadInverseForPresent(0)&&reads==old);
            check(!GetQuestHeadInverseForPresent(12)&&reads==old+1);
            buffer[i]=0; // must not turn a refused result into a pointer
            check(!GetQuestHeadInverseForPresent(12)&&reads==old+1);
            check(!GetQuestHeadInverseForPresent(13)&&reads==old+1);
            ++PresentEpoch;buffer[i]=float(i+1);old=reads;
            const auto* ok=GetQuestHeadInverseForPresent(12);
            check(ok&&ok->m[i/4][i%4]==float(i+1)&&reads==old+1);
            buffer[i]=0;
            check(ok&&GetQuestHeadInverseForPresent(12)==ok&&reads==old+1 &&
                    ok->m[i/4][i%4]==float(i+1));
        }
    // A read failure or sequence mismatch stays failed until next Present.
    for(int kind=0;kind<2;++kind){
        ++PresentEpoch;const auto old=reads;
        producerSequence=kind?13:12;readable=bool(kind);
        check(!GetQuestHeadInverseForPresent(12));
        producerSequence=12;readable=true;
        check(!GetQuestHeadInverseForPresent(12)&&reads==old+1);
    }
    std::printf("head cache boundary: %u checks, %u failures (injected producer)\n",checks,failures);
    return failures!=0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    exe=Path(directory)/"head_latch"
    cpp=exe.with_suffix(".cpp")
    cpp.write_text("#include <initializer_list>\n"+matrix_program,encoding="utf-8")
    subprocess.run([os.environ.get("CXX","c++"),"-std=c++17","-O2","-Wall",
                    "-Wextra","-Werror","-fsanitize=undefined","-fno-sanitize-recover=all",
                    str(cpp),"-o",str(exe)],check=True)
    subprocess.run([exe],check=True)
