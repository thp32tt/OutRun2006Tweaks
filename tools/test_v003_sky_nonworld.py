#!/usr/bin/env python3
"""Executable field capture equivalence: compile actual R26/R13/R7 decision gates.

No game, device, shader, binary or HMD required. Matrices after the admission
boundary, device calls, and publication inputs are fixtures, not GPU evidence.
Uses the launcher-local gate, real append path and host serializer with mock Win32 I/O.
"""
from pathlib import Path
import hashlib, json, os, re, subprocess as sp, sys, tempfile

root=Path(__file__).resolve().parents[1]
from test_v003_sky_route import r7, stubs, body

def replace_one(s,a,b):
    assert s.count(a)==1,a
    return s.replace(a,b)

mocks=r'''
using DWORD=unsigned;
enum { D3DFVF_POSITION_MASK=15, D3DFVF_XYZ=1,D3DFVF_XYZB1=2,D3DFVF_XYZB2=3,
    D3DFVF_XYZB3=4,D3DFVF_XYZB4=5,D3DFVF_XYZB5=6,
    D3DTS_VIEW=7,D3DTS_PROJECTION=8,D3DRS_ZENABLE=9,D3DZB_TRUE=1,D3DZB_FALSE=0 };
unsigned testPath=0,fvfReads=0,transformReads=0,depthReads=0;
unsigned FixedFunctionNonWorldDraws=0;

bool GameplayActive(){return testPath!=9;}
namespace OutRunVR {
using StereoFailureReason=int;
namespace PassPolicy {
enum class ProjectionClass {Perspective3D, Other};
enum class FixedFunctionStereoPolicy {NonWorld,World};
ProjectionClass ClassifyProjectionSignature(float,float){
    return testPath==6?ProjectionClass::Other:ProjectionClass::Perspective3D;
}
FixedFunctionStereoPolicy ClassifyFixedFunctionStereo(ProjectionClass,bool active,bool){
    return active?FixedFunctionStereoPolicy::World:FixedFunctionStereoPolicy::NonWorld;
}
}}
'''
stubs=replace_one(stubs,'struct IDirect3DDevice9 {',mocks+r'''
struct IDirect3DDevice9 {
    int GetFVF(DWORD* value){++fvfReads;*value=testPath==4?12:1;return testPath==3?-1:0;}
    int GetTransform(unsigned,D3DMATRIX*){++transformReads;return testPath==5?-1:0;}
''')
# Keep pointer-derived signatures deterministic across both Linux fixture binaries.
stubs=replace_one(stubs,'} vs, other;', '} vs __attribute__((section(".witness"))), other __attribute__((section(".witness")));')
stubs+='\n#define _34 m[11]\n#define _44 m[15]\n'
stubs=replace_one(stubs,'bool queued=false;','bool queued=false; bool DeniesGenericWorldFallback() const{return testPath==7;}')

# Drive the actual process-local, cached enabled/path decision, not a mocked bool.
launcher=(root/'RUN-V003-FIELD-DIAG.cmd').read_text(encoding='utf8')
assert 'setlocal EnableExtensions DisableDelayedExpansion' in launcher
assert 'set "OUTRUN_VR_FIELD_DIAG_DIR=%~dp0%FIELD_SESSION%"' in launcher
switch=re.findall(r'^set "OUTRUN_VR_FIELD_DIAG=(.*?)"$',launcher,flags=re.M)
assert switch==['1'] and 'setx ' not in launcher.lower()
stubs=replace_one(stubs,'namespace FieldSky { bool Enabled(){return true;} }','')
stubs=replace_one(stubs,'#include "vr/game/field_start_evidence.hpp"',r'''
#include "vr/game/field_sky_diagnostics.hpp"
#include "vr/game/field_start_evidence.hpp"
#include <sstream>
''')
windows=r'''
#pragma once
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
using DWORD=unsigned;
using HANDLE=int;
constexpr unsigned FILE_APPEND_DATA=1, FILE_SHARE_READ=2, FILE_SHARE_WRITE=4,
    FILE_SHARE_DELETE=8, OPEN_ALWAYS=16, FILE_ATTRIBUTE_NORMAL=32, FILE_ATTRIBUTE_DIRECTORY=64,
    INVALID_FILE_ATTRIBUTES=~0u;
constexpr int INVALID_HANDLE_VALUE=-1;
#define _countof(x) (sizeof(x)/sizeof((x)[0]))
unsigned writes=0,opens=0,closes=0,envReads=0,statReads=0;
unsigned long long clockTick=0;
unsigned long long GetTickCount64(){return clockTick;}
std::wstring value(const char* key){
    const char* v=std::getenv(key);if(!v)return {};
    return std::wstring(v,v+std::char_traits<char>::length(v));
}
DWORD GetEnvironmentVariableW(const wchar_t* key,wchar_t* out,DWORD size){
    ++envReads;
    const auto n=std::wstring(key);
    assert(n==L"OUTRUN_VR_FIELD_DIAG" || n==L"OUTRUN_VR_FIELD_DIAG_DIR");
    const auto v=value(n==L"OUTRUN_VR_FIELD_DIAG"?"TEST_SWITCH":"TEST_DIR");
    if(v.size()>=size)return static_cast<DWORD>(v.size()+1);
    std::wmemcpy(out,v.c_str(),v.size()+1);return static_cast<DWORD>(v.size());
}
DWORD GetFileAttributesW(const wchar_t* dir){
    ++statReads;
    return dir==value("TEST_EXISTS")?FILE_ATTRIBUTE_DIRECTORY:INVALID_FILE_ATTRIBUTES;
}
HANDLE CreateFileW(const wchar_t* p,DWORD a,DWORD share,void*,DWORD disposition,DWORD,void*){
    assert(p==value("TEST_EXISTS")+L"\\field-game.log");
    assert(a==FILE_APPEND_DATA && share==14 && disposition==OPEN_ALWAYS);
    ++opens;return std::getenv("TEST_REFUSE")?INVALID_HANDLE_VALUE:11;
}
bool WriteFile(HANDLE h,const void* p,DWORD n,DWORD* result,void*){
    assert(h==11 && n && n<=4096);++writes;*result=n;
    return std::fwrite(p,1,n,stdout)==n;
}
void CloseHandle(HANDLE h){assert(h==11);++closes;}
'''
host=(root/'vrhost/src/main_r23.cpp').read_text()
host_rows=host[host.index('// Whole-race sky receipt.'):host.index('R23FieldHostLog() noexcept')]
stubs+='\nstruct Host { struct Sink:std::ostringstream { bool is_open() const noexcept {return true;} } sink;\n'+host_rows+'\n};\n'

stubs+=r'''
bool ReadTrackedRenderState(IDirect3DDevice9*,unsigned,DWORD&){++depthReads;return testPath!=8;}
struct R7VisualTraceContext { OutRunVR::GameSemantic::PhysicalDrawCommand command{};bool enabled=false;unsigned drawApi=0,primitiveType=0,primitiveCount=0; };
'''
# Keep every NonWorld return, including the actual bound-VS query and release.
# Stub only the accepted fixed and programmable math tails.
gate=r7[r7.index('enum class EyeBuildResult'):r7.index('void InvalidateTrackedRenderStates()')]
g1=gate[:gate.index('const bool rotationOnly =')]
g2=gate[gate.index('float verifiedConstants[16]'):gate.index('if (FAILED(device->GetVertexShaderConstantF(')]
tail=gate[gate.rindex('return EyeBuildResult::WorldStereo;')+len('return EyeBuildResult::WorldStereo;'):]
gate=g1+'''state.fixedFunctionRotationOnly=exactWorldSky; state.fixedFunctionWorld=true; state.worldStereo=true; state.poseSequence=stereo.poseSequence;
        return EyeBuildResult::WorldStereo;
    }
'''+g2+'''state.worldStereo=true; state.poseSequence=stereo.poseSequence;
    return EyeBuildResult::WorldStereo;'''+tail
trace=r7[r7.index('void R7TraceVisualEyes('):r7.index('if(!trace.enabled)return;')]
trace+='(void)rightFailure;(void)failureBefore;(void)failureAfter;}\n'
w=r7.index('R7TraceVisualEyes(visualTrace,"STEREO_PAIR"')
delivery=r7[r7.rindex('NoteRestoreFailure("right-eye draw");',0,w):r7.index('return leftHr;',w)]
delivery=delivery[delivery.index('}')+1:]
cpp=stubs+body+gate+trace+r'''
using namespace OutRunVR::GameSemantic;
auto& recorder=OutRunVR::FieldSky::StartTrace;
unsigned calls=0;
int observe(){
    ++calls;
    DrawStereoState draw{};
    R7VisualTraceContext visualTrace{cmd,false};
    const auto decision=BuildEyeConstants(&device,OutRunVRRenderer::LatchedStereoFrame{},draw);
    assert(decision!=EyeBuildResult::FatalError);
    assert((decision==EyeBuildResult::WorldStereo)==draw.worldStereo);
    const bool rightDrawAttempted=true,restoreOk=true;
    const int leftHr=0,rightHr=0,rightFailure=0,failureAtEntry=0;
''' + delivery + r'''
    return 23;
}
int masked(){
    return R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,observe);
}
void draw(unsigned what){
    testPath=what;fault=Good;effect={};cmd={};
    CurrentVertexShaderIdentity=id();VertexShaderSerial=6;epochReads=0;
    if(what==1) fault=DeviceError;
    if(what==2) fault=WrongShader;
    if(what>=3&&what<=9) fault=MissingShader;
    if(what==10||what==12) CurrentVertexShaderIdentity=reinterpret_cast<std::uintptr_t>(&other);
    if(what==11||what==12) VertexShaderSerial=7;
    if(what==13||what==14) CurrentVertexShaderIdentity=0u;
    if(what==20) fault=NoVerified;
    if(what==16) cmd.scope=RenderScope::ScreenHud;
    const auto before=CurrentVertexShaderIdentity.load();
    const auto s=VertexShaderSerial.load();
    const unsigned n=calls;
    const int hr=((what>=10&&what<=13)||what==20)?observe():what==14?masked():what==15?
        R13RunLegacyDrawWithDrawTimeEffectPolicy(&device,true,masked):
        R27GuardWorldEffect(&device,observe,masked);
    assert(hr==23 && calls==n+1 && vs.refs==0 && other.refs==0);
    assert(before==CurrentVertexShaderIdentity.load() && s==VertexShaderSerial.load());
}
int main(){
    using namespace OutRunVR::FieldSky;
    Host host;
    constexpr const char* build="b67e7af97096";
    const bool capture=Enabled();
    if(capture)std::fprintf(stderr,"1\tstart\t%s\n",build);
    for(unsigned i=0;i<5000;++i)if(Enabled())
        recorder.Finish(i,i,9,0,0,0,0,0,0,0,0,"menu",AppendBatch);
    assert(!writes);
    for(unsigned e=0;e<1500;++e){
        ++PresentEpoch;
        unsigned mode=e<161?13:e<900?16:e<980?14:e<1250?16:e<1290?19:9;
        if(Enabled() && mode!=9)recorder.Source(mode,e==640?3:1,0,0,0,0,0,0);
        unsigned what=e<17?e:e<48?0:e%4==3?2:0;
        unsigned count=e==18?5:4;
        for(unsigned i=0;i<count;++i)draw(e==17?i+1:e==18?2:e==19?13:e==20?20:what);
        if(capture && e==42) {
            R7VisualTraceContext otherDraw{cmd,false};
            otherDraw.command.scope=RenderScope::None;
            // Paired world, two untagged flats, rejected prepare, failed restore,
            // offscreen and HUD. Only the first five belong in scene=.
            auto one=[&](const char* route,bool world,bool pair,bool restored,unsigned char why){
                R7TraceVisualEyes(otherDraw,route,pair,world,false,7746,true,0,pair,0,0,
                    restored,0,0,why);
            };
            one("STEREO_PAIR",true,true,true,0);
            one("STEREO_PAIR",false,true,true,13);
            { FlatProbe::MaskScope mask(true,true); one("STEREO_PAIR",false,true,true,2); }
            one("PREPARE_REJECT_SINGLE",false,false,true,0);
            one("STEREO_PAIR",false,true,false,0);
            one("OFFSCREEN_SINGLE",false,false,true,0);
            otherDraw.command.scope=RenderScope::ScreenHud;
            one("STEREO_PAIR",false,true,true,13);
        }
        const bool published=e%3!=1;
        if(Enabled() && published)recorder.Published(e+1);
        if(capture && published) {
            clockTick=9000+e;
            const bool fresh=Host::FreshSkyReceipt(true,true,true,true,false,e+1,e+1,true);
            host.SkyReceipt(mode,mode!=9,10000+e,e,1,true,e+1,2,true,
                            "projection-direct-safe",0,fresh,false);
        }
        if(Enabled())recorder.Finish(9000+e,2528+e,mode,e+1,7746,0,0,true,published,
                                    !published,false,build,AppendBatch);
    }
    assert(envReads<=2 && statReads<=1 && closes==writes);
    assert(opens==(capture?94:0));
    std::fputs(host.sink.str().c_str(),stderr);
    std::printf("STATE writes=%u calls=%u binding=%u fvf=%u transform=%u z=%u\n",
        writes,calls,bindingReads,fvfReads,transformReads,depthReads);
    return 0;
}
'''
def run(path):
    src=path/'test.cpp';target=path/'probe'
    src.write_text(cpp)
    (path/'windows.h').write_text(windows)
    sp.run([os.getenv('CXX','g++'),'-std=c++17','-O2','-Wall','-Wextra','-Werror',
        '-fsanitize=undefined','-fno-sanitize-recover=all','-no-pie','-Wl,--section-start=.witness=0x30000000',
        '-DOUTRUN_VR_R26_HUD_COMPARE=1','-I',str(path),'-I',str(root/'src'),str(src),'-o',str(target)],check=True)
    session=r'I:\game\OutRun VR\FieldDiag\run-1-2-3-1'
    def capture(enable,directory,refuse=False):
        env={k:v for k,v in os.environ.items() if not k.startswith('TEST_')}
        env['TEST_EXISTS']=session
        if enable is not None:env['TEST_SWITCH']=enable
        if directory is not None:env['TEST_DIR']=directory
        if refuse:env['TEST_REFUSE']='1'
        p=sp.run([target],capture_output=True,env=env)
        assert p.returncode==0,(p.returncode,p.stderr[-1000:])
        return p.stdout.decode('ascii'),p.stderr.decode('ascii')
    stats='calls=6001 binding=7482 fvf=30 transform=36 z=8\n'
    for enable,folder in [(None,None),('0',session),('01',session),('1',None),
                          ('1','relative'),('1',session+'-missing'),('1','C:\\'+'a'*4092)]:
        assert capture(enable,folder)==('STATE writes=0 '+stats,''),(enable,folder)
    assert capture('1',session,True)[0]=='STATE writes=0 '+stats
    opt,host=capture(switch[0],session)
    assert opt.endswith('STATE writes=94 '+stats)
    assert opt.count('\r\n')==752 and '\tsky_receipt_v2\t' in host
    print('PASS: 7 disabled/invalid launches, denied file, opt-in append gate; identical device counts.')
    return opt,host
with tempfile.TemporaryDirectory() as t:
    opt,host=run(Path(t))
assert opt.count(" scene=")==1 and " scene=1/2/1/1/1/1" in opt
raw=re.sub(r' nw=[0-9a-f]{8}(?=\r\n)','',opt.replace(" scene=1/2/1/1/1/1",""))
# Independent b67e7af fixture before nw existed. Erase only pointer-derived
# signatures for compiler portability; the masked route is checked below.
reference=re.sub(r'sig=[0-9a-f]{8}/[0-9a-f]{8}', 'sig=-', raw)
assert hashlib.sha256(reference.encode()).hexdigest()=='07734653620b1d17e657bf1c25a2c9bd1ba91fea154aba5709e62f9bea59dd69'
assert hashlib.sha256(host.encode()).hexdigest()=='06e9ebb23671ae9e7fb3b313d2fb05bd071183a6f3c6778c32496a38003d4f96'
def rows(s):
    return {int(r['epoch'])-2528:r for r in
        (dict(re.findall(r'(\w+)=(\S+)',line)) for line in s.splitlines() if ' sky_start ' in line)}
a=rows(raw);b=rows(opt)
assert all(field in a for field in (0,1,2,3,16,17,18,19,319,640,900,1250,1290))
assert not any('nw' in row for row in a.values())
assert len(a)==752
for i in [1,2,3]:
    r=a[i]
    assert (r['veto'],r['keep'],r['flat'],r['rot'],r['sig'].split('/')[1])==('8','0','4','0','1fff8534'),r
print('CONTROL: real R26/R13/R7 three-way ambiguity: same veto=8 keep=0 flat=4 sig=/1fff8534',flush=True)
expected={1:'11111111',2:'12121212',3:'13131313',4:'14141414',5:'15151515',
          6:'16161616',7:'17171717',8:'18181818',9:'19191919',10:'0a0a0a0a',
          11:'0b0b0b0b',12:'0c0c0c0c',13:'02020202',14:'22222222',15:'32323232',
          17:'14131211',18:'92121212',19:'02020202',20:'0d0d0d0d',319:'12121212'}
wrong={i:(code,b[i].get('nw'))for i,code in expected.items() if b[i].get('nw')!=code}
print(f'{len(expected)} cause checks, {len(wrong)} failed',flush=True)
assert not wrong,wrong
assert b[0]['rot']=='4' and b[16]['flat']=='0' and 'nw' not in b[16]
def window(e):return e<320 or 640<=e<736 or 900<=e<1076 or 1250<=e<1290
outside=[i for i,r in b.items() if 'nw' in r and not window(i)]
assert not outside,('outside startup/transition window',outside)
assert all(('nw' in r)==(window(i) and int(r['flat'])>0) for i,r in b.items())
assert len(opt)-len(raw)==12*sum('nw' in r for r in b.values())+len(" scene=1/2/1/1/1/1")
assert all(len(line)<=512 for line in opt.splitlines() if ' sky_start ' in line)
assert all(b[i].get('nw')=='12121212' for i in [e for e in b if 50<e<1290 and window(e) and e%4==3])
print('PASS: 5000 quiet menu frames, 1500 synthetic frames,',len(a),'rows,',
      sum('nw' in r for r in b.values()),'annotated flat rows. Baseline digest and device read counts preserved.')
print(opt.splitlines()[-1])

# Backwards-compatible two-log audit. An accepted fresh V2 receipt is
# evidence of a submitted frame, never evidence of displayed HMD pixels.
from audit_v003_sky_receipts import audit
legacy=audit(raw,host)
assert legacy==audit(opt,host)
assert set(legacy)=={'build_pair_checked','totals','matched_per_game_mode','legacy_freshness_unproven'}
def explain(game,host):
    full=audit(game,host,explain_flat=True)
    detail=full.pop('flat_explanation')
    assert full==audit(game,host) and detail['hmd_pixels']=='unverified'
    return detail
summary=explain(opt,host)
assert summary['coverage']['tagged_rows']==165
phases=summary['tagged_rows_by_mode_epoch_mod4']
assert sum(sum(counts) for counts in phases.values())==165
assert phases['16'][:3]==[0,0,0] and phases['16'][3]>0
assert summary['coverage']['unsampled_draws']==1
assert summary['draw_groups'][0]['reason']=='masked:bound_shader'
assert summary['draw_groups'][0]['fresh_v2_draws']>0
assert set(summary['tagged_rows'])=={'fresh_v2_direct','deferred'}
assert not explain(raw,host)['draw_groups']
header,_,fresh,*_=host.splitlines()
line=next(s for s in opt.splitlines() if ' published=3 ' in s)
assert ' nw=12121212' in line and '\t3\t2\t1\t' in fresh
pair=header+'\n'+fresh
unpublished=line.replace(' published=3 ', ' published=0 ').replace('direct=1','direct=0')
assert explain(unpublished,pair)['tagged_rows']=={'not_published':1}
assert explain(unpublished.replace('hold=0','hold=1'),pair)['tagged_rows']=={'held':1}
def fresh_count(g=line,h=pair):
    d=explain(g,h)
    return sum(group['fresh_v2_draws'] for group in d['draw_groups'])
assert fresh_count()==4
assert fresh_count(h=pair.replace('9002\t','8977\t'))==4
assert fresh_count(h=pair.replace('9002\t','9502\t'))==4
for rejected in (fresh,pair+'\n'+header,pair+'\n'+fresh,
        pair.replace('9002\t','8976\t'),pair.replace('9002\t','9503\t'),
        pair.replace('\t3\t2\t1\t','\t3\t1\t1\t'),
        pair.replace('\t0\t1\t0','\t0\t0\t1'),
        pair.replace('projection-direct-safe','fallback-cached-image'),
        pair.replace('b67e7af97096','b'),pair.replace('b67e7af97096','unknown'),
        pair.replace('sky_receipt_v2','sky_receipt').rsplit('\t',2)[0]):
    assert fresh_count(h=rejected)==0,rejected
for rejected in (line+'\n'+line, line+' nw=12121212',line.replace('build=b67e7af97096','build=unknown'),
                 line.replace('direct=1','direct=0'),line.replace('bad=0','bad=1'),line.replace('single=0','single=1'),
                 line.replace('restore=1','restore=0'),line.replace('pending=3','pending=9'),
                 line.replace('hold=0','hold=1'),line.replace('hr=00000000','hr=80000001')):
    assert fresh_count(g=rejected)==0,rejected
for word in ('00000000','1212121f','1212121','1212121z','92121212','52121212','12120012'):
    malformed=explain(line.replace('12121212',word),pair)
    assert malformed['coverage']['invalid_rows']==1 and not malformed['draw_groups'],word
mixed=next(s for s in opt.splitlines() if ' nw=14131211' in s)
assert {g['reason'] for g in explain(mixed,host)['draw_groups']}=={
    'masked:binding_read_failed','masked:bound_shader','masked:missing_fvf','masked:screen_fvf'}
with tempfile.TemporaryDirectory() as t:
    g=Path(t)/'field-game.log';h=Path(t)/'field-host.log'
    g.write_bytes(opt.encode());h.write_bytes(host.encode())
    args=[sys.executable,str(root/'tools/audit_v003_sky_receipts.py'),str(g),str(h)]
    assert json.loads(sp.check_output(args))==json.loads(json.dumps(legacy))
    assert json.loads(sp.check_output(args+['--explain-flat']))['flat_explanation']==summary
print('PASS: legacy report stable. Strict v2 freshness, duplicate/invalid nw, failed pairs, build and tick controls.')
print('Fixture only: %s; %s; mode16 epoch%%4=%s' % (
    summary['draw_groups'][0], summary['tagged_rows'], phases['16']))
