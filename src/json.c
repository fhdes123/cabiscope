#include "json.h"
#include "util.h"

#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct cabi_json {
    cabi_json_type type;
    union {
        int boolean;
        int64_t integer;
        char *string;
        struct {
            cabi_json **items;
            size_t len;
            size_t cap;
        } array;
        struct {
            char **keys;
            cabi_json **values;
            size_t len;
            size_t cap;
        } object;
    } u;
};

static cabi_json *new_value(cabi_json_type type)
{
    cabi_json *v = cabi_xcalloc(1, sizeof(*v));
    v->type = type;
    return v;
}

cabi_json *cabi_json_null(void)
{
    return new_value(CABI_JSON_NULL);
}

cabi_json *cabi_json_bool(int value)
{
    cabi_json *v = new_value(CABI_JSON_BOOL);
    v->u.boolean = value ? 1 : 0;
    return v;
}

cabi_json *cabi_json_int(int64_t value)
{
    cabi_json *v = new_value(CABI_JSON_INT);
    v->u.integer = value;
    return v;
}

cabi_json *cabi_json_string(const char *value)
{
    cabi_json *v = new_value(CABI_JSON_STRING);
    v->u.string = cabi_xstrdup(value);
    return v;
}

cabi_json *cabi_json_object(void)
{
    return new_value(CABI_JSON_OBJECT);
}

cabi_json *cabi_json_array(void)
{
    return new_value(CABI_JSON_ARRAY);
}

static void grow(void **items, size_t *cap, size_t need, size_t item_size)
{
    size_t next;
    if (need <= *cap)
        return;
    next = *cap == 0 ? 8 : *cap;
    while (next < need) {
        if (next > SIZE_MAX / 2) {
            next = need;
            break;
        }
        next *= 2;
    }
    if (next > SIZE_MAX / item_size) {
        fputs("cabiscope: JSON container too large\n", stderr);
        exit(2);
    }
    *items = cabi_xrealloc(*items, next * item_size);
    *cap = next;
}

/* Key and value arrays are always resized together. */
static void object_reserve(cabi_json *object, size_t need)
{
    size_t cap;
    if (need <= object->u.object.cap)
        return;
    cap = object->u.object.cap == 0 ? 8 : object->u.object.cap;
    while (cap < need) {
        if (cap > SIZE_MAX / 2) {
            cap = need;
            break;
        }
        cap *= 2;
    }
    if (cap > SIZE_MAX / sizeof(cabi_json *)) {
        fputs("cabiscope: JSON object too large\n", stderr);
        exit(2);
    }
    object->u.object.keys =
        cabi_xrealloc(object->u.object.keys, cap * sizeof(char *));
    object->u.object.values =
        cabi_xrealloc(object->u.object.values, cap * sizeof(cabi_json *));
    object->u.object.cap = cap;
}

void cabi_json_object_set(cabi_json *object, const char *key, cabi_json *value)
{
    size_t i;
    if (object == NULL || object->type != CABI_JSON_OBJECT) {
        cabi_json_free(value);
        return;
    }
    for (i = 0; i < object->u.object.len; i++) {
        if (strcmp(object->u.object.keys[i], key) == 0) {
            cabi_json_free(object->u.object.values[i]);
            object->u.object.values[i] = value;
            return;
        }
    }
    object_reserve(object, object->u.object.len + 1);
    object->u.object.keys[object->u.object.len] = cabi_xstrdup(key);
    object->u.object.values[object->u.object.len] = value;
    object->u.object.len++;
}

void cabi_json_array_append(cabi_json *array, cabi_json *value)
{
    if (array == NULL || array->type != CABI_JSON_ARRAY) {
        cabi_json_free(value);
        return;
    }
    grow((void **)&array->u.array.items, &array->u.array.cap,
         array->u.array.len + 1, sizeof(cabi_json *));
    array->u.array.items[array->u.array.len++] = value;
}

const cabi_json *cabi_json_object_get(const cabi_json *object, const char *key)
{
    size_t i;
    if (object == NULL || object->type != CABI_JSON_OBJECT)
        return NULL;
    for (i = 0; i < object->u.object.len; i++) {
        if (strcmp(object->u.object.keys[i], key) == 0)
            return object->u.object.values[i];
    }
    return NULL;
}

const cabi_json *cabi_json_array_get(const cabi_json *array, size_t index)
{
    if (array == NULL || array->type != CABI_JSON_ARRAY ||
        index >= array->u.array.len)
        return NULL;
    return array->u.array.items[index];
}

const cabi_json *cabi_json_path(const cabi_json *root, const char *path)
{
    const cabi_json *cur = root;
    const char *p = path;
    while (cur != NULL) {
        const char *dot = strchr(p, '.');
        size_t n = dot != NULL ? (size_t)(dot - p) : strlen(p);
        char *key = cabi_xstrndup(p, n);
        cur = cabi_json_object_get(cur, key);
        free(key);
        if (dot == NULL)
            break;
        p = dot + 1;
    }
    return cur;
}

cabi_json_type cabi_json_get_type(const cabi_json *value)
{
    return value != NULL ? value->type : CABI_JSON_NULL;
}

const char *cabi_json_type_name(cabi_json_type type)
{
    switch (type) {
    case CABI_JSON_NULL:
        return "null";
    case CABI_JSON_BOOL:
        return "boolean";
    case CABI_JSON_INT:
        return "integer";
    case CABI_JSON_STRING:
        return "string";
    case CABI_JSON_ARRAY:
        return "array";
    case CABI_JSON_OBJECT:
        return "object";
    }
    return "unknown";
}

int cabi_json_get_bool(const cabi_json *value, int *out)
{
    if (value == NULL || value->type != CABI_JSON_BOOL)
        return 0;
    if (out != NULL)
        *out = value->u.boolean;
    return 1;
}

int cabi_json_get_int(const cabi_json *value, int64_t *out)
{
    if (value == NULL || value->type != CABI_JSON_INT)
        return 0;
    if (out != NULL)
        *out = value->u.integer;
    return 1;
}

const char *cabi_json_get_string(const cabi_json *value)
{
    if (value == NULL || value->type != CABI_JSON_STRING)
        return NULL;
    return value->u.string;
}

size_t cabi_json_array_length(const cabi_json *array)
{
    if (array == NULL || array->type != CABI_JSON_ARRAY)
        return 0;
    return array->u.array.len;
}

void cabi_json_free(cabi_json *value)
{
    size_t i;
    if (value == NULL)
        return;
    switch (value->type) {
    case CABI_JSON_STRING:
        free(value->u.string);
        break;
    case CABI_JSON_ARRAY:
        for (i = 0; i < value->u.array.len; i++)
            cabi_json_free(value->u.array.items[i]);
        free(value->u.array.items);
        break;
    case CABI_JSON_OBJECT:
        for (i = 0; i < value->u.object.len; i++) {
            free(value->u.object.keys[i]);
            cabi_json_free(value->u.object.values[i]);
        }
        free(value->u.object.keys);
        free(value->u.object.values);
        break;
    case CABI_JSON_NULL:
    case CABI_JSON_BOOL:
    case CABI_JSON_INT:
        break;
    }
    free(value);
}

static void write_indent(cabi_buf *b, int level)
{
    int i;
    for (i = 0; i < level; i++)
        cabi_buf_puts(b, "  ");
}

static void write_string(cabi_buf *b, const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    cabi_buf_putc(b, '"');
    while (*p != '\0') {
        switch (*p) {
        case '"':
            cabi_buf_puts(b, "\\\"");
            break;
        case '\\':
            cabi_buf_puts(b, "\\\\");
            break;
        case '\b':
            cabi_buf_puts(b, "\\b");
            break;
        case '\f':
            cabi_buf_puts(b, "\\f");
            break;
        case '\n':
            cabi_buf_puts(b, "\\n");
            break;
        case '\r':
            cabi_buf_puts(b, "\\r");
            break;
        case '\t':
            cabi_buf_puts(b, "\\t");
            break;
        default:
            if (*p < 0x20u)
                cabi_buf_printf(b, "\\u%04x", (unsigned int)*p);
            else
                cabi_buf_putc(b, (char)*p);
            break;
        }
        p++;
    }
    cabi_buf_putc(b, '"');
}

static void stringify_value(cabi_buf *b, const cabi_json *v, int pretty,
                            int level)
{
    size_t i;
    switch (v->type) {
    case CABI_JSON_NULL:
        cabi_buf_puts(b, "null");
        break;
    case CABI_JSON_BOOL:
        cabi_buf_puts(b, v->u.boolean ? "true" : "false");
        break;
    case CABI_JSON_INT:
        cabi_buf_printf(b, "%" PRId64, v->u.integer);
        break;
    case CABI_JSON_STRING:
        write_string(b, v->u.string);
        break;
    case CABI_JSON_ARRAY:
        cabi_buf_putc(b, '[');
        for (i = 0; i < v->u.array.len; i++) {
            if (i != 0)
                cabi_buf_putc(b, ',');
            if (pretty) {
                cabi_buf_putc(b, '\n');
                write_indent(b, level + 1);
            }
            stringify_value(b, v->u.array.items[i], pretty, level + 1);
        }
        if (pretty && v->u.array.len != 0) {
            cabi_buf_putc(b, '\n');
            write_indent(b, level);
        }
        cabi_buf_putc(b, ']');
        break;
    case CABI_JSON_OBJECT:
        cabi_buf_putc(b, '{');
        for (i = 0; i < v->u.object.len; i++) {
            if (i != 0)
                cabi_buf_putc(b, ',');
            if (pretty) {
                cabi_buf_putc(b, '\n');
                write_indent(b, level + 1);
            }
            write_string(b, v->u.object.keys[i]);
            cabi_buf_puts(b, pretty ? ": " : ":");
            stringify_value(b, v->u.object.values[i], pretty, level + 1);
        }
        if (pretty && v->u.object.len != 0) {
            cabi_buf_putc(b, '\n');
            write_indent(b, level);
        }
        cabi_buf_putc(b, '}');
        break;
    }
}

char *cabi_json_stringify(const cabi_json *value, int pretty, size_t *length)
{
    cabi_buf b;
    cabi_buf_init(&b);
    stringify_value(&b, value, pretty, 0);
    if (length != NULL)
        *length = b.len;
    return cabi_buf_detach(&b);
}

/* ------------------------------------------------------------------ */
/* Parser                                                             */

typedef struct {
    const char *text;
    const char *cur;
    char *error;
} parser;

static void parse_error(parser *p, const char *fmt, ...)
{
    va_list ap;
    int n;
    size_t line = 1;
    size_t col = 1;
    const char *s;
    char *detail;
    char *msg;

    if (p->error != NULL)
        return;
    for (s = p->text; s < p->cur; s++) {
        if (*s == '\n') {
            line++;
            col = 1;
        } else {
            col++;
        }
    }
    va_start(ap, fmt);
    detail = cabi_vformat(fmt, ap);
    va_end(ap);
    n = (int)strlen(detail);
    msg = cabi_xmalloc((size_t)n + 80);
    snprintf(msg, (size_t)n + 80, "line %zu, column %zu: %s", line, col,
             detail);
    free(detail);
    p->error = msg;
}

static void skip_ws(parser *p)
{
    while (*p->cur == ' ' || *p->cur == '\t' || *p->cur == '\r' ||
           *p->cur == '\n')
        p->cur++;
}

static int append_utf8(cabi_buf *b, unsigned long cp)
{
    if (cp <= 0x7fUL) {
        if (cp == 0)
            return 0;
        cabi_buf_putc(b, (char)cp);
    } else if (cp <= 0x7ffUL) {
        cabi_buf_putc(b, (char)(0xc0UL | (cp >> 6)));
        cabi_buf_putc(b, (char)(0x80UL | (cp & 0x3fUL)));
    } else if (cp <= 0xffffUL) {
        cabi_buf_putc(b, (char)(0xe0UL | (cp >> 12)));
        cabi_buf_putc(b, (char)(0x80UL | ((cp >> 6) & 0x3fUL)));
        cabi_buf_putc(b, (char)(0x80UL | (cp & 0x3fUL)));
    } else if (cp <= 0x10ffffUL) {
        cabi_buf_putc(b, (char)(0xf0UL | (cp >> 18)));
        cabi_buf_putc(b, (char)(0x80UL | ((cp >> 12) & 0x3fUL)));
        cabi_buf_putc(b, (char)(0x80UL | ((cp >> 6) & 0x3fUL)));
        cabi_buf_putc(b, (char)(0x80UL | (cp & 0x3fUL)));
    } else {
        return 0;
    }
    return 1;
}

static int hex4(parser *p, unsigned int *out)
{
    unsigned int v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)p->cur[i];
        unsigned int d;
        if (c >= '0' && c <= '9')
            d = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = (unsigned int)(c - 'a') + 10u;
        else if (c >= 'A' && c <= 'F')
            d = (unsigned int)(c - 'A') + 10u;
        else
            return 0;
        v = (v << 4) | d;
    }
    p->cur += 4;
    *out = v;
    return 1;
}

static char *parse_string_raw(parser *p)
{
    cabi_buf b;
    if (*p->cur != '"') {
        parse_error(p, "expected string");
        return NULL;
    }
    p->cur++;
    cabi_buf_init(&b);
    for (;;) {
        unsigned char c = (unsigned char)*p->cur;
        if (c == '\0') {
            parse_error(p, "unterminated string");
            cabi_buf_free(&b);
            return NULL;
        }
        if (c == '"') {
            p->cur++;
            return cabi_buf_detach(&b);
        }
        if (c < 0x20u) {
            parse_error(p, "unescaped control character in string");
            cabi_buf_free(&b);
            return NULL;
        }
        if (c != '\\') {
            cabi_buf_putc(&b, (char)c);
            p->cur++;
            continue;
        }
        p->cur++;
        switch (*p->cur) {
        case '"':
            cabi_buf_putc(&b, '"');
            p->cur++;
            break;
        case '\\':
            cabi_buf_putc(&b, '\\');
            p->cur++;
            break;
        case '/':
            cabi_buf_putc(&b, '/');
            p->cur++;
            break;
        case 'b':
            cabi_buf_putc(&b, '\b');
            p->cur++;
            break;
        case 'f':
            cabi_buf_putc(&b, '\f');
            p->cur++;
            break;
        case 'n':
            cabi_buf_putc(&b, '\n');
            p->cur++;
            break;
        case 'r':
            cabi_buf_putc(&b, '\r');
            p->cur++;
            break;
        case 't':
            cabi_buf_putc(&b, '\t');
            p->cur++;
            break;
        case 'u': {
            unsigned int hi;
            unsigned long cp;
            p->cur++;
            if (!hex4(p, &hi)) {
                parse_error(p, "invalid \\u escape");
                cabi_buf_free(&b);
                return NULL;
            }
            cp = hi;
            if (hi >= 0xd800u && hi <= 0xdbffu) {
                unsigned int lo;
                if (p->cur[0] != '\\' || p->cur[1] != 'u') {
                    parse_error(p, "unpaired high surrogate");
                    cabi_buf_free(&b);
                    return NULL;
                }
                p->cur += 2;
                if (!hex4(p, &lo) || lo < 0xdc00u || lo > 0xdfffu) {
                    parse_error(p, "invalid low surrogate");
                    cabi_buf_free(&b);
                    return NULL;
                }
                cp = 0x10000UL + (((unsigned long)hi - 0xd800UL) << 10) +
                     ((unsigned long)lo - 0xdc00UL);
            } else if (hi >= 0xdc00u && hi <= 0xdfffu) {
                parse_error(p, "unexpected low surrogate");
                cabi_buf_free(&b);
                return NULL;
            }
            if (!append_utf8(&b, cp)) {
                parse_error(p, "unsupported \\u code point");
                cabi_buf_free(&b);
                return NULL;
            }
            break;
        }
        default:
            parse_error(p, "invalid escape sequence");
            cabi_buf_free(&b);
            return NULL;
        }
    }
}

static cabi_json *parse_value(parser *p, int depth);

static cabi_json *parse_array(parser *p, int depth)
{
    cabi_json *arr = cabi_json_array();
    p->cur++; /* '[' */
    skip_ws(p);
    if (*p->cur == ']') {
        p->cur++;
        return arr;
    }
    for (;;) {
        cabi_json *item;
        skip_ws(p);
        item = parse_value(p, depth + 1);
        if (item == NULL) {
            cabi_json_free(arr);
            return NULL;
        }
        cabi_json_array_append(arr, item);
        skip_ws(p);
        if (*p->cur == ',') {
            p->cur++;
            continue;
        }
        if (*p->cur == ']') {
            p->cur++;
            return arr;
        }
        parse_error(p, "expected ',' or ']' in array");
        cabi_json_free(arr);
        return NULL;
    }
}

static cabi_json *parse_object(parser *p, int depth)
{
    cabi_json *obj = cabi_json_object();
    p->cur++; /* '{' */
    skip_ws(p);
    if (*p->cur == '}') {
        p->cur++;
        return obj;
    }
    for (;;) {
        char *key;
        cabi_json *value;
        skip_ws(p);
        key = parse_string_raw(p);
        if (key == NULL) {
            cabi_json_free(obj);
            return NULL;
        }
        skip_ws(p);
        if (*p->cur != ':') {
            parse_error(p, "expected ':' after object key");
            free(key);
            cabi_json_free(obj);
            return NULL;
        }
        p->cur++;
        skip_ws(p);
        value = parse_value(p, depth + 1);
        if (value == NULL) {
            free(key);
            cabi_json_free(obj);
            return NULL;
        }
        if (cabi_json_object_get(obj, key) != NULL) {
            parse_error(p, "duplicate object key '%s'", key);
            free(key);
            cabi_json_free(value);
            cabi_json_free(obj);
            return NULL;
        }
        cabi_json_object_set(obj, key, value);
        free(key);
        skip_ws(p);
        if (*p->cur == ',') {
            p->cur++;
            continue;
        }
        if (*p->cur == '}') {
            p->cur++;
            return obj;
        }
        parse_error(p, "expected ',' or '}' in object");
        cabi_json_free(obj);
        return NULL;
    }
}

static cabi_json *parse_number(parser *p)
{
    int negative = 0;
    uint64_t limit;
    uint64_t acc = 0;
    int digits = 0;

    if (*p->cur == '-') {
        negative = 1;
        p->cur++;
    }
    if (*p->cur == '\0' || *p->cur < '0' || *p->cur > '9') {
        parse_error(p, "invalid number");
        return NULL;
    }
    if (*p->cur == '0' && p->cur[1] >= '0' && p->cur[1] <= '9') {
        parse_error(p, "leading zeros are not allowed");
        return NULL;
    }
    limit = negative ? (uint64_t)INT64_MAX + 1u : (uint64_t)INT64_MAX;
    while (*p->cur >= '0' && *p->cur <= '9') {
        unsigned int d = (unsigned int)(*p->cur - '0');
        if (acc > (limit - d) / 10u) {
            parse_error(p, "integer out of range");
            return NULL;
        }
        acc = acc * 10u + d;
        digits++;
        p->cur++;
    }
    if (*p->cur == '.' || *p->cur == 'e' || *p->cur == 'E') {
        parse_error(p, "non-integer numbers are not supported");
        return NULL;
    }
    if (digits == 0) {
        parse_error(p, "invalid number");
        return NULL;
    }
    if (negative) {
        if (acc == (uint64_t)INT64_MAX + 1u)
            return cabi_json_int(INT64_MIN);
        return cabi_json_int(-(int64_t)acc);
    }
    return cabi_json_int((int64_t)acc);
}

static cabi_json *parse_value(parser *p, int depth)
{
    skip_ws(p);
    if (depth > 64) {
        parse_error(p, "nesting deeper than 64 levels");
        return NULL;
    }
    switch (*p->cur) {
    case '{':
        return parse_object(p, depth);
    case '[':
        return parse_array(p, depth);
    case '"': {
        char *s = parse_string_raw(p);
        cabi_json *v;
        if (s == NULL)
            return NULL;
        v = cabi_json_string(s);
        free(s);
        return v;
    }
    case 't':
        if (strncmp(p->cur, "true", 4) == 0) {
            p->cur += 4;
            return cabi_json_bool(1);
        }
        parse_error(p, "invalid literal");
        return NULL;
    case 'f':
        if (strncmp(p->cur, "false", 5) == 0) {
            p->cur += 5;
            return cabi_json_bool(0);
        }
        parse_error(p, "invalid literal");
        return NULL;
    case 'n':
        if (strncmp(p->cur, "null", 4) == 0) {
            p->cur += 4;
            return cabi_json_null();
        }
        parse_error(p, "invalid literal");
        return NULL;
    default:
        if (*p->cur == '-' || (*p->cur >= '0' && *p->cur <= '9'))
            return parse_number(p);
        parse_error(p, "unexpected character '%c'", *p->cur);
        return NULL;
    }
}

cabi_json *cabi_json_parse(const char *text, char **error)
{
    parser p;
    cabi_json *root;
    p.text = text;
    p.cur = text;
    p.error = NULL;
    root = parse_value(&p, 0);
    if (root != NULL) {
        skip_ws(&p);
        if (*p.cur != '\0') {
            parse_error(&p, "trailing data after JSON value");
            cabi_json_free(root);
            root = NULL;
        }
    }
    if (root == NULL && error != NULL)
        *error = p.error != NULL ? p.error : cabi_xstrdup("invalid JSON");
    else
        free(p.error);
    if (error == NULL)
        free(p.error);
    return root;
}

/* ------------------------------------------------------------------ */
/* Flattening                                                         */

typedef struct {
    cabi_leaf *items;
    size_t len;
    size_t cap;
} leaf_vec;

static void leaf_push(leaf_vec *v, const char *path, const cabi_json *value)
{
    if (v->len == v->cap) {
        size_t cap = v->cap == 0 ? 64 : v->cap * 2;
        v->items = cabi_xrealloc(v->items, cap * sizeof(*v->items));
        v->cap = cap;
    }
    v->items[v->len].path = cabi_xstrdup(path);
    v->items[v->len].value = value;
    v->len++;
}

static void flatten_rec(const cabi_json *v, const char *prefix, leaf_vec *out)
{
    size_t i;
    cabi_buf b;
    switch (v->type) {
    case CABI_JSON_OBJECT:
        for (i = 0; i < v->u.object.len; i++) {
            cabi_buf_init(&b);
            if (prefix[0] != '\0')
                cabi_buf_printf(&b, "%s.%s", prefix, v->u.object.keys[i]);
            else
                cabi_buf_puts(&b, v->u.object.keys[i]);
            flatten_rec(v->u.object.values[i], b.data, out);
            cabi_buf_free(&b);
        }
        break;
    case CABI_JSON_ARRAY:
        for (i = 0; i < v->u.array.len; i++) {
            cabi_buf_init(&b);
            cabi_buf_printf(&b, "%s[%zu]", prefix, i);
            flatten_rec(v->u.array.items[i], b.data, out);
            cabi_buf_free(&b);
        }
        break;
    default:
        leaf_push(out, prefix, v);
        break;
    }
}

static int leaf_cmp(const void *a, const void *b)
{
    const cabi_leaf *la = a;
    const cabi_leaf *lb = b;
    return strcmp(la->path, lb->path);
}

cabi_leaf *cabi_json_flatten(const cabi_json *root, size_t *count)
{
    leaf_vec v;
    v.items = NULL;
    v.len = 0;
    v.cap = 0;
    flatten_rec(root, "", &v);
    if (v.len > 1)
        qsort(v.items, v.len, sizeof(*v.items), leaf_cmp);
    if (count != NULL)
        *count = v.len;
    return v.items;
}

void cabi_leaf_list_free(cabi_leaf *leaves, size_t count)
{
    size_t i;
    for (i = 0; i < count; i++)
        free(leaves[i].path);
    free(leaves);
}
