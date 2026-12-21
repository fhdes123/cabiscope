#ifndef CABISCOPE_COMPARE_H
#define CABISCOPE_COMPARE_H

#include "json.h"

#include <stdio.h>

typedef enum {
    CABI_IMPACT_INFO = 0,
    CABI_IMPACT_PORTABILITY = 1,
    CABI_IMPACT_BREAKING = 2
} cabi_impact;

typedef struct {
    char *path;
    char *baseline;
    char *candidate;
    cabi_impact impact;
    const char *explanation;
} cabi_diff;

typedef struct {
    cabi_diff *items;
    size_t len;
    size_t breaking;
    size_t portability;
    size_t info;
} cabi_diff_report;

const char *cabi_impact_name(cabi_impact impact);

int cabi_compare_profiles(const cabi_json *baseline, const cabi_json *candidate,
                          int ignore_environment, cabi_diff_report *report,
                          char **error);
void cabi_diff_report_free(cabi_diff_report *report);

void cabi_compare_render_text(const cabi_diff_report *report,
                              const cabi_json *baseline,
                              const cabi_json *candidate, FILE *out);
char *cabi_compare_render_json(const cabi_diff_report *report,
                               const cabi_json *baseline,
                               const cabi_json *candidate,
                               const char *policy, int compatible);

int cabi_profile_validate(const cabi_json *profile, char **error);

#endif /* CABISCOPE_COMPARE_H */
