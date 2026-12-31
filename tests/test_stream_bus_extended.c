// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Test: framework/src/stream_bus.c — overflow, pop_wait, stats, destroy

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* dup, dup2, fileno */
#endif
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define sb_dup    _dup
#define sb_dup2   _dup2
#define sb_close  _close
#define sb_fileno _fileno
#else
#include <unistd.h>
#define sb_dup    dup
#define sb_dup2   dup2
#define sb_close  close
#define sb_fileno fileno
#endif
#include "eni/common.h"
#include "eni_fw/stream_bus.h"
#include "eni_platform/platform.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* ── Test: bus overflow ── */
static void test_bus_overflow(void)
{
    TEST(stream_bus_overflow);
    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);

    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_CONTROL, "test");

    /* Fill the bus to capacity */
    for (int i = 0; i < ENI_FW_STREAM_BUS_CAPACITY; i++) {
        eni_status_t rc = eni_fw_stream_bus_push(&bus, &ev);
        if (rc != ENI_OK) { FAIL("push should succeed within capacity"); eni_fw_stream_bus_destroy(&bus); return; }
    }

    /* Next push should overflow */
    eni_status_t rc = eni_fw_stream_bus_push(&bus, &ev);
    if (rc != ENI_ERR_OVERFLOW) { FAIL("should overflow"); eni_fw_stream_bus_destroy(&bus); return; }

    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* ── Test: pop from empty bus ── */
static void test_bus_pop_empty(void)
{
    TEST(stream_bus_pop_empty);
    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);

    eni_event_t ev;
    eni_status_t rc = eni_fw_stream_bus_pop(&bus, &ev);
    if (rc != ENI_ERR_TIMEOUT) { FAIL("should return TIMEOUT on empty"); eni_fw_stream_bus_destroy(&bus); return; }

    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* ── Test: pop_wait timeout on empty bus ── */
static void test_bus_pop_wait_timeout(void)
{
    TEST(stream_bus_pop_wait_timeout);
    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);

    eni_event_t ev;
    eni_status_t rc = eni_fw_stream_bus_pop_wait(&bus, &ev, 50); /* 50ms timeout */
    if (rc != ENI_ERR_TIMEOUT) { FAIL("should timeout"); eni_fw_stream_bus_destroy(&bus); return; }

    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* ── Test: pop_wait with data ── */
typedef struct {
    eni_fw_stream_bus_t *bus;
} producer_arg_t;

static void *producer_thread(void *arg)
{
    producer_arg_t *pa = (producer_arg_t *)arg;
    eni_platform_sleep_ms(30); /* Wait a bit before pushing */
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "producer");
    eni_event_set_intent(&ev, "test_intent", 0.99f);
    eni_fw_stream_bus_push(pa->bus, &ev);
    return NULL;
}

static void test_bus_pop_wait_signal(void)
{
    TEST(stream_bus_pop_wait_signal);
    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);

    producer_arg_t pa = { .bus = &bus };
    eni_thread_t thr;
    eni_thread_create(&thr, producer_thread, &pa);

    eni_event_t ev;
    eni_status_t rc = eni_fw_stream_bus_pop_wait(&bus, &ev, 2000); /* 2s timeout - should get data */
    eni_thread_join(&thr, NULL);

    if (rc != ENI_OK) { FAIL("pop_wait should succeed"); eni_fw_stream_bus_destroy(&bus); return; }
    if (ev.type != ENI_EVENT_INTENT) { FAIL("wrong event type"); eni_fw_stream_bus_destroy(&bus); return; }
    if (strcmp(ev.payload.intent.name, "test_intent") != 0) { FAIL("wrong intent"); eni_fw_stream_bus_destroy(&bus); return; }

    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* ── Test: pop_wait timeout covers the whole call ── */
static void *wake_without_event_thread(void *arg)
{
    /* What the waiter sees when another consumer takes the event first: it
     * is woken and the bus is empty. Signalling directly makes that happen
     * every time instead of depending on which thread is faster. */
    eni_fw_stream_bus_t *bus = (eni_fw_stream_bus_t *)arg;
    for (int i = 0; i < 40; i++) {
        eni_platform_sleep_ms(25);
        eni_mutex_lock(&bus->lock);
        eni_condvar_signal(&bus->not_empty);
        eni_mutex_unlock(&bus->lock);
    }
    return NULL;
}

static void test_bus_pop_wait_total_timeout(void)
{
    TEST(stream_bus_pop_wait_total_timeout);
    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);
    eni_thread_t thr;
    if (eni_thread_create(&thr, wake_without_event_thread, &bus) != ENI_OK) {
        FAIL("thread create failed"); eni_fw_stream_bus_destroy(&bus); return;
    }

    /* Woken every 25 ms for 1 s, with nothing to take: a 100 ms wait must
     * still end after about 100 ms. */
    eni_event_t ev;
    uint64_t start = eni_platform_monotonic_ms();
    eni_status_t rc = eni_fw_stream_bus_pop_wait(&bus, &ev, 100);
    uint64_t elapsed = eni_platform_monotonic_ms() - start;

    eni_thread_join(&thr, NULL);
    eni_fw_stream_bus_destroy(&bus);
    if (rc != ENI_ERR_TIMEOUT) { FAIL("should time out"); return; }
    if (elapsed >= 800) {
        printf("waited %llu ms ", (unsigned long long)elapsed);
        FAIL("100 ms timeout was restarted by wakeups");
        return;
    }
    PASS();
}

/* ── Test: pending count ── */
static void test_bus_pending(void)
{
    TEST(stream_bus_pending);
    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);

    if (eni_fw_stream_bus_pending(&bus) != 0) { FAIL("should be 0"); eni_fw_stream_bus_destroy(&bus); return; }

    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_CONTROL, "test");
    eni_fw_stream_bus_push(&bus, &ev);
    eni_fw_stream_bus_push(&bus, &ev);

    if (eni_fw_stream_bus_pending(&bus) != 2) { FAIL("should be 2"); eni_fw_stream_bus_destroy(&bus); return; }

    eni_fw_stream_bus_pop(&bus, &ev);
    if (eni_fw_stream_bus_pending(&bus) != 1) { FAIL("should be 1"); eni_fw_stream_bus_destroy(&bus); return; }

    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* ── Test: stats output (no crash) ── */
static void test_bus_stats(void)
{
    TEST(stream_bus_stats);
    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);

    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_CONTROL, "test");
    eni_fw_stream_bus_push(&bus, &ev);

    eni_fw_stream_bus_stats(&bus);
    eni_fw_stream_bus_stats(NULL); /* Should not crash */

    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* ── Test: destroy and empty on uninitialized ── */
static void test_bus_uninit_ops(void)
{
    TEST(stream_bus_uninit_ops);
    eni_fw_stream_bus_t bus;
    memset(&bus, 0, sizeof(bus));

    /* Operations on uninitialized bus */
    if (!eni_fw_stream_bus_empty(&bus)) { FAIL("should be empty"); return; }
    if (eni_fw_stream_bus_pending(&bus) != 0) { FAIL("should be 0"); return; }
    eni_fw_stream_bus_stats(&bus);
    eni_fw_stream_bus_destroy(&bus); /* Should not crash */
    PASS();
}

/* ── Test: NULL arg checks ── */
static void test_bus_null_args(void)
{
    TEST(stream_bus_null_args);
    eni_event_t ev;
    if (eni_fw_stream_bus_init(NULL) != ENI_ERR_INVALID) { FAIL("null init"); return; }
    if (eni_fw_stream_bus_push(NULL, &ev) != ENI_ERR_INVALID) { FAIL("null push bus"); return; }

    eni_fw_stream_bus_t bus;
    eni_fw_stream_bus_init(&bus);
    if (eni_fw_stream_bus_push(&bus, NULL) != ENI_ERR_INVALID) { FAIL("null push ev"); eni_fw_stream_bus_destroy(&bus); return; }
    if (eni_fw_stream_bus_pop(&bus, NULL) != ENI_ERR_INVALID) { FAIL("null pop ev"); eni_fw_stream_bus_destroy(&bus); return; }
    if (eni_fw_stream_bus_pop_wait(&bus, NULL, 10) != ENI_ERR_INVALID) { FAIL("null popwait ev"); eni_fw_stream_bus_destroy(&bus); return; }
    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* ── Helpers for the tests below ── */

/* The bus holds 256 full events (~1 MiB): keep test instances off the stack. */
static eni_fw_stream_bus_t g_bus;

static void make_event(eni_event_t *ev, uint32_t id)
{
    eni_event_init(ev, ENI_EVENT_INTENT, "seq");
    ev->id = id;
    char name[32];
    snprintf(name, sizeof(name), "intent_%u", (unsigned)id);
    eni_event_set_intent(ev, name, 0.5f);
}

static FILE *cap_file;
static int   cap_saved_fd = -1;
static char  cap_buf[1024];

static int capture_begin(void)
{
    fflush(stdout);
    cap_file = tmpfile();
    if (!cap_file) return -1;
    cap_saved_fd = sb_dup(sb_fileno(stdout));
    if (cap_saved_fd < 0) { fclose(cap_file); return -1; }
    if (sb_dup2(sb_fileno(cap_file), sb_fileno(stdout)) < 0) {
        sb_close(cap_saved_fd); fclose(cap_file); return -1;
    }
    return 0;
}

static const char *capture_end(void)
{
    fflush(stdout);
    sb_dup2(cap_saved_fd, sb_fileno(stdout));
    sb_close(cap_saved_fd);
    rewind(cap_file);
    size_t n = fread(cap_buf, 1, sizeof(cap_buf) - 1, cap_file);
    cap_buf[n] = '\0';
    fclose(cap_file);
    return cap_buf;
}

/* ── Test: FIFO order and payload survive ring wrap-around ── */
static void test_bus_fifo_wraparound(void)
{
    TEST(stream_bus_fifo_wraparound);
    eni_fw_stream_bus_init(&g_bus);
    eni_event_t ev;
    uint32_t next_push = 0, next_pop = 0;

    /* 200 in, 150 out, 200 in: tail wraps past the end of the ring */
    for (int i = 0; i < 200; i++) { make_event(&ev, next_push++); eni_fw_stream_bus_push(&g_bus, &ev); }
    for (int i = 0; i < 150; i++) {
        if (eni_fw_stream_bus_pop(&g_bus, &ev) != ENI_OK || ev.id != next_pop++) {
            FAIL("first drain out of order"); eni_fw_stream_bus_destroy(&g_bus); return;
        }
    }
    for (int i = 0; i < 200; i++) {
        make_event(&ev, next_push++);
        if (eni_fw_stream_bus_push(&g_bus, &ev) != ENI_OK) { FAIL("push after partial drain failed"); eni_fw_stream_bus_destroy(&g_bus); return; }
    }
    if (eni_fw_stream_bus_pending(&g_bus) != 250) { FAIL("pending should be 250"); eni_fw_stream_bus_destroy(&g_bus); return; }
    char want[32];
    while (eni_fw_stream_bus_pop(&g_bus, &ev) == ENI_OK) {
        snprintf(want, sizeof(want), "intent_%u", (unsigned)next_pop);
        if (ev.id != next_pop || strcmp(ev.payload.intent.name, want) != 0 || strcmp(ev.source, "seq") != 0) {
            FAIL("wrapped events out of order or corrupted"); eni_fw_stream_bus_destroy(&g_bus); return;
        }
        next_pop++;
    }
    if (next_pop != next_push) { FAIL("events lost across wrap"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (!eni_fw_stream_bus_empty(&g_bus)) { FAIL("bus should be empty"); eni_fw_stream_bus_destroy(&g_bus); return; }
    eni_fw_stream_bus_destroy(&g_bus);
    PASS();
}

/* ── Test: overflow drops the new event, keeps the old ones, counts it ── */
static void test_bus_overflow_accounting(void)
{
    TEST(stream_bus_overflow_accounting);
    eni_fw_stream_bus_init(&g_bus);
    eni_event_t ev;
    for (uint32_t i = 0; i < ENI_FW_STREAM_BUS_CAPACITY; i++) { make_event(&ev, i); eni_fw_stream_bus_push(&g_bus, &ev); }
    for (uint32_t i = 0; i < 3; i++) {
        make_event(&ev, 1000 + i);
        if (eni_fw_stream_bus_push(&g_bus, &ev) != ENI_ERR_OVERFLOW) { FAIL("push on full bus should overflow"); eni_fw_stream_bus_destroy(&g_bus); return; }
    }
    if (g_bus.total_dropped != 3 || g_bus.total_enqueued != ENI_FW_STREAM_BUS_CAPACITY) {
        FAIL("dropped/enqueued counters wrong"); eni_fw_stream_bus_destroy(&g_bus); return;
    }
    if (eni_fw_stream_bus_pending(&g_bus) != ENI_FW_STREAM_BUS_CAPACITY) { FAIL("pending changed on overflow"); eni_fw_stream_bus_destroy(&g_bus); return; }

    /* Oldest event is still first; freeing one slot makes room for exactly one */
    if (eni_fw_stream_bus_pop(&g_bus, &ev) != ENI_OK || ev.id != 0) { FAIL("overflow clobbered the oldest event"); eni_fw_stream_bus_destroy(&g_bus); return; }
    make_event(&ev, 2000);
    if (eni_fw_stream_bus_push(&g_bus, &ev) != ENI_OK) { FAIL("push after freeing a slot failed"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (eni_fw_stream_bus_push(&g_bus, &ev) != ENI_ERR_OVERFLOW) { FAIL("bus should be full again"); eni_fw_stream_bus_destroy(&g_bus); return; }

    uint32_t last = 0;
    int n = 0;
    while (eni_fw_stream_bus_pop(&g_bus, &ev) == ENI_OK) {
        if (ev.id >= 1000 && ev.id < 2000) { FAIL("dropped event was stored"); eni_fw_stream_bus_destroy(&g_bus); return; }
        last = ev.id;
        n++;
    }
    if (n != ENI_FW_STREAM_BUS_CAPACITY || last != 2000) { FAIL("drain after refill wrong"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (g_bus.total_dropped != 4) { FAIL("total_dropped should be 4"); eni_fw_stream_bus_destroy(&g_bus); return; }
    eni_fw_stream_bus_destroy(&g_bus);
    PASS();
}

/* ── Test: stats prints the real counters ── */
static void test_bus_stats_output(void)
{
    TEST(stream_bus_stats_output);
    eni_fw_stream_bus_init(&g_bus);
    eni_event_t ev;
    for (uint32_t i = 0; i < ENI_FW_STREAM_BUS_CAPACITY + 2; i++) { make_event(&ev, i); eni_fw_stream_bus_push(&g_bus, &ev); }
    eni_fw_stream_bus_pop(&g_bus, &ev);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); eni_fw_stream_bus_destroy(&g_bus); return; }
    eni_fw_stream_bus_stats(&g_bus);
    eni_fw_stream_bus_stats(NULL);
    const char *out = capture_end();
    if (strcmp(out, "[stream_bus] pending=255 enqueued=256 dropped=2\n") != 0) {
        FAIL("stats line wrong"); printf("    got: %s", out); eni_fw_stream_bus_destroy(&g_bus); return;
    }
    eni_fw_stream_bus_destroy(&g_bus);
    if (capture_begin() != 0) { FAIL("stdout capture failed"); return; }
    eni_fw_stream_bus_stats(&g_bus);
    out = capture_end();
    if (out[0] != '\0') { FAIL("stats on destroyed bus should print nothing"); return; }
    PASS();
}

/* ── Test: pop_wait does not wait when data is already queued ── */
static void test_bus_pop_wait_ready_and_zero_timeout(void)
{
    TEST(stream_bus_pop_wait_ready_and_zero);
    eni_fw_stream_bus_init(&g_bus);
    eni_event_t ev;
    if (eni_fw_stream_bus_pop_wait(&g_bus, &ev, 0) != ENI_ERR_TIMEOUT) { FAIL("zero timeout on empty bus should be TIMEOUT"); eni_fw_stream_bus_destroy(&g_bus); return; }
    make_event(&ev, 7);
    eni_fw_stream_bus_push(&g_bus, &ev);
    make_event(&ev, 8);
    eni_fw_stream_bus_push(&g_bus, &ev);
    memset(&ev, 0, sizeof(ev));
    if (eni_fw_stream_bus_pop_wait(&g_bus, &ev, 0) != ENI_OK || ev.id != 7) { FAIL("queued event not returned without waiting"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (eni_fw_stream_bus_pop_wait(&g_bus, &ev, 1000) != ENI_OK || ev.id != 8) { FAIL("second queued event wrong"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (eni_fw_stream_bus_pending(&g_bus) != 0) { FAIL("pending should be 0"); eni_fw_stream_bus_destroy(&g_bus); return; }
    eni_fw_stream_bus_destroy(&g_bus);
    PASS();
}

/* ── Test: every operation is rejected after destroy; re-init recovers ── */
static void test_bus_use_after_destroy(void)
{
    TEST(stream_bus_use_after_destroy);
    eni_event_t ev;
    make_event(&ev, 1);
    eni_fw_stream_bus_init(&g_bus);
    eni_fw_stream_bus_push(&g_bus, &ev);
    eni_fw_stream_bus_destroy(&g_bus);
    if (g_bus.initialized) { FAIL("destroy should clear initialized"); return; }
    if (eni_fw_stream_bus_push(&g_bus, &ev) != ENI_ERR_INVALID) { FAIL("push after destroy"); return; }
    if (eni_fw_stream_bus_pop(&g_bus, &ev) != ENI_ERR_INVALID) { FAIL("pop after destroy"); return; }
    if (eni_fw_stream_bus_pop_wait(&g_bus, &ev, 10) != ENI_ERR_INVALID) { FAIL("pop_wait after destroy"); return; }
    if (!eni_fw_stream_bus_empty(&g_bus) || eni_fw_stream_bus_pending(&g_bus) != 0) { FAIL("destroyed bus should look empty"); return; }
    eni_fw_stream_bus_destroy(&g_bus); /* double destroy is a no-op */

    eni_fw_stream_bus_t zero;
    memset(&zero, 0, sizeof(zero));
    if (eni_fw_stream_bus_pop(&zero, &ev) != ENI_ERR_INVALID) { FAIL("pop on zeroed bus"); return; }
    if (eni_fw_stream_bus_pop_wait(&zero, &ev, 10) != ENI_ERR_INVALID) { FAIL("pop_wait on zeroed bus"); return; }
    if (eni_fw_stream_bus_pop(NULL, &ev) != ENI_ERR_INVALID) { FAIL("pop(NULL bus)"); return; }
    if (eni_fw_stream_bus_pop_wait(NULL, &ev, 10) != ENI_ERR_INVALID) { FAIL("pop_wait(NULL bus)"); return; }
    if (!eni_fw_stream_bus_empty(NULL) || eni_fw_stream_bus_pending(NULL) != 0) { FAIL("NULL bus should look empty"); return; }
    eni_fw_stream_bus_destroy(NULL);

    /* Re-init starts clean: no stale events or counters */
    if (eni_fw_stream_bus_init(&g_bus) != ENI_OK) { FAIL("re-init failed"); return; }
    if (!eni_fw_stream_bus_empty(&g_bus) || g_bus.total_enqueued != 0 || g_bus.total_dropped != 0) {
        FAIL("re-init kept state"); eni_fw_stream_bus_destroy(&g_bus); return;
    }
    eni_fw_stream_bus_destroy(&g_bus);
    PASS();
}

/* ── Test: concurrent producers, one blocking consumer ── */
#define SB_PRODUCERS 4
#define SB_PER_PRODUCER 50

typedef struct {
    eni_fw_stream_bus_t *bus;
    uint32_t             base;
    int                  failures;
} seq_producer_arg_t;

static void *seq_producer(void *arg)
{
    seq_producer_arg_t *pa = (seq_producer_arg_t *)arg;
    eni_event_t ev;
    for (uint32_t i = 0; i < SB_PER_PRODUCER; i++) {
        eni_event_init(&ev, ENI_EVENT_CONTROL, "prod");
        ev.id = pa->base + i;
        if (eni_fw_stream_bus_push(pa->bus, &ev) != ENI_OK) pa->failures++;
    }
    return NULL;
}

static void test_bus_concurrent_producers(void)
{
    TEST(stream_bus_concurrent_producers);
    eni_fw_stream_bus_init(&g_bus);
    seq_producer_arg_t args[SB_PRODUCERS];
    eni_thread_t thr[SB_PRODUCERS];
    for (int p = 0; p < SB_PRODUCERS; p++) {
        args[p].bus = &g_bus;
        args[p].base = (uint32_t)p * 1000u;
        args[p].failures = 0;
        if (eni_thread_create(&thr[p], seq_producer, &args[p]) != ENI_OK) {
            FAIL("thread create failed");
            for (int q = 0; q < p; q++) eni_thread_join(&thr[q], NULL);
            eni_fw_stream_bus_destroy(&g_bus);
            return;
        }
    }
    /* Total (200) fits in the ring, so nothing may be dropped; each
     * producer's events must arrive in the order it pushed them. */
    uint32_t next[SB_PRODUCERS] = { 0 };
    int received = 0, bad = 0;
    eni_event_t ev;
    while (received < SB_PRODUCERS * SB_PER_PRODUCER) {
        if (eni_fw_stream_bus_pop_wait(&g_bus, &ev, 5000) != ENI_OK) break;
        uint32_t p = ev.id / 1000u, seq = ev.id % 1000u;
        if (p >= SB_PRODUCERS || seq != next[p]) bad++;
        else next[p]++;
        received++;
    }
    int failures = 0;
    for (int p = 0; p < SB_PRODUCERS; p++) {
        eni_thread_join(&thr[p], NULL);
        failures += args[p].failures;
    }
    if (failures != 0) { FAIL("producer push failed"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (received != SB_PRODUCERS * SB_PER_PRODUCER) { FAIL("consumer missed events"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (bad != 0) { FAIL("per-producer order broken"); eni_fw_stream_bus_destroy(&g_bus); return; }
    if (g_bus.total_enqueued != (uint64_t)(SB_PRODUCERS * SB_PER_PRODUCER) || g_bus.total_dropped != 0 ||
        !eni_fw_stream_bus_empty(&g_bus)) {
        FAIL("counters wrong after concurrent run"); eni_fw_stream_bus_destroy(&g_bus); return;
    }
    eni_fw_stream_bus_destroy(&g_bus);
    PASS();
}

int main(void)
{
    printf("=== ENI Stream Bus Extended Tests ===\n\n");
    eni_platform_init();
    test_bus_overflow();
    test_bus_pop_empty();
    test_bus_pop_wait_timeout();
    test_bus_pop_wait_signal();
    test_bus_pop_wait_total_timeout();
    test_bus_pending();
    test_bus_stats();
    test_bus_uninit_ops();
    test_bus_null_args();
    test_bus_fifo_wraparound();
    test_bus_overflow_accounting();
    test_bus_stats_output();
    test_bus_pop_wait_ready_and_zero_timeout();
    test_bus_use_after_destroy();
    test_bus_concurrent_producers();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
