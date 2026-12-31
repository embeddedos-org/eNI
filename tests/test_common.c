// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eni/safe_string.h" /* first: it must not need other headers */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/common.h"
#include "eni/safe_string.h"

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-40s ", #name); \
    } while (0)

#define PASS() \
    do { \
        tests_passed++; \
        printf("[PASS]\n"); \
    } while (0)

#define FAIL(msg) \
    do { \
        tests_failed++; \
        printf("[FAIL] %s\n", msg); \
    } while (0)

static void test_event_init(void)
{
    TEST(event_init);
    eni_event_t ev;
    eni_status_t st = eni_event_init(&ev, ENI_EVENT_INTENT, "test-source");
    if (st != ENI_OK) { FAIL("init returned error"); return; }
    if (ev.type != ENI_EVENT_INTENT) { FAIL("wrong type"); return; }
    if (strcmp(ev.source, "test-source") != 0) { FAIL("wrong source"); return; }
    if (ev.version != 1) { FAIL("wrong version"); return; }
    PASS();
}

static void test_event_set_intent(void)
{
    TEST(event_set_intent);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "test");
    eni_status_t st = eni_event_set_intent(&ev, "move_left", 0.95f);
    if (st != ENI_OK) { FAIL("set_intent returned error"); return; }
    if (strcmp(ev.payload.intent.name, "move_left") != 0) { FAIL("wrong intent name"); return; }
    if (ev.payload.intent.confidence < 0.94f || ev.payload.intent.confidence > 0.96f) { FAIL("wrong confidence"); return; }
    PASS();
}

static void test_event_add_feature(void)
{
    TEST(event_add_feature);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_FEATURES, "test");
    eni_status_t st = eni_event_add_feature(&ev, "attention", 0.72f);
    if (st != ENI_OK) { FAIL("add_feature returned error"); return; }
    if (ev.payload.features.count != 1) { FAIL("wrong count"); return; }
    if (strcmp(ev.payload.features.features[0].name, "attention") != 0) { FAIL("wrong feature name"); return; }
    PASS();
}

static void test_event_set_raw(void)
{
    TEST(event_set_raw);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "test");
    uint8_t data[] = {0xDE, 0xAD, 0xBE, 0xEF};
    eni_status_t st = eni_event_set_raw(&ev, data, sizeof(data));
    if (st != ENI_OK) { FAIL("set_raw returned error"); return; }
    if (ev.payload.raw.len != 4) { FAIL("wrong len"); return; }
    if (ev.payload.raw.data[0] != 0xDE) { FAIL("wrong data"); return; }
    PASS();
}

static void test_event_type_mismatch(void)
{
    TEST(event_type_mismatch);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_RAW, "test");
    eni_status_t st = eni_event_set_intent(&ev, "move", 0.5f);
    if (st != ENI_ERR_INVALID) { FAIL("should reject intent on raw event"); return; }
    PASS();
}

static void test_policy_allow_deny(void)
{
    TEST(policy_allow_deny);
    eni_policy_engine_t pol;
    eni_policy_init(&pol);
    eni_policy_add_rule(&pol, "ui.cursor.move", ENI_POLICY_ALLOW, ENI_ACTION_SAFE);
    eni_policy_add_rule(&pol, "system.shutdown", ENI_POLICY_DENY, ENI_ACTION_RESTRICTED);

    if (eni_policy_evaluate(&pol, "ui.cursor.move") != ENI_POLICY_ALLOW) { FAIL("should allow"); return; }
    if (eni_policy_evaluate(&pol, "system.shutdown") != ENI_POLICY_DENY) { FAIL("should deny"); return; }
    if (eni_policy_evaluate(&pol, "unknown.action") != ENI_POLICY_ALLOW) { FAIL("default should allow"); return; }

    eni_policy_set_default_deny(&pol, true);
    if (eni_policy_evaluate(&pol, "unknown.action") != ENI_POLICY_DENY) { FAIL("default_deny should deny"); return; }
    PASS();
}

static eni_status_t dummy_tool_exec(const eni_tool_call_t *call, eni_tool_result_t *result)
{
    (void)call;
    result->status = ENI_OK;
    const char *msg = "ok";
    memcpy(result->data, msg, 2);
    result->len = 2;
    return ENI_OK;
}

static void test_tool_registry(void)
{
    TEST(tool_registry);
    eni_tool_registry_t reg;
    eni_tool_registry_init(&reg);

    eni_tool_entry_t entry = { .name = "test.tool", .description = "A test tool", .exec = dummy_tool_exec };
    eni_status_t st = eni_tool_register(&reg, &entry);
    if (st != ENI_OK) { FAIL("register failed"); return; }

    eni_tool_entry_t *found = eni_tool_find(&reg, "test.tool");
    if (!found) { FAIL("find returned NULL"); return; }
    if (strcmp(found->name, "test.tool") != 0) { FAIL("wrong name"); return; }

    eni_tool_call_t call = {0};
    memcpy(call.tool, "test.tool", 9);
    eni_tool_result_t result;
    st = eni_tool_exec(&reg, &call, &result);
    if (st != ENI_OK) { FAIL("exec failed"); return; }
    PASS();
}

static void test_config_defaults(void)
{
    TEST(config_defaults);
    eni_config_t cfg;
    eni_config_load_defaults(&cfg, ENI_VARIANT_MIN);
    if (cfg.variant != ENI_VARIANT_MIN) { FAIL("wrong variant"); return; }
    if (cfg.mode != ENI_MODE_INTENT) { FAIL("wrong mode"); return; }
    if (cfg.provider_count != 1) { FAIL("wrong provider count"); return; }

    eni_config_load_defaults(&cfg, ENI_VARIANT_FRAMEWORK);
    if (cfg.variant != ENI_VARIANT_FRAMEWORK) { FAIL("wrong variant"); return; }
    if (cfg.mode != ENI_MODE_FEATURES_INTENT) { FAIL("wrong mode"); return; }
    PASS();
}

static void test_status_strings(void)
{
    TEST(status_strings);
    if (strcmp(eni_status_str(ENI_OK), "OK") != 0) { FAIL("ENI_OK"); return; }
    if (strcmp(eni_status_str(ENI_ERR_POLICY_DENIED), "ERR_POLICY_DENIED") != 0) { FAIL("POLICY_DENIED"); return; }
    if (strcmp(eni_status_str(ENI_ERR_OVERFLOW), "ERR_OVERFLOW") != 0) { FAIL("OVERFLOW"); return; }
    PASS();
}

static void test_safe_snprintf(void)
{
    TEST(safe_snprintf);
    char buf[8];
    int n = eni_snprintf(buf, sizeof(buf), "%s-%d", "ch", 42);
    if (n != 5 || strcmp(buf, "ch-42") != 0) { FAIL("wrong text or length"); return; }
    n = eni_snprintf(buf, sizeof(buf), "%s", "0123456789");
    if (n != 10 || strcmp(buf, "0123456") != 0) { FAIL("truncation not reported"); return; }
}

/* ---------- safe_string.h ---------- */

/* Fill a buffer with a canary byte so writes past the given size show. */
#define CANARY ((char)0x5A)

static int canary_intact(const char *buf, size_t from, size_t to)
{
    for (size_t i = from; i < to; i++)
        if (buf[i] != CANARY) return 0;
    return 1;
}

/* eni_strlcpy: fits, exact fit, one too long, much too long. Always
   NUL-terminated, never writes past dest_size, returns strlen(src). */
static void test_strlcpy_truncation(void)
{
    TEST(strlcpy_truncation);
    char buf[16];

    memset(buf, CANARY, sizeof(buf));
    if (eni_strlcpy(buf, "abc", 8) != 3 || strcmp(buf, "abc") != 0) { FAIL("short copy"); return; }
    if (!canary_intact(buf, 4, sizeof(buf)))                         { FAIL("short copy wrote past NUL"); return; }

    memset(buf, CANARY, sizeof(buf));
    if (eni_strlcpy(buf, "1234567", 8) != 7 || strcmp(buf, "1234567") != 0) { FAIL("exact fit"); return; }
    if (!canary_intact(buf, 8, sizeof(buf)))                                 { FAIL("exact fit overran"); return; }

    memset(buf, CANARY, sizeof(buf));
    if (eni_strlcpy(buf, "12345678", 8) != 8 || strcmp(buf, "1234567") != 0) { FAIL("one too long"); return; }
    if (!canary_intact(buf, 8, sizeof(buf)))                                  { FAIL("one too long overran"); return; }

    memset(buf, CANARY, sizeof(buf));
    if (eni_strlcpy(buf, "abcdefghijklmnopqrstuvwxyz", 8) != 26 || strcmp(buf, "abcdefg") != 0) { FAIL("long source"); return; }
    if (!canary_intact(buf, 8, sizeof(buf)))                                                     { FAIL("long source overran"); return; }
    PASS();
}

/* eni_strlcpy edge sizes: size 1 gives "", size 0 writes nothing, an empty
   source gives "". */
static void test_strlcpy_edge_sizes(void)
{
    TEST(strlcpy_edge_sizes);
    char buf[8];

    memset(buf, CANARY, sizeof(buf));
    if (eni_strlcpy(buf, "abc", 1) != 3 || buf[0] != '\0') { FAIL("size 1"); return; }
    if (!canary_intact(buf, 1, sizeof(buf)))              { FAIL("size 1 overran"); return; }

    memset(buf, CANARY, sizeof(buf));
    if (eni_strlcpy(buf, "abc", 0) != 3)      { FAIL("size 0 return"); return; }
    if (!canary_intact(buf, 0, sizeof(buf)))  { FAIL("size 0 wrote to dest"); return; }

    memset(buf, CANARY, sizeof(buf));
    if (eni_strlcpy(buf, "", sizeof(buf)) != 0 || buf[0] != '\0') { FAIL("empty source"); return; }
    if (!canary_intact(buf, 1, sizeof(buf)))                      { FAIL("empty source overran"); return; }
    PASS();
}

/* eni_strlcat: append, exact fill, truncation, already full. Returns the
   length it tried to create. */
static void test_strlcat_truncation(void)
{
    TEST(strlcat_truncation);
    char buf[16];

    memset(buf, CANARY, sizeof(buf));
    eni_strlcpy(buf, "ab", 8);
    if (eni_strlcat(buf, "cd", 8) != 4 || strcmp(buf, "abcd") != 0) { FAIL("append"); return; }
    if (!canary_intact(buf, 8, sizeof(buf)))                         { FAIL("append overran"); return; }

    if (eni_strlcat(buf, "efg", 8) != 7 || strcmp(buf, "abcdefg") != 0) { FAIL("exact fill"); return; }
    if (!canary_intact(buf, 8, sizeof(buf)))                             { FAIL("exact fill overran"); return; }

    /* Full (strlen == size - 1): nothing fits, return still counts src. */
    if (eni_strlcat(buf, "xyz", 8) != 10 || strcmp(buf, "abcdefg") != 0) { FAIL("append to full"); return; }
    if (!canary_intact(buf, 8, sizeof(buf)))                              { FAIL("append to full overran"); return; }

    memset(buf, CANARY, sizeof(buf));
    eni_strlcpy(buf, "abc", 8);
    if (eni_strlcat(buf, "defghij", 8) != 10 || strcmp(buf, "abcdefg") != 0) { FAIL("truncated append"); return; }
    if (!canary_intact(buf, 8, sizeof(buf)))                                  { FAIL("truncated append overran"); return; }

    /* Empty source leaves dest alone. */
    if (eni_strlcat(buf, "", 8) != 7 || strcmp(buf, "abcdefg") != 0) { FAIL("empty source"); return; }
    PASS();
}

/* eni_strlcat when dest has no NUL within dest_size (or dest_size is 0):
   dest is left untouched and the return is dest_size + strlen(src), as
   BSD strlcat does. */
static void test_strlcat_unterminated_dest(void)
{
    TEST(strlcat_unterminated_dest);
    char buf[16];
    memset(buf, CANARY, sizeof(buf));
    memcpy(buf, "abcdefgh", 9);      /* NUL at index 8 */

    if (eni_strlcat(buf, "xyz", 4) != 4 + 3)    { FAIL("return for short size"); return; }
    if (strcmp(buf, "abcdefgh") != 0)           { FAIL("dest changed"); return; }
    if (!canary_intact(buf, 9, sizeof(buf)))    { FAIL("wrote past dest"); return; }

    if (eni_strlcat(buf, "xyz", 8) != 8 + 3)    { FAIL("return when strlen == size"); return; }
    if (strcmp(buf, "abcdefgh") != 0)           { FAIL("dest changed at strlen == size"); return; }

    char empty[4] = { '\0', CANARY, CANARY, CANARY };
    if (eni_strlcat(empty, "xyz", 0) != 3)      { FAIL("return for size 0"); return; }
    if (empty[0] != '\0' || !canary_intact(empty, 1, sizeof(empty))) { FAIL("size 0 wrote to dest"); return; }
    PASS();
}

/* eni_secure_zero clears exactly size bytes; size 0 clears nothing. */
static void test_secure_zero(void)
{
    TEST(secure_zero);
    char buf[8];
    memset(buf, CANARY, sizeof(buf));
    eni_secure_zero(buf + 1, 5);
    if (buf[0] != CANARY)                    { FAIL("byte before cleared"); return; }
    for (int i = 1; i < 6; i++) if (buf[i] != 0) { FAIL("byte not cleared"); return; }
    if (!canary_intact(buf, 6, sizeof(buf))) { FAIL("byte after cleared"); return; }

    memset(buf, CANARY, sizeof(buf));
    eni_secure_zero(buf, 0);
    if (!canary_intact(buf, 0, sizeof(buf))) { FAIL("size 0 cleared bytes"); return; }
    PASS();
}

/* eni_memcpy_s copies up to dest_size bytes and refuses more, or NULL
   pointers, without touching dest. */
static void test_memcpy_s(void)
{
    TEST(memcpy_s);
    char dst[8];
    const char src[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    memset(dst, CANARY, sizeof(dst));
    if (eni_memcpy_s(dst, sizeof(dst), src, 8) != 0 || memcmp(dst, src, 8) != 0) { FAIL("full copy"); return; }

    memset(dst, CANARY, sizeof(dst));
    if (eni_memcpy_s(dst, 4, src, 3) != 0 || memcmp(dst, src, 3) != 0) { FAIL("partial copy"); return; }
    if (!canary_intact(dst, 3, sizeof(dst)))                            { FAIL("partial copy overran"); return; }

    memset(dst, CANARY, sizeof(dst));
    if (eni_memcpy_s(dst, 4, src, 5) != -1)   { FAIL("count > size accepted"); return; }
    if (!canary_intact(dst, 0, sizeof(dst)))  { FAIL("refused copy wrote"); return; }

    if (eni_memcpy_s(NULL, 4, src, 2) != -1)  { FAIL("NULL dest accepted"); return; }
    if (eni_memcpy_s(dst, 4, NULL, 2) != -1)  { FAIL("NULL src accepted"); return; }
    if (!canary_intact(dst, 0, sizeof(dst)))  { FAIL("NULL src wrote"); return; }

    if (eni_memcpy_s(dst, 0, src, 0) != 0)    { FAIL("zero-length copy refused"); return; }
    if (!canary_intact(dst, 0, sizeof(dst)))  { FAIL("zero-length copy wrote"); return; }
    PASS();
}

/* eni_memset_s fills up to dest_size bytes and refuses more, or NULL. */
static void test_memset_s(void)
{
    TEST(memset_s);
    char dst[8];

    memset(dst, CANARY, sizeof(dst));
    if (eni_memset_s(dst, 4, 0x11, 4) != 0) { FAIL("fill to size"); return; }
    for (int i = 0; i < 4; i++) if (dst[i] != 0x11) { FAIL("byte not filled"); return; }
    if (!canary_intact(dst, 4, sizeof(dst))) { FAIL("fill overran"); return; }

    memset(dst, CANARY, sizeof(dst));
    if (eni_memset_s(dst, 4, 0x11, 5) != -1) { FAIL("count > size accepted"); return; }
    if (!canary_intact(dst, 0, sizeof(dst))) { FAIL("refused fill wrote"); return; }

    if (eni_memset_s(NULL, 4, 0x11, 1) != -1) { FAIL("NULL dest accepted"); return; }
    if (eni_memset_s(dst, 0, 0x11, 0) != 0)   { FAIL("zero-length fill refused"); return; }
    if (!canary_intact(dst, 0, sizeof(dst)))  { FAIL("zero-length fill wrote"); return; }
    PASS();
}

static void test_ptr_valid(void)
{
    TEST(ptr_valid);
    int x = 0;
    if (eni_ptr_valid(NULL) != 0) { FAIL("NULL valid"); return; }
    if (eni_ptr_valid(&x) != 1)   { FAIL("pointer invalid"); return; }
    PASS();
}

/* Integration: an over-long event source copied with eni_strlcpy into a
   field-sized buffer is cut and reported, the way callers are meant to
   check for truncation. */
static void test_strlcpy_into_struct_field(void)
{
    TEST(strlcpy_into_struct_field);
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "x");
    char longsrc[sizeof(ev.source) + 10];
    memset(longsrc, 's', sizeof(longsrc) - 1);
    longsrc[sizeof(longsrc) - 1] = '\0';
    size_t n = eni_strlcpy(ev.source, longsrc, sizeof(ev.source));
    if (n < sizeof(ev.source))                       { FAIL("truncation not reported"); return; }
    if (strlen(ev.source) != sizeof(ev.source) - 1)  { FAIL("field not filled to size - 1"); return; }
    PASS();
}

int main(void)
{
    printf("=== ENI Unit Tests ===\n\n");

    test_event_init();
    test_event_set_intent();
    test_event_add_feature();
    test_event_set_raw();
    test_event_type_mismatch();
    test_policy_allow_deny();
    test_tool_registry();
    test_config_defaults();
    test_status_strings();
    test_strlcpy_truncation();
    test_strlcpy_edge_sizes();
    test_strlcat_truncation();
    test_strlcat_unterminated_dest();
    test_secure_zero();
    test_memcpy_s();
    test_memset_s();
    test_ptr_valid();
    test_strlcpy_into_struct_field();
    test_safe_snprintf();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
