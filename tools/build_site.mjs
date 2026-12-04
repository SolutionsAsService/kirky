// Builds site/ from site-src/ and measures every figure the landing page prints.
//   node tools/build_site.mjs          write site/*.html, site/examples.js, copy wasm + examples
//   node tools/build_site.mjs --check  rebuild into memory and fail if anything on disk differs (figure check)
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const EXE = path.join(root, process.platform === 'win32' ? 'kirky.exe' : 'kirky');
const SITE = 'https://kirky.shadw.app';
const check = process.argv.includes('--check');
const out = new Map(); // relative path -> Buffer|string

const read = (p) => fs.readFileSync(path.join(root, p), 'utf8');
const esc = (s) => s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
const run = (args, input) => spawnSync(EXE, args, { cwd: root, encoding: 'utf8', input });

// ------------------------------------------------------------------ measured figures
const HERO_SRC = 'yo chat\n\ncook main()\n  yap("we are so back")\nong\n\ntouch grass\n';
const heroFile = path.join(root, 'tests', '.hero.ky');
fs.mkdirSync(path.dirname(heroFile), { recursive: true });
fs.writeFileSync(heroFile, HERO_SRC);
const emit = (t) => { const r = run(['emit', heroFile, '--target', t]); if (r.status) throw new Error('hero compile failed: ' + r.stderr); return r.stdout; };
const gen = { llvm: emit('llvm'), js: emit('js'), c: emit('c'), wasm: emit('wasm') };
const heroWasm = path.join(root, 'tests', '.hero.wasm');
{ const r = run(['build', heroFile, '--target', 'wasm', '-o', heroWasm]); if (r.status) throw new Error('hero wasm build failed: ' + r.stderr); }
const wasmBytes = fs.readFileSync(heroWasm);
fs.rmSync(heroWasm, { force: true }); fs.rmSync(heroWasm.replace(/\.wasm$/, '.mjs'), { force: true });
const lines = (s) => s.replace(/\n$/, '').split('\n').length;
const pick = (s, needle) => { const l = s.split('\n').find((x) => x.includes(needle)); if (!l) throw new Error('snippet not found: ' + needle); return l.trim().replace(/^%t\d+ = /, ''); };
const snip = {
  llvm: pick(gen.llvm, '@printf(ptr'),
  js: pick(gen.js, '$w("we are'),
  c: pick(gen.c, 'ky_printf("we'),
};
const bytesOf = (x) => Buffer.byteLength(x);
const nLines = { llvm: lines(gen.llvm), js: lines(gen.js), c: lines(gen.c), wasm: lines(gen.wasm) };
const nBytes = { llvm: bytesOf(gen.llvm), js: bytesOf(gen.js), c: bytesOf(gen.c), wasm: wasmBytes.length };
const maxLines = Math.max(...Object.values(nBytes));

const keywords = JSON.parse(read('site-src/keywords.json'));
const words = keywords.flatMap((g) => g.items.map((i) => i.w));
const checkable = keywords.flatMap((g) => g.items.filter((i) => !i.nocheck).map((i) => i.w));
const badWords = [];
for (const w of checkable) {
  const f = path.join(root, 'tests', '.kw.ky');
  fs.writeFileSync(f, `yo chat\ncook main()\n  lowkey ${w} = 1\nong\ntouch grass\n`);
  const e = run(['emit', f]);
  if (!(e.status && /reserved kirky word|is not a type/.test(e.stderr))) badWords.push(w);
}
if (badWords.length) throw new Error('keywords.json lists words the compiler does not reserve: ' + badWords.join(', '));

const exampleMeta = JSON.parse(read('site-src/examples.json'));
const exDir = path.join(root, 'examples');
const exFiles = fs.readdirSync(exDir).filter((f) => f.endsWith('.ky')).sort();
const tests = [...exFiles.map((f) => `examples/${f}`),
  ...fs.readdirSync(path.join(root, 'tests')).filter((f) => f.endsWith('.ky') && fs.existsSync(path.join(root, 'tests', f.replace('.ky', '.out')))).sort().map((f) => `tests/${f}`)];
const matrix = [];
for (const t of tests) {
  const base = path.join(root, t.replace(/\.ky$/, ''));
  const want = fs.readFileSync(base + '.out', 'utf8').replace(/\r\n/g, '\n');
  const wantCode = fs.existsSync(base + '.code') ? +fs.readFileSync(base + '.code', 'utf8') : 0;
  const row = { t };
  for (const tg of ['llvm', 'c', 'js', 'wasm']) {
    const r = spawnSync(EXE, ['run', path.join(root, t), '--target', tg], { cwd: root, encoding: 'utf8' });
    row[tg] = r.stdout.replace(/\r\n/g, '\n') === want && r.status === wantCode;
  }
  matrix.push(row);
}
const passed = matrix.reduce((n, r) => n + r.llvm + r.c + r.js + r.wasm, 0), total = matrix.length * 4;
if (passed !== total) throw new Error(`differential matrix not green: ${passed}/${total}`);

const wasm = fs.readFileSync(path.join(root, 'web', 'kirky.wasm'));
const cloc = fs.readdirSync(path.join(root, 'src')).filter((f) => /\.(c|h)$/.test(f))
  .reduce((n, f) => n + lines(read('src/' + f)), 0);
const F = {
  llvm_lines: nLines.llvm, js_lines: nLines.js, c_lines: nLines.c,
  wasm_bytes: wasmBytes.length, llvm_bytes: nBytes.llvm, js_bytes: nBytes.js, c_bytes: nBytes.c, wasm_pct: Math.max(4, Math.round(nBytes.wasm / maxLines * 100)),
  llvm_pct: Math.max(4, Math.round(nBytes.llvm / maxLines * 100)), js_pct: Math.round(nBytes.js / maxLines * 100), c_pct: Math.max(4, Math.round(nBytes.c / maxLines * 100)),
  words: words.length, examples: exFiles.length, tests: tests.length, runs: total,
  wasm_kb: Math.round(wasm.length / 1024), cloc,
  targets: 4,
};

// ------------------------------------------------------------------ shared chrome
const NAV = [['index.html', 'home'], ['playground.html', 'playground'], ['language.html', 'language'], ['targets.html', 'targets'], ['examples.html', 'examples'], ['get.html', 'get']];
const ICON = '<svg viewBox="0 0 64 64" aria-hidden="true"><circle cx="32" cy="37" r="24" fill="#ff4fa3" style="stroke:var(--ink)" stroke-width="5"/><rect x="21.5" y="27" width="7" height="14" rx="3.5" style="fill:var(--ink)"/><rect x="35.5" y="27" width="7" height="14" rx="3.5" style="fill:var(--ink)"/><path d="M24 47q8 7 16 0" fill="none" style="stroke:var(--ink)" stroke-width="4.5" stroke-linecap="round"/><path d="M32 13C32 6 26 4 21 6c1 5 5 8 11 7zM32 13c0-7 6-9 11-7-1 5-5 8-11 7z" fill="#b6ff3b" style="stroke:var(--ink)" stroke-width="3" stroke-linejoin="round"/></svg>';
const head = (title, desc, file) => `<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${esc(title)}</title>
<meta name="description" content="${esc(desc)}">
<link rel="icon" href="favicon.svg" type="image/svg+xml">
<link rel="canonical" href="${SITE}/${file === 'index.html' ? '' : file.replace(/\.html$/, '')}">
<meta property="og:type" content="website"><meta property="og:title" content="${esc(title)}"><meta property="og:description" content="${esc(desc)}">
<meta property="og:url" content="${SITE}/${file === 'index.html' ? '' : file.replace(/\.html$/, '')}">
<meta name="twitter:card" content="summary">
<meta name="theme-color" content="#c8ff2e">
<link rel="stylesheet" href="style.css">`;
const nav = (cur) => `<a class="skip" href="#main">Skip to content</a>
<header class="bar"><a class="brand" href="index.html" aria-label="kirky home">${ICON}kirky</a>
<nav aria-label="Main">${NAV.slice(1).map(([f, n]) => `<a href="${f}"${f === cur ? ' aria-current="page"' : ''}>${n}</a>`).join('')}<a class="gh" href="https://github.com/SolutionsAsService/kirky">github</a></nav></header>`;
const footer = `<footer><div class="wrap"><div class="big">${ICON}kirky</div><div class="links">${NAV.map(([f, n]) => `<a href="${f}">${n}</a>`).join('')}<a href="https://github.com/SolutionsAsService/kirky">source</a></div><small>${F.cloc} lines of C. LLVM, JS, C99 and WASM. MIT licensed. touch grass.</small></div></footer>`;

function kwTable() {
  return keywords.map((g) => `<h3>${esc(g.group)}</h3><div class="tablewrap"><table><thead><tr><th>kirky</th><th>means</th><th>like</th></tr></thead><tbody>${g.items.map((i) => `<tr><td><code>${esc(i.w)}</code></td><td>${i.means}</td><td>${esc(i.like || '')}</td></tr>`).join('')}</tbody></table></div>`).join('\n');
}
function matrixTable() {
  const mark = (b) => (b ? '<span class="ok">same</span>' : 'DIFF');
  return `<div class="tablewrap"><table class="matrix proof"><thead><tr><th>program</th><th>llvm</th><th>c</th><th>js</th><th>wasm</th></tr></thead><tbody>${matrix.map((r) => `<tr><td><code>${esc(r.t)}</code></td><td>${mark(r.llvm)}</td><td>${mark(r.c)}</td><td>${mark(r.js)}</td><td>${mark(r.wasm)}</td></tr>`).join('')}</tbody></table></div>`;
}
function exampleBlocks() {
  return exFiles.map((f) => {
    const id = f.replace(/\.ky$/, '');
    const m = exampleMeta[id] || { title: id, blurb: '' };
    const src = fs.readFileSync(path.join(exDir, f), 'utf8');
    return `<article class="ex" id="${id}"><header><h3>${esc(m.title)}</h3><a href="playground.html#ex=${id}">open in playground &rarr;</a></header><p>${m.blurb}</p><pre data-t="${id}.ky"><code>${highlight(src)}</code></pre></article>`;
  }).join('\n');
}
const KW = new Set(words);
function highlight(src) {
  return esc(src).split('\n').map((line) => {
    const ci = line.search(/\bngl\b/);
    let code = ci >= 0 ? line.slice(0, ci) : line, cm = ci >= 0 ? line.slice(ci) : '';
    code = code.replace(/&quot;(?:[^&]|&(?!quot;))*?&quot;/g, (m) => `<span class="st">${m}</span>`)
      .replace(/\b[A-Za-z_][A-Za-z0-9_]*\b/g, (w, off, s) => (KW.has(w) && !/<span class="st">[^<]*$/.test(s.slice(0, off)) ? `<span class="${/^(npc|mid|rizz|gyatt|sigma|skibidi|aura|lowaura|vibe|nothin|yap)$/.test(w) ? 'ty' : 'kw'}">${w}</span>` : w));
    return code + (cm ? `<span class="cm">${cm}</span>` : '');
  }).join('\n');
}

const NL = String.fromCharCode(10);
const FIB_SRC = ['yo chat', '', 'cook fib(n: rizz) -> rizz', '  sus n < 2', '    yeet n', '  ong', '  yeet fib(n - 1) + fib(n - 2)', 'ong', '', 'cook main()', '  yap(fib(10))', 'ong', '', 'touch grass', ''].join(NL);
const fibFile = path.join(root, 'tests', '.fib.ky');
fs.writeFileSync(fibFile, FIB_SRC);
const fibEmit = (t) => run(['emit', fibFile, '--target', t]).stdout;
const block = (s, startRe) => { const m = startRe.exec(s); if (!m) throw new Error('fib block not found: ' + startRe); const j = s.indexOf(NL + '}' + NL, m.index); return s.slice(m.index, j + 3); };
const fib = {
  llvm: block(fibEmit('llvm'), /define i32 @ky\.fib/),
  js: block(fibEmit('js'), /function ky_fib/),
  c: block(fibEmit('c'), /static int32_t ky_fib\([^)]*\) \{/),
  wasm: block(fibEmit('wasm'), /define i32 @ky\.fib/),
};
fs.rmSync(fibFile, { force: true });
const hit = (line, tok) => esc(line).replace(tok, '<b class="hit">' + tok + '</b>');
const TOKENS = {
  'snipm:llvm': hit(snip.llvm, 'printf'), 'snipm:js': hit(snip.js, '$w'), 'snipm:c': hit(snip.c, 'ky_printf'),
  'fib-src': esc(FIB_SRC), 'fib-llvm': esc(fib.llvm), 'fib-js': esc(fib.js), 'fib-c': esc(fib.c), 'fib-wasm': esc(fib.wasm),
  'snipm:wasm': esc(Array.from(wasmBytes.subarray(0, 8), (b) => b.toString(16).padStart(2, '0').toUpperCase()).join(' ')).replace('61 73 6D', '<b class="hit">61 73 6D</b>') + ' ...',
  marquee: ['yo chat', ...words, 'touch grass'].map((w) => '<span>' + esc(w) + '</span>').join('').repeat(2),
  ...Object.fromEntries(Object.entries(F).map(([k, v]) => [`fig:${k}`, String(v)])),
  'snip:llvm': esc(snip.llvm), 'snip:js': esc(snip.js), 'snip:c': esc(snip.c),
  footer, keywords: kwTable(), matrix: matrixTable(), examples: exampleBlocks(),
  'mascot': ICON, 'hero-src': esc('yap("we are so back")'),
};

for (const [file, , ] of NAV) {
  let html = read('site-src/' + file);
  html = html.replace(/\{\{head:([^|}]*)\|([^}]*)\}\}/, (_, t, d) => head(t, d, file))
    .replace(/\{\{nav\}\}/, nav(file))
    .replace(/\{\{([a-z0-9:_-]+)\}\}/g, (m, k) => { if (!(k in TOKENS)) throw new Error(`unknown token ${m} in ${file}`); return TOKENS[k]; });
  out.set('site/' + file, html);
}
out.set('site/examples.js', 'export default ' + JSON.stringify(exFiles.map((f) => {
  const id = f.replace(/\.ky$/, '');
  return { id, title: (exampleMeta[id] || { title: id }).title, src: fs.readFileSync(path.join(exDir, f), 'utf8') };
}), null, 1) + ';\n');
out.set('site/kirky.wasm', wasm);
out.set('site/figures.json', JSON.stringify({ figures: F, hero: { llvm: snip.llvm, js: snip.js, c: snip.c }, matrix }, null, 2) + '\n');
fs.rmSync(heroFile, { force: true });
fs.rmSync(path.join(root, 'tests', '.kw.ky'), { force: true });

// ------------------------------------------------------------------ write or check
let bad = 0;
for (const [rel, data] of out) {
  const p = path.join(root, rel);
  if (check) {
    const cur = fs.existsSync(p) ? fs.readFileSync(p) : null;
    const same = cur && Buffer.compare(cur, Buffer.from(data)) === 0;
    if (!same) { console.error('DRIFT: ' + rel); bad++; }
  } else {
    fs.mkdirSync(path.dirname(p), { recursive: true });
    fs.writeFileSync(p, data);
  }
}
console.log(check ? (bad ? `figure check FAILED (${bad} files drifted)` : `figure check ok: ${Object.keys(F).length} figures, ${total} differential runs, ${words.length} reserved words verified`)
  : `built ${out.size} files; figures: ${JSON.stringify(F)}`);
process.exit(bad ? 1 : 0);
