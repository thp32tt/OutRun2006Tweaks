# OutRun VR v0.03 일반판: 출발·복귀 테스트

깨끗한 v0.03 사본에 이 ZIP을 풀고 `RUN-V003-FIELD-DIAG.cmd`를 더블클릭하세요. 일반판용입니다. AC Manager 폴더에는 덮어쓰지 마세요. ZIP 안의 6개 파일을 모두 같은 폴더에 풀어 주세요. 원본 게임이나 INI는 들어 있지 않습니다.

1. 메뉴에서 헤드셋을 벗었다가 정면을 보고 다시 써 보세요. 새 메뉴 화면이 나타난 뒤 고개를 돌려도 중심은 그 자리에 고정되어야 합니다. 자동 정렬을 먼저 확인한 뒤 필요한 경우에만 F12를 사용하세요.
2. 출발할 때 첫 입체 화면이 나타나는지, 완주 후 메뉴로 돌아갔다가 다시 출발해도 화면이 멈추지 않는지 확인해 주세요.
3. 주행 중 헤드셋을 벗었다 쓴 직후에는 먼저 정렬을 확인해 주세요. 수동 리센터 기본 키는 F12입니다.
4. 혼합 버전, 파일 누락, AC 전용 폴더 또는 실행 중인 게임·호스트를 감지하면 시작 전에 멈춥니다. 오류가 나오면 창에 표시된 문구를 알려 주세요.

**이번 확인 순서:** 시작 메뉴가 버추얼 데스크톱 표시창과 나란한지 먼저 확인하세요. 주행 직후에는 하늘과 도로·건물이 동시에 깜빡이는지 구분해 주세요. 레이스에서 메뉴로 돌아갈 때 고개를 살짝 돌렸다가 정면으로 돌아오세요. 같은 기준 공간이면 이전 메뉴의 좌우 방향을 유지하고, 위치와 눈높이는 새로 받습니다. 처음부터 틀어져 보이는 현상과 배경 전체의 깜빡임은 실기에서 확인해야 합니다.

기존 재착용·그래픽 장치 초기화 보호, 주행 중 기준 방향, 수동 리센터와 단축키는 그대로입니다. 게임 실행 파일이 폴더이거나 64 KiB보다 작을 때, 또는 시작 스크립트가 비어 있을 때도 실행 전에 멈춥니다. 게임 파일 전체의 정상 여부를 확인하는 검사는 아닙니다.

- 주행 중 `Ctrl+1`: 운전석 진입. 기존 `F` 시점 순환은 그대로입니다.
- `Ctrl+2`: 운전석 바로 전 시점 복귀. 해당 레이스에서 이전 시점이 기록된 경우에만 동작합니다.
- 숫자패드 없이 `Ctrl+I/K` 앞뒤, `Ctrl+U/O` 위아래, `Ctrl+J/L` 좌우. 한 번 누를 때마다 한 칸입니다. 영구 저장은 `F11 → Settings → VR → Cockpit View → Save Cockpit View`.
- 게임 창이 활성화된 실제 VR 주행에서만 동작하며, 메뉴와 F11을 열었을 때는 동작하지 않습니다. 기본 `UseNewInput=true` 경로에서 지원합니다.
- 메뉴에서 첫 입체 주행 화면으로 넘어갈 때, 직전 정상 메뉴 화면을 최대 0.5초만 유지하도록 바꿨습니다. 새 주행 화면이 준비되는 즉시 전환합니다. 헤드셋을 벗거나 기준점이 바뀌면 이전 화면을 재사용하지 않습니다.
- 출발 하늘이 확인된 두 렌더 경로를 번갈아 쓰지 않도록, 정상적인 셰이더와 현재 자세가 확인된 하늘만 같은 양안 회전 경로에 남깁니다. 모의 재현은 통과했고 실제 Quest 화면은 아직 확인하지 못했습니다. 출발, 코스 전환, 골인과 시어터 복귀 중 하늘이 깜빡이면 종료 후 `FieldDiag` 아래 같은 실행 폴더의 `field-game.log`, `field-host.log`만 보내 주세요. 두 로그에는 헤드셋 자세 값이 일부 들어갑니다. 하늘 진단은 레이스를 종료하고 정상적으로 나가야 마지막 기록까지 남습니다.
- 시어터는 첫 실행 또는 기준 공간이 바뀔 때 유효한 정면을 한 번 잡습니다. 고개를 돌려도 메뉴가 따라오지 않아야 합니다. 자동 정렬 확인이 끝나기 전에는 수동 리센터를 누르지 마세요.
- 하늘 그리기 직전에 셰이더가 연결되는 경우를 별도로 검사합니다. 실제 전송한 행렬과 현재 자세·셰이더·투영이 모두 확인된 경우에만 원래 양안 회전 처리를 사용합니다. 진단 로그에는 이 경로 사용 횟수와 하늘 이외 렌더링 통계가 포함됩니다. 장면을 녹화하거나 화면을 저장하지 않습니다.
- 일반 모드로만 플레이할 때는 기존 `Start-OutRun.cmd`를 사용하면 이번 하늘 진단 기록은 켜지지 않습니다. 실제 Quest 실기 검증 전입니다.

Engineering checkpoint: `QUEST-V003-COCKPIT-HOTKEYS-20261214`. Native `ChangeView` from 0→2→1→0; transition snapshots remain owned by the game. Read up to two confirmed native edges; do not mutate destination camera memory or input outside this action. Portable fixture checks restore from either non-cockpit view, physical input priority, overlay/focus, ignored pulses, and bounded signed seat trims.


## 2026-12-29 candidate: center and sky re-review

`TASK_ID=QUEST-VR-CENTER-SKY-RC-20261229`. This is a general VR release candidate, not a public release or physical headset acceptance. Clean source baseline: `9b53dbe78e98497a32e113bbb5dc5c2a0eee958d`, the prior six-workflow-tested general VR branch; deliberately excludes later Korean localization and AC-only branches.

- Same-LOCAL race return: a failed zero-layer menu receipt followed by a short loss of tracking must retry the unseen sample without losing the last accepted heading. A vertical look supplies the tracked seat position but cannot override that heading. A real LOCAL/generation change or explicit recenter still owns the new direction.
- Startup/menu acceptance: a fresh DXGI capture must correspond to a causal, completed game-owned mono theater Present in the existing 100 ms QPC envelope. A later game Present can be resolved from the stable four-slot history without skipping a conflicting newer receipt. Inconclusive provenance keeps the provisional plane and retries rather than claiming a new fixed direction.
- Exact WorldSky: the shader-epoch continuation now honors recording StateBlock, already-drawn pose sequence and head basis guards. After a downstream draw is actually attempted, return its HRESULT exactly once instead of executing another draw merely because it was E_NOTIMPL. Original legacy refusal route, alpha policy and ordinary world/HUD routes remain.
- Defensive head-basis cache: a failed finite check now stays rejected for that Present instead of returning the same invalid cached matrix on another call; the normal upstream producer already checks finiteness, so this is boundary hardening, not proof of the reported flicker.

Existing 4:3 theater, 0.55 HUD, launcher-selected 2496×2688 eye resolution, OpenXR cadence, SkyGlow OFF, input/FFB, normal 2D and supported executable contract retain their prior settings; the new patch is not proof of physical performance or stereo optics.

Acceptance follows the steps above on the exact paired DLL/host. Compare the first menu, return to menu, re-wear, manual recenter, first countdown, next course transition and GOAL in both eyes. If a report recurs, distinguish sky-only from whole-frame flicker and preserve same-run logs. Keep previous binaries together for rollback.

### Subsequent independent review (same general VR RC)
- A R13/R7 zero-time device-reset publication keeps the process run identity. During a future-Present history lookup, do not select pre-reset menu pixels from a ring still containing that marker; an uninitialized slot is not a reset, and direct current completed menu proof remains valid. This avoids permanently claiming an old seat while allowing provisional display.
- Primary shared GPU eye slots now retain producer PID and run along with handles and transport generation. Reopen both eyes after owner change, reject a missing/unknown or mismatched declared texture format and prevent copying a partially opened pair. Ordinary unchanged ownership retains zero additional resource opens/descriptor reads in the 600-frame fixture. ACK, the hold timeout, cadence and default graphics settings are unchanged.
- Correct the obsolete static ESC/sky test for the actual local rotation-only head copy and test all three zeroed translations, native-pair exclusion and pointer binding. The new direct ownership and pause/sky checks run in the corrective regression workflow.

Automated proofs specifically inject reset history, identical numerical handles from a different run, and invalid descriptor metadata; the actual reported optics remain unverified on Quest 3/VDXR.
