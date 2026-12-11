# OutRun 2006 VR v0.03 hotfix candidate — 2026-12-11

**Experimental source/build candidate; not a public release or verified headset fix.**
Base public branch: vr-quest-cockpit-v2-v0.03-release at 2446269aa33bc3c90a2a57f36a650cdd4d4fd5d7.
TASK_ID=QUEST-V003-FIELD-HOTFIX-20261211. Exact source SHA is in SOURCE_SHA.txt.

## Install / rollback

1. Exit game and host. Back up the v0.03 dinput8.dll and outrun-vr-host.exe together.
2. Copy the two new binaries over the corresponding existing v0.03 binaries. The hotfix ZIP contains no game executable or INI.
3. Keep your original game, INI, user settings and Start-OutRun-VR.cmd. Launch normally.
4. Restore both backups together if anything regresses. Do not mix old/new game and host components.

## Acceptance

- Menu: take off and re-wear HMD at title/main menu/selector; try returning from system overlay and a repeated F12. Menu should center once in correctly tracked LOCAL, remain world-fixed as the head moves, and preserve 4:3 and scale. Start a race; normal camera, cockpit/seat and wheel/FFB must remain unchanged. Test both immediate and delayed focus return.
- Sky: first countdown/start, all selected route branches, in-race checkpoints, final GOAL/TIMEUP; verify no flicker, no blank sky, no new dark flash or abrupt sky change unacceptable to the user. Compare ordinary mid-stage/slow-driving and 2D control. At the exact producer, only same-group overlaps suppress the lower-alpha record; unmatched components and alphas remain native; hardware optical correctness is UNTESTED.
- Crash: repeat the same loading path if known. If it crashes, send CrashDumps ZIP or loose signature/log/dump, course/car and OpenXR runtime. The candidate hardens optional evidence capture; it does not claim to know the loading crash root cause. Existing full test artifact includes SKY-DIAG and log collection when a detailed run is needed.
- Source, test profile, runtime, HMD and artifact identity must match before accepting optical correctness.
