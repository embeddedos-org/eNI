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

/* ---- The other filter types, the filter chain and per-channel state ----
 *
 * Left out on purpose (open fix PRs change them): the notch's bandwidth
 * (#590; only its null and its unity gain away from the notch, which hold
 * either way, are checked), refusing low-pass / high-pass / notch filters
 * with a missing or out-of-range frequency and the custom type (#588), a
 * sample rate of 0 (#596), what happens when an epoch fills (#216, #578) and
 * artifact rejection (#214). Every run below stays one sample short of the
 * 512-sample epoch, as test_sines_through_process does, and reads the
 * filtered samples from the epoch buffer. */

#define EPOCH 512
#define RUN   (EPOCH - 1)

static int setup_chain(uint32_t fs, int channels, const eni_fw_filter_config_t *cfgs, int n)
{
    eni_fw_signal_processor_shutdown(&sp);
    if (eni_fw_signal_processor_init(&sp, channels, EPOCH, fs, 1e9f) != ENI_OK) return -1;
    for (int i = 0; i < n; i++)
        if (eni_fw_signal_processor_add_filter(&sp, &cfgs[i]) != ENI_OK) return -1;
    return 0;
}

/* Push len samples of x into channel ch one at a time. */
static void feed(int ch, const float *x, int len)
{
    eni_dsp_features_t feat;
    for (int n = 0; n < len; n++)
        eni_fw_signal_processor_process(&sp, &x[n], 1, ch, &feat);
}

static double peak_of(const float *y, int from, int to)
{
    double p = 0;
    for (int n = from; n < to; n++)
        if (fabs((double)y[n]) > p) p = fabs((double)y[n]);
    return p;
}

static void sine(float *x, int len, double hz, double fs, double amp, double offset)
{
    for (int n = 0; n < len; n++)
        x[n] = (float)(offset + amp * sin(2.0 * M_PI * hz * n / fs));
}

static float xbuf[RUN], ybuf[RUN];

/* First-order low-pass at high_hz: unity at DC, falling with frequency,
 * about -3 dB at high_hz when high_hz is well below fs. */
static void test_lowpass_response(void)
{
    eni_fw_filter_config_t lp = { ENI_FW_FILTER_LOWPASS, 0.0f, 10.0f, 1 };
    CHECK(setup_chain(250, 1, &lp, 1) == 0, "setup failed");
    const eni_fw_filter_t *f = &sp.filters[0];
    CHECK(f->n_coeffs == 2, "low-pass has %d coefficients, want 2", f->n_coeffs);
    CHECK(fabs(response(f, 0.0, 250.0) - 1.0) < 1e-6, "DC gain %.6f, want 1", response(f, 0.0, 250.0));
    double g10 = response(f, 10.0, 250.0);
    CHECK(g10 > 0.6 && g10 < 0.75, "gain %.3f at the 10 Hz corner, want about 0.7", g10);
    double prev = 1.0;
    const double hz[] = { 2, 5, 10, 20, 40, 80, 124 };
    for (size_t i = 0; i < sizeof(hz) / sizeof(hz[0]); i++) {
        double g = response(f, hz[i], 250.0);
        CHECK(g < prev, "gain %.3f at %g Hz is not below %.3f", g, hz[i], prev);
        prev = g;
    }
    CHECK(response(f, 100.0, 250.0) < 0.2, "passes 100 Hz: %.3f", response(f, 100.0, 250.0));

    /* Through process: a constant settles at its value, 100 Hz is cut */
    for (int n = 0; n < RUN; n++) xbuf[n] = 1.0f;
    feed(0, xbuf, RUN);
    CHECK(fabs((double)sp.epochs[0].samples[RUN - 1] - 1.0) < 1e-3,
          "DC settles at %.4f, want 1", (double)sp.epochs[0].samples[RUN - 1]);
    CHECK(sp.epochs[0].samples[0] > 0.0f && sp.epochs[0].samples[0] < 0.5f,
          "first output %.3f: a low-pass does not jump to the input", (double)sp.epochs[0].samples[0]);
    eni_fw_signal_processor_reset(&sp);
    sine(xbuf, RUN, 100.0, 250.0, 1.0, 0.0);
    feed(0, xbuf, RUN);
    double p = peak_of(sp.epochs[0].samples, RUN - 100, RUN);
    CHECK(p < 0.2, "a 100 Hz sine comes out at %.3f", p);
    PASS("lowpass_response");
}

/* First-order high-pass at low_hz: zero at DC, close to unity (2a / (1 + a))
 * near Nyquist, about -3 dB at low_hz; removes a DC offset. */
static void test_highpass_response(void)
{
    eni_fw_filter_config_t hp = { ENI_FW_FILTER_HIGHPASS, 1.0f, 0.0f, 1 };
    CHECK(setup_chain(250, 1, &hp, 1) == 0, "setup failed");
    const eni_fw_filter_t *f = &sp.filters[0];
    CHECK(f->n_coeffs == 2, "high-pass has %d coefficients, want 2", f->n_coeffs);
    CHECK(response(f, 0.0, 250.0) < 1e-6, "DC gain %.6f, want 0", response(f, 0.0, 250.0));
    double g1 = response(f, 1.0, 250.0);
    CHECK(g1 > 0.6 && g1 < 0.8, "gain %.3f at the 1 Hz corner, want about 0.7", g1);
    CHECK(response(f, 20.0, 250.0) > 0.98 && response(f, 124.0, 250.0) > 0.98,
          "attenuates the pass band: %.3f at 20 Hz, %.3f at 124 Hz",
          response(f, 20.0, 250.0), response(f, 124.0, 250.0));
    CHECK(response(f, 0.25, 250.0) < 0.3, "passes 0.25 Hz: %.3f", response(f, 0.25, 250.0));

    /* Through process: a 20 Hz sine on a 50-unit offset loses the offset */
    sine(xbuf, RUN, 20.0, 250.0, 1.0, 50.0);
    feed(0, xbuf, RUN);
    double sum = 0;
    for (int n = RUN - 125; n < RUN; n++) sum += (double)sp.epochs[0].samples[n];
    double mean = sum / 125.0;
    double p = peak_of(sp.epochs[0].samples, RUN - 125, RUN);
    CHECK(fabs(mean) < 0.05, "offset left after the high-pass: mean %.4f", mean);
    CHECK(p > 0.95 && p < 1.05, "a 20 Hz sine comes out at %.3f, want about 1", p);
    PASS("highpass_response");
}

/* The notch nulls its frequency and leaves frequencies away from it alone. */
static void test_notch_response(void)
{
    static const struct { uint32_t fs; float hz; } notches[] = { { 250, 50.0f }, { 500, 60.0f }, { 1000, 50.0f } };
    for (size_t i = 0; i < sizeof(notches) / sizeof(notches[0]); i++) {
        double fs = notches[i].fs, f0 = (double)notches[i].hz;
        eni_fw_filter_config_t nf = { ENI_FW_FILTER_NOTCH, notches[i].hz, 0.0f, 2 };
        CHECK(setup_chain(notches[i].fs, 1, &nf, 1) == 0, "setup failed");
        const eni_fw_filter_t *f = &sp.filters[0];
        CHECK(response(f, f0, fs) < 1e-3, "%g Hz notch @ %g Hz: gain %.4f at the notch", f0, fs, response(f, f0, fs));
        CHECK(fabs(response(f, 0.0, fs) - 1.0) < 1e-5, "%g Hz notch: DC gain %.5f", f0, response(f, 0.0, fs));
        CHECK(response(f, f0 / 2.0, fs) > 0.95 && response(f, f0 + (fs / 2.0 - f0) / 2.0, fs) > 0.95,
              "%g Hz notch @ %g Hz attenuates far from the notch", f0, fs);
    }

    /* Through process at 250 Hz: mains goes, a 10 Hz rhythm stays */
    eni_fw_filter_config_t nf = { ENI_FW_FILTER_NOTCH, 50.0f, 0.0f, 2 };
    CHECK(setup_chain(250, 1, &nf, 1) == 0, "setup failed");
    sine(xbuf, RUN, 50.0, 250.0, 1.0, 0.0);
    feed(0, xbuf, RUN);
    double p50 = peak_of(sp.epochs[0].samples, RUN - 100, RUN);
    CHECK(p50 < 0.02, "a 50 Hz sine comes out of the notch at %.4f", p50);
    eni_fw_signal_processor_reset(&sp);
    sine(xbuf, RUN, 10.0, 250.0, 1.0, 0.0);
    feed(0, xbuf, RUN);
    double p10 = peak_of(sp.epochs[0].samples, RUN - 100, RUN);
    CHECK(p10 > 0.95 && p10 < 1.05, "a 10 Hz sine comes out of the notch at %.3f", p10);
    PASS("notch_response");
}

/* A band-pass has zeros at DC and at Nyquist: a constant input dies away. */
static void test_bandpass_rejects_dc_and_nyquist(void)
{
    CHECK(setup(250, 8.0f, 30.0f) == 0, "setup failed");
    const eni_fw_filter_t *f = &sp.filters[0];
    CHECK(response(f, 0.0, 250.0) < 1e-6 && response(f, 125.0, 250.0) < 1e-6,
          "gain %.6f at DC and %.6f at Nyquist, want 0", response(f, 0.0, 250.0), response(f, 125.0, 250.0));
    for (int n = 0; n < RUN; n++) xbuf[n] = 5.0f;
    feed(0, xbuf, RUN);
    double p = peak_of(sp.epochs[0].samples, RUN - 100, RUN);
    CHECK(p < 1e-3, "a constant 5 comes out of the band-pass at %.5f", p);
    PASS("bandpass_rejects_dc_and_nyquist");
}

/* Without filters the samples reach the epoch unchanged. */
static void test_no_filter_passthrough(void)
{
    CHECK(setup_chain(250, 1, NULL, 0) == 0, "setup failed");
    sine(xbuf, RUN, 13.0, 250.0, 3.0, -1.0);
    feed(0, xbuf, RUN);
    CHECK(sp.epochs[0].count == RUN, "epoch holds %d samples, want %d", sp.epochs[0].count, RUN);
    CHECK(memcmp(sp.epochs[0].samples, xbuf, sizeof(xbuf)) == 0, "samples changed without a filter");
    PASS("no_filter_passthrough");
}

/* Filters run in the order added, each on the previous one's output: a
 * processor with A then B gives exactly what B gives on A's output. */
static void test_filter_chain_order(void)
{
    const eni_fw_filter_config_t a = { ENI_FW_FILTER_HIGHPASS, 1.0f, 0.0f, 1 };
    const eni_fw_filter_config_t b = { ENI_FW_FILTER_NOTCH, 50.0f, 0.0f, 2 };
    const eni_fw_filter_config_t c = { ENI_FW_FILTER_LOWPASS, 0.0f, 40.0f, 1 };
    const eni_fw_filter_config_t chain[3] = { a, b, c };
    static float mid[RUN], want[RUN];

    for (int n = 0; n < RUN; n++)
        xbuf[n] = (float)(20.0 + sin(2.0 * M_PI * 10.0 * n / 250.0) + 0.5 * sin(2.0 * M_PI * 50.0 * n / 250.0)
                          + 0.25 * sin(2.0 * M_PI * 90.0 * n / 250.0));

    CHECK(setup_chain(250, 1, &a, 1) == 0, "setup failed");
    feed(0, xbuf, RUN);
    memcpy(mid, sp.epochs[0].samples, sizeof(mid));
    CHECK(setup_chain(250, 1, &b, 1) == 0, "setup failed");
    feed(0, mid, RUN);
    memcpy(mid, sp.epochs[0].samples, sizeof(mid));
    CHECK(setup_chain(250, 1, &c, 1) == 0, "setup failed");
    feed(0, mid, RUN);
    memcpy(want, sp.epochs[0].samples, sizeof(want));

    CHECK(setup_chain(250, 1, chain, 3) == 0, "setup failed");
    CHECK(sp.filter_count == 3, "filter_count %d, want 3", sp.filter_count);
    feed(0, xbuf, RUN);
    for (int n = 0; n < RUN; n++)
        CHECK(sp.epochs[0].samples[n] == want[n], "sample %d: chain gives %g, one filter at a time %g",
              n, (double)sp.epochs[0].samples[n], (double)want[n]);

    /* The chain removes the offset and the 50 Hz mains and keeps 10 Hz */
    double p = peak_of(sp.epochs[0].samples, RUN - 125, RUN);
    CHECK(p > 0.85 && p < 1.25, "chain output peak %.3f, want about 1 (the 10 Hz part)", p);
    PASS("filter_chain_order");
}

/* Each channel has its own filter state: interleaving two channels gives
 * each exactly what it gets alone. */
static void test_channel_state_independent(void)
{
    const eni_fw_filter_config_t chain[2] = {
        { ENI_FW_FILTER_BANDPASS, 8.0f, 30.0f, 2 },
        { ENI_FW_FILTER_NOTCH, 50.0f, 0.0f, 2 },
    };
    static float other[RUN], alone[RUN];
    sine(xbuf, RUN, 12.0, 250.0, 1.0, 0.0);
    sine(other, RUN, 40.0, 250.0, 7.0, 3.0);

    CHECK(setup_chain(250, 1, chain, 2) == 0, "setup failed");
    feed(0, xbuf, RUN);
    memcpy(alone, sp.epochs[0].samples, sizeof(alone));

    CHECK(setup_chain(250, 3, chain, 2) == 0, "setup failed");
    for (int n = 0; n < RUN; n++) {
        feed(2, &other[n], 1);
        feed(0, &xbuf[n], 1);
    }
    CHECK(memcmp(sp.epochs[0].samples, alone, sizeof(alone)) == 0,
          "channel 0 output depends on channel 2's input");
    CHECK(sp.epochs[1].count == 0, "channel 1 received %d samples", sp.epochs[1].count);
    CHECK(sp.epochs[2].count == RUN, "channel 2 holds %d samples", sp.epochs[2].count);
    PASS("channel_state_independent");
}

/* reset clears the filter state: the same input after a reset gives exactly
 * the same output as on a fresh processor. */
static void test_reset_clears_filter_state(void)
{
    const eni_fw_filter_config_t chain[2] = {
        { ENI_FW_FILTER_LOWPASS, 0.0f, 30.0f, 1 },
        { ENI_FW_FILTER_BANDPASS, 4.0f, 40.0f, 2 },
    };
    sine(xbuf, 200, 9.0, 250.0, 2.0, 1.0);
    CHECK(setup_chain(250, 1, chain, 2) == 0, "setup failed");
    feed(0, xbuf, 200);
    memcpy(ybuf, sp.epochs[0].samples, 200 * sizeof(float));
    eni_fw_signal_processor_reset(&sp);
    CHECK(sp.epochs[0].count == 0, "epoch not emptied by reset");
    feed(0, xbuf, 200);
    for (int n = 0; n < 200; n++)
        CHECK(sp.epochs[0].samples[n] == ybuf[n], "sample %d after reset: %g, fresh %g",
              n, (double)sp.epochs[0].samples[n], (double)ybuf[n]);
    PASS("reset_clears_filter_state");
}

/* More band-pass configurations the band check refuses or accepts. */
static void test_bandpass_band_check_edges(void)
{
    eni_fw_signal_processor_shutdown(&sp);
    CHECK(eni_fw_signal_processor_init(&sp, 1, EPOCH, 250, 1e9f) == ENI_OK, "init failed");
    const eni_fw_filter_config_t bad[] = {
        { ENI_FW_FILTER_BANDPASS, -1.0f, 40.0f, 2 },
        { ENI_FW_FILTER_BANDPASS, 10.0f, 10.0f, 2 },
        { ENI_FW_FILTER_BANDPASS, 8.0f, 200.0f, 2 },
        { ENI_FW_FILTER_BANDPASS, NAN, 40.0f, 2 },
        { ENI_FW_FILTER_BANDPASS, 8.0f, NAN, 2 },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(eni_fw_signal_processor_add_filter(&sp, &bad[i]) == ENI_ERR_INVALID,
              "band %g-%g Hz accepted at 250 Hz", (double)bad[i].low_hz, (double)bad[i].high_hz);
    CHECK(sp.filter_count == 0, "a refused filter was added");
    CHECK(eni_fw_signal_processor_add_filter(NULL, &bad[0]) == ENI_ERR_INVALID, "NULL processor accepted");
    CHECK(eni_fw_signal_processor_add_filter(&sp, NULL) == ENI_ERR_INVALID, "NULL config accepted");

    /* Just inside both limits */
    eni_fw_filter_config_t edge = { ENI_FW_FILTER_BANDPASS, 0.01f, 124.9f, 2 };
    CHECK(eni_fw_signal_processor_add_filter(&sp, &edge) == ENI_OK, "0.01-124.9 Hz refused at 250 Hz");
    CHECK(sp.filter_count == 1 && sp.filters[0].n_coeffs == 3, "accepted band-pass not stored");
    PASS("bandpass_band_check_edges");
}

int main(void)
{
    printf("=== framework band-pass tests ===\n");
    test_edges_are_minus_3db();
    test_sines_through_process();
    test_invalid_band_refused();
    test_lowpass_response();
    test_highpass_response();
    test_notch_response();
    test_bandpass_rejects_dc_and_nyquist();
    test_no_filter_passthrough();
    test_filter_chain_order();
    test_channel_state_independent();
    test_reset_clears_filter_state();
    test_bandpass_band_check_edges();
    test_invalid_single_frequency_refused();
    printf("=== %d passed, %d failed ===\n", passed, failed);
    return failed ? 1 : 0;
}
