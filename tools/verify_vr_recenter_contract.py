#!/usr/bin/env python3
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]

R26_PATH = ROOT / "vrhost/src/runtime/r26_recenter_hardening.hpp"
IPC_PATH = ROOT / "src/vr/ipc/recenter_request.hpp"
MAIN_PATH = ROOT / "vrhost/src/main_r23.cpp"
R32_PATH = ROOT / "vrhost/src/runtime/r32_direct_submit.hpp"
API_PATH = ROOT / "vrhost/src/runtime/openxr_api_compat.hpp"


def load(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8")
    except OSError as exc:
        print(f"recenter contract missing {path.relative_to(ROOT)}: {exc}", file=sys.stderr)
        raise SystemExit(1)


def fail(message: str) -> None:
    print(f"VR recenter lifecycle contract FAILED: {message}", file=sys.stderr)
    raise SystemExit(1)


def body(source: str, marker: str) -> str:
    start = source.find(marker)
    if start < 0:
        fail(f"missing function marker: {marker}")
    brace = source.find("{", start)
    if brace < 0:
        fail(f"missing body for: {marker}")
    depth = 0
    for index in range(brace, len(source)):
        ch = source[index]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
    fail(f"unterminated body for: {marker}")
    return ""


def require(source: str, label: str, *markers: str) -> None:
    for marker in markers:
        if marker not in source:
            fail(f"{label} missing: {marker}")


def forbid(source: str, label: str, *markers: str) -> None:
    for marker in markers:
        if marker in source:
            fail(f"{label} regained forbidden marker: {marker}")


def require_order(source: str, label: str, *markers: str) -> None:
    positions = [source.find(marker) for marker in markers]
    if min(positions) < 0:
        missing = [marker for marker, pos in zip(markers, positions) if pos < 0]
        fail(f"{label} missing ordered markers: {missing}")
    if positions != sorted(positions):
        fail(f"{label} order changed: {markers}")


r26 = load(R26_PATH)
ipc = load(IPC_PATH)
main = load(MAIN_PATH)
r32 = load(R32_PATH)
api = load(API_PATH)

publish = body(ipc, "LONG Publish() noexcept")
require_order(
    publish,
    "recenter IPC coherent publication",
    "InterlockedExchange(&state_->requesterPid, 0)",
    "const LONG requestId = InterlockedIncrement(&state_->requestId)",
    "static_cast<LONG>(GetCurrentProcessId())",
    "return requestId;",
)
pending_ipc = body(ipc, "bool Pending(LONG& requestId, DWORD& requesterPid) noexcept")
published_pid_start = pending_ipc.find(
    "const DWORD publishedPid = static_cast<DWORD>(")
if published_pid_start < 0:
    fail("recenter IPC publication sentinel missing")
published_pid_block = pending_ipc[published_pid_start:]
require_order(
    published_pid_block,
    "recenter IPC publication sentinel",
    "const DWORD publishedPid = static_cast<DWORD>(",
    "InterlockedCompareExchange(&state_->requesterPid, 0, 0)",
    "if (publishedPid == 0)",
    "const LONG requestedAfter = InterlockedCompareExchange(",
    "&state_->requestId, 0, 0",
    "if (requestedAfter != requested)",
    "requestId = requested;",
    "requesterPid = publishedPid;",
    "return true;",
)

requeue_received = body(ipc, "bool RequeueReceived(LONG requestId) noexcept")
require_order(
    requeue_received,
    "accepted recenter IPC requeue",
    "if (requestId == 0 || !Ensure())",
    "InterlockedCompareExchange(",
    "&state_->requestId, 0, 0",
    "if (requested != requestId)",
    "&state_->receivedId, 0, requestId",
)

queue = body(r26, "inline void QueueApplicationRecenter(std::uint32_t source) noexcept")
require_order(
    queue,
    "queue recenter source ownership",
    "PendingApplicationRecenterSources.fetch_or(",
    "source, std::memory_order_acq_rel",
    "PendingApplicationRecenter.store(true, std::memory_order_release)",
    "InvalidateFallbackAnchor();",
)

apply = body(r26, "inline bool ApplyPendingApplicationRecenter(")
require_order(
    apply,
    "accepted game request revalidation before LOCAL mutation",
    "PendingApplicationRecenterSources.load(std::memory_order_acquire)",
    "PendingGameRequestId.load(std::memory_order_acquire)",
    "PendingGameRequestOwnedByCurrentProcess(requestId)",
    "const bool applyManual = gameOwned && (pendingSources & ApplicationRecenterSourceGame) != 0;",
    "if (!applyManual && !(focusPending && automaticFocusVisible))",
    "const XrSpace base =",
)
require(
    apply,
    "application LOCAL recenter",
    "OutRunVrFinalTest::BaseLocalSpace != XR_NULL_HANDLE",
    "::xrLocateSpace(viewSpace, base, displayTime, &location)",
    "XR_SPACE_LOCATION_ORIENTATION_VALID_BIT",
    "XR_SPACE_LOCATION_POSITION_VALID_BIT",
    "create.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL",
    "create.poseInReferenceSpace = location.pose",
    "::xrCreateReferenceSpace(session, &create, &recentered)",
    "OutRunVrFinalTest::LocalSpace = recentered",
    "ApplicationSpaceGeneration.fetch_add(1, std::memory_order_acq_rel)",
    "PendingGameTargetGeneration.store(gameOwned ? generation : 0,",
    "remaining |= ApplicationRecenterSourceGame;",
    "PendingApplicationRecenterSources.store(remaining, std::memory_order_release)",
    "if (previous != XR_NULL_HANDLE && previous != base)",
    "::xrDestroySpace(previous)",
)
require_order(
    apply,
    "application LOCAL publication",
    "::xrCreateReferenceSpace(session, &create, &recentered)",
    "localSpace = recentered",
    "OutRunVrFinalTest::LocalSpace = recentered",
    "ApplicationSpaceGeneration.fetch_add(1, std::memory_order_acq_rel)",
    "PendingApplicationRecenter.store(remaining != 0, std::memory_order_release)",
    "InvalidateFallbackAnchor();",
    "::xrDestroySpace(previous)",
)

requester_owner = body(
    r26, "inline bool RequesterMatchesCurrentGameProcess(")
require_order(
    requester_owner,
    "game recenter requester process ownership",
    "OutRunVrSbsCaptureOverride::FindGamePid()",
    "requesterPid != 0",
    "currentGamePid != 0",
    "requesterPid == currentGamePid",
)
discard_stale = body(r26, "inline void DiscardStaleGameRequest(")
require_order(
    discard_stale,
    "stale game recenter request disposal",
    "channel.MarkReceived(requestId);",
    "++StaleGameRequestsDropped;",
    "FirstStaleGameRequestLogged = true;",
)

poll = body(r26, "inline XrResult XRAPI_CALL PollEvent(")
require_order(
    poll,
    "game recenter requester validation before ownership",
    "if (channel.Pending(requestId, requesterPid))",
    "std::lock_guard<std::mutex> lock(GameOwnershipMutex);",
    "if (HostExiting || !channel.Pending(requestId, requesterPid))",
    "DWORD currentGamePid = 0;",
    "if (!RequesterMatchesCurrentGameProcess(",
    "if (!requesterPid || currentGamePid != 0)",
    "DiscardStaleGameRequest(",
    "PendingGameRequesterPid.store(",
)
require_order(
    poll,
    "game recenter receive",
    "PendingGameRequesterPid.store(",
    "PendingGameTargetGeneration.store(",
    "PendingGameRequestId.store(",
    "requestId, std::memory_order_release);",
    "QueueApplicationRecenter(ApplicationRecenterSourceGame);",
    "WriteSyntheticLocalChange(eventData, XR_NULL_HANDLE);",
    "channel.MarkReceived(requestId);",
    "++GameRequestsReceived;",
)
focus_start = poll.find("if (PendingFocusRecenter && eventData)")
focus_end = poll.find("const XrResult result = ::xrPollEvent", focus_start)
if focus_start < 0 or focus_end <= focus_start:
    fail("focus recenter synthesis block missing")
focus_block = poll[focus_start:focus_end]
require_order(
    focus_block,
    "focus recenter synthesis",
    "if (PendingFocusRecenter && eventData)",
    "QueueApplicationRecenter(ApplicationRecenterSourceFocus);",
    "WriteSyntheticLocalChange(eventData, PendingFocusSession);",
    "PendingFocusRecenter = false;",
    "PendingFocusSession = XR_NULL_HANDLE;",
)
require(
    poll,
    "runtime reference-space normalization",
    "XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING",

)
forbid(
    poll, "no early runtime anchor retirement before changeTime",
    "InvalidateFallbackAnchor();", "change->referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL",
)
require(
    main, "retain immediate and delayed reference changes",
    "e->session == session",
    "e->session == XR_NULL_HANDLE && e->changeTime == 0",
    "pendingReferenceSpaceChanges.insert(pos,change);",
    "OutRunVrR26RecenterHardening::RebaseOffset(",
    "OutRunVrR26RecenterHardening::ConsumeGameplayFocus();",
)
require(
    poll,
    "focus-return ownership",
    "state->state == XR_SESSION_STATE_FOCUSED",
    "PendingFocusRecenter = true",
    "PendingFocusSession = state->session",
)

accepted_owner = body(
    r26, "inline bool PendingGameRequestOwnedByCurrentProcess(")
require_order(
    accepted_owner,
    "accepted request current-process ownership",
    "PendingGameRequesterPid.load(std::memory_order_acquire)",
    "RequesterMatchesCurrentGameProcess(",
    "if (!requesterPid || currentGamePid != 0)",
    "DropAcceptedGameRequest(",
)
drop_accepted = body(r26, "inline void DropAcceptedGameRequest(")
require_order(
    drop_accepted,
    "accepted stale request cleanup",
    "ClearPendingGameRequest(requestId)",
    "PendingApplicationRecenterSources.fetch_and(",
    "~ApplicationRecenterSourceGame",
    "PendingApplicationRecenter.store(false, std::memory_order_release)",
)

complete = body(
    r26, "inline bool CompletePendingGameRequestAfterVisibleProjection(")
require_order(
    complete, "exact submitted LOCAL request ownership",
    "!OutRunVrFinalTest::LastSubmittedInLocal",
    "std::lock_guard<std::mutex> lock(GameOwnershipMutex);",
    "PendingGameRequestOwnedByCurrentProcess(ticket.requestId)",
    "ticket.generation != PendingGameTargetGeneration.load(",
    "!ApplicationRecenterAppliedForPendingGameRequest()",
    "ClearPendingGameRequest(ticket.requestId)", "channel.MarkApplied(ticket.requestId)",
)
end_frame = body(r26, "inline XrResult XRAPI_CALL EndFrame(")
require_order(
    end_frame, "actual visible fallback completion",
    "PendingGameSubmissionTicket()", "TrySubmitAnchoredStartupFallback(",
    "const bool r24ViewFallback", "const bool visibleSubmission",
    "ticket.requestId && visibleSubmission && result == XR_SUCCESS && !r24ViewFallback",
    "anchoredStartup || (endInfo && endInfo->layerCount > 0)",
    "CompletePendingGameRequestAfterVisibleProjection(ticket)",
    "else if (ticket.requestId && r24ViewFallback)", "InvalidateFallbackAnchor();",
)
require_order(body(r26, "inline void RequeuePendingGameRequestLocked()"),
    "single winner accepted request requeue", "PendingGameRequestId.exchange(0,",
    "channel.RequeueReceived(pending)", "++SessionGameRequestsRequeued;",
    "PendingGameRequesterPid.store(0,", "PendingGameTargetGeneration.store(0,")
require_order(body(r26, "inline void AbandonPendingGameRequestOnHostExit()"),
    "process-terminal close", "std::lock_guard<std::mutex> lock(GameOwnershipMutex);",
    "HostExiting = true;", "RequeuePendingGameRequestLocked();")
require_order(body(r26, "inline void ResetSessionState() noexcept"),
    "session-state reset", "std::lock_guard<std::mutex> lock(GameOwnershipMutex);",
    "RequeuePendingGameRequestLocked();", "PendingFocusRecenter = false;",
    "PendingFocusSession = XR_NULL_HANDLE;", "PendingApplicationRecenter.store(false,",
    "PendingApplicationRecenterSources.store(0,", "ApplicationSpaceGeneration.store(0,",
    "InvalidateFallbackAnchor();")
destroy_r26 = body(r26, "inline XrResult XRAPI_CALL DestroySession(")
require_order(
    destroy_r26,
    "recenter transactional destroy forwarding",
    "const XrResult result =",
    "OutRunVrR24BlackScreenGuard::DestroySession(session);",
    "if (XR_SUCCEEDED(result))",
    "ResetSessionState();",
    "return result;",
)
require(
    r26,
    "recenter destroy hook",
    "#define xrDestroySession OutRunVrR26RecenterHardening::DestroySession",
)

# The immutable base LOCAL must survive repeated application-space recenters.
# xrDestroySession owns child handles, so the compatibility layer must not
# destroy the base LOCAL or release the graphics binding before the parent
# result is known; otherwise a failed parent destroy cannot be retried safely.
create_space = body(api, "inline XrResult XRAPI_CALL CreateReferenceSpace(")
require_order(
    create_space,
    "base LOCAL capture",
    "if (BaseLocalSpace == XR_NULL_HANDLE)",
    "BaseLocalSpace = *space",
    "LocalSpace = *space",
)
destroy_session = body(api, "inline XrResult XRAPI_CALL DestroySession(")
forbid(
    destroy_session,
    "base LOCAL must remain parent-owned until session destroy succeeds",
    "::xrDestroySpace(BaseLocalSpace)",
)
require_order(
    destroy_session,
    "transactional compatibility session teardown",
    "const XrResult result = ::xrDestroySession(session);",
    "if (XR_SUCCEEDED(result))",
    "CloseFrameMapping();",
    "BaseLocalSpace = XR_NULL_HANDLE;",
    "LocalSpace = XR_NULL_HANDLE;",
    "Session = XR_NULL_HANDLE;",
    "ReleaseGraphicsBinding();",
    "return result;",
)

# The host must consume the synthetic LOCAL change and invalidate all pose/layer
# caches before applying the new application LOCAL; that application must occur
# after xrBeginFrame but before either head or stereo view locate.
main_frame_start = main.find("const auto invalidateSpatialCaches =")
main_frame_end = main.find("const std::uint32_t hostSequence =", main_frame_start)
if main_frame_start < 0 or main_frame_end <= main_frame_start:
    fail("main frame recenter transaction missing")
main_frame = main[main_frame_start:main_frame_end]
require(
    body(main_frame, "const auto invalidateSpatialCaches ="),
    "main reference-space invalidation",
    "shared.ReferenceSpaceChanged()",
    "compositor.ReferenceSpaceChanged()",
    "OutRunVrR26RecenterHardening::InvalidateFallbackAnchor();",
    "viewHistory.Clear()",
    "matchedStereoValid = false",
    "cachedProjectionValid = false",
    "cachedMenuProjectionValid = false",
    "OutRunVrR23VerifiedBundle::Invalidate()",
)
require_order(
    main_frame,
    "main application-space locate order",
    "when == 0 || fs.predictedDisplayTime >= when",
    "if (due != pendingReferenceSpaceChanges.begin())",
    "invalidateSpatialCaches();",
    "pendingReferenceSpaceChanges.erase(pendingReferenceSpaceChanges.begin(), due);",
    "XrFrameBeginInfo bi",
    "xrBeginFrame(session, &bi)",
    "OutRunVrRecenterGeneration::ApplyAndInvalidate(",
    "OutRunVrR26RecenterHardening::ApplyPendingApplicationRecenter(",
    "invalidateSpatialCaches);",
    "xrLocateSpace(viewSpace, localSpace, fs.predictedDisplayTime, &head)",
    "vl.space = localSpace",
    "xrLocateViews(session, &vl, &vs, 2, &vc, views.data())",
)

# A focus recenter blocks the fast path until its synthetic event has been
# consumed. A game F10 request deliberately stays fast-path eligible so the first
# fresh DirectGPU projection can be the visible completion proof.
can_fast = body(r32, "inline bool CanFastSubmit(")
require(
    can_fast,
    "DirectGPU focus recenter gate",
    "OutRunVrR26RecenterHardening::PendingFocusRecenter",
    "FastRejectReason::PendingRecenter",
)
forbid(
    can_fast,
    "DirectGPU game recenter path",
    "PendingGameRequestId.load",
    "PendingGameRequestId.store",
    "PendingApplicationRecenter.load",
    "PendingApplicationRecenter.store",
)
direct_end = body(r32, "inline XrResult XRAPI_CALL EndFrame(")
require_order(
    direct_end,
    "DirectGPU visible recenter completion",
    "const bool submitted = result == XR_SUCCESS && OutRunVrFinalTest::LastFrameHadLayer",
    "RecordFinalSubmission(",
    "if (submitted)",
    "CompletePendingGameRequestAfterVisibleProjection(ticket);",
)

print(
    "VR recenter lifecycle contract PASS "
    "(application LOCAL before locate, immutable base LOCAL, "
    "cache invalidation, fresh-visible completion)"
)
