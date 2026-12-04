CC ?= clang
SRC = src/util.c src/lex.c src/parse.c src/sema.c src/gen_llvm.c src/gen_js.c src/gen_c.c
all: kirky
kirky: src/*.c src/*.h src/prelude.js
	$(CC) -std=c23 -O2 -fwrapv -w src/*.c -o kirky
web/kirky.wasm: src/*.c src/*.h src/prelude.js
	$(CC) --target=wasm32 -std=c23 -O2 -ffreestanding -nostdlib -DKY_WASM -w -Wl,--no-entry -Wl,-z,stack-size=2097152 -Wl,--initial-memory=67108864 $(SRC) src/wasm.c -o web/kirky.wasm
site: kirky web/kirky.wasm
	node tools/build_site.mjs
test: kirky
	python tests/run.py
check: site
	node tools/build_site.mjs --check
.PHONY: all site test check
