// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_annotation.c
 * @brief Unit tests for the annotation list (markers, epochs, tags,
 *        removal, sorting, range queries and merging).
 */

#include <stdio.h>
#include <string.h>
#include "eni/annotation.h"

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-45s ", #name); \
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

#define CHECK(cond, msg) \
    do { if (!(cond)) { FAIL(msg); return; } } while (0)

/* An annotation list is several MiB: keep the fixtures off the stack. */
static eni_annotation_list_t g_list;
static eni_annotation_list_t g_other;

static void test_init_state(void)
{
    TEST(init_state);
    memset(&g_list, 0xAB, sizeof(g_list));
    eni_annotation_list_init(&g_list);
    CHECK(g_list.count == 0, "count not zero after init");
    CHECK(g_list.next_id == 1, "first id is not 1");
    eni_annotation_list_init(NULL); /* must not crash */
    PASS();
}

static void test_add_marker_and_epoch(void)
{
    TEST(add_marker_and_epoch);
    eni_annotation_list_init(&g_list);
    CHECK(eni_annotation_add_marker(&g_list, 1.5, "stim") == ENI_OK, "add_marker failed");
    CHECK(eni_annotation_add_epoch(&g_list, 2.0, 0.5, "trial") == ENI_OK, "add_epoch failed");
    CHECK(g_list.count == 2, "count != 2");

    const eni_annotation_t *m = &g_list.entries[0];
    CHECK(m->type == ENI_ANNOT_MARKER, "marker type");
    CHECK(m->onset == 1.5 && m->duration == 0.0, "marker onset/duration");
    CHECK(strcmp(m->text, "stim") == 0, "marker text");
    CHECK(m->id == 1 && m->tag_count == 0, "marker id/tag_count");

    const eni_annotation_t *e = &g_list.entries[1];
    CHECK(e->type == ENI_ANNOT_EPOCH, "epoch type");
    CHECK(e->onset == 2.0 && e->duration == 0.5, "epoch onset/duration");
    CHECK(strcmp(e->text, "trial") == 0, "epoch text");
    CHECK(e->id == 2, "epoch id");
    PASS();
}

static void test_add_invalid_args(void)
{
    TEST(add_invalid_args);
    eni_annotation_list_init(&g_list);
    CHECK(eni_annotation_add_marker(NULL, 0.0, "x") == ENI_ERR_INVALID, "marker NULL list");
    CHECK(eni_annotation_add_marker(&g_list, 0.0, NULL) == ENI_ERR_INVALID, "marker NULL text");
    CHECK(eni_annotation_add_epoch(NULL, 0.0, 1.0, "x") == ENI_ERR_INVALID, "epoch NULL list");
    CHECK(eni_annotation_add_epoch(&g_list, 0.0, 1.0, NULL) == ENI_ERR_INVALID, "epoch NULL text");
    CHECK(eni_annotation_add_epoch(&g_list, 0.0, -0.001, "neg") == ENI_ERR_INVALID,
          "negative duration accepted");
    CHECK(g_list.count == 0, "rejected adds changed count");
    CHECK(g_list.next_id == 1, "rejected adds consumed an id");
    /* Zero duration is a valid (degenerate) epoch. */
    CHECK(eni_annotation_add_epoch(&g_list, 0.0, 0.0, "zero") == ENI_OK, "zero duration rejected");
    /* Empty text is allowed. */
    CHECK(eni_annotation_add_marker(&g_list, 0.0, "") == ENI_OK, "empty text rejected");
    CHECK(g_list.entries[1].text[0] == '\0', "empty text not empty");
    PASS();
}

static void test_text_truncated(void)
{
    TEST(text_truncated_and_terminated);
    char longtext[ENI_ANNOT_MAX_TEXT * 2];
    memset(longtext, 'a', sizeof(longtext) - 1);
    longtext[sizeof(longtext) - 1] = '\0';

    eni_annotation_list_init(&g_list);
    CHECK(eni_annotation_add_marker(&g_list, 0.0, longtext) == ENI_OK, "add long marker");
    CHECK(eni_annotation_add_epoch(&g_list, 0.0, 1.0, longtext) == ENI_OK, "add long epoch");
    CHECK(strlen(g_list.entries[0].text) == ENI_ANNOT_MAX_TEXT - 1, "marker text not truncated");
    CHECK(strlen(g_list.entries[1].text) == ENI_ANNOT_MAX_TEXT - 1, "epoch text not truncated");
    PASS();
}

static void test_capacity_overflow(void)
{
    TEST(capacity_overflow);
    eni_annotation_list_init(&g_list);
    for (int i = 0; i < ENI_ANNOT_MAX; i++) {
        eni_status_t st = (i % 2) ? eni_annotation_add_marker(&g_list, (double)i, "m")
                                  : eni_annotation_add_epoch(&g_list, (double)i, 1.0, "e");
        CHECK(st == ENI_OK, "add before capacity failed");
    }
    CHECK(g_list.count == ENI_ANNOT_MAX, "count != max");
    CHECK(eni_annotation_add_marker(&g_list, 0.0, "x") == ENI_ERR_OVERFLOW, "marker past max");
    CHECK(eni_annotation_add_epoch(&g_list, 0.0, 1.0, "x") == ENI_ERR_OVERFLOW, "epoch past max");
    CHECK(g_list.count == ENI_ANNOT_MAX, "count changed after overflow");
    PASS();
}

static void test_tags(void)
{
    TEST(tags);
    eni_annotation_list_init(&g_list);
    CHECK(eni_annotation_add_marker(&g_list, 0.0, "a") == ENI_OK, "add a");
    CHECK(eni_annotation_add_marker(&g_list, 1.0, "b") == ENI_OK, "add b");
    uint32_t id_b = g_list.entries[1].id;

    CHECK(eni_annotation_add_tag(&g_list, id_b, "artifact") == ENI_OK, "tag b");
    CHECK(g_list.entries[1].tag_count == 1, "b tag_count");
    CHECK(strcmp(g_list.entries[1].tags[0], "artifact") == 0, "b tag text");
    CHECK(g_list.entries[0].tag_count == 0, "tag went to the wrong entry");

    char longtag[64];
    memset(longtag, 't', sizeof(longtag) - 1);
    longtag[sizeof(longtag) - 1] = '\0';
    CHECK(eni_annotation_add_tag(&g_list, id_b, longtag) == ENI_OK, "long tag");
    CHECK(strlen(g_list.entries[1].tags[1]) == 31, "long tag not truncated to 31");

    for (int i = 2; i < ENI_ANNOT_MAX_TAGS; i++)
        CHECK(eni_annotation_add_tag(&g_list, id_b, "x") == ENI_OK, "fill tags");
    CHECK(g_list.entries[1].tag_count == ENI_ANNOT_MAX_TAGS, "tag_count != max");
    CHECK(eni_annotation_add_tag(&g_list, id_b, "over") == ENI_ERR_OVERFLOW, "tag past max");
    CHECK(g_list.entries[1].tag_count == ENI_ANNOT_MAX_TAGS, "tag_count changed on overflow");

    CHECK(eni_annotation_add_tag(&g_list, 999, "x") == ENI_ERR_NOT_FOUND, "unknown id");
    CHECK(eni_annotation_add_tag(NULL, id_b, "x") == ENI_ERR_INVALID, "NULL list");
    CHECK(eni_annotation_add_tag(&g_list, id_b, NULL) == ENI_ERR_INVALID, "NULL tag");
    PASS();
}

static void test_remove(void)
{
    TEST(remove_preserves_order_and_ids);
    eni_annotation_list_init(&g_list);
    CHECK(eni_annotation_add_marker(&g_list, 0.0, "a") == ENI_OK, "add a");
    CHECK(eni_annotation_add_marker(&g_list, 1.0, "b") == ENI_OK, "add b");
    CHECK(eni_annotation_add_marker(&g_list, 2.0, "c") == ENI_OK, "add c");

    CHECK(eni_annotation_remove(&g_list, 2) == ENI_OK, "remove middle");
    CHECK(g_list.count == 2, "count after remove");
    CHECK(strcmp(g_list.entries[0].text, "a") == 0, "entry 0 after remove");
    CHECK(strcmp(g_list.entries[1].text, "c") == 0, "entry 1 after remove");
    CHECK(g_list.entries[1].id == 3, "id of shifted entry changed");

    CHECK(eni_annotation_remove(&g_list, 2) == ENI_ERR_NOT_FOUND, "double remove");
    CHECK(eni_annotation_remove(&g_list, 3) == ENI_OK, "remove last");
    CHECK(g_list.count == 1 && g_list.entries[0].id == 1, "state after removing last");

    /* Ids are not reused after removal. */
    CHECK(eni_annotation_add_marker(&g_list, 3.0, "d") == ENI_OK, "add d");
    CHECK(g_list.entries[1].id == 4, "id reused after remove");

    CHECK(eni_annotation_remove(NULL, 1) == ENI_ERR_INVALID, "NULL list");
    eni_annotation_list_init(&g_list);
    CHECK(eni_annotation_remove(&g_list, 1) == ENI_ERR_NOT_FOUND, "remove from empty");
    PASS();
}

static void test_sort_by_onset(void)
{
    TEST(sort_by_onset);
    eni_annotation_list_init(&g_list);
    const double onsets[] = { 5.0, -1.0, 3.25, 0.0, 10.0, 3.0 };
    const int n = (int)(sizeof(onsets) / sizeof(onsets[0]));
    for (int i = 0; i < n; i++)
        CHECK(eni_annotation_add_marker(&g_list, onsets[i], "m") == ENI_OK, "add");

    eni_annotation_sort_by_onset(&g_list);
    CHECK(g_list.count == n, "sort changed count");
    for (int i = 1; i < n; i++)
        CHECK(g_list.entries[i - 1].onset <= g_list.entries[i].onset, "not sorted ascending");
    CHECK(g_list.entries[0].onset == -1.0 && g_list.entries[n - 1].onset == 10.0, "ends wrong");
    /* Entries move as a whole: id travels with its onset. */
    CHECK(g_list.entries[0].id == 2, "id did not move with entry");

    eni_annotation_sort_by_onset(NULL); /* must not crash */
    PASS();
}

static void test_find_in_range(void)
{
    TEST(find_in_range_overlap);
    eni_annotation_list_init(&g_list);
    CHECK(eni_annotation_add_marker(&g_list, 1.0, "m1") == ENI_OK, "m1");        /* id 1 */
    CHECK(eni_annotation_add_epoch(&g_list, 2.0, 3.0, "e25") == ENI_OK, "e25");  /* id 2: 2..5 */
    CHECK(eni_annotation_add_marker(&g_list, 6.0, "m6") == ENI_OK, "m6");        /* id 3 */
    CHECK(eni_annotation_add_epoch(&g_list, 0.0, 0.5, "e0") == ENI_OK, "e0");    /* id 4: 0..0.5 */

    const eni_annotation_t *res[8];

    /* Window strictly inside the epoch catches it even though its onset is earlier. */
    int n = eni_annotation_find_in_range(&g_list, 3.0, 4.0, res, 8);
    CHECK(n == 1 && res[0]->id == 2, "epoch spanning window not found");

    /* Boundaries are inclusive on both sides. */
    n = eni_annotation_find_in_range(&g_list, 5.0, 6.0, res, 8);
    CHECK(n == 2 && res[0]->id == 2 && res[1]->id == 3, "inclusive boundaries");

    /* Gap with nothing in it. */
    n = eni_annotation_find_in_range(&g_list, 0.6, 0.9, res, 8);
    CHECK(n == 0, "found something in an empty gap");

    /* max_results caps the output. */
    n = eni_annotation_find_in_range(&g_list, 0.0, 100.0, res, 2);
    CHECK(n == 2, "max_results not honoured");
    n = eni_annotation_find_in_range(&g_list, 0.0, 100.0, res, 8);
    CHECK(n == 4, "full range should return all");
    n = eni_annotation_find_in_range(&g_list, 0.0, 100.0, res, 0);
    CHECK(n == 0, "max_results 0");

    CHECK(eni_annotation_find_in_range(NULL, 0.0, 1.0, res, 8) == 0, "NULL list");
    CHECK(eni_annotation_find_in_range(&g_list, 0.0, 1.0, NULL, 8) == 0, "NULL results");
    PASS();
}

static void test_merge(void)
{
    TEST(merge_reassigns_ids);
    eni_annotation_list_init(&g_list);
    eni_annotation_list_init(&g_other);
    CHECK(eni_annotation_add_marker(&g_list, 0.0, "dst") == ENI_OK, "dst add");
    CHECK(eni_annotation_add_epoch(&g_other, 1.0, 2.0, "src1") == ENI_OK, "src add 1");
    CHECK(eni_annotation_add_marker(&g_other, 4.0, "src2") == ENI_OK, "src add 2");
    CHECK(eni_annotation_add_tag(&g_other, 1, "keep") == ENI_OK, "src tag");

    CHECK(eni_annotation_merge(&g_list, &g_other) == ENI_OK, "merge");
    CHECK(g_list.count == 3, "merged count");
    CHECK(strcmp(g_list.entries[1].text, "src1") == 0, "src1 copied");
    CHECK(g_list.entries[1].type == ENI_ANNOT_EPOCH && g_list.entries[1].duration == 2.0,
          "src1 fields");
    CHECK(g_list.entries[1].tag_count == 1 && strcmp(g_list.entries[1].tags[0], "keep") == 0,
          "tags not copied");
    /* Source ids 1 and 2 would collide with dst id 1; they are reassigned. */
    CHECK(g_list.entries[1].id == 2 && g_list.entries[2].id == 3, "ids not reassigned");
    CHECK(g_list.next_id == 4, "dst next_id not advanced");
    CHECK(g_other.count == 2 && g_other.entries[0].id == 1, "src modified");

    CHECK(eni_annotation_merge(NULL, &g_other) == ENI_ERR_INVALID, "NULL dst");
    CHECK(eni_annotation_merge(&g_list, NULL) == ENI_ERR_INVALID, "NULL src");
    PASS();
}

static void test_merge_overflow(void)
{
    TEST(merge_overflow);
    eni_annotation_list_init(&g_list);
    eni_annotation_list_init(&g_other);
    for (int i = 0; i < ENI_ANNOT_MAX - 1; i++)
        CHECK(eni_annotation_add_marker(&g_list, (double)i, "d") == ENI_OK, "fill dst");
    CHECK(eni_annotation_add_marker(&g_other, 0.0, "s1") == ENI_OK, "src 1");
    CHECK(eni_annotation_add_marker(&g_other, 1.0, "s2") == ENI_OK, "src 2");

    CHECK(eni_annotation_merge(&g_list, &g_other) == ENI_ERR_OVERFLOW, "overflow not reported");
    CHECK(g_list.count == ENI_ANNOT_MAX, "count exceeds capacity");
    PASS();
}

int main(void)
{
    printf("=== ENI Annotation Tests ===\n\n");

    test_init_state();
    test_add_marker_and_epoch();
    test_add_invalid_args();
    test_text_truncated();
    test_capacity_overflow();
    test_tags();
    test_remove();
    test_sort_by_onset();
    test_find_in_range();
    test_merge();
    test_merge_overflow();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);

    return tests_failed > 0 ? 1 : 0;
}
