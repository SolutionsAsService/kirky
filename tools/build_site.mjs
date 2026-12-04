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
const gen = { llvm: emit('llvm'), js: emit('js'), c: emit('c') };
const lines = (s) => s.replace(/\n$/, '').split('\n').length;
const pick = (s, needle) => { const l = s.split('\n').find((x) => x.includes(needle)); if (!l) throw new Error('snippet not found: ' + needle); return l.trim().replace(/^%t\d+ = /, ''); };
const snip = {
  llvm: pick(gen.llvm, '@printf(ptr'),
  js: pick(gen.js, '$w("we are'),
  c: pick(gen.c, 'ky_printf("we'),
};
const nLines = { llvm: lines(gen.llvm), js: lines(gen.js), c: lines(gen.c) };
const maxLines = Math.max(...Object.values(nLines));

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
  for (const tg of ['llvm', 'c', 'js']) {
    const r = spawnSync(EXE, ['run', path.join(root, t), '--target', tg], { cwd: root, encoding: 'utf8' });
    row[tg] = r.stdout.replace(/\r\n/g, '\n') === want && r.status === wantCode;
  }
  matrix.push(row);
}
const passed = matrix.reduce((n, r) => n + r.llvm + r.c + r.js, 0), total = matrix.length * 3;
if (passed !== total) throw new Error(`differential matrix not green: ${passed}/${total}`);

const wasm = fs.readFileSync(path.join(root, 'web', 'kirky.wasm'));
const cloc = fs.readdirSync(path.join(root, 'src')).filter((f) => /\.(c|h)$/.test(f))
  .reduce((n, f) => n + lines(read('src/' + f)), 0);
const F = {
  llvm_lines: nLines.llvm, js_lines: nLines.js, c_lines: nLines.c,
  llvm_pct: Math.max(4, Math.round(nLines.llvm / maxLines * 100)), js_pct: Math.round(nLines.js / maxLines * 100), c_pct: Math.max(4, Math.round(nLines.c / maxLines * 100)),
  words: words.length, examples: exFiles.length, tests: tests.length, runs: total,
  wasm_kb: Math.round(wasm.length / 1024), cloc,
  targets: 3,
};

// ------------------------------------------------------------------ shared chrome
const NAV = [['index.html', 'home'], ['playground.html', 'playground'], ['language.html', 'language'], ['targets.html', 'targets'], ['examples.html', 'examples'], ['get.html', 'get']];
const ICON = '<svg viewBox="0 0 64 64" aria-hidden="true"><rect width="64" height="64" rx="10" fill="#0b0b0b"/><path fill="#c8ff2e" d="M15 12h11v17l16-17h14L38 31l20 21H43L26 35v17H15z"/></svg>';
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
const footer = `<footer><div class="wrap"><div>${NAV.map(([f, n]) => `<a href="${f}">${n}</a>`).join('')}<a href="https://github.com/SolutionsAsService/kirky">source</a></div><div>kirky ${F.cloc} lines of C. MIT licensed. touch grass.</div></div></footer>`;

function kwTable() {
  return keywords.map((g) => `<h3>${esc(g.group)}</h3><div class="tablewrap"><table><thead><tr><th>kirky</th><th>means</th><th>like</th></tr></thead><tbody>${g.items.map((i) => `<tr><td><code>${esc(i.w)}</code></td><td>${i.means}</td><td>${esc(i.like || '')}</td></tr>`).join('')}</tbody></table></div>`).join('\n');
}
function matrixTable() {
  const mark = (b) => (b ? '<span class="ok">same</span>' : 'DIFF');
  return `<div class="tablewrap"><table class="matrix proof"><thead><tr><th>program</th><th>llvm</th><th>c</th><th>js</th></tr></thead><tbody>${matrix.map((r) => `<tr><td><code>${esc(r.t)}</code></td><td>${mark(r.llvm)}</td><td>${mark(r.c)}</td><td>${mark(r.js)}</td></tr>`).join('')}</tbody></table></div>`;
}
function exampleBlocks() {
  return exFiles.map((f) => {
    const id = f.replace(/\.ky$/, '');
    const m = exampleMeta[id] || { title: id, blurb: '' };
    const src = fs.readFileSync(path.join(exDir, f), 'utf8');
    return `<article class="ex" id="${id}"><header><h3>${esc(m.title)}</h3><a href="playground.html#ex=${id}">open in playground &rarr;</a></header><p>${m.blurb}</p><pre><code>${highlight(src)}</code></pre></article>`;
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
};
fs.rmSync(fibFile, { force: true });
const hit = (line, tok) => esc(line).replace(tok, '<b class="hit">' + tok + '</b>');
const TOKENS = {
  'snipm:llvm': hit(snip.llvm, 'printf'), 'snipm:js': hit(snip.js, '$w'), 'snipm:c': hit(snip.c, 'ky_printf'),
  'fib-src': esc(FIB_SRC), 'fib-llvm': esc(fib.llvm), 'fib-js': esc(fib.js), 'fib-c': esc(fib.c),
  ...Object.fromEntries(Object.entries(F).map(([k, v]) => [`fig:${k}`, String(v)])),
  'snip:llvm': esc(snip.llvm), 'snip:js': esc(snip.js), 'snip:c': esc(snip.c),
  footer, keywords: kwTable(), matrix: matrixTable(), examples: exampleBlocks(),
  'hero-src': esc('yap("we are so back")'),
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
