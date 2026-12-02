/* KOSMOS Maths: SH4ZAM's names on the reworked routines

   ksma_override.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_override.h
    \brief   One include that renames calls of SH4ZAM routines to their ksma_ names, one
             compile-time switch a group of routines. Every such name is now SH4ZAM's routine.

    Every rework in KOSMOS Maths keeps the signature of the SH4ZAM routine it replaces. This header
    defines the SH4ZAM name as a macro for the rework, so a source file that includes it needs no
    other change:

        #define KSMA_USE_INV_SQRT 1                (a switch, before the include)
        #include <kosmaths/ksma_override.h>      (it includes SH4ZAM itself first)
        ...
        s = shz_inv_sqrtf(x);                         (compiles to ksma_inv_sqrtf(x))

    The switches, each 1 or 0, set before the include (on a compiler's command line, say):

        KSMA_USE_ASIN_ACOS   default 1   shz_asinf, shz_acosf (ksma_trig.h)
        KSMA_USE_ATAN2       default 1   shz_atan2f (ksma_atan2.h)
        KSMA_USE_SQRT        default 0   shz_sqrtf, shz_hypotf (ksma_sqrt.h)
        KSMA_USE_INV_SQRT    default 0   shz_inv_sqrtf
        KSMA_USE_MAGNITUDE   default 0   shz_vec2/3/4_magnitude, shz_vec2/3/4_magnitude_inv
        KSMA_USE_DISTANCE    default 0   shz_vec2/3/4_distance
        KSMA_USE_NORMALIZE   default 0   shz_vec2/3/4_normalize_safe
        KSMA_USE_FIPR        default 0   shz_vec4_normalize, shz_vec3_magnitude (ksma_vector.h)
        KSMA_USE_EXP         default 0   shz_expf, shz_pow2f (ksma_exp.h: a polynomial, one code path, not SH4ZAM's routine)
        KSMA_OVERRIDE_ALL    default 0   1: every switch above that is not set by name is on.

    Every ksma_ name these switches rename to is now a wrapper over SH4ZAM's own routine of the
    same job (SH4ZAM master ff39547, 2026-11-22: it took this layer's arcsine, arccosine and
    arctangent as cff97e8, #92, and has the roots; ksma_sqrt.h, ksma_trig.h,
    ksma_atan2.h, ksma_vector.h say how each got there). So every switch gives SH4ZAM's
    own results: this header changes nothing a program computes. It is kept so that code that
    includes it, or sets its switches, keeps compiling. The reworked bodies these switches used
    to reach were removed (the last tree with them is 691aa21).

    Before these switches existed this header renamed the root family always and the arcsine and
    arccosine only with KSMA_OVERRIDE_APPROX 1. That name is still read: 1 turns
    KSMA_USE_ASIN_ACOS, KSMA_USE_ATAN2 and KSMA_USE_FIPR on, 0 turns them off, unless
    they are set by name.

    Scope: the macros act on the code that follows them. SH4ZAM's own inline routines were
    compiled before them and keep calling SH4ZAM's originals; that is why the lengths, distances
    and safe normalisations have reworks and lines of their own here. To take one routine back,
    `#undef` its name after the include. The original stays reachable in any file that does not
    include this header.

    Version: v0.10
*/

#ifndef KSMA_OVERRIDE_H
#define KSMA_OVERRIDE_H

#include "ksma_sqrt.h"
#include "ksma_trig.h"
#include "ksma_atan2.h"
#include "ksma_exp.h"
#include "ksma_vector.h"

#ifndef KSMA_OVERRIDE_ALL
#define KSMA_OVERRIDE_ALL 0
#endif

#ifndef KSMA_USE_ASIN_ACOS
#ifdef KSMA_OVERRIDE_APPROX
#define KSMA_USE_ASIN_ACOS ((KSMA_OVERRIDE_APPROX) || (KSMA_OVERRIDE_ALL))
#else
#define KSMA_USE_ASIN_ACOS 1
#endif
#endif
#ifndef KSMA_USE_ATAN2
#ifdef KSMA_OVERRIDE_APPROX
#define KSMA_USE_ATAN2 ((KSMA_OVERRIDE_APPROX) || (KSMA_OVERRIDE_ALL))
#else
#define KSMA_USE_ATAN2 1
#endif
#endif
#ifndef KSMA_USE_SQRT
#define KSMA_USE_SQRT (KSMA_OVERRIDE_ALL)
#endif
#ifndef KSMA_USE_INV_SQRT
#define KSMA_USE_INV_SQRT (KSMA_OVERRIDE_ALL)
#endif
#ifndef KSMA_USE_MAGNITUDE
#define KSMA_USE_MAGNITUDE (KSMA_OVERRIDE_ALL)
#endif
#ifndef KSMA_USE_DISTANCE
#define KSMA_USE_DISTANCE (KSMA_OVERRIDE_ALL)
#endif
#ifndef KSMA_USE_NORMALIZE
#define KSMA_USE_NORMALIZE (KSMA_OVERRIDE_ALL)
#endif
#ifndef KSMA_USE_FIPR
#ifdef KSMA_OVERRIDE_APPROX
#define KSMA_USE_FIPR ((KSMA_OVERRIDE_APPROX) || (KSMA_OVERRIDE_ALL))
#else
#define KSMA_USE_FIPR (KSMA_OVERRIDE_ALL)
#endif
#endif

#ifndef KSMA_USE_EXP
#define KSMA_USE_EXP (KSMA_OVERRIDE_ALL)
#endif

#if KSMA_USE_ASIN_ACOS
#define shz_asinf                ksma_asinf
#define shz_acosf                ksma_acosf
#endif

#if KSMA_USE_ATAN2
#define shz_atan2f               ksma_atan2f
#endif

#if KSMA_USE_EXP
#define shz_expf                 ksma_expf
#define shz_pow2f                ksma_exp2f
#endif

#if KSMA_USE_SQRT
#define shz_sqrtf                ksma_sqrtf
#define shz_hypotf               ksma_hypotf
#endif

#if KSMA_USE_INV_SQRT
#define shz_inv_sqrtf            ksma_inv_sqrtf
#endif

#if KSMA_USE_MAGNITUDE
#define shz_vec2_magnitude       ksma_vec2_magnitude
#define shz_vec3_magnitude       ksma_vec3_magnitude
#define shz_vec4_magnitude       ksma_vec4_magnitude
#define shz_vec2_magnitude_inv   ksma_vec2_magnitude_inv
#define shz_vec3_magnitude_inv   ksma_vec3_magnitude_inv
#define shz_vec4_magnitude_inv   ksma_vec4_magnitude_inv
#endif

#if KSMA_USE_DISTANCE
#define shz_vec2_distance        ksma_vec2_distance
#define shz_vec3_distance        ksma_vec3_distance
#define shz_vec4_distance        ksma_vec4_distance
#endif

#if KSMA_USE_NORMALIZE
#define shz_vec2_normalize_safe  ksma_vec2_normalize_safe
#define shz_vec3_normalize_safe  ksma_vec3_normalize_safe
#define shz_vec4_normalize_safe  ksma_vec4_normalize_safe
#endif

/* the FIPR forms: their results differ from SH4ZAM's in the last bits */
#if KSMA_USE_FIPR
#define shz_vec4_normalize       ksma_vec4_normalize
#undef shz_vec3_magnitude
#define shz_vec3_magnitude       ksma_vec3_magnitude_fipr
#endif

#endif /* KSMA_OVERRIDE_H */
