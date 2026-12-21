#ifndef CABISCOPE_EMIT_H
#define CABISCOPE_EMIT_H

#include "json.h"
#include "util.h"

/* Generate a C11 header that turns the profile's compile-time facts into
 * _Static_assert checks. Returns 1 on success. */
int cabi_emit_header(const cabi_json *profile, cabi_buf *out, char **error);

#endif /* CABISCOPE_EMIT_H */
