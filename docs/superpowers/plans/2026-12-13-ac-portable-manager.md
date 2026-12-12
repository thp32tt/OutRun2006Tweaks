# AC portable manager implementation plan

User scope: apply a local model without the script launcher; desktop and VR all-views renderer lives on its own branch. This lane must not claim visibility or modify game source.

1. Exercise a Windows GUI manager in a Korean path with no shell PATH and observe child probes, malformed input, verification, repeat launch and reversible installation. Only synthetic executable pins may differ, and such a build must be plainly marked and never uploaded.
2. Build an x64 desktop Framework WinForms GUI from tools/ac_portable/Manager.cs using the Windows runner. Embed exact x86 DLL, x64 host and digests. Preserve retail game, source folder, old AC receipts and all settings and model folders. Package one root executable, licenses, instructions, integrity record. No shell or script at runtime.
3. Isolate selection, CLI, GUI and logging from live D3D. Render after explicit 2D or VR choice, not at GUI startup. Require selected car folder in the existing catalog, original integer slot and optional skin, clear stale launch variables, set child-only diagnostics. Test same path from QA CLI and WinForms.
4. Require exact SHA CI and independently verified extract before handoff. No proprietary content. No public release. Runtime validation remains UNTESTED until actual player sessions.
