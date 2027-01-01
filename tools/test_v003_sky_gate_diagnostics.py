#!/usr/bin/env python3
"""Preserve the RC4 policy; isolate distinct causes behind the same field pattern.
Uses actual R26/R7 admission and receipt-completion code. D3D/game inputs modeled.
Copy this plus the three matching fixture files onto the original RC4 to obtain
the same admission decisions but no detailed gate records (negative control).
"""
from test_v003_sky_siblings import stubs,native,body,extra,root
import subprocess, tempfile, os
from pathlib import Path

# Model the actual SetVertexShader change: tracked and physical both agree.
old='*p=(fault==MissingShader||fault==DeviceError)?nullptr:(fault==WrongShader?&other:&vs);'
assert old in stubs
stubs=stubs.replace(old,'*p=(fault==MissingShader||fault==DeviceError)?nullptr:(fault==WrongShader?&other:reinterpret_cast<IDirect3DVertexShader9*>(CurrentVertexShaderIdentity.load()));')
new_probe='void LateGate(' in (root/'src/vr/game/field_start_evidence.hpp').read_text()
core=extra[:extra.index('int main(){')]
old='const int result=R27GuardWorldEffect(&device,render,legacy);'
assert old in core
core=core.replace(old,old+'''
    OutRunVR::FieldSky::StartTrace.Draw("STEREO_PAIR",true,draw.worldStereo,false,7746,
        true,0,rightDrawAttempted,rightHr,restoreOk,CurrentVertexShaderIdentity,draw.worldStereo?0u:2u);
''')
scenario=r"""
int main(){
    using OutRunVR::SkySibling::Scope;
    auto& trace=OutRunVR::FieldSky::StartTrace;
    std::string log; unsigned caseid=0, result[8]{};
    const auto unknown=[&](unsigned serial,unsigned prim){
#if NEW_PROBE
        trace.Scene("STEREO_PAIR",false,true,0,true,0,true,true,serial,2u,4u,prim);
#else
        trace.Scene("STEREO_PAIR",false,true,0,true,0,true,true);
        (void)serial;(void)prim;
#endif
    };
    for(unsigned c=0;c<8;++c){
        trace.Source(13,1,0,0,0,0,0,0);unsigned prior=got;
        {
            Scope owner(true);reset();one(81,true,c==5?2:0);
            switch(c){
            case 0: // a real binding change with live shader/serial both valid
                CurrentVertexShaderIdentity=reinterpret_cast<std::uintptr_t>(&other);++VertexShaderSerial;
                for(unsigned d=82;d<=84;++d)one(d,false);
                break;
            case 1: // intervening (not sky) physical draw breaks consecutive chain
                unknown(82,12);
                for(unsigned d=83;d<=85;++d)one(d,false);
                break;
            case 2: { // exact WORLD_SKY under a different source owner
                Scope otherOwner(true);for(unsigned d=82;d<=84;++d)one(d,false);
                break;
            }
            case 3: InvalidateVerifiedWvp();for(unsigned d=82;d<=84;++d)one(d,false);break;
            case 4: for(unsigned d=82;d<=84;++d)one(d,true);break;
            case 5: for(unsigned d=82;d<=84;++d)one(d,false);break; // failed restore
            case 6: ++LensCentreUploadGeneration;for(unsigned d=82;d<=84;++d)one(d,false);break;
            case 7: ++LatchedPoseEpoch;for(unsigned d=82;d<=84;++d)one(d,false);break;
            }
            unknown(90,44); if(c!=1)unknown(91,180);
        }
        result[caseid++]=got-prior;
        trace.Finish(c,c,13,c+1,7746,0,0,true,true,false,false,"fixture",
            [&](const char* text,std::size_t n){ assert(n<=4096);log.append(text,n);});
    }
    for(unsigned i=0;i<8;++i)assert(result[i]==(i==4?4u:1u));
    assert(nativeCalls==32&&!fails);
    std::printf("%s",log.c_str());
#if NEW_PROBE
    trace.DiscardOpenFrame();
    // Stress observation pressure and reset behavior; ordinary sky_start
    // records must all survive. Never flush more than the real sink accepts.
    log.clear();
    for(unsigned f=0;f<8;++f){
        trace.Source(13,1,0,0,0,0,0,0);
        for(unsigned j=0;j<20;++j){
            trace.LateGate(4000000000ULL,4000000001ULL+j,2u,j,j,31u);
            trace.LatePair(4000000001ULL+j,4000000001ULL+j,255u,7u);
            unknown(4000000001ULL+j,65535u);
        }
        trace.Finish(f+8,f+8,13,f+9,7746,0,0,true,true,false,false,"fixture",
            [&](const char* text,std::size_t n){assert(n<=4096);log.append(text,n);});
    }
    std::printf("%s",log.c_str());
#endif
}
"""
with tempfile.TemporaryDirectory() as t:
    cpp=Path(t)/'detail.cpp'; exe=cpp.with_suffix('')
    cpp.write_text(stubs+native+body+core+scenario)
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-DOUTRUN_VR_R26_HUD_COMPARE=1',f'-DNEW_PROBE={int(new_probe)}','-I',str(root/'src'),str(cpp),'-o',str(exe)],check=True)
    out=subprocess.check_output([exe],text=True)
rows={}
probes={}
for line in out.splitlines():
    fields=dict(x.split('=',1) for x in line.split() if '=' in x)
    (probes if ' sky_gate ' in line else rows)[int(fields['epoch'])]=fields
assert len(rows)==(16 if new_probe else 8)
for i in range(8):
    row=rows[i]
    assert (row['rot'],row['flat'])==('4','0') if i==4 else (row['rot'],row['flat'])==('1','3')
if not new_probe:
    assert not probes
    print("RC4 negative control: seven 1/3 and one 4/0 sample; detail records=0 (no discrimination).")
else:
    assert len(probes)==16
    for i,reason in enumerate([2,8,8,1,0,8,5,7]):
        recs=[tuple(x.split(',')) for x in probes[i]['gates'].split(';')]
        codes=[int(rec[2],16)>>24 for rec in recs]
        assert codes==([0,128]*4 if i==4 else [0,128]+[reason]*3),(i,codes)
        pairs=[int(x.split(',')[2],16) for x in probes[i]['pairs'].split(';')]
        assert pairs==([0xff07]*4 if i==4 else [0xde03] if i==5 else [0xff07]),(i,pairs)
        assert len(probes[i]['unknown'].split(';'))==2
    # Gaps versus different-owner scope: same code, different exact bits.
    state=lambda i:int(probes[i]['gates'].split(';')[2].split(',')[2],16)&0xff
    assert state(1)&0x0f==0x0f and not state(1)&0x10 and state(2)==0x21,(state(1),state(2))
    assert all(probes[f]['overflow']=='12/16/16' and len(probes[f]['gates'].split(';'))==8 and len(probes[f]['pairs'].split(';'))==4 and len(probes[f]['unknown'].split(';'))==4 for f in range(8,16))
    print("PASS: 32 native-admission calls retained; seven mixed/one clean, all distinct gate causes; scope-gap vs wrong-owner, exact pair completion and unknown draw topology; 8 pressure rows no drops or overlong writes.")

if new_probe:
    from audit_v003_sky_gate import decode
    stamp='0123456789ab'
    row=f'tick=10 sky_start epoch=1 mode=13 build={stamp} published=7 pending=7 direct=1 eligible=1 hold=0 defer=0 bad=0 single=0 eyes=3 restore=1 failure=0 hr=00000000 rot=1 flat=3'
    gate=f'tick=10 sky_gate epoch=1 mode=13 build={stamp} gates=80,81,000101e7;80,82,020202ef pairs=81,81,ff07 unknown=85,2,4,180 overflow=0/0/0'
    host=f'9\tstart\t{stamp}\n11\tsky_receipt_v2\t13\t0\t1\t1\t1\t7\t2\t1\tprojection-direct-r32-fast\t0\t1\t0'
    x=decode(gate+ '\n' +row,host)
    assert x['groups']['13/mixed/fresh']['gates']['R26:shader_epoch']==1
    assert x['groups']['13/mixed/fresh']['unknown']['DrawIndexedPrimitive/topology4/primitives180']==1
    assert decode(row,host)['mixed_rows_without_detail']==1
    assert decode(row+ '\n' +gate+ '\n' +gate,host)['malformed_or_duplicate_records']==1
    try:decode(row+ '\n' +gate,host.replace(stamp,'wrong'))
    except ValueError:pass
    else:raise AssertionError('mismatched stamps accepted')
    print('PASS strict exact-build/epoch gate join, fresh V2 receipt, duplicate/missing/mismatched controls.')
