/**
 * eNI Node.js SDK — TypeScript bindings for the embedded Neural Interface.
 */

import { EventEmitter } from "events";
import {
  ENIPacket,
  ENIIntent,
  ENIBandPower,
  ENIConfig,
  ProviderType,
  DecoderType,
} from "./types";

export class ENIProvider extends EventEmitter {
  private config: ENIConfig;
  private connected = false;
  private pollInterval: ReturnType<typeof setInterval> | null = null;

  constructor(config?: Partial<ENIConfig>) {
    super();
    this.config = {
      provider: config?.provider ?? ProviderType.SIMULATOR,
      sample_rate: config?.sample_rate ?? 256,
      channels: config?.channels ?? 64,
      decoder: config?.decoder ?? DecoderType.ENERGY,
      model_path: config?.model_path,
    };
  }

  async connect(): Promise<void> {
    this.connected = true;
    this.emit("connected", this.config.provider);
  }

  async disconnect(): Promise<void> {
    if (this.pollInterval) {
      clearInterval(this.pollInterval);
      this.pollInterval = null;
    }
    this.connected = false;
    this.emit("disconnected");
  }

  poll(): ENIPacket {
    if (!this.connected) throw new Error("Provider not connected");
    const samples = new Array(this.config.channels).fill(0).map(() => Math.random() * 100 - 50);
    return {
      samples,
      num_channels: this.config.channels,
      timestamp: Date.now(),
    };
  }

  startStreaming(intervalMs = 10): void {
    if (!this.connected) throw new Error("Provider not connected");
    this.pollInterval = setInterval(() => {
      const packet = this.poll();
      this.emit("data", packet);
    }, intervalMs);
  }

  stopStreaming(): void {
    if (this.pollInterval) {
      clearInterval(this.pollInterval);
      this.pollInterval = null;
    }
  }

  isConnected(): boolean {
    return this.connected;
  }
}

// EEG frequency bands (Hz), as in the Python SDK and common/src/dsp.c
const EEG_BANDS: Record<keyof ENIBandPower, [number, number]> = {
  delta: [0.5, 4],
  theta: [4, 8],
  alpha: [8, 13],
  beta: [13, 30],
  gamma: [30, 100],
};

export class DSPPipeline {
  private sampleRate: number;
  private fftSize: number;
  private channels: number;

  constructor(sampleRate = 256, fftSize = 256, channels = 64) {
    this.sampleRate = sampleRate;
    this.fftSize = Math.min(fftSize, 512);
    this.channels = channels;
  }

  /** Analyse successive samples of one signal, taken at `sampleRate`. */
  process(samples: number[]): { psd: number[]; bandPower: ENIBandPower } {
    const psd = this.computePsd(samples);
    return { psd, bandPower: this.computeBandPower(psd) };
  }

  /** Welch's method: Hann window, 50% overlap, one-sided, V^2/Hz. */
  private computePsd(samples: number[]): number[] {
    const n = this.fftSize;
    const step = n - Math.floor(n / 2);
    const segments = Math.max(1, Math.floor((samples.length - n) / step) + 1);
    const window = Array.from({ length: n }, (_, i) => 0.5 - 0.5 * Math.cos((2 * Math.PI * i) / (n - 1)));
    const windowPower = window.reduce((sum, w) => sum + w * w, 0);
    const cos = Array.from({ length: n }, (_, i) => Math.cos((2 * Math.PI * i) / n));
    const sin = Array.from({ length: n }, (_, i) => Math.sin((2 * Math.PI * i) / n));

    const psd: number[] = new Array(Math.floor(n / 2)).fill(0);
    for (let s = 0; s < segments; s++) {
      // A signal shorter than one segment is padded with zeros.
      const x = window.map((w, i) => w * (samples[s * step + i] ?? 0));
      for (let k = 0; k < psd.length; k++) {
        let re = 0;
        let im = 0;
        for (let i = 0; i < n; i++) {
          re += x[i] * cos[(k * i) % n];
          im -= x[i] * sin[(k * i) % n];
        }
        const oneSided = k === 0 ? 1 : 2;
        psd[k] += (oneSided * (re * re + im * im)) / (this.sampleRate * windowPower * segments);
      }
    }
    return psd;
  }

  /** Bin k belongs to the band with low <= k * df < high. */
  private computeBandPower(psd: number[]): ENIBandPower {
    const df = this.sampleRate / this.fftSize;
    const power = ([low, high]: [number, number]) =>
      psd.reduce((sum, p, k) => (k * df >= low && k * df < high ? sum + p * df : sum), 0);
    return {
      delta: power(EEG_BANDS.delta),
      theta: power(EEG_BANDS.theta),
      alpha: power(EEG_BANDS.alpha),
      beta: power(EEG_BANDS.beta),
      gamma: power(EEG_BANDS.gamma),
    };
  }
}

// Positions in the Python SDK's default label list
const CLASS_IDLE = 0;
const CLASS_FOCUS = 5;
const CLASS_RELAX = 6;

export class Decoder {
  private type: DecoderType;
  private dsp: DSPPipeline;

  constructor(type: DecoderType = DecoderType.ENERGY, sampleRate = 256) {
    this.type = type;
    this.dsp = new DSPPipeline(sampleRate);
  }

  /**
   * Decode successive samples of one signal, taken at `sampleRate`.
   *
   * Only the energy decoder exists: relax for strong alpha, focus for strong
   * beta, idle otherwise. The other types return idle with confidence 0.
   */
  decode(samples: number[]): ENIIntent {
    const nothing: ENIIntent = { intent: "idle", confidence: 0, class_id: CLASS_IDLE };
    if (this.type !== DecoderType.ENERGY) return nothing;

    const { bandPower } = this.dsp.process(samples);
    const total = Object.values(bandPower).reduce((sum, p) => sum + p, 0);
    if (!(total > 0 && Number.isFinite(total))) return nothing;

    const alpha = bandPower.alpha / total;
    const beta = bandPower.beta / total;
    if (alpha > 0.4) return { intent: "relax", confidence: alpha, class_id: CLASS_RELAX };
    if (beta > 0.3) return { intent: "focus", confidence: beta, class_id: CLASS_FOCUS };
    return { intent: "idle", confidence: 1 - alpha - beta, class_id: CLASS_IDLE };
  }
}

export { ENIPacket, ENIIntent, ENIBandPower, ENIConfig, ProviderType, DecoderType } from "./types";
