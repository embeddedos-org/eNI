// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Tests for common/hal/src/hal.c (HAL registry and dispatch) and
// common/hal/src/hal_stub.c (stub backend), through eni/hal.h.
// Covers: init, register (first backend active, ERR_FULL at
//         ENI_HAL_MAX_BACKENDS), select, every dispatch wrapper passing its
//         arguments and the backend's ctx and returning the backend's status,
//         the NOT_INIT / ERR_NULL guards, and the stub backend's data and
//         tick counter.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "eni/hal.h"

/* hal_stub.c defines these, but eni/hal.h does not declare them yet. */
extern const eni_hal_ops_t eni_hal_stub_ops;
eni_hal_status_t eni_hal_register_stub(eni_hal_t *hal);

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST %-44s ", #name); \
    } while (0)

#define PASS() \
    do { \
        tests_passed++; \
        printf("[PASS]\n"); \
    } while (0)

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            tests_failed++; \
            printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return; \
        } \
    } while (0)

/* ---------- recording backend ---------- */

/* Each backend instance records the last call made through it and returns
 * the status the test sets. */
typedef struct {
    const char       *last_op;
    int               calls;
    uint32_t          a, b, c, d;   /* integer arguments, in order */
    const void       *ptr0;
    void             *ptr1;
    bool              flag;
    eni_hal_status_t  ret;
    uint64_t          tick;
} rec_ctx_t;

static void rec(rec_ctx_t *r, const char *op)
{
    r->last_op = op;
    r->calls++;
}

static eni_hal_status_t rec_spi(void *ctx, uint8_t bus, const uint8_t *tx,
                                uint8_t *rx, uint32_t len)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "spi_transfer");
    r->a = bus; r->ptr0 = tx; r->ptr1 = rx; r->b = len;
    return r->ret;
}

static eni_hal_status_t rec_i2c_read(void *ctx, uint8_t bus, uint8_t addr,
                                     uint8_t *data, uint32_t len)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "i2c_read");
    r->a = bus; r->b = addr; r->ptr1 = data; r->c = len;
    return r->ret;
}

static eni_hal_status_t rec_i2c_write(void *ctx, uint8_t bus, uint8_t addr,
                                      const uint8_t *data, uint32_t len)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "i2c_write");
    r->a = bus; r->b = addr; r->ptr0 = data; r->c = len;
    return r->ret;
}

static eni_hal_status_t rec_gpio_set(void *ctx, uint32_t pin, bool value)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "gpio_set");
    r->a = pin; r->flag = value;
    return r->ret;
}

static eni_hal_status_t rec_gpio_get(void *ctx, uint32_t pin, bool *value)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "gpio_get");
    r->a = pin; r->ptr1 = value;
    if (value) *value = true;
    return r->ret;
}

static eni_hal_status_t rec_uart_send(void *ctx, uint8_t port,
                                      const uint8_t *data, uint32_t len)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "uart_send");
    r->a = port; r->ptr0 = data; r->b = len;
    return r->ret;
}

static eni_hal_status_t rec_uart_recv(void *ctx, uint8_t port, uint8_t *data,
                                      uint32_t len, uint32_t timeout_ms)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "uart_recv");
    r->a = port; r->ptr1 = data; r->b = len; r->c = timeout_ms;
    return r->ret;
}

static eni_hal_status_t rec_adc_read(void *ctx, uint8_t channel, uint16_t *value)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "adc_read");
    r->a = channel; r->ptr1 = value;
    if (value) *value = 0xABC;
    return r->ret;
}

static eni_hal_status_t rec_delay_ms(void *ctx, uint32_t ms)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "delay_ms");
    r->a = ms;
    return r->ret;
}

static uint64_t rec_get_tick_us(void *ctx)
{
    rec_ctx_t *r = (rec_ctx_t *)ctx;
    rec(r, "get_tick_us");
    return r->tick;
}

static const eni_hal_ops_t rec_ops = {
    .spi_transfer = rec_spi,
    .i2c_read     = rec_i2c_read,
    .i2c_write    = rec_i2c_write,
    .gpio_set     = rec_gpio_set,
    .gpio_get     = rec_gpio_get,
    .uart_send    = rec_uart_send,
    .uart_recv    = rec_uart_recv,
    .adc_read     = rec_adc_read,
    .delay_ms     = rec_delay_ms,
    .get_tick_us  = rec_get_tick_us,
    .name         = "rec",
};

/* A backend that implements nothing. */
static const eni_hal_ops_t empty_ops = { .name = "empty" };

/* ---------- init / register / select ---------- */

static void test_init(void)
{
    TEST(init);
    eni_hal_t hal;
    memset(&hal, 0x5A, sizeof(hal));            /* dirty memory */
    CHECK(eni_hal_init(NULL) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(hal.initialised);
    CHECK(hal.num_backends == 0);
    CHECK(hal.active_idx == 0);
    for (int i = 0; i < ENI_HAL_MAX_BACKENDS; i++) {
        CHECK(hal.backends[i].ops == NULL);
        CHECK(!hal.backends[i].active);
    }
    PASS();
}

static void test_register_guards(void)
{
    TEST(register_guards);
    eni_hal_t hal;
    rec_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    memset(&hal, 0, sizeof(hal));               /* never initialised */
    CHECK(eni_hal_register(NULL, &rec_ops, &ctx) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_register(&hal, &rec_ops, &ctx) == ENI_HAL_ERR_NOT_INIT);
    CHECK(hal.num_backends == 0);
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(eni_hal_register(&hal, NULL, &ctx) == ENI_HAL_ERR_NULL);
    CHECK(hal.num_backends == 0);
    PASS();
}

/* The first backend becomes active; later ones do not displace it; the
 * registry holds ENI_HAL_MAX_BACKENDS and refuses the next. */
static void test_register_fills_registry(void)
{
    TEST(register_fills_registry);
    eni_hal_t hal;
    rec_ctx_t ctx[ENI_HAL_MAX_BACKENDS + 1];
    memset(ctx, 0, sizeof(ctx));
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    for (uint32_t i = 0; i < ENI_HAL_MAX_BACKENDS; i++) {
        CHECK(eni_hal_register(&hal, &rec_ops, &ctx[i]) == ENI_HAL_OK);
        CHECK(hal.num_backends == i + 1);
        CHECK(hal.backends[i].ops == &rec_ops);
        CHECK(hal.backends[i].ctx == &ctx[i]);
        CHECK(hal.backends[i].active);
        CHECK(hal.active_idx == 0);
    }
    CHECK(eni_hal_register(&hal, &rec_ops, &ctx[ENI_HAL_MAX_BACKENDS]) == ENI_HAL_ERR_FULL);
    CHECK(hal.num_backends == ENI_HAL_MAX_BACKENDS);

    /* Calls go to the first backend */
    CHECK(eni_hal_delay_ms(&hal, 3) == ENI_HAL_OK);
    CHECK(ctx[0].calls == 1 && ctx[0].a == 3);
    for (int i = 1; i <= ENI_HAL_MAX_BACKENDS; i++) CHECK(ctx[i].calls == 0);
    PASS();
}

static void test_select(void)
{
    TEST(select);
    eni_hal_t hal;
    rec_ctx_t c0, c1;
    memset(&c0, 0, sizeof(c0));
    memset(&c1, 0, sizeof(c1));
    memset(&hal, 0, sizeof(hal));
    CHECK(eni_hal_select(NULL, 0) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_select(&hal, 0) == ENI_HAL_ERR_NOT_INIT);
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(eni_hal_select(&hal, 0) == ENI_HAL_ERR_PARAM);    /* none registered */
    CHECK(eni_hal_register(&hal, &rec_ops, &c0) == ENI_HAL_OK);
    CHECK(eni_hal_register(&hal, &rec_ops, &c1) == ENI_HAL_OK);
    CHECK(eni_hal_select(&hal, 2) == ENI_HAL_ERR_PARAM);    /* == num_backends */
    CHECK(eni_hal_select(&hal, UINT32_MAX) == ENI_HAL_ERR_PARAM);
    CHECK(hal.active_idx == 0);

    CHECK(eni_hal_select(&hal, 1) == ENI_HAL_OK);
    CHECK(hal.active_idx == 1);
    CHECK(eni_hal_gpio_set(&hal, 17, true) == ENI_HAL_OK);
    CHECK(c1.calls == 1 && c0.calls == 0);
    CHECK(eni_hal_select(&hal, 0) == ENI_HAL_OK);
    CHECK(eni_hal_gpio_set(&hal, 18, false) == ENI_HAL_OK);
    CHECK(c0.calls == 1 && c1.calls == 1);
    CHECK(c0.a == 18 && !c0.flag);
    PASS();
}

/* ---------- dispatch ---------- */

/* Every wrapper calls the matching op of the active backend with that
 * backend's ctx and its own arguments, and returns the op's status. */
static void test_dispatch_passes_arguments_and_status(void)
{
    TEST(dispatch_passes_arguments_and_status);
    eni_hal_t hal;
    rec_ctx_t r;
    memset(&r, 0, sizeof(r));
    r.ret = ENI_HAL_ERR_BUSY;                   /* a status only the op returns */
    r.tick = 0x123456789ULL;
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(eni_hal_register(&hal, &rec_ops, &r) == ENI_HAL_OK);

    uint8_t tx[4] = {1, 2, 3, 4}, rx[4] = {0};
    CHECK(eni_hal_spi_transfer(&hal, 2, tx, rx, 4) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "spi_transfer") == 0);
    CHECK(r.a == 2 && r.ptr0 == tx && r.ptr1 == rx && r.b == 4);

    uint8_t buf[8] = {0};
    CHECK(eni_hal_i2c_read(&hal, 1, 0x48, buf, 8) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "i2c_read") == 0);
    CHECK(r.a == 1 && r.b == 0x48 && r.ptr1 == buf && r.c == 8);

    CHECK(eni_hal_i2c_write(&hal, 3, 0x1D, tx, 2) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "i2c_write") == 0);
    CHECK(r.a == 3 && r.b == 0x1D && r.ptr0 == tx && r.c == 2);

    CHECK(eni_hal_gpio_set(&hal, 42, true) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "gpio_set") == 0);
    CHECK(r.a == 42 && r.flag);

    bool level = false;
    CHECK(eni_hal_gpio_get(&hal, 7, &level) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "gpio_get") == 0);
    CHECK(r.a == 7 && r.ptr1 == &level && level);

    CHECK(eni_hal_uart_send(&hal, 5, tx, 3) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "uart_send") == 0);
    CHECK(r.a == 5 && r.ptr0 == tx && r.b == 3);

    CHECK(eni_hal_uart_recv(&hal, 6, buf, 5, 250) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "uart_recv") == 0);
    CHECK(r.a == 6 && r.ptr1 == buf && r.b == 5 && r.c == 250);

    uint16_t adc = 0;
    CHECK(eni_hal_adc_read(&hal, 9, &adc) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "adc_read") == 0);
    CHECK(r.a == 9 && r.ptr1 == &adc && adc == 0xABC);

    CHECK(eni_hal_delay_ms(&hal, 1000) == ENI_HAL_ERR_BUSY);
    CHECK(strcmp(r.last_op, "delay_ms") == 0);
    CHECK(r.a == 1000);

    CHECK(eni_hal_get_tick_us(&hal) == 0x123456789ULL);
    CHECK(strcmp(r.last_op, "get_tick_us") == 0);
    CHECK(r.calls == 10);

    r.ret = ENI_HAL_OK;
    CHECK(eni_hal_delay_ms(&hal, 1) == ENI_HAL_OK);
    PASS();
}

/* A NULL, uninitialised or empty registry has no active backend: every
 * wrapper returns NOT_INIT and get_tick_us returns 0. */
static void test_dispatch_without_backend(void)
{
    TEST(dispatch_without_backend);
    eni_hal_t none, uninit;
    memset(&uninit, 0, sizeof(uninit));
    CHECK(eni_hal_init(&none) == ENI_HAL_OK);   /* no backend registered */
    eni_hal_t *cases[3] = {NULL, &uninit, &none};
    uint8_t b[2] = {0};
    bool v = false;
    uint16_t adc = 0;
    for (int i = 0; i < 3; i++) {
        eni_hal_t *h = cases[i];
        CHECK(eni_hal_spi_transfer(h, 0, b, b, 2) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_i2c_read(h, 0, 0x10, b, 2) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_i2c_write(h, 0, 0x10, b, 2) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_gpio_set(h, 1, true) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_gpio_get(h, 1, &v) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_uart_send(h, 0, b, 2) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_uart_recv(h, 0, b, 2, 10) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_adc_read(h, 0, &adc) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_delay_ms(h, 1) == ENI_HAL_ERR_NOT_INIT);
        CHECK(eni_hal_get_tick_us(h) == 0);
    }
    PASS();
}

/* A backend without an op: the wrapper returns ERR_NULL instead of calling
 * through a NULL pointer; get_tick_us returns 0. */
static void test_dispatch_missing_op(void)
{
    TEST(dispatch_missing_op);
    eni_hal_t hal;
    rec_ctx_t r;
    memset(&r, 0, sizeof(r));
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(eni_hal_register(&hal, &empty_ops, &r) == ENI_HAL_OK);
    uint8_t b[2] = {0};
    bool v = false;
    uint16_t adc = 0;
    CHECK(eni_hal_spi_transfer(&hal, 0, b, b, 2) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_i2c_read(&hal, 0, 0x10, b, 2) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_i2c_write(&hal, 0, 0x10, b, 2) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_gpio_set(&hal, 1, true) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_gpio_get(&hal, 1, &v) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_uart_send(&hal, 0, b, 2) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_uart_recv(&hal, 0, b, 2, 10) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_adc_read(&hal, 0, &adc) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_delay_ms(&hal, 1) == ENI_HAL_ERR_NULL);
    CHECK(eni_hal_get_tick_us(&hal) == 0);

    /* Selecting a complete backend makes the same calls succeed */
    CHECK(eni_hal_register(&hal, &rec_ops, &r) == ENI_HAL_OK);
    CHECK(eni_hal_select(&hal, 1) == ENI_HAL_OK);
    CHECK(eni_hal_delay_ms(&hal, 1) == ENI_HAL_OK);
    CHECK(r.calls == 1);
    PASS();
}

/* ---------- stub backend ---------- */

/* The stub zero-fills every buffer it reads into and reports success. */
static void test_stub_reads_zeros(void)
{
    TEST(stub_reads_zeros);
    eni_hal_t hal;
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(eni_hal_register_stub(&hal) == ENI_HAL_OK);
    CHECK(hal.num_backends == 1);
    CHECK(hal.backends[0].ops == &eni_hal_stub_ops);
    CHECK(hal.backends[0].ctx == NULL);
    CHECK(strcmp(eni_hal_stub_ops.name, "stub") == 0);

    uint8_t tx[4] = {9, 9, 9, 9}, rx[4] = {0xEE, 0xEE, 0xEE, 0xEE};
    CHECK(eni_hal_spi_transfer(&hal, 0, tx, rx, 4) == ENI_HAL_OK);
    for (int i = 0; i < 4; i++) CHECK(rx[i] == 0);
    CHECK(tx[0] == 9);                          /* tx untouched */

    uint8_t buf[3] = {0xEE, 0xEE, 0xEE};
    CHECK(eni_hal_i2c_read(&hal, 0, 0x50, buf, 3) == ENI_HAL_OK);
    for (int i = 0; i < 3; i++) CHECK(buf[i] == 0);

    memset(buf, 0xEE, sizeof(buf));
    CHECK(eni_hal_uart_recv(&hal, 0, buf, 2, 100) == ENI_HAL_OK);
    CHECK(buf[0] == 0 && buf[1] == 0 && buf[2] == 0xEE);   /* only len bytes */

    bool level = true;
    CHECK(eni_hal_gpio_get(&hal, 3, &level) == ENI_HAL_OK);
    CHECK(!level);
    uint16_t adc = 0xFFFF;
    CHECK(eni_hal_adc_read(&hal, 2, &adc) == ENI_HAL_OK);
    CHECK(adc == 0);

    CHECK(eni_hal_i2c_write(&hal, 0, 0x50, tx, 4) == ENI_HAL_OK);
    CHECK(eni_hal_gpio_set(&hal, 3, true) == ENI_HAL_OK);
    CHECK(eni_hal_uart_send(&hal, 0, tx, 4) == ENI_HAL_OK);

    /* NULL buffers and zero lengths are accepted without a write */
    CHECK(eni_hal_spi_transfer(&hal, 0, tx, NULL, 4) == ENI_HAL_OK);
    CHECK(eni_hal_i2c_read(&hal, 0, 0x50, NULL, 0) == ENI_HAL_OK);
    CHECK(eni_hal_uart_recv(&hal, 0, NULL, 4, 0) == ENI_HAL_OK);
    CHECK(eni_hal_gpio_get(&hal, 3, NULL) == ENI_HAL_OK);
    CHECK(eni_hal_adc_read(&hal, 2, NULL) == ENI_HAL_OK);
    PASS();
}

/* get_tick_us counts up by one per call; delay_ms advances it by ms * 1000.
 * The counter is shared by every HAL using the stub, so only differences are
 * checked. */
static void test_stub_tick_counter(void)
{
    TEST(stub_tick_counter);
    eni_hal_t hal;
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(eni_hal_register(&hal, &eni_hal_stub_ops, NULL) == ENI_HAL_OK);
    uint64_t t0 = eni_hal_get_tick_us(&hal);
    uint64_t t1 = eni_hal_get_tick_us(&hal);
    CHECK(t1 == t0 + 1);
    CHECK(eni_hal_delay_ms(&hal, 5) == ENI_HAL_OK);
    uint64_t t2 = eni_hal_get_tick_us(&hal);
    CHECK(t2 == t1 + 1 + 5000);
    CHECK(eni_hal_delay_ms(&hal, 0) == ENI_HAL_OK);
    uint64_t t3 = eni_hal_get_tick_us(&hal);
    CHECK(t3 == t2 + 1);
    PASS();
}

/* The stub and a recording backend in one registry: select moves calls
 * between them. */
static void test_stub_alongside_other_backend(void)
{
    TEST(stub_alongside_other_backend);
    eni_hal_t hal;
    rec_ctx_t r;
    memset(&r, 0, sizeof(r));
    CHECK(eni_hal_init(&hal) == ENI_HAL_OK);
    CHECK(eni_hal_register(&hal, &rec_ops, &r) == ENI_HAL_OK);
    CHECK(eni_hal_register_stub(&hal) == ENI_HAL_OK);
    uint16_t adc = 0;
    CHECK(eni_hal_adc_read(&hal, 1, &adc) == ENI_HAL_OK);
    CHECK(adc == 0xABC && r.calls == 1);
    CHECK(eni_hal_select(&hal, 1) == ENI_HAL_OK);
    CHECK(eni_hal_adc_read(&hal, 1, &adc) == ENI_HAL_OK);
    CHECK(adc == 0 && r.calls == 1);
    PASS();
}

int main(void)
{
    printf("=== HAL registry, dispatch and stub backend tests ===\n");

    test_init();
    test_register_guards();
    test_register_fills_registry();
    test_select();

    test_dispatch_passes_arguments_and_status();
    test_dispatch_without_backend();
    test_dispatch_missing_op();

    test_stub_reads_zeros();
    test_stub_tick_counter();
    test_stub_alongside_other_backend();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
