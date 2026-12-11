# Quest v0.03 audit follow-through

- TASK_ID: QUEST-V003-ASTRA-AUDIT-FOLLOWTHROUGH-20261211
- Target: `vr-quest-cockpit-v2-crashfix-20261211`; base `810c23a8a0d568f91f5f7ad696a36a2358136079` (record-only over tested audit SHA `fda0c58e2d239c6726586e257ae7ba34fdbb97f0`).
- Public baseline/tag unchanged at `2446269aa33bc3c90a2a57f36a650cdd4d4fd5d7`. Only R26+HUD/Quest v0.03 target, no experimental backend or public release promotion.

1. Producer: exact-slot producer completion, real R9 Present publication, cross-run-safe ACK handling and slow-consumer regression (red base, green fix).
2. Host projection: admit cached stereo only when last released pixels of its referenced swapchain are valid; failure after acquire/right-eye/return must not use stale views to advertise bad pixels. Guard actual call sites and ACK ownership.
3. Render hook activation: gate all R9 callbacks while non-ready, preserve callable originals in inherited rollbacks, guard exception boundaries; separate foreign buffer shadow accounting.
4. XR lifecycle: split tracked-visible automatic focus from unresolved manual ownership; requeue accepted F10 on failed terminal teardown; retire primary and fallback capture together.
5. Visual: restore shader HUD scissor and preserve scope-specific XYZRHW/F11 behavior; fail closed on partial optional SkyGlow, leave default OFF and existing sky transitions intact.
6. Startup/content: preserve unpackaged crash evidence; handle incomplete log recording, FLAC allocation pressure and failed DirectInput export lookup; keep supported EXE checks tied to byte evidence.
7. Integrate each isolated diff, repeat deterministic failure branches plus previous guards, and run the four existing GitHub checks at the exact result commit. Validate paired x86 DLL/x64 host overlay, manifest and SHA-256; do not replace the public release.
8. Keep runtime validation `UNTESTED` until matching Quest 3/VDXR evidence; record retained limitations and exact continuation. No asserted root cause for the historic user loading crash without system evidence.
