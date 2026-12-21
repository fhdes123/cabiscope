#include "emit.h"
#include "cabiscope.h"
#include "compare.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name;
    const char *c_type;
    int check_signed;
} type_desc;

static const type_desc type_table[] = {
    {"bool", "_Bool", 0},
    {"char", "char", 1},
    {"signed_char", "signed char", 1},
    {"unsigned_char", "unsigned char", 0},
    {"short", "short", 1},
    {"unsigned_short", "unsigned short", 0},
    {"int", "int", 1},
    {"unsigned_int", "unsigned int", 0},
    {"long", "long", 1},
    {"unsigned_long", "unsigned long", 0},
    {"long_long", "long long", 1},
    {"unsigned_long_long", "unsigned long long", 0},
    {"float", "float", 0},
    {"double", "double", 0},
    {"long_double", "long double", 0},
    {"void_pointer", "void *", 0},
    {"function_pointer", "void (*)(void)", 0},
    {"size_t", "size_t", 0},
    {"ptrdiff_t", "ptrdiff_t", 1},
    {"intptr_t", "intptr_t", 1},
    {"uintptr_t", "uintptr_t", 0},
    {"wchar_t", "wchar_t", 1},
    {"max_align_t", "max_align_t", 0},
    {"enum_pos", "enum cabiscope_contract_enum_pos", 0},
    {"enum_neg", "enum cabiscope_contract_enum_neg", 0}
};

typedef struct {
    const char *name;
    const char *c_type;
} field_desc;

typedef struct {
    const char *name;
    const field_desc *fields;
    size_t field_count;
} layout_desc;

static const field_desc mixed_fields[] = {
    {"c", "char"},        {"s", "short"}, {"i", "int"},
    {"l", "long"},        {"d", "double"}, {"p", "void *"},
    {"ld", "long double"}
};

static const field_desc tail_fields[] = {
    {"a", "char"}, {"b", "long long"}, {"c", "char"}
};

static const layout_desc layout_table[] = {
    {"mixed", mixed_fields, sizeof(mixed_fields) / sizeof(mixed_fields[0])},
    {"tail", tail_fields, sizeof(tail_fields) / sizeof(tail_fields[0])}
};

static void set_error(char **error, const char *fmt, ...)
{
    va_list ap;
    if (error == NULL || *error != NULL)
        return;
    va_start(ap, fmt);
    *error = cabi_vformat(fmt, ap);
    va_end(ap);
}

static int get_int(const cabi_json *obj, const char *key, int64_t *out,
                   char **error, const char *context)
{
    const cabi_json *v = cabi_json_object_get(obj, key);
    if (!cabi_json_get_int(v, out)) {
        set_error(error, "%s.%s must be an integer", context, key);
        return 0;
    }
    return 1;
}

static int get_bool(const cabi_json *obj, const char *key, int *out,
                    char **error, const char *context)
{
    const cabi_json *v = cabi_json_object_get(obj, key);
    if (!cabi_json_get_bool(v, out)) {
        set_error(error, "%s.%s must be a boolean", context, key);
        return 0;
    }
    return 1;
}

static int get_string(const cabi_json *obj, const char *key,
                      const char **out, char **error, const char *context)
{
    const cabi_json *v = cabi_json_object_get(obj, key);
    const char *s = cabi_json_get_string(v);
    if (s == NULL) {
        set_error(error, "%s.%s must be a string", context, key);
        return 0;
    }
    *out = s;
    return 1;
}

static int get_object(const cabi_json *root, const char *name,
                      const cabi_json **out, char **error)
{
    const cabi_json *v = cabi_json_object_get(root, name);
    if (cabi_json_get_type(v) != CABI_JSON_OBJECT) {
        set_error(error, "profile section '%s' must be an object", name);
        return 0;
    }
    *out = v;
    return 1;
}

static void emit_assert(cabi_buf *out, const char *expr, const char *message)
{
    cabi_buf_printf(out, "_Static_assert((%s), \"CABI Lens contract: %s\");\n",
                    expr, message);
}

static int emit_types(const cabi_json *types, cabi_buf *out, char **error)
{
    size_t i;
    for (i = 0; i < sizeof(type_table) / sizeof(type_table[0]); i++) {
        const type_desc *td = &type_table[i];
        const cabi_json *t = cabi_json_object_get(types, td->name);
        int64_t size;
        int64_t align;
        int is_signed;
        char expr[256];
        char msg[160];
        char context[96];

        if (cabi_json_get_type(t) != CABI_JSON_OBJECT) {
            set_error(error, "types.%s is missing or not an object", td->name);
            return 0;
        }
        snprintf(context, sizeof(context), "types.%s", td->name);
        if (!get_int(t, "size", &size, error, context) ||
            !get_int(t, "align", &align, error, context) ||
            !get_bool(t, "signed", &is_signed, error, context))
            return 0;
        snprintf(expr, sizeof(expr), "sizeof(%s) == %lld", td->c_type,
                 (long long)size);
        snprintf(msg, sizeof(msg), "sizeof(%s)", td->name);
        emit_assert(out, expr, msg);
        snprintf(expr, sizeof(expr), "_Alignof(%s) == %lld", td->c_type,
                 (long long)align);
        snprintf(msg, sizeof(msg), "_Alignof(%s)", td->name);
        emit_assert(out, expr, msg);
        if (strcmp(td->name, "enum_pos") == 0) {
            snprintf(expr, sizeof(expr),
                     "CABISCOPE_CONTRACT_ENUM_IS_SIGNED((%s)"
                     "CABISCOPE_CONTRACT_ENUM_POS_ZERO) == %d",
                     td->c_type, is_signed ? 1 : 0);
            snprintf(msg, sizeof(msg), "signedness of %s", td->name);
            emit_assert(out, expr, msg);
        } else if (strcmp(td->name, "enum_neg") == 0) {
            snprintf(expr, sizeof(expr),
                     "CABISCOPE_CONTRACT_ENUM_IS_SIGNED((%s)"
                     "CABISCOPE_CONTRACT_ENUM_NEG_ONE) == %d",
                     td->c_type, is_signed ? 1 : 0);
            snprintf(msg, sizeof(msg), "signedness of %s", td->name);
            emit_assert(out, expr, msg);
        } else if (td->check_signed) {
            snprintf(expr, sizeof(expr),
                     "(((intmax_t)(%s)-1 < 0) ? 1 : 0) == %d", td->c_type,
                     is_signed ? 1 : 0);
            snprintf(msg, sizeof(msg), "signedness of %s", td->name);
            emit_assert(out, expr, msg);
        }
    }
    return 1;
}

typedef struct {
    const char *name;
    const char *c_type;
    const char *prefix;
} floating_desc;

static const floating_desc floating_table[] = {
    {"float", "float", "FLT"},
    {"double", "double", "DBL"},
    {"long_double", "long double", "LDBL"}
};

static int emit_floating(const cabi_json *floating, cabi_buf *out,
                         char **error)
{
    size_t i;
    int64_t radix;
    const cabi_json *fl;
    const cabi_json *first = cabi_json_object_get(floating, "float");

    if (cabi_json_get_type(first) != CABI_JSON_OBJECT ||
        !get_int(first, "radix", &radix, error, "floating.float"))
        return 0;
    {
        char expr[96];
        snprintf(expr, sizeof(expr), "FLT_RADIX == %lld", (long long)radix);
        emit_assert(out, expr, "FLT_RADIX");
    }
    for (i = 0; i < sizeof(floating_table) / sizeof(floating_table[0]); i++) {
        const floating_desc *fd = &floating_table[i];
        int64_t digits, min_exp, max_exp, dec_digits;
        char expr[256];
        char msg[160];
        char context[80];
        const char *encoding;

        fl = cabi_json_object_get(floating, fd->name);
        if (cabi_json_get_type(fl) != CABI_JSON_OBJECT) {
            set_error(error, "floating.%s is missing or not an object",
                      fd->name);
            return 0;
        }
        snprintf(context, sizeof(context), "floating.%s", fd->name);
        if (!get_int(fl, "digits", &digits, error, context) ||
            !get_int(fl, "min_exponent", &min_exp, error, context) ||
            !get_int(fl, "max_exponent", &max_exp, error, context) ||
            !get_int(fl, "decimal_digits", &dec_digits, error, context) ||
            !get_string(fl, "encoding", &encoding, error, context))
            return 0;
        cabi_buf_printf(out, "\n/* %s: %s */\n", fd->name, encoding);
        snprintf(expr, sizeof(expr), "%s_MANT_DIG == %lld", fd->prefix,
                 (long long)digits);
        snprintf(msg, sizeof(msg), "%s_MANT_DIG", fd->prefix);
        emit_assert(out, expr, msg);
        snprintf(expr, sizeof(expr), "%s_MIN_EXP == %lld", fd->prefix,
                 (long long)min_exp);
        snprintf(msg, sizeof(msg), "%s_MIN_EXP", fd->prefix);
        emit_assert(out, expr, msg);
        snprintf(expr, sizeof(expr), "%s_MAX_EXP == %lld", fd->prefix,
                 (long long)max_exp);
        snprintf(msg, sizeof(msg), "%s_MAX_EXP", fd->prefix);
        emit_assert(out, expr, msg);
        snprintf(expr, sizeof(expr), "%s_DIG == %lld", fd->prefix,
                 (long long)dec_digits);
        snprintf(msg, sizeof(msg), "%s_DIG", fd->prefix);
        emit_assert(out, expr, msg);
    }
    return 1;
}

static int emit_layouts(const cabi_json *layouts, cabi_buf *out, char **error)
{
    size_t i, j;
    for (i = 0; i < sizeof(layout_table) / sizeof(layout_table[0]); i++) {
        const layout_desc *ld = &layout_table[i];
        const cabi_json *layout = cabi_json_object_get(layouts, ld->name);
        const cabi_json *fields;
        int64_t size, align;
        char context[80];
        char expr[256];
        char msg[160];
        char struct_name[96];

        if (cabi_json_get_type(layout) != CABI_JSON_OBJECT) {
            set_error(error, "layouts.%s is missing or not an object", ld->name);
            return 0;
        }
        snprintf(context, sizeof(context), "layouts.%s", ld->name);
        if (!get_int(layout, "size", &size, error, context) ||
            !get_int(layout, "align", &align, error, context))
            return 0;
        fields = cabi_json_object_get(layout, "fields");
        if (cabi_json_get_type(fields) != CABI_JSON_OBJECT) {
            set_error(error, "%s.fields must be an object", context);
            return 0;
        }
        snprintf(struct_name, sizeof(struct_name),
                 "struct cabiscope_contract_layout_%s", ld->name);
        cabi_buf_printf(out, "%s {\n", struct_name);
        for (j = 0; j < ld->field_count; j++)
            cabi_buf_printf(out, "    %s %s;\n", ld->fields[j].c_type,
                            ld->fields[j].name);
        cabi_buf_puts(out, "};\n");
        snprintf(expr, sizeof(expr), "sizeof(%s) == %lld", struct_name,
                 (long long)size);
        snprintf(msg, sizeof(msg), "sizeof layout %s", ld->name);
        emit_assert(out, expr, msg);
        snprintf(expr, sizeof(expr), "_Alignof(%s) == %lld", struct_name,
                 (long long)align);
        snprintf(msg, sizeof(msg), "_Alignof layout %s", ld->name);
        emit_assert(out, expr, msg);
        for (j = 0; j < ld->field_count; j++) {
            const cabi_json *field =
                cabi_json_object_get(fields, ld->fields[j].name);
            int64_t offset, field_size;
            if (cabi_json_get_type(field) != CABI_JSON_OBJECT) {
                set_error(error, "%s.fields.%s is missing", context,
                          ld->fields[j].name);
                return 0;
            }
            if (!get_int(field, "offset", &offset, error, context) ||
                !get_int(field, "size", &field_size, error, context))
                return 0;
            snprintf(expr, sizeof(expr), "offsetof(%s, %s) == %lld",
                     struct_name, ld->fields[j].name, (long long)offset);
            snprintf(msg, sizeof(msg), "offset of %s.%s", ld->name,
                     ld->fields[j].name);
            emit_assert(out, expr, msg);
            snprintf(expr, sizeof(expr), "sizeof(((%s *)0)->%s) == %lld",
                     struct_name, ld->fields[j].name,
                     (long long)field_size);
            snprintf(msg, sizeof(msg), "field size of %s.%s", ld->name,
                     ld->fields[j].name);
            emit_assert(out, expr, msg);
        }
    }
    return 1;
}

static int emit_environment(const cabi_json *environment, cabi_buf *out,
                            char **error)
{
    int64_t val;
    char expr[256];
    char msg[160];
    static const struct {
        const char *key;
        const char *macro;
    } lock_macros[] = {
        {"bool", "ATOMIC_BOOL_LOCK_FREE"},
        {"int", "ATOMIC_INT_LOCK_FREE"},
        {"long", "ATOMIC_LONG_LOCK_FREE"},
        {"long_long", "ATOMIC_LLONG_LOCK_FREE"},
        {"pointer", "ATOMIC_POINTER_LOCK_FREE"}
    };
    static const struct {
        const char *key;
        const char *c_type;
    } atomic_types[] = {
        {"bool", "_Bool"},       {"int", "int"},
        {"long", "long"},        {"long_long", "long long"},
        {"pointer", "void *"}
    };
    const cabi_json *lock_free = cabi_json_object_get(environment, "atomic_lock_free");
    const cabi_json *atomic_size = cabi_json_object_get(environment, "atomic_size");
    size_t i;

    if (!get_int(environment, "va_list_size", &val, error, "environment"))
        return 0;
    snprintf(expr, sizeof(expr), "sizeof(va_list) == %lld", (long long)val);
    emit_assert(out, expr, "sizeof(va_list)");
    if (!get_int(environment, "va_list_align", &val, error, "environment"))
        return 0;
    snprintf(expr, sizeof(expr), "_Alignof(va_list) == %lld", (long long)val);
    emit_assert(out, expr, "_Alignof(va_list)");

    if (cabi_json_get_type(lock_free) != CABI_JSON_OBJECT ||
        cabi_json_get_type(atomic_size) != CABI_JSON_OBJECT) {
        set_error(error, "environment.atomic_lock_free and atomic_size must "
                         "be objects");
        return 0;
    }
    for (i = 0; i < sizeof(lock_macros) / sizeof(lock_macros[0]); i++) {
        const char *state = cabi_json_get_string(
            cabi_json_object_get(lock_free, lock_macros[i].key));
        int expected;
        if (state == NULL) {
            set_error(error, "environment.atomic_lock_free.%s must be a string",
                      lock_macros[i].key);
            return 0;
        }
        if (strcmp(state, "always") == 0)
            expected = 2;
        else if (strcmp(state, "sometimes") == 0)
            expected = 1;
        else if (strcmp(state, "never") == 0)
            expected = 0;
        else {
            set_error(error, "environment.atomic_lock_free.%s has invalid "
                             "value '%s'", lock_macros[i].key, state);
            return 0;
        }
        snprintf(expr, sizeof(expr), "%s == %d", lock_macros[i].macro,
                 expected);
        snprintf(msg, sizeof(msg), "%s", lock_macros[i].macro);
        emit_assert(out, expr, msg);
    }
    for (i = 0; i < sizeof(atomic_types) / sizeof(atomic_types[0]); i++) {
        const cabi_json *v = cabi_json_object_get(atomic_size, atomic_types[i].key);
        if (!cabi_json_get_int(v, &val)) {
            set_error(error, "environment.atomic_size.%s must be an integer",
                      atomic_types[i].key);
            return 0;
        }
        snprintf(expr, sizeof(expr), "sizeof(_Atomic(%s)) == %lld",
                 atomic_types[i].c_type, (long long)val);
        snprintf(msg, sizeof(msg), "sizeof(_Atomic(%s))", atomic_types[i].key);
        emit_assert(out, expr, msg);
    }
    return 1;
}

int cabi_emit_header(const cabi_json *profile, cabi_buf *out, char **error)
{
    const cabi_json *target;
    const cabi_json *types;
    const cabi_json *floating;
    const cabi_json *layouts;
    const cabi_json *environment;
    const cabi_json *generator;
    const char *arch;
    const char *os;
    const char *compiler;
    const char *version;
    char *profile_error = NULL;

    if (error != NULL)
        *error = NULL;
    if (!cabi_profile_validate(profile, &profile_error)) {
        set_error(error, "%s", profile_error != NULL ? profile_error
                                                      : "invalid profile");
        free(profile_error);
        return 0;
    }
    if (!get_object(profile, "target", &target, error) ||
        !get_object(profile, "types", &types, error) ||
        !get_object(profile, "floating", &floating, error) ||
        !get_object(profile, "layouts", &layouts, error) ||
        !get_object(profile, "environment", &environment, error))
        return 0;
    generator = cabi_json_object_get(profile, "generator");
    if (!get_string(target, "architecture", &arch, error, "target") ||
        !get_string(target, "os", &os, error, "target") ||
        !get_string(target, "compiler", &compiler, error, "target") ||
        !get_string(generator, "version", &version, error, "generator"))
        return 0;

    cabi_buf_puts(out,
                  "/*\n"
                  " * Generated by CABI Lens " CABISCOPE_VERSION ". Do not edit.\n");
    cabi_buf_printf(out, " * Source profile: %s / %s / %s (CABI Lens %s)\n",
                    arch, os, compiler, version);
    cabi_buf_puts(
        out,
        " *\n"
        " * Compile-time contract: type sizes, alignments and selected\n"
        " * signedness; floating-point macros; checked struct layouts;\n"
        " * va_list and atomic properties. Byte order, long-double byte\n"
        " * patterns, bit-field probes, page size and OS scalar widths are\n"
        " * checked by `cabiscope compare`, not by this header.\n"
        " */\n"
        "#ifndef CABISCOPE_CONTRACT_H\n"
        "#define CABISCOPE_CONTRACT_H\n"
        "\n"
        "#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 201112L\n"
        "#error \"cabiscope contract requires C11 or newer\"\n"
        "#endif\n"
        "\n"
        "#include <float.h>\n"
        "#include <stdarg.h>\n"
        "#include <stdatomic.h>\n"
        "#include <stddef.h>\n"
        "#include <stdint.h>\n"
        "#include <wchar.h>\n"
        "\n"
        "enum cabiscope_contract_enum_pos {\n"
        "    CABISCOPE_CONTRACT_ENUM_POS_ZERO = 0,\n"
        "    CABISCOPE_CONTRACT_ENUM_POS_ONE = 1\n"
        "};\n"
        "enum cabiscope_contract_enum_neg {\n"
        "    CABISCOPE_CONTRACT_ENUM_NEG_MINUS_ONE = -1,\n"
        "    CABISCOPE_CONTRACT_ENUM_NEG_ONE = 1\n"
        "};\n"
        "\n"
        "/* Reveal an enum's compatible integer type using only valid values. */\n"
        "#define CABISCOPE_CONTRACT_ENUM_IS_SIGNED(value) _Generic((value), \\\n"
        "    char: ((char)-1 < 0), \\\n"
        "    signed char: 1, short: 1, int: 1, long: 1, long long: 1, \\\n"
        "    unsigned char: 0, unsigned short: 0, unsigned int: 0, \\\n"
        "    unsigned long: 0, unsigned long long: 0, \\\n"
        "    default: -1)\n"
        "\n");

    if (!emit_types(types, out, error) ||
        !emit_floating(floating, out, error) ||
        !emit_layouts(layouts, out, error) ||
        !emit_environment(environment, out, error))
        return 0;

    cabi_buf_puts(out, "\n#endif /* CABISCOPE_CONTRACT_H */\n");
    return 1;
}
