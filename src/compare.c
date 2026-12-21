#include "compare.h"
#include "cabiscope.h"
#include "util.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

const char *cabi_impact_name(cabi_impact impact)
{
    switch (impact) {
    case CABI_IMPACT_INFO:
        return "info";
    case CABI_IMPACT_PORTABILITY:
        return "portability";
    case CABI_IMPACT_BREAKING:
        return "breaking";
    }
    return "unknown";
}

static int starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static int contains(const char *s, const char *needle)
{
    return strstr(s, needle) != NULL;
}

static void classify(const char *path, cabi_impact *impact,
                     const char **explanation)
{
    if (starts_with(path, "generator")) {
        *impact = CABI_IMPACT_INFO;
        *explanation = "Generator metadata; not part of the ABI.";
    } else if (starts_with(path, "target.")) {
        *impact = CABI_IMPACT_INFO;
        *explanation = "Build target metadata differs.";
    } else if (starts_with(path, "language.")) {
        *impact = CABI_IMPACT_BREAKING;
        if (strcmp(path, "language.byte_order") == 0)
            *explanation = "Byte order differs; binary protocols and on-disk "
                           "formats need explicit conversion.";
        else if (contains(path, "bitfield"))
            *explanation = "Bit-field representation differs; packed values "
                           "and struct layouts change.";
        else
            *explanation = "C language representation differs between targets.";
    } else if (starts_with(path, "types.")) {
        *impact = CABI_IMPACT_BREAKING;
        if (contains(path, ".size"))
            *explanation = "Object size differs; affects struct layout, array "
                           "stride, varargs and calling conventions.";
        else if (contains(path, ".align"))
            *explanation = "Object alignment differs; affects struct layout "
                           "and addresses observed by callers.";
        else if (contains(path, ".signed"))
            *explanation = "Signedness differs; changes value ranges and "
                           "integer promotions.";
        else
            *explanation = "C type property differs between targets.";
    } else if (starts_with(path, "floating.")) {
        *impact = CABI_IMPACT_BREAKING;
        *explanation = "Floating-point representation or byte order differs; "
                       "affects varargs, FFI, rounding and serialized values.";
    } else if (starts_with(path, "layouts.")) {
        *impact = CABI_IMPACT_BREAKING;
        *explanation = "Struct layout differs; code sharing this object "
                       "across the boundary will disagree about offsets.";
    } else if (starts_with(path, "environment.")) {
        if (contains(path, "page_size")) {
            *impact = CABI_IMPACT_PORTABILITY;
            *explanation = "Runtime memory granularity differs; mmap, buffer "
                           "alignment and allocator assumptions must adapt.";
        } else if (contains(path, "posix_version")) {
            *impact = CABI_IMPACT_PORTABILITY;
            *explanation = "POSIX interface level differs; feature "
                           "availability may change.";
        } else if (contains(path, "atomic_lock_free")) {
            *impact = CABI_IMPACT_PORTABILITY;
            *explanation = "Atomic lock-freedom differs; synchronization may "
                           "fall back to runtime locks.";
        } else if (contains(path, "va_list")) {
            *impact = CABI_IMPACT_BREAKING;
            *explanation = "va_list representation differs; affects variadic "
                           "functions and FFI call frames.";
        } else if (contains(path, "time_t") || contains(path, "off_t")) {
            *impact = CABI_IMPACT_BREAKING;
            *explanation = "POSIX scalar width or signedness differs; affects "
                           "file formats, APIs and overflow behavior.";
        } else if (contains(path, "atomic_size")) {
            *impact = CABI_IMPACT_BREAKING;
            *explanation = "Atomic object size differs; affects struct layout "
                           "and shared-memory protocols.";
        } else {
            *impact = CABI_IMPACT_BREAKING;
            *explanation = "Environment ABI fact differs between targets.";
        }
    } else {
        *impact = CABI_IMPACT_PORTABILITY;
        *explanation = "Property differs; review callers and data interchange "
                       "at this boundary.";
    }
}

int cabi_profile_validate(const cabi_json *profile, char **error)
{
    const cabi_json *schema;
    const cabi_json *generator;
    static const char *sections[] = {"target", "language", "types",
                                     "floating", "layouts", "environment"};
    const char *missing = NULL;
    const char *msg = NULL;
    size_t i;

    if (error != NULL)
        *error = NULL;
    if (cabi_json_get_type(profile) != CABI_JSON_OBJECT) {
        msg = "profile root must be a JSON object";
    } else if ((schema = cabi_json_object_get(profile, "schema")) == NULL) {
        msg = "profile is missing the 'schema' field";
    } else if (cabi_json_get_string(schema) == NULL ||
               strcmp(cabi_json_get_string(schema),
                      CABISCOPE_PROFILE_SCHEMA) != 0) {
        msg = "unsupported or invalid profile schema (expected "
              CABISCOPE_PROFILE_SCHEMA ")";
    } else if ((generator = cabi_json_object_get(profile, "generator")) == NULL ||
               cabi_json_get_type(generator) != CABI_JSON_OBJECT) {
        msg = "profile is missing the 'generator' object";
    } else {
        for (i = 0; i < sizeof(sections) / sizeof(sections[0]); i++) {
            if (cabi_json_get_type(cabi_json_object_get(profile, sections[i])) !=
                CABI_JSON_OBJECT) {
                missing = sections[i];
                break;
            }
        }
        if (missing == NULL)
            return 1;
        if (error != NULL) {
            size_t n = strlen(missing) + 64;
            *error = cabi_xmalloc(n);
            snprintf(*error, n, "profile section '%s' must be an object",
                     missing);
        }
        return 0;
    }
    if (error != NULL)
        *error = cabi_xstrdup(msg);
    return 0;
}

static char *scalar_text(const cabi_json *value)
{
    char buf[64];
    const char *s;
    int b;

    if (value == NULL)
        return cabi_xstrdup("(missing)");
    switch (cabi_json_get_type(value)) {
    case CABI_JSON_STRING:
        s = cabi_json_get_string(value);
        return cabi_xstrdup(s != NULL ? s : "");
    case CABI_JSON_INT: {
        int64_t i = 0;
        cabi_json_get_int(value, &i);
        snprintf(buf, sizeof(buf), "%" PRId64, i);
        return cabi_xstrdup(buf);
    }
    case CABI_JSON_BOOL:
        if (cabi_json_get_bool(value, &b))
            return cabi_xstrdup(b ? "true" : "false");
        return cabi_xstrdup("?");
    case CABI_JSON_NULL:
        return cabi_xstrdup("null");
    default:
        return cabi_xstrdup("(non-scalar)");
    }
}

static int scalar_equal(const cabi_json *a, const cabi_json *b)
{
    char *ta;
    char *tb;
    int same;
    if (a == NULL || b == NULL)
        return a == b;
    if (cabi_json_get_type(a) != cabi_json_get_type(b))
        return 0;
    ta = scalar_text(a);
    tb = scalar_text(b);
    same = strcmp(ta, tb) == 0;
    free(ta);
    free(tb);
    return same;
}

static void report_push(cabi_diff_report *r, const char *path,
                        const cabi_json *before, const cabi_json *after)
{
    cabi_diff *d;
    cabi_impact impact;
    const char *explanation;

    classify(path, &impact, &explanation);
    r->items = cabi_xrealloc(r->items, (r->len + 1) * sizeof(*r->items));
    d = &r->items[r->len++];
    d->path = cabi_xstrdup(path);
    d->baseline = scalar_text(before);
    d->candidate = scalar_text(after);
    d->impact = impact;
    d->explanation = explanation;
    if (impact == CABI_IMPACT_BREAKING)
        r->breaking++;
    else if (impact == CABI_IMPACT_PORTABILITY)
        r->portability++;
    else
        r->info++;
}

static int path_skipped(const char *path, int ignore_environment)
{
    if (starts_with(path, "generator."))
        return 1;
    if (ignore_environment && starts_with(path, "environment."))
        return 1;
    return 0;
}

int cabi_compare_profiles(const cabi_json *baseline, const cabi_json *candidate,
                          int ignore_environment, cabi_diff_report *report,
                          char **error)
{
    cabi_leaf *a = NULL;
    cabi_leaf *b = NULL;
    size_t na = 0;
    size_t nb = 0;
    size_t i = 0;
    size_t j = 0;

    memset(report, 0, sizeof(*report));
    if (error != NULL)
        *error = NULL;
    if (!cabi_profile_validate(baseline, error))
        return 0;
    if (!cabi_profile_validate(candidate, error))
        return 0;

    a = cabi_json_flatten(baseline, &na);
    b = cabi_json_flatten(candidate, &nb);
    while (i < na || j < nb) {
        int cmp;
        if (i >= na)
            cmp = 1;
        else if (j >= nb)
            cmp = -1;
        else
            cmp = strcmp(a[i].path, b[j].path);

        if (cmp < 0) {
            if (!path_skipped(a[i].path, ignore_environment))
                report_push(report, a[i].path, a[i].value, NULL);
            i++;
        } else if (cmp > 0) {
            if (!path_skipped(b[j].path, ignore_environment))
                report_push(report, b[j].path, NULL, b[j].value);
            j++;
        } else {
            if (!path_skipped(a[i].path, ignore_environment) &&
                !scalar_equal(a[i].value, b[j].value))
                report_push(report, a[i].path, a[i].value, b[j].value);
            i++;
            j++;
        }
    }
    cabi_leaf_list_free(a, na);
    cabi_leaf_list_free(b, nb);
    return 1;
}

void cabi_diff_report_free(cabi_diff_report *report)
{
    size_t i;
    for (i = 0; i < report->len; i++) {
        free(report->items[i].path);
        free(report->items[i].baseline);
        free(report->items[i].candidate);
    }
    free(report->items);
    memset(report, 0, sizeof(*report));
}

static const char *target_field(const cabi_json *profile, const char *key)
{
    const cabi_json *target = cabi_json_object_get(profile, "target");
    const cabi_json *v = cabi_json_object_get(target, key);
    const char *s = cabi_json_get_string(v);
    return s != NULL ? s : "unknown";
}

void cabi_compare_render_text(const cabi_diff_report *report,
                              const cabi_json *baseline,
                              const cabi_json *candidate, FILE *out)
{
    size_t i;
    fprintf(out, "baseline : %s / %s / %s\n",
            target_field(baseline, "architecture"),
            target_field(baseline, "os"), target_field(baseline, "compiler"));
    fprintf(out, "candidate: %s / %s / %s\n",
            target_field(candidate, "architecture"),
            target_field(candidate, "os"), target_field(candidate, "compiler"));
    if (report->len == 0) {
        fputs("\nNo differences found in the compared fields.\n", out);
        return;
    }
    fputc('\n', out);
    for (i = 0; i < report->len; i++) {
        const cabi_diff *d = &report->items[i];
        fprintf(out, "[%s] %s\n", cabi_impact_name(d->impact), d->path);
        fprintf(out, "  baseline : %s\n", d->baseline);
        fprintf(out, "  candidate: %s\n", d->candidate);
        fprintf(out, "  %s\n\n", d->explanation);
    }
    fprintf(out,
            "Summary: %zu breaking, %zu portability, %zu informational "
            "(%zu total)\n",
            report->breaking, report->portability, report->info, report->len);
}

static cabi_json *target_summary(const cabi_json *profile)
{
    cabi_json *t = cabi_json_object();
    cabi_json_object_set(t, "architecture",
                         cabi_json_string(target_field(profile, "architecture")));
    cabi_json_object_set(t, "os", cabi_json_string(target_field(profile, "os")));
    cabi_json_object_set(t, "compiler",
                         cabi_json_string(target_field(profile, "compiler")));
    cabi_json_object_set(t, "data_model",
                         cabi_json_string(target_field(profile, "data_model")));
    return t;
}

char *cabi_compare_render_json(const cabi_diff_report *report,
                               const cabi_json *baseline,
                               const cabi_json *candidate,
                               const char *policy, int compatible)
{
    cabi_json *root = cabi_json_object();
    cabi_json *summary = cabi_json_object();
    cabi_json *diffs = cabi_json_array();
    size_t i;
    char *out;
    size_t len;

    cabi_json_object_set(summary, "breaking",
                         cabi_json_int((int64_t)report->breaking));
    cabi_json_object_set(summary, "portability",
                         cabi_json_int((int64_t)report->portability));
    cabi_json_object_set(summary, "info", cabi_json_int((int64_t)report->info));
    cabi_json_object_set(summary, "total", cabi_json_int((int64_t)report->len));
    cabi_json_object_set(root, "schema", cabi_json_string("cabiscope.diff.v1"));
    cabi_json_object_set(root, "baseline", target_summary(baseline));
    cabi_json_object_set(root, "candidate", target_summary(candidate));
    cabi_json_object_set(root, "policy", cabi_json_string(policy));
    cabi_json_object_set(root, "compatible", cabi_json_bool(compatible));
    cabi_json_object_set(root, "summary", summary);
    for (i = 0; i < report->len; i++) {
        const cabi_diff *d = &report->items[i];
        cabi_json *item = cabi_json_object();
        cabi_json_object_set(item, "path", cabi_json_string(d->path));
        cabi_json_object_set(item, "impact",
                             cabi_json_string(cabi_impact_name(d->impact)));
        cabi_json_object_set(item, "baseline", cabi_json_string(d->baseline));
        cabi_json_object_set(item, "candidate", cabi_json_string(d->candidate));
        cabi_json_object_set(item, "explanation",
                             cabi_json_string(d->explanation));
        cabi_json_array_append(diffs, item);
    }
    cabi_json_object_set(root, "differences", diffs);
    out = cabi_json_stringify(root, 1, &len);
    cabi_json_free(root);
    return out;
}
