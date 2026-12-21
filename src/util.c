#include "util.h"

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__clang__)
/* printf-style wrappers forward a va_list; this is intentional. */
#pragma clang diagnostic ignored "-Wformat-nonliteral"
#endif

static void out_of_memory(void)
{
    fputs("cabiscope: out of memory\n", stderr);
    exit(2);
}

void *cabi_xmalloc(size_t n)
{
    void *p = malloc(n == 0 ? 1 : n);
    if (p == NULL)
        out_of_memory();
    return p;
}

void *cabi_xcalloc(size_t count, size_t size)
{
    void *p;
    if (size != 0 && count > SIZE_MAX / size)
        out_of_memory();
    p = calloc(count == 0 ? 1 : count, size == 0 ? 1 : size);
    if (p == NULL)
        out_of_memory();
    return p;
}

void *cabi_xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n == 0 ? 1 : n);
    if (q == NULL)
        out_of_memory();
    return q;
}

char *cabi_xstrdup(const char *s)
{
    size_t n = strlen(s);
    char *p = cabi_xmalloc(n + 1);
    memcpy(p, s, n + 1);
    return p;
}

char *cabi_xstrndup(const char *s, size_t n)
{
    char *p = cabi_xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

char *cabi_vformat(const char *fmt, va_list ap)
{
    char stack_buf[256];
    va_list copy;
    int n;
    char *out;

    va_copy(copy, ap);
    n = vsnprintf(stack_buf, sizeof(stack_buf), fmt, copy);
    va_end(copy);
    if (n < 0)
        return cabi_xstrdup("");
    if ((size_t)n < sizeof(stack_buf))
        return cabi_xstrdup(stack_buf);
    out = cabi_xmalloc((size_t)n + 1);
    vsnprintf(out, (size_t)n + 1, fmt, ap);
    return out;
}

static char *errno_error(const char *what, const char *path)
{
    size_t need = strlen(what) + strlen(path) + 64;
    char *msg = cabi_xmalloc(need);
    snprintf(msg, need, "%s '%s': %s", what, path, strerror(errno));
    return msg;
}

char *cabi_read_file(const char *path, size_t *length, char **error)
{
    FILE *fp;
    int close_fp;
    cabi_buf b;
    char chunk[8192];

    if (error != NULL)
        *error = NULL;
    if (strcmp(path, "-") == 0) {
        fp = stdin;
        close_fp = 0;
    } else {
        fp = fopen(path, "rb");
        close_fp = 1;
        if (fp == NULL) {
            if (error != NULL)
                *error = errno_error("cannot open", path);
            return NULL;
        }
    }

    cabi_buf_init(&b);
    for (;;) {
        size_t n = fread(chunk, 1, sizeof(chunk), fp);
        if (n > 0)
            cabi_buf_append(&b, chunk, n);
        if (n < sizeof(chunk)) {
            if (ferror(fp)) {
                if (error != NULL) {
                    size_t need = strlen(path) + 48;
                    char *msg = cabi_xmalloc(need);
                    snprintf(msg, need, "cannot read '%s'", path);
                    *error = msg;
                }
                if (close_fp)
                    fclose(fp);
                cabi_buf_free(&b);
                return NULL;
            }
            break;
        }
    }
    if (close_fp && fclose(fp) != 0) {
        if (error != NULL)
            *error = errno_error("cannot close", path);
        cabi_buf_free(&b);
        return NULL;
    }
    if (length != NULL)
        *length = b.len;
    return cabi_buf_detach(&b);
}

int cabi_write_file(const char *path, const char *data, size_t length)
{
    FILE *fp;
    int close_fp;
    size_t written;

    if (strcmp(path, "-") == 0) {
        fp = stdout;
        close_fp = 0;
    } else {
        fp = fopen(path, "wb");
        close_fp = 1;
        if (fp == NULL)
            return -1;
    }
    written = fwrite(data, 1, length, fp);
    if (written != length || fflush(fp) != 0) {
        if (close_fp)
            fclose(fp);
        return -1;
    }
    if (close_fp && fclose(fp) != 0)
        return -1;
    return 0;
}

void cabi_buf_init(cabi_buf *b)
{
    b->cap = 128;
    b->len = 0;
    b->data = cabi_xmalloc(b->cap);
    b->data[0] = '\0';
}

static void buf_reserve(cabi_buf *b, size_t extra)
{
    size_t need;
    size_t cap;
    if (extra > SIZE_MAX - b->len - 1)
        out_of_memory();
    need = b->len + extra + 1;
    if (need <= b->cap)
        return;
    cap = b->cap;
    while (cap < need) {
        if (cap > SIZE_MAX / 2) {
            cap = need;
            break;
        }
        cap *= 2;
    }
    b->data = cabi_xrealloc(b->data, cap);
    b->cap = cap;
}

void cabi_buf_append(cabi_buf *b, const char *s, size_t n)
{
    buf_reserve(b, n);
    if (n > 0)
        memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void cabi_buf_puts(cabi_buf *b, const char *s)
{
    cabi_buf_append(b, s, strlen(s));
}

void cabi_buf_putc(cabi_buf *b, char c)
{
    buf_reserve(b, 1);
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
}

void cabi_buf_printf(cabi_buf *b, const char *fmt, ...)
{
    va_list ap;
    va_list copy;
    int n;

    va_start(ap, fmt);
    va_copy(copy, ap);
    n = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (n < 0) {
        va_end(ap);
        return;
    }
    buf_reserve(b, (size_t)n);
    vsnprintf(b->data + b->len, b->cap - b->len, fmt, ap);
    va_end(ap);
    b->len += (size_t)n;
}

char *cabi_buf_detach(cabi_buf *b)
{
    char *p = b->data;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return p;
}

void cabi_buf_free(cabi_buf *b)
{
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}
