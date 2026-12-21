/*
 * Minimal ordered JSON tree, writer and parser for integer-only profiles.
 * Floating-point numbers and duplicate object keys are intentionally not
 * supported; profiles are facts about C, not arbitrary JSON documents.
 */
#ifndef CABISCOPE_JSON_H
#define CABISCOPE_JSON_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    CABI_JSON_NULL,
    CABI_JSON_BOOL,
    CABI_JSON_INT,
    CABI_JSON_STRING,
    CABI_JSON_ARRAY,
    CABI_JSON_OBJECT
} cabi_json_type;

typedef struct cabi_json cabi_json;

cabi_json *cabi_json_null(void);
cabi_json *cabi_json_bool(int value);
cabi_json *cabi_json_int(int64_t value);
cabi_json *cabi_json_string(const char *value);
cabi_json *cabi_json_object(void);
cabi_json *cabi_json_array(void);

/* All "set" and "append" calls take ownership of value. */
void cabi_json_object_set(cabi_json *object, const char *key, cabi_json *value);
void cabi_json_array_append(cabi_json *array, cabi_json *value);

const cabi_json *cabi_json_object_get(const cabi_json *object, const char *key);
const cabi_json *cabi_json_array_get(const cabi_json *array, size_t index);
/* Look up a dotted path of object keys (arrays are not addressable). */
const cabi_json *cabi_json_path(const cabi_json *root, const char *path);

cabi_json_type cabi_json_get_type(const cabi_json *value);
const char *cabi_json_type_name(cabi_json_type type);
int cabi_json_get_bool(const cabi_json *value, int *out);
int cabi_json_get_int(const cabi_json *value, int64_t *out);
const char *cabi_json_get_string(const cabi_json *value);
size_t cabi_json_array_length(const cabi_json *array);

void cabi_json_free(cabi_json *value);

char *cabi_json_stringify(const cabi_json *value, int pretty, size_t *length);
cabi_json *cabi_json_parse(const char *text, char **error);

/* Flattened scalar leaves, sorted lexicographically by path. */
typedef struct {
    char *path;
    const cabi_json *value;
} cabi_leaf;

cabi_leaf *cabi_json_flatten(const cabi_json *root, size_t *count);
void cabi_leaf_list_free(cabi_leaf *leaves, size_t count);

#endif /* CABISCOPE_JSON_H */
