# 2026-12-14 오프라인 복구 1차

기준: 자산 c03151f87e25946f5d666214bd27a28c3acc8619 / run 45530926148 / 원본 매니페스트 73abf37db92a44fc470358e19e5fd43fd14d99259b4883e4320c882b0e9f7977. 서버·컨트롤러·작업 큐에서 실행하지 않았고 기존 A/B 소유권을 바꾸지 않았다. 기존 한글 PNG를 사용했으며 새 생성은 0건이다.

| DDS | 결과 SHA-256 | 직접 복구한 내용 |
| --- | --- | --- |
| Q106 / 788CE557 | `124264fffa16afd22b35e2deacb727c011a5245d20540702d5493347077913d4` | 상급자용, 흑·백 변속기. 기존 2개 수정과 로고·레버 픽셀 보존. |
| Q154 / 4D38BBB0 | `b1228584751e6668caba74df87feee11309ab3a1270528651e82e08b32d33fdd` | 멀티플레이와 차량 사진 복구. 새 라이선스 만들기·라이선스 선택 두 위치 추가. 등록 범위 밖 영문 3곳은 남음. |
| Q188 / 8C259C68 | `647b1e5c2ad5ce538a202320452f3c1c802003ac262c2bafa745c8d2b77d7b53` | ‘Complete’ 잔상 제거, 고스트 카 한 줄로 교정. 다른 4행 바이트 동일. |

세 저장 DDS 모두 C1_STATIC_PASS(해당 문구 범위). 실게임 UNTESTED, 정식 배포 미승인. 기준 목록 954곳 중 기계 합성 383곳·HOLD 571곳은 인수 당시 그대로 동결했다. 이번 시험에서 기존 HOLD 4곳을 별도로 복구했다(Q106 2, Q154 2). Q154 기본판은 중간 산출물이므로 중복 집계하지 않는다. Q188은 이미 기계 합성으로 기록됐던 두 문구를 바로잡았다. 기존 Q054 큐의 발송 불명 3건은 재전송하지 않았다.

- [기존 후보 7건 및 Q106 C1](../../qa_evidence/C1_QA_20261214_MAX_NATIVE_BATCH.json)
- [Q154·Q188 수정본 C1](../../qa_evidence/C1_QA_20261214_MAX_REPAIRS_Q154_Q188.json)
- Q154: 정확한 B225 근거는 `localization/graphics/role_B/20261007-B-MANUALQA225-4D38BBB0/B225_4D38BBB0_REPORT.json`. 재사용 PNG는 `localization/automation_inputs/candidate_outputs/B/`, 파일명과 해시는 스크립트에 명시. 산출물 옵션은 `python recover_q154.py --source SOURCE.dds --prior PRIOR.dds --inputs PNG_DIRECTORY --b225 B225_REPORT.json --out NEW_DIRECTORY --expanded`. 이전 후보는 위 Actions run의 TEST_ONLY ZIP에서 상대 경로 일치 항목을 사용한다.
- Q188: `python recover_q188.py SOURCE.dds PRIOR.dds PNG_DIRECTORY NEW_DIRECTORY`. PNG 두 개는 고정 기준의 `localization/automation_inputs/candidate_outputs/A/` 및 `.../B/`, 원본·이전 DDS와 PNG의 SHA-256 및 대상 영역은 스크립트와 [검증 증빙](q188/proof.json)에 기록. `test_q188.py`는 원본·이전·수정 DDS를 각각 `Q188_SOURCE`, `Q188_BASE`, `Q188_DDS`로 지정한다.
- 다음 P0: Q121 차량 선택·차량 정보의 유형별 경계와 Q205 옵션·랭킹 제목. Dino 보호 및 실게임 확인은 새 원본 근거로 별도 검증. C1 정적 통과만으로 기존 OPEN 신고를 종결하지 않는다.
