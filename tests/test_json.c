#include "json.h"
#include "util.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static cabi_json *parse_ok(const char *text)
{
    char *error = NULL;
    cabi_json *root = cabi_json_parse(text, &error);
    if (root == NULL)
        fprintf(stderr, "unexpected parse failure: %s\n", error);
    assert(root != NULL);
    assert(error == NULL);
    return root;
}

static void parse_fail(const char *text)
{
    char *error = NULL;
    cabi_json *root = cabi_json_parse(text, &error);
    assert(root == NULL);
    assert(error != NULL);
    assert(strstr(error, "line ") != NULL);
    free(error);
}

static void test_build_and_stringify(void)
{
    cabi_json *root = cabi_json_object();
    cabi_json *arr = cabi_json_array();
    cabi_json *nested = cabi_json_object();
    char *text;
    size_t len = 0;

    cabi_json_array_append(arr, cabi_json_int(1));
    cabi_json_array_append(arr, cabi_json_bool(1));
    cabi_json_array_append(arr, cabi_json_null());
    cabi_json_object_set(nested, "quote", cabi_json_string("a\"b\\c\n"));
    cabi_json_object_set(root, "schema", cabi_json_string("demo.v1"));
    cabi_json_object_set(root, "items", arr);
    cabi_json_object_set(root, "nested", nested);
    cabi_json_object_set(root, "negative", cabi_json_int(-42));

    text = cabi_json_stringify(root, 0, &len);
    assert(strlen(text) == len);
    assert(strcmp(text,
                  "{\"schema\":\"demo.v1\",\"items\":[1,true,null],"
                  "\"nested\":{\"quote\":\"a\\\"b\\\\c\\n\"},"
                  "\"negative\":-42}") == 0);
    free(text);

    text = cabi_json_stringify(root, 1, &len);
    assert(strstr(text, "\n  \"schema\": \"demo.v1\"") != NULL);
    assert(strstr(text, "\"items\": [\n    1,\n    true,\n    null\n  ]") !=
           NULL);
    free(text);

    /* Replacing an existing key must not duplicate it or leak the old node. */
    cabi_json_object_set(root, "negative", cabi_json_int(7));
    {
        const cabi_json *v = cabi_json_object_get(root, "negative");
        int64_t i = 0;
        assert(cabi_json_get_int(v, &i) && i == 7);
    }
    {
        size_t count = 0;
        cabi_leaf *leaves = cabi_json_flatten(root, &count);
        assert(count == 6);
        assert(strcmp(leaves[0].path, "items[0]") == 0);
        assert(strcmp(leaves[1].path, "items[1]") == 0);
        assert(strcmp(leaves[2].path, "items[2]") == 0);
        assert(strcmp(leaves[3].path, "negative") == 0);
        assert(strcmp(leaves[4].path, "nested.quote") == 0);
        assert(strcmp(leaves[5].path, "schema") == 0);
        cabi_leaf_list_free(leaves, count);
    }
    cabi_json_free(root);
}

static void test_parse(void)
{
    const char *src =
        "{\n"
        "  \"int\": -9223372036854775808,\n"
        "  \"max\": 9223372036854775807,\n"
        "  \"bools\": [true, false, null],\n"
        "  \"text\": \"tab\\t quote\\\" slash\\/ pair\\u00e9 "
        "emoji\\uD83D\\uDE00\",\n"
        "  \"a.b\": {\"c\": 3}\n"
        "}";
    cabi_json *root = parse_ok(src);
    cabi_json *reparsed;
    int b = 0;
    int64_t i = 0;
    char *error = NULL;
    char *text;
    size_t len = 0;
    const char *s;

    assert(cabi_json_get_int(cabi_json_path(root, "int"), &i));
    assert(i == (-9223372036854775807LL - 1));
    assert(cabi_json_get_int(cabi_json_path(root, "max"), &i));
    assert(i == 9223372036854775807LL);
    assert(cabi_json_get_bool(cabi_json_array_get(
                                  cabi_json_path(root, "bools"), 0), &b) &&
           b == 1);
    assert(cabi_json_get_bool(cabi_json_array_get(
                                  cabi_json_path(root, "bools"), 1), &b) &&
           b == 0);
    assert(cabi_json_get_type(cabi_json_array_get(
               cabi_json_path(root, "bools"), 2)) == CABI_JSON_NULL);
    s = cabi_json_get_string(cabi_json_path(root, "text"));
    assert(s != NULL);
    assert(strstr(s, "tab\t quote\" slash/ pair\xc3\xa9 emoji\xf0\x9f\x98\x80") !=
           NULL);
    assert(cabi_json_path(root, "a.b") == NULL); /* keys are not split */

    text = cabi_json_stringify(root, 1, &len);
    assert(len == strlen(text));
    reparsed = parse_ok(text);
    {
        char *text2 = cabi_json_stringify(reparsed, 1, NULL);
        assert(strcmp(text, text2) == 0);
        free(text2);
    }
    cabi_json_free(reparsed);
    free(text);

    /* Duplicate keys are rejected instead of silently winning. */
    error = NULL;
    assert(cabi_json_parse("{\"a\":1,\"a\":2}", &error) == NULL);
    assert(error != NULL);
    free(error);
    cabi_json_free(root);
}

static void test_parse_errors(void)
{
    parse_fail("");
    parse_fail("   ");
    parse_fail("{");
    parse_fail("{\"a\":1,}");
    parse_fail("[1,2,]");
    parse_fail("{\"a\" 1}");
    parse_fail("{\"a\":1} trailing");
    parse_fail("{\"a\":01}");
    parse_fail("{\"a\":1.5}");
    parse_fail("{\"a\":1e3}");
    parse_fail("{\"a\":9223372036854775808}");
    parse_fail("{\"a\":-9223372036854775809}");
    parse_fail("{\"a\":\"\\uD800\"}");
    parse_fail("{\"a\":\"\\uDC00\"}");
    parse_fail("{\"a\":\"\\uD800\\u0041\"}");
    parse_fail("{\"a\":\"\\x41\"}");
    parse_fail("{\"a\":\"line\nbreak\"}");
    parse_fail("{\"a\":\"unterminated}");
    parse_fail("{\"a\":\"\\u0000\"}");
    parse_fail("nul");
    parse_fail("True");
    /* 65 nested arrays exceed the documented depth limit. */
    {
        char deep[200];
        int i;
        for (i = 0; i < 65; i++)
            deep[i] = '[';
        deep[65] = '0';
        for (i = 0; i < 65; i++)
            deep[66 + i] = ']';
        deep[131] = '\0';
        parse_fail(deep);
    }
}

static void test_buffer(void)
{
    cabi_buf b;
    cabi_buf_init(&b);
    cabi_buf_puts(&b, "hello");
    cabi_buf_putc(&b, ' ');
    cabi_buf_printf(&b, "%s %d", "world", 42);
    assert(strcmp(b.data, "hello world 42") == 0);
    assert(b.len == strlen("hello world 42"));
    {
        char *s = cabi_buf_detach(&b);
        assert(strcmp(s, "hello world 42") == 0);
        free(s);
    }
    cabi_buf_free(&b);
}

int main(void)
{
    test_build_and_stringify();
    test_parse();
    test_parse_errors();
    test_buffer();
    puts("test_json: ok");
    return 0;
}
