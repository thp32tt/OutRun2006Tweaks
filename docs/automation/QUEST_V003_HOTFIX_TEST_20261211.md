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

## Astra follow-up candidate (vr-quest-cockpit-v2-fix-20261211)

This isolated follow-up inherits the field hotfix at
`218741fc7cfc20466060ffa968328f73badaf53f`; public v0.03 stays unchanged.
Use the new ZIP's own source and binary hashes, not the earlier candidate's CI.

- Compare fresh v0.03 and the candidate on the same route, car, OpenXR runtime
  and graphics settings. Record the first countdown, one known flicker checkpoint,
  GOAL, and a normal mid-race control. Note any missing sky element, dark flash, or
  remaining flicker. If using the optional SkyGlow effect, repeat once with it on;
  the geometry comparison should use the same setting across both binaries.
- Compare HUD clipping in the left and right eyes, then open F11 and return to the
  race. Look for a rectangle edge visible in only one eye or a residual clip after
  hiding the menu.
- With the game still alive, test stopping/restarting the OpenXR runtime in the
  startup/stopped state. The host must report loss and retire, not spin. The public
  launcher is not a watchdog: restart the game/VR launcher after the runtime is
  back. Do not interpret a normal headset removal/re-wear (same session) as
  an instance-loss test; the existing re-wear test still applies separately.
- Log acceptance with Quest 3/VDXR separately. Source regressions and a Windows CI
  build do not prove visible sky or HUD correctness.

## Crash hardening follow-up (vr-quest-cockpit-v2-crashfix-20261211)

- Back up and replace both binaries as above. Do not mix the v0.03 original host with this DLL or vice versa. Use the supported executable from your v0.03 installation.
- In Quest 3/VDXR, repeat the same car/course/starting menu from the reported loading crash. Include cold launch, first stage, next checkpoint, GOAL and exit back to desktop. Repeat one ordinary 2D launch and confirm wheel/FFB still work if used.
- Test headset removal/re-wear at the title/menu separately from a full OpenXR runtime stop. End a brief active race normally to check teardown. Do not assume a recovered Quest runtime automatically restarts the public launcher.
- If a problem occurs, note whether the game or only the VR host closed. Record which test ZIP, headset/runtime, car, course, and when. A crash signature or the primary crash log is more useful for first triage than the full memory dump.
- Windows/CI and fault-injection tests are not physical Quest 3 repro or proof that the original loading crash is gone.

## Audit follow-through: Quest 3 + VDXR acceptance

This section is a playtest, not a confirmation of on-device fixes. Check the ZIP's
`SOURCE_SHA.txt` and paired binary hashes. Keep the previous two files so they
can be restored together; do not replace an INI or game EXE from any overlay.

1. **Loading:** use the previously affected car and course first. Start a race,
   return to the menu and start again. Note car/course and whether the game or
   XR host exited. Collect the diagnostic ZIP if an exit occurs.
2. **Headset and F10:** verify menu position and saved seating, open the VDXR
   overlay or remove/re-wear the headset, then return with valid tracking. Press
   the application's F10 before and after this transition. Confirm a stable menu
   and one visible response to recenter, including after restarting the host.
3. **Stereo:** check start countdown, a sky/course transition, and race results.
   Compare both eyes for clean and equally clipped HUD, including F11. Use
   SkyGlow OFF as the default baseline; if testing ON, record it separately.
4. **Recovery:** with a normal play session, cover focus loss and ordinary host
   exit. If reproducing desktop capture loss without disrupting the session,
   confirm no previous menu view persists after the source changes. Note any
   black/one-eye frame and whether it recovers; do not infer the historic crash
   cause from a clean run.
