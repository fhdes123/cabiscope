/*
 * Small allocation and I/O helpers. Allocation failure is fatal: every
 * front-end operation is short-lived and cannot produce a useful result
 * without memory.
 */
#ifndef CABISCOPE_UTIL_H
#define CABISCOPE_UTIL_H

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

void *cabi_xmalloc(size_t n);
void *cabi_xcalloc(size_t count, size_t size);
void *cabi_xrealloc(void *p, size_t n);
char *cabi_xstrdup(const char *s);
char *cabi_xstrndup(const char *s, size_t n);
char *cabi_vformat(const char *fmt, va_list ap);

/* Read a whole file, or stdin when path is "-". Returns a NUL-terminated
 * buffer. Returns NULL and sets *error (malloc'd) on failure. */
char *cabi_read_file(const char *path, size_t *length, char **error);

int cabi_write_file(const char *path, const char *data, size_t length);

/* Growable string buffer. */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} cabi_buf;

void cabi_buf_init(cabi_buf *b);
void cabi_buf_append(cabi_buf *b, const char *s, size_t n);
void cabi_buf_puts(cabi_buf *b, const char *s);
void cabi_buf_putc(cabi_buf *b, char c);
void cabi_buf_printf(cabi_buf *b, const char *fmt, ...);
char *cabi_buf_detach(cabi_buf *b);
void cabi_buf_free(cabi_buf *b);

#endif /* CABISCOPE_UTIL_H */
