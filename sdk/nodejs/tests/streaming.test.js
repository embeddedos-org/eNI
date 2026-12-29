// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// ENIProvider streaming: starting again must replace the running timer.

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

const { ENIProvider } = load("index");

describe("ENIProvider streaming", () => {
  let provider;
  let packets;

  beforeEach(async () => {
    jest.useFakeTimers();
    provider = new ENIProvider({ channels: 2 });
    packets = 0;
    provider.on("data", () => packets++);
    await provider.connect();
  });

  afterEach(() => {
    jest.clearAllTimers();
    jest.useRealTimers();
  });

  test("sends one packet per interval", () => {
    provider.startStreaming(10);
    jest.advanceTimersByTime(100);
    expect(packets).toBe(10);
  });

  test("starting again uses only the new interval", () => {
    provider.startStreaming(10);
    provider.startStreaming(50);
    jest.advanceTimersByTime(100);
    expect(packets).toBe(2);
  });

  test("stopStreaming stops everything after two starts", () => {
    provider.startStreaming(10);
    provider.startStreaming(10);
    provider.stopStreaming();
    jest.advanceTimersByTime(100);
    expect(packets).toBe(0);
  });

  test("disconnect after two starts leaves no timer that throws", async () => {
    provider.startStreaming(10);
    provider.startStreaming(10);
    await provider.disconnect();
    expect(() => jest.advanceTimersByTime(100)).not.toThrow();
    expect(jest.getTimerCount()).toBe(0);
  });
});
