# OutRun 2006 HD 한글화 인수 기준표

**기준: 2026-12-14 한국시간, 재개 직전.** 오프라인 수동 인수 기록이다. 기존 자동화나 원격 발송을 사용하지 않고, 이전 기록에는 아무것도 추가하지 않았다. 이후 시험 제작과 개별 검수 결과는 기준 수량에 합산하지 않는다.

| 구분 | 검증한 값 | 해석 |
|---|---:|---|
| 실제 글자 이미지 | 954개 | A 453, B 501. Git 파일·소유자·원본 경로 대조. 새로 생성한 수가 아니다. |
| 번역 적용 위치(ROI) | 954곳 | Q 86개, 원본 DDS 경로 104개, 원본 SHA-256 101개. 같은 문구라도 기종과 좌표가 다르면 따로 센다. |
| 기계 합성 | 383곳 | A 172, B 211. 원문 알파 제거가 수행됐을 뿐 시각 검수 합격 수는 아니다. |
| 보류 | 571곳 | A 281, B 290. 중첩 362, 알파 분리 76, 경계 43, 다른 글자 포함 42, 그 밖의 사유 48. |
| 실제 시험 DDS | 78개 | 전체 등록 위치 합성 22개, 일부 합성 56개. 나머지 26개는 원본 그대로이며 시험 ZIP에 없다. |
| 시각 검토 자료 | 312장 | SOURCE·CLEAN·FINAL 104세트. CLEAN은 78장이 원본과 다르고 26장은 동일하다. 104장 모두 원문 제거 성공으로 세지 않는다. |
| 인수 시점 원격 검수 기록 | 3건 전송 여부 불명, 101건 기록 없음 | 3건 모두 Q054 기종별 작업이며 재확인 3회. 다시 전송하거나 PASS로 바꾸지 않는다. |
| 실게임·배포 | UNTESTED / release_approved=false | 현재 104건에서 실게임 합격이나 배포 승인 증빙은 0건. 한글화 전체의 합격·배포 가능 수는 확인 불가. |

## 어떤 자료를 기준으로 셌나

- [자산 브랜치 고정 커밋](https://github.com/thp32tt/OutRun2006Tweaks/commit/c03151f87e25946f5d666214bd27a28c3acc8619)과 [QA 상태 고정 커밋](https://github.com/thp32tt/OutRun2006Tweaks/commit/ce414fa961c9d14bbf4b62963ea79abd3f89674c)을 분리했다. QA의 hd_cleanplate_repair/latest.json이 가리키는 [실행 45530926148](https://github.com/thp32tt/OutRun2006Tweaks/actions/runs/45530926148)을 기준으로 했다.
- 빌드 14986748708과 검토 자료 14985979823에서 qa_report.json과 manifest.json의 바이트가 같았다. SHA-256은 73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977이다. 두 외부 ZIP, 내부 시험 ZIP의 CRC 및 DDS 78개·검토 이미지 312개의 이름, SHA, 크기를 확인했다. DDS는 무압축 68개, DXT5 10개이며 모두 밉 1단이다.
- 내부 OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip은 126,989,866바이트, SHA-256 35cd337ddc3ae08dbe67d5e981ebedb7151804e2b74e5cb0985847633606d94e이다. TEST_ONLY_MANIFEST.json의 partial_patch=true와 78개 파일 해시도 대조했다. 이는 전체 교체본이나 배포 승인본이 아니다.
- 기존 A/B 후보의 경로는 ab_roi_crosswalk.csv의 candidate_paths에서 candidate_outputs/ 뒤를 사용한다. 201개는 ROI ID 뒤에 _source_k.png를 단순히 붙인 이름과 다르다. B로 이관된 48개도 이미 포함돼 있다. 과거 1,002개 작업 번호에서 폐기된 48개를 뺀 현재 954개를 다시 배정하지 않는다.
- 고유 영문 512개, 한글 435개, 영한 쌍 516개, Q별 영한 쌍 704개, 고유 크롭 SHA-256 700개다. 이는 954개 배치가 서로 다른 문장 954개라는 뜻이 아니다.

## 다른 집계와 섞으면 안 되는 이유

1. [별도 엄격 합성 실행 45535109021](https://github.com/thp32tt/OutRun2006Tweaks/actions/runs/45535109021)은 74개 DDS, 343곳 합성, 611곳 보류다. 엄격 합성과 현재 자료에서 공통으로 합성한 위치는 338곳, 엄격 합성에만 있는 위치는 5곳, 현재 자료에만 있는 위치는 45곳이다. 현재 자료의 '40곳 증가'는 원래 비교 대상인 45333597142 대비 수치다.
2. [이전 104장 시각 심사](https://github.com/thp32tt/OutRun2006Tweaks/blob/c03151f87e25946f5d666214bd27a28c3acc8619/docs/automation/OUTRUN_HD_GPT_VISUAL_QA_104DDS_20261123.md)의 실패 49 / 검토 36 / 잠정 통과 19는 다른 빌드의 아틀라스 기준이다. 이번 후보에 복사하지 않는다. 과거 243개 DDS 인벤토리나 1,355라는 수를 분모로 삼아 완료율을 내지 않는다.
3. 이전 자산 큐 137행 중 localize_text 표시는 94행이다. 현재 86개 Q그룹과는 단위가 다르다. Q026·028·030은 전사 파일에 행이 없고 Q036은 Q038의 0 없는 파일명과 연결된다. Q143·152·182·209는 원본 유지 상태다. 누락·별칭·보호 정책을 풀기 전에는 단순 차이 8건을 새 제작 건으로 취급하지 않는다.
4. 실게임과 사전 JPG 신고 60건은 P0 28건, P1 32건이다. OPEN_USER_INGAME_FAIL 접두사가 있는 것은 각각 10건이다. 나머지 40건도 실제 재검증 없이 종결하지 않는다. Q121 차량 선택(IGR-030/031/040, A)과 Q205 옵션·랭킹(IGR-026/027, B)이 우선이다. Q012는 JPG 신고 A와 실제 이미지 B의 소유권을 구분한다.
5. 사용자 신고 담당자와 이미지 소유자는 별도다. C1은 독립 검수, C2는 과거 기록뿐이다. 기존 QA의 전송 여부가 불명인 3건, 과거 AB_SENT 8건은 새 생성·확인된 전달로 보지 않는다. 데이터 표의 과거 7개 자산 행과 4개 신고 행에는 여분 열이 있어 일괄 재저장은 피한다.
6. [AI 1 점수판](https://github.com/thp32tt/ai-dev-lab/blob/f3b0d092321402eb58cb18acccb2c9105aa39ffe/AI_SCOREBOARD.md#L1433-L1440)에서 마지막으로 확인한 점수는 1,793점이다. 기존 구축·인수는 이미 기록돼 있으며 이번 재확인으로 추가한 점수는 없다.

## 수동 재검수 대상: Q154 / B

4D38BBB0_1024x256.dds 하단의 MULTIPLAYER(Q154_fec84edfb3865d45)는 이미 합성된 위치지만 차량 오른쪽 일부를 지웠다. 원본과 저장 DDS를 정방향(FLIP-Y, 4096×1024)으로 비교하면 좌상단 (2400,846)부터 우하단 (2540,860) 직전까지 차량 픽셀 1,960개 모두가 불투명에서 투명으로 바뀌었다. 예를 들어 (2440,852)의 RGBA는 (192,38,15,255)에서 (0,0,0,0)이 됐다.

차량 원본을 복원하고 문자 영역만 다시 분리해 검수해야 한다. 이 결함은 기존 보류 2곳(CREATE NEW LICENSE, SELECT LICENSE)과 별개다. 위의 383곳 기계 합성 수를 시각 합격 수로 바꾸거나, 중복으로 보류 건수를 늘리지 않는다. 근거 SHA와 작업 식별자는 q154-offline-triage.json에만 기록했다.

## 파일별 갱신 시점

앞의 7행은 자산 브랜치, 마지막 2행은 QA 브랜치 기준이다. 예전 진행표는 사용자 신고나 담당자를 확인하는 자료이며 11월 빌드 현황표가 아니다.

| 파일 | 마지막 변경(UTC) | 커밋 | Git blob |
|---|---|---|---|
| `localization/graphics/asset_queue.csv` | 2026-10-13 | `11bdf5e66` | `a2e427177` |
| `localization/graphics/INGAME_REWORK_BACKLOG.csv` | 2026-10-11 | `a45902763` | `c27d483a6` |
| `localization/progress/STATUS.md` | 2026-10-12 | `d9c6791a0` | `3aa577b63` |
| `localization/progress/progress.json` | 2026-10-12 | `48c6729c4` | `32e2c65e4` |
| `localization/WORKLOG.md` | 2026-10-13 | `e1f15b25b` | `2e114734d` |
| `localization/resume_state.json` | 2026-10-13 | `f9699b98b` | `dd35eb23a` |
| `localization/test_packages/ab_preparation_20261102/ab_roi_crosswalk.csv` | 2026-11-02 | `4f3b4ff4f` | `e1e3d1762` |
| `localization/automation_runs/hd_rework_queue/last_report.json` | 2026-11-20 | `cb878d50c` | `0580314ef` |
| `localization/automation_runs/hd_cleanplate_repair/visual/run-45530926148.json` | 2026-11-27 | `ce414fa96` | `6d0dcc3b9` |

전체 SHA, 세부 보류 사유와 경로는 baseline-counts.json에, 104장별 작업 키와 소유자별 합성·보류 건수는 baseline-atlases.json에 기록했다. 파일을 확인한 것만으로 게임 설치나 실행을 주장하지 않는다.
