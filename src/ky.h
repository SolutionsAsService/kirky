/* kirky compiler core: shared declarations. Core code uses no libc beyond
   stdint/stddef/stdarg so it also builds for wasm32 freestanding. */
#ifndef KY_H
#define KY_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

#define KY_VERSION "0.2.0"

/* ---------------------------------------------------------------- util */
typedef struct Buf { char *p; size_t n, cap; } Buf;

void *ky_alloc(size_t n);                 /* zeroed arena memory */
void ky_reset(void);                      /* drop everything */
size_t ky_strlen(const char *s);
int ky_streq(const char *a, const char *b);
int ky_memeq(const char *a, const char *b, size_t n);
void ky_memcpy_(void *d, const void *s, size_t n);
char *ky_strndup(const char *s, size_t n);
int ky_printable(const char *s, int n);   /* all bytes 32..126 */

void bputc(Buf *b, char c);
void bputn(Buf *b, const char *s, size_t n);
void bputs(Buf *b, const char *s);
void bputi(Buf *b, int64_t v);
void bputu(Buf *b, uint64_t v);
void bputhex64(Buf *b, uint64_t v);
/* tiny formatter: %s %d %l(int64) %u(uint64) %c %% */
void bf(Buf *b, const char *fmt, ...);

double ky_parse_double(const char *s, size_t n);
uint64_t ky_double_bits(double d);
double ky_float_round(double d);          /* round to f32 and back */

void ky_fail(int line, const char *fmt, ...) __attribute__((noreturn));
extern char ky_errbuf[512];
extern int ky_errline;

/* ---------------------------------------------------------------- lexer */
enum { T_EOF, T_NL, T_ID, T_INT, T_FLOAT, T_STR, T_CHAR, T_OP };
enum {
  P_NONE, P_PLUS, P_MINUS, P_STAR, P_SLASH, P_PCT, P_AMP, P_PIPE, P_CARET, P_TILDE,
  P_BANG, P_LT, P_GT, P_ASSIGN, P_LP, P_RP, P_LB, P_RB, P_LK, P_RK, P_COMMA, P_COLON,
  P_DOT, P_DOTDOT, P_DOTDOTEQ, P_ELLIPSIS, P_EQ, P_NE, P_LE, P_GE, P_ANDAND, P_OROR,
  P_SHL, P_SHR, P_ARROW,
  P_PLUSEQ, P_MINUSEQ, P_STAREQ, P_SLASHEQ, P_PCTEQ, P_AMPEQ, P_PIPEEQ, P_CARETEQ
};
typedef struct Token {
  int kind, op, line;
  const char *s; int len;        /* identifier text / string bytes / number lexeme */
  uint64_t u; double f;
} Token;
Token *ky_lex(const char *src, size_t n, int *ntok);

/* ---------------------------------------------------------------- types */
typedef enum { TY_VOID, TY_BOOL, TY_INT, TY_FLOAT, TY_PTR, TY_STRUCT } TyKind;
typedef struct StructDecl StructDecl;
typedef struct Type { TyKind k; int bits, sign; struct Type *elem; StructDecl *sd; } Type;
struct StructDecl { const char *name; int line, nf; const char **fname; Type **ftype; };

extern Type *T_void, *T_bool, *T_u8, *T_i16, *T_i32, *T_i64, *T_u32, *T_u64, *T_f64, *T_f32, *T_yap;
Type *ptr_to(Type *e);
int ty_eq(Type *a, Type *b);
const char *ty_name(Type *t);          /* for messages */
extern StructDecl *SD_yap;

/* ---------------------------------------------------------------- AST */
typedef struct Node Node;
typedef struct Var Var;
typedef struct Func Func;

enum {
  /* expressions */
  N_INT, N_FLOAT, N_STR, N_BOOL, N_NADA, N_NAME, N_UNARY, N_BINARY, N_CALL, N_BUILTIN,
  N_INDEX, N_FIELD, N_CAST, N_STRUCTLIT, N_TYPEARG,
  /* statements */
  N_BLOCK, N_LET, N_ASSIGN, N_IF, N_ARM, N_WHILE, N_LOOP, N_FOR, N_BREAK, N_CONTINUE,
  N_RET, N_DEFER, N_EXPR
};
enum { B_YAP = 1, B_MUTTER, B_SPIT, B_RENT, B_EVICT, B_CHONK, B_OHIO };

struct Node {
  int kind, line, op;
  Type *ty;                  /* expression type (after sema); declared type for LET/CAST */
  Node *a, *b, *c;
  Node **list; int n;
  int *ix;                   /* struct literal field indexes */
  const char **names;        /* struct literal field names */
  const char *name; int len; /* identifier, string bytes, float lexeme */
  uint64_t u; double f;
  Var *var; Func *fn; StructDecl *sd;
  int idx, flag, ndefer;
};

struct Var {
  const char *name; Type *ty; int mut, id, kind; /* kind: 0 local 1 param 2 global const 3 loop var */
  int addr;                  /* address taken (&x) */
  Node *cinit;               /* global const literal */
};

struct Func {
  const char *name; int line, np, variadic, is_extern, is_main, main_void;
  Var **params; Type *ret; Node *body;
  Node **defers; int ndefers;
};

typedef struct Program {
  StructDecl **structs; int nstructs;
  Func **funcs; int nfuncs;
  Var **consts; int nconsts;
} Program;

Program *ky_parse(const char *src, size_t n);   /* syntax only */
void ky_sema(Program *p);                       /* type check + annotate */

/* ---------------------------------------------------------------- backends */
enum { BE_LLVM = 0, BE_JS = 1, BE_C = 2, BE_WASM = 3 };
void gen_llvm(Program *p, Buf *out);
void gen_js(Program *p, Buf *out);
void gen_c(Program *p, Buf *out);

/* compile source with the given backend. Returns 0 on success (output in *out)
   or nonzero with ky_errbuf/ky_errline set. */
int ky_compile(const char *src, size_t n, int backend, Buf *out);

/* struct layout (target dependent pointer size) */
void ty_layout(Type *t, int ptrsize, int *size, int *align);
int field_offset(StructDecl *sd, int idx, int ptrsize);

#endif
