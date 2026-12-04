// Runs the wasm build of the compiler in node: compile each example to JS, execute, compare output.
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const wasmBytes = fs.readFileSync(path.join(root, 'web', 'kirky.wasm'));
const mod = await WebAssembly.compile(wasmBytes);

async function compile(src, backend) {
  const inst = await WebAssembly.instantiate(mod, {});
  const ex = inst.exports, enc = new TextEncoder().encode(src);
  new Uint8Array(ex.memory.buffer, ex.ky_input(), enc.length).set(enc);
  try {
    ex.ky_compile_wasm(enc.length, backend);
  } catch (e) {
    const p = ex.ky_err_ptr(), u8 = new Uint8Array(ex.memory.buffer);
    let n = p; while (u8[n]) n++;
    return { error: new TextDecoder().decode(u8.subarray(p, n)), line: ex.ky_err_line() };
  }
  return { code: new TextDecoder().decode(new Uint8Array(ex.memory.buffer, ex.ky_out_ptr(), ex.ky_out_len())) };
}

function runJs(code) {
  let out = '';
  const ctx = { console, TextDecoder, BigInt, Math, performance, Number, String, Map, ArrayBuffer, DataView, Uint8Array, RangeError, Error, Date, Object };
  ctx.globalThis = ctx; ctx.kyWrite = (s) => { out += s; }; ctx.kyErr = () => {};
  vm.createContext(ctx);
  vm.runInContext(code, ctx);
  return { out, code: ctx.kyExit ?? 0 };
}

let fails = 0;
const files = [...fs.readdirSync(path.join(root, 'examples')).map(f => path.join(root, 'examples', f)),
  ...fs.readdirSync(path.join(root, 'tests')).map(f => path.join(root, 'tests', f))].filter(f => f.endsWith('.ky'));
for (const f of files) {
  const outf = f.replace(/\.ky$/, '.out');
  if (!fs.existsSync(outf)) continue;
  const r = await compile(fs.readFileSync(f, 'utf8'), 1);
  let ok = false, detail = '';
  if (r.error) detail = r.error;
  else {
    const got = runJs(r.code);
    const want = fs.readFileSync(outf, 'utf8').replace(/\r\n/g, '\n');
    const codeFile = f.replace(/\.ky$/, '.code');
    const wantCode = fs.existsSync(codeFile) ? +fs.readFileSync(codeFile, 'utf8') : 0;
    ok = got.out === want && got.code === wantCode;
    detail = ok ? '' : `exit ${got.code}\n${got.out}`;
  }
  console.log((ok ? '  ok   ' : '  FAIL ') + path.relative(root, f).split(path.sep).join('/') + (ok ? '' : '\n' + detail));
  if (!ok) fails++;
}
const e = await compile('yo chat\ncook main()\n  lowkey a = 1\n  a = 2\nong\ntouch grass\n', 0);
const eok = e.error && e.error.includes('lowkey') && e.line === 4;
console.log((eok ? '  ok   ' : '  FAIL ') + 'compile error reaches JS with line number');
if (!eok) fails++;
console.log(fails ? 'FAILED' : 'wasm all W');
process.exit(fails ? 1 : 0);
