/*
 * Native ABI probes. Everything here is compiled by the target compiler and
 * observed at run time; no host assumptions are made about the target.
 */
#include "cabiscope.h"
#include "probe.h"
#include "util.h"

#include <float.h>
#include <limits.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 201112L
#error "CABI Lens requires C11"
#endif

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/types.h>
#include <unistd.h>
#endif

#define CABI_STRINGIFY_IMPL(x) #x
#define CABI_STRINGIFY(x) CABI_STRINGIFY_IMPL(x)

enum cabi_enum_pos {
    CABI_ENUM_POS_ZERO = 0,
    CABI_ENUM_POS_ONE = 1
};

enum cabi_enum_neg {
    CABI_ENUM_NEG_MINUS_ONE = -1,
    CABI_ENUM_NEG_ONE = 1
};

/*
 * An enumerated type is compatible with an implementation-chosen integer
 * type.  Selecting on the type of a valid enumerator reveals whether that
 * compatible type is signed; it never converts an out-of-range value to an
 * enumerated type.  The default result makes an unexpected extended integer
 * type visible to the static assertions below.
 */
#define CABI_ENUM_IS_SIGNED(value) _Generic((value), \
    char: ((char)-1 < 0), \
    signed char: 1, short: 1, int: 1, long: 1, long long: 1, \
    unsigned char: 0, unsigned short: 0, unsigned int: 0, \
    unsigned long: 0, unsigned long long: 0, \
    default: -1)

_Static_assert(CABI_ENUM_IS_SIGNED((enum cabi_enum_pos)CABI_ENUM_POS_ZERO) >= 0,
               "enum_pos uses an unsupported compatible integer type");
_Static_assert(CABI_ENUM_IS_SIGNED((enum cabi_enum_neg)CABI_ENUM_NEG_ONE) >= 0,
               "enum_neg uses an unsupported compatible integer type");

typedef void (*cabi_function_pointer)(void);

struct cabi_mixed_layout {
    char c;
    short s;
    int i;
    long l;
    double d;
    void *p;
    long double ld;
};

struct cabi_tail_layout {
    char a;
    long long b;
    char c;
};

struct cabi_bitfield_layout {
    uint32_t a : 4;
    uint32_t b : 4;
    uint32_t c : 24;
};

struct cabi_plain_bitfield {
    int value : 2;
};

static const char *architecture_name(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__i386__) || defined(_M_IX86)
    return "i386";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "aarch64";
#elif defined(__powerpc64__) || defined(__ppc64__)
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return "ppc64le";
#elif defined(__LITTLE_ENDIAN__) && !defined(__BIG_ENDIAN__)
    return "ppc64le";
#else
    return "ppc64";
#endif
#elif defined(__powerpc__) || defined(__ppc__)
    return "ppc";
#elif defined(__s390x__)
    return "s390x";
#elif defined(__riscv) && defined(__riscv_xlen) && __riscv_xlen == 64
    return "riscv64";
#elif defined(__sparc__) && defined(__arch64__)
    return "sparc64";
#elif defined(__sparc__)
    return "sparc";
#elif defined(__mips64) || defined(__mips64__)
    return "mips64";
#elif defined(__mips__)
    return "mips";
#elif defined(__loongarch64) || \
    (defined(__loongarch__) && defined(__loongarch_grlen) && __loongarch_grlen == 64)
    return "loongarch64";
#elif defined(__arm__) || defined(_M_ARM)
    return "arm";
#elif defined(__m68k__)
    return "m68k";
#elif defined(__hppa__)
    return "hppa";
#else
    return "unknown";
#endif
}

static const char *os_name(void)
{
#if defined(__GNU__)
    return "GNU/Hurd";
#elif defined(__linux__)
    return "Linux";
#elif defined(__FreeBSD__)
    return "FreeBSD";
#elif defined(__NetBSD__)
    return "NetBSD";
#elif defined(__OpenBSD__)
    return "OpenBSD";
#elif defined(__DragonFly__)
    return "DragonFly";
#elif defined(__APPLE__)
    return "macOS";
#elif defined(_AIX)
    return "AIX";
#elif defined(__sun) && defined(__SVR4)
    return "Solaris";
#elif defined(_WIN32)
    return "Windows";
#else
    return "unknown";
#endif
}

static const char *compiler_name(void)
{
#if defined(__clang__)
    return "Clang " __clang_version__;
#elif defined(__GNUC__)
    return "GCC " __VERSION__;
#elif defined(_MSC_VER)
    return "MSVC " CABI_STRINGIFY(_MSC_VER);
#else
    return "unknown";
#endif
}

static const char *data_model_name(void)
{
    if (sizeof(int) == 4 && sizeof(long) == 8 && sizeof(void *) == 8)
        return "LP64";
    if (sizeof(int) == 4 && sizeof(long) == 4 && sizeof(void *) == 8)
        return "LLP64";
    if (sizeof(int) == 4 && sizeof(long) == 4 && sizeof(void *) == 4)
        return "ILP32";
    if (sizeof(int) == 8 && sizeof(long) == 8 && sizeof(void *) == 8)
        return "ILP64";
    return "other";
}

static void add_type(cabi_json *types, const char *name, size_t size,
                     size_t align, int is_signed)
{
    cabi_json *t = cabi_json_object();
    cabi_json_object_set(t, "size", cabi_json_int((int64_t)size));
    cabi_json_object_set(t, "align", cabi_json_int((int64_t)align));
    cabi_json_object_set(t, "signed", cabi_json_bool(is_signed));
    cabi_json_object_set(types, name, t);
}

static char *bytes_to_hex(const void *data, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    const unsigned char *p = data;
    char *out = cabi_xmalloc(n * 2 + 1);
    size_t i;
    for (i = 0; i < n; i++) {
        out[i * 2] = digits[p[i] >> 4];
        out[i * 2 + 1] = digits[p[i] & 0x0f];
    }
    out[n * 2] = '\0';
    return out;
}

static const char *float_encoding(size_t size, int digits, int max_exp)
{
    if (FLT_RADIX != 2)
        return "unknown";
    if (size == 4 && digits == 24 && max_exp == 128)
        return "ieee754-binary32";
    if (size == 8 && digits == 53 && max_exp == 1024)
        return "ieee754-binary64";
    if (size == 16 && digits == 113 && max_exp == 16384)
        return "ieee754-binary128";
    if (digits == 64 && max_exp == 16384)
        return "x87-extended80";
    if (digits == 106 && max_exp == 1024)
        return "ibm-double-double";
    return "unknown";
}

static char *float_hex(const void *value, size_t size)
{
    return bytes_to_hex(value, size);
}

static void add_floating_type(cabi_json *floating, const char *name,
                              size_t size, int radix, int digits,
                              int min_exp, int max_exp, int decimal_digits,
                              const void *one, const void *minus_two)
{
    cabi_json *f = cabi_json_object();
    const char *encoding = float_encoding(size, digits, max_exp);
    size_t hex_size = size;
    char *one_hex;
    char *minus_two_hex;

    /* x87 extended values occupy 10 significant bytes; the remaining bytes
     * of a 12/16-byte slot are padding and may contain arbitrary garbage. */
    if (strcmp(encoding, "x87-extended80") == 0 && hex_size > 10)
        hex_size = 10;
    one_hex = float_hex(one, hex_size);
    minus_two_hex = float_hex(minus_two, hex_size);
    cabi_json_object_set(f, "radix", cabi_json_int(radix));
    cabi_json_object_set(f, "digits", cabi_json_int(digits));
    cabi_json_object_set(f, "min_exponent", cabi_json_int(min_exp));
    cabi_json_object_set(f, "max_exponent", cabi_json_int(max_exp));
    cabi_json_object_set(f, "decimal_digits", cabi_json_int(decimal_digits));
    cabi_json_object_set(f, "encoding", cabi_json_string(encoding));
    cabi_json_object_set(f, "one_hex", cabi_json_string(one_hex));
    cabi_json_object_set(f, "minus_two_hex", cabi_json_string(minus_two_hex));
    free(one_hex);
    free(minus_two_hex);
    cabi_json_object_set(floating, name, f);
}

typedef struct {
    const char *name;
    size_t offset;
    size_t size;
} layout_field;

static void add_layout(cabi_json *layouts, const char *name, size_t size,
                       size_t align, const layout_field *fields, size_t count)
{
    cabi_json *layout = cabi_json_object();
    cabi_json *fields_obj = cabi_json_object();
    size_t i;
    cabi_json_object_set(layout, "size", cabi_json_int((int64_t)size));
    cabi_json_object_set(layout, "align", cabi_json_int((int64_t)align));
    for (i = 0; i < count; i++) {
        cabi_json *field = cabi_json_object();
        cabi_json_object_set(field, "offset",
                             cabi_json_int((int64_t)fields[i].offset));
        cabi_json_object_set(field, "size",
                             cabi_json_int((int64_t)fields[i].size));
        cabi_json_object_set(fields_obj, fields[i].name, field);
    }
    cabi_json_object_set(layout, "fields", fields_obj);
    cabi_json_object_set(layouts, name, layout);
}

static const char *lock_free_name(int value)
{
    if (value == 2)
        return "always";
    if (value == 1)
        return "sometimes";
    return "never";
}

static int enum_pos_is_signed(void)
{
    enum cabi_enum_pos value = CABI_ENUM_POS_ZERO;
    return CABI_ENUM_IS_SIGNED(value);
}

static int enum_neg_is_signed(void)
{
    enum cabi_enum_neg value = CABI_ENUM_NEG_ONE;
    return CABI_ENUM_IS_SIGNED(value);
}

cabi_json *cabi_collect_profile(void)
{
    cabi_json *root = cabi_json_object();
    cabi_json *generator = cabi_json_object();
    cabi_json *target = cabi_json_object();
    cabi_json *language = cabi_json_object();
    cabi_json *types = cabi_json_object();
    cabi_json *floating = cabi_json_object();
    cabi_json *layouts = cabi_json_object();
    cabi_json *environment = cabi_json_object();
    cabi_json *atomic_lock_free = cabi_json_object();
    cabi_json *atomic_size = cabi_json_object();
    union {
        uint16_t value;
        unsigned char bytes[2];
    } endian_probe;
    struct cabi_bitfield_layout bf;
    struct cabi_plain_bitfield plain_bf;
    char *bf_hex;
    size_t long_size = sizeof(long double);
    long page_size = 0;
    long posix_version = 0;
    const layout_field mixed_fields[] = {
        {"c", offsetof(struct cabi_mixed_layout, c), sizeof(char)},
        {"s", offsetof(struct cabi_mixed_layout, s), sizeof(short)},
        {"i", offsetof(struct cabi_mixed_layout, i), sizeof(int)},
        {"l", offsetof(struct cabi_mixed_layout, l), sizeof(long)},
        {"d", offsetof(struct cabi_mixed_layout, d), sizeof(double)},
        {"p", offsetof(struct cabi_mixed_layout, p), sizeof(void *)},
        {"ld", offsetof(struct cabi_mixed_layout, ld), sizeof(long double)}
    };
    const layout_field tail_fields[] = {
        {"a", offsetof(struct cabi_tail_layout, a), sizeof(char)},
        {"b", offsetof(struct cabi_tail_layout, b), sizeof(long long)},
        {"c", offsetof(struct cabi_tail_layout, c), sizeof(char)}
    };

    cabi_json_object_set(generator, "name", cabi_json_string("cabiscope"));
    cabi_json_object_set(generator, "version",
                         cabi_json_string(CABISCOPE_VERSION));

    cabi_json_object_set(target, "architecture",
                         cabi_json_string(architecture_name()));
    cabi_json_object_set(target, "os", cabi_json_string(os_name()));
    cabi_json_object_set(target, "compiler", cabi_json_string(compiler_name()));
    cabi_json_object_set(target, "data_model",
                         cabi_json_string(data_model_name()));
    cabi_json_object_set(target, "pointer_bits",
                         cabi_json_int((int64_t)(sizeof(void *) * CHAR_BIT)));
    {
        char c_standard[32];
        snprintf(c_standard, sizeof(c_standard), "%ld",
                 (long)__STDC_VERSION__);
        cabi_json_object_set(target, "c_standard",
                             cabi_json_string(c_standard));
    }

    endian_probe.value = 0x0102u;
    cabi_json_object_set(
        language, "byte_order",
        cabi_json_string(endian_probe.bytes[0] == 0x02u ? "little" : "big"));

    memset(&plain_bf, 0, sizeof(plain_bf));
    plain_bf.value = -1;
    cabi_json_object_set(language, "plain_int_bitfield_signed",
                         cabi_json_bool(plain_bf.value < 0));
    memset(&bf, 0, sizeof(bf));
    bf.a = 1;
    bf.b = 2;
    bf.c = 0x123456u;
    bf_hex = bytes_to_hex(&bf, sizeof(bf));
    cabi_json_object_set(language, "bitfield_probe_hex",
                         cabi_json_string(bf_hex));
    free(bf_hex);

    add_type(types, "bool", sizeof(_Bool), _Alignof(_Bool), 0);
    add_type(types, "char", sizeof(char), _Alignof(char),
             (char)-1 < 0 ? 1 : 0);
    add_type(types, "signed_char", sizeof(signed char),
             _Alignof(signed char), 1);
    add_type(types, "unsigned_char", sizeof(unsigned char),
             _Alignof(unsigned char), 0);
    add_type(types, "short", sizeof(short), _Alignof(short), 1);
    add_type(types, "unsigned_short", sizeof(unsigned short),
             _Alignof(unsigned short), 0);
    add_type(types, "int", sizeof(int), _Alignof(int), 1);
    add_type(types, "unsigned_int", sizeof(unsigned int),
             _Alignof(unsigned int), 0);
    add_type(types, "long", sizeof(long), _Alignof(long), 1);
    add_type(types, "unsigned_long", sizeof(unsigned long),
             _Alignof(unsigned long), 0);
    add_type(types, "long_long", sizeof(long long), _Alignof(long long), 1);
    add_type(types, "unsigned_long_long", sizeof(unsigned long long),
             _Alignof(unsigned long long), 0);
    add_type(types, "float", sizeof(float), _Alignof(float), 1);
    add_type(types, "double", sizeof(double), _Alignof(double), 1);
    add_type(types, "long_double", long_size, _Alignof(long double), 1);
    add_type(types, "void_pointer", sizeof(void *), _Alignof(void *), 0);
    add_type(types, "function_pointer", sizeof(cabi_function_pointer),
             _Alignof(cabi_function_pointer), 0);
    add_type(types, "size_t", sizeof(size_t), _Alignof(size_t), 0);
    add_type(types, "ptrdiff_t", sizeof(ptrdiff_t), _Alignof(ptrdiff_t), 1);
    add_type(types, "intptr_t", sizeof(intptr_t), _Alignof(intptr_t), 1);
    add_type(types, "uintptr_t", sizeof(uintptr_t), _Alignof(uintptr_t), 0);
    add_type(types, "wchar_t", sizeof(wchar_t), _Alignof(wchar_t),
             (long long)(wchar_t)-1 < 0 ? 1 : 0);
    add_type(types, "max_align_t", sizeof(max_align_t),
             _Alignof(max_align_t), 0);
    add_type(types, "enum_pos", sizeof(enum cabi_enum_pos),
             _Alignof(enum cabi_enum_pos), enum_pos_is_signed());
    add_type(types, "enum_neg", sizeof(enum cabi_enum_neg),
             _Alignof(enum cabi_enum_neg), enum_neg_is_signed());

    {
        float one_f = 1.0f;
        float minus_two_f = -2.0f;
        double one_d = 1.0;
        double minus_two_d = -2.0;
        long double one_ld = 1.0L;
        long double minus_two_ld = -2.0L;
        add_floating_type(floating, "float", sizeof(float), FLT_RADIX,
                          FLT_MANT_DIG, FLT_MIN_EXP, FLT_MAX_EXP, FLT_DIG,
                          &one_f, &minus_two_f);
        add_floating_type(floating, "double", sizeof(double), FLT_RADIX,
                          DBL_MANT_DIG, DBL_MIN_EXP, DBL_MAX_EXP, DBL_DIG,
                          &one_d, &minus_two_d);
        add_floating_type(floating, "long_double", long_size, FLT_RADIX,
                          LDBL_MANT_DIG, LDBL_MIN_EXP, LDBL_MAX_EXP, LDBL_DIG,
                          &one_ld, &minus_two_ld);
    }

    add_layout(layouts, "mixed", sizeof(struct cabi_mixed_layout),
               _Alignof(struct cabi_mixed_layout), mixed_fields,
               sizeof(mixed_fields) / sizeof(mixed_fields[0]));
    add_layout(layouts, "tail", sizeof(struct cabi_tail_layout),
               _Alignof(struct cabi_tail_layout), tail_fields,
               sizeof(tail_fields) / sizeof(tail_fields[0]));

    cabi_json_object_set(environment, "size_t_bits",
                         cabi_json_int((int64_t)(sizeof(size_t) * CHAR_BIT)));
    cabi_json_object_set(environment, "long_bits",
                         cabi_json_int((int64_t)(sizeof(long) * CHAR_BIT)));
    cabi_json_object_set(environment, "va_list_size",
                         cabi_json_int((int64_t)sizeof(va_list)));
    cabi_json_object_set(environment, "va_list_align",
                         cabi_json_int((int64_t)_Alignof(va_list)));
    cabi_json_object_set(environment, "time_t_size",
                         cabi_json_int((int64_t)sizeof(time_t)));
    cabi_json_object_set(environment, "time_t_signed",
                         cabi_json_bool((long long)(time_t)-1 < 0));
#if !defined(_WIN32)
    cabi_json_object_set(environment, "off_t_size",
                         cabi_json_int((int64_t)sizeof(off_t)));
#endif

#if defined(_WIN32)
    {
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        page_size = (long)info.dwPageSize;
    }
#else
    page_size = sysconf(_SC_PAGESIZE);
    if (page_size < 0)
        page_size = 0;
    posix_version = sysconf(_SC_VERSION);
    if (posix_version < 0)
        posix_version = 0;
#endif
    cabi_json_object_set(environment, "page_size",
                         cabi_json_int((int64_t)page_size));
#if !defined(_WIN32)
    cabi_json_object_set(environment, "posix_version",
                         cabi_json_int((int64_t)posix_version));
#endif

    cabi_json_object_set(atomic_lock_free, "bool",
                         cabi_json_string(lock_free_name(ATOMIC_BOOL_LOCK_FREE)));
    cabi_json_object_set(atomic_lock_free, "int",
                         cabi_json_string(lock_free_name(ATOMIC_INT_LOCK_FREE)));
    cabi_json_object_set(atomic_lock_free, "long",
                         cabi_json_string(lock_free_name(ATOMIC_LONG_LOCK_FREE)));
    cabi_json_object_set(
        atomic_lock_free, "long_long",
        cabi_json_string(lock_free_name(ATOMIC_LLONG_LOCK_FREE)));
    cabi_json_object_set(
        atomic_lock_free, "pointer",
        cabi_json_string(lock_free_name(ATOMIC_POINTER_LOCK_FREE)));
    cabi_json_object_set(environment, "atomic_lock_free", atomic_lock_free);

    cabi_json_object_set(atomic_size, "bool",
                         cabi_json_int((int64_t)sizeof(_Atomic _Bool)));
    cabi_json_object_set(atomic_size, "int",
                         cabi_json_int((int64_t)sizeof(_Atomic int)));
    cabi_json_object_set(atomic_size, "long",
                         cabi_json_int((int64_t)sizeof(_Atomic long)));
    cabi_json_object_set(atomic_size, "long_long",
                         cabi_json_int((int64_t)sizeof(_Atomic long long)));
    cabi_json_object_set(atomic_size, "pointer",
                         cabi_json_int((int64_t)sizeof(_Atomic(void *))));
    cabi_json_object_set(environment, "atomic_size", atomic_size);

    cabi_json_object_set(root, "schema",
                         cabi_json_string(CABISCOPE_PROFILE_SCHEMA));
    cabi_json_object_set(root, "generator", generator);
    cabi_json_object_set(root, "target", target);
    cabi_json_object_set(root, "language", language);
    cabi_json_object_set(root, "types", types);
    cabi_json_object_set(root, "floating", floating);
    cabi_json_object_set(root, "layouts", layouts);
    cabi_json_object_set(root, "environment", environment);

    return root;
}
