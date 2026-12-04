"""Dedicated Daytona PCVR B lane. No legacy Model2 task or emulator injection."""
from __future__ import annotations

import base64
from datetime import datetime, timedelta
from hashlib import sha256
import json
import re

REPO = "thp32tt/Model2VR-tools"
BRANCH = "daytona-pcvr"
QUEUE = "docs/automation/DAYTONA_PCVR_AUTODEV_QUEUE.json"
TASK = "DAYTONA-PCVR-001"
SLOT = "B"


def window_for(now):
    shifted = now - timedelta(minutes=30)
    return shifted.replace(minute=0, second=0, microsecond=0) + timedelta(minutes=30)


def admitted(queue):
    return (isinstance(queue, dict) and queue.get("schema_version") == 1
            and queue.get("repository") == REPO and queue.get("target_branch") == BRANCH
            and queue.get("owner_slot") == SLOT and queue.get("enabled") is True
            and queue.get("active_work_id") == TASK and queue.get("cadence_kst_minutes") == [30]
            and isinstance(queue.get("milestones"), list)
            and any(m.get("status") in ("PENDING", "IN_PROGRESS", "ACTIVE") for m in queue["milestones"] if isinstance(m, dict)))


def prompt_for(head, iteration, followup):
    return "\n".join([
        f"[Daytona USA 독립 PCVR 자동개발] TASK_ID={TASK}; ITERATION={iteration}; FOLLOWUP={followup}",
        f"GitHub SSOT={REPO}@{BRANCH}; BASE_HEAD={head}; QUEUE={QUEUE}. 실제 최신 HEAD와 직전 소스 인수를 확인 후 즉시 구현.",
        "포팅 우선: 적법하게 확보한 Daytona Quest3 APK 및 Sega Rally Windows PCVR 분석 자료를 먼저 인수. 이미 분석한 동일 바이너리/SHA 재분석 금지. MAME 공용부와 Port0r 추가부, 장면/프레임 구조·호출관계·좌표/카메라·셰이더/텍스처·HUD·cockpit·깊이/보간·입력/FFB를 매핑. 매 회차 분석 결과를 실제 생산 코드/호출부로 즉시 연결. 자료 없으면 입력 대기 기록 후 기존 근거로 독립 구현.",
        "MAME 0.289 기반 DaytonaVR.exe Windows x64 독립 게임. 공개·라이선스 호환 코드는 최대한 재사용, 비공개 코드는 관찰된 인터페이스/동작 기반 독립 재현. 기존 D3D11/OpenXR 경로 유지; Vulkan/공용 셰이더 이식은 Windows PC판과 APK 구조·실제 비용 비교 후 별도 비활성 구현, 검증 전 D3D11 폐기 금지. Quest3 VDXR 6DoF/IPD, 양안 원자적 프레임, 120Hz 최적화는 실주행 경로 완성 후.",
        "MOZA R3 실제 조향/페달/패들/4단 기어, 원본 Daytona 드라이브보드 신호 기반 FFB와 안전한 토크 차단, F11 VR 설정. 렌더 경로가 막히면 다음 독립 입력/FFB/설정 생산 기능을 구현. 추측한 토크 출력 금지.",
        "실제 개발 20분 이상 목표, 구현 85%, 검증 10%, 기록 5%. 첫 수정·PASS·커밋으로 끝내지 말고 실제 호출부/수명/복구와 다음 기능까지 계속. 변경 영역 검증 1회, 기존 자동 CI 유지, 최종 exact-SHA 통합/배포 게이트. 동일 SHA/CI 반복·시간 채우기 금지.",
        "기존 Model 2 Emulator 주입 및 legacy Model2 자동개발 금지. Sega Rally PC판은 Daytona 포팅 참고만, 별도 게임 개발 보류. 비공개 코드·ROM·모델 직접 복제/공개 금지; 공개 라이선스 코드·허용 자원 출처 기록. GitHub/로컬 우선 N100 최소.",
        "실제 코드 커밋 및 짧은 인수 기록(SHA, 구현 경로, 다음 구현, CI, HMD/FFB UNTESTED). 큐 전체와 정책 유지; 실행 가능한 기능이 없거나 실제 도구 한계면 BATCH_STOP=BLOCKED 및 이유. 가짜 실기 PASS 금지.",
    ])


def fingerprint(text):
    return sha256(text.encode()).hexdigest() if text else ""


async def daytona_cycle(context, pages, q, now: datetime, host):
    g = host.__getitem__
    if not (g("AUTO_SEND") and g("DAYTONA_AUTODEV_ENABLED")):
        return False
    status = lambda name, **kw: g("write_runtime")(daytona_status=name, **kw)
    if not g("DAYTONA_SCOPE_READY"):
        status("project_url_required")
        return False
    state = q.setdefault("daytona_pcvr_B", {})
    window = window_for(now)
    window_id = window.isoformat()
    same_window = state.get("last_sent_window") == window_id
    last = g("_parse_iso")(state.get("last_sent_at"))
    start = g("_parse_iso")(state.get("batch_started_at"))
    followup = same_window
    # B owns :30 through :54; no scheduled send during A\'s half hour.
    if now.minute < 30 or (now - window).total_seconds() >= 1500:
        return False
    if followup and (not last or not start or (now - last).total_seconds() < 300
                     or not 300 <= (now - start).total_seconds() < 1200
                     or int(state.get("followups") or 0) >= 3):
        return False
    if not followup and last and (now - last).total_seconds() < 300:
        return False
    reg = g("load_registry")(now)
    slot = next((s for s in reg.slots if s.name == SLOT), None)
    if slot is None:
        status("slot_missing")
        return False
    guard = g("send_guard_reason")(reg, slot, now)
    if guard:
        status("send_guard", daytona_last_action=str(guard))
        return False
    # One-time migration of B only; never reuse a saved DXVK/old Model2 chat.
    if not state.get("initialized"):
        slot.url = None
        slot.completed_tasks_in_chat = 0
        page = await g("replace_with_fresh_slot_page")(context, pages, slot)
        state.update(initialized=True, chat_started_at=None)
        g("save_registry")(reg)
        g("save_queue_state")(q)
    else:
        page = await g("slot_page")(context, pages, slot)
    if not g("is_slot_project_url")(page.url, SLOT):
        status("wrong_project")
        return False
    if await g("detect_busy")(page):
        status("busy")
        return False
    if await g("detect_rate_limit")(page) or await g("detect_limit")(page):
        g("mark_rate_limit")(reg, now, "daytona-pcvr-B")
        status("rate_limited")
        return False
    if followup:
        if page.url != state.get("chat_url") or await g("detect_conversation_limit")(page):
            return False
        reply = await g("last_assistant_text")(page)
        digest = fingerprint(reply)
        if not digest or digest == state.get("reply_before_send") or re.search(r"(?m)^\s*BATCH_STOP=BLOCKED\b", reply):
            return False
        if digest != state.get("observed_reply"):
            state.update(observed_reply=digest, observed_at=now.isoformat())
            g("save_queue_state")(q)
            return False
        observed = g("_parse_iso")(state.get("observed_at"))
        if not observed or (now - observed).total_seconds() < 30:
            return False
    # Bind the queue read to the actual HEAD, never to the previous branch or chat.
    try:
        api = g("github_api_json")
        head = api(f"/repos/{REPO}/branches/{BRANCH}")["commit"]["sha"]
        if not re.fullmatch(r"[0-9a-f]{40}", head):
            raise ValueError("invalid HEAD")
        obj = api(f"/repos/{REPO}/contents/{QUEUE}?ref={head}")
        if obj.get("encoding") != "base64":
            raise ValueError("invalid queue encoding")
        queue = json.loads(base64.b64decode(obj["content"]))
        if not admitted(queue):
            status("queue_disabled_or_wrong_scope")
            return False
    except Exception as exc:
        status("ssot_unavailable", daytona_last_action=str(exc)[:160])
        return False
    chat_start = g("_parse_iso")(state.get("chat_started_at"))
    if not followup and ((chat_start and (now - chat_start).total_seconds() >= 3600)
                         or await g("detect_conversation_limit")(page)):
        # Rotate only an idle tab. No interruption of an active response.
        page = await g("hard_replace_slot_page")(context, pages, slot)
        state["chat_started_at"] = None
        g("save_registry")(reg)
        g("save_queue_state")(q)
    if not g("is_slot_project_url")(page.url, SLOT) or not await g("ensure_logged_in")(page):
        status("login_or_project_required")
        return False
    if not await g("ensure_thinking_level")(page):
        status("thinking_unverified")
        return False
    if not g("is_slot_project_url")(page.url, SLOT) or await g("detect_busy")(page):
        return False
    if await g("detect_rate_limit")(page) or await g("detect_limit")(page):
        g("mark_rate_limit")(reg, now, "daytona-pcvr-B")
        status("rate_limited")
        return False
    before = fingerprint(await g("last_assistant_text")(page))
    if followup and before != digest:
        return False
    iteration = int(state.get("iteration") or 0) + (0 if followup else 1)
    n = int(state.get("followups") or 0) + 1 if followup else 0
    outcome = await g("send_message")(page, prompt_for(head, iteration, n), slot_name=SLOT)
    if outcome != "sent":
        status("send_retry", daytona_last_action=str(outcome))
        return False
    state.update(task_id=TASK, last_sent_window=window_id, last_sent_at=now.isoformat(),
                 last_git_head=head, iteration=iteration, followups=n, reply_before_send=before,
                 observed_reply="", observed_at=None,
                 batch_started_at=state.get("batch_started_at") if followup else now.isoformat(),
                 chat_started_at=state.get("chat_started_at") or now.isoformat())
    g("note_successful_request")(reg, now, SLOT)
    slot.runs += 1
    slot.last_sent_at = now.isoformat()
    slot.last_result = "daytona_pcvr_sent"
    slot.last_assistant_hash = None
    slot.last_assistant_change_at = now.isoformat()
    slot.watchdog_resumes_since_schedule = 0
    g("save_registry")(reg)
    g("save_queue_state")(q)
    url = await g("wait_for_chat_url")(page, timeout_sec=8, slot_name=SLOT)
    if url and g("is_slot_project_url")(url, SLOT):
        slot.url = url
        state["chat_url"] = url
        g("save_registry")(reg)
        g("save_queue_state")(q)
    else:
        state["chat_url"] = None
        g("save_queue_state")(q)
    status("followup_sent" if followup else "task_sent", daytona_last_action=f"{TASK} iteration={iteration} followup={n} HEAD={head[:12]}",
           daytona_last_sent_at=now.isoformat(), daytona_git_head=head, daytona_iteration=iteration)
    return True
