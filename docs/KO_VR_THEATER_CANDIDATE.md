# VR theater-only Korean runtime literals (isolated test source)

TASK_ID KO-RUNTIME-FIELD-THEATER-DEC26, attempt 1. Parent is exact latest general VR field test 9b53dbe78e98497a32e113bbb5dc5c2a0eee958d; borrows the previously CI-validated runtime-literal implementation, not its older source graph. Not an AC, DX11 or headset-validated build. No release or installation. Use ONLY a separate backup/test v0.03 compatible regular install if a distributor authorizes after Windows build.

Gate: overlay enabled, VR enabled, positive UI scaling and letterbox settings, Korean Windows font, separate empty localization/enable-ko-v003-field-theater.flag. The existing desktop marker cannot enable VR. No flag changes the game by default. Remove the flag and restart to revert. Overrides never cross from desktop to VR after init. Runtime game data and both printf signatures must match.

Render boundary: the two stock printers provide IDs, ImGui background list renders Hangul before Overlay::render ends its frame, and stock D3DEndScene submits it to the existing single theater source. No separate per-eye draw, no pose/rotation/neck offset, no shader or framebuffer hooks, no AC modifications. Projected race scenes and ambiguous results/loads stay original. Theater substitution is limited to STATE_TITLE, STATE_MENU, STATE_SELECTOR, STATE_SUMO_FE; existing Game::is_vr_gameplay_presentation overrides all of them. The stock menu-content bounds map 640x480 including both wide side rails and portrait top/bottom rails. F11 stays on top; DrawData is submitted once in the existing owner. Synthetic state/4:3, wide and eye-size tests are not Quest evidence.

Device test, before any default: start with normal VR/no marker; confirm same executable/overlay settings on both copies. In opt-in copy compare title/options and car selection in HMD and mirror, look for readable centered Hangul in both eyes and no double text. Enter race, pause/return to menu, resize/recenter, open F11, then remove flag/restart to verify original. No claims yet about world HUD, results, AC or DX11.


Exact new parent: 9b53dbe78e98497a32e113bbb5dc5c2a0eee958d (Library receipt OutRun_VR_9b53dbe_FIELD_ONLY.zip). Existing R26 late sky correction, heading carry across race return, tracking/recenter, device-reset and host source unchanged. The candidate is not a portable replacement package or proof of actual HMD play.

This branch is admitted into the existing exact R41/XR-frame field ZIP verifier (six members, source+DLL+host hashes, native launcher execution fixture), not the public release publisher. Marker files remain absent by default.
