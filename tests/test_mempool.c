// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the fixed-size block pool allocator

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "eni/mempool.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)
/* Fail the current test and leave it; works with NDEBUG builds too. */
#define CHECK(cond, msg) do { if (!(cond)) { FAIL(msg); return; } } while(0)

/* Pointer-aligned backing storage, larger than any pool below. */
static void *g_storage[512 / sizeof(void *)];
#define STORAGE ((uint8_t *)g_storage)

static void test_init_rejects_invalid_args(void)
{
    TEST(mempool_init_rejects_invalid_args);
    eni_mempool_t pool;
    CHECK(eni_mempool_init(NULL, STORAGE, 256, 32) == ENI_ERR_INVALID, "NULL pool accepted");
    CHECK(eni_mempool_init(&pool, NULL, 256, 32) == ENI_ERR_INVALID, "NULL buffer accepted");
    CHECK(eni_mempool_init(&pool, STORAGE, 0, 32) == ENI_ERR_INVALID, "zero buffer size accepted");
    CHECK(eni_mempool_init(&pool, STORAGE, 256, 0) == ENI_ERR_INVALID, "zero block size accepted");
    /* Buffer smaller than one (aligned) block: no blocks to hand out */
    CHECK(eni_mempool_init(&pool, STORAGE, 31, 32) == ENI_ERR_INVALID, "buffer smaller than a block accepted");
    PASS();
}

static void test_block_size_rounding(void)
{
    TEST(mempool_block_size_rounding);
    const size_t ptr = sizeof(void *);
    eni_mempool_t pool;
    eni_mempool_stats_t st;

    /* Smaller than a free-list link: grows to hold the link */
    CHECK(eni_mempool_init(&pool, STORAGE, 256, 1) == ENI_OK, "init block_size=1 failed");
    memset(&st, 0, sizeof(st));
    eni_mempool_stats(&pool, &st);
    eni_mempool_destroy(&pool);
    CHECK(st.block_size == ptr, "block_size=1 not raised to pointer size");
    CHECK(st.num_blocks == 256 / ptr, "num_blocks wrong for block_size=1");

    /* Not a multiple of the pointer size: rounded up to the next multiple */
    CHECK(eni_mempool_init(&pool, STORAGE, 256, ptr + 1) == ENI_OK, "init block_size=ptr+1 failed");
    memset(&st, 0, sizeof(st));
    eni_mempool_stats(&pool, &st);
    eni_mempool_destroy(&pool);
    CHECK(st.block_size == 2 * ptr, "block_size=ptr+1 not rounded up to 2*ptr");
    CHECK(st.num_blocks == 256 / (2 * ptr), "num_blocks wrong for rounded block size");

    /* Already aligned: unchanged; slack after the last block is unused */
    CHECK(eni_mempool_init(&pool, STORAGE, 100, 32) == ENI_OK, "init 100/32 failed");
    memset(&st, 0, sizeof(st));
    eni_mempool_stats(&pool, &st);
    eni_mempool_destroy(&pool);
    CHECK(st.block_size == 32, "aligned block size changed");
    CHECK(st.num_blocks == 3 && st.allocated == 0 && st.available == 3, "100/32 should give 3 free blocks");
    PASS();
}

static void test_alloc_exhaust_distinct_blocks(void)
{
    TEST(mempool_alloc_exhaust_distinct_blocks);
    enum { BLOCK = 32, NBLK = 4 };
    eni_mempool_t pool;
    CHECK(eni_mempool_init(&pool, STORAGE, BLOCK * NBLK, BLOCK) == ENI_OK, "init failed");

    uint8_t *p[NBLK];
    int seen[NBLK] = {0};
    for (int i = 0; i < NBLK; i++) {
        p[i] = (uint8_t *)eni_mempool_alloc(&pool);
        if (!p[i]) { eni_mempool_destroy(&pool); FAIL("alloc returned NULL before the pool was full"); return; }
        size_t off = (size_t)(p[i] - STORAGE);
        if (p[i] < STORAGE || off >= BLOCK * NBLK || off % BLOCK != 0) {
            eni_mempool_destroy(&pool); FAIL("block is not the start of a block in the buffer"); return;
        }
        if (seen[off / BLOCK]++) { eni_mempool_destroy(&pool); FAIL("same block handed out twice"); return; }
    }
    /* Each block is fully usable without corrupting the others */
    for (int i = 0; i < NBLK; i++) memset(p[i], 0xA0 + i, BLOCK);
    for (int i = 0; i < NBLK; i++)
        for (int j = 0; j < BLOCK; j++)
            if (p[i][j] != (uint8_t)(0xA0 + i)) { eni_mempool_destroy(&pool); FAIL("block contents overlap"); return; }

    eni_mempool_stats_t st;
    eni_mempool_stats(&pool, &st);
    void *extra = eni_mempool_alloc(&pool);
    eni_mempool_destroy(&pool);
    CHECK(st.allocated == NBLK && st.available == 0, "stats wrong when full");
    CHECK(extra == NULL, "alloc on an exhausted pool did not return NULL");
    PASS();
}

static void test_free_makes_block_reusable(void)
{
    TEST(mempool_free_makes_block_reusable);
    enum { BLOCK = 16, NBLK = 3 };
    eni_mempool_t pool;
    CHECK(eni_mempool_init(&pool, STORAGE, BLOCK * NBLK, BLOCK) == ENI_OK, "init failed");

    void *a = eni_mempool_alloc(&pool);
    void *b = eni_mempool_alloc(&pool);
    void *c = eni_mempool_alloc(&pool);
    CHECK(a && b && c, "alloc failed");

    eni_mempool_free(&pool, b);
    eni_mempool_stats_t st;
    eni_mempool_stats(&pool, &st);
    void *again = eni_mempool_alloc(&pool);
    void *none = eni_mempool_alloc(&pool);
    eni_mempool_free(&pool, a);
    eni_mempool_free(&pool, again);
    eni_mempool_free(&pool, c);
    eni_mempool_stats_t end;
    eni_mempool_stats(&pool, &end);
    eni_mempool_destroy(&pool);

    CHECK(st.allocated == 2 && st.available == 1, "stats wrong after one free");
    CHECK(again == b, "the only free block was not the one handed out");
    CHECK(none == NULL, "pool handed out more blocks than it has");
    CHECK(end.allocated == 0 && end.available == NBLK, "stats wrong after freeing everything");
    PASS();
}

static void test_free_ignores_foreign_pointers(void)
{
    TEST(mempool_free_ignores_foreign_pointers);
    enum { BLOCK = 32, NBLK = 2, PAD = 64 };
    /* Pool lives in the middle of STORAGE so pointers on either side of it
     * are still within one array. */
    uint8_t *base = STORAGE + PAD;
    eni_mempool_t pool;
    CHECK(eni_mempool_init(&pool, base, BLOCK * NBLK, BLOCK) == ENI_OK, "init failed");
    void *a = eni_mempool_alloc(&pool);
    void *b = eni_mempool_alloc(&pool);
    CHECK(a && b, "alloc failed");

    eni_mempool_free(&pool, NULL);
    eni_mempool_free(&pool, STORAGE);                    /* before the buffer */
    eni_mempool_free(&pool, base - BLOCK);               /* one block before */
    eni_mempool_free(&pool, base + BLOCK * NBLK);        /* one past the end */
    eni_mempool_free(&pool, base + BLOCK * NBLK + BLOCK);

    eni_mempool_stats_t st;
    eni_mempool_stats(&pool, &st);
    void *extra = eni_mempool_alloc(&pool);
    eni_mempool_destroy(&pool);
    CHECK(st.allocated == NBLK && st.available == 0, "foreign pointer counted as freed");
    CHECK(extra == NULL, "foreign pointer handed out by alloc");
    PASS();
}

static void test_reset_returns_all_blocks(void)
{
    TEST(mempool_reset_returns_all_blocks);
    enum { BLOCK = 32, NBLK = 4 };
    eni_mempool_t pool;
    CHECK(eni_mempool_init(&pool, STORAGE, BLOCK * NBLK, BLOCK) == ENI_OK, "init failed");
    for (int i = 0; i < 3; i++) CHECK(eni_mempool_alloc(&pool) != NULL, "alloc failed");

    eni_mempool_reset(&pool);
    eni_mempool_stats_t st;
    eni_mempool_stats(&pool, &st);
    if (st.allocated != 0 || st.available != NBLK) { eni_mempool_destroy(&pool); FAIL("stats not cleared by reset"); return; }

    /* Every block can be handed out again, each exactly once */
    int seen[NBLK] = {0};
    for (int i = 0; i < NBLK; i++) {
        uint8_t *p = (uint8_t *)eni_mempool_alloc(&pool);
        if (!p) { eni_mempool_destroy(&pool); FAIL("reset pool ran out early"); return; }
        size_t off = (size_t)(p - STORAGE);
        if (off % BLOCK != 0 || off / BLOCK >= NBLK || seen[off / BLOCK]++) {
            eni_mempool_destroy(&pool); FAIL("reset pool handed out a bad or duplicate block"); return;
        }
    }
    void *extra = eni_mempool_alloc(&pool);
    eni_mempool_destroy(&pool);
    CHECK(extra == NULL, "reset pool has more blocks than it was built with");
    PASS();
}

static void test_null_and_uninitialized_pool(void)
{
    TEST(mempool_null_and_uninitialized_pool);
    eni_mempool_stats_t st = { 7, 7, 7, 7 };

    CHECK(eni_mempool_alloc(NULL) == NULL, "alloc(NULL) returned a block");
    eni_mempool_free(NULL, STORAGE);
    eni_mempool_reset(NULL);
    eni_mempool_destroy(NULL);
    eni_mempool_stats(NULL, &st);
    CHECK(st.block_size == 7 && st.num_blocks == 7, "stats(NULL) wrote output");

    eni_mempool_t pool;
    memset(&pool, 0, sizeof(pool));
    CHECK(eni_mempool_alloc(&pool) == NULL, "alloc on an uninitialized pool returned a block");
    eni_mempool_stats(&pool, &st);
    CHECK(st.block_size == 7, "stats on an uninitialized pool wrote output");

    CHECK(eni_mempool_init(&pool, STORAGE, 64, 32) == ENI_OK, "init failed");
    eni_mempool_stats(&pool, NULL); /* must not crash */
    eni_mempool_destroy(&pool);
    PASS();
}

static void test_destroyed_pool_is_inert(void)
{
    TEST(mempool_destroyed_pool_is_inert);
    eni_mempool_t pool;
    CHECK(eni_mempool_init(&pool, STORAGE, 64, 32) == ENI_OK, "init failed");
    void *a = eni_mempool_alloc(&pool);
    CHECK(a != NULL, "alloc failed");
    eni_mempool_destroy(&pool);

    CHECK(eni_mempool_alloc(&pool) == NULL, "alloc after destroy returned a block");
    eni_mempool_free(&pool, a);   /* ignored */
    eni_mempool_reset(&pool);     /* ignored */
    eni_mempool_destroy(&pool);   /* second destroy is a no-op */
    CHECK(pool.allocated_count == 1, "free/reset after destroy changed the pool");

    /* The same storage can back a fresh pool */
    CHECK(eni_mempool_init(&pool, STORAGE, 64, 32) == ENI_OK, "re-init after destroy failed");
    eni_mempool_stats_t st;
    eni_mempool_stats(&pool, &st);
    eni_mempool_destroy(&pool);
    CHECK(st.allocated == 0 && st.available == 2, "re-initialized pool not empty");
    PASS();
}

int main(void)
{
    printf("=== Memory Pool Tests ===\n");
    test_init_rejects_invalid_args();
    test_block_size_rounding();
    test_alloc_exhaust_distinct_blocks();
    test_free_makes_block_reusable();
    test_free_ignores_foreign_pointers();
    test_reset_returns_all_blocks();
    test_null_and_uninitialized_pool();
    test_destroyed_pool_is_inert();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
