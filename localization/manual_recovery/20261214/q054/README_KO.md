# Q054 키보드판 안내문 테두리 복구

- C1_STATIC_PASS / TEST_ONLY: `e9c368a6c844bbfa47bf0aff30c32a1d01125f0d4081eb96dd7aa14592fe2afe`.
- 소스와 기존 후보는 [증빙](proof.json)의 정확한 SHA. 원본 경로는 `localization/graphics/hd_source/OR2-HD-GUI-v0.25.10a/textures/load/Keyboard/spr_sprani_fruity_cvt_Exst/FA7BBB13_1024x512.dds`, 기준 c03151f8. 이전 후보는 run 45530926148 artifact 14986748708의 같은 상대 경로.
- 위쪽 ‘Hit the boost!’의 원본 흰 테두리 599px만 복원(행별 279 / 225 / 95, 완전 불투명 14). 원본의 4px 투명 행과 기존 한글 두 문구를 보존. 이전 합성과 다른 599px 모두 원본과 동일하다. 숫자는 복구 픽셀이지 새 번역 수가 아니다.
- `node restore_q054.cjs SOURCE.dds PRIOR.dds NEW_OUTPUT`는 고정 입력과 없는 출력 경로에서만 동작한다.
- 키보드판만 대상으로 했고 PlayStation/Switch, 기존 발송 확인 불명, 등록 HOLD 6곳은 그대로다. 실게임 검증, 승인, 배포 없음.
- [독립 C1](../../../qa_evidence/C1_QA_20261214_MAX_REPAIRS_Q054.json).
