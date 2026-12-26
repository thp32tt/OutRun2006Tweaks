# OutRun v0.03: desktop Korean literal lane (source candidate)

Base: release tag v0.03, 2446269aa33bc3c90a2a57f36a650cdd4d4fd5d7. Do not install this build over a newer VR/AC build. Default output is stock. Only the desktop path is implemented. No game files, saves, DDS, fonts or executables are shipped in the change. No ASI or DLL is deployed automatically.

The existing catalog (TSV Git blob 19880728d08e1f6fb96d8034099681a287fc6267 / JSONL 890c6c4052b57952ae15bedcd9524897841c7bb7) has 1,355 non-null IDs and one null sentinel (1355). All decoded TSV records match the JSONL. The embedded 1,125 rows are ordinary reviewed Korean literals without %. 185 records have no Hangul, 41 contain %, and four special records have raw segments; not all excluded rows represent visible English defects. These counts are NOT live coverage.

On a separate stock v0.03-compatible desktop test copy with a successful Win32 build, enable the existing overlay, disable VR and create an empty localization/enable-ko-2d.flag beside the candidate DLL. Use Windows Malgun Gothic. Restart; compare the game's Screen Position/options labels against the same copy with the flag removed. Verify F11, resolution changes and the first race before any distribution. For rollback remove the flag and restart, or restore the original binary. Keep VR/AC and the DDS installation intact. No user result is assumed.

Exact resolver and both stock printer prologues are validated; no resolver replacement. Only live string-table pointer matches whose aliases agree qualify. Unrecognized executables, formatted originals/translations, copied/formatted strings, control bytes, queues at capacity, wrong render thread, and missing Korean font fall back to stock. No va_list reconstruction, name entry or save changes. The pre-EndFrame draw list is behind F11. Actual in-game coverage, UI positions and Win32-device behavior are independent of build success. Race HUD drawn as DDS is outside this change. Future stereo work needs a per-eye owner with real PC/HMD evidence.

TASK_ID: KO-RUNTIME-LITERALS-DEC26 | lane: opt-in desktop, isolated | attempt: 1 | runtime: UNTESTED. Exact-SHA Build/Win32 and a recording of Screen Position/menu transitions on a test copy are separate gates.

The first 16 distinct submitted text IDs are logged without raw menu text or player data. A queued ID is not proof of correct pixels. At font initialization every row is checked for complete glyph coverage; if a character is unsupported the original is retained.
