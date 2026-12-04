# kirky

A low-level systems language written in 2020s brainrot. Think LOLCODE's
`HAI`/`KTHXBYE` energy, but the semantics are closer to an esoteric Go + Rust:
typed, no GC, raw pointers, structs, manual memory, `defer`, and a real
compiler that lowers to **LLVM IR** and lets **clang/LLVM** optimize and link a
native executable.

```kirky
yo chat
ngl the smallest kirky program

cook main()
  yap("hello chat, we are so back")
ong

touch grass
```

Every file opens with `yo chat` and ends with `touch grass`. Blocks close with `ong`.

Live site (with an in-browser playground running the real compiler): https://kirky.shadw.app/

## Quick start

The compiler is 3000 lines of C23 with no dependencies. You need `clang` (LLVM 15+) to build it and, for the
LLVM and C targets, to compile the output. The JS target needs `node` to run.

```sh
clang -std=c23 -O2 -fwrapv -w src/*.c -o kirky     # or: make   /   build.cmd on Windows
./kirky run examples/hello.ky                      # LLVM IR -> clang -> run
./kirky run examples/hello.ky --target js          # JavaScript, run with node
./kirky run examples/hello.ky --target c           # C99, compiled with clang, run
./kirky run examples/hello.ky --target wasm        # wasm32 via clang + wasm-ld, run with node (also writes a .mjs host on build)
./kirky build examples/fizzbuzz.ky -o fizz         # native executable
./kirky emit examples/hello.ky --target js         # print the generated code
python tests/run.py                                # every example on every target
```

Flags: `--target llvm|js|c|wasm`, `-o FILE`, `-O0..3`, `-l LIB`, `-- args`. Environment: `KIRKY_CLANG`, `LLVM_HOME`, `KIRKY_NODE`.

## The vibe check (cheat sheet)

| Kirky | Means | Like |
|---|---|---|
| `yo chat` … `touch grass` | program start / end | `HAI` … `KTHXBYE` |
| `ngl …` | line comment | `//` |
| `rant … tldr` | block comment | `/* */` |
| `cook f(a: T) -> T` … `ong` | function | `fn` / `func` |
| `fanum tax f(a: T, ...) -> T` | import a C function (extern, variadic ok) | `extern "C"` |
| `drip Name` fields `ong` | struct | `struct` |
| `bussin K: T = lit` | global constant | `const` |
| `lowkey x = e` | immutable local | `let` |
| `highkey x = e` | mutable local | `let mut` |
| `sus c` / `nah sus c` / `nah` / `ong` | if / else if / else | `if` |
| `grind c` … `ong` | while | `while` |
| `mog i in a..b` / `a..=b` | for over a range | `for i in a..b` |
| `locked in` … `ong` | infinite loop | `loop` |
| `ghost` / `ratio` | break / continue | |
| `yeet e` | return | `return` |
| `later f(x)` | defer, runs on every exit, last in first out | Go `defer` |
| `e glowup T` | cast | Rust `as` |
| `nocap` / `cap` | true / false | |
| `nada` | null pointer | `nil` |
| `rent(T, n)` | zeroed heap array of `n` T (calloc) | `new` / `calloc` |
| `evict(p)` | free | |
| `chonk(T)` | size of T in bytes | `sizeof` |
| `yap(a, b, …)` | print values space separated, with newline | `println` |
| `mutter(…)` | same, without the newline | `print` |
| `spit(c)` | print one `npc` as a character | `putchar` |
| `ohio("msg")` | panic: message to stderr, exit code 1 | `panic` |

### Types

| Kirky | Is |
|---|---|
| `npc` | `u8` (also the type of `'c'` char literals) |
| `mid` | `i16` |
| `rizz` | `i32` (default integer literal type) |
| `gyatt` | `i64` |
| `sigma` | `u32` |
| `skibidi` | `u64` (also usize) |
| `aura` / `lowaura` | `f64` / `f32` |
| `vibe` | `bool` |
| `yap` | string: Go-style fat pointer `{ ptr: *npc, len: gyatt }` |
| `*T` | raw pointer; `*nothin` is `void*` |
| `nothin` | no value (return type only, or behind a pointer) |

Names of builtin types, keywords and builtins are reserved.

### Rules of the road

* Statements end at a newline (or a top level comma, so one-liners work:
  `sus x > 3, yeet 1, ong`). Newlines inside `(` `[` `{` don't count.
* Typing is strict like Rust: `rizz + gyatt` is a compile error, convert with
  `glowup`. Bare integer literals take the type the context wants
  (`lowkey n: gyatt = 5`, `x + 1`, `f(2)`).
* `lowkey` locals can't be reassigned or have fields written; `highkey` can.
  Writing through a pointer is always allowed. Params are mutable like Go.
* Struct fields auto-deref through pointers (`node.next`), like Go. `&x` takes
  an address, `*p` dereferences, `p[i]` indexes pointer memory, and `p + n`
  is pointer arithmetic in elements. Struct literal: `Vec2{ x: 1.0, y: 2.0 }`
  (omitted fields are zeroed).
* `&&` and `||` short circuit. Integer overflow wraps. `>>` is arithmetic for
  signed types and logical for unsigned. Integer division by zero is undefined,
  as in C.
* `later` is only allowed at the top level of a `cook` (not inside `sus`,
  `grind`, `mog`), runs when the function exits through `yeet` or by falling
  off the end, and only if execution got past the `later`.
* A function that falls off the end returns zero. `main` may return `rizz`
  (the exit code) or nothing.
* Memory is yours: `rent` / `evict` are calloc / free. There is no borrow
  checker. The compiler cannot save you from a use after free, that is on you.
* Strings are not NUL terminated by value: pass `s.ptr` to C. `s[i]` reads a byte.

### More examples

See [`examples/`](examples): `fizzbuzz.ky`, `linked_list.ky` (heap + `later`),
`sigma_math.ky` (structs, floats, casts, sieve on rented memory),
`ffi_and_strings.ky` (libc via `fanum tax`).

## How it works

```
source.ky -> lexer -> parser -> sema (type check) -> LLVM IR | JavaScript | C99
```

* `src/lex.c`, `src/parse.c`: hand-written, newline-sensitive.
* `src/sema.c`: the type checker. Annotates the tree and inserts the casts the backends need.
* `src/gen_llvm.c`: textual LLVM IR (opaque pointers). Locals are `alloca`s hoisted to the entry block, so `mem2reg` / SROA make them SSA at `-O1`+.
* `src/gen_c.c`: readable C99, built with `-fwrapv`.
* `src/gen_js.c` + `src/prelude.js`: JS with one 64 MB `ArrayBuffer` as linear memory, so pointers, structs and `rent` behave as native. i64/u64 are BigInt. Runs in node, browsers and workers.
* `--target wasm`: the LLVM backend retargeted to wasm32, linked by clang and wasm-ld; `src/wasm_host.mjs` supplies printf, calloc and the other libc imports under node.
* `src/wasm.c`: freestanding wasm32 entry. The same sources build `kirky.wasm`, which powers the site playground.

Every example and test program must print identical output on all four targets; `python tests/run.py` checks it.
`chonk(*T)` differs between native (8) and JS (4); the examples avoid printing it.

## The site

`site-src/` holds page sources, `tools/build_site.mjs` renders them into `site/` and measures every figure on the landing page (line counts, the differential matrix, wasm size, lines of C) from a real run; `node tools/build_site.mjs --check` fails if anything drifted. The repo is deploy-ready for Vercel and Shadw from the root (`vercel.json`, output `site/`). `DESIGN-LOG.md` records the design process.

## Status

v0.2: a small but real language, rewritten in C with four targets. Not yet: enums/match, generics, slices,
fixed arrays, function pointers, multi-file modules, string concatenation.
The intended next steps are in the issue tracker of your heart.

MIT licensed.
