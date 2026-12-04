"""Offline regression for new Daytona B ownership and scheduling."""
from __future__ import annotations
import ast
import base64
from datetime import datetime, timedelta, timezone
import importlib.util
import json
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, Mock
import urllib.parse

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("daytona_pcvr", ROOT / "daytona_pcvr.py")
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def fixture():
    return {"schema_version": 1, "repository": m.REPO, "target_branch": m.BRANCH,
            "owner_slot": "B", "enabled": True, "active_work_id": m.TASK,
            "cadence_kst_minutes": [30], "milestones": [{"status": "IN_PROGRESS"}]}


class ScopeTests(unittest.TestCase):
    def test_queue_and_prompt(self):
        q = fixture()
        self.assertTrue(m.admitted(q))
        for k, v in [("target_branch", "main"), ("owner_slot", "A"), ("enabled", False),
                     ("active_work_id", "MODEL2-001"), ("repository", "thp32tt/OutRun2006Tweaks")]:
            self.assertFalse(m.admitted(dict(q, **{k: v})))
        p = m.prompt_for("a"*40, 1, 0)
        for term in ("daytona-pcvr", "DaytonaVR.exe", "MAME 0.289", "MOZA R3", "Sega Rally Windows", "Vulkan", "포팅 우선",
                     "20분 이상", "FFB", "BATCH_STOP=BLOCKED"):
            self.assertIn(term, p)
        self.assertNotIn("Model2VR-tools@main", p)

    def test_real_slot_scope_and_compose(self):
        src = "".join(p.read_text() for p in sorted((ROOT / "src-vr-v2").glob("controller.py.part*")))
        nodes = {n.name: n for n in ast.parse(src).body if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))}
        out = "g-p-aaa"
        b = "g-p-bbb"
        home = f"https://chatgpt.com/g/{b}/project"
        env = {"Optional": __import__("typing").Optional, "CONTROLLER_MODE": "conversion",
               "DAYTONA_AUTODEV_ENABLED": True, "DAYTONA_SCOPE_READY": True,
               "DAYTONA_PROJECT_URL": home, "DAYTONA_PROJECT_ID": b,
               "MODEL2_AUTODEV_ENABLED": False, "BASE_URL": f"https://chatgpt.com/g/{out}/project",
               "urllib": urllib, "is_configured_project_url": lambda u: out in (u or "")}
        for name in ("slot_project_home", "is_slot_project_url"):
            exec(compile(ast.Module(body=[nodes[name]], type_ignores=[]), "<scope>", "exec"), env)
        self.assertEqual(env["slot_project_home"]("B"), home)
        self.assertTrue(env["is_slot_project_url"](home, "B"))
        self.assertFalse(env["is_slot_project_url"](env["BASE_URL"], "B"))
        self.assertFalse(env["is_slot_project_url"](home, "A"))
        self.assertFalse(env["is_slot_project_url"]("https://evil.invalid/g/g-p-bbb/project", "B"))
        env["DAYTONA_SCOPE_READY"] = False
        self.assertEqual(env["slot_project_home"]("B"), "about:blank")
        self.assertFalse(env["is_slot_project_url"](home, "B"))
        compose = (ROOT / "docker-compose.portainer-vr.yml").read_text()
        self.assertIn('MODEL2_AUTODEV_ENABLED: "false"', compose)
        self.assertIn('DAYTONA_AUTODEV_ENABLED:', compose)
        self.assertIn('DAYTONA_PROJECT_URL: "${MODEL2_PROJECT_URL:-}"', compose)
        self.assertIn('CAR_MODEL_SCHEDULE_MINUTES: "0"', compose)
        self.assertIn("await daytona_cycle", ast.unparse(nodes["conversion_parallel_cycle"]))


class CycleTests(unittest.IsolatedAsyncioTestCase):
    async def test_two_independent_windows_stable_followups_and_busy_guard(self):
        now = datetime(2026, 12, 4, 10, 30, tzinfo=timezone(timedelta(hours=9)))
        q = {"ferrari_external_simple_A": {"last_task_id": "EXT16-011"}, "model2_simple": {"old": True}}
        old = SimpleNamespace(name="A", url="out")
        b = SimpleNamespace(name="B", url="old-dxvk", runs=0)
        reg = SimpleNamespace(slots=[old, b])
        page = SimpleNamespace(url="https://chatgpt.com/g/g-p-bbb/c/test")
        pages = {"A": object(), "B": page}
        queue = fixture()
        def api(path):
            if "/branches/" in path:
                return {"commit": {"sha": "a"*40}}
            self.assertTrue(path.endswith("?ref=" + "a"*40))
            return {"encoding": "base64", "content": base64.b64encode(json.dumps(queue).encode()).decode()}
        host = {
            "AUTO_SEND": True, "DAYTONA_AUTODEV_ENABLED": True, "DAYTONA_SCOPE_READY": True,
            "_parse_iso": lambda x: datetime.fromisoformat(x) if x else None,
            "write_runtime": Mock(), "load_registry": lambda _: reg,
            "save_queue_state": Mock(), "save_registry": Mock(), "send_guard_reason": lambda *a: "",
            "replace_with_fresh_slot_page": AsyncMock(return_value=page),
            "hard_replace_slot_page": AsyncMock(return_value=page), "slot_page": AsyncMock(return_value=page),
            "is_slot_project_url": lambda url, slot: slot == "B" and url == page.url,
            "detect_busy": AsyncMock(return_value=False), "detect_rate_limit": AsyncMock(return_value=False),
            "detect_limit": AsyncMock(return_value=False), "detect_conversation_limit": AsyncMock(return_value=False),
            "ensure_logged_in": AsyncMock(return_value=True), "ensure_thinking_level": AsyncMock(return_value=True),
            "last_assistant_text": AsyncMock(return_value="old"),
            "github_api_json": api, "send_message": AsyncMock(return_value="sent"),
            "note_successful_request": Mock(), "mark_rate_limit": Mock(),
            "wait_for_chat_url": AsyncMock(return_value=page.url),
        }
        async def run(sec):
            return await m.daytona_cycle(None, pages, q, now + timedelta(seconds=sec), host)
        self.assertTrue(await run(0))
        self.assertFalse(await run(1))
        self.assertFalse(await run(300))
        host["last_assistant_text"].return_value = "feature1"
        self.assertFalse(await run(315))
        self.assertFalse(await run(330))
        self.assertTrue(await run(345))
        self.assertFalse(await run(346))
        host["detect_busy"].return_value = True
        self.assertFalse(await run(3600))
        host["detect_busy"].return_value = False
        self.assertFalse(await run(1815))  # :00 is A only
        self.assertTrue(await run(3615))
        self.assertTrue(await run(7215))
        self.assertEqual(host["hard_replace_slot_page"].await_count, 2)
        self.assertEqual(host["replace_with_fresh_slot_page"].await_count, 1)
        self.assertEqual(q["daytona_pcvr_B"]["iteration"], 3)
        self.assertEqual(old.url, "out")
        self.assertEqual(q["ferrari_external_simple_A"]["last_task_id"], "EXT16-011")
        self.assertEqual(q["model2_simple"], {"old": True})
        self.assertTrue(all(c.kwargs["slot_name"] == "B" for c in host["send_message"].await_args_list))
        host["DAYTONA_SCOPE_READY"] = False
        self.assertFalse(await run(10800))
        self.assertEqual(host["send_message"].await_count, 4)

    def test_windows(self):
        n = datetime(2026, 12, 4, 10, 0, tzinfo=timezone(timedelta(hours=9)))
        self.assertEqual(m.window_for(n).strftime("%H:%M"), "09:30")
        self.assertEqual(m.window_for(n + timedelta(minutes=30)).strftime("%H:%M"), "10:30")


if __name__ == "__main__":
    unittest.main()
