const assert = require('node:assert/strict');
const fs = require('node:fs');

const wasm = new WebAssembly.Module(fs.readFileSync(0));
const imports = {};
for (const { module, name, kind } of WebAssembly.Module.imports(wasm)) {
    assert.equal(kind, 'function');
    (imports[module] ??= {})[name] = () => {};
}
const { exports: symbols } = new WebAssembly.Instance(wasm, imports);
const memory = Object.values(symbols).find(value => value instanceof WebAssembly.Memory);
assert.ok(memory, 'MAME must export its initialized linear memory');
assert.ok(!Buffer.from(memory.buffer).includes(fs.readFileSync(process.argv[2])), 'Cartridge duplicated in WebAssembly');
