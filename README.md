# KOSMOS Maths

A bridge to SH4ZAM for the Dreamcast's SH-4, made for SH4DER-PVR and open to anyone. MIT licence (`LICENSE`).

**A bridge, not SH4ZAM.** KOSMOS Maths is a bridge. It is not owned by, maintained by, endorsed by or affiliated with Falco Girgis or the SH4ZAM project in any way, and Falco Girgis has nothing to do with it. SH4ZAM is a separate project (https://github.com/gyrovorbis/sh4zam). If something in this folder gives you trouble, report it to this repository (SH4DER-PVR, which uses it, has the same author), never to SH4ZAM or Falco Girgis. Why it is based on SH4ZAM: it uses SH4ZAM as its library and adds what SH4ZAM does not have (batch and array forms of the maths, some PVR-vertex and shadow kernels), and where SH4ZAM already has a routine it only wraps SH4ZAM's own call, so SH4ZAM's name, results and credit stay with SH4ZAM.

A header-only sister include of SH4ZAM for the Dreamcast's SH-4: batch routines SH4ZAM does not have, and reworked versions of some of its routines under a `ksma_` name with the same signature. On the SH-4 they use FTRV, FIPR and FSRRA; anywhere else they are plain C on SH4ZAM's software back end. SH4ZAM is used as its own library: put its `include` on the path next to `include/` here, then `#include <ksma.h>`. `ksma_override.h` (not part of that include) puts SH4ZAM's own names on the reworks, one compile-time switch a group of routines (below). `KERNEL_GUIDE.md` says how a routine is written, tested and costed. Thesis: `doc/THESIS.md` (the mathematics, the method, findings about SH4ZAM, a console's results, suggestions for upstream). Handover: `doc/HANDOVER.md`. Upstream: the arcsine and arccosine are in SH4ZAM now (cff97e8).

Checks, all hidden and one at a time (host tests, SH-4 compile checks, the SH-4 code run instruction by instruction in `tests/sh4run`, a cycle ESTIMATE table): `python tests/run_checks.py` with the repository's Python; `--only <topic>` for one header, `--hw-model off` to run without the third party's bit-exact FIPR / FTRV / FSRRA models (`tests/third_party/sh4_fpu_approx`, its own MIT notice, tests only). `tests/sh4run` stops a run on an unaligned load or store, a register a call must keep, a cache line allocated and not filled: a pass is the "alignment: checked" of every instruction a routine executed.

| Header | Routine | Bit-identical to the scalar form / to SH4ZAM's routine | Cycles E (before -> after) |
|---|---|---|---|
| `ksma_planes.h` | `ksma_planes4_outcode_batch`, `_planes4_dist`, `_planes4_outcode` (four planes against points, one FTRV) | NO: FTRV rounds once; error <= (P + abs R) x 2^-21 | 57 -> 18 a point |
| `ksma_planes.h` | `ksma_planes6_cull_batch`, `_planes6_sphere` (a sphere against six planes, FTRV + 2 FIPR) | NO: the same bound | 89 -> 28 a sphere |
| `ksma_xform.h` | `ksma_xform_vertex32` (32-byte vertices through XMTRX with their view-space clip codes, two in flight) | YES: the same FTRV, compares against one product each | a vertex: 19 -> 14, + side bits 36 -> 22, + all seven bits 58 -> 33 |
| `ksma_project.h` | `ksma_project_vertices` (records of any stride through XMTRX into 32-byte records in one pass: near-first clip code against four independent slopes, screen point, vertices marked "not needed" left alone) | YES against the plain loop built with -ffp-contract=fast: the same FTRV, FSRRA, compares and fused sums | a vertex: with the clip tests 80 -> 33, without 45 -> 26, behind the near plane 38 -> 24; a marked vertex 11 -> 7 |
| `ksma_vertex.h` | `ksma_vertex20_unpack` (20-byte quantised vertices to 32-byte float records) | YES for position and normal; u, v one fused rounding | 67 -> 29 a vertex |
| `ksma_normal.h` | `ksma_normal_pack`, `_unpack`, `_lit1` (one light), `_lit4` (four lights, one FTRV a vertex), `_oct_decode` / `_oct_encode` (a unit normal in one 32-bit word, 10-10-10 snorm, no normalise; the octahedral form is vertex20's normal field) | NO: a lit byte within 1 of 255 of the float normal's (host test); the SH4ZAM forms within 1 of their C references. PROTOTYPE, host tested, no SH-4 assembly | speed ESTIMATE only, NOT RUN on a console |
| `ksma_vec2.h` | `ksma_vec2_perp`, `_perp_cw` (the quarter turn of a 2D vector: a swap and a negate, exact) | YES, exact (host test); no SH-4 assembly | no console figure |
| `ksma_line2.h` | `ksma_line2_clip` (Liang-Barsky: a segment against a rectangle, both ends inclusive, as two parameters) | NO: the cut uses SH4ZAM's reciprocal; end points within 3e-5 of the edge in the host test; no SH-4 assembly | no console figure |
| `ksma_light.h` | `ksma_light_wrap` (wrap Lambert), `_rim` (edge darken, power), `_room_ao` (soft corner occlusion from up to three planes), `_rgb4_batch` (four coloured lights, one FTRV a vertex), each with a batch and a `_c` reference | NO: SH4ZAM's `shz_expf` has a documented relative error of up to 3.9 percent (exp(0) about 0.971), so the room occlusion is up to 4.65e-3 from the exact one in the host test; `shz_powf` puts a fractional rim power (p = 3.5) up to 3.62e-2 off; a whole rim power uses `shz_powif`; no SH-4 assembly | no console figure |
| `ksma_exp.h` | `ksma_exp2f`, `ksma_expf` (2^p and e^p: p split into a whole part and a fraction, a degree-5 polynomial and the exponent bits; one code path, no compile-time-constant branch; held to [-126, 127] in the exponent) | NO: 2^p within 2e-7 of double precision, e^p within 2e-7 + 1e-7 x abs p (host test); exact at whole p and e^0 = 1. SH4ZAM's `shz_expf` is up to 3.9 percent off; no SH-4 assembly | no console figure |
| `ksma_gather.h` | `ksma_unpack3_gather`, `_copy3_gather`, `_prefetch_gather` (scattered entries of a bit-packed or float table, 3 to 48 bits a vertex) | YES: integer work and 32-bit copies | 44 -> 24 a vertex (36.5 with its prefetch passes); copy 16 -> 12.6; 35 bits a vertex 74 -> 73 to 77, no gain in the model |
| `ksma_bsp.h` | `ksma_bsp_descend_single`, `_descend_segment` (a sphere or a segment down a solid-leaf BSP tree, one FIPR a node, to the first node it straddles) | YES against its C form on the SH-4 (the same FIPR); NO against scalar multiply-adds: error <= (P + abs R) x 2^-21 | a node: sphere 33 -> 36 (C form 30), segment 41 -> 41 (C form 36); the SH-4 default is the hand-written loop, slower than the C form in the model; kept for its next-node prefetch on a cache miss, which a console timing decides |
| `ksma_quat.h` | `ksma_quat_nlerp_batch`, `_quat_mult_batch`, `_quat_normalize_batch` | NO: FIPR and FSRRA; 2^-19 a component, (P + abs R) x 2^-20 for the product. Agreement with SH4ZAM's single call, checked by the host test: `shz_quat_nlerp` within 2^-19 a component (outside the band where the shorter way is undecided), `shz_quat_mult` within (P + abs R) x 2^-19 (the same bits in a strict build), `shz_quat_normalize` within 2^-19 a component | 71 -> 28, 55 -> 27, 31 -> 11 a quaternion |
| `ksma_vector.h` | `ksma_vec3_dot_batch`, `_vec3_normalize_batch` (FIPR, pair loads) | NO: (P + abs R) x 2^-21; about 2e-7 relative. Agreement with SH4ZAM's single call, checked by the host test: `shz_vec3_dot` within (P + abs R) x 2^-20, `shz_vec3_normalize` within 2^-19 a component | 14 -> 7, 24 -> 12.75 a vector |
| `ksma_vector.h` | `ksma_vec3_magnitude_fipr`, `_vec4_normalize`: SH4ZAM's `shz_vec3_magnitude` and `shz_vec4_normalize`, called underneath (the FIPR squared length is SH4ZAM's own switch `SHZ_SH4_DOT_FIPR`). `_vec3_dot4`, `_vec3_cross_batch` | The two wrappers: YES, they are SH4ZAM's routines (`wrap_test`). dot4 and cross YES against `shz_vec3_dot` and `shz_vec3_cross` (dot4: but the sign of an exact zero) | 61 -> 50 a quad; cross 20 -> 20 (no gain) |
| `ksma_sqrt.h` | `ksma_sqrtf`, `_inv_sqrtf`, `_hypotf`, `_vec2/3/4_magnitude`, `_magnitude_inv`, `_distance`, `_normalize_safe`: each is SH4ZAM's routine of the same name, called underneath | YES, they are SH4ZAM's routines (`wrap_test`, `sqrt_test`, `sqrt_check`) | the same as SH4ZAM's |
| `ksma_trig.h` | `ksma_asinf`, `ksma_acosf`: SH4ZAM's `shz_asinf`, `shz_acosf`, called underneath (SH4ZAM took this layer's rework as cff97e8, #92) | YES, they are SH4ZAM's routines; within `SHZ_ASINF_ERROR_MAX` (8e-6 rad) of the true angle | the same as SH4ZAM's |
| `ksma_atan2.h` | `ksma_atan2f`: SH4ZAM's `shz_atan2f`, called underneath (SH4ZAM took this layer's rework as cff97e8, #92; the number of terms is SH4ZAM's `SHZ_ATAN2F_TERMS`, and `KSMA_ATAN2_TERMS` must equal it) | YES, it is SH4ZAM's routine; within `SHZ_ATAN2F_ERROR_MAX` (1.4e-5 rad with 5 terms) | the same as SH4ZAM's |
| `ksma_shadow.h` | `ksma_shadow_compare_batch` (N points against a depth map: one FTRV a point, the planar compare of one texel or four blended, the surface's two axes given per batch; reads XMTRX, does not change it) | YES to the planar compare it replaces, byte for byte on the software back end, in strict builds and with `-ffast-math -fno-unsafe-math-optimizations`; NOT claimed under plain `-ffast-math` (KERNEL_GUIDE.md section 8). SH-4: the same C; FTRV bound; identical axes take the fallback | a point, `-O3 -ffast-math`: 634 -> 489 (pcf 1, texel bias); `-O2`: 677 -> 647; pcf 0 and bias 0: 270 -> 184 at `-O3`, 281 -> 282 at `-O2` |
| `ksma_tri_row.h` | `ksma_tri_row_step` (one triangle row into a 16-bit depth row: the edges by running adds, a covered texel's depth by one FIPR; `_c` the running-add row, `_sh4` the SH-4 loop) | `_c`: YES under strict IEEE flags (the running-add row it replaces); `_sh4`: NO for the depth (a dot product against running sums), the coverage is the running sums' own, the FIPR bound (largest product + result) x 2^-23 | E a texel, -O3: covered perspective 43 -> 44, rejected 12 -> 10; covered flat 27 -> 30, rejected 11 -> 10. A gain on rejected texels only; not measured on a console |
| `ksma_pvr.h` | `ksma_pvr_project` (32-byte PVR vertices with a model-space position through XMTRX and the perspective divide, into the 32-byte vertices the tile accelerator takes: one FTRV, FSRRA of W W, the other five words carried, two vertices in flight) | YES against its plain C form on the SH-4: the same FTRV, FSRRA and products | a vertex: 39 -> 19.5 (the plain loop with a divide for 1 / W: 39). MEASURED on a console: 21.15 against the plain form's 43.19 in the cache, 58.09 against 74.07 out of it; kept |
| `ksma_strips.h` | `ksma_strips_send`, `_capture` (short triangle strips of already transformed vertices to the store queues or to RAM: the clip-code reject, the facing test, the perspective send and the end-of-strip flags in one SH-4 loop, with no call per vertex; a triangle that needs clipping is handed back to the caller; `_walk_c` the plain C form). `ksma_strips_fan_send` (the clipper's convex pieces as fans, three vertices per kept triangle, each vertex projected once, in the same store-queue run). `ksma_strips_near_send`, `_near_clip` (a handed-back triangle clipped against the near plane, the pieces sent as fans in the same run, each triangle only while the budget is above the reserve, so a call never writes more than the budget) | YES against its C form on the SH-4, both destinations; the C form YES against the plain loop built with -O2 -ffast-math -ffp-contract=fast (the same products, negates and fused sums). The fan sender YES against the strip walk on the same vertices, on purpose, so a strip triangle and a clipped piece share exact vertices; it can differ from a plain cx + x inv sx sender by up to 1 ulp. The near clip NO: the cut's t goes through FSRRA; each cut point within 2^-20 abs(out - in) + 2^-23 abs(value) of the exact point, checked on the host and on the SH-4 | a strip of 3.2 indices on average, -O2: cull on 177 -> 144, cull off 199 -> 149 (C form 222 and 258) |
| `ksma_xmtrx.h` | `ksma_xmtrx_project_point3_batch` (an array of points through XMTRX and the perspective divide: X / W, Y / W, 1 / W by FSRRA; three points in flight), `_transform_point3_batch`, `_transform_vec3_batch`, `_transform_vec4_batch` (an array through XMTRX, two in flight). Strides for both arrays, in place allowed, both arrays prefetched 64 bytes ahead (`KSMA_XMTRX_PREFETCH`). SH4ZAM has the single calls and no array form: off the SH-4 these are the loop of its call | YES against the loop of SH4ZAM's single call on the SH-4: the same FTRV, FSRRA and products | a vector: projection 26 -> 11; point3 / vec3 13 -> 9.5 (7.5 without the prefetches); vec4 15 -> 10.5 (9). The projection MEASURED on a console (h3, 2026-11-25, one console): 14.15 / 45.99 a vector in / out of the cache, against KallistiOS's `mat_transform` 13.38 / 42.86: **demoted**, use `mat_transform` on a hot path, keep this only where the bytes must equal SH4ZAM's. The other three: untimed, not for hot paths |
| `ksma_sqsend.h` | `ksma_sqsend_begin`, `_end`, `_vtx`, `_vtx_oargb`, `_vtx_col`, `_ground`, `_model`, `_model_batch` (direct SH-4 store-queue ping-pong vertex and strip emitters for the tile accelerator, with plain-C reference sinks and SoA-to-AoS packers) | YES against the plain-C reference sinks on the SH-4 (all 32 bytes per transfer, store-queue order, return value; `ksma_sqsend_vtx_oargb` matches `ksma_sqsend_vtx` except the explicit offset colour word) | `ksma_sqsend_vtx_oargb` (float stores through one pre-decrement pointer): a vertex in a copy loop, against plain C stores, 19 -> 19 cycles, 33 -> 26 instructions; no console figure |
| `ksma_sqsend.h` (headers) | `ksma_sqsend_hdr`, `_hdr32` (one 32-byte polygon, sprite, modifier volume or intensity header through the same store-queue ping-pong, so a header can sit between strips inside one `ksma_sqsend_begin` / `_end` run; `_hdr` takes KallistiOS's `pvr_poly_hdr_t`, `_hdr32` any 32 bytes on a multiple of 4; plain-C reference `ksma_sqsend_ref_emit_hdr`) | YES: the eight words are copied as they are; header, strip, header, strip checked transfer by transfer on the SH-4 | no console figure |
| `ksma_skin.h` | `ksma_skin_blend2` (positions skinned by up to two bones a vertex: a 32-bit skin word in each record gives the two bone indices and the first bone's weight; one FTRV a vertex on one bone, FTRV and three FIPR a blended one; XMTRX loaded only when the first bone changes, and overwritten; `_c` the loop of SH4ZAM's calls) | YES for a vertex on one bone (the same XMTRX, the same FTRV); NO for a blended one (FIPR against fmul and fmac): (w (PA + abs RA) + (1 - w) (PB + abs RB)) x 2^-20 + abs x' x 2^-22; a weight of 0.999 or more takes the first bone alone, (1 - w) abs(RB - RA) from the exact blend | a vertex (-O2): one bone 36.9 -> 17.0, blended 87.9 -> 66.5, every third blended 53.7 -> 33.3, a new first bone every vertex 66.0 -> 39.5 |
| `ksma_mesh.h` | `ksma_mesh_bake`, `ksma_mesh_classify`, `ksma_mesh_send`, `ksma_mesh_draw` (a mesh baked once into 32-byte records and strip lists; each frame one sphere test picks culled, fast or clipped, and the fast path sends the records through XMTRX to the store queues) | YES for the header words; the screen words are ksma_strips_put_c's, step for step | Console map comparison and settings below |
| `ksma_mesh_lit.h` | `ksma_mesh_send_lit`, `ksma_screen_matrix` (the fast path with one diffuse light term for each vertex, from a stream of object-space normals; XMTRX holds Screen x View x World) | NO: x and y within 64 ulps or 2e-3 pixels of `ksma_mesh_send` | not timed |
| `ksma_mesh_lit2.h` | `ksma_mesh_send_lit2`, `ksma_mesh_light2_make` (the same fast path, each vertex coloured by an ambient colour and two coloured lights) | colour word: the same as `ksma_mesh_lit2_argb_c`; x, y as `ksma_mesh_lit.h` | not timed |
| `ksma_light2_pass.h` | `ksma_light2_pass` (writes the colour word of every vertex of a mesh from an ambient colour and two coloured lights, as an SH-4 loop over the mesh's own records; the fast send then sends them) | NO: each channel within one byte step of `ksma_mesh_lit2_argb_c` | model, see the header |
| `ksma_mesh_ram.h` | `ksma_meshr_bake`, `ksma_meshr_xmtrx_apply`, `ksma_meshr_send_ta`, `_send_ram`, `_send_ram2` (a mesh baked once into a send-order stream; each vertex transformed with the projection folded into XMTRX, given 1/w by FSRRA and written as a finished 32-byte vertex with 8-byte stores, to the store queues, to RAM for a later DMA, or to two RAM buffers at once. No clipping: for meshes wholly in view) | NO against `ksma_mesh_send_c`: the command word, u, v and colours the same; x and y within 2^-16 (abs x + abs cx + 1), depth within 2^-18 of itself. The SH-4 loop YES against `ksma_meshr_send_c` | a vertex: 24 (`ksma_mesh_send`) -> 12.34 to the store queues or RAM, 13.99 to two buffers; no console figure of its own |
| `ksma_mesh_ram_lit.h` | `ksma_meshr_lit_bake`, `ksma_meshr_lit_send_ta`, `_send_ram` (the same pass with one diffuse light and an ambient term worked out for each vertex from a packed object-space normal: one FTRV, one FSRRA, one FIPR; the header uses the intensity colour format) | The SH-4 loop YES against `ksma_meshr_lit_send_c`, all eight words. Against `ksma_mesh_send_lit` (intensity form): the light value within FIPR's rounding, x, y and depth within the bound of `ksma_mesh_ram.h` | a vertex: 44 (`ksma_mesh_send_lit`, C) -> 18.25. On a console, in a whole frame with cut meshes and culling: about 70,000 lit, textured vertices at 30 fps (SH4DER-PVR `wiki/methods/vertex-performance.md`) |
| `ksma_ta_bytes.h` | `ksma_mesh_ta_bytes`, `ksma_mesh_ta_clip_bytes`, `ksma_ta_strips_bytes`, `ksma_ta_budget_start`, `_take` (the bytes a mesh stores in the tile accelerator's vertex buffer with strip length 6, on the fast path and the clipping path's worst case, and a per-frame budget that leaves out a mesh that does not fit) | YES: integer counts, checked against worked answers on the host | load time and one compare a mesh; not timed |
| `ksma_seam.h` | `ksma_seam_blend` (a seam vertex skinned by two bones, position and normal) | NO | not timed |
| `ksma_seam_pair.h` | `ksma_seam_pair` (a run of seam vertices that share two bones, skinned with one matrix load a bone) | NO | not timed |
| `ksma_pointlight.h` | `ksma_pointlight_batch` (up to four dynamic positive or subtractive point lights with quadratic attenuation; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | NO: FSRRA within `5e-3` RGB of `_c` | ~30-45 cyc/vtx/light (est.) |
| `ksma_overbright.h` | `ksma_overbright_batch` (baked AO tint, Fresnel rim, and 2.0x overbright split into `argb` + `oargb`; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | YES on matching rounding | ~20 cyc/vtx, 0 ms fill (est.) |
| `ksma_envmap.h` | `ksma_envmap_batch` (view-space spherical or cylindrical env-map UVs via `XMTRX`; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | NO: FTRV within `1e-4` UV of `_c` | ~14 cyc/vtx (est.) |
| `ksma_proj_uv.h` | `ksma_proj_uv_batch` (orthographic scrolling UV projection via `XMTRX`; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | NO: FTRV within `1e-4` UV of `_c` | ~12 cyc/vtx (est.) |
| `ksma_refract_uv.h` | `ksma_refract_uv_batch` (view-space screen UV refraction offset via `XMTRX`; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | NO: FTRV within `1e-4` UV of `_c` | ~16 cyc/vtx (est.) |
| `ksma_fog_linear.h` | `ksma_fog_linear_table` (signed-near linear-Z to PowerVR2 128-entry `1/w` fog table builder; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | NO: within `1e-4` of `_c` | load-time only |
| `ksma_light_zone.h` | `ksma_lz_eval_zone`, `ksma_lz_smooth`, `ksma_lz_shadow_priority` (AABB-culled dir/point/spot/capsule/negative-sphere light zone evaluator with temporal smoothing; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | SH4ZAM-only | ~120-260 cyc/active light (est.) |
| `ksma_decal_proj.h` | `ksma_decal_build_frame`, `ksma_decal_project_quad`, `ksma_decal_project_shadow` (surface-aligned orthonormal tangent-frame decal quad & ground shadow projector; docs in [`doc/tier1_fx_kernels.md`](doc/tier1_fx_kernels.md)) | SH4ZAM-only | ~90 cyc/quad (est.) |

Cycles E are estimates from a model of the SH7750 pipeline on the compiled code, every memory access a cache hit: for comparing two routines, not a console measurement. Code that must reproduce a result bit for bit takes only the routines that say YES.

**Choose from console figures.** Where SH4ZAM or KallistiOS already have a faster call, use that call. `ksma_pvr_project` beats its plain form; `ksma_xmtrx_project_point3_batch` loses to `mat_transform`. The mesh path, store-queue senders and packed-normal lighting also have console comparisons linked below. A model's cycle count alone proves no game speed gain.

## Fast vertices: settings and world objects

For a game that draws world geometry, props and characters, start with the baked mesh path in [`ksma_mesh.h`](include/ksma_mesh.h). It transforms and sends each fast-path vertex straight to the PVR, with no transformed mesh written to RAM first. Keep clipping for objects that need it.

### Settings to start with

| Setting | Start with | Why |
|---|---|---|
| Mesh form | `KSMA_MESH_STRIPS` (`0`, default) | Store records in send order. Shared vertices take extra RAM, but the fast loop reads straight through with no index lookup or loop per strip. Use `KSMA_MESH_INDEXED` (`1`) when RAM matters more. |
| Depth reciprocal | `KSMA_MESH_RECIP=KSMA_MESH_RECIP_FSRRA` (`0`, default) | Keep the fast path's reciprocal the same as the clipping path. The console comparison gives no clear speed reason to choose `KSMA_MESH_RECIP_FDIV` (`1`). |
| Prefetch distance | `KSMA_MESH_PREF_AHEAD=3` (default) | Keep the default. Values `4` and `5` be options for a console comparison, with no promised gain. |
| Prefetch before the sphere test | `KSMA_MESH_PREF_HEAD=0` (default) | Avoid fetching vertices for objects then culled. Try `1` only with a same-scene console comparison. |
| Object stretch bound | `view.scale=1.0f` for rotation and translation only | Avoid finding a bound from XMTRX for each draw. For scaled objects, give a safe upper bound for the whole View x World matrix's stretch, or use `0.0f` to find one. Never give a bound below the true stretch. |
| Vertex alignment | 32 bytes (`ksma_mesh_vtx_t`) | Keep records on whole cache lines. Allocate bake output and clipping scratch at load time. |

Call `ksma_mesh_view_set` after filling the camera's view settings. The automatic stretch bound (`scale=0`) can be up to sqrt(3) too large, so more objects may need clipping. Use a known tight bound when possible.

### Set up the world to keep objects on the fast path

1. Bake meshes once at load with `ksma_mesh_bake_size` and `ksma_mesh_bake`. Keep their arrays alive. Store static lighting in the vertex colours so the send needs no light work each frame.
2. Split the world into small pieces drawn together, called batches. Keep nearby geometry together and group it by material. Give each piece a sphere that closely covers its vertices, so the renderer can skip pieces outside the camera view. One sphere around a whole level can touch the near plane even when most of the level needs no clipping. Too many tiny pieces add sphere tests, matrix loads and headers. The console map comparison limited each piece to 256 source vertices, the corner points stored before baking. Try that size first; it need not be best for every game.
3. Reject objects outside the view before light or matrix setup. Use `ksma_planes6_cull_batch` to test many world-space bounding spheres in one call, with radii that cover each object's scale. Choose a lower-detail mesh for distant objects. Skip small held items when their character takes only a few pixels.
4. Load XMTRX once per kept object with View x World, through SH4ZAM. For static pieces already stored in world space, reuse the View matrix. Avoid separate world, view and projection passes over vertices in RAM.
5. Use `ksma_mesh_draw` for the sphere test, budget check, header and choice of send path. Only call `ksma_mesh_send` directly after `ksma_mesh_classify` returns `KSMA_MESH_FAST` under the same matrix and view. A sphere touching the near plane or a guard plane needs the clipping path. Never force it fast.
6. Keep triangle strips and let PVR culling drop back faces on the fast path. Use `PVR_CULLING_CW` for meshes with the winding described in `ksma_mesh.h`; keep two-sided materials two-sided. Draw opaque pieces near to far, keep cut-outs in the punch-through list, and keep blended pieces in the translucent list with their required order.
7. Group draws by material where draw order allows. `ksma_mesh_draw` sends its mesh's header each time. To share one header across several fast meshes, use the lower-level classify and send calls, with the same budget checks. Send headers through `ksma_sqsend_hdr` or `_hdr32`; end each store-queue run before closing its direct list. Never use this path in a vertex-DMA list.
8. For moving lit props and nearby characters, write colour straight into their records with `ksma_light2_pass`, then reload View x World before sending: the light pass overwrites XMTRX. When objects share writable records, light and send one object before lighting the next. The map figures below cover baked colours, with no cost claim for this light pass.

For characters, keep triangles belonging to one rigid bone in a mesh drawn with that bone's matrix. Skin only triangles that join bones, using `ksma_seam_pair` for two-bone seam vertices. Keep light sources fixed where possible, and cache work that depends only on a fixed light and a fixed object.

Track the vertex budget and handle `KSMA_MESH_NO_ROOM` and `KSMA_MESH_REFUSED`. Clipping scratch must hold `vtx_count` records; its budget check reserves up to six sent vertices per triangle. Count polygon headers separately when sizing TA memory. In the map comparison, opaque tile lists used 16 words with 3 extra sets; removing the extra sets lost whole tiles. Keep those settings for that comparison, then size a game's buffers from its own worst views.

### SH4DER-PVR test numbers

**For this test map, the fastest choice be `KSMA_MESH_STRIPS`.** CPU work falls from 35.1 ms to 13.8 ms per frame. Drawing one whole frame falls from 47.7 ms to 28.0 ms. Smaller times mean faster drawing.

The [full test report](https://github.com/JiltedValkyrie/sh4der-pvr/blob/HEAD/wiki/research/fast-vertex-path-bench.md#results-ms-per-frame-240-frame-mean-fsrra-build-console-run) compares three ways to draw the same map on one Dreamcast:

- **Separate steps:** transform vertices into a temporary RAM buffer, then read them back and send them to the graphics chip.
- **Send in strip order (`KSMA_MESH_STRIPS`):** store vertices in drawing order, then transform and send them straight to the chip. Shared vertices can take more than one record, which uses more RAM.
- **Send through indices (`KSMA_MESH_INDEXED`):** store each source vertex once and use a list of vertex numbers to choose what to send. This saves RAM, but adds lookups. A vertex used by several strips gets transformed for each use.

The map be split into **521 small pieces, called batches**. Each piece holds at most **256 source vertices** before baking. A batch be a unit of geometry the renderer tests and draws together, not a frame or a whole game object. One wall, room or object can need several batches. Baking into strip order can repeat shared vertices, so 256 source vertices need not mean 256 records sent. All three choices draw the same pieces, using 42 materials (surface settings) and 41 texture images.

Each choice runs 30 frames to settle, then measures 240 frames. The table gives the average time for one frame. One millisecond (ms) be one thousandth of a second.

| Way to draw the map | CPU work | Wait for graphics chip | Whole frame |
|---|---|---|---|
| Separate steps with a RAM buffer | 35.1 ms | 12.6 ms | 47.7 ms |
| Straight to chip, in strip order | 13.8 ms | 14.1 ms | 28.0 ms |
| Straight to chip, through indices | 20.7 ms | 13.7 ms | 34.5 ms |

**CPU work** includes choosing visible pieces, sorting them, transforming their vertices and sending them. **Wait for graphics chip** means time spent waiting for the previous picture to finish. **Whole frame** includes both. Small differences in the sums come from rounding.

Strip order saves about **21 ms of CPU work per frame**, or **61%**, against separate steps. It also saves about **7 ms** against indices, at the cost of extra RAM. The graphics wait grows a little because the fast path leaves back-face removal to the chip. The whole frame still takes about **41% less time** than separate steps.

This test draws the map only. It includes no game logic, sound, physics or characters. It also waits for the chip before starting the next frame's CPU work, rather than letting both work at once. Use these numbers to compare the three choices in this test. Measure a game's own full frame before choosing its detail level. Strip order and indices give identical pictures; small picture differences against separate steps be described in the full report.

### What the smaller tests teach

These tests time one job at a time. Their numbers cannot be added to the map table to predict a game's frame time. A CPU cycle be one processor clock tick; a nanosecond (ns) be one billionth of a second. Smaller numbers mean less time per vertex.

**Keep temporary buffers from fighting over the CPU cache.** The cache holds recently used RAM close to the CPU. Source and output buffers a multiple of 16 KB apart can use the same cache entries and keep pushing each other out. An 8 KB offset modulo 16 KB helps separate two such buffers. The projection test ([SH4-023](https://github.com/JiltedValkyrie/sh4der-pvr/blob/HEAD/wiki/hardware/ledger-sh4.md#transforms)) gives:

| Project one vertex | Data in cache | Data outside cache |
|---|---|---|
| `ksma_pvr_project` | 21.15 cycles | 58.09 cycles |
| Plain reference loop | 43.19 cycles | 74.07 cycles |

**Send prepared vertices together.** The store-queue test ([BUS-056](https://github.com/JiltedValkyrie/sh4der-pvr/blob/HEAD/wiki/hardware/ledger-bus-dma.md#the-direct-store-queue-senders-spike-runs-11000-vertices-a-frame)) compares sending records already built in RAM. It excludes transforming vertices.

| Send one prepared vertex | Large data set, 352 KB | Small data set, under 14 KB |
|---|---|---|
| Scheduled senders named in BUS-056 | 162 ns | 159 ns |
| KallistiOS direct render | 228 ns | 191 ns |

Those figures belong to the exact sender variants named in the linked test row. They give no timing for every current sender or for the whole mesh draw.

**Packing normals can save RAM without saving time.** A normal gives a surface's facing direction for lighting. The packed format stores that direction in one 32-bit word. The lighting test ([SH4-092](https://github.com/JiltedValkyrie/sh4der-pvr/blob/HEAD/wiki/hardware/ledger-sh4.md)) gives these times per vertex:

| Lighting work | Data already in cache | Data starting outside cache |
|---|---|---|
| One light, packed normals | 224 ns | 232 ns |
| One light, float normals | 170 ns | 193 ns |
| Four lights, packed normals | 380 ns | 395 ns |
| Four lights, four float passes | 613 ns | 709 ns |

For one light, float normals win this test. For four lights, the packed routine wins against four float passes. These be the best times from 80 runs, so they show the fastest observed case rather than an average frame.

## Drawing things that move: props, characters and world objects

Use the same send for all of them. Bake each mesh once at load time. Each frame, for each object:

1. Test its bounding sphere first (`ksma_planes6` does a batch) and do no setup for an object
   that is out of view.
2. Load XMTRX with View x World, then call `ksma_mesh_classify`: culled, the fast path, or the
   clipping path.
3. Send a polygon header once for each material, not once for each object. A mesh points at its
   header (`ksma_mesh_t::hdr`); it is shared, not copied.
4. On the fast path call `ksma_mesh_send`. Do not write a send loop of your own, and do not
   run the vertices through a second pass in RAM.

Lit objects: write the colours into the mesh's own records with `ksma_light2_pass`, load XMTRX
again (the pass uses it), then `ksma_mesh_send`. Objects that share a mesh must be sent one at a
time, because the records are rewritten before each send. Objects whose colours are baked need
no light pass; send them as they are.

Skinned characters: bake one mesh for each bone's own triangles and send it with that bone's
matrix. The triangles that join two bones go in a separate mesh whose vertices are skinned each
frame (`ksma_seam_pair` for vertices on two bones, sorted by bone pair at load) and then sent.

Distant characters: use a lower detail mesh, light only the nearest few, give the rest one flat
colour, and leave out held items once the character is a few pixels tall.

`ksma_mesh.h` has the same notes at the top, under "RECOMMENDED PATH".

## SH4ZAM first, and the override switches

The reworks in this layer were run on a console upstream (single calls, cycles cached / uncached; `doc/THESIS.md`, section 7, has his table). The arcsine and arccosine won: 850 times closer to the true angle for the same cycles or fewer; with 5 terms the arctangent ended the jitter of an interpolated rotation. The reordered roots, lengths and safe normalisations did not win. SH4ZAM then took the arcsine, arccosine and arctangent as commit cff97e8 (#92, 2026-11-18), gave `shz_inv_sqrtf` and the safe normalisations the reordered form, made `shz_sqrtf` FSQRT and added `shz_opaquef` (master ff39547, 2026-11-22). So every routine this layer had reworked is now SH4ZAM's job, and the layer keeps one implementation of each: SH4ZAM's.

**One implementation where SH4ZAM has one.** Twenty-one `ksma_` names call SH4ZAM's routine underneath: the roots, lengths, distances, safe normalisations, the two FIPR names, `ksma_asinf`, `ksma_acosf`, `ksma_atan2f` and `ksma_opaquef`. `tests/host/wrap_test.c` holds each to SH4ZAM's bits; `sqrt_test`, `trig_test` and `atan2_test` (and their SH-4 checks) pin what SH4ZAM ff39547 promises for those routines, so a later SH4ZAM change shows up as a named failure ("SH4ZAM ff39547 claim: ..."). The reworked bodies were removed (the last tree with them is 691aa21); a build that sets `KSMA_REWORK_ROOTS` or `KSMA_REWORK_FIPR` to 1 stops with an error, and the barrier switches `KSMA_OPAQUE...` are ignored. This layer needs SH4ZAM master at 3cdff11 or later (`ksma_cdefs.h` stops on the 0.10.0 tag, which has neither `SHZ_ATAN2F_TERMS` nor `shz_opaquef`).

`ksma_override.h` still defines SH4ZAM's names as macros for the `ksma_` names, one switch a group, so code that includes it keeps compiling. Every switch now gives SH4ZAM's own routine by way of the wrapper: the header changes nothing a program computes.

| Switch | Default | SH4ZAM names it renames to the `ksma_` wrapper |
|---|---|---|
| `KSMA_USE_ASIN_ACOS` | 1 | `shz_asinf`, `shz_acosf` |
| `KSMA_USE_ATAN2` | 1 | `shz_atan2f` |
| `KSMA_USE_SQRT` | 0 | `shz_sqrtf`, `shz_hypotf` |
| `KSMA_USE_INV_SQRT` | 0 | `shz_inv_sqrtf` |
| `KSMA_USE_MAGNITUDE` | 0 | `shz_vec2/3/4_magnitude`, `shz_vec2/3/4_magnitude_inv` |
| `KSMA_USE_DISTANCE` | 0 | `shz_vec2/3/4_distance` |
| `KSMA_USE_NORMALIZE` | 0 | `shz_vec2/3/4_normalize_safe` |
| `KSMA_USE_EXP` | 0 | `shz_expf`, `shz_pow2f` (changes the numbers: a polynomial, not SH4ZAM's routine) |
| `KSMA_USE_FIPR` | 0 | `shz_vec4_normalize`, `shz_vec3_magnitude` |
| `KSMA_OVERRIDE_ALL` | 0 | 1 turns on every switch above that is not set by name |

(The old `KSMA_OVERRIDE_APPROX` is still read.)

## Acknowledgments

`ksma_shadow.h` (`ksma_shadow_compare_batch`) is the batch form of the planar shadow-map compare of SH4DER-PVR, Copyright (c) 2026 Jilted Valkyrie (see `LICENSE`). The steps are its steps; the code is written here against SH4ZAM's public API and says so in its comments. Credit to SH4DER-PVR and its author is given here, as that project's terms ask.

`ksma_shadow.h` and `ksma_tri_row.h` are stop-gaps: when SH4ZAM has its own versions of `ksma_shadow_compare_batch` and `ksma_tri_row_step`, callers move to those and these two headers are removed.
