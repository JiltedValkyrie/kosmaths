/* KOSMOS Maths tests: ksma_override.h on the host, every switch on and one taken back by name

   overrideall_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - KSMA_OVERRIDE_ALL 1 renames every routine that has a rework; a switch set to 0 by name (here KSMA_USE_DISTANCE)
     stays off; KSMA_OPAQUE (a switch that was removed) is ignored
   - calls written with SH4ZAM's names and SH4ZAM's argument types compile and give the rework's value: the signatures drop in
*/

#define KSMA_OVERRIDE_ALL 1
#define KSMA_USE_DISTANCE 0
#define KSMA_OPAQUE 1
#include <kosmaths/ksma_override.h>

#include "ksma_test.h"

#define NAME_(x) #x
#define NAME(x) NAME_(x)
#define IS(shz, dce) T_CHECK(!strcmp(NAME(shz), dce), "%s is %s, not %s", #shz, NAME(shz), dce)

static volatile float vf[8];

int main(void) {
    int k;

    IS(shz_sqrtf, "ksma_sqrtf");
    IS(shz_inv_sqrtf, "ksma_inv_sqrtf");
    IS(shz_hypotf, "ksma_hypotf");
    IS(shz_vec2_magnitude, "ksma_vec2_magnitude");
    IS(shz_vec3_magnitude, "ksma_vec3_magnitude_fipr");   /* the FIPR group is on too, and takes this name */
    IS(shz_vec4_magnitude, "ksma_vec4_magnitude");
    IS(shz_vec2_magnitude_inv, "ksma_vec2_magnitude_inv");
    IS(shz_vec3_magnitude_inv, "ksma_vec3_magnitude_inv");
    IS(shz_vec4_magnitude_inv, "ksma_vec4_magnitude_inv");
    IS(shz_vec2_normalize_safe, "ksma_vec2_normalize_safe");
    IS(shz_vec3_normalize_safe, "ksma_vec3_normalize_safe");
    IS(shz_vec4_normalize_safe, "ksma_vec4_normalize_safe");
    IS(shz_asinf, "ksma_asinf");
    IS(shz_acosf, "ksma_acosf");
    IS(shz_vec4_normalize, "ksma_vec4_normalize");
    IS(shz_atan2f, "ksma_atan2f");
    /* taken back by name */
    IS(shz_vec2_distance, "shz_vec2_distance");
    IS(shz_vec3_distance, "shz_vec3_distance");
    IS(shz_vec4_distance, "shz_vec4_distance");
    /* routines with no rework keep their names */
    IS(shz_vec3_normalize, "shz_vec3_normalize");


    for (k = 0; k < 20000; k++) {   /* calls as a caller writes them */
        int i;
        for (i = 0; i < 8; i++) vf[i] = t_frand(-3.0f, 3.0f);
        {
            const shz_vec4_t u = shz_vec4_init(vf[0], vf[1], vf[2], vf[3]), v = shz_vec4_init(vf[4], vf[5], vf[6], vf[7]);
            const float x = shz_fabsf(vf[0]), c = vf[1] * (1.0f / 3.0f);
            const shz_vec2_t n2 = shz_vec2_normalize_safe(u.xy);
            const shz_vec3_t n3 = shz_vec3_normalize_safe(u.xyz);
            const shz_vec4_t n4 = shz_vec4_normalize_safe(u), m4 = shz_vec4_normalize(u);
            T_CHECK(shz_sqrtf(x) == ksma_sqrtf(x) && shz_inv_sqrtf(x) == ksma_inv_sqrtf(x) && shz_hypotf(x, c) == ksma_hypotf(x, c), "scalar roots");
            T_CHECK(shz_vec2_magnitude(u.xy) == ksma_vec2_magnitude(u.xy) && shz_vec3_magnitude(u.xyz) == ksma_vec3_magnitude_fipr(u.xyz) &&
                    shz_vec4_magnitude(u) == ksma_vec4_magnitude(u), "magnitudes");
            T_CHECK(shz_vec2_magnitude_inv(u.xy) == ksma_vec2_magnitude_inv(u.xy) && shz_vec3_magnitude_inv(u.xyz) == ksma_vec3_magnitude_inv(u.xyz) &&
                    shz_vec4_magnitude_inv(u) == ksma_vec4_magnitude_inv(u), "inverse magnitudes");
            T_CHECK(fabs(shz_vec3_distance(u.xyz, v.xyz) - ksma_vec3_distance(u.xyz, v.xyz)) <= 1e-5, "distances (SH4ZAM's own here) agree with the reworks");
            T_CHECK(fabs((double)n2.x * n2.x + (double)n2.y * n2.y - 1.0) < 1e-5 && fabs((double)n3.x * n3.x + (double)n3.y * n3.y + (double)n3.z * n3.z - 1.0) < 1e-5 &&
                    fabs((double)n4.x * n4.x + (double)n4.y * n4.y + (double)n4.z * n4.z + (double)n4.w * n4.w - 1.0) < 1e-5, "safe normalisations");
            T_CHECK(fabs((double)m4.x * m4.x + (double)m4.y * m4.y + (double)m4.z * m4.z + (double)m4.w * m4.w - 1.0) < 1e-5, "vec4 normalize");
            T_CHECK(fabs(shz_asinf(c) - asin((double)c)) <= 8e-6 && fabs(shz_acosf(c) - acos((double)c)) <= 8e-6, "asinf / acosf are the reworks (their bound holds)");
            T_CHECK(fabs(shz_atan2f(vf[2], vf[3]) - atan2((double)vf[2], (double)vf[3])) <= 1.4e-5, "atan2f is the rework (its bound holds)");
        }
    }
    return t_done("overrideall_test");
}
