#ifndef GDN_ROLLOUT_H
#define GDN_ROLLOUT_H
#include "libgdn_ctl.h"
/* Rejects if either delay bracket leaves the lane, contacts an actor or
 * cannot reach standstill inside the declared 120-second horizon. */
int gdn_rollout(const gdn_dyn_state_t *, float, float, const gdn_seg_t *, const gdn_seg_t *,
                uint32_t, const gdn_perc_set_t *, uint32_t *);
#endif
