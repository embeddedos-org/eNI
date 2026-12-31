// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
//
// Everything src/types.ts exports must be reachable from the package entry point.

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

// Names declared with "export" in types.ts, interfaces included.
function declaredTypes() {
  const file = path.join(__dirname, "..", "src", "types.ts");
  const source = ts.createSourceFile(file, fs.readFileSync(file, "utf8"), ts.ScriptTarget.ES2020);
  return source.statements.filter((s) => s.name).map((s) => s.name.text);
}

test("index re-exports every public type", () => {
  const index = fs.readFileSync(path.join(__dirname, "..", "src", "index.ts"), "utf8");
  const exported = index.match(/export \{([^}]*)\} from "\.\/types"/)[1].split(",").map((s) => s.trim());
  expect(declaredTypes().filter((name) => !exported.includes(name))).toEqual([]);
});

test("StimType is usable at run time", () => {
  expect(load("index").StimType.ELECTRICAL).toBe(4);
});
