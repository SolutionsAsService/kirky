/* kirky command line driver (native only) */
#include "ky.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char HOST[] = {
#embed "wasm_host.mjs"
, 0 };

#ifdef _WIN32
#define EXE ".exe"
#define NULLDEV "NUL"
#define SEP "\\"
#else
#define EXE ""
#define NULLDEV "/dev/null"
#define SEP "/"
#endif

static const char *USAGE =
  "kirky " KY_VERSION " - brainrot systems language\n"
  "usage:\n"
  "  kirky build FILE.ky [-o OUT] [--target llvm|js|c|wasm] [-O0..3] [-l LIB]\n"
  "  kirky run   FILE.ky [--target llvm|js|c|wasm] [-O0..3] [-- ARGS]\n"
  "  kirky emit  FILE.ky [--target llvm|js|c|wasm] [-o OUT]     (print generated code)\n"
  "targets: llvm (native exe via clang, default), js (node/browser script), c (C99 via clang), wasm (wasm32 via clang, run with node)\n"
  "env: KIRKY_CLANG=path/to/clang, KIRKY_NODE=path/to/node\n";

static char *slurp(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
  char *p = (char *)malloc((size_t)sz + 1);
  *n = fread(p, 1, (size_t)sz, f); p[*n] = 0; fclose(f);
  return p;
}
static int spit_file(const char *path, const char *p, size_t n) {
  FILE *f = fopen(path, "wb");
  if (!f) return 0;
  fwrite(p, 1, n, f); fclose(f);
  return 1;
}
static const char *clang_path(void) {
  const char *e = getenv("KIRKY_CLANG");
  if (e && *e) return e;
  e = getenv("LLVM_HOME");
  if (e && *e) { static char b[1024]; snprintf(b, sizeof b, "%s%sbin%sclang%s", e, SEP, SEP, EXE); return b; }
  return "clang";
}
static int run_cmd(const char *cmd) {
#ifdef _WIN32
  char *w = (char *)malloc(strlen(cmd) + 4);
  sprintf(w, "\"%s\"", cmd);           /* cmd.exe quirk: wrap the whole line */
  int r = system(w); free(w); return r;
#else
  return system(cmd);
#endif
}
static int clang_ok(void) {
  char cmd[1200]; snprintf(cmd, sizeof cmd, "\"%s\" --version > " NULLDEV " 2>&1", clang_path());
  return run_cmd(cmd) == 0;
}
static const char *stem_of(const char *path) {
  static char b[1024]; strncpy(b, path, 1000); b[1000] = 0;
  char *dot = strrchr(b, '.'); char *sl = strrchr(b, '/'); char *bs = strrchr(b, '\\');
  if (dot && dot > sl && dot > bs) *dot = 0;
  return b;
}
static const char *tmp_dir(void) {
  const char *t = getenv("TEMP"); if (!t) t = getenv("TMPDIR"); if (!t) t = getenv("TMP"); if (!t) t = ".";
  return t;
}

int main(int argc, char **argv) {
  if (argc < 3 || ky_streq(argv[1], "--help") || ky_streq(argv[1], "-h")) {
    if (argc == 2 && ky_streq(argv[1], "--version")) { printf("kirky %s\n", KY_VERSION); return 0; }
    fputs(USAGE, argc < 2 ? stderr : stdout); return argc < 2 ? 2 : 0;
  }
  const char *cmd = argv[1], *file = 0, *out = 0, *opt = "2";
  int target = BE_LLVM, ai = 0; char libs[512] = ""; char runargs[1024] = "";
  for (int i = 2; i < argc; i++) {
    if (ky_streq(argv[i], "--")) { for (i++; i < argc; i++) { strcat(runargs, " \""); strcat(runargs, argv[i]); strcat(runargs, "\""); } break; }
    else if (ky_streq(argv[i], "-o") && i + 1 < argc) out = argv[++i];
    else if (ky_streq(argv[i], "--target") && i + 1 < argc) {
      const char *t = argv[++i];
      if (ky_streq(t, "llvm")) target = BE_LLVM; else if (ky_streq(t, "js")) target = BE_JS; else if (ky_streq(t, "c")) target = BE_C; else if (ky_streq(t, "wasm")) target = BE_WASM;
      else { fprintf(stderr, "kirky: unknown target `%s` (llvm, js, c, wasm)\n", t); return 2; }
    } else if (ky_streq(argv[i], "-l") && i + 1 < argc) { strcat(libs, " -l"); strcat(libs, argv[++i]); }
    else if (argv[i][0] == '-' && argv[i][1] == 'O') opt = argv[i] + 2;
    else if (!file) file = argv[i];
    else { fprintf(stderr, "kirky: unexpected argument `%s`\n", argv[i]); return 2; }
    ai++;
  }
  (void)ai;
  if (!file) { fputs(USAGE, stderr); return 2; }
  int is_build = ky_streq(cmd, "build"), is_run = ky_streq(cmd, "run"), is_emit = ky_streq(cmd, "emit");
  if (!is_build && !is_run && !is_emit) { fputs(USAGE, stderr); return 2; }

  size_t n; char *src = slurp(file, &n);
  if (!src) { fprintf(stderr, "kirky: can not read %s\n", file); return 1; }
  Buf code = {0};
  if (ky_compile(src, n, target, &code)) {
    if (ky_errline) fprintf(stderr, "%s:%d: ohio! %s\n", file, ky_errline, ky_errbuf);
    else fprintf(stderr, "%s: ohio! %s\n", file, ky_errbuf);
    return 1;
  }
  const char *ext = target == BE_LLVM || target == BE_WASM ? ".ll" : target == BE_JS ? ".js" : ".c";

  if (is_emit) {
    if (out) { if (!spit_file(out, code.p, code.n)) { fprintf(stderr, "kirky: can not write %s\n", out); return 1; } }
    else fwrite(code.p, 1, code.n, stdout);
    return 0;
  }
  char path[1200], exe[1200], cmdline[4096];
  if (target == BE_JS) {
    if (is_build) {
      if (!out) { snprintf(path, sizeof path, "%s.js", stem_of(file)); out = path; }
      if (!spit_file(out, code.p, code.n)) { fprintf(stderr, "kirky: can not write %s\n", out); return 1; }
      printf("kirky: built %s (run with node %s)\n", out, out);
      return 0;
    }
    snprintf(path, sizeof path, "%s%skirky-run-%d.js", tmp_dir(), SEP, (int)(size_t)n);
    spit_file(path, code.p, code.n);
    const char *node = getenv("KIRKY_NODE"); if (!node || !*node) node = "node";
    snprintf(cmdline, sizeof cmdline, "\"%s\" \"%s\"%s", node, path, runargs);
    int r = run_cmd(cmdline); remove(path);
    return r;
  }
  if (target == BE_WASM) {
    if (!clang_ok()) { fprintf(stderr, "kirky: clang not found. Put LLVM's bin on PATH or set KIRKY_CLANG=/path/to/clang\n"); return 1; }
    char ll[1200], wasm[1200], host[1200], base[1100];
    if (is_build) { if (!out) { snprintf(wasm, sizeof wasm, "%s.wasm", stem_of(file)); out = wasm; } snprintf(base, sizeof base, "%s", out); }
    else { snprintf(base, sizeof base, "%s%skirky-run-%d.wasm", tmp_dir(), SEP, (int)(size_t)n); out = base; }
    snprintf(ll, sizeof ll, "%s%skirky-%d.ll", tmp_dir(), SEP, (int)(size_t)n);
    if (!spit_file(ll, code.p, code.n)) { fprintf(stderr, "kirky: can not write %s\n", ll); return 1; }
    snprintf(cmdline, sizeof cmdline, "\"%s\" --target=wasm32 -O%s -nostdlib -fwrapv -Wno-override-module -Wl,--no-entry -Wl,--export=main -Wl,--export=__heap_base -Wl,--allow-undefined -Wl,--initial-memory=16777216 -Wl,-z,stack-size=1048576 \"%s\" -o \"%s\"", clang_path(), opt, ll, out);
    int r = run_cmd(cmdline); remove(ll);
    if (r != 0) { fprintf(stderr, "kirky: clang/wasm-ld rejected the generated IR (that is a kirky bug, or wasm-ld is missing)\n"); return 1; }
    snprintf(host, sizeof host, "%s", out); { char *d = strrchr(host, '.'); if (d) *d = 0; } strcat(host, ".mjs");
    if (!spit_file(host, HOST, sizeof HOST - 1)) { fprintf(stderr, "kirky: can not write %s\n", host); return 1; }
    if (is_build) { printf("kirky: built %s (run with node %s)\n", out, host); return 0; }
    const char *node = getenv("KIRKY_NODE"); if (!node || !*node) node = "node";
    snprintf(cmdline, sizeof cmdline, "\"%s\" \"%s\"%s", node, host, runargs);
    r = run_cmd(cmdline); remove(out); remove(host);
    return r;
  }
  if (!clang_ok()) { fprintf(stderr, "kirky: clang not found. Put LLVM's bin on PATH or set KIRKY_CLANG=/path/to/clang\n"); return 1; }
  if (is_build) {
    if (!out) { snprintf(exe, sizeof exe, "%s" EXE, stem_of(file)); out = exe; }
  } else { snprintf(exe, sizeof exe, "%s%skirky-run-%d" EXE, tmp_dir(), SEP, (int)(size_t)n); out = exe; }
  snprintf(path, sizeof path, "%s%skirky-%d%s", tmp_dir(), SEP, (int)(size_t)n, ext);
  if (!spit_file(path, code.p, code.n)) { fprintf(stderr, "kirky: can not write %s\n", path); return 1; }
  snprintf(cmdline, sizeof cmdline, "\"%s\" -O%s -Wno-override-module -fwrapv \"%s\" -o \"%s\"%s", clang_path(), opt, path, out, libs);
  int r = run_cmd(cmdline);
  remove(path);
  if (r != 0) { fprintf(stderr, "kirky: clang rejected the generated %s (that is a kirky bug)\n", target == BE_C ? "C" : "IR"); return 1; }
  if (is_build) { printf("kirky: built %s\n", out); return 0; }
  snprintf(cmdline, sizeof cmdline, "\"%s\"%s", out, runargs);
  r = run_cmd(cmdline); remove(out);
  return r;
}
