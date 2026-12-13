# OutRun VR v0.03 일반판: 운전석 단축키와 하늘 진단

깨끗한 v0.03 사본에 이 ZIP을 풀고 `RUN-V003-FIELD-DIAG.cmd`를 더블클릭하세요. 일반판용입니다. AC Manager 폴더에는 덮어쓰지 마세요. 이 ZIP에는 원본 게임이나 INI가 없습니다.

- 주행 중 `Ctrl+1`: 운전석 진입. 기존 `F` 시점 순환은 그대로입니다.
- `Ctrl+2`: 운전석 바로 전 시점 복귀. 해당 레이스에서 이전 시점이 기록된 경우에만 동작합니다.
- Num Lock을 켜고 `Ctrl+숫자패드 8/2` 앞뒤, `9/3` 위아래, `4/6` 좌우. 한 번 누를 때마다 한 칸입니다. 영구 저장은 `F11 → Settings → VR → Cockpit View → Save Cockpit View`.
- 게임 창이 활성화된 실제 VR 주행에서만 동작하며, 메뉴와 F11을 열었을 때는 동작하지 않습니다. 기본 `UseNewInput=true` 경로에서 지원합니다.
- 출발 때 **화면 전체**가 잠깐 비던 구간에, 직전 정상 메뉴 화면을 최대 0.5초만 유지하도록 바꿨습니다. 새 주행 화면이 준비되는 즉시 전환합니다. 헤드셋을 벗거나 기준점이 바뀌면 이전 화면을 재사용하지 않습니다.
- **하늘만** 깜빡이는 현상은 별도로 확인 중입니다. 하늘을 그리는 코드는 바꾸지 않았습니다. 출발 카운트다운과 첫 주행에서 깜빡이면 종료 후 `FieldDiag` 아래 같은 실행 폴더의 `field-game.log`, `field-host.log`만 보내 주세요. 두 로그에는 헤드셋 자세 값이 일부 들어갑니다.
- 일반 모드로만 플레이할 때는 기존 `Start-OutRun.cmd`를 사용하면 이번 하늘 진단 기록은 켜지지 않습니다. 실제 Quest 실기 검증 전입니다.

Engineering checkpoint: `QUEST-V003-COCKPIT-HOTKEYS-20261214`. Native `ChangeView` from 0→2→1→0; transition snapshots remain owned by the game. Read up to two confirmed native edges; do not mutate destination camera memory or input outside this action. Portable fixture checks restore from either non-cockpit view, physical input priority, overlay/focus, ignored pulses, and bounded signed seat trims.
