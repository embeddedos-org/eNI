// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Thread safety tests for platform primitives and stream bus

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eni/log.h"
#include "eni_platform/platform.h"
#include "eni_fw/stream_bus.h"
#include "eni_fw/health.h"
#ifdef ENI_HAS_DSP
#include "eni_fw/signal_processor.h"
#endif
#ifdef ENI_HAS_DECODER
#include "eni_fw/decoder.h"
#endif
#ifdef ENI_HAS_STIMULATOR
#include "eni_fw/feedback.h"
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)
/* For the tests below: report the line and stop. Every check runs after the
 * threads were joined, so returning early never leaves a thread running. */
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            tests_failed++;                                             \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            return;                                                     \
        }                                                               \
    } while (0)

#define NTHREADS 4

static void test_mutex_basic(void)
{
    TEST(mutex_basic);
    eni_mutex_t mtx;
    assert(eni_mutex_init(&mtx) == ENI_OK);
    assert(eni_mutex_lock(&mtx) == ENI_OK);
    assert(eni_mutex_unlock(&mtx) == ENI_OK);
    eni_mutex_destroy(&mtx);
    PASS();
}

static void test_mutex_trylock(void)
{
    TEST(mutex_trylock);
    eni_mutex_t mtx;
    eni_mutex_init(&mtx);
    assert(eni_mutex_trylock(&mtx) == ENI_OK);
    eni_mutex_unlock(&mtx);
    eni_mutex_destroy(&mtx);
    PASS();
}

static void test_condvar_basic(void)
{
    TEST(condvar_basic);
    eni_condvar_t cv;
    assert(eni_condvar_init(&cv) == ENI_OK);
    eni_condvar_destroy(&cv);
    PASS();
}

static void test_condvar_timedwait(void)
{
    TEST(condvar_timedwait);
    eni_condvar_t cv;
    eni_mutex_t mtx;
    eni_condvar_init(&cv);
    eni_mutex_init(&mtx);

    eni_mutex_lock(&mtx);
    eni_status_t rc = eni_condvar_timedwait(&cv, &mtx, 10); /* 10ms timeout */
    assert(rc == ENI_ERR_TIMEOUT);
    eni_mutex_unlock(&mtx);

    eni_condvar_destroy(&cv);
    eni_mutex_destroy(&mtx);
    PASS();
}

static void test_atomics(void)
{
    TEST(atomics);
    eni_atomic_int_t a;
    eni_atomic_init(&a, 0);
    assert(eni_atomic_load(&a) == 0);

    eni_atomic_store(&a, 42);
    assert(eni_atomic_load(&a) == 42);

    int old = eni_atomic_fetch_add(&a, 10);
    assert(old == 42);
    assert(eni_atomic_load(&a) == 52);

    old = eni_atomic_fetch_sub(&a, 2);
    assert(old == 52);
    assert(eni_atomic_load(&a) == 50);

    int ok = eni_atomic_compare_exchange(&a, 50, 100);
    assert(ok);
    assert(eni_atomic_load(&a) == 100);

    ok = eni_atomic_compare_exchange(&a, 999, 200);
    assert(!ok);
    assert(eni_atomic_load(&a) == 100);
    PASS();
}

static eni_atomic_int_t counter;

static void *increment_thread(void *arg)
{
    int n = *(int *)arg;
    for (int i = 0; i < n; i++) {
        eni_atomic_fetch_add(&counter, 1);
    }
    return NULL;
}

static void test_thread_create_join(void)
{
    TEST(thread_create_join);
    eni_atomic_init(&counter, 0);
    int count = 1000;

    eni_thread_t t1, t2;
    assert(eni_thread_create(&t1, increment_thread, &count) == ENI_OK);
    assert(eni_thread_create(&t2, increment_thread, &count) == ENI_OK);

    assert(eni_thread_join(&t1, NULL) == ENI_OK);
    assert(eni_thread_join(&t2, NULL) == ENI_OK);

    assert(eni_atomic_load(&counter) == 2000);
    PASS();
}

#define LOG_LINES 2000
#define LOG_TEXT  "one whole line from one thread"

static void *log_thread(void *arg)
{
    (void)arg;
    for (int i = 0; i < LOG_LINES; i++) ENI_LOG_WARN("mod", "%s", LOG_TEXT);
    return NULL;
}

/* Every line must be one prefix followed by one message. */
static void test_log_lines_do_not_mix(void)
{
    TEST(log_lines_do_not_mix);
    FILE *tmp = tmpfile();
    assert(tmp != NULL);
    eni_log_set_output(tmp);

    eni_thread_t t[4];
    for (int i = 0; i < 4; i++) assert(eni_thread_create(&t[i], log_thread, NULL) == ENI_OK);
    for (int i = 0; i < 4; i++) assert(eni_thread_join(&t[i], NULL) == ENI_OK);
    eni_log_set_output(NULL);

    const char *want = " [WARN] [mod] " LOG_TEXT "\n";
    const size_t stamp = strlen("2026-01-01 00:00:00");
    int lines = 0, bad = 0;
    char line[512];
    rewind(tmp);
    while (fgets(line, sizeof(line), tmp)) {
        lines++;
        if (strlen(line) != stamp + strlen(want) || strcmp(line + stamp, want) != 0) bad++;
    }
    fclose(tmp);
    if (bad > 0 || lines != 4 * LOG_LINES) {
        printf("(%d of %d lines mixed) ", bad, lines);
        FAIL("log lines from different threads are mixed");
        return;
    }
    PASS();
}

static void test_stream_bus_threadsafe(void)
{
    TEST(stream_bus_threadsafe);
    static eni_fw_stream_bus_t bus; /* static — too large for stack (~1.1MB) */
    memset(&bus, 0, sizeof(bus));
    assert(eni_fw_stream_bus_init(&bus) == ENI_OK);

    /* Push/pop test */
    eni_event_t ev;
    eni_event_init(&ev, ENI_EVENT_INTENT, "test");
    eni_event_set_intent(&ev, "focus", 0.9f);

    for (int i = 0; i < 10; i++) {
        assert(eni_fw_stream_bus_push(&bus, &ev) == ENI_OK);
    }
    assert(eni_fw_stream_bus_pending(&bus) == 10);
    assert(!eni_fw_stream_bus_empty(&bus));

    eni_event_t popped;
    for (int i = 0; i < 10; i++) {
        assert(eni_fw_stream_bus_pop(&bus, &popped) == ENI_OK);
    }
    assert(eni_fw_stream_bus_empty(&bus));
    assert(eni_fw_stream_bus_pop(&bus, &popped) == ENI_ERR_TIMEOUT);

    eni_fw_stream_bus_destroy(&bus);
    PASS();
}

/* Start line for the workers below: each spins until the test opens it
 * after creating all of them, so their calls overlap instead of running one
 * thread after another. */
static eni_atomic_int_t g_start;

static void start_close(void) { eni_atomic_store(&g_start, 0); }
static void start_open(void)  { eni_atomic_store(&g_start, 1); }
static void start_wait(void)  { while (eni_atomic_load(&g_start) == 0) { } }

/* ── Mutex: exclusive access to a plain counter ── */

#define MUTEX_ITERS 20000

typedef struct {
    eni_mutex_t *mtx;
    long        *value;
} locked_counter_t;

static void *locked_increment_thread(void *arg)
{
    locked_counter_t *c = (locked_counter_t *)arg;
    start_wait();
    for (int i = 0; i < MUTEX_ITERS; i++) {
        eni_mutex_lock(c->mtx);
        /* Read, yield the chance to interleave, write back: without the
         * lock, increments from other threads are lost. */
        long v = *c->value;
        *(volatile long *)c->value = v + 1;
        eni_mutex_unlock(c->mtx);
    }
    return NULL;
}

static void test_mutex_excludes_writers(void)
{
    TEST(mutex_excludes_writers);
    eni_mutex_t mtx;
    long value = 0;
    locked_counter_t c = { &mtx, &value };
    eni_thread_t t[NTHREADS];
    int started = 0;
    CHECK(eni_mutex_init(&mtx) == ENI_OK);
    start_close();
    for (int i = 0; i < NTHREADS; i++)
        if (eni_thread_create(&t[i], locked_increment_thread, &c) == ENI_OK) started++;
    start_open();
    for (int i = 0; i < started; i++) eni_thread_join(&t[i], NULL);
    eni_mutex_destroy(&mtx);
    CHECK(started == NTHREADS);
    CHECK(value == (long)NTHREADS * MUTEX_ITERS);
    PASS();
}

/* ── Condvar: one-slot mailbox between a producer and a consumer ── */

#define HANDOFF_ITEMS 500

typedef struct {
    eni_mutex_t   mtx;
    eni_condvar_t not_empty;
    eni_condvar_t not_full;
    int           slot;
    bool          full;
    long          sum;
    int           received;
} mailbox_t;

static void *mailbox_producer(void *arg)
{
    mailbox_t *m = (mailbox_t *)arg;
    for (int i = 1; i <= HANDOFF_ITEMS; i++) {
        eni_mutex_lock(&m->mtx);
        while (m->full) eni_condvar_wait(&m->not_full, &m->mtx);
        m->slot = i;
        m->full = true;
        eni_condvar_signal(&m->not_empty);
        eni_mutex_unlock(&m->mtx);
    }
    return NULL;
}

static void *mailbox_consumer(void *arg)
{
    mailbox_t *m = (mailbox_t *)arg;
    for (int i = 0; i < HANDOFF_ITEMS; i++) {
        eni_mutex_lock(&m->mtx);
        while (!m->full) eni_condvar_wait(&m->not_empty, &m->mtx);
        m->sum += m->slot;
        m->received++;
        m->full = false;
        eni_condvar_signal(&m->not_full);
        eni_mutex_unlock(&m->mtx);
    }
    return NULL;
}

/* Every item is received exactly once and none is overwritten before it is
 * taken: the sum of 1..N arrives intact. */
static void test_condvar_handoff(void)
{
    TEST(condvar_handoff);
    static mailbox_t m;
    memset(&m, 0, sizeof(m));
    CHECK(eni_mutex_init(&m.mtx) == ENI_OK);
    CHECK(eni_condvar_init(&m.not_empty) == ENI_OK);
    CHECK(eni_condvar_init(&m.not_full) == ENI_OK);

    eni_thread_t prod, cons;
    CHECK(eni_thread_create(&cons, mailbox_consumer, &m) == ENI_OK);
    if (eni_thread_create(&prod, mailbox_producer, &m) != ENI_OK) {
        /* Let the consumer finish before failing. */
        for (int i = 1; i <= HANDOFF_ITEMS; i++) {
            eni_mutex_lock(&m.mtx);
            while (m.full) eni_condvar_wait(&m.not_full, &m.mtx);
            m.slot = 0; m.full = true;
            eni_condvar_signal(&m.not_empty);
            eni_mutex_unlock(&m.mtx);
        }
        eni_thread_join(&cons, NULL);
        CHECK(!"producer thread not created");
    }
    eni_thread_join(&prod, NULL);
    eni_thread_join(&cons, NULL);

    eni_condvar_destroy(&m.not_empty);
    eni_condvar_destroy(&m.not_full);
    eni_mutex_destroy(&m.mtx);
    CHECK(m.received == HANDOFF_ITEMS);
    CHECK(m.sum == (long)HANDOFF_ITEMS * (HANDOFF_ITEMS + 1) / 2);
    CHECK(!m.full);
    PASS();
}

/* ── Condvar: broadcast releases every waiter ── */

typedef struct {
    eni_mutex_t   mtx;
    eni_condvar_t cv;
    int           waiting;
    bool          go;
    int           released;
} gate_t;

static void *gate_waiter(void *arg)
{
    gate_t *g = (gate_t *)arg;
    eni_mutex_lock(&g->mtx);
    g->waiting++;
    eni_condvar_broadcast(&g->cv); /* tell the opener one more is here */
    while (!g->go) eni_condvar_wait(&g->cv, &g->mtx);
    g->released++;
    eni_mutex_unlock(&g->mtx);
    return NULL;
}

static void test_condvar_broadcast_wakes_all(void)
{
    TEST(condvar_broadcast_wakes_all);
    static gate_t g;
    eni_thread_t t[NTHREADS];
    int started = 0;
    memset(&g, 0, sizeof(g));
    CHECK(eni_mutex_init(&g.mtx) == ENI_OK);
    CHECK(eni_condvar_init(&g.cv) == ENI_OK);
    for (int i = 0; i < NTHREADS; i++)
        if (eni_thread_create(&t[i], gate_waiter, &g) == ENI_OK) started++;

    /* Open the gate only once every waiter holds the predicate false, so
     * all of them are (or will be) blocked on the condvar. */
    eni_mutex_lock(&g.mtx);
    while (g.waiting < started) eni_condvar_wait(&g.cv, &g.mtx);
    int released_before = g.released;
    g.go = true;
    eni_condvar_broadcast(&g.cv);
    eni_mutex_unlock(&g.mtx);

    for (int i = 0; i < started; i++) eni_thread_join(&t[i], NULL);
    eni_condvar_destroy(&g.cv);
    eni_mutex_destroy(&g.mtx);
    CHECK(started == NTHREADS);
    CHECK(released_before == 0);
    CHECK(g.released == NTHREADS);
    PASS();
}

/* ── Thread: join hands back the thread's return value ── */

static void *return_arg_plus_one(void *arg)
{
    return (char *)arg + 1;
}

static void test_thread_join_retval(void)
{
    TEST(thread_join_retval);
    static char buf[4];
    eni_thread_t t;
    void *ret = NULL;
    CHECK(eni_thread_create(&t, return_arg_plus_one, buf) == ENI_OK);
    CHECK(eni_thread_join(&t, &ret) == ENI_OK);
    CHECK(ret == (void *)(buf + 1));
    CHECK(eni_thread_create(NULL, return_arg_plus_one, buf) == ENI_ERR_INVALID);
    CHECK(eni_thread_create(&t, NULL, buf) == ENI_ERR_INVALID);
    PASS();
}

/* ── Health monitor: concurrent registration and ticks ── */

#define HEALTH_REG_PER_THREAD 8
#define HEALTH_TICKS          500

static eni_atomic_int_t g_health_runs;

static eni_health_status_t counting_check(void *ctx)
{
    (void)ctx;
    eni_atomic_fetch_add(&g_health_runs, 1);
    return ENI_HEALTH_UNHEALTHY;
}

typedef struct {
    eni_health_monitor_t *hm;
    int                   id;
    int                   ok;
    int                   overflow;
} health_worker_t;

static void *health_register_thread(void *arg)
{
    health_worker_t *w = (health_worker_t *)arg;
    start_wait();
    for (int i = 0; i < HEALTH_REG_PER_THREAD; i++) {
        char name[32];
        snprintf(name, sizeof(name), "t%d-c%d", w->id, i);
        eni_status_t rc = eni_health_monitor_register(w->hm, name, counting_check, NULL, 0);
        if (rc == ENI_OK) w->ok++;
        else if (rc == ENI_ERR_OVERFLOW) w->overflow++;
    }
    return NULL;
}

/* 32 registrations race for 16 slots: exactly 16 succeed, the rest overflow,
 * and every stored name is one of the names registered, stored once. */
static void test_health_concurrent_register(void)
{
    TEST(health_concurrent_register);
    static eni_health_monitor_t hm;
    health_worker_t w[NTHREADS];
    eni_thread_t t[NTHREADS];
    int started = 0, ok = 0, overflow = 0;
    CHECK(eni_health_monitor_init(&hm, 0) == ENI_OK);
    start_close();
    for (int i = 0; i < NTHREADS; i++) {
        w[i].hm = &hm; w[i].id = i; w[i].ok = 0; w[i].overflow = 0;
        if (eni_thread_create(&t[i], health_register_thread, &w[i]) == ENI_OK) started++;
    }
    start_open();
    for (int i = 0; i < started; i++) {
        eni_thread_join(&t[i], NULL);
        ok += w[i].ok;
        overflow += w[i].overflow;
    }
    int count = hm.check_count;
    int dup = 0, bad = 0;
    for (int i = 0; i < count; i++) {
        int tid = -1, cid = -1;
        if (sscanf(hm.checks[i].name, "t%d-c%d", &tid, &cid) != 2 ||
            tid < 0 || tid >= NTHREADS || cid < 0 || cid >= HEALTH_REG_PER_THREAD) bad++;
        for (int j = i + 1; j < count; j++)
            if (strcmp(hm.checks[i].name, hm.checks[j].name) == 0) dup++;
    }
    eni_health_monitor_destroy(&hm);
    CHECK(started == NTHREADS);
    CHECK(ok == ENI_HEALTH_MAX_CHECKS);
    CHECK(overflow == NTHREADS * HEALTH_REG_PER_THREAD - ENI_HEALTH_MAX_CHECKS);
    CHECK(count == ENI_HEALTH_MAX_CHECKS);
    CHECK(bad == 0);
    CHECK(dup == 0);
    PASS();
}

static void *health_tick_thread(void *arg)
{
    eni_health_monitor_t *hm = (eni_health_monitor_t *)arg;
    start_wait();
    for (int i = 0; i < HEALTH_TICKS; i++) {
        eni_health_monitor_tick(hm);
        eni_health_monitor_heartbeat(hm);
    }
    return NULL;
}

/* With interval 0 every tick runs every check: 4 threads x 500 ticks x 3
 * checks = 6000 runs, and each check counts 2000 consecutive failures. */
static void test_health_concurrent_tick(void)
{
    TEST(health_concurrent_tick);
    static eni_health_monitor_t hm;
    eni_thread_t t[NTHREADS];
    int started = 0;
    eni_atomic_init(&g_health_runs, 0);
    CHECK(eni_health_monitor_init(&hm, 0) == ENI_OK);
    CHECK(eni_health_monitor_register(&hm, "a", counting_check, NULL, 0) == ENI_OK);
    CHECK(eni_health_monitor_register(&hm, "b", counting_check, NULL, 0) == ENI_OK);
    CHECK(eni_health_monitor_register(&hm, "c", counting_check, NULL, 0) == ENI_OK);
    start_close();
    for (int i = 0; i < NTHREADS; i++)
        if (eni_thread_create(&t[i], health_tick_thread, &hm) == ENI_OK) started++;
    start_open();
    for (int i = 0; i < started; i++) eni_thread_join(&t[i], NULL);
    int f0 = hm.checks[0].consecutive_failures;
    int f2 = hm.checks[2].consecutive_failures;
    eni_health_monitor_destroy(&hm);
    CHECK(started == NTHREADS);
    CHECK(eni_atomic_load(&g_health_runs) == NTHREADS * HEALTH_TICKS * 3);
    CHECK(f0 == NTHREADS * HEALTH_TICKS);
    CHECK(f2 == NTHREADS * HEALTH_TICKS);
    PASS();
}

#ifdef ENI_HAS_DSP
/* ── Framework signal processor: concurrent process() ── */

#define SP_EPOCH          64
#define SP_CHUNK          16
#define SP_EPOCHS_PER_THR 200

static eni_fw_signal_processor_t g_ts_sp;

typedef struct {
    int channel;
    int ok;
    int timeout;
    int other;
} sp_worker_t;

static void *sp_worker_thread(void *arg)
{
    sp_worker_t *w = (sp_worker_t *)arg;
    float chunk[SP_CHUNK];
    eni_dsp_features_t f;
    for (int i = 0; i < SP_CHUNK; i++) chunk[i] = (float)((i % 4) - 2);
    start_wait();
    for (int n = 0; n < SP_EPOCHS_PER_THR * (SP_EPOCH / SP_CHUNK); n++) {
        eni_status_t rc = eni_fw_signal_processor_process(&g_ts_sp, chunk, SP_CHUNK,
                                                          w->channel, &f);
        if (rc == ENI_OK) w->ok++;
        else if (rc == ENI_ERR_TIMEOUT) w->timeout++;
        else w->other++;
    }
    return NULL;
}

static int run_sp_workers(sp_worker_t *w, bool own_channel, int *ok, int *timeout, int *other)
{
    eni_thread_t t[NTHREADS];
    int started = 0;
    *ok = *timeout = *other = 0;
    start_close();
    for (int i = 0; i < NTHREADS; i++) {
        w[i].channel = own_channel ? i : 0;
        w[i].ok = w[i].timeout = w[i].other = 0;
        if (eni_thread_create(&t[i], sp_worker_thread, &w[i]) == ENI_OK) started++;
    }
    start_open();
    for (int i = 0; i < started; i++) {
        eni_thread_join(&t[i], NULL);
        *ok += w[i].ok;
        *timeout += w[i].timeout;
        *other += w[i].other;
    }
    return started;
}

/* Four threads feed 16-sample chunks into one channel with a 64-sample
 * epoch. Each call is atomic under the processor's lock, so every fourth
 * chunk completes an epoch, whoever sent it: 3200 chunks -> exactly 800
 * epochs.
 * (The artifact threshold is far above the signal: nothing is rejected.) */
static void test_signal_processor_shared_channel(void)
{
    TEST(signal_processor_shared_channel);
    sp_worker_t w[NTHREADS];
    int ok, timeout, other;
    CHECK(eni_fw_signal_processor_init(&g_ts_sp, 1, SP_EPOCH, 256, 1e9f) == ENI_OK);
    int started = run_sp_workers(w, false, &ok, &timeout, &other);
    uint64_t frames = g_ts_sp.frames_processed;
    int left = g_ts_sp.epochs[0].count;
    eni_fw_signal_processor_shutdown(&g_ts_sp);
    CHECK(started == NTHREADS);
    CHECK(other == 0);
    CHECK(ok == NTHREADS * SP_EPOCHS_PER_THR);
    CHECK(timeout == NTHREADS * SP_EPOCHS_PER_THR * (SP_EPOCH / SP_CHUNK - 1));
    CHECK(frames == (uint64_t)(NTHREADS * SP_EPOCHS_PER_THR));
    CHECK(left == 0);
    PASS();
}

/* One channel per thread: each completes exactly its own 200 epochs. */
static void test_signal_processor_own_channels(void)
{
    TEST(signal_processor_own_channels);
    sp_worker_t w[NTHREADS];
    int ok, timeout, other;
    CHECK(eni_fw_signal_processor_init(&g_ts_sp, NTHREADS, SP_EPOCH, 256, 1e9f) == ENI_OK);
    int started = run_sp_workers(w, true, &ok, &timeout, &other);
    uint64_t frames = g_ts_sp.frames_processed;
    eni_fw_signal_processor_shutdown(&g_ts_sp);
    CHECK(started == NTHREADS);
    CHECK(other == 0);
    for (int i = 0; i < NTHREADS; i++) CHECK(w[i].ok == SP_EPOCHS_PER_THR);
    CHECK(frames == (uint64_t)(NTHREADS * SP_EPOCHS_PER_THR));
    PASS();
}
#endif /* ENI_HAS_DSP */

#ifdef ENI_HAS_DECODER
/* ── Framework decoder: concurrent process() with a hot swap running ── */

#define DEC_PER_THREAD 2000
#define DEC_SWAPS      200

static eni_fw_decoder_t g_ts_dec;

typedef struct {
    int ok;
    int failed;
    int bad_event;
} dec_worker_t;

static void *dec_process_thread(void *arg)
{
    dec_worker_t *w = (dec_worker_t *)arg;
    eni_dsp_features_t f;
    eni_event_t ev;
    memset(&f, 0, sizeof(f));
    f.total_power = 100.0f;
    start_wait();
    for (int i = 0; i < DEC_PER_THREAD; i++) {
        if (eni_fw_decoder_process(&g_ts_dec, &f, &ev) == ENI_OK) {
            w->ok++;
            if (ev.type != ENI_EVENT_INTENT || ev.payload.intent.name[0] == '\0') w->bad_event++;
        } else {
            w->failed++;
        }
    }
    return NULL;
}

static void *dec_swap_thread(void *arg)
{
    int *swaps_ok = (int *)arg;
    start_wait();
    eni_decoder_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    cfg.confidence_threshold = 0.5f;
    for (int i = 0; i < DEC_SWAPS; i++)
        if (eni_fw_decoder_swap_model(&g_ts_dec, 0, &eni_decoder_energy_ops, &cfg) == ENI_OK)
            (*swaps_ok)++;
    return NULL;
}

/* Every process() call succeeds and is counted once, and every swap is
 * counted once, however the calls interleave. */
static void test_decoder_concurrent_process_and_swap(void)
{
    TEST(decoder_concurrent_process_and_swap);
    eni_decoder_config_t cfg;
    dec_worker_t w[NTHREADS];
    eni_thread_t t[NTHREADS], swapper;
    int started = 0, swaps_ok = 0, ok = 0, failed = 0, bad = 0;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_classes = 4;
    cfg.confidence_threshold = 0.5f;
    CHECK(eni_fw_decoder_init(&g_ts_dec, &eni_decoder_energy_ops, &cfg) == ENI_OK);

    start_close();
    bool swapper_started = eni_thread_create(&swapper, dec_swap_thread, &swaps_ok) == ENI_OK;
    for (int i = 0; i < NTHREADS; i++) {
        memset(&w[i], 0, sizeof(w[i]));
        if (eni_thread_create(&t[i], dec_process_thread, &w[i]) == ENI_OK) started++;
    }
    start_open();
    for (int i = 0; i < started; i++) {
        eni_thread_join(&t[i], NULL);
        ok += w[i].ok;
        failed += w[i].failed;
        bad += w[i].bad_event;
    }
    if (swapper_started) eni_thread_join(&swapper, NULL);
    uint64_t inferences = g_ts_dec.inferences_run;
    uint64_t swaps = g_ts_dec.hot_swaps;
    eni_fw_decoder_shutdown(&g_ts_dec);

    CHECK(started == NTHREADS && swapper_started);
    CHECK(failed == 0);
    CHECK(bad == 0);
    CHECK(ok == NTHREADS * DEC_PER_THREAD);
    CHECK(inferences == (uint64_t)(NTHREADS * DEC_PER_THREAD));
    CHECK(swaps_ok == DEC_SWAPS);
    CHECK(swaps == (uint64_t)DEC_SWAPS);
    PASS();
}
#endif /* ENI_HAS_DECODER */

#ifdef ENI_HAS_STIMULATOR
/* ── Framework feedback: concurrent evaluate() ── */

#define FB_PER_THREAD 1000

static eni_fw_feedback_t g_ts_fb;
static eni_atomic_int_t  g_ts_stim_calls;

static eni_status_t ts_stimulate(eni_stimulator_t *stim, const eni_stim_params_t *params)
{
    (void)stim; (void)params;
    eni_atomic_fetch_add(&g_ts_stim_calls, 1);
    return ENI_OK;
}

static const eni_stimulator_ops_t ts_stim_ops = {
    .name = "ts_stim",
    .stimulate = ts_stimulate,
};

typedef struct {
    int      id;
    int      ok;
    int      blocked;
    int      not_found;
    int      other;
} fb_worker_t;

/* Even calls ask for the rule's intent, odd calls for an intent no rule
 * has. Each thread uses its own increasing clock, far from 0. */
static void *fb_eval_thread(void *arg)
{
    fb_worker_t *w = (fb_worker_t *)arg;
    eni_event_t in, out;
    start_wait();
    for (int i = 0; i < FB_PER_THREAD; i++) {
        eni_event_init(&in, ENI_EVENT_INTENT, "ts");
        eni_event_set_intent(&in, (i % 2 == 0) ? "grip" : "no_rule", 0.9f);
        uint64_t now = 1000000u + (uint64_t)w->id * 100000u + (uint64_t)i * 200u;
        eni_status_t rc = eni_fw_feedback_evaluate(&g_ts_fb, &in, &out, now);
        if (rc == ENI_OK) w->ok++;
        else if (rc == ENI_ERR_PERMISSION) w->blocked++;
        else if (rc == ENI_ERR_NOT_FOUND) w->not_found++;
        else w->other++;
    }
    return NULL;
}

/* Which matched calls the rate limit lets through depends on the order the
 * threads run in, but the books always balance: every call is evaluated
 * once, every unmatched call is NOT_FOUND, every matched call is either
 * delivered (once, to the output) or blocked. */
static void test_feedback_concurrent_evaluate(void)
{
    TEST(feedback_concurrent_evaluate);
    static eni_stimulator_t stim;
    eni_stim_params_t resp;
    fb_worker_t w[NTHREADS];
    eni_thread_t t[NTHREADS];
    int started = 0, ok = 0, blocked = 0, not_found = 0, other = 0;
    memset(&stim, 0, sizeof(stim));
    stim.ops = &ts_stim_ops;
    memset(&resp, 0, sizeof(resp));
    resp.type = ENI_STIM_HAPTIC;
    resp.amplitude = 0.5f;
    resp.duration_ms = 10;
    resp.frequency_hz = 100.0f;
    eni_atomic_init(&g_ts_stim_calls, 0);

    CHECK(eni_fw_feedback_init(&g_ts_fb, NULL, 1.0f, 100) == ENI_OK);
    CHECK(eni_fw_feedback_add_output(&g_ts_fb, &stim) == ENI_OK);
    CHECK(eni_fw_feedback_add_rule(&g_ts_fb, "grip", 0.5f, &resp, ENI_FW_ADAPT_NONE, 0.0f) == ENI_OK);
    start_close();
    for (int i = 0; i < NTHREADS; i++) {
        memset(&w[i], 0, sizeof(w[i]));
        w[i].id = i;
        if (eni_thread_create(&t[i], fb_eval_thread, &w[i]) == ENI_OK) started++;
    }
    start_open();
    for (int i = 0; i < started; i++) {
        eni_thread_join(&t[i], NULL);
        ok += w[i].ok;
        blocked += w[i].blocked;
        not_found += w[i].not_found;
        other += w[i].other;
    }
    uint64_t evaluations = g_ts_fb.evaluations;
    uint64_t delivered = g_ts_fb.stimulations_delivered;
    uint64_t blocked_count = g_ts_fb.stimulations_blocked;
    uint64_t triggers = g_ts_fb.rules[0].trigger_count;
    eni_fw_feedback_shutdown(&g_ts_fb);

    const int total = NTHREADS * FB_PER_THREAD;
    CHECK(started == NTHREADS);
    CHECK(other == 0);
    CHECK(evaluations == (uint64_t)total);
    CHECK(not_found == total / 2);
    CHECK(ok + blocked == total / 2);
    CHECK(ok >= 1);
    CHECK(delivered == (uint64_t)ok);
    CHECK(triggers == (uint64_t)ok);
    CHECK(blocked_count == (uint64_t)blocked);
    CHECK(eni_atomic_load(&g_ts_stim_calls) == ok);
    PASS();
}
#endif /* ENI_HAS_STIMULATOR */

int main(void)
{
    /* Unbuffered, so a test that hangs (a lost wake-up) is named in the log
     * when ctest kills it. */
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== Thread Safety Tests ===\n");
    test_mutex_basic();
    test_mutex_trylock();
    test_condvar_basic();
    test_condvar_timedwait();
    test_atomics();
    test_thread_create_join();
    test_log_lines_do_not_mix();
    test_stream_bus_threadsafe();
    test_mutex_excludes_writers();
    test_condvar_handoff();
    test_condvar_broadcast_wakes_all();
    test_thread_join_retval();
    test_health_concurrent_register();
    test_health_concurrent_tick();
#ifdef ENI_HAS_DSP
    test_signal_processor_shared_channel();
    test_signal_processor_own_channels();
#endif
#ifdef ENI_HAS_DECODER
    test_decoder_concurrent_process_and_swap();
#endif
#ifdef ENI_HAS_STIMULATOR
    test_feedback_concurrent_evaluate();
#endif
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return tests_failed > 0 ? 1 : 0;
}
