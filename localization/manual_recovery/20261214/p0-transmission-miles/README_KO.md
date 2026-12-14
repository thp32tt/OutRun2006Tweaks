# Q137 변속기 선택 · Q060 아웃런 마일 오프라인 수정

모두 TEST_ONLY 및 정확 SHA 독립 C1_STATIC_PASS. 실게임·C3 정식 검증 없음. 기존 보호 영역, 큐, 소유권, 인게임 신고 OPEN을 유지한다.

- Q137 `9afcfb3782fff137508e85d19e73df4f6e104c0209d927ecd3124e5f452a06b8`: 기존 B320처럼 영역 전체를 붙이지 않고 6개 표시 위치만 정돈했다. 아래 카본 패널의 원본과 다른 픽셀 2,516→0, y≥312 및 화살표/AT 아이콘 원본 그대로. 6개 표시 위치를 6개의 신규 번역 작업으로 합산하지 않는다.
- Q060 `9231340a2f7e9030836df7ed0a91685a9e9e119d0b467ebbd90c72aef570994f`: 금색 ‘아웃런 마일:’ 하나만 수정했다. BEST TIME의 남색 외곽선 278px을 보존, 기존 ‘차였어요!’ 표시와 나머지 8,322,392px은 이전 시험판 바이트 그대로.
- 입력은 c03151f8의 `localization/graphics/hd_source/OR2-HD-GUI-v0.25.10a/` 및 `localization/graphics/hd_candidates/` + 보고서의 target. 기존 B 보고서 및 마스크는 각 증빙의 repository_proofs와 SHA 참조. 이전 시험 DDS는 run 45530926148 artifact 14986748708 ZIP의 동일 대상. `qa_report.json`의 tasks 배열 [83](Q137) 및 [33](Q060)를 `ensure_ascii=False, sort_keys=True, indent=2`로 직렬화해 끝 개행 및 BOM 없이 task.json으로 저장.
- 빈 작업 폴더에 고정 입력 이름으로 배치 후 `python rebind_p0.py 137 WORKDIR`, `python verify_p0.py 137 WORKDIR --archive REPAIR_ARTIFACT.zip`. Q060은 060. 두 독립 DDS 해독기와 원본/CLEAN/최종 픽셀을 비교한다.
- [독립 C1](../../../qa_evidence/C1_QA_20261214_MAX_REPAIRS_Q137_Q060.json).
