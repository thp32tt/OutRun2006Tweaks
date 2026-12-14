# OutRun 2006 HD Korean localization · manual recovery

Scope: non-VR HD localization only, without the controller, portainer or an automatic queue. Existing assets, roles, queues, workflow definitions, and scoreboard are unchanged. This directory holds source and evidence, not a retail game or a release.

## Q106 · IGR-017 · C1_STATIC_PASS / TEST_ONLY

- Task: HDAT-45b7f05b8928e6c87820a68e, existing B input ownership. Relative target: `textures/load/spr_sprani_selector_cvt_Exst/788CE557_512x256.dds`.
- Source and prior candidate: exact identities in [proof](q106/proof.json). Existing baseline: [Actions run 45530926148](https://github.com/thp32tt/OutRun2006Tweaks/actions/runs/45530926148), artifact 14986748708; visual artifact 14985979823.
- Result DDS SHA-256: `124264fffa16afd22b35e2deacb727c011a5245d20540702d5493347077913d4`.
- Reused both pinned Korean PNGs for 상급자용 and 변속기. The latter is rendered in both original black and white slots. Prior 음악 변경 and 남은 시간: are byte-identical in their regions.
- Old CLEAN mask crossed 153 logo pixels and 65 gear-lever pixels. The new mask uses source alpha components, preserves all 31,491 logo and 18,869 lever pixels, and only changes the designated cells. Native 2048×1024 RGBA8, one mip, and the 128-byte source header are unchanged. Both RAW and FLIP-Y READABLE decode verified.
- Production verification: two isolated regenerations byte-identical. Independent C1 visually inspected ORIGINAL/CLEAN/saved DDS at native and 50%, checked written image direction, spelling, clipping, silhouette and protected graphics. The runtime issue remains OPEN; `RUNTIME_VALIDATION=UNTESTED`, `release_approved=false`.
- Reproduce with Node and ImageMagick 7 from an isolated folder containing the SHA-pinned inputs named in `q106/assemble_q106.cjs`. Run `node assemble_q106.cjs NEW_OUTPUT`. Detector via Pillow/NumPy/SciPy: `python verify_q106.py NEW_OUTPUT/788CE557_512x256.dds`. The assembly deliberately stops on input hash, pixel scope or existing output mismatch. Reference assets are not duplicated here.

Pinned input paths at [c03151f8](https://github.com/thp32tt/OutRun2006Tweaks/commit/c03151f87e25946f5d666214bd27a28c3acc8619) (the script names are on the left):

- `Q106-source.dds` ← `localization/graphics/hd_source/OR2-HD-GUI-v0.25.10a/` + relative target above.
- The two existing `Q106_*_source_k.png` files ← `localization/automation_inputs/candidate_outputs/B/`.
- `legacy/788CE557_{CLEAN_PLATE,SOURCE_TEXT_MASK}.png` ← `localization/graphics/role_B/20261006-B-USERREWORK202-788CE557-SLANT/`.
- `Q106-prior.dds` ← the above build artifact's nested `OUTRUN_HD_CLEANPLATE_REPAIR_TEST_ONLY.zip`, same relative target.

## Do not deploy older broken candidates

- Q154 / HDAT-e34182bd4129a3d9e67e831d / `437606a56dc83aa534fa06eec9baef74c8144687af0c6a0ed9ce0617ec009cf8`: MULTIPLAYER clean destroyed source car pixels.
- Q188 / HDAT-81d14ee93684d30fd7a4517b / `bc48d3eee80a0b5761fd8b9389ab97688c323859706f4c4d62687412985f490a`: English Complete remains outside the original narrow crop.
- This is an offline record: it does not mutate the Actions receipt state or send old HOLD records again.
