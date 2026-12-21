#include "compare.h"
#include "json.h"
#include "util.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *base_text =
    "{\n"
    "  \"schema\": \"cabiscope.profile.v1\",\n"
    "  \"generator\": {\"name\": \"cabiscope\", \"version\": \"test\"},\n"
    "  \"target\": {\"architecture\": \"x86_64\", \"os\": \"Linux\",\n"
    "             \"compiler\": \"GCC test\", \"data_model\": \"LP64\"},\n"
    "  \"language\": {\"byte_order\": \"little\"},\n"
    "  \"types\": {\n"
    "    \"char\": {\"size\": 1, \"align\": 1, \"signed\": true},\n"
    "    \"long_double\": {\"size\": 16, \"align\": 16, \"signed\": true}\n"
    "  },\n"
    "  \"floating\": {},\n"
    "  \"layouts\": {},\n"
    "  \"environment\": {\n"
    "    \"va_list_size\": 24, \"va_list_align\": 8, \"page_size\": 4096,\n"
    "    \"atomic_lock_free\": {\"long_long\": \"always\"}\n"
    "  }\n"
    "}";

static cabi_json *base_profile(void)
{
    char *error = NULL;
    cabi_json *p = cabi_json_parse(base_text, &error);
    assert(p != NULL);
    assert(error == NULL);
    return p;
}

static cabi_json *obj(cabi_json *parent, const char *key)
{
    cabi_json *v = (cabi_json *)cabi_json_object_get(parent, key);
    assert(v != NULL);
    return v;
}

static void free_report(cabi_diff_report *r)
{
    cabi_diff_report_free(r);
}

static void test_identical(void)
{
    cabi_json *a = base_profile();
    cabi_json *b = base_profile();
    cabi_diff_report r;
    char *error = NULL;
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(error == NULL);
    assert(r.len == 0 && r.breaking == 0 && r.portability == 0 && r.info == 0);
    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(b);
}

static void test_portability_only(void)
{
    cabi_json *a = base_profile();
    cabi_json *b = base_profile();
    cabi_diff_report r;
    char *error = NULL;

    cabi_json_object_set(obj(b, "environment"), "page_size",
                         cabi_json_int(65536));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 1 && r.breaking == 0 && r.portability == 1 && r.info == 0);
    assert(strcmp(r.items[0].path, "environment.page_size") == 0);
    assert(strcmp(r.items[0].baseline, "4096") == 0);
    assert(strcmp(r.items[0].candidate, "65536") == 0);
    assert(r.items[0].impact == CABI_IMPACT_PORTABILITY);
    assert(strstr(r.items[0].explanation, "mmap") != NULL);
    free_report(&r);

    assert(cabi_compare_profiles(a, b, 1, &r, &error));
    assert(r.len == 0);
    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(b);
}

static void test_breaking_changes(void)
{
    cabi_json *a = base_profile();
    cabi_json *b = base_profile();
    cabi_diff_report r;
    char *error = NULL;

    cabi_json_object_set(obj(obj(b, "types"), "long_double"), "size",
                         cabi_json_int(8));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 1 && r.breaking == 1);
    assert(strcmp(r.items[0].path, "types.long_double.size") == 0);
    assert(r.items[0].impact == CABI_IMPACT_BREAKING);
    assert(strstr(r.items[0].explanation, "struct layout") != NULL);
    free_report(&r);

    /* Multiple independent changes in one report. */
    cabi_json_object_set(obj(obj(b, "types"), "char"), "signed",
                         cabi_json_bool(0));
    cabi_json_object_set(obj(b, "language"), "byte_order",
                         cabi_json_string("big"));
    cabi_json_object_set(obj(obj(b, "environment"), "atomic_lock_free"),
                         "long_long", cabi_json_string("sometimes"));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 4 && r.breaking == 3 && r.portability == 1 && r.info == 0);
    assert(strcmp(r.items[0].path, "environment.atomic_lock_free.long_long") ==
           0);
    assert(strcmp(r.items[1].path, "language.byte_order") == 0);
    assert(strcmp(r.items[2].path, "types.char.signed") == 0);
    assert(strcmp(r.items[3].path, "types.long_double.size") == 0);
    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(b);
}

static void test_info_and_unknown(void)
{
    cabi_json *a = base_profile();
    cabi_json *b = base_profile();
    cabi_diff_report r;
    char *error = NULL;

    cabi_json_object_set(obj(b, "target"), "architecture",
                         cabi_json_string("aarch64"));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 1 && r.info == 1 && r.breaking == 0);
    assert(strcmp(r.items[0].path, "target.architecture") == 0);
    free_report(&r);

    /* Generator metadata is never a difference. */
    cabi_json_object_set(obj(b, "generator"), "version",
                         cabi_json_string("999"));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 1 && r.info == 1);
    free_report(&r);

    /* Unknown facts default to the conservative portability level. */
    cabi_json_object_set(a, "future", cabi_json_int(1));
    cabi_json_object_set(b, "future", cabi_json_int(2));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 2 && r.portability == 1);
    assert(strcmp(r.items[0].path, "future") == 0);
    assert(r.items[0].impact == CABI_IMPACT_PORTABILITY);
    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(b);
}

static void test_missing_and_types(void)
{
    cabi_json *a = base_profile();
    cabi_json *b = base_profile();
    cabi_diff_report r;
    char *error = NULL;

    /* A value present on only one side is reported as missing. */
    cabi_json_object_set(obj(a, "environment"), "va_list_size",
                         cabi_json_int(32));
    cabi_json_object_set(obj(a, "language"), "future_only",
                         cabi_json_bool(1));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 2 && r.breaking == 2);
    assert(strcmp(r.items[0].path, "environment.va_list_size") == 0);
    assert(strcmp(r.items[0].baseline, "32") == 0);
    assert(strcmp(r.items[0].candidate, "24") == 0);
    assert(strstr(r.items[0].explanation, "va_list") != NULL);
    assert(strcmp(r.items[1].path, "language.future_only") == 0);
    assert(strcmp(r.items[1].baseline, "true") == 0);
    assert(strcmp(r.items[1].candidate, "(missing)") == 0);
    free_report(&r);

    /* A boolean and an integer with the same printed text are not equal. */
    cabi_json_object_set(obj(a, "language"), "flag", cabi_json_bool(1));
    cabi_json_object_set(obj(b, "language"), "flag", cabi_json_int(1));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    assert(r.len == 3);
    assert(r.items[0].impact == CABI_IMPACT_BREAKING);
    assert(strcmp(r.items[0].candidate, "24") == 0);
    assert(r.items[1].impact == CABI_IMPACT_BREAKING);
    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(b);
}

static void test_validation(void)
{
    cabi_json *p;
    cabi_json *a;
    cabi_json *b;
    cabi_diff_report r;
    char *error = NULL;

    p = base_profile();
    assert(cabi_profile_validate(p, &error));
    assert(error == NULL);
    cabi_json_object_set(p, "schema", cabi_json_string("other.v1"));
    assert(!cabi_profile_validate(p, &error));
    assert(error != NULL && strstr(error, "schema") != NULL);
    free(error);
    error = NULL;
    cabi_json_free(p);

    p = base_profile();
    {
        cabi_json *root = cabi_json_array();
        assert(!cabi_profile_validate(root, &error));
        assert(error != NULL);
        free(error);
        error = NULL;
        cabi_json_free(root);
    }
    /* Build a profile without the required 'layouts' object. */
    cabi_json_object_set(p, "layouts", cabi_json_int(3));
    assert(!cabi_profile_validate(p, &error));
    assert(error != NULL && strstr(error, "layouts") != NULL);
    free(error);
    error = NULL;

    a = base_profile();
    assert(!cabi_compare_profiles(a, p, 0, &r, &error));
    assert(error != NULL && strstr(error, "layouts") != NULL);
    assert(r.len == 0);
    free(error);
    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(p);

    a = base_profile();
    b = base_profile();
    assert(cabi_compare_profiles(a, b, 0, &r, &error));
    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(b);
}

static char *capture_compare_text(const cabi_diff_report *report,
                                  const cabi_json *baseline,
                                  const cabi_json *candidate)
{
    FILE *fp = tmpfile();
    long size;
    char *buf;

    assert(fp != NULL);
    cabi_compare_render_text(report, baseline, candidate, fp);
    assert(fflush(fp) == 0);
    assert(fseek(fp, 0L, SEEK_END) == 0);
    size = ftell(fp);
    assert(size >= 0);
    rewind(fp);
    buf = cabi_xmalloc((size_t)size + 1);
    assert(fread(buf, 1, (size_t)size, fp) == (size_t)size);
    buf[size] = '\0';
    assert(fclose(fp) == 0);
    return buf;
}

static void test_render(void)
{
    cabi_json *a = base_profile();
    cabi_json *b = base_profile();
    cabi_diff_report r;
    char *error = NULL;
    char *text;
    char *json;
    cabi_json *parsed;
    const cabi_json *summary;

    cabi_json_object_set(obj(obj(b, "types"), "char"), "signed",
                         cabi_json_bool(0));
    cabi_json_object_set(obj(b, "environment"), "page_size",
                         cabi_json_int(65536));
    assert(cabi_compare_profiles(a, b, 0, &r, &error));

    text = capture_compare_text(&r, a, b);
    assert(strstr(text, "baseline : x86_64 / Linux / GCC test") != NULL);
    assert(strstr(text, "candidate: x86_64 / Linux / GCC test") != NULL);
    assert(strstr(text, "[breaking] types.char.signed") != NULL);
    assert(strstr(text, "[portability] environment.page_size") != NULL);
    assert(strstr(text, "Summary: 1 breaking, 1 portability, 0 "
                        "informational (2 total)") != NULL);
    free(text);

    json = cabi_compare_render_json(&r, a, b, "breaking", 0);
    assert(strstr(json, "\"compatible\": false") != NULL);
    assert(strstr(json, "\"policy\": \"breaking\"") != NULL);
    parsed = cabi_json_parse(json, &error);
    assert(parsed != NULL);
    assert(error == NULL);
    summary = cabi_json_object_get(parsed, "summary");
    {
        int64_t n = -1;
        assert(cabi_json_get_int(cabi_json_object_get(summary, "breaking"), &n));
        assert(n == 1);
        assert(cabi_json_get_int(cabi_json_object_get(summary, "total"), &n));
        assert(n == 2);
    }
    cabi_json_free(parsed);
    free(json);

    free_report(&r);
    cabi_json_free(a);
    cabi_json_free(b);
}

int main(void)
{
    test_identical();
    test_portability_only();
    test_breaking_changes();
    test_info_and_unknown();
    test_missing_and_types();
    test_validation();
    test_render();
    puts("test_compare: ok");
    return 0;
}
