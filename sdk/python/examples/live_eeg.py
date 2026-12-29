"""eNI Python SDK — Example: Live EEG streaming."""

import time

from eni import ENIProvider, DSPPipeline, Decoder

SAMPLE_RATE = 256
WINDOW = 256  # samples per analysis window: one second
CHANNEL = 0


def read_window(provider):
    """Collect one second of one channel.

    A packet holds one sample of every channel, taken at the same moment.
    The DSP and the decoder need successive samples of a single channel.
    """
    window = []
    due = time.perf_counter()
    for _ in range(WINDOW):
        window.append(provider.poll()["samples"][CHANNEL])
        due += 1.0 / SAMPLE_RATE
        time.sleep(max(0.0, due - time.perf_counter()))
    return window


def main():
    provider = ENIProvider(provider_type="simulator")

    dsp = DSPPipeline(sample_rate=SAMPLE_RATE, fft_size=256, channels=64)
    dsp.init()

    decoder = Decoder(decoder_type="energy")

    with provider:
        print("Streaming neural data (5 windows of 1 s)...")
        for i in range(5):
            window = read_window(provider)
            features = dsp.process(window)
            intent = decoder.decode(window)
            print(f"  [{i}] intent={intent['intent']} confidence={intent['confidence']:.2f} "
                  f"alpha={features['band_power']['alpha']:.4f}")

    print("Done.")


if __name__ == "__main__":
    main()
