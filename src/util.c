#include "ky.h"
#ifndef KY_WASM
#include <stdlib.h>
#include <setjmp.h>
static jmp_buf ky_jmp;
#endif

/* ---------------------------------------------------------------- arena */
#ifdef KY_WASM
#define WASM_ARENA (48u << 20)
static char arena_mem[WASM_ARENA] __attribute__((aligned(16)));
static size_t arena_off;
void *ky_alloc(size_t n) {
  n = (n + 15) & ~(size_t)15;
  if (arena_off + n > WASM_ARENA) { ky_fail(0, "compiler ran out of memory"); }
  char *p = arena_mem + arena_off;
  arena_off += n;
  for (size_t i = 0; i < n; i++) p[i] = 0;
  return p;
}
void ky_reset(void) { arena_off = 0; }
#else
typedef struct Chunk { struct Chunk *next; size_t used, cap; } Chunk;
static Chunk *chunks;
void *ky_alloc(size_t n) {
  n = (n + 15) & ~(size_t)15;
  if (!chunks || chunks->used + n > chunks->cap) {
    size_t cap = n + sizeof(Chunk) > (1u << 20) ? n + sizeof(Chunk) : (1u << 20);
    Chunk *c = (Chunk *)calloc(1, cap);
    if (!c) { ky_fail(0, "out of memory"); }
    c->cap = cap; c->used = (sizeof(Chunk) + 15) & ~(size_t)15; c->next = chunks; chunks = c;
  }
  char *p = (char *)chunks + chunks->used;
  chunks->used += n;
  return p;
}
void ky_reset(void) {
  while (chunks) { Chunk *n = chunks->next; free(chunks); chunks = n; }
}
#endif

size_t ky_strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int ky_streq(const char *a, const char *b) {
  while (*a && *a == *b) { a++; b++; }
  return *a == *b;
}
int ky_memeq(const char *a, const char *b, size_t n) {
  for (size_t i = 0; i < n; i++) if (a[i] != b[i]) return 0;
  return 1;
}
void ky_memcpy_(void *d, const void *s, size_t n) {
  char *dd = (char *)d; const char *ss = (const char *)s;
  for (size_t i = 0; i < n; i++) dd[i] = ss[i];
}
int ky_printable(const char *s, int n) {
  for (int i = 0; i < n; i++) if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126) return 0;
  return 1;
}
char *ky_strndup(const char *s, size_t n) {
  char *p = (char *)ky_alloc(n + 1);
  ky_memcpy_(p, s, n);
  p[n] = 0;
  return p;
}

/* ---------------------------------------------------------------- buffers */
static void bgrow(Buf *b, size_t need) {
  if (b->n + need + 1 <= b->cap) return;
  size_t cap = b->cap ? b->cap : 4096;
  while (cap < b->n + need + 1) cap *= 2;
  char *p = (char *)ky_alloc(cap);
  if (b->p) ky_memcpy_(p, b->p, b->n);
  b->p = p; b->cap = cap;
}
void bputc(Buf *b, char c) { bgrow(b, 1); b->p[b->n++] = c; b->p[b->n] = 0; }
void bputn(Buf *b, const char *s, size_t n) {
  bgrow(b, n); ky_memcpy_(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0;
}
void bputs(Buf *b, const char *s) { bputn(b, s, ky_strlen(s)); }
void bputu(Buf *b, uint64_t v) {
  char t[24]; int i = 0;
  if (!v) t[i++] = '0';
  while (v) { t[i++] = (char)('0' + v % 10); v /= 10; }
  while (i) bputc(b, t[--i]);
}
void bputi(Buf *b, int64_t v) {
  if (v < 0) { bputc(b, '-'); bputu(b, (uint64_t)0 - (uint64_t)v); } else bputu(b, (uint64_t)v);
}
void bputhex64(Buf *b, uint64_t v) {
  bputs(b, "0x");
  for (int i = 15; i >= 0; i--) bputc(b, "0123456789ABCDEF"[(v >> (i * 4)) & 15]);
}
static void bvf(Buf *b, const char *f, va_list ap) {
  for (; *f; f++) {
    if (*f != '%') { bputc(b, *f); continue; }
    f++;
    switch (*f) {
      case 's': { const char *s = va_arg(ap, const char *); bputs(b, s ? s : "(null)"); break; }
      case 'd': bputi(b, va_arg(ap, int)); break;
      case 'l': bputi(b, va_arg(ap, int64_t)); break;
      case 'u': bputu(b, va_arg(ap, uint64_t)); break;
      case 'c': bputc(b, (char)va_arg(ap, int)); break;
      case '%': bputc(b, '%'); break;
      default: bputc(b, '%'); bputc(b, *f); break;
    }
  }
}
void bf(Buf *b, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); bvf(b, fmt, ap); va_end(ap);
}

/* ---------------------------------------------------------------- numbers */
double ky_parse_double(const char *s, size_t n) {
  uint64_t m = 0; int digits = 0, e10 = 0, seen_dot = 0, i = 0;
  for (; i < (int)n; i++) {
    char c = s[i];
    if (c >= '0' && c <= '9') {
      if (digits < 19) { m = m * 10 + (uint64_t)(c - '0'); if (m) digits++; if (seen_dot) e10--; }
      else if (!seen_dot) e10++;
    } else if (c == '.') seen_dot = 1;
    else break;
  }
  if (i < (int)n && (s[i] == 'e' || s[i] == 'E')) {
    int sg = 1, ex = 0; i++;
    if (i < (int)n && (s[i] == '+' || s[i] == '-')) { sg = s[i] == '-' ? -1 : 1; i++; }
    for (; i < (int)n; i++) ex = ex * 10 + (s[i] - '0');
    e10 += sg * ex;
  }
  double r = (double)m;
  while (e10 > 0) { int k = e10 > 22 ? 22 : e10; double p = 1; for (int j = 0; j < k; j++) p *= 10; r *= p; e10 -= k; }
  while (e10 < 0) { int k = -e10 > 22 ? 22 : -e10; double p = 1; for (int j = 0; j < k; j++) p *= 10; r /= p; e10 += k; }
  return r;
}
uint64_t ky_double_bits(double d) { union { double d; uint64_t u; } x; x.d = d; return x.u; }
double ky_float_round(double d) { return (double)(float)d; }

/* ---------------------------------------------------------------- errors */
char ky_errbuf[512];
int ky_errline;

void ky_fail(int line, const char *fmt, ...) {
  Buf b = {0};
  /* format into a small stack-ish buffer through Buf (arena) */
  va_list ap; va_start(ap, fmt);
  bvf(&b, fmt, ap);
  va_end(ap);
  size_t n = b.n < sizeof(ky_errbuf) - 1 ? b.n : sizeof(ky_errbuf) - 1;
  ky_memcpy_(ky_errbuf, b.p, n);
  ky_errbuf[n] = 0;
  ky_errline = line;
#ifdef KY_WASM
  __builtin_trap();
#else
  longjmp(ky_jmp, 1);
#endif
}

int ky_for_wasm;
int ky_compile(const char *src, size_t n, int backend, Buf *out) {
#ifndef KY_WASM
  if (setjmp(ky_jmp)) return 1;
#endif
  ky_for_wasm = backend == BE_WASM;
  Program *p = ky_parse(src, n);
  ky_sema(p);
  if (backend == BE_JS) gen_js(p, out);
  else if (backend == BE_C) gen_c(p, out);
  else gen_llvm(p, out);
  return 0;
}
