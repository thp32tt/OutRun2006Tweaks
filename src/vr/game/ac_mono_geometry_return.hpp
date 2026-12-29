#pragma once
#include "external_car_texture_alias.hpp"

namespace OutRunVR::DinoSidecar {
// Eligible only *after* a complete, owned KN5 raster and successful Apply.
// Never accept an unknown third binding or a synthetic/unchecked saved identity.
// Exact here describes this ONE bank, not an all-state commit: caller must still
// run the unmodified retained whole-device joint readbacks before AND after release.
template<class VB,class IB,class Current,class Stream,class Index,class Freq,class Write,class Report>
ExternalTextureRestoreResult ReturnMonoGeometry(const ExternalGeometryIdentity<VB,IB>& stock,
    const ExternalGeometryIdentity<VB,IB>& last,Current current,Stream stream,Index index,
    Freq freq,Write write,Report& info,ExternalGeometryIdentity<VB,IB>* verified=nullptr,
    bool privateNullStrideOnly=false) noexcept {
    using R=ExternalTextureRestoreResult;
    info={};
    if(verified)*verified=stock;
    info.stockNull=stock.vertex?0u:1u;
    info.stockStride=stock.stride;info.lastStride=last.stride;
    if(!last.vertex||!last.index||!current()){info.stage="NO_OWNER";return R::Dirty;}
    ExternalGeometryRead<VB,IB> snap;
    if(!snap.Capture(current,stream,index,freq)){info.stage="PROBE_FAILED";return R::Dirty;}
    const auto observed=snap.value;info.observedStride=observed.stride;
    const auto classify=[&](unsigned bit,auto actual,auto expected,auto ours){
        if(actual!=expected){info.delta|=bit;if(actual!=ours)info.foreign|=bit;}
    };
    classify(1,observed.vertex,stock.vertex,last.vertex);
    classify(2,observed.index,stock.index,last.index);
    classify(4,observed.offset,stock.offset,last.offset);
    classify(8,observed.stride,stock.stride,last.stride);
    classify(16,observed.freq0,stock.freq0,last.freq0);
    classify(32,observed.freq1,stock.freq1,last.freq1);
    snap.Release(); // stock/mesh resources remain independently retained by their owners
    if(!current()){info.stage="OWNER_LOST";return R::Dirty;}
    if(info.foreign){info.stage="FOREIGN";return R::Dirty;}
    if(!info.delta){info.stage="EXACT";return R::Exact;}
    // The private stereo exception is intentionally narrower than desktop:
    // no other known setter repair and no bound buffer ever earns success.
    if(privateNullStrideOnly&&(stock.vertex||observed.vertex||info.delta!=8u)){
        info.stage="PRIVATE_OTHER_STATE";return R::Dirty;
    }
    // The probe's Release may re-enter. Before writing, the observed physical
    // state still has to belong to this exact transaction. Setters are guarded
    // separately in production, so a reset cannot make us write the next owner.
    if(!VerifyExternalGeometry(observed,current,stream,index,freq)){
        info.stage="PROBE_CHANGED";return R::Dirty;
    }
    if(!current()||!write(stock)||!current()){info.stage="REBIND_FAILED";return R::Dirty;}
    ExternalGeometryRead<VB,IB> readback;
    if(!readback.Capture(current,stream,index,freq)){
        info.stage="READBACK_FAILED";return R::Dirty;
    }
    const auto returned=readback.value;
    info.returnedNull=returned.vertex?0u:1u;
    info.returnedStride=returned.stride;
    readback.Release();
    if(!current()){info.stage="OWNER_LOST";return R::Dirty;}
    if(returned.Same(stock)){
        info.corrected=true;info.stage="REBIND_VERIFIED";return R::Exact;
    }
    // D3D9 leaves the last stream stride/offset dormant when SetStreamSource
    // unbinds the VB. A NULL buffer reads no vertices, and the next nonnull
    // SetStreamSource supplies its own stride. Never bind a temporary buffer,
    // accept an unknown stride, relax an active VB, or forgive other fields.
    // This exact observed drift is allowed only for an owned complete
    // body draw whose original and returned VB are both NULL and whose
    // entire transaction verifies this separately witnessed return target.
    if(verified&&!stock.vertex&&!returned.vertex&&info.delta==8u&&!info.foreign&&
        returned.stride==last.stride){
        auto expected=stock;expected.stride=returned.stride;
        if(returned.Same(expected)&&VerifyExternalGeometry(expected,current,stream,index,freq)){
            *verified=expected;info.corrected=info.dormantStride=true;
            info.stage="NULL_STRIDE_VERIFIED";return R::Exact;
        }
    }
    info.stage="READBACK_FAILED";return R::Dirty;
}
} // namespace OutRunVR::DinoSidecar
