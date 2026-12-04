// kirky wasm host: runs a .wasm built by `kirky build --target wasm`.
// Provides the few libc functions kirky programs import (printf, puts, calloc, free, ...).
// usage: node thisfile.mjs [program.wasm]   (defaults to the .wasm next to this file)
import fs from "node:fs";
import { fileURLToPath } from "node:url";

const file = process.argv[2] && process.argv[2].endsWith(".wasm") ? process.argv[2] : fileURLToPath(import.meta.url).replace(/\.mjs$/, ".wasm");
const bytes = fs.readFileSync(file);

// Read the type and import sections so every import gets a result of the right wasm type (i32 vs i64 vs f64).
function importResults(b) {
  let p = 8;
  const leb = () => { let r = 0, s = 0, x; do { x = b[p++]; r |= (x & 127) << s; s += 7; } while (x & 128); return r >>> 0; };
  const types = [], res = {};
  while (p < b.length) {
    const id = b[p++], len = leb(), end = p + len;
    if (id === 1) {
      const n = leb();
      for (let i = 0; i < n; i++) { p++; const np = leb(); p += np; const nr = leb(); types.push(nr ? b[p] : 0); p += nr; }
    } else if (id === 2) {
      const n = leb();
      for (let i = 0; i < n; i++) {
        const ml = leb(); p += ml; const fl = leb(); const name = new TextDecoder().decode(b.subarray(p, p + fl)); p += fl;
        const kind = b[p++];
        if (kind === 0) res[name] = types[leb()]; else { leb(); if (kind === 2 || kind === 1) { const fl2 = leb(); leb(); if (fl2 & 1) leb(); } else if (kind === 3) { p++; } }
      }
    }
    p = end;
  }
  return res;
}
const results = importResults(bytes);

let mem, heap, out = "";
const flush = () => { if (out) { process.stdout.write(out); out = ""; } };
const w = (s) => { out += s; if (out.length > 16384) flush(); };
const u8 = () => new Uint8Array(mem.buffer);
const dv = () => new DataView(mem.buffer);
const cs = (p) => { const m = u8(); let e = p; while (m[e]) e++; return new TextDecoder().decode(m.subarray(p, e)); };

const free = new Map();
function alloc(n) {
  n = (n + 15) & ~15; if (n <= 0) n = 16;
  const l = free.get(n);
  if (l && l.length) { const p = l.pop(); u8().fill(0, p, p + n); return p; }
  const p = heap + 16; heap = p + n;
  if (heap > mem.buffer.byteLength) mem.grow(Math.ceil((heap - mem.buffer.byteLength) / 65536));
  dv().setUint32(p - 8, n, true);
  return p;
}
function gfmt(x) {   // C %g
  if (x === 0) return Object.is(x, -0) ? "-0" : "0";
  if (!Number.isFinite(x)) return Number.isNaN(x) ? "nan" : x < 0 ? "-inf" : "inf";
  const ex = Math.floor(Math.log10(Math.abs(Number(x.toPrecision(6)))));
  if (ex < -4 || ex >= 6) {
    let s = x.toExponential(5).replace(/\.?0+e/, "e");
    return s.replace(/e([+-])(\d)$/, "e$10$2");
  }
  let f = x.toFixed(Math.max(0, 5 - ex));
  if (f.includes(".")) f = f.replace(/0+$/, "").replace(/\.$/, "");
  return f;
}
// printf with wasm32 varargs: the 2nd argument points at a buffer of promoted arguments (i32/ptr 4 bytes, i64 and f64 8-aligned).
function fmt(f, va) {
  let o = "";
  const i32 = () => { va = (va + 3) & ~3; const v = dv().getInt32(va, true); va += 4; return v; };
  const i64 = () => { va = (va + 7) & ~7; const v = dv().getBigInt64(va, true); va += 8; return v; };
  const f64 = () => { va = (va + 7) & ~7; const v = dv().getFloat64(va, true); va += 8; return v; };
  for (let i = 0; i < f.length; i++) {
    if (f[i] !== "%") { o += f[i]; continue; }
    i++;
    let flags = "", width = "", prec = null;
    while ("-+ 0#".includes(f[i])) flags += f[i++];
    if (f[i] === "*") { width = String(i32()); i++; } else while (f[i] >= "0" && f[i] <= "9") width += f[i++];
    if (f[i] === ".") { i++; prec = ""; if (f[i] === "*") { prec = String(i32()); i++; } else while (f[i] >= "0" && f[i] <= "9") prec += f[i++]; prec = +prec || 0; }
    let ll = 0; while ("lhzjtqL".includes(f[i])) { if (f[i] === "l" || f[i] === "q" || f[i] === "j") ll++; i++; }
    const k = f[i]; let s;
    const int = () => (ll >= 2 ? i64() : BigInt(i32()));
    const uint = () => (ll >= 2 ? BigInt.asUintN(64, i64()) : BigInt(i32() >>> 0));
    switch (k) {
      case "d": case "i": s = String(int()); break;
      case "u": s = String(uint()); break;
      case "x": s = uint().toString(16); break;
      case "X": s = uint().toString(16).toUpperCase(); break;
      case "c": s = String.fromCharCode(i32() & 255); break;
      case "s": { const p = i32(); s = p ? cs(p) : "(null)"; if (prec !== null) s = s.slice(0, prec); break; }
      case "g": s = gfmt(f64()); break;
      case "f": s = f64().toFixed(prec === null ? 6 : prec); break;
      case "e": s = f64().toExponential(prec === null ? 6 : prec); break;
      case "p": s = "0x" + (i32() >>> 0).toString(16); break;
      case "%": s = "%"; break;
      default: s = "%" + k;
    }
    if (width && s.length < +width) s = flags.includes("-") ? s.padEnd(+width) : flags.includes("0") && "diuxXfge".includes(k) ? s.replace(/^-/, "").padStart(+width - (s[0] === "-" ? 1 : 0), "0").replace(/^/, s[0] === "-" ? "-" : "") : s.padStart(+width);
    o += s;
  }
  return o;
}
const N = Number;
const shim = {
  printf: (f, va) => { const s = fmt(cs(f), va); w(s); return s.length; },
  puts: (p) => { w(cs(p) + "\n"); return 1; },
  putchar: (c) => { w(String.fromCharCode(N(c) & 255)); return N(c); },
  strlen: (p) => { const m = u8(); let e = p; while (m[e]) e++; return e - p; },
  strcmp: (a, b) => { const x = cs(a), y = cs(b); return x < y ? -1 : x > y ? 1 : 0; },
  malloc: (n) => alloc(N(n)), calloc: (c, s) => alloc(N(c) * N(s)), free: (p) => { if (!p) return; const n = dv().getUint32(p - 8, true); let l = free.get(n); if (!l) free.set(n, l = []); l.push(p); },
  memset: (d, v, n) => { u8().fill(N(v) & 255, d, d + N(n)); return d; },
  memcpy: (d, s, n) => { u8().copyWithin(d, s, s + N(n)); return d; },
  exit: (c) => { throw { exit: N(c) }; },
  write: (fd, p, n) => { const s = new TextDecoder().decode(u8().subarray(p, p + N(n))); if (fd === 2) { flush(); process.stderr.write(s); } else w(s); return n; },
  abs: (x) => Math.abs(N(x)), sqrt: Math.sqrt, sin: Math.sin, cos: Math.cos, tan: Math.tan, atan2: Math.atan2, pow: Math.pow,
  floor: Math.floor, ceil: Math.ceil, fabs: Math.abs, fmod: (a, b) => a % b, exp: Math.exp, log: Math.log, log10: Math.log10,
};
const env = {};
for (const imp of WebAssembly.Module.imports(new WebAssembly.Module(bytes))) {
  if (imp.kind !== "function") continue;
  const name = imp.name, fn = shim[name === "_write" ? "write" : name];
  const rt = results[name];
  env[name] = fn ? (...a) => { const r = fn(...a); return rt === 0x7e ? BigInt(r ?? 0) : rt === 0x7f ? (N(r) | 0) : r; }
    : () => { throw new Error("kirky wasm host: no shim for imported function `" + name + "`"); };
}
const { instance } = await WebAssembly.instantiate(bytes, { env });
mem = instance.exports.memory;
heap = instance.exports.__heap_base ? instance.exports.__heap_base.value ?? instance.exports.__heap_base : 1 << 20;
let code = 0;
try { code = instance.exports.main() | 0; } catch (e) { if (e && e.exit !== undefined) code = e.exit; else if (e instanceof WebAssembly.RuntimeError) { flush(); process.stderr.write("ohio: wasm trap: " + e.message + "\n"); code = 1; } else { flush(); throw e; } }
flush();
process.exitCode = code;
