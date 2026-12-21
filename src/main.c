#include "cabiscope.h"
#include "compare.h"
#include "emit.h"
#include "json.h"
#include "matrix.h"
#include "probe.h"
#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *usage_text =
    "Usage:\n"
    "  cabiscope probe [--compact] [-o FILE]\n"
    "  cabiscope compare [--format text|json] [--fail-on LEVEL]\n"
    "                    [--ignore-environment] BASELINE CANDIDATE\n"
    "  cabiscope emit PROFILE\n"
    "  cabiscope matrix [--format markdown|csv] PROFILE...\n"
    "  cabiscope version\n"
    "  cabiscope help\n"
    "\n"
    "LEVEL is one of: breaking (default), portability, info, none.\n"
    "A FILE of '-' means standard input or output.\n";

static void print_usage(FILE *out)
{
    fputs(usage_text, out);
}

static cabi_json *load_profile(const char *path, char **error)
{
    char *text;
    char *read_error = NULL;
    cabi_json *root;
    char *parse_error = NULL;

    text = cabi_read_file(path, NULL, &read_error);
    if (text == NULL) {
        *error = read_error;
        return NULL;
    }
    root = cabi_json_parse(text, &parse_error);
    free(text);
    if (root == NULL) {
        size_t n = strlen(path) + strlen(parse_error != NULL ? parse_error : "") +
                   32;
        *error = cabi_xmalloc(n);
        snprintf(*error, n, "%s: %s", path,
                 parse_error != NULL ? parse_error : "invalid JSON");
        free(parse_error);
        return NULL;
    }
    if (!cabi_profile_validate(root, error)) {
        char *inner = *error;
        size_t n = strlen(path) + (inner != NULL ? strlen(inner) : 0) + 32;
        *error = cabi_xmalloc(n);
        snprintf(*error, n, "%s: %s", path,
                 inner != NULL ? inner : "invalid profile");
        free(inner);
        cabi_json_free(root);
        return NULL;
    }
    return root;
}

static int cmd_probe(int argc, char **argv)
{
    int compact = 0;
    const char *output = "-";
    int i;
    size_t len = 0;
    char *json;
    cabi_json *profile;

    for (i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--compact") == 0) {
            compact = 1;
        } else if (strcmp(argv[i], "-o") == 0 ||
                   strcmp(argv[i], "--output") == 0) {
            if (++i >= argc) {
                fputs("cabiscope: missing value for --output\n", stderr);
                return 2;
            }
            output = argv[i];
        } else if (strncmp(argv[i], "--output=", 9) == 0) {
            output = argv[i] + 9;
        } else if (strcmp(argv[i], "--") == 0) {
            if (i + 1 < argc) {
                fputs("cabiscope: probe takes no positional arguments\n",
                      stderr);
                return 2;
            }
        } else {
            fprintf(stderr, "cabiscope: unknown probe argument '%s'\n", argv[i]);
            return 2;
        }
    }
    profile = cabi_collect_profile();
    json = cabi_json_stringify(profile, !compact, &len);
    cabi_json_free(profile);
    {
        char *with_newline = cabi_xmalloc(len + 2);
        int failed;
        memcpy(with_newline, json, len);
        with_newline[len] = '\n';
        failed = cabi_write_file(output, with_newline, len + 1) != 0;
        free(with_newline);
        free(json);
        if (failed) {
            fprintf(stderr, "cabiscope: cannot write '%s': %s\n", output,
                    strerror(errno));
            return 2;
        }
    }
    return 0;
}

static int parse_fail_policy(const char *s)
{
    if (strcmp(s, "none") == 0)
        return 0;
    if (strcmp(s, "info") == 0)
        return 1;
    if (strcmp(s, "portability") == 0)
        return 2;
    if (strcmp(s, "breaking") == 0)
        return 3;
    return -1;
}

static int policy_fails(int policy, const cabi_diff_report *r)
{
    switch (policy) {
    case 0:
        return 0;
    case 1:
        return r->len > 0;
    case 2:
        return r->breaking + r->portability > 0;
    case 3:
        return r->breaking > 0;
    default:
        return 1;
    }
}

static int cmd_compare(int argc, char **argv)
{
    const char *format = "text";
    const char *policy_name = "breaking";
    int policy = 3;
    int ignore_environment = 0;
    int end_options = 0;
    const char *paths[2] = {NULL, NULL};
    int npaths = 0;
    int i;
    cabi_json *baseline = NULL;
    cabi_json *candidate = NULL;
    cabi_diff_report report;
    char *error = NULL;
    int fails;

    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (!end_options && strcmp(a, "--") == 0) {
            end_options = 1;
        } else if (!end_options && strcmp(a, "--format") == 0) {
            if (++i >= argc) {
                fputs("cabiscope: missing value for --format\n", stderr);
                return 2;
            }
            format = argv[i];
        } else if (!end_options && strncmp(a, "--format=", 9) == 0) {
            format = a + 9;
        } else if (!end_options && strcmp(a, "--fail-on") == 0) {
            if (++i >= argc) {
                fputs("cabiscope: missing value for --fail-on\n", stderr);
                return 2;
            }
            policy_name = argv[i];
            policy = parse_fail_policy(policy_name);
            if (policy < 0) {
                fprintf(stderr, "cabiscope: invalid --fail-on value '%s'\n",
                        policy_name);
                return 2;
            }
        } else if (!end_options && strncmp(a, "--fail-on=", 10) == 0) {
            policy_name = a + 10;
            policy = parse_fail_policy(policy_name);
            if (policy < 0) {
                fprintf(stderr, "cabiscope: invalid --fail-on value '%s'\n",
                        policy_name);
                return 2;
            }
        } else if (!end_options && strcmp(a, "--ignore-environment") == 0) {
            ignore_environment = 1;
        } else if (!end_options && a[0] == '-' && a[1] != '\0') {
            fprintf(stderr, "cabiscope: unknown compare option '%s'\n", a);
            return 2;
        } else {
            if (npaths >= 2) {
                fputs("cabiscope: compare takes exactly two profiles\n", stderr);
                return 2;
            }
            paths[npaths++] = a;
        }
    }
    if (npaths != 2) {
        fputs("cabiscope: compare requires BASELINE and CANDIDATE\n", stderr);
        return 2;
    }
    if (strcmp(format, "text") != 0 && strcmp(format, "json") != 0) {
        fprintf(stderr, "cabiscope: invalid compare format '%s'\n", format);
        return 2;
    }
    baseline = load_profile(paths[0], &error);
    if (baseline == NULL) {
        fprintf(stderr, "cabiscope: %s\n", error);
        free(error);
        return 2;
    }
    candidate = load_profile(paths[1], &error);
    if (candidate == NULL) {
        fprintf(stderr, "cabiscope: %s\n", error);
        free(error);
        cabi_json_free(baseline);
        return 2;
    }
    if (!cabi_compare_profiles(baseline, candidate, ignore_environment, &report,
                               &error)) {
        fprintf(stderr, "cabiscope: %s\n",
                error != NULL ? error : "comparison failed");
        free(error);
        cabi_json_free(baseline);
        cabi_json_free(candidate);
        return 2;
    }
    fails = policy_fails(policy, &report);
    if (strcmp(format, "json") == 0) {
        char *json =
            cabi_compare_render_json(&report, baseline, candidate, policy_name,
                                     !fails);
        fputs(json, stdout);
        fputc('\n', stdout);
        free(json);
    } else {
        puts("CABI Lens ABI comparison");
        cabi_compare_render_text(&report, baseline, candidate, stdout);
        if (fails)
            printf("\nVerdict: INCOMPATIBLE (fails on %s differences)\n",
                   policy_name);
        else
            printf("\nVerdict: COMPATIBLE (fails on %s differences)\n",
                   policy_name);
    }
    cabi_diff_report_free(&report);
    cabi_json_free(baseline);
    cabi_json_free(candidate);
    return fails ? 1 : 0;
}

static int cmd_emit(int argc, char **argv)
{
    cabi_json *profile;
    cabi_buf out;
    char *error = NULL;

    if (argc != 1) {
        fputs("cabiscope: emit requires exactly one profile\n", stderr);
        return 2;
    }
    profile = load_profile(argv[0], &error);
    if (profile == NULL) {
        fprintf(stderr, "cabiscope: %s\n", error);
        free(error);
        return 2;
    }
    cabi_buf_init(&out);
    if (!cabi_emit_header(profile, &out, &error)) {
        fprintf(stderr, "cabiscope: %s\n",
                error != NULL ? error : "cannot generate header");
        free(error);
        cabi_buf_free(&out);
        cabi_json_free(profile);
        return 2;
    }
    if (cabi_write_file("-", out.data, out.len) != 0) {
        fprintf(stderr, "cabiscope: cannot write output: %s\n",
                strerror(errno));
        cabi_buf_free(&out);
        cabi_json_free(profile);
        return 2;
    }
    cabi_buf_free(&out);
    cabi_json_free(profile);
    return 0;
}

static const char *path_label(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash != NULL && slash[1] != '\0' ? slash + 1 : path;
}

static int cmd_matrix(int argc, char **argv)
{
    const char *format = "markdown";
    int end_options = 0;
    const char **paths;
    int npaths = 0;
    int i;
    cabi_matrix_input *inputs;
    cabi_json **profiles;
    cabi_buf out;
    char *error = NULL;
    int ok = 1;

    paths = cabi_xcalloc((size_t)(argc > 0 ? argc : 1), sizeof(*paths));
    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (!end_options && strcmp(a, "--") == 0) {
            end_options = 1;
        } else if (!end_options && strcmp(a, "--format") == 0) {
            if (++i >= argc) {
                fputs("cabiscope: missing value for --format\n", stderr);
                free(paths);
                return 2;
            }
            format = argv[i];
        } else if (!end_options && strncmp(a, "--format=", 9) == 0) {
            format = a + 9;
        } else if (!end_options && a[0] == '-' && a[1] != '\0') {
            fprintf(stderr, "cabiscope: unknown matrix option '%s'\n", a);
            free(paths);
            return 2;
        } else {
            paths[npaths++] = a;
        }
    }
    if (npaths == 0) {
        fputs("cabiscope: matrix requires at least one profile\n", stderr);
        free(paths);
        return 2;
    }
    inputs = cabi_xcalloc((size_t)npaths, sizeof(*inputs));
    profiles = cabi_xcalloc((size_t)npaths, sizeof(*profiles));
    for (i = 0; i < npaths; i++) {
        profiles[i] = load_profile(paths[i], &error);
        if (profiles[i] == NULL) {
            fprintf(stderr, "cabiscope: %s\n", error);
            free(error);
            error = NULL;
            ok = 0;
            break;
        }
        inputs[i].label = path_label(paths[i]);
        inputs[i].profile = profiles[i];
    }
    if (ok) {
        cabi_buf_init(&out);
        ok = cabi_render_matrix(inputs, (size_t)npaths, format, &out, &error);
        if (!ok) {
            fprintf(stderr, "cabiscope: %s\n", error);
            free(error);
        } else if (cabi_write_file("-", out.data, out.len) != 0) {
            fprintf(stderr, "cabiscope: cannot write output: %s\n",
                    strerror(errno));
            ok = 0;
        }
        cabi_buf_free(&out);
    }
    for (i = 0; i < npaths; i++)
        cabi_json_free(profiles[i]);
    free(profiles);
    free(inputs);
    free(paths);
    return ok ? 0 : 2;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        print_usage(stderr);
        return 2;
    }
    if (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "--help") == 0 ||
        strcmp(argv[1], "-h") == 0) {
        print_usage(stdout);
        return 0;
    }
    if (strcmp(argv[1], "version") == 0 || strcmp(argv[1], "--version") == 0) {
        printf("cabiscope %s (schema %s)\n", CABISCOPE_VERSION,
               CABISCOPE_PROFILE_SCHEMA);
        return 0;
    }
    if (strcmp(argv[1], "probe") == 0)
        return cmd_probe(argc - 2, argv + 2);
    if (strcmp(argv[1], "compare") == 0)
        return cmd_compare(argc - 2, argv + 2);
    if (strcmp(argv[1], "emit") == 0)
        return cmd_emit(argc - 2, argv + 2);
    if (strcmp(argv[1], "matrix") == 0)
        return cmd_matrix(argc - 2, argv + 2);
    fprintf(stderr, "cabiscope: unknown command '%s'\n\n", argv[1]);
    print_usage(stderr);
    return 2;
}
