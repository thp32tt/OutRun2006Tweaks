# Q095 모드 선택 그래픽 통과 기록

- 결과 `6eaf209a0083f178a2821919f5be0a0f176686d1b8b2457df7601d569524ef3c` (67,108,992B). C1_STATIC_PASS / TEST_ONLY. 실게임·C3 미검증.
- ‘아니오’의 버튼 배경 불투명 영역 86,585픽셀, 큰 ‘타임 어택 모드’ 두 곳 한글과 시계 레이어를 복원했다. 각 시계 21,588픽셀을 PSD와 대조했고, 대상 세 구역 밖 기존 DDS 16,515,882픽셀과 다른 세 한글은 동일하다.
- 전체 HD PSD v02 원본 아트를 사용했으며, 구 A137/C3 표시 후보 자체에는 남은 영문 픽셀이 있어 통째로 되돌리지 않았다. 소형 그림·15코스와 기존 13개 HOLD는 별도. IGR-014/015/016을 실게임 확인 없이 닫지 않는다.
- 재현: 입력 경로와 SHA는 [source_refs](source_refs.json) 및 [proof](proof.json). 새 폴더로만 실행: `node restore_q095.cjs inputs NEW_DIRECTORY`. 원본·최종은 GitHub에 새 바이너리로 올리지 않는다.
- [독립 C1](../../../qa_evidence/C1_QA_20261214_MAX_REPAIRS_Q095.json).
