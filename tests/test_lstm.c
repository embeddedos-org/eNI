// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the LSTM cell (common/nn/src/lstm.c): argument checks, weight
 * loading and layout, the gate equations against hand-worked values and a
 * straightforward reference over several time steps, the activation clamps,
 * and state reset.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni/lstm.h"

static int passed = 0;
static int failed = 0;

#define ASSERT(cond)                                                    \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            failed++;                                                   \
            return;                                                     \
        }                                                               \
    } while (0)
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

static int near(float a, float b) { return fabsf(a - b) < 1e-5f; }

/* The cell holds about 200 KiB of weights: keep it static. */
static eni_lstm_t lstm;
static eni_lstm_t zeroed; /* never initialised */

static float sig(float x) { return 1.0f / (1.0f + expf(-x)); }

/* Weights in the layout eni_lstm_set_weights() takes: W [H][I], U [H][H]. */
#define TH 3
#define TI 2
static float Wf[TH * TI], Wi[TH * TI], Wo[TH * TI], Wc[TH * TI];
static float Uf[TH * TH], Ui[TH * TH], Uo[TH * TH], Uc[TH * TH];
static float bf[TH], bi[TH], bo[TH], bc[TH];

/* One reference step, written out gate by gate. Inputs are kept small so
 * no pre-activation reaches the +-10 clamps. */
static void ref_step(const float *x, float *h, float *c)
{
    float hn[TH], cn[TH];
    for (int j = 0; j < TH; j++) {
        float f = bf[j], i = bi[j], o = bo[j], g = bc[j];
        for (int k = 0; k < TI; k++) {
            f += Wf[j * TI + k] * x[k];
            i += Wi[j * TI + k] * x[k];
            o += Wo[j * TI + k] * x[k];
            g += Wc[j * TI + k] * x[k];
        }
        for (int k = 0; k < TH; k++) {
            f += Uf[j * TH + k] * h[k];
            i += Ui[j * TH + k] * h[k];
            o += Uo[j * TH + k] * h[k];
            g += Uc[j * TH + k] * h[k];
        }
        cn[j] = sig(f) * c[j] + sig(i) * tanhf(g);
        hn[j] = sig(o) * tanhf(cn[j]);
    }
    memcpy(h, hn, sizeof(hn));
    memcpy(c, cn, sizeof(cn));
}

/* Fixed weights in [-0.5, 0.5], different for every array. */
static void fill_weights(void)
{
    float *arrs[] = { Wf, Wi, Wo, Wc, Uf, Ui, Uo, Uc, bf, bi, bo, bc };
    int lens[] = { TH * TI, TH * TI, TH * TI, TH * TI, TH * TH, TH * TH,
                   TH * TH, TH * TH, TH, TH, TH, TH };
    uint32_t s = 12345u;
    for (int a = 0; a < 12; a++) {
        for (int n = 0; n < lens[a]; n++) {
            s = s * 1103515245u + 12345u;
            arrs[a][n] = (float)((s >> 16) % 1001u) / 1000.0f - 0.5f;
        }
    }
}

static int set_all(void)
{
    return eni_lstm_set_weights(&lstm, Wf, Wi, Wo, Wc, Uf, Ui, Uo, Uc,
                                bf, bi, bo, bc);
}

static void test_init_arguments(void)
{
    ASSERT(eni_lstm_init(NULL, 1, 1) == -1);
    ASSERT(eni_lstm_init(&lstm, 0, 1) == -2);
    ASSERT(eni_lstm_init(&lstm, ENI_LSTM_MAX_INPUT + 1, 1) == -2);
    ASSERT(eni_lstm_init(&lstm, 1, 0) == -2);
    ASSERT(eni_lstm_init(&lstm, 1, ENI_LSTM_MAX_HIDDEN + 1) == -2);
    ASSERT(eni_lstm_init(&lstm, ENI_LSTM_MAX_INPUT, ENI_LSTM_MAX_HIDDEN) == 0);

    /* init clears weights and state left from earlier use */
    lstm.Wf[0] = 1.0f;
    lstm.h[0] = 1.0f;
    lstm.c[0] = 1.0f;
    ASSERT(eni_lstm_init(&lstm, 2, 3) == 0);
    ASSERT(lstm.Wf[0] == 0.0f && lstm.h[0] == 0.0f && lstm.c[0] == 0.0f);
    ASSERT(lstm.input_size == 2 && lstm.hidden_size == 3 && lstm.initialised);
    PASS("init_arguments");
}

static void test_uninitialised_and_null(void)
{
    float x[1] = { 1.0f }, h[1];

    ASSERT(eni_lstm_forward(NULL, x, h) == -1);
    ASSERT(eni_lstm_init(&lstm, 1, 1) == 0);
    ASSERT(eni_lstm_forward(&lstm, NULL, h) == -1);
    ASSERT(eni_lstm_forward(&zeroed, x, h) == -3);

    ASSERT(eni_lstm_reset_state(NULL) == -1);
    ASSERT(eni_lstm_reset_state(&zeroed) == -3);

    ASSERT(eni_lstm_set_weights(NULL, x, x, x, x, x, x, x, x, x, x, x, x) == -1);
    ASSERT(eni_lstm_set_weights(&zeroed, x, x, x, x, x, x, x, x, x, x, x, x) == -3);
    ASSERT(zeroed.Wf[0] == 0.0f);
    PASS("uninitialised_and_null");
}

/* Zero weights: every gate is sigmoid(0) = 0.5, the candidate tanh(0) = 0,
 * so the state stays 0. */
static void test_zero_weights_stay_zero(void)
{
    float x[2] = { 3.0f, -2.0f }, h[3] = { 9, 9, 9 };

    ASSERT(eni_lstm_init(&lstm, 2, 3) == 0);
    for (int t = 0; t < 3; t++) {
        ASSERT(eni_lstm_forward(&lstm, x, h) == 0);
        for (int j = 0; j < 3; j++) ASSERT(h[j] == 0.0f && lstm.c[j] == 0.0f);
    }
    PASS("zero_weights_stay_zero");
}

/* H = I = 1, all four W = 1, x = 1, starting from 0:
 * f = i = o = sigmoid(1), g = tanh(1), c1 = sigmoid(1) * tanh(1),
 * h1 = sigmoid(1) * tanh(c1). Second step x = 0 with U = 1:
 * pre-activations are h1, c2 = sigmoid(h1) * c1 + sigmoid(h1) * tanh(h1). */
static void test_worked_example(void)
{
    float one = 1.0f, x1 = 1.0f, x0 = 0.0f, h;

    ASSERT(eni_lstm_init(&lstm, 1, 1) == 0);
    ASSERT(eni_lstm_set_weights(&lstm, &one, &one, &one, &one,
                                &one, &one, &one, &one,
                                NULL, NULL, NULL, NULL) == 0);
    ASSERT(eni_lstm_forward(&lstm, &x1, &h) == 0);
    float c1 = sig(1.0f) * tanhf(1.0f);
    float h1 = sig(1.0f) * tanhf(c1);
    ASSERT(near(lstm.c[0], c1));
    ASSERT(near(h, h1));
    ASSERT(lstm.h[0] == h);

    ASSERT(eni_lstm_forward(&lstm, &x0, &h) == 0);
    float c2 = sig(h1) * c1 + sig(h1) * tanhf(h1);
    float h2 = sig(h1) * tanhf(c2);
    ASSERT(near(lstm.c[0], c2));
    ASSERT(near(h, h2));
    PASS("worked_example");
}

/* H = 3, I = 2, fixed weights, eight steps against the reference. */
static void test_matches_reference(void)
{
    float h_ref[TH] = { 0 }, c_ref[TH] = { 0 }, h[TH];

    fill_weights();
    ASSERT(eni_lstm_init(&lstm, TI, TH) == 0);
    ASSERT(set_all() == 0);
    for (int t = 0; t < 8; t++) {
        float x[TI] = { 0.3f * (float)t - 1.0f, 0.5f - 0.2f * (float)t };
        ref_step(x, h_ref, c_ref);
        ASSERT(eni_lstm_forward(&lstm, x, h) == 0);
        for (int j = 0; j < TH; j++) {
            ASSERT(near(h[j], h_ref[j]));
            ASSERT(near(lstm.c[j], c_ref[j]));
        }
    }
    PASS("matches_reference");
}

/* Pre-activations beyond +-10 saturate exactly: sigmoid to 0 or 1, tanh to
 * -1 or 1. Biases only, H = I = 1. */
static void test_activation_clamps(void)
{
    float x = 0.0f, h;
    float big = 11.0f, small = -11.0f;

    ASSERT(eni_lstm_init(&lstm, 1, 1) == 0);
    /* forget 0, input 1, candidate 1, output 1: c = 1 exactly */
    ASSERT(eni_lstm_set_weights(&lstm, NULL, NULL, NULL, NULL,
                                NULL, NULL, NULL, NULL,
                                &small, &big, &big, &big) == 0);
    ASSERT(eni_lstm_forward(&lstm, &x, &h) == 0);
    ASSERT(lstm.c[0] == 1.0f);
    ASSERT(h == tanhf(1.0f));

    /* forget 1, input 0: the cell keeps exactly 1 */
    ASSERT(eni_lstm_set_weights(&lstm, NULL, NULL, NULL, NULL,
                                NULL, NULL, NULL, NULL,
                                &big, &small, NULL, NULL) == 0);
    for (int t = 0; t < 5; t++) {
        ASSERT(eni_lstm_forward(&lstm, &x, &h) == 0);
        ASSERT(lstm.c[0] == 1.0f);
    }

    /* candidate -1 with forget 0, input 1: c = -1 exactly */
    ASSERT(eni_lstm_set_weights(&lstm, NULL, NULL, NULL, NULL,
                                NULL, NULL, NULL, NULL,
                                &small, &big, NULL, &small) == 0);
    ASSERT(eni_lstm_forward(&lstm, &x, &h) == 0);
    ASSERT(lstm.c[0] == -1.0f);

    /* output gate 0: h = 0 whatever the cell */
    ASSERT(eni_lstm_set_weights(&lstm, NULL, NULL, NULL, NULL,
                                NULL, NULL, NULL, NULL,
                                NULL, NULL, &small, NULL) == 0);
    ASSERT(eni_lstm_forward(&lstm, &x, &h) == 0);
    ASSERT(h == 0.0f);
    PASS("activation_clamps");
}

/* Pre-activations just inside the clamp follow the curve. */
static void test_inside_clamp_not_saturated(void)
{
    float x = 0.0f, h;
    float nine = 9.0f, big = 11.0f, small = -11.0f;

    ASSERT(eni_lstm_init(&lstm, 1, 1) == 0);
    /* forget 0, input sigmoid(9), candidate 1, output 1 */
    ASSERT(eni_lstm_set_weights(&lstm, NULL, NULL, NULL, NULL,
                                NULL, NULL, NULL, NULL,
                                &small, &nine, &big, &big) == 0);
    ASSERT(eni_lstm_forward(&lstm, &x, &h) == 0);
    ASSERT(lstm.c[0] < 1.0f);
    ASSERT(near(lstm.c[0], sig(9.0f)));
    PASS("inside_clamp_not_saturated");
}

/* h_out may be NULL or alias the cell's own h. */
static void test_output_buffer(void)
{
    float x[TI] = { 0.4f, -0.7f }, h[TH];

    fill_weights();
    ASSERT(eni_lstm_init(&lstm, TI, TH) == 0);
    ASSERT(set_all() == 0);
    ASSERT(eni_lstm_forward(&lstm, x, NULL) == 0);
    memcpy(h, lstm.h, sizeof(h));
    ASSERT(h[0] != 0.0f);

    ASSERT(eni_lstm_reset_state(&lstm) == 0);
    ASSERT(eni_lstm_forward(&lstm, x, lstm.h) == 0);
    for (int j = 0; j < TH; j++) ASSERT(lstm.h[j] == h[j]);
    PASS("output_buffer");
}

/* reset_state zeroes h and c and keeps the weights: the next step equals
 * the first step of a fresh cell. */
static void test_reset_state(void)
{
    float x[TI] = { 0.2f, 0.9f }, first[TH], h[TH];

    fill_weights();
    ASSERT(eni_lstm_init(&lstm, TI, TH) == 0);
    ASSERT(set_all() == 0);
    ASSERT(eni_lstm_forward(&lstm, x, first) == 0);
    ASSERT(eni_lstm_forward(&lstm, x, h) == 0);
    ASSERT(h[0] != first[0]);

    ASSERT(eni_lstm_reset_state(&lstm) == 0);
    for (int j = 0; j < ENI_LSTM_MAX_HIDDEN; j++) {
        ASSERT(lstm.h[j] == 0.0f && lstm.c[j] == 0.0f);
    }
    ASSERT(lstm.Wf[0] == Wf[0] && lstm.bc[TH - 1] == bc[TH - 1]);
    ASSERT(eni_lstm_forward(&lstm, x, h) == 0);
    for (int j = 0; j < TH; j++) ASSERT(h[j] == first[j]);
    PASS("reset_state");
}

/* set_weights copies H*I, H*H and H values row-major into the start of each
 * array, leaves the rest alone, and skips a NULL pointer. */
static void test_set_weights_layout(void)
{
    fill_weights();
    ASSERT(eni_lstm_init(&lstm, TI, TH) == 0);
    lstm.Wf[TH * TI] = 7.0f;
    lstm.Uc[TH * TH] = 7.0f;
    lstm.bo[TH] = 7.0f;
    ASSERT(set_all() == 0);
    for (int n = 0; n < TH * TI; n++) {
        ASSERT(lstm.Wf[n] == Wf[n] && lstm.Wi[n] == Wi[n]);
        ASSERT(lstm.Wo[n] == Wo[n] && lstm.Wc[n] == Wc[n]);
    }
    for (int n = 0; n < TH * TH; n++) {
        ASSERT(lstm.Uf[n] == Uf[n] && lstm.Ui[n] == Ui[n]);
        ASSERT(lstm.Uo[n] == Uo[n] && lstm.Uc[n] == Uc[n]);
    }
    for (int n = 0; n < TH; n++) {
        ASSERT(lstm.bf[n] == bf[n] && lstm.bi[n] == bi[n]);
        ASSERT(lstm.bo[n] == bo[n] && lstm.bc[n] == bc[n]);
    }
    ASSERT(lstm.Wf[TH * TI] == 7.0f);
    ASSERT(lstm.Uc[TH * TH] == 7.0f);
    ASSERT(lstm.bo[TH] == 7.0f);

    /* NULL keeps what is loaded */
    float zeros[TH * TH] = { 0 };
    ASSERT(eni_lstm_set_weights(&lstm, NULL, zeros, NULL, NULL,
                                NULL, NULL, NULL, zeros,
                                NULL, NULL, zeros, NULL) == 0);
    ASSERT(lstm.Wf[1] == Wf[1] && lstm.Wi[1] == 0.0f);
    ASSERT(lstm.Uf[1] == Uf[1] && lstm.Uc[1] == 0.0f);
    ASSERT(lstm.bi[1] == bi[1] && lstm.bo[1] == 0.0f);
    PASS("set_weights_layout");
}

/* Each hidden unit only reads its own row: with only unit 1's candidate
 * bias set, units 0 and 2 stay 0. */
static void test_units_independent(void)
{
    float x[TI] = { 1.0f, 1.0f }, h[TH];
    float b[TH] = { 0.0f, 0.5f, 0.0f };

    ASSERT(eni_lstm_init(&lstm, TI, TH) == 0);
    ASSERT(eni_lstm_set_weights(&lstm, NULL, NULL, NULL, NULL,
                                NULL, NULL, NULL, NULL,
                                NULL, NULL, NULL, b) == 0);
    ASSERT(eni_lstm_forward(&lstm, x, h) == 0);
    ASSERT(h[0] == 0.0f && h[2] == 0.0f);
    ASSERT(near(lstm.c[1], 0.5f * tanhf(0.5f)));
    PASS("units_independent");
}

int main(void)
{
    printf("=== LSTM cell tests ===\n");
    test_init_arguments();
    test_uninitialised_and_null();
    test_zero_weights_stay_zero();
    test_worked_example();
    test_matches_reference();
    test_activation_clamps();
    test_inside_clamp_not_saturated();
    test_output_buffer();
    test_reset_state();
    test_set_weights_layout();
    test_units_independent();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
