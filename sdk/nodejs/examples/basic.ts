import { ENIProvider, DSPPipeline, Decoder, ProviderType, DecoderType } from "../src/index";

const SAMPLE_RATE = 250; // Hz: one packet every 4 ms
const WINDOW = 256; // samples per analysis window, about one second
const CHANNEL = 0;

async function main() {
  const provider = new ENIProvider({
    provider: ProviderType.SIMULATOR,
    sample_rate: SAMPLE_RATE,
    channels: 64,
    decoder: DecoderType.ENERGY,
  });

  const dsp = new DSPPipeline(SAMPLE_RATE, WINDOW, 64);
  const decoder = new Decoder(DecoderType.ENERGY);

  await provider.connect();

  // A packet holds one sample of every channel, taken at the same moment.
  // The DSP and the decoder need successive samples of a single channel.
  let window: number[] = [];

  provider.on("data", (packet) => {
    window.push(packet.samples[CHANNEL]);
    if (window.length < WINDOW) return;
    const { bandPower } = dsp.process(window);
    const intent = decoder.decode(window);
    window = [];
    console.log(`Intent: ${intent.intent} (${intent.confidence.toFixed(2)}) | Alpha: ${bandPower.alpha.toFixed(4)}`);
  });

  provider.startStreaming(1000 / SAMPLE_RATE);

  setTimeout(async () => {
    provider.stopStreaming();
    await provider.disconnect();
    console.log("Done.");
  }, 5000);
}

main().catch(console.error);
