# Pure-Maths Rendering Kernels (`ksma_pointlight`, `ksma_overbright`, `ksma_envmap`, `ksma_proj_uv`)

Four header-only, game-agnostic `KOSMOS Maths` kernels built strictly on `SH4ZAM` (`shz_*`),
each with a plain-C `_c` reference implementation and verified by `tests/host/tier1_fx_test.c`.

> Note: Domain-specific visual effects (such as foliage wind sway and aiming fade) live in
> `SH4DER-PVR` (`sh4der_foliage.h`), not in `KOSMOS Maths`.

## Kernels Summary

| Header | Purpose | Alignment | Error vs `_c` | SH-4 Cost |
|---|---|---|---|---|
| `ksma_pointlight.h` | Up to 4 dynamic point lights (positive or subtractive darkness) with quadratic attenuation | 4 B | `< 5e-3` RGB | ~30-45 cyc/vtx/light |
| `ksma_overbright.h` | Baked AO tint (`vcol / 128`), Fresnel rim, and 2.0x overbright split into `argb` + `oargb` | 4 B | exact / `<= 1` byte | ~20 cyc/vtx, 0 ms fill |
| `ksma_envmap.h` | View-space spherical or cylindrical env-map UVs via `XMTRX` | `mv` 8 B, arrays 4 B | `< 1e-4` UV | ~14 cyc/vtx |
| `ksma_proj_uv.h` | Orthographic scrolling UV projection via `XMTRX` | `proj` 8 B, arrays 4 B | `< 1e-4` UV | ~12 cyc/vtx |
| `ksma_refract_uv.h` | View-space screen UV refraction offset via `XMTRX` | `mv` 8 B, arrays 4 B | `< 1e-4` UV | ~16 cyc/vtx |

## Recommended Settings

- **`ksma_pointlight.h`:** 1-2 active lights per mesh (`radius = 3.0f .. 12.0f`), precompute
  `inv_r2` once per frame, and cull lights outside the mesh bounding sphere before calling.
  Negative RGB values subtract light for canopy shade or alcove darkness pools.
- **`ksma_overbright.h`:** `albedo_hint = {0.75f, 0.72f, 0.65f}`, `rim_rgb = {0.18f, 0.19f, 0.15f}`,
  `rim_power = 2`, `alpha = 0xFF`. Author baked AO with `128` as neutral `1.0`.
- **`ksma_envmap.h`:** Spherical mode (`u_scale = 0.5f, v_scale = -0.5f, bias = 0.5f`) with a
  64x64 twiddled matcap for wet metal; cylindrical mode for hair and anisotropic sheen.
- **`ksma_proj_uv.h`:** Bake `u_scroll` and `v_scroll` into `ksma_proj_uv_make()` once per
  frame (`u_scale = v_scale = 0.08f`, ~12.5 m per tile).

## `ksma_fog_linear.h` — Signed-Near Linear-Z to PVR2 Fog Table

Converts linear-Z `(near_m, far_m, min_opacity, max_opacity)` directly into the 128-entry PowerVR2
`1/w` fog table (`pvr_fog_table_custom`) using `ksma_exp2f`. Supports negative `near_m` for
non-zero baseline atmospheric haze at close range.

## `ksma_light_zone.h` — AABB-Culled Multi-Type Light Zone Evaluator

Evaluates directional, point, spot, capsule, and negative-sphere zone lights with AABB culling,
Rec.601 shadow-caster priority scoring, and temporal smoothing (`t` lerp with re-normalized
`key_dir`). Recommended: 8-32 lights per room, precompute `inv_r2` at load, smooth with
`t = 0.15f..0.25f` per 30 Hz frame. Alignment: 4 B, 0 KB VRAM.

## `ksma_decal_proj.h` — Tangent-Frame Decal Quad & Ground Shadow Projector

Builds an orthonormal `(tangent, bitangent, normal)` frame from a surface normal and forward hint
(with safe fallback when parallel), then projects 4 CCW quad corners and UVs offset along `normal`.
Also provides `ksma_decal_project_shadow()` for height-faded ground contact shadows. Recommended:
`normal_bias = 0.015f` on ground, `0.02f` on walls. Alignment: 4 B, 0 KB VRAM.
