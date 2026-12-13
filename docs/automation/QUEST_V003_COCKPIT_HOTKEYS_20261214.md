# OutRun VR v0.03 운전석 단축키 테스트

깨끗한 v0.03 사본에 이 ZIP을 풀고 `Start-OutRun.cmd`로 실행하세요. 일반판용입니다. AC Manager 폴더에는 덮어쓰지 마세요. 이 ZIP에는 원본 게임이나 INI가 없습니다.

- 주행 중 `Ctrl+1`: 운전석 진입. 기존 `F` 시점 순환은 그대로입니다.
- `Ctrl+2`: 운전석 바로 전 시점 복귀. 해당 레이스에서 이전 시점이 기록된 경우에만 동작합니다.
- Num Lock을 켜고 `Ctrl+숫자패드 8/2` 앞뒤, `9/3` 위아래, `4/6` 좌우. 한 번 누를 때마다 한 칸입니다. 영구 저장은 `F11 → Settings → VR → Cockpit View → Save Cockpit View`.
- 게임 창이 활성화된 실제 VR 주행에서만 동작하며, 메뉴와 F11을 열었을 때는 동작하지 않습니다. 기본 `UseNewInput=true` 경로에서 지원합니다.
- 이 빌드는 단축키 테스트판입니다. 시작 하늘 깜빡임 수정판이 아니며 실제 Quest 실기 검증 전입니다.

Engineering checkpoint: `QUEST-V003-COCKPIT-HOTKEYS-20261214`. Native `ChangeView` from 0→2→1→0; transition snapshots remain owned by the game. Read up to two confirmed native edges; do not mutate destination camera memory or input outside this action. Portable fixture checks restore from either non-cockpit view, physical input priority, overlay/focus, ignored pulses, and bounded signed seat trims.
