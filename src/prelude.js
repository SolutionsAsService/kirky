"use strict";
/* ---- kirky JS runtime: linear memory so pointers, structs, rent/evict behave like native ---- */
const $mem = new ArrayBuffer(64 << 20);
const $dv = new DataView($mem), $u8 = new Uint8Array($mem);
const $td = new TextDecoder();
let $sp = 0, $SE = 0, $hp = 0;
const $fl = new Map();
const $node = typeof process !== "undefined" && process.stdout;
let $buf = "";
function $init(end) { $sp = (end + 15) & ~15; $SE = $sp + (1 << 20); $hp = $SE; }
function $S(a, s) { for (let i = 0; i < s.length; i++) $u8[a + i] = s.charCodeAt(i); }
function $Y(a, p, n) { $dv.setUint32(a, p, true); $dv.setBigInt64(a + 8, BigInt(n), true); }
function $ovf() { throw new RangeError("kirky: stack overflow, that recursion is cooked"); }
function $alloc(n) {
  n = (n + 15) & ~15; if (n <= 0) n = 16;
  const l = $fl.get(n);
  if (l && l.length) { const p = l.pop(); $u8.fill(0, p, p + n); return p; }
  const p = $hp + 16; $hp = p + n;
  if ($hp > $mem.byteLength) throw new Error("kirky: out of memory");
  $dv.setUint32(p - 8, n, true);
  return p;
}
function $free(p) { if (!p) return; const n = $dv.getUint32(p - 8, true); let l = $fl.get(n); if (!l) $fl.set(n, l = []); l.push(p); }
function $cp(d, s, n) { if (d !== s) $u8.copyWithin(d, s, s + n); return d; }
function $z(a, n) { $u8.fill(0, a, a + n); return a; }
function $cs(p) { let e = p; while ($u8[e]) e++; return $td.decode($u8.subarray(p, e)); }
function $ys(a) { const p = $dv.getUint32(a, true), n = Number($dv.getBigInt64(a + 8, true)); return $td.decode($u8.subarray(p, p + n)); }
function $f2b(x) { x = Math.trunc(x); return Number.isFinite(x) ? BigInt(x) : 0n; }
function $w(s) { $buf += s; if ($buf.length > 16384) $flush(); }
function $flush() {
  if (!$buf) return;
  const s = $buf; $buf = "";
  if (globalThis.kyWrite) globalThis.kyWrite(s);
  else if ($node) process.stdout.write(s);
  else console.log(s);
}
function $err(s) {
  $flush();
  if (globalThis.kyErr) globalThis.kyErr(s);
  else if ($node) process.stderr.write(s);
  else console.error(s);
}
function $ohio(a) { $err("ohio: " + $ys(a) + "\n"); throw { $exit: 1 }; }
function $g(x) {            /* C's %g */
  if (x !== x) return "nan";
  if (x === Infinity) return "inf";
  if (x === -Infinity) return "-inf";
  if (x === 0) return (1 / x < 0) ? "-0" : "0";
  const m = x.toExponential(5), ex = parseInt(m.slice(m.indexOf("e") + 1), 10);
  if (ex < -4 || ex >= 6) {
    let mant = m.slice(0, m.indexOf("e"));
    if (mant.indexOf(".") >= 0) mant = mant.replace(/0+$/, "").replace(/\.$/, "");
    return mant + "e" + (ex < 0 ? "-" : "+") + String(Math.abs(ex)).padStart(2, "0");
  }
  let f = x.toFixed(Math.max(0, 5 - ex));
  if (f.indexOf(".") >= 0) f = f.replace(/0+$/, "").replace(/\.$/, "");
  return f;
}
function $fmt(f, a) {       /* a small printf for extern shims */
  let ai = 0, o = "";
  for (let i = 0; i < f.length; i++) {
    if (f[i] !== "%") { o += f[i]; continue; }
    i++;
    let flags = "", width = "", prec = null;
    while ("-+ 0#".includes(f[i])) flags += f[i++];
    if (f[i] === "*") { width = String(Number(a[ai++])); i++; } else while (f[i] >= "0" && f[i] <= "9") width += f[i++];
    if (f[i] === ".") {
      i++; prec = "";
      if (f[i] === "*") { prec = String(Number(a[ai++])); i++; } else while (f[i] >= "0" && f[i] <= "9") prec += f[i++];
      prec = +prec || 0;
    }
    while ("lhzjtqL".includes(f[i])) i++;
    const k = f[i]; let s;
    const un = (v) => typeof v === "bigint" ? BigInt.asUintN(64, v) : (v >>> 0);
    switch (k) {
      case "d": case "i": s = String(a[ai++]); break;
      case "u": s = String(un(a[ai++])); break;
      case "x": s = un(a[ai++]).toString(16); break;
      case "X": s = un(a[ai++]).toString(16).toUpperCase(); break;
      case "c": s = String.fromCharCode(Number(a[ai++])); break;
      case "s": s = $cs(Number(a[ai++])); if (prec !== null) s = s.slice(0, prec); break;
      case "g": s = $g(Number(a[ai++])); break;
      case "f": s = Number(a[ai++]).toFixed(prec === null ? 6 : prec); break;
      case "e": s = Number(a[ai++]).toExponential(prec === null ? 6 : prec); break;
      case "p": s = "0x" + Number(a[ai++]).toString(16); break;
      case "%": s = "%"; break;
      default: s = "%" + k;
    }
    if (width && s.length < +width) {
      if (flags.includes("-")) s = s.padEnd(+width);
      else if (flags.includes("0") && "diuxXfge".includes(k)) s = (s[0] === "-" ? "-" : "") + s.replace(/^-/, "").padStart(+width - (s[0] === "-" ? 1 : 0), "0");
      else s = s.padStart(+width);
    }
    o += s;
  }
  return o;
}
let $rs = 1;
const $shim = {
  puts: (p) => { $w($cs(p) + "\n"); return 1; },
  putchar: (c) => { $w(String.fromCharCode(Number(c) & 255)); return Number(c); },
  printf: (f, ...a) => { const s = $fmt($cs(f), a); $w(s); return s.length; },
  strlen: (p) => { let e = p; while ($u8[e]) e++; return BigInt(e - p); },
  strcmp: (a, b) => { const x = $cs(a), y = $cs(b); return x < y ? -1 : x > y ? 1 : 0; },
  malloc: (n) => $alloc(Number(n)), calloc: (c, s) => $alloc(Number(c) * Number(s)), free: (p) => $free(p),
  memset: (d, v, n) => { $u8.fill(Number(v) & 255, d, d + Number(n)); return d; },
  memcpy: (d, s, n) => { $u8.copyWithin(d, s, s + Number(n)); return d; },
  exit: (c) => { throw { $exit: Number(c) }; },
  abs: (x) => Math.abs(Number(x)), sqrt: Math.sqrt, sin: Math.sin, cos: Math.cos, tan: Math.tan, atan2: Math.atan2,
  pow: Math.pow, floor: Math.floor, ceil: Math.ceil, fabs: Math.abs, fmod: (a, b) => a % b, exp: Math.exp, log: Math.log, log10: Math.log10,
  rand: () => ($rs = (Math.imul($rs, 1103515245) + 12345) & 0x7fffffff), srand: (s) => { $rs = Number(s) | 0; },
  time: () => BigInt(Math.floor(Date.now() / 1000)), clock: () => BigInt(Math.floor(performance.now() * 1000)),
};
function $X(name) {
  const f = (globalThis.kyExterns && globalThis.kyExterns[name]) || $shim[name];
  return f || (() => { throw new Error("kirky: extern `" + name + "` has no JS shim; set globalThis.kyExterns." + name); });
}
