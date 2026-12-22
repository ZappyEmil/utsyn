// Writes raw 1-bit frames from the browser build to stdout:  node tools/film.mjs scene minutes,minutes,... [lang] [page]
import {readFileSync, writeSync} from "node:fs";
const [scene, list, lang = "0", page = "0"] = process.argv.slice(2);
const module = new WebAssembly.Module(readFileSync(new URL("../web/utsyn.wasm", import.meta.url)));
const imports = {};
for (const i of WebAssembly.Module.imports(module)) (imports[i.module] ??= {})[i.name] = () => 52;
const sim = new WebAssembly.Instance(module, imports).exports;
sim._initialize?.();
const out = Buffer.concat(list.split(",").map((m, frame) => { sim.utsyn_render(+scene, +m, +lang, +page, frame); return Buffer.from(new Uint8Array(sim.memory.buffer, sim.utsyn_buffer(), 15000)); }));
for (let at = 0; at < out.length;) at += writeSync(1, out, at);
