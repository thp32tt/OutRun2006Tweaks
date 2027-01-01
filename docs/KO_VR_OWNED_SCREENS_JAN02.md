# Korean VR: source validation for course and score screens

Source-only successor to Korean VR RC3 commit `cbe81292ae0658eb50883e73f27ddd7f3f67f710`. Not a wheel DLL, a sky-flicker fix, a signed Windows build, or a headset-verified release. This change does not modify the VR host, center, stereo, camera, controller handling, or original game files.

| Candidate screen | Exact source coverage | Boundary |
|---|---|---|
| Course/stage mission selection | Native copied widget: IDs 1122, 1123 and 897. | Requires the actual owning widget, original contents and setter provenance. Does not establish every course-introduction screen. |
| Course-name list | 66 table cells checked against original parent, child slot, draw function and source. Reverse, T/BT/BR layouts matched independently against the original English catalogue. | This particular list may belong to a debug/optional menu. Not evidence that all 66 names display during race introductions. |
| Native results / time rankings | Exact ID and caller for 1092, 1093, 1094. Result and T_RANKING states only; reuses non-immersive 4:3 geometry. | No generic draw or additional immersive GOAL/TIMEUP path enabled. |
| Post-score online ranking question | Header 969, body 968, Yes 497 and No 498. The exact visible modal, phase and original copied text must match. One-/two-line body validated before drawing. | Rendering only. Does not change choices, network or uploads. Unknown formats or clipping fall back to stock. |

## Verification

Run from the repository root:

```sh
python tools/test_ko_vr_dedicated_dec30.py
python tools/test_ko_hud_route_source.py
python tools/test_ko_vr_pair_dec30.py
c++ -std=c++20 -O2 tools/test_ko_desktop_literals.cpp -o /tmp/ko-literal-tests && /tmp/ko-literal-tests
```

Optional private check: `python tools/verify_ko_vr_owned_jan02.py GAME_EXE ENGLISH_US_BIN`. Set `OR2_VR_TEST_STOCK_EXE` and `OR2_VR_TEST_LANG_FILE` to those same files to exercise the actual compiled runtime fixture with real source labels. A synthetic fixture is used in their absence. Neither original input is included. Tests cover incorrect modes, pointers, widget slots and visibility, queue/position guardrails, text mismatches, classification of existing immersive routes, and stale fields after reuse. Source capture, stubs and tests do not substitute for a Windows build or checking both eyes on the device.

In-game acceptance: check course/stage mission prompts, normal and reverse courses, and Time Attack through finish, results, ranking and any ghost-upload modal. Check playable controls and original layout. If English remains, identify the exact screen/phase rather than enabling a blanket replacement.
