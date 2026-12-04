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

## Quick start

You need Python 3.8+ and LLVM (`clang` on `PATH`, or set `KIRKY_CLANG`,
or `LLVM_HOME`).

```sh
python kirky.py run examples/hello.ky          # compile + run
python kirky.py build examples/fizzbuzz.ky -o fizz   # native executable
python kirky.py build prog.ky --keep-ir        # also writes prog.ll
python kirky.py ir prog.ky                     # print the LLVM IR
python tests/run.py                            # run the test suite
```

`kirky.cmd` / `kirky.sh` are thin launchers for the same thing.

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
source.ky -> lexer -> parser -> typed codegen -> LLVM IR (.ll) -> clang -O2 -> native exe
```

* [`kirky/lexer.py`](kirky/lexer.py), [`kirky/parser.py`](kirky/parser.py): hand-written, newline-sensitive.
* [`kirky/codegen.py`](kirky/codegen.py): type checker + textual LLVM IR emitter (opaque pointers,
  so LLVM 15 or newer). Locals are `alloca`s hoisted to the entry block, so
  LLVM's `mem2reg` / SROA turn them into SSA at `-O1` and up.
* [`kirky/driver.py`](kirky/driver.py): finds `clang`, writes the `.ll`, invokes it.

Targets the host (x86-64 assumed for `skibidi` = 64-bit). Tested with LLVM 23 on Windows.

## Status

v0.1: a small but real language. Not yet: enums/match, generics, slices,
fixed arrays, function pointers, multi-file modules, string concatenation.
The intended next steps are in the issue tracker of your heart.

MIT licensed.
