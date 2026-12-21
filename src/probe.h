#ifndef CABISCOPE_PROBE_H
#define CABISCOPE_PROBE_H

#include "json.h"

/* Collect facts about the current translation unit's C ABI. */
cabi_json *cabi_collect_profile(void);

#endif /* CABISCOPE_PROBE_H */
