# Claims check, round 1 (Debord)

Verdict: ADAPT

I did not view the screenshots (this relay cannot see images), so this judges from evidence-r1.md only.

Objections:
1. "One source, 4 targets" implies four equal outputs. The wasm target needs clang, wasm-ld and node, and the tab cannot assemble a .wasm. Fix: caption the wasm strip "CLI only, not runnable in tab", or change the line to "3 in the browser, 4 from the CLI".
2. The size bar mixes units: 16 lines (LLVM), 136 lines (JS, including the embedded runtime), 25 lines (C), 366 bytes (WASM). Fix: one unit (bytes of emitted output) and show the runtime separately or footnote it.
3. "5 programs / 36 identical runs" conflicts with the build facts' 9 programs, and "identical" is a build-time result a visitor cannot re-check. Fix: "9 programs, 36 runs, checked at build <date>", linked to the check script. Also drop "a systems language" unless a page shows a systems feature.

Keep: the syntax itself. yap("we are so back") compiling to targets that print the same output is a checkable claim, so the brainrot reads as the language, not a skin.

Voice: product where it is the keyword layer (yap, the 46 reserved words). Decoration where it is the tagline and the touch-grass logo; those must carry no factual claim.
