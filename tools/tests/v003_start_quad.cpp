// The same header used by the Windows release host, with POD stand-ins for XR.
#include <cassert>
#include <iostream>
#include <cstdint>
using XrSession = int;
using XrSpace = int;
using XrSwapchain = int;
using XrTime = std::int64_t;
using XrResult = int;
constexpr int XR_TYPE_COMPOSITION_LAYER_QUAD=7, XR_EYE_VISIBILITY_BOTH=0,
              XR_NULL_HANDLE=0, XR_SUCCESS=0;
struct XrCompositionLayerQuad {
    int type{XR_TYPE_COMPOSITION_LAYER_QUAD};
    const void* next{};
    int space{2}, eyeVisibility{XR_EYE_VISIBILITY_BOTH};
    struct {int swapchain{3},imageArrayIndex{};} subImage;
    float pose{0.212f},size{1.5f};
};
#include "runtime/startup_menu_quad.hpp"
using namespace OutRunVrStartupQuad;

int main() {
    int a=1,b=2;
    ImageReceipt image;
    assert(!image.serial);
    image.Acquired();assert(!image.serial);image.Released();
    const auto release = image.serial;
    assert(release);
    Tick menu{1,2,3,&a,&b,10,2,release,42,5,229125,1000000000,true};
    XrCompositionLayerQuad quad{}, out{};
    Receipt receipt{XR_SUCCESS,77,78,true,true,true,0,0};
    auto seed = [&](Tick t, XrCompositionLayerQuad q, Receipt r) {
        Bridge bridge;
        bridge.Observe(t,q,r,true,false);
        return bridge;
    };
    auto next = menu;
    next.nowMs += 171; next.displayTime += 171000000;
    auto bridge = seed(menu,quad,receipt);
    quad.pose=0.9f;quad.size=3.f; // Overwrite the producer's stack copy.
    assert(bridge.TryHold(next,78,out));
    assert(out.pose==.212f && out.size==1.5f && out.space==2 && out.subImage.swapchain==3);
    quad={};
    auto held=receipt;held.before=78;held.after=79;
    bridge.Observe(next,out,held,false,true);
    Tick late=next;late.nowMs=menu.nowMs+499;late.displayTime=menu.displayTime+499999999;
    assert(bridge.TryHold(late,79,out));
    auto expired=late;expired.nowMs++;
    assert(!bridge.TryHold(expired,79,out));
    expired=late;expired.displayTime++;
    assert(!bridge.TryHold(expired,79,out));
    for(int i=0;i<16;i++){
        auto t=next;
        switch(i){
        case 0:t.session++;break;case 1:t.local++;break;case 2:t.chain++;break;
        case 3:t.device=&b;break;case 4:t.context=&a;break;case 5:t.basis++;break;
        case 6:t.output++;break;case 7:t.release++;break;case 8:t.pid++;break;case 9:t.run++;break;
        case 10:t.nowMs=menu.nowMs-1;break;case 11:t.displayTime=menu.displayTime;break;
        case 12:t.eligible=false;break;case 13:t.release=0;break;
        case 14:t.nowMs=next.nowMs-1;break;case 15:t.displayTime=next.displayTime-1;break;
        }
        assert(!bridge.TryHold(t,79,out));
    }
    assert(!bridge.TryHold(late,80,out)); // another submission intervened
    for(int i=0;i<8;i++){
        auto r=receipt;
        switch(i){
        case 0:r.result=-1;break;case 1:r.result=1;break;case 2:r.after=r.before;break;
        case 3:r.layer=false;break;case 4:r.local=false;break;case 5:r.samePath=false;break;
        case 6:r.frameId=42;break;case 7:r.source=2;break;
        }
        auto b0=seed(menu,quad,r);
        assert(!b0.TryHold(next,r.after,out));
        auto b1=seed(menu,quad,receipt);
        r.before++;r.after++;
        b1.Observe(next,quad,r,false,true);
        assert(!b1.TryHold(late,r.after,out));
    }
    for(int i=0;i<6;i++){
        auto q=quad;
        switch(i){
        case 0:q.next=&a;break;case 1:q.space++;break;case 2:q.subImage.swapchain++;break;
        case 3:q.eyeVisibility++;break;case 4:q.type++;break;case 5:q.subImage.imageArrayIndex++;break;
        }
        assert(!seed(menu,q,receipt).TryHold(next,78,out));
    }
    auto hidden=menu;hidden.eligible=false;
    assert(!seed(hidden,quad,receipt).TryHold(next,78,out));
    for(int i=0;i<5;i++){
        auto terminal=seed(menu,quad,receipt);
        auto r=held;
        if(i==0){r.frameId=46;r.source=2;} // first stereo
        if(i==1)r.layer=false; // hidden
        if(i==2)r.samePath=false; // fallback
        if(i==3)terminal.Reset(); // session/focus event
        terminal.Observe(next,quad,r,false,i==3);
        assert(!terminal.TryHold(late,79,out)); // no re-entry after interruption
    }
    image.Acquired();next.release=image.serial;assert(!next.release);
    assert(!seed(menu,quad,receipt).TryHold(next,78,out));
    image.Released();next.release=image.serial;assert(next.release!=release);
    assert(!seed(menu,quad,receipt).TryHold(next,78,out));
    auto once=seed(menu,quad,receipt);
    auto v=menu;
    for(unsigned i=1;i<=60;i++){
        v.nowMs=menu.nowMs+i*1000/120;
        v.displayTime=menu.displayTime+std::int64_t(i)*1000000000/120;
        assert(once.TryHold(v,77+i,out)==(i<60));
        once.Observe(v,quad,Receipt{0,77+i,78+i,true,true,true,0,0},false,true);
    }
    assert(!once.Armed());
    std::cout << "PASS: last exact LOCAL quad, serial and release ownership; 120Hz 500ms deadline; failed, hidden, changed origin/device and first stereo retire hold\n";
}
