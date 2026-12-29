// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the C++ bindings (bindings/cpp)

#include "eni/eni.hpp"

#include <cmath>
#include <cstdio>
#include <utility>

extern "C" const eni_provider_ops_t eni_provider_simulator_ops;

static int failures = 0;

static void expect(bool ok, const char* what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

static eni::Timestamp at(uint64_t sec, uint32_t nsec) {
    eni_timestamp_t ts{};
    ts.sec = sec;
    ts.nsec = nsec;
    return eni::Timestamp(ts);
}

static void test_timestamps() {
    const auto a = at(1, 900), b = at(2, 100), c = at(2, 200);
    expect(a < b && b < c && a < c, "timestamps: seconds first, then nanoseconds");
    expect(c > b && !(b > c), "timestamps: greater than");
    expect(b <= b && b >= b && b <= c && !(c <= b), "timestamps: less or equal, greater or equal");
    expect(b == at(2, 100) && b != c && !(b != at(2, 100)), "timestamps: equal and not equal");
}

static void test_provider() {
    const std::string_view text = "sim_cpp and more text";
    eni::Provider first(eni_provider_simulator_ops, text.substr(0, 7));
    expect(first.name() == "sim_cpp", "provider: keeps a name cut from a longer text");

    first.start();
    eni::Provider prov(std::move(first));
    expect(prov.running(), "provider: still running after a move");

    int events = 0;
    for (int i = 0; i < 6; ++i) {
        auto ev = prov.poll();
        if (ev && ev->type() == ENI_EVENT_INTENT && !ev->intent_name().empty()) ++events;
    }
    expect(events == 2, "provider: two intents in six polls of the simulator");

    prov.stop();
    expect(!prov.running(), "provider: stopped");
}

static void test_event_and_config() {
    const std::string_view text = "move_left/model.bin";
    eni::Event ev(ENI_EVENT_INTENT, text.substr(0, 4));
    ev.set_intent(text.substr(0, 9), 0.5f);
    expect(ev.source() == "move" && ev.intent_name() == "move_left",
           "event: keeps names cut from a longer text");

    eni::Config cfg;
    cfg.set_decoder("a_much_longer_name.bin", 4);
    cfg.set_decoder(text.substr(10, 5), 4);
    expect(std::string_view(cfg.raw().decoder.model_path) == "model",
           "config: keeps a model path cut from a longer text");
}

static void test_dsp_and_decoder() {
    constexpr int n = 256;
    float signal[n];
    for (int i = 0; i < n; ++i) {
        signal[i] = 40.0f * std::sin(2.0f * 3.14159265f * 10.0f * static_cast<float>(i) / n);
    }
    eni::DspEngine dsp(n);
    const auto features = dsp.extract_features(signal, n, 256.0f);
    expect(features.alpha() > features.beta() && features.alpha() > features.theta(),
           "dsp: a 10 Hz signal is strongest in the alpha band");

    eni_decoder_config_t cfg{};
    cfg.confidence_threshold = 0.5f;
    eni::Decoder decoder(eni_decoder_energy_ops, cfg);
    const auto result = decoder.decode(features);
    expect(result.count > 0 && !result.best_intent.empty(), "decoder: names the best intent");

    eni::Pipeline pipeline;
    pipeline.add_provider(eni_provider_simulator_ops, "sim").add_dsp(n).add_decoder(
        eni_decoder_energy_ops, cfg);
    expect(pipeline.has_provider() && pipeline.stages().size() == 2, "pipeline: two stages");
}

static void test_errors() {
    bool thrown = false;
    try {
        eni::DspEngine bad(100);
    } catch (const eni::Error& e) {
        thrown = e.code() == ENI_ERR_INVALID;
    }
    expect(thrown, "errors: a wrong FFT size throws eni::Error");
}

int main() {
    test_timestamps();
    test_provider();
    test_event_and_config();
    test_dsp_and_decoder();
    test_errors();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
