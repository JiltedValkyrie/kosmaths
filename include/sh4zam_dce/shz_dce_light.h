/* <sh4zam_dce/shz_dce_light.h>: forwards to <kosmaths/ksma_light.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_light.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_LIGHT_H
#define SHZ_DCE_FORWARD_SHZ_DCE_LIGHT_H

#include <kosmaths/ksma_light.h>

#ifndef SHZ_DCE_LIGHT_ROOM_PLANES
#define SHZ_DCE_LIGHT_ROOM_PLANES KSMA_LIGHT_ROOM_PLANES
#endif
#ifndef shz_dce_light_rgb4
#define shz_dce_light_rgb4 ksma_light_rgb4
#endif
#ifndef shz_dce_light_rgb4_batch
#define shz_dce_light_rgb4_batch ksma_light_rgb4_batch
#endif
#ifndef shz_dce_light_rgb4_batch_c
#define shz_dce_light_rgb4_batch_c ksma_light_rgb4_batch_c
#endif
#ifndef shz_dce_light_rgb4_make
#define shz_dce_light_rgb4_make ksma_light_rgb4_make
#endif
#ifndef shz_dce_light_rgb4_t
#define shz_dce_light_rgb4_t ksma_light_rgb4_t
#endif
#ifndef shz_dce_light_rim
#define shz_dce_light_rim ksma_light_rim
#endif
#ifndef shz_dce_light_rim_batch
#define shz_dce_light_rim_batch ksma_light_rim_batch
#endif
#ifndef shz_dce_light_rim_batch_c
#define shz_dce_light_rim_batch_c ksma_light_rim_batch_c
#endif
#ifndef shz_dce_light_room
#define shz_dce_light_room ksma_light_room
#endif
#ifndef shz_dce_light_room_ao
#define shz_dce_light_room_ao ksma_light_room_ao
#endif
#ifndef shz_dce_light_room_ao_batch
#define shz_dce_light_room_ao_batch ksma_light_room_ao_batch
#endif
#ifndef shz_dce_light_room_ao_batch_c
#define shz_dce_light_room_ao_batch_c ksma_light_room_ao_batch_c
#endif
#ifndef shz_dce_light_room_make
#define shz_dce_light_room_make ksma_light_room_make
#endif
#ifndef shz_dce_light_room_t
#define shz_dce_light_room_t ksma_light_room_t
#endif
#ifndef shz_dce_light_wrap
#define shz_dce_light_wrap ksma_light_wrap
#endif
#ifndef shz_dce_light_wrap_batch
#define shz_dce_light_wrap_batch ksma_light_wrap_batch
#endif
#ifndef shz_dce_light_wrap_batch_c
#define shz_dce_light_wrap_batch_c ksma_light_wrap_batch_c
#endif
#ifndef shz_dce_light_wrap_make
#define shz_dce_light_wrap_make ksma_light_wrap_make
#endif
#ifndef shz_dce_light_wrap_shade
#define shz_dce_light_wrap_shade ksma_light_wrap_shade
#endif
#ifndef shz_dce_light_wrap_t
#define shz_dce_light_wrap_t ksma_light_wrap_t
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_LIGHT_H */
