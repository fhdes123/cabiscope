#ifndef CABISCOPE_MATRIX_H
#define CABISCOPE_MATRIX_H

#include "json.h"
#include "util.h"

typedef struct {
    const char *label;
    const cabi_json *profile;
} cabi_matrix_input;

int cabi_render_matrix(const cabi_matrix_input *items, size_t count,
                       const char *format, cabi_buf *out, char **error);

#endif /* CABISCOPE_MATRIX_H */
