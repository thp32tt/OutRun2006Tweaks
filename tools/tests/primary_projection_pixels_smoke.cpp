// The Python driver extracts the compiled host functions into the .inl files.
// Only the D3D/OpenXR boundary is simulated; no hardware acceptance implied.
#include <array>
#include <cassert>
#include <cstdint>
#include <vector>
#include <string>
#include <stdexcept>
#include "runtime/primary_projection_pixels.hpp"
#include "runtime/theater_image_receipt.hpp"
#include "runtime/projection_pair_pipeline.hpp"

using XrSwapchain = unsigned;
using XrResult = int;
constexpr int XR_SUCCESS = 0, XR_TIMEOUT_EXPIRED = 1, XR_SESSION_LOSS_PENDING = 3;
constexpr bool XR_FAILED(int r) { return r < 0; }
constexpr bool XR_SUCCEEDED(int r) { return r >= 0; }
enum DXGI_FORMAT { DXGI_FORMAT_UNKNOWN, COLOR };
constexpr int XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW = 1,
    XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO = 2, XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO = 3,
    XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO = 4, XR_INFINITE_DURATION = -1;
struct XrSwapchainImageWaitInfo { int type; int timeout{}; };
struct XrSwapchainImageAcquireInfo { int type; };
struct XrSwapchainImageReleaseInfo { int type; };
struct XrView { int pose = 11, fov = 12; };
struct XrCompositionLayerProjectionView {
    int type{}, pose{}, fov{};
    struct { XrSwapchain swapchain{}; struct { std::array<int,2> offset, extent; } imageRect;
        unsigned imageArrayIndex{}; } subImage{};
};
struct UvRect { float x,y,w,h; };
struct ID3D11ShaderResourceView {};
struct ID3D11RenderTargetView { int color = -1; };
struct SwapchainSet {
    OutRunVrStartupQuad::ImageReceipt imageReceipt{};
    XrSwapchain handle = 7;
    unsigned width = 128, height = 128;
    std::vector<std::array<ID3D11RenderTargetView*,2>> rtvs;
};
struct Runtime {
    int released = -1, acquired = -1;
    bool waited = false, acquireFail = false, waitFail = false, releaseFail = false, badIndex = false;
    unsigned releases = 0;
    int acquireResult = 0, waitResult = 0, releaseResult = 0;
} xr;
int xrAcquireSwapchainImage(XrSwapchain, XrSwapchainImageAcquireInfo*, std::uint32_t* image) {
    assert(xr.acquired < 0 && !xr.waited);
    if (xr.acquireFail) return -1;
    xr.acquired = (xr.released + 1) % 2;
    *image = xr.badIndex ? 99u : static_cast<unsigned>(xr.acquired);
    return xr.acquireResult;
}
int xrWaitSwapchainImage(XrSwapchain, XrSwapchainImageWaitInfo*) {
    assert(xr.acquired >= 0 && !xr.waited);
    if (xr.waitFail) return -1;
    if (xr.waitResult == XR_TIMEOUT_EXPIRED) return xr.waitResult;
    xr.waited = true;
    return xr.waitResult;
}
int xrReleaseSwapchainImage(XrSwapchain, XrSwapchainImageReleaseInfo*) {
    assert(xr.acquired >= 0 && xr.waited);
    if (xr.releaseFail) return -1;
    xr.released = xr.acquired; xr.acquired = -1; xr.waited = false; ++xr.releases;
    return xr.releaseResult;
}
void CheckXr(int ret, const char*) { if (ret < 0) throw ret; }
struct Context {
    bool bound = false;
    void PSSetShaderResources(int,int,ID3D11ShaderResourceView**) {}
    void OMSetRenderTargets(int,ID3D11RenderTargetView**,void*) { bound = false; }
};
struct StereoCompositor {
    bool directFrameValid_ = false, haveSource = true, leftOk = true, rightOk = true;
    Context context{}, *context_ = &context;
    ID3D11ShaderResourceView srv{}, *stereoSourceSrv_ = &srv;
    DXGI_FORMAT stereoSourceFormat_ = COLOR;
    SwapchainSet projection_, theater_;
    ID3D11RenderTargetView surfaces[2][2]{};
    int color = 0;
    StereoCompositor() {
        for (auto& pair : surfaces) projection_.rtvs.push_back({&pair[0],&pair[1]});
    }
    bool HasStereoSource() const { return haveSource; }
    bool GetStereoSourceGameUv(UvRect& uv, bool) { uv = {0,0,1,1}; return true; }
    bool RenderTo(ID3D11RenderTargetView* target, unsigned,unsigned,UvRect,
        ID3D11ShaderResourceView*,DXGI_FORMAT,int eye,bool=false,bool defer=false) {
        assert(xr.waited && target == &surfaces[xr.acquired][eye]);
        if (!(eye ? rightOk : leftOk)) return false;
        target->color = color;
        context.bound = defer;
        return true;
    }
#include "primary-acquire-release.inl"
};
struct { bool valid{}; ID3D11ShaderResourceView* srv[2]{}; DXGI_FORMAT format{}; } R23DirectHold;
namespace OutRunVrR23VerifiedBundle { enum class SourceKind { DirectGpu, ClassicSbs }; }
struct {
    void TryConsume(Context*) {}
    template<typename... Args> void ScheduleProjection(Args&&...) {}
} R23Pixels;
#include "primary-render.inl"

namespace Alternate {
constexpr int SwapchainImageWaitBudgetNs = 5000000;
struct Swapchain {
    XrSwapchain handle = 8;
    bool acquired{}, waited{}, acquireFaulted{}, waitFaulted{}, releaseFaulted{};
    bool visibleCacheOwned = true;
    std::uint32_t acquiredImage{}, generation = 3, committedGeneration = 3;
    std::uint64_t capturedPixelGeneration{}; // desktop-specific stamp is independent
};
#include "alternate-acquire-release.inl"
}

int main() {
    auto& proof = OutRunVrPrimaryProjection::Pixels<XrSwapchain>;
    StereoCompositor c;
    std::array<XrView,2> views{};
    std::array<XrCompositionLayerProjectionView,2> output{};
    auto draw = [&](int color) {
        c.color = color;
        return R23RenderProjection(c,views,output,color,color);
    };
    assert(draw(1));
    const auto metadata = output;
    const auto first = proof.serial;
    auto owns = [&](std::uint64_t stamp) {
        return proof.Matches(stamp, metadata[0].subImage.swapchain, metadata[1].subImage.swapchain);
    };
    auto displayed = [&](int eye) { return c.surfaces[xr.released][eye].color; };
    assert(owns(first) && displayed(0)==1 && displayed(1)==1);
    c.haveSource = false;
    assert(!draw(2) && owns(first) && xr.releases==1); // pre-acquire rejection preserves
    c.haveSource = true; xr.acquireFail = true;
    try { draw(2); assert(false); } catch (...) {}
    assert(owns(first)); xr.acquireFail = false;
    c.rightOk = false;
    assert(!draw(2) && !c.context.bound && xr.releases==2);
    // Both saved subImages still name the same handle/slices, but only the
    // LEFT pixel is a new game color. The old metadata cannot rescue the pair.
    assert(displayed(0)==2 && displayed(1)==-1 && !owns(first) && !owns(proof.serial));
    c.rightOk = true; assert(draw(3));
    assert(!owns(first) && owns(proof.serial) && displayed(0)==3 && displayed(1)==3);
    auto good = proof.serial;
    c.leftOk = false; assert(!draw(4) && !owns(good) && !owns(proof.serial));
    c.leftOk = true; assert(draw(5)); good = proof.serial;
    xr.badIndex = true; assert(!draw(6) && !owns(good) && xr.acquired < 0);
    xr.badIndex = false; assert(draw(7)); good = proof.serial;
    xr.releaseFail = true;
    try { draw(8); assert(false); } catch (...) {}
    assert(xr.waited && !owns(good) && !owns(proof.serial)); // no fake release/retry
    xr = {}; // existing host terminates the session on hard XR failure
    assert(draw(9)); good = proof.serial;
    assert(!proof.Matches(good, c.projection_.handle, 123));
    xr.waitFail = true;
    try { draw(10); assert(false); } catch (...) {}
    assert(xr.acquired >= 0 && !xr.waited && xr.releases==1 && !owns(good));
    for (int step = 0; step < 3; ++step) {
        xr = {}; assert(draw(11)); good = proof.serial;
        (step==0 ? xr.acquireResult : step==1 ? xr.waitResult : xr.releaseResult) = XR_SESSION_LOSS_PENDING;
        try { draw(12); assert(false); } catch (...) {}
        assert(!owns(good) && !owns(proof.serial)); // simulated success during session loss is not pixel evidence
        assert(xr.releases == (step == 2 ? 2u : 1u));
    }
    xr = {}; assert(draw(11)); good = proof.serial;
    std::uint32_t image = 0;
    c.Acquire(c.projection_,image); c.Release(c.projection_); // alternate writer, no gameplay proof
    assert(!owns(good) && !owns(proof.serial));

    // Run the exact shared primary acquire/wait/release with two distinct
    // handles. Only the theater writer can revoke or issue a menu receipt.
    c.theater_.handle = 9;
    auto& menu = c.theater_.imageReceipt;
    xr = {}; c.Acquire(c.theater_, image); assert(menu.serial == 0);
    c.Release(c.theater_); const auto menuId = menu.serial;
    xr = {}; assert(menuId && draw(13) && menu.serial == menuId);
    good = proof.serial;
    for (int step=0; step<4; ++step) {
        xr = {};
        if (step == 0) xr.acquireFail = true;
        if (step == 1) xr.waitFail = true;
        if (step == 2) xr.releaseResult = XR_SESSION_LOSS_PENDING;
        if (step == 3) xr.releaseFail = true;
        try {
            c.Acquire(c.theater_, image);
            assert(!menu.serial);
            c.Release(c.theater_);
            assert(false);
        } catch (const std::runtime_error&) {}
        assert(owns(good));
        assert(menu.serial == (step == 0 ? menuId : 0));
    }
    xr = {}; c.Acquire(c.theater_, image); c.Release(c.theater_);
    assert(owns(good) && menu.serial && menu.serial != menuId);

    // Exercise the checked R19/R24 fallback ownership path independently. A
    // different writer's full successful release cannot resurrect R24 provenance.
    for (int step = 0; step < 6; ++step) {
        Alternate::Swapchain alt;
        xr = {};
        if (step == 0) {
            xr.acquireFail = true;
            assert(!Acquire(alt,image) && alt.visibleCacheOwned && !alt.acquired);
            continue;
        }
        if (step == 1) xr.acquireResult = XR_SESSION_LOSS_PENDING;
        if (step == 2) xr.waitResult = XR_SESSION_LOSS_PENDING;
        if (step == 3) xr.waitResult = XR_TIMEOUT_EXPIRED;
        bool ready = Acquire(alt,image);
        assert(!alt.visibleCacheOwned);
        if (step == 1 || step == 2) {
            assert(!ready && alt.acquired && alt.waited == (step==2) &&
                alt.committedGeneration==0 && xr.releases==0);
            continue;
        }
        if (step == 3) {
            assert(!ready && alt.acquired && !alt.waited);
            xr.waitResult = 0; ready = Acquire(alt,image);
        }
        assert(ready && alt.acquired && alt.waited);
        if (step == 4) xr.releaseResult = XR_SESSION_LOSS_PENDING;
        assert(Release(alt,true) == (step != 4));
        assert(!alt.visibleCacheOwned && !alt.acquired && !alt.waited &&
            alt.releaseFaulted == (step==4) && alt.committedGeneration == (step==4 ? 0u : 3u));
    }
}
