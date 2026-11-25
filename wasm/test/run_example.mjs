// Run one example with the WebAssembly module on its in-memory file system, as a browser
// worker does, and copy what the run wrote to a directory.
//
// Usage: node wasm/test/run_example.mjs <example> [--input <file.toml>] [--out <dir>]
//                                        [key=value ...]

import { readFileSync, readdirSync, mkdirSync, writeFileSync, statSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "../..");
const args = process.argv.slice(2);
const example = args.shift();
let input = "lucifer.toml";
let outDir = null;
const overrides = [];
while (args.length) {
  const arg = args.shift();
  if (arg === "--input") input = args.shift();
  else if (arg === "--out") outDir = resolve(args.shift());
  else overrides.push(arg);
}
if (!example) {
  console.error("Usage: run_example.mjs <example> [--input <file.toml>] [--out <dir>] [key=value ...]");
  process.exit(2);
}

const { default: createLuciferModule } = await import(join(root, "wasm/build/lucifer.mjs"));
const lines = [];
const module = await createLuciferModule({
  print: (line) => lines.push(line),
  printErr: (line) => lines.push(line),
});
const { FS } = module;

// The examples name lattices beside them and one directory up, so both levels are copied.
const examples = join(root, "examples");
FS.mkdirTree(`/examples/${example}`);
const inputs = new Set();
for (const [dir, target] of [[examples, "/examples"], [join(examples, example), `/examples/${example}`]]) {
  for (const name of readdirSync(dir)) {
    const path = join(dir, name);
    if (!statSync(path).isFile() || /\.(h5|digested.*)$/.test(name)) continue;
    FS.writeFile(`${target}/${name}`, readFileSync(path));
    if (target !== "/examples") inputs.add(name);
  }
}
FS.chdir(`/examples/${example}`);

const start = performance.now();
const status = module.callMain([input, ...overrides]);
const seconds = (performance.now() - start) / 1e3;

const written = FS.readdir(".").filter((name) => !name.startsWith(".") && !inputs.has(name));
if (outDir) {
  mkdirSync(outDir, { recursive: true });
  writeFileSync(join(outDir, "stdout.txt"), lines.join("\n") + "\n");
  for (const name of written) {
    if (FS.isFile(FS.stat(name).mode)) writeFileSync(join(outDir, name), FS.readFile(name));
  }
}
if (status !== 0) console.log(lines.slice(-30).join("\n"));
const megabytes = module.HEAPU8 ? module.HEAPU8.length / 2 ** 20 : NaN;
console.log(
  `${example}/${input}: exit ${status}, ${seconds.toFixed(1)} s, ` +
    `${written.length} files written, ${megabytes.toFixed(0)} MB of memory`,
);
process.exit(status);
