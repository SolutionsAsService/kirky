@echo off
rem Build the native compiler, the wasm compiler and the site. Needs clang and node on PATH.
clang -std=c23 -O2 -D_CRT_SECURE_NO_WARNINGS -w src/*.c -o kirky.exe || exit /b 1
clang --target=wasm32 -std=c23 -O2 -ffreestanding -nostdlib -DKY_WASM -w -Wl,--no-entry -Wl,-z,stack-size=2097152 -Wl,--initial-memory=67108864 src/util.c src/lex.c src/parse.c src/sema.c src/gen_llvm.c src/gen_js.c src/gen_c.c src/wasm.c -o web/kirky.wasm || exit /b 1
node tools/build_site.mjs
