// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Tests for the framework signal processor's band-pass filter
 * (framework/src/signal_processor.c, ENI_FW_FILTER_BANDPASS).
 *
 * A band-pass from low_hz to high_hz must pass the band: -3 dB (gain 0.7071)
 * at both edges, unity gain at its centre, more than 0.7071 inside the band
 * and less outside it, at any sample rate, near Nyquist included. The
 * filter was given its bandwidth in radians where the formula wanted
 * octaves, and centred on the arithmetic mean, so it only passed a sliver
 * around the middle (the 1-40 Hz example in docs/GETTING_STARTED.md had a
 * gain of 0.016 at 1 Hz and 0.222 at 40 Hz).
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eni_fw/signal_processor.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_SQRT1_2
#define M_SQRT1_2 0.70710678118654752440
#endif

static int passed = 0;
static int failed = 0;

#define CHECK(cond, ...)                                   \
    do {                                                   \
        if (!(cond)) {                                     \
            printf("  FAIL: " __VA_ARGS__);                \
            printf("\n");                                  \
            failed++;                                      \
            return;                                        \
        }                                                  \
    } while (0)
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* The processor holds 256 channels of epochs and filter state: keep it off
 * the stack. */
static eni_fw_signal_processor_t sp;

/* |H(e^jw)| of the filter's second-order section at frequency hz. */
static double response(const eni_fw_filter_t *f, double hz, double fs)
{
    double w = 2.0 * M_PI * hz / fs;
    double nr = 0, ni = 0, dr = 0, di = 0;
    for (int k = 0; k < 3; k++) {
        double b = (double)f->coeffs_b[k], a = (double)f->coeffs_a[k];
        nr += b * cos(-w * k);
        ni += b * sin(-w * k);
        dr += a * cos(-w * k);
        di += a * sin(-w * k);
    }
    return sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
}

static int setup(uint32_t fs, float lo, float hi)
{
    eni_fw_filter_config_t bp = { ENI_FW_FILTER_BANDPASS, lo, hi, 2 };
    eni_fw_signal_processor_shutdown(&sp);
    if (eni_fw_signal_processor_init(&sp, 1, 512, fs, 1e9f) != ENI_OK) return -1;
    return eni_fw_signal_processor_add_filter(&sp, &bp) == ENI_OK ? 0 : -1;
}

/* Bands an EEG pipeline asks for, at common sample rates; the first is the
 * docs/GETTING_STARTED.md example. */
static const struct { uint32_t fs; float lo, hi; } bands[] = {
    { 512, 1.0f, 40.0f }, { 250, 8.0f, 13.0f }, { 250, 8.0f, 30.0f },
    { 256, 0.5f, 45.0f }, { 500, 13.0f, 30.0f }, { 1000, 4.0f, 8.0f },
    /* high edges close to Nyquist */
    { 250, 30.0f, 100.0f }, { 250, 1.0f, 120.0f }, { 250, 0.5f, 100.0f },
    { 100, 1.0f, 40.0f }, { 1000, 0.5f, 300.0f },
};
#define NBANDS (sizeof(bands) / sizeof(bands[0]))

/* Where a bilinear band-pass peaks: the centre of the prewarped edges. */
static double centre_hz(double lo, double hi, double fs)
{
    double wc = sqrt(tan(M_PI * lo / fs) * tan(M_PI * hi / fs));
    return fs / M_PI * atan(wc);
}

static void test_edges_are_minus_3db(void)
{
    for (size_t i = 0; i < NBANDS; i++) {
        double fs = bands[i].fs, lo = (double)bands[i].lo, hi = (double)bands[i].hi;
        CHECK(setup(bands[i].fs, bands[i].lo, bands[i].hi) == 0, "%g-%g Hz: setup failed", lo, hi);
        const eni_fw_filter_t *f = &sp.filters[0];
        double g_lo = response(f, lo, fs);
        double g_hi = response(f, hi, fs);
        CHECK(fabs(g_lo - M_SQRT1_2) < 0.02 && fabs(g_hi - M_SQRT1_2) < 0.02,
              "%g-%g Hz @ %g Hz: gain %.3f at %g Hz and %.3f at %g Hz, want 0.707 at both edges",
              lo, hi, fs, g_lo, lo, g_hi, hi);
        double g_c = response(f, centre_hz(lo, hi, fs), fs);
        CHECK(fabs(g_c - 1.0) < 0.01, "%g-%g Hz @ %g Hz: gain %.3f at the centre, want 1", lo, hi, fs, g_c);
        /* inside the band (log-spaced) above -3 dB, outside it below */
        for (int k = 1; k < 10; k++) {
            double hz = lo * pow(hi / lo, k / 10.0);
            double g = response(f, hz, fs);
            CHECK(g > M_SQRT1_2, "%g-%g Hz @ %g Hz: gain %.3f at %g Hz, inside the band", lo, hi, fs, g, hz);
        }
        double below = lo / 2.0, above = hi + (fs / 2.0 - hi) / 2.0;
        CHECK(response(f, below, fs) < M_SQRT1_2 && response(f, above, fs) < M_SQRT1_2,
              "%g-%g Hz @ %g Hz: passes %g Hz or %g Hz, outside the band", lo, hi, fs, below, above);
    }
    PASS("edges_are_minus_3db");
}

/* Bands whose lower edge fits many periods into one 512-sample epoch. */
static const struct { uint32_t fs; float lo, hi; } sine_bands[] = {
    { 250, 8.0f, 13.0f }, { 250, 8.0f, 30.0f }, { 500, 13.0f, 30.0f }, { 512, 20.0f, 40.0f },
};
#define NSINE (sizeof(sine_bands) / sizeof(sine_bands[0]))

/* The same through the public processing path: a sine at each edge comes out
 * of the filter chain at about 0.707 of its amplitude. */
static void test_sines_through_process(void)
{
    for (size_t i = 0; i < NSINE; i++) {
        double fs = sine_bands[i].fs;
        double freqs[2] = { (double)sine_bands[i].lo, (double)sine_bands[i].hi };
        for (int e = 0; e < 2; e++) {
            CHECK(setup(sine_bands[i].fs, sine_bands[i].lo, sine_bands[i].hi) == 0, "setup failed");
            eni_dsp_features_t feat;
            /* 511 samples: one short of the epoch, so it stays readable. */
            for (int n = 0; n < 511; n++) {
                float x = (float)sin(2.0 * M_PI * freqs[e] * n / fs);
                eni_fw_signal_processor_process(&sp, &x, 1, 0, &feat);
            }
            /* Peak over the last 128 samples (at least 3 periods), once the
             * start-up transient has died away. */
            int span = 128;
            double peak = 0;
            for (int n = 511 - span; n < 511; n++) {
                double v = fabs((double)sp.epochs[0].samples[n]);
                if (v > peak) peak = v;
            }
            CHECK(fabs(peak - M_SQRT1_2) < 0.1,
                  "%g-%g Hz @ %g Hz: a %g Hz sine comes out at %.3f, want about 0.707",
                  (double)sine_bands[i].lo, (double)sine_bands[i].hi, fs, freqs[e], peak);
        }
    }
    PASS("sines_through_process");
}

static void test_invalid_band_refused(void)
{
    eni_fw_signal_processor_shutdown(&sp);
    CHECK(eni_fw_signal_processor_init(&sp, 1, 512, 250, 1e9f) == ENI_OK, "init failed");
    eni_fw_filter_config_t zero_low = { ENI_FW_FILTER_BANDPASS, 0.0f, 40.0f, 2 };
    eni_fw_filter_config_t inverted = { ENI_FW_FILTER_BANDPASS, 30.0f, 8.0f, 2 };
    eni_fw_filter_config_t nyquist  = { ENI_FW_FILTER_BANDPASS, 8.0f, 125.0f, 2 };
    CHECK(eni_fw_signal_processor_add_filter(&sp, &zero_low) == ENI_ERR_INVALID, "low_hz 0 accepted");
    CHECK(eni_fw_signal_processor_add_filter(&sp, &inverted) == ENI_ERR_INVALID, "low_hz > high_hz accepted");
    CHECK(eni_fw_signal_processor_add_filter(&sp, &nyquist) == ENI_ERR_INVALID, "high_hz at Nyquist accepted");
    CHECK(sp.filter_count == 0, "a refused filter was added");
    eni_fw_filter_config_t notch = { ENI_FW_FILTER_NOTCH, 50.0f, 0.0f, 2 };
    CHECK(eni_fw_signal_processor_add_filter(&sp, &notch) == ENI_OK, "notch refused");
    PASS("invalid_band_refused");
}

/* A filter that cannot be built from its configuration is refused instead of
 * turning the signal into NaN or silence. */
static void test_invalid_single_frequency_refused(void)
{
    static const struct {
        const char *what;
        eni_fw_filter_config_t cfg;
        eni_status_t want;
    } cases[] = {
        { "low-pass without high_hz",  { ENI_FW_FILTER_LOWPASS,  40.0f, 0.0f, 2 },   ENI_ERR_INVALID },
        { "low-pass with NaN high_hz", { ENI_FW_FILTER_LOWPASS,  0.0f, NAN, 2 },     ENI_ERR_INVALID },
        { "high-pass without low_hz",  { ENI_FW_FILTER_HIGHPASS, 0.0f, 40.0f, 2 },   ENI_ERR_INVALID },
        { "notch without low_hz",      { ENI_FW_FILTER_NOTCH,    0.0f, 50.0f, 2 },   ENI_ERR_INVALID },
        { "notch above Nyquist",       { ENI_FW_FILTER_NOTCH,    200.0f, 0.0f, 2 },  ENI_ERR_INVALID },
        { "custom filter",             { ENI_FW_FILTER_CUSTOM,   1.0f, 40.0f, 2 },   ENI_ERR_UNSUPPORTED },
        { "low-pass at 40 Hz",         { ENI_FW_FILTER_LOWPASS,  0.0f, 40.0f, 1 },   ENI_OK },
        { "high-pass at 1 Hz",         { ENI_FW_FILTER_HIGHPASS, 1.0f, 0.0f, 1 },    ENI_OK },
    };
    eni_fw_signal_processor_shutdown(&sp);
    CHECK(eni_fw_signal_processor_init(&sp, 1, 512, 250, 1e9f) == ENI_OK, "init failed");
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eni_status_t rc = eni_fw_signal_processor_add_filter(&sp, &cases[i].cfg);
        CHECK(rc == cases[i].want, "%s: got %s, want %s", cases[i].what,
              eni_status_str(rc), eni_status_str(cases[i].want));
    }
    CHECK(sp.filter_count == 2, "%d filters added, want 2", sp.filter_count);
    PASS("invalid_single_frequency_refused");
}

int main(void)
{
    printf("=== framework band-pass tests ===\n");
    test_edges_are_minus_3db();
    test_sines_through_process();
    test_invalid_band_refused();
    test_invalid_single_frequency_refused();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
