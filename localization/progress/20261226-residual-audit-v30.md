# 2026-12-26 localization progress — v30

**In progress.** Runtime/gameplay/HMD are not approved or tested. This is a graphics-only cumulative test archive, no DLL replacement.

- Full 116 DDS candidate archive: SHA256 b931eb997e8a4373428b4db83334ed14da9e3c7fb8163fe6c96c1e1f968b0b09, 169408248 bytes; all DDS exact SHA/CRC, 93 unchanged from v23.
- Earlier v25: 9 files, 23 additional visible regions.
- v28 extra 7: SHA256 76bb4ca31f551a84a4528b35c5f8417b75740b969755b01ce49317a83be5e26d; exact rollback d993d04046f1510e5a00a2fb83e53dc08fb82e1a2ebaab4a59a7bed7a87a9439; 13 additional regions. Source receipt kit aa0693fb52eb5d93fb9dd7ca55de36730248d470ed87679fd6cff4fdef3ae22b.
- v30 extra 6: SHA256 26919a2e672b4ec5555b0f9d0725c3633434dfbaf5f4081543a5d5fa2bd9d29b; exact rollback cb8df236d90e8f08dfeace034309dee3ec5b16018e37c16d001b4eaf906f19db; source receipt kit e53776c9e9897f9e300c01f53f7738617a562facc7fe5900c15022a4f3b279ae; 83 additional regions.
- Total newly revised visible physical regions after reopening: **119**, not a registered lifetime count. 12 new DDS paths beyond original 104; all 12 source Git blob IDs match their actual HD Release counterparts.
- Original 123 unmatched Menu preview archive SHA256 ddac4a11ffcc847c9c19d48cf8b216797dd915e5e2afba87690a087087ab4330. All 123 CRC verified, OCR plus visual inventory. Many are backgrounds, controller symbols, brand, car models, unmodified proper track titles; gameplay/menu text is the focus. 
- New 6 path scopes: B71F5A24 (52), D2065DF6 (1 + affected mips 1–6 exact scopes), D7392288 (4), E330D423 (2), ED8A107B (2), F20926A9 (22). Independent readback of all sources/results, all mips and declared outside regions unchanged, exact rollback. No game data or original DDS committed.

Next: canonical HD Release UI 285 DDS paths: 104 known, 120 source blobs identical to the 123 reviewed Menu previews, 61 additional Release previews underway. Stock English/common Tweaks dump comparison yields 183 other UI paths not covered by HD Release; inventory scan queued separately. Exclude non-English language folders and use exact game path/hash. Do not stop because of a DDS or registered count.

Executable text lane: 1356 ID slots, 1355 TSV entries, 1170 containing Hangul; 1125 safe literal candidates compiled into isolated v0.03 2D c639889d (CI51892682927) and VR theater menu 99dc276e (CI51892995741). Actual in-game/HMD untested. Latest field 9b53dbe and AC 3774535c follow-up source/CI underway, preserve all current behavior. 
