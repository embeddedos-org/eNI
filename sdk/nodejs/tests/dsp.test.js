// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// DSPPipeline and Decoder must depend on the samples they are given.

const fs = require("fs");
const path = require("path");
const ts = require("typescript");

// Jest does not compile TypeScript by itself, so compile the sources here.
function load(name) {
  const source = fs.readFileSync(path.join(__dirname, "..", "src", `${name}.ts`), "utf8");
  const { outputText } = ts.transpileModule(source, {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2020 },
  });
  const module = { exports: {} };
  const localRequire = (id) => (id.startsWith("./") ? load(id.slice(2)) : require(id));
  new Function("require", "module", "exports", outputText)(localRequire, module, module.exports);
  return module.exports;
}

const { DSPPipeline, Decoder, DecoderType } = load("index");

const wave = (freq, rate, length, amplitude = 1) =>
  Array.from({ length }, (_, n) => amplitude * Math.sin((2 * Math.PI * freq * n) / rate));

describe("DSPPipeline", () => {
  test.each([
    ["delta", 2],
    ["theta", 6],
    ["alpha", 10],
    ["beta", 20],
    ["gamma", 40],
  ])("puts a wave in the %s band", (band, freq) => {
    const { psd, bandPower } = new DSPPipeline(256, 256).process(wave(freq, 256, 1024, 8));
    expect(psd).toHaveLength(128);
    expect(psd.indexOf(Math.max(...psd))).toBe(freq);
    // A sine of amplitude 8 has power 32, nearly all of it in its own band.
    expect(bandPower[band]).toBeGreaterThan(31);
    expect(bandPower[band]).toBeLessThan(33);
  });

  test("uses the sample rate", () => {
    const { bandPower } = new DSPPipeline(512, 512).process(wave(20, 512, 1024, 8));
    expect(bandPower.beta).toBeGreaterThan(31);
  });

  test("pads a signal shorter than one segment", () => {
    const { psd } = new DSPPipeline(256, 256).process(wave(10, 256, 100));
    expect(psd.every(Number.isFinite)).toBe(true);
    expect(Math.max(...psd)).toBeGreaterThan(0);
  });
});

describe("Decoder", () => {
  test("decodes alpha as relax and beta as focus", () => {
    const decoder = new Decoder();
    expect(decoder.decode(wave(10, 256, 512))).toMatchObject({ intent: "relax", class_id: 6 });
    expect(decoder.decode(wave(20, 256, 512))).toMatchObject({ intent: "focus", class_id: 5 });
    expect(decoder.decode(wave(2, 256, 512))).toMatchObject({ intent: "idle", class_id: 0 });
  });

  test("uses the sample rate", () => {
    const decoder = new Decoder(DecoderType.ENERGY, 512);
    expect(decoder.decode(wave(20, 512, 1024)).intent).toBe("focus");
  });

  test("has no confidence without a usable signal", () => {
    const decoder = new Decoder();
    expect(decoder.decode([])).toEqual({ intent: "idle", confidence: 0, class_id: 0 });
    expect(decoder.decode([NaN, ...wave(10, 256, 255)]).confidence).toBe(0);
  });
});
