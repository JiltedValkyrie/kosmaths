/* KOSMOS Maths tests: the near-plane clip of ksma_strips.h on the host (SH4ZAM's software
   back end)

   near_clip_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Runs the worked answers of sh4/near_clip_cases.h.
*/

#include "ksma_test.h"

#define NC_CHECK(cond, what) T_CHECK(cond, "%s", what)
#include "near_clip_cases.h"

int main(void) {
    nc_run_all();
    return t_done("near_clip_test");
}
