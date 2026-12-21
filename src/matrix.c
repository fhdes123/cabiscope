#include "matrix.h"
#include "compare.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_error(char **error, const char *fmt, ...)
{
    va_list ap;
    if (error == NULL || *error != NULL)
        return;
    va_start(ap, fmt);
    *error = cabi_vformat(fmt, ap);
    va_end(ap);
}

static const char *text_at(const cabi_json *root, const char *path)
{
    const cabi_json *v = cabi_json_path(root, path);
    const char *s = cabi_json_get_string(v);
    return s != NULL ? s : "?";
}

static int int_at(const cabi_json *root, const char *path, int64_t *out)
{
    return cabi_json_get_int(cabi_json_path(root, path), out);
}

typedef struct {
    const char *label;
    const char *arch;
    const char *os;
    const char *model;
    const char *byte_order;
    const char *ld_encoding;
    const char *char_signed;
    const char *atomic_ll;
    int64_t pointer_bits;
    int64_t ld_size;
    int64_t va_size;
    int64_t va_align;
    int64_t page_size;
} row;

static void markdown_escape(cabi_buf *out, const char *s)
{
    const char *p;
    for (p = s; *p != '\0'; p++) {
        if (*p == '|')
            cabi_buf_puts(out, "\\|");
        else
            cabi_buf_putc(out, *p);
    }
}

static void csv_field(cabi_buf *out, const char *s)
{
    const char *p;
    cabi_buf_putc(out, '"');
    for (p = s; *p != '\0'; p++) {
        if (*p == '"')
            cabi_buf_puts(out, "\"\"");
        else
            cabi_buf_putc(out, *p);
    }
    cabi_buf_putc(out, '"');
}

int cabi_render_matrix(const cabi_matrix_input *items, size_t count,
                       const char *format, cabi_buf *out, char **error)
{
    row *rows;
    size_t i;
    int csv = strcmp(format, "csv") == 0;
    int markdown = strcmp(format, "markdown") == 0;

    if (error != NULL)
        *error = NULL;
    if (!csv && !markdown) {
        set_error(error, "unknown matrix format '%s' (expected markdown or csv)",
                  format);
        return 0;
    }
    if (count == 0) {
        set_error(error, "matrix needs at least one profile");
        return 0;
    }
    rows = cabi_xcalloc(count, sizeof(*rows));
    for (i = 0; i < count; i++) {
        const cabi_json *p = items[i].profile;
        char *perr = NULL;
        row *r = &rows[i];
        if (!cabi_profile_validate(p, &perr)) {
            set_error(error, "profile '%s': %s", items[i].label,
                      perr != NULL ? perr : "invalid");
            free(perr);
            free(rows);
            return 0;
        }
        r->label = items[i].label;
        r->arch = text_at(p, "target.architecture");
        r->os = text_at(p, "target.os");
        r->model = text_at(p, "target.data_model");
        r->byte_order = text_at(p, "language.byte_order");
        r->ld_encoding = text_at(p, "floating.long_double.encoding");
        {
            int signed_char = 0;
            if (cabi_json_get_bool(cabi_json_path(p, "types.char.signed"),
                                   &signed_char))
                r->char_signed = signed_char ? "signed" : "unsigned";
            else
                r->char_signed = "?";
        }
        r->atomic_ll = text_at(p, "environment.atomic_lock_free.long_long");
        if (!int_at(p, "target.pointer_bits", &r->pointer_bits) ||
            !int_at(p, "types.long_double.size", &r->ld_size) ||
            !int_at(p, "environment.va_list_size", &r->va_size) ||
            !int_at(p, "environment.va_list_align", &r->va_align) ||
            !int_at(p, "environment.page_size", &r->page_size)) {
            set_error(error, "profile '%s' lacks a required matrix field",
                      items[i].label);
            free(rows);
            return 0;
        }
    }

    if (csv) {
        static const char *header[] = {
            "profile", "architecture", "os", "data_model", "byte_order",
            "pointer_bits", "long_double_size", "long_double_encoding",
            "char_signed", "va_list_size", "va_list_align", "page_size",
            "atomic_long_long"
        };
        size_t h;
        for (h = 0; h < sizeof(header) / sizeof(header[0]); h++) {
            if (h != 0)
                cabi_buf_putc(out, ',');
            csv_field(out, header[h]);
        }
        cabi_buf_putc(out, '\n');
        for (i = 0; i < count; i++) {
            const row *r = &rows[i];
            csv_field(out, r->label);
            cabi_buf_putc(out, ',');
            csv_field(out, r->arch);
            cabi_buf_putc(out, ',');
            csv_field(out, r->os);
            cabi_buf_putc(out, ',');
            csv_field(out, r->model);
            cabi_buf_putc(out, ',');
            csv_field(out, r->byte_order);
            cabi_buf_printf(out, ",%lld,%lld,", (long long)r->pointer_bits,
                            (long long)r->ld_size);
            csv_field(out, r->ld_encoding);
            cabi_buf_putc(out, ',');
            csv_field(out, r->char_signed);
            cabi_buf_printf(out, ",%lld,%lld,%lld,",
                            (long long)r->va_size, (long long)r->va_align,
                            (long long)r->page_size);
            csv_field(out, r->atomic_ll);
            cabi_buf_putc(out, '\n');
        }
    } else {
        cabi_buf_puts(out,
                      "| Profile | Architecture | OS | Model | Byte order | "
                      "Ptr bits | `long double` | `char` | `va_list` | "
                      "Page size | Atomic `long long` |\n"
                      "|---|---|---|---|---|---:|---|---|---|---:|---|\n");
        for (i = 0; i < count; i++) {
            const row *r = &rows[i];
            cabi_buf_puts(out, "| ");
            markdown_escape(out, r->label);
            cabi_buf_puts(out, " | ");
            markdown_escape(out, r->arch);
            cabi_buf_puts(out, " | ");
            markdown_escape(out, r->os);
            cabi_buf_puts(out, " | ");
            markdown_escape(out, r->model);
            cabi_buf_puts(out, " | ");
            markdown_escape(out, r->byte_order);
            cabi_buf_printf(out, " | %lld | %lld B, ", (long long)r->pointer_bits,
                            (long long)r->ld_size);
            markdown_escape(out, r->ld_encoding);
            cabi_buf_puts(out, " | ");
            markdown_escape(out, r->char_signed);
            cabi_buf_printf(out, " | %lld B / %lld | %lld | ",
                            (long long)r->va_size, (long long)r->va_align,
                            (long long)r->page_size);
            markdown_escape(out, r->atomic_ll);
            cabi_buf_puts(out, " |\n");
        }
    }
    free(rows);
    return 1;
}
