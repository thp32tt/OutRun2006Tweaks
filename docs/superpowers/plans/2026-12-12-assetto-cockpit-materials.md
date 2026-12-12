# EXT16-015 original AC vehicle appearance
Separate candidate from EXT16-014 7d4c8bf. No changes to protected/release branches, the game executable, or assets.

- The isolated manager passes exactly one original car, canonical OutRun slot and optional original skin. The direct ac-kn5 path remains a fixed-function control.
- Resolve skin overrides only on the CPU model worker. Do not rewrite original files. Absent override files use embedded maps; explicit selection errors and unusable required maps fail to the stock car.
- Bind one descriptor per AC material (even when sharing textures), with distinct base/normal/specular-reflection/detail slots. Draw opaque and cutout geometry before depth-tested, source-over transparent geometry. Keep authored instrument motion and original glass geometry.
- Reuse the existing atomic two-eye scene owner and restore physically verified texture, sampler, shader constant, geometry, and raster state. Do not add a second XR session.
- Gate on actual source fixtures, Windows PS3 compiler and verified exact Windows test ZIP. Test a lawful F50 stock-vs-two-skins comparison on Quest/VDXR separately. CI does not prove headset optics.
- The candidate uses analytic environment lighting/reflection, not an AC/CSP renderer or live OutRun cubemap. A proven native scene environment lease is a separate requirement for reflected scenery; no fallback to guessed bindings or relabeling txMaps as ORM.
