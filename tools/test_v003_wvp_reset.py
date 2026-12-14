#!/usr/bin/env python3
"""Exercise the shipping R23 shader setter and game reset, not a second shadow implementation.

The native setter/trampoline, classification, and unrelated reset side effects
are the boundaries. Check actual register writes + HRESULTs on Windows x86 and
Linux; no claim that a live game submitted a particular matrix or fault.
"""
from pathlib import Path
import os
import shutil
import subprocess as sp
import tempfile

root = Path(__file__).resolve().parents[1]
def read(path):
    return (root/path).read_text(encoding='utf-8-sig')
def part(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]
def body(s, a):
    i = s.index(a)
    b = s.index('{', i)
    n = 0
    for j in range(b, len(s)):
        n += (s[j]=='{') - (s[j]=='}')
        if n == 0:
            return s[i:j+1] + '\n'
    raise ValueError(a)

cmake = read('CMakeLists.txt')
base = read('src/vr/game/outrun_renderer.cpp')
overlay = read('src/vr/game/outrun_renderer_r23.cpp')
reset = read('src/vr/d3d9/stereo_renderer_r13.cpp')
build = part(cmake,'if(OUTRUN_VR_R26_HUD_COMPARE)\n', 'endif()')
assert 'src/vr/game/outrun_renderer_r23.cpp\n        PROPERTIES HEADER_FILE_ONLY FALSE' in build
assert 'src/vr/game/outrun_renderer_r29.cpp\n        PROPERTIES HEADER_FILE_ONLY TRUE' in build
assert '#include "outrun_renderer_r13.cpp"' in overlay
assert '#include "outrun_renderer.cpp"' in read('src/vr/game/outrun_renderer_r13.cpp')
assert 'OutRunVRRenderer::NotifyGameReset();' in body(reset,'void R13ResetCommonPre(')
assert 'R13ResetCommonPre(device);' in body(reset,'HRESULT __stdcall ResetDestR13(')
r7=read('src/vr/d3d9/stereo_renderer_r7.inc')
assert 'OutRunVRRenderer::NotifyGameReset();' in body(r7,'HRESULT __stdcall ResetDest(')

source = r"""
#define OUTRUN_VR_R26_HUD_COMPARE 1
#include <algorithm>
#include <array>
#include <atomic>
#include <iostream>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>
#include "field_start_evidence.hpp"
#ifndef _MSC_VER
#define __stdcall
#endif
using UINT=unsigned; using HRESULT=std::int32_t;
constexpr HRESULT failure=static_cast<HRESULT>(0x8876086cu);
#define FAILED(x) ((x)<0)
#define SUCCEEDED(x) ((x)>=0)
namespace spdlog {
template<class... T> void info(T...) {}
template<class... T> void warn(T...) {}
}
struct Noop { void Clear(){} void Reset(){} void store(int, std::memory_order){} } noop;
namespace OutRunVR {
namespace FieldSky { bool capture=false; bool Enabled(){return capture;} }
namespace QuestCockpitV2 { Noop& ThreadProbe(){return noop;} Noop& NativeFrameTrace(){return noop;} }
namespace RuntimeEligibility { bool enabled=true; bool MayInjectStereo(){return enabled;} bool PoseWarmupAllowed(){return false;} }
namespace PassPolicy { bool AllowsWorldStereo(bool v){return v;} }
}
namespace OutRunVRStereo {bool internal=false; bool IsInternalStereoPassActive(){return internal;}}
using Block=std::array<float,16>;
struct IDirect3DDevice9 {
    std::array<float,1024> registers{};
    int calls=0, fail=0;
    void (*onWrite)()=nullptr;
    void (*afterWrite)()=nullptr;
    HRESULT write(UINT first,const float* data,UINT count) {
        ++calls;
        if (onWrite) {auto cb=onWrite;onWrite=nullptr;cb();}
        if (calls==fail || !data || count>256 || first>256-count) return failure;
        std::memcpy(registers.data()+4*first,data,count*4*sizeof(float));
        if (afterWrite) {auto cb=afterWrite;afterWrite=nullptr;cb();}
        return 0;
    }
    Block matrix() const {
        Block result;std::copy_n(registers.begin()+256,16,result.begin());return result;
    }
} dev, other;
IDirect3DDevice9* current=&dev;
namespace Game {IDirect3DDevice9** D3DDevice_ptr=&current;}
struct Route {
    explicit operator bool() const {return true;}
    template<class T> T stdcall(IDirect3DDevice9* d,UINT first,const float* data,UINT count) const {
        return d->write(first,data,count);
    }
} SetVertexShaderConstantFHook, R13WvpCallbackHook, R23WvpEligibilityHook;
bool world=true;
bool R13CurrentRenderSemantic(float&,float&){return world;}
bool GetLastVerifiedWvp(float*,unsigned& g,unsigned& pose,std::uintptr_t&,std::uint64_t&){g=1;pose=9;return true;}
bool GetRendererBaseProjection(float* out){out[0]=42;return true;}
void InvalidateVerifiedWvp(){}
void R23ServiceRenderThreadCleanup(){}
void R23KeepWarmupPoseStockOnRenderThread(){}
void R23DropIneligibleLatchedPoseOnRenderThread(){}
std::atomic<bool> R23WvpEligibilityReady{true};
bool R23FirstEligibilityBypassLogged=true,R27FirstPerspectiveEffectWorldLogged=true;
unsigned R23EligibilityBypasses=0,R27PerspectiveEffectWorldUploads=0;
Noop ActiveCadenceRequestId,CadencePacingActive,LensCentrePartialWvp,HudQueuedPartialWvp,ProjectedLensRawWvp;
int CadenceAcceptedRequestId=0,CadencePresentedRequestId=0,CadenceTimedOutRequestId=0;
bool PresentPoseLocked=false;
void CloseCadenceHostProcess(){} void InvalidateGameWvpWrite(){} void RestoreCullingCamera(){} void ResetFrameState(){}
""" + part(base,"constexpr UINT OutRunWvpRegister =", "\n") + '\n' + part(base,"constexpr UINT OutRunWvpRegisterCount =", "\n") + '\n' + \
    body(base,"bool IsGameDevice(") + body(base,"bool UploadTouchesOutRunWvp(") + body(base,"bool UploadContainsOutRunWvp(") + \
    part(overlay,"float R28RawWvp[", "struct R23EarlyRendererFailClosed") + \
    part(overlay,"void R28InvalidateProjectionSnapshot(", "void R23DropIneligibleLatchedPoseOnRenderThread(") + \
    body(base,"void NotifyGameReset(") + body(overlay,"HRESULT __stdcall SetVertexShaderConstantFDestR23(") + \
    body(overlay,"bool GetR28VerifiedProjection(") + r"""

int checks=0,failed=0,route=0;
void check(bool ok,const char* label){
    ++checks;
    if(!ok && ++failed<20)std::cerr<<"FAIL route="<<route<<" "<<label<<"\n";
}
void configure(int path){
    route=path;OutRunVR::RuntimeEligibility::enabled=path!=2;world=path==0;
}
Block make(float v){Block b{};for(unsigned i=0;i<b.size();++i)b[i]=v+i;return b;}
const Block a=make(100), bad=make(900), patch=make(300);
HRESULT upload(unsigned first,const float* data,unsigned count) {
    return SetVertexShaderConstantFDestR23(current,first,data,count);
}
void seed(){
    current=&dev;dev={};other={};NotifyGameReset();
    check(upload(64,a.data(),4)==0 && dev.matrix()==a,"seed");
}
void replaceRow(Block& b,unsigned row,const Block& data=patch) {
    std::copy_n(data.data()+4*row,4,b.data()+4*row);
}
void focused(){
    for(int path=0;path<3;++path){
        configure(path);
        seed();
        dev.fail=dev.calls+1;
        check(upload(64,bad.data(),4)==failure && dev.matrix()==a,"propagate full reject");
        check(upload(65,patch.data()+4,1)==0,"next partial after failed full");
        Block expected=a;replaceRow(expected,1);
        check(dev.matrix()==expected,"rejected full write resurrected by next partial");
        seed();dev.fail=dev.calls+1;
        check(upload(64,bad.data(),1)==failure && dev.matrix()==a,"propagate row reject");
        check(upload(65,patch.data()+4,1)==0,"next partial after failed row");
        check(dev.matrix()==expected,"rejected row replayed by next partial");
        seed();NotifyGameReset();
        float m[16]{};unsigned g=0,p=0;
        check(!GetR28VerifiedProjection(m,g,p),"old projection exposed after reset");
        dev.registers={};
        int before=dev.calls;
        check(upload(65,patch.data()+4,1)==0,"first valid post-reset row");
        Block reset{};replaceRow(reset,1);
        check(dev.matrix()==reset && dev.calls==before+1,"pre-reset rows replayed into new state");
        for(unsigned row: {3u,0u,2u}) {
            before=dev.calls;replaceRow(reset,row);
            check(upload(64+row,patch.data()+row*4,1)==0,"fill fresh rows");
            check(dev.matrix()==reset && dev.calls==before+(row==2?2:1),"mixed reset epochs or lost fresh rebuild");
        }
        seed();current=&other;
        check(!GetR28VerifiedProjection(m,g,p),"prior device projection exposed");
        check(upload(65,patch.data()+4,1)==0,"replacement device");
        reset={};replaceRow(reset,1);
        check(other.matrix()==reset && other.calls==1,"old device rows replayed");
        seed();
        dev.onWrite=[](){NotifyGameReset();dev.registers={};};
        before=dev.calls;
        check(upload(65,patch.data()+4,1)==0,"reset during native setter");
        check(dev.matrix()==reset && dev.calls==before+1,"reset while writing resurrected old matrix");
        seed();
        dev.onWrite=[](){upload(64,bad.data(),4);};
        before=dev.calls;
        check(upload(65,patch.data()+4,1)==0,"nested newer complete upload");
        check(dev.calls==before+2,"stale outer setter initiated synthetic write after nested upload");
        Block nested=bad;replaceRow(nested,1);replaceRow(nested,2);
        check(upload(66,patch.data()+8,1)==0 && dev.matrix()==nested,"ambiguous previous write reused after nested callback");
        seed();
        dev.afterWrite=[](){upload(64,bad.data(),4);};
        before=dev.calls;
        check(upload(65,patch.data()+4,1)==0 && dev.calls==before+2,"reentrant write after device update");
        nested=bad;replaceRow(nested,2);
        check(upload(66,patch.data()+8,1)==0 && dev.matrix()==nested,"newer nested update lost");
        seed();
        R23WvpEligibilityReady=false;
        check(upload(64,bad.data(),4)==0,"installation passthrough");
        R23WvpEligibilityReady=true;
        nested=bad;replaceRow(nested,0);
        check(upload(64,patch.data(),1)==0 && dev.matrix()==nested,"stale rows after passthrough");
        seed();
        dev.fail=dev.calls+2;
        check(upload(64,patch.data(),1)==failure,"reject synthetic rebuild");
        check(upload(65,patch.data()+4,1)==0,"next row after rebuild rejection");
        replaceRow(expected,0);
        check(dev.matrix()==expected,"accepted native row lost on synthetic rebuild rejection");
    }
}
void sweep() {
    // Compare the complete register file against successful writes only.
    // Cross both c64 boundaries, including c63 / c68 and long prefix/suffix,
    // regardless of which subsequent route first attempts reconstruction.
    std::array<float,1024> input{};
    for(unsigned i=0;i<input.size();++i)input[i]=float(1125+i);
    int cases=0;
    for(int writeRoute=0;writeRoute<3;++writeRoute)
    for(int replayRoute=0;replayRoute<3;++replayRoute)
    for(unsigned start: {0u, 61u, 62u, 63u, 64u, 65u, 66u, 67u})
    for(unsigned end: {65u, 66u, 67u, 68u, 69u, 70u, 256u}) {
        if(start>=end) continue;
        for(unsigned row=0;row<4;++row)
        for(unsigned mode=0;mode<4;++mode){
            ++cases;
            configure(writeRoute);seed();
            auto truth=dev.registers;
            if(mode==0)dev.fail=dev.calls+1;
            const auto result=upload(start,input.data(),end-start);
            check(result==(mode==0?failure:0),"wrong physical result");
            if(mode!=0)std::copy_n(input.begin(),(end-start)*4,truth.begin()+4*start);
            check(dev.registers==truth,"physical range damaged");
            if(mode>=2) {
                NotifyGameReset();
                if(mode==2)dev.registers=truth={}; // ordinary Reset drops state
                // Otherwise model retained native registers on ResetEx. Neither
                // case grants authority to inject rows from a previous epoch.
            }
            configure(replayRoute);
            const int before=dev.calls;
            check(upload(64+row,patch.data()+4*row,1)==0,"next native row rejected");
            std::copy_n(patch.begin()+4*row,4,truth.begin()+4*(64+row));
            check(dev.registers==truth,"physical register replay contamination");
            check(dev.calls==before+(mode>=2?1:2),"unexpected synthetic write count");
        }
    }
    std::cout<<"Cross-route complete register-file comparisons: "<<cases<<" sequences.\n";
}
// A reset can interrupt a game frame without a closing R9 Present. Only
// that open observation is invalid; completed rows may still be batched.
void skyBoundary(){
    using namespace OutRunVR::FieldSky;
    capture=true;
    for(int path=0;path<5;++path){
        StartTrace={};
        std::string rows;
        auto flush=[&](const char* bytes,std::size_t n){rows.append(bytes,n);};
        auto draw=[&](bool flat){
            StartTrace.Source(13,flat?3:1,1,2,3,4,5,6);
            StartTrace.Plan(1,0,0,0);
            StartTrace.Queued(42);StartTrace.Tag(42,1);StartTrace.Match(42,0);
            StartTrace.Draw("STEREO_PAIR",true,!flat,false,flat?0:77,true,0,true,0,true,0,flat?2:0);
        };
        for(unsigned i=0;i<8;++i){
            if(i==3){
                draw(true);
                if(path!=0)NotifyGameReset();               // 0: ordinary mixed draw
                if(path==2)NotifyGameReset();               // failed ResetEx + retry
            }
            if(i!=3 || path!=3)draw(i==0 || (i==3 && path==4));
            StartTrace.Published(41+i);
            StartTrace.Finish(1000+i,i+1,13,41+i,77,0,0,true,true,false,false,"fixture",flush);
        }
        check(std::count(rows.begin(),rows.end(),'\n')==8,"completed batch survived");
        const auto at=rows.find("pending=44 published=44 ");
        check(at!=std::string::npos,"fresh frame published");
        if(at==std::string::npos)continue;
        const auto row=rows.substr(at,rows.find('\n',at)-at);
        const auto expected=path==0?"src=2 phase=3":path==3?"src=0 phase=0":
            path==4?"src=1 phase=3":"src=1 phase=1";
        check(row.find(expected)!=std::string::npos,"only current source and phase");
        const auto counts=path==0?"match=2 reject=0 rot=1 flat=1":path==3?
            "match=0 reject=0 rot=0 flat=0":path==4?"match=1 reject=0 rot=0 flat=1":
            "match=1 reject=0 rot=1 flat=0";
        check(row.find(counts)!=std::string::npos,"no inherited sky route");
        const bool flat=path==0||path==4;
        check(flat?row.find(" nw=00000002")!=std::string::npos:row.find(" nw=")==std::string::npos,
            "flat reason belongs to the new observation");
        check(rows.find(" nw=00000002")<at,"prior completed reason preserved");
    }
    StartTrace={};
    capture=false;
}
int main(){
    skyBoundary();
    focused();
    std::cout<<"R26+HUD shipping R23 reset/setter: "<<checks<<" focused checks, "<<failed<<" failed.\n";
    sweep();
    std::cout<<"R26+HUD total "<<checks<<" checks, "<<failed<<" failed.\n";
    return failed!=0;
}
"""

def run():
    with tempfile.TemporaryDirectory() as tmp:
        cwd=Path(tmp)
        for h in ("field_start_evidence.hpp", "field_sky_nonworld.hpp"):
            shutil.copyfile(root/"src/vr/game"/h,cwd/h)
        (cwd/'probe.cpp').write_text(source,encoding='utf-8')
        if os.name=='nt':
            vswhere=Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
            vs=sp.check_output([str(vswhere),'-latest','-products','*','-requires',
                'Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-property','installationPath'],text=True).strip()
            compiler=Path(vs)/'VC/Auxiliary/Build/vcvarsall.bat'
            assert compiler.is_file()
            (cwd/'build.cmd').write_text(f'@echo off\ncall "{compiler}" x86 >nul || exit /b 9\n'
                'cl /nologo /std:c++17 /EHsc /O2 /utf-8 probe.cpp /Fe:probe.exe\nexit /b %ERRORLEVEL%\n',encoding='ascii')
            sp.run([os.environ['ComSpec'],'/d','/c','build.cmd'],cwd=cwd,check=True,timeout=95)
            target=cwd/'probe.exe'
        else:
            target=cwd/'probe'
            sp.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-Wall','-Wextra','-Werror',
                    'probe.cpp','-o',str(target)],cwd=cwd,check=True,timeout=90)
        return sp.run([str(target)],cwd=cwd,timeout=60).returncode
if __name__=='__main__':
    raise SystemExit(run())

