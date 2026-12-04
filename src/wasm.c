/* wasm32 entry points: the whole compiler as a freestanding module.
   JS: write source bytes at ky_input(), call ky_compile_wasm(len, backend); on success read
   ky_out_ptr()/ky_out_len(). On a compile error the module traps after filling ky_err_ptr()/ky_err_line(). */
#include "ky.h"

#define IN_MAX (1 << 20)
static char input[IN_MAX + 1];
static Buf out;

__attribute__((used)) void *memcpy(void *d, const void *s, size_t n) {
  char *dd = (char *)d; const char *ss = (const char *)s;
  while (n--) *dd++ = *ss++;
  return d;
}
__attribute__((used)) void *memmove(void *d, const void *s, size_t n) {
  char *dd = (char *)d; const char *ss = (const char *)s;
  if (dd < ss) { while (n--) *dd++ = *ss++; }
  else { dd += n; ss += n; while (n--) *--dd = *--ss; }
  return d;
}
__attribute__((used)) void *memset(void *d, int c, size_t n) {
  char *dd = (char *)d;
  while (n--) *dd++ = (char)c;
  return d;
}
__attribute__((used)) int memcmp(const void *a, const void *b, size_t n) {
  const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
  for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] - y[i];
  return 0;
}

__attribute__((export_name("ky_input"))) char *ky_input(void) { return input; }
__attribute__((export_name("ky_input_max"))) int ky_input_max(void) { return IN_MAX; }
__attribute__((export_name("ky_compile_wasm"))) int ky_compile_wasm(int len, int backend) {
  ky_reset();
  out.p = 0; out.n = out.cap = 0;
  input[len] = 0;
  ky_compile(input, (size_t)len, backend, &out);   /* traps on error */
  return 0;
}
__attribute__((export_name("ky_out_ptr"))) const char *ky_out_ptr(void) { return out.p; }
__attribute__((export_name("ky_out_len"))) int ky_out_len(void) { return (int)out.n; }
__attribute__((export_name("ky_err_ptr"))) const char *ky_err_ptr(void) { return ky_errbuf; }
__attribute__((export_name("ky_err_line"))) int ky_err_line(void) { return ky_errline; }
