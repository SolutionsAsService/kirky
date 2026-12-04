// kirky in the browser: the real compiler (kirky.wasm, built from the C sources) plus a sandboxed runner.
let modPromise = null;

function load() {
  if (!modPromise) modPromise = fetch(new URL('kirky.wasm', import.meta.url)).then((r) => WebAssembly.compileStreaming ? WebAssembly.compileStreaming(r) : r.arrayBuffer().then(WebAssembly.compile));
  return modPromise;
}

export const BACKEND = { llvm: 0, js: 1, c: 2, wasm: 3 };

/** Compile kirky source. Resolves {code} or {error, line}. A fresh instance per call keeps state clean after a trap. */
export async function compile(src, backend) {
  const mod = await load();
  const inst = await WebAssembly.instantiate(mod, {});
  const ex = inst.exports;
  const bytes = new TextEncoder().encode(src);
  if (bytes.length > ex.ky_input_max()) return { error: 'source too big for the playground', line: 0 };
  new Uint8Array(ex.memory.buffer, ex.ky_input(), bytes.length).set(bytes);
  try {
    ex.ky_compile_wasm(bytes.length, backend);
  } catch (e) {
    const u8 = new Uint8Array(ex.memory.buffer);
    const p = ex.ky_err_ptr();
    let n = p;
    while (u8[n]) n++;
    return { error: new TextDecoder().decode(u8.subarray(p, n)), line: ex.ky_err_line() };
  }
  return { code: new TextDecoder().decode(new Uint8Array(ex.memory.buffer, ex.ky_out_ptr(), ex.ky_out_len())) };
}

/** Run compiled JS in a Web Worker (no DOM access, killed after `ms`). */
export function runJs(code, { ms = 5000, onOut, onErr } = {}) {
  return new Promise((resolve) => {
    const prelude = 'self.kyWrite=(s)=>postMessage({o:s});self.kyErr=(s)=>postMessage({e:s});';
    const tail = ';postMessage({done:(typeof kyExit==="number"?kyExit:0)});';
    const url = URL.createObjectURL(new Blob([prelude + code + tail], { type: 'text/javascript' }));
    const w = new Worker(url);
    const finish = (r) => { clearTimeout(t); w.terminate(); URL.revokeObjectURL(url); resolve(r); };
    const t = setTimeout(() => finish({ timeout: true }), ms);
    w.onmessage = (m) => {
      const d = m.data;
      if (d.o !== undefined) onOut && onOut(d.o);
      else if (d.e !== undefined) onErr && onErr(d.e);
      else if (d.done !== undefined) finish({ code: d.done });
    };
    w.onerror = (e) => { onErr && onErr(String(e.message || e)); finish({ code: 1, crashed: true }); };
  });
}
