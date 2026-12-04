# DESIGN-LOG: kirky site

Mode: **Adaptive** (a public project site for developers). Run type: **Landing** (a new site, so the landing is the work). Bounded run: the panel of five reference seats was NOT convened (no sub-agents were run); see Compliance Check.

## 1. Traversal Plan
Brief: a deploy-ready front end for kirky, a brainrot systems language with LLVM, JS and C99 targets, with a playground that runs the real compiler.
Tooling inventory: browser pane (render + measure) used; node build script (figures + figure check) used; no graph, diagram or sub-agent tooling used.
Pages (multi-page): index, playground, language, targets, examples, get. Shared nav and footer.
Seed (labels as in the DADA anchor graph, not re-verified by grep this run): Stance Adaptive/MAYA; first-screen rule; landing summarizes the whole site; legibility probe.
Inventory and the figure for each page: playground = wasm KB; language = reserved-word count; examples = program count and identical runs; get = lines of C; targets = the one source fanned to three emitted snippets.
Form: poster on one heavy grid. Source block on top, three strips (LLVM, JS, C99) with real emitted code and bars proportional to emitted line count, four tiles for the other pages.

### Frontier
| Candidate | From | Status |
|---|---|---|
| JS bar counts the embedded runtime (136 lines vs 16/25) | strip bars | DEFERRED: stated on targets page, bar kept honest as emitted size |
| Playground syntax highlighting | playground | DEFERRED (out of landing scope) |
| Panel round on the rendered hero | process | OPEN (not run) |
| Dark-mode `.src` label unreadable | measurement | TAKEN (M2) |

## 2. Decision Records
- **M1 (BREAK), the landing is a compiler poster, not a hero headline.** The source line fans out to the three real outputs. Advanced pole: brainrot slang as heavy poster type with acid/hot/cobalt/orange ink. Acceptable pole: every tile is a labelled link, all text is real figures from a build-time run.
- **M2 (KEEP-THE-RULE).** Dark mode made the source block's label dark on dark. Fixed by pinning that block's colours. Depends on M1.
- **M3.** Figures are never typed: `tools/build_site.mjs` measures them and `--check` fails on drift.
- **M4.** Phone version is the same poster restacked (source, strips, tiles), glyph rows hidden. Complete in the first viewport.

## 3. Panel Reports
None filed. R0 premortem is N/A (no prior site). The author alone judged the hero; that is not a panel.

## 4. Anchor Ledger
Visited: Adaptive/MAYA, First screen rule, Landing summarizes the site, Legibility probe (self-run only).

## 5. Compliance Check
- Run type stated: yes (Landing). Mode stated: yes (Adaptive).
- First screen rule, measured in the built-in browser: 1280x800 hero bottom edge y=641 (< 800), no horizontal scroll. 375x812 (reported by the pane as 491x1064 scaled) bottom y=726 of 1064, i.e. above the fold, no horizontal scroll, no overflowing tile or strip.
- Legibility probe: from the first screen the visitor can trace the one source line to its `printf` / `$w` / `ky_printf` call (highlighted) and name the playground and language pages. Self-checked only.
- Figure check: `node tools/build_site.mjs --check` passes.
- NOT done: the five-seat panel, S3 quiet rounds, the S4 push. The run is incomplete under the bound. Resume: convene Arnheim, Cairo, Krug and Debord on the rendered hero at 1280x800 and 375x812 with `site/figures.json` as the evidence file.


---
# Round 2: "C+ redo" (owner grade C+: front end and logo weak; wasm target requested)
Mode Adaptive, run type Landing + Full revamp of every page. **Cost setting: lean** (the new dada default). Kept: the headline and the poster idea.
- **M5 (BREAK) full visual revamp.** Neo-brutalist poster becomes a sticker system: warm paper, hard offset shadows, rounded cards, terminal-window code blocks with filename bars, four target colours (violet LLVM, sun JS, sky C99, pink WASM), numbered sections, footer wordmark.
- **M6 new logo**: a round pink blob face with a lime sprout (touch grass). Favicon redrawn heavier for 16px, dark-scheme variant kept. Hero mascot.
- **M7 WebAssembly backend.** `--target wasm` emits wasm32 LLVM IR; clang and wasm-ld link a real .wasm; a node host (`src/wasm_host.mjs`, embedded) supplies printf, calloc and friends. All 9 programs print identical output on 4 targets (36 runs). The playground can show the wasm32 IR but cannot assemble a .wasm in the tab.
## Panel Report, round R1 (WHOLE), lean: 3 seats, haiku-class, one round, evidence in design-panel/evidence-r1.md; verdicts in design-panel/r1/
| Seat | Verdict | Objections | Resolution |
|---|---|---|---|
| Krug | ADAPT | no plain-words line; phone nav drops pages; trace unlabeled; marquee noise | ADAPT: subhead added (desktop; hidden on phone to keep the hero above the fold); phone nav shows all five page links; "yap = print" label; Get tile renamed "Get it"; marquee moved below the fold |
| Debord | ADAPT | "4 targets" overclaims (wasm needs CLI); bars mix units; "36 identical runs" unverifiable | ADAPT: one unit (bytes of emitted output, JS incl. runtime, stated on the page); wasm caveat stated in Proof section; tile says "9 programs x 4 targets = 36 runs, compared at build" |
| Arnheim | ADAPT | competing centres; strips and tiles equal weight; logo at 16px | ADAPT: source line enlarged, playground tile neutral paper, header logo enlarged, favicon heavier. DEFERRED: unframing the strips into one ruled group, cutting a tile |
Fixes after the round are measured, not re-judged (lean, Bounded). Measured: 1280x800 hero bottom edge 666; 375x812 hero bottom edge 760; no horizontal page scroll; figure check passes (18 figures, 36 runs).
## Compliance, round 2
Setting lean: 3 seats (Krug, Debord, Arnheim) on haiku-class models, 1 round, no R0 agents, no S3 second round, no S4 push. Contract items relaxed by lean: one agent per seat not per reference; quiet-round S3 replaced by measurement. Resume with `full` to close: the deferred strip regrouping and a re-judging round.
