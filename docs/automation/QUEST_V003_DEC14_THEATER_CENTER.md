# OutRun VR v0.03 일반판 · 시어터 자동 중앙 테스트

헤드셋을 쓰고 정면을 보세요. 깨끗한 v0.03 사본에 이 ZIP의 내용물을 풀고 `RUN-V003-FIELD-DIAG.cmd`를 더블클릭하세요. AC Manager 폴더에는 덮어쓰지 마세요. 원본 게임과 설정 파일은 포함하지 않습니다.

1. 첫 메뉴가 정면에 있는지, 고개를 좌우로 움직일 때 화면이 따라오지 않고 제자리에 있는지 확인하세요.
2. 주행을 끝내고 결과나 메뉴로 돌아왔을 때 같은 점을 확인하세요. 처음에는 수동 리센터를 누르지 마세요.
3. 틀어져 있으면 어느 시점인지 알려 주세요. 종료 후 `FieldDiag` 아래 같은 실행 폴더의 `field-host.log`, `field-game.log`가 필요합니다. 자세와 화면 좌표 일부가 기록됩니다.

기존 운전석 단축키와 저장한 좌석 설정은 그대로입니다. 시작 구간 하늘 렌더링 변경은 포함하지 않은 별도 시험판입니다. 실제 Quest/VDXR 결과는 미확인입니다.

Engineering checkpoint: QUEST-V003-THEATER-CENTER-20261214, attempt 1; host-only lane `vr-quest-cockpit-v2-dec14-theater-center`, parent `d127fce9e5fb8367480f0687b3d5197d9b8b6e88`. Use SOURCE_SHA.txt for the exact packaged commit. Gate: corrective-regression + Windows entrypoint + general Windows build and overlay on that SHA. RUNTIME_VALIDATION=UNTESTED.

The older pose_basis anchor was not proof of submitted quad coordinates. Look for theater_center: predicted time, host sequence, game state, LOCAL generation, returning, blocked, sampled, live candidate, final path, accepted LOCAL, actual/derived plane xyz + quaternion xyzw. Zero pose means no proven theater receipt. The fallback plane is derived from the same retained sample at the R26 distance, not a compositor image measurement.
