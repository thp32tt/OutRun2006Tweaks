# 2026-12-26 localization residual audit (v25)

Status: IN PROGRESS. Actual game runtime remains UNTESTED. No deployment.

The previous 104 installed DDS-path inventory is not the complete game UI and the 954 registered ROIs are not exhaustive. Full-atlas English OCR and visual inspection, not just registered ROI OCR, found additional visible English including an entire keyboard mission atlas variant.

- Baseline direct archive SHA256: b3e4187e903b37201daa9af658e3ee4e97e3c0b3116d75fd8ecd56a657727151 (v23)
- Separate v24 road-test SHA256: 4387fbedc527aeac953d25da8122737dcdf43efd22334df22a95436b586c51ce
- v25 direct 9 DDS archive SHA256: 60c15ce0c2ae03f923f75b45574098524b38639521cd2adb2704caaa6d4818bc
- v25 exact rollback archive SHA256: 01bce0d4c656b4f2583fe0616cee74827cb3bd990d8a9ac66791ece1aff7a995
- Private source/receipt kit SHA256: ece50fdbb5406a016445a440a9917b54a811b33c2aa00cb363a04fbeca7a6cc5
- 23 explicit new physical text regions in 9 files; not added to the registered lifetime count without exact registration proof.

| Asset basename | Variant | Region changes |
|---|---|---:|
| FD90AA9_1024x1024.dds | common | 1 |
| FEF70E85_512x512.dds | common | 1 |
| 39229D64_1024x1024.dds | Keyboard | 12 |
| 39229D64_1024x1024.dds | PlayStation/Switch/Xbox | 2 each |
| 31C58963_512x256.dds | PlayStation/Switch/Xbox | 1 each |

Static verification: independent archive readback, 9/9 source/result hashes, identical DDS headers, zero changed pixels outside declared rectangles, exact rollback; native visual check of localized labels and preserved button tokens. Existing approved Korean glyph/donor regions reused across equivalent geometry. No game binaries, original textures, or private package data committed.

Next action: audit all remaining text-bearing assets beyond 104 paths; original HD repository inventory has 200 UI/Menu DDS paths including alternates, 123 unmatched by basename + immediate parent. Preview generation is underway; classify actual text and distinguish alternate/background-only artwork before creating additional patches. Do not stop on runtime-test waiting or treat OCR silence as completion.
