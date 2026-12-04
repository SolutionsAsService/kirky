# Evidence, round 1 (kirky site v2, "C+ redo")
Site: http://localhost:8765/ (source in site/, pages in site-src/). Built figures in site/figures.json.
Headline kept from v1: "A systems language IN BRAINROT. One source, 4 targets."
Hero (1280x800): poster grid bottom edge y=666 (<800), no horizontal scroll, no overflowing tile.
Hero (375x812): bottom edge y=761 (<812), no horizontal scroll.
Hero contents: source block `yap("we are so back")` linking to targets; four strips (LLVM 16 lines, JS 136 lines, C99 25 lines, WASM 366 bytes, each showing the real emitted call with the token highlighted, plus a bar of emitted size); four tiles: Playground 110 KB (the compiler itself as wasm), Language 46 reserved words, Examples 5 programs / 36 identical runs, Get 3053 lines of C. Below: a lime keyword marquee.
Facts: all 9 programs print identical output on llvm, c, js, wasm (36 runs, checked at build). JS bar counts the embedded runtime (136 lines). The wasm target needs clang+wasm-ld and a node host to run; the browser playground compiles to JS (runs it) and can show LLVM/C/wasm32-IR text, but cannot assemble a .wasm in the tab.
Logo: round pink blob face with a lime sprout (touch grass), two pill eyes, smile; favicon has a dark-scheme variant.
Screenshots: C:\Users\noahb\.claude\projects\E--miniature-viewer\630af102-1ea8-412d-b518-1d93b87d3f52\tool-results\mcp-Claude_Browser-blob-1796407212336-wfnnen.jpg (desktop), ...blob-1796407228319-9mqgci.jpg (phone). Look only if you can view images; otherwise judge from this text and say you did.
