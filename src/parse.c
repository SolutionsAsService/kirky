#include "ky.h"

/* ---------------------------------------------------------------- types */
static Type mk_ty_[16];
static Type *newty(TyKind k, int bits, int sign) {
  Type *t = (Type *)ky_alloc(sizeof(Type)); t->k = k; t->bits = bits; t->sign = sign; return t;
}
Type *T_void, *T_bool, *T_u8, *T_i16, *T_i32, *T_i64, *T_u32, *T_u64, *T_f64, *T_f32, *T_yap;
StructDecl *SD_yap;

Type *ptr_to(Type *e) { Type *t = newty(TY_PTR, 0, 0); t->elem = e; return t; }
int ty_eq(Type *a, Type *b) {
  if (a == b) return 1;
  if (a->k != b->k) return 0;
  switch (a->k) {
    case TY_INT: return a->bits == b->bits && a->sign == b->sign;
    case TY_FLOAT: return a->bits == b->bits;
    case TY_PTR: return ty_eq(a->elem, b->elem);
    case TY_STRUCT: return a->sd == b->sd;
    default: return 1;
  }
}
const char *ty_name(Type *t) {
  switch (t->k) {
    case TY_VOID: return "nothin"; case TY_BOOL: return "vibe";
    case TY_INT:
      if (t->bits == 8) return "npc";
      if (t->bits == 16) return "mid";
      if (t->bits == 32) return t->sign ? "rizz" : "sigma";
      return t->sign ? "gyatt" : "skibidi";
    case TY_FLOAT: return t->bits == 64 ? "aura" : "lowaura";
    case TY_PTR: { Buf b = {0}; bputc(&b, '*'); bputs(&b, ty_name(t->elem)); return b.p; }
    default: return t->sd->name;
  }
}

static void init_types(void) {
  (void)mk_ty_;
  T_void = newty(TY_VOID, 0, 0); T_bool = newty(TY_BOOL, 1, 0);
  T_u8 = newty(TY_INT, 8, 0); T_i16 = newty(TY_INT, 16, 1); T_i32 = newty(TY_INT, 32, 1);
  T_i64 = newty(TY_INT, 64, 1); T_u32 = newty(TY_INT, 32, 0); T_u64 = newty(TY_INT, 64, 0);
  T_f64 = newty(TY_FLOAT, 64, 1); T_f32 = newty(TY_FLOAT, 32, 1);
  SD_yap = (StructDecl *)ky_alloc(sizeof(StructDecl));
  SD_yap->name = "yap"; SD_yap->nf = 2;
  SD_yap->fname = (const char **)ky_alloc(sizeof(char *) * 2);
  SD_yap->ftype = (Type **)ky_alloc(sizeof(Type *) * 2);
  SD_yap->fname[0] = "ptr"; SD_yap->ftype[0] = ptr_to(T_u8);
  SD_yap->fname[1] = "len"; SD_yap->ftype[1] = T_i64;
  T_yap = newty(TY_STRUCT, 0, 0); T_yap->sd = SD_yap;
}

static const char *RESERVED[] = {
  "yo", "chat", "touch", "grass", "fanum", "tax", "cook", "drip", "bussin", "lowkey", "highkey",
  "sus", "nah", "ong", "grind", "mog", "in", "locked", "yeet", "ghost", "ratio", "later", "glowup",
  "nocap", "cap", "nada", "yap", "mutter", "spit", "rent", "evict", "chonk", "ohio", "ngl", "rant",
  "tldr", "npc", "mid", "rizz", "gyatt", "sigma", "skibidi", "aura", "lowaura", "vibe", "nothin", 0
};
static int reserved(const char *s) { for (int i = 0; RESERVED[i]; i++) if (ky_streq(s, RESERVED[i])) return 1; return 0; }

/* ---------------------------------------------------------------- struct table */
typedef struct SDList { StructDecl *sd; struct SDList *next; } SDList;
static SDList *sdl;
static StructDecl *find_sd(const char *name, int create) {
  for (SDList *l = sdl; l; l = l->next) if (ky_streq(l->sd->name, name)) return l->sd;
  if (!create) return 0;
  StructDecl *sd = (StructDecl *)ky_alloc(sizeof(StructDecl));
  sd->name = name; sd->nf = -1;
  SDList *l = (SDList *)ky_alloc(sizeof(SDList)); l->sd = sd; l->next = sdl; sdl = l;
  return sd;
}

/* ---------------------------------------------------------------- parser state */
static Token *T; static int P, NT;

typedef struct { Node **p; int n, cap; } NV;
static void nv_push(NV *v, Node *x) {
  if (v->n == v->cap) {
    int cap = v->cap ? v->cap * 2 : 8;
    Node **np = (Node **)ky_alloc(sizeof(Node *) * (size_t)cap);
    if (v->p) ky_memcpy_(np, v->p, sizeof(Node *) * (size_t)v->n);
    v->p = np; v->cap = cap;
  }
  v->p[v->n++] = x;
}
static Node *mk(int kind, int line) { Node *n = (Node *)ky_alloc(sizeof(Node)); n->kind = kind; n->line = line; return n; }

static Token *peek(int k) { int i = P + k; return &T[i < NT ? i : NT - 1]; }
static Token *next(void) { Token *t = &T[P]; if (P < NT - 1) P++; return t; }
static int is_id(const char *w, int k) { Token *t = peek(k); return t->kind == T_ID && ky_streq(t->s, w); }
static int is_op(int op, int k) { Token *t = peek(k); return t->kind == T_OP && t->op == op; }
static int eat_id(const char *w) { if (is_id(w, 0)) { next(); return 1; } return 0; }
static int eat_op(int op) { if (is_op(op, 0)) { next(); return 1; } return 0; }

static const char *got_desc(Token *t) {
  if (t->kind == T_NL) return "end of line";
  if (t->kind == T_EOF) return "end of file";
  if (t->kind == T_ID) { Buf b = {0}; bf(&b, "`%s`", t->s); return b.p; }
  if (t->kind == T_STR) return "a string";
  if (t->kind == T_INT || t->kind == T_FLOAT || t->kind == T_CHAR) return "a number";
  return "punctuation";
}
static void fail(const char *msg) { ky_fail(peek(0)->line, "%s, but got %s", msg, got_desc(peek(0))); }
static void expect_id(const char *w, const char *why) {
  if (!eat_id(w)) { Buf b = {0}; bf(&b, "expected `%s`%s", w, why); fail(b.p); }
}
static const char *opname(int op) {
  switch (op) {
    case P_LP: return "("; case P_RP: return ")"; case P_RK: return "]"; case P_RB: return "}";
    case P_COLON: return ":"; case P_ASSIGN: return "="; case P_DOTDOT: return ".."; default: return "punctuation";
  }
}
static void expect_op(int op) { if (!eat_op(op)) { Buf b = {0}; bf(&b, "expected `%s`", opname(op)); fail(b.p); } }
static void skip_nl(void) { while (peek(0)->kind == T_NL) next(); }
static void end_stmt(void) {
  if (peek(0)->kind == T_NL) skip_nl();
  else if (peek(0)->kind != T_EOF) fail("statement should end the line");
}
static const char *ident(const char *what) {
  Token *t = peek(0);
  if (t->kind != T_ID) { Buf b = {0}; bf(&b, "expected %s", what); fail(b.p); }
  if (reserved(t->s)) ky_fail(t->line, "`%s` is a reserved kirky word, pick another name", t->s);
  next();
  return t->s;
}

static Type *parse_type(void) {
  Token *t = peek(0);
  if (eat_op(P_STAR)) return ptr_to(parse_type());
  if (t->kind != T_ID) fail("expected a type");
  next();
  const char *s = t->s;
  if (ky_streq(s, "npc")) return T_u8;
  if (ky_streq(s, "mid")) return T_i16;
  if (ky_streq(s, "rizz")) return T_i32;
  if (ky_streq(s, "gyatt")) return T_i64;
  if (ky_streq(s, "sigma")) return T_u32;
  if (ky_streq(s, "skibidi")) return T_u64;
  if (ky_streq(s, "aura")) return T_f64;
  if (ky_streq(s, "lowaura")) return T_f32;
  if (ky_streq(s, "vibe")) return T_bool;
  if (ky_streq(s, "nothin")) return T_void;
  if (ky_streq(s, "yap")) return T_yap;
  if (reserved(s)) ky_fail(t->line, "`%s` is not a type", s);
  Type *ty = newty(TY_STRUCT, 0, 0);
  ty->sd = find_sd(s, 1);
  return ty;
}

/* ---------------------------------------------------------------- expressions */
static Node *parse_expr(void);
static Node *parse_bin(int minp);

static int prec(int op) {
  switch (op) {
    case P_OROR: return 1; case P_ANDAND: return 2; case P_EQ: case P_NE: return 3;
    case P_LT: case P_GT: case P_LE: case P_GE: return 4; case P_PIPE: return 5; case P_CARET: return 6;
    case P_AMP: return 7; case P_SHL: case P_SHR: return 8; case P_PLUS: case P_MINUS: return 9;
    case P_STAR: case P_SLASH: case P_PCT: return 10;
  }
  return 0;
}

static int builtin_id(const char *s) {
  if (ky_streq(s, "yap")) return B_YAP;
  if (ky_streq(s, "mutter")) return B_MUTTER;
  if (ky_streq(s, "spit")) return B_SPIT;
  if (ky_streq(s, "rent")) return B_RENT;
  if (ky_streq(s, "evict")) return B_EVICT;
  if (ky_streq(s, "chonk")) return B_CHONK;
  if (ky_streq(s, "ohio")) return B_OHIO;
  return 0;
}

static Node *parse_primary(void) {
  int start = P;
  Token *t = next();
  int ln = t->line;
  Node *n;
  if (t->kind == T_INT) { n = mk(N_INT, ln); n->u = t->u; return n; }
  if (t->kind == T_FLOAT) { n = mk(N_FLOAT, ln); n->f = t->f; n->name = t->s; n->len = t->len; return n; }
  if (t->kind == T_STR) { n = mk(N_STR, ln); n->name = t->s; n->len = t->len; return n; }
  if (t->kind == T_CHAR) { n = mk(N_INT, ln); n->u = t->u; n->flag = 1; /* char literal: npc */ return n; }
  if (t->kind == T_OP && t->op == P_LP) {
    skip_nl();
    n = parse_expr();
    skip_nl();
    expect_op(P_RP);
    return n;
  }
  if (t->kind == T_ID) {
    const char *v = t->s;
    if (ky_streq(v, "nocap") || ky_streq(v, "cap")) { n = mk(N_BOOL, ln); n->u = ky_streq(v, "nocap"); return n; }
    if (ky_streq(v, "nada")) return mk(N_NADA, ln);
    if (is_op(P_LP, 0)) {
      next();
      int b = builtin_id(v);
      n = mk(b ? N_BUILTIN : N_CALL, ln); n->name = v; n->idx = b;
      NV args = {0};
      int type_first = b == B_RENT || b == B_CHONK;
      skip_nl();
      while (!is_op(P_RP, 0)) {
        if (type_first && args.n == 0) { Node *ta = mk(N_TYPEARG, peek(0)->line); ta->ty = parse_type(); nv_push(&args, ta); }
        else nv_push(&args, parse_expr());
        skip_nl();
        if (!eat_op(P_COMMA)) break;
        skip_nl();
      }
      expect_op(P_RP);
      n->list = args.p; n->n = args.n;
      return n;
    }
    if (is_op(P_LB, 0) && !reserved(v)) {
      next();
      n = mk(N_STRUCTLIT, ln); n->name = v;
      NV vals = {0}; const char **names = 0; int cnt = 0, cap = 0;
      skip_nl();
      while (!is_op(P_RB, 0)) {
        const char *f = ident("a field name");
        expect_op(P_COLON);
        if (cnt == cap) {
          int nc = cap ? cap * 2 : 8;
          const char **nn = (const char **)ky_alloc(sizeof(char *) * (size_t)nc);
          if (names) ky_memcpy_(nn, names, sizeof(char *) * (size_t)cnt);
          names = nn; cap = nc;
        }
        names[cnt++] = f;
        Node *e = parse_expr(); nv_push(&vals, e);
        skip_nl();
        if (!eat_op(P_COMMA)) break;
        skip_nl();
      }
      expect_op(P_RB);
      n->list = vals.p; n->n = vals.n; n->names = names;
      return n;
    }
    if (reserved(v)) ky_fail(ln, "`%s` can not be used as a value here", v);
    n = mk(N_NAME, ln); n->name = v;
    return n;
  }
  P = start;
  fail("expected an expression");
  return 0;
}

static Node *parse_postfix(void) {
  Node *e = parse_primary();
  for (;;) {
    int ln = peek(0)->line;
    if (eat_op(P_LK)) {
      Node *i = parse_expr(); expect_op(P_RK);
      Node *n = mk(N_INDEX, ln); n->a = e; n->b = i; e = n;
    } else if (eat_op(P_DOT)) {
      Token *t = peek(0);
      if (t->kind != T_ID) fail("expected a field name");
      next();
      Node *n = mk(N_FIELD, ln); n->a = e; n->name = t->s; e = n;
    } else if (eat_id("glowup")) {
      Node *n = mk(N_CAST, ln); n->a = e; n->ty = parse_type(); e = n;
    } else return e;
  }
}

static Node *parse_unary(void) {
  Token *t = peek(0);
  if (t->kind == T_OP && (t->op == P_MINUS || t->op == P_BANG || t->op == P_TILDE || t->op == P_STAR || t->op == P_AMP)) {
    next();
    Node *n = mk(N_UNARY, t->line); n->op = t->op; n->a = parse_unary();
    return n;
  }
  return parse_postfix();
}

static Node *parse_bin(int minp) {
  Node *left = parse_unary();
  for (;;) {
    Token *t = peek(0);
    int p = t->kind == T_OP ? prec(t->op) : 0;
    if (p && p >= minp) {
      next(); skip_nl();
      Node *right = parse_bin(p + 1);
      Node *n = mk(N_BINARY, t->line); n->op = t->op; n->a = left; n->b = right;
      left = n;
    } else return left;
  }
}
static Node *parse_expr(void) { return parse_bin(1); }

/* ---------------------------------------------------------------- statements */
static Node *parse_stmt(void);

static Node *parse_block(void) {
  Node *blk = mk(N_BLOCK, peek(0)->line);
  NV v = {0};
  for (;;) {
    skip_nl();
    Token *t = peek(0);
    if (t->kind == T_EOF) ky_fail(t->line, "block never closed, missing `ong`");
    if (t->kind == T_ID && (ky_streq(t->s, "ong") || ky_streq(t->s, "nah"))) break;
    nv_push(&v, parse_stmt());
  }
  blk->list = v.p; blk->n = v.n;
  return blk;
}

static Node *parse_if_chain(int ln) {
  Node *n = mk(N_IF, ln); NV arms = {0};
  Node *cond = parse_expr(); end_stmt();
  Node *arm = mk(N_ARM, ln); arm->a = cond; arm->b = parse_block(); nv_push(&arms, arm);
  while (is_id("nah", 0)) {
    next();
    if (eat_id("sus")) {
      Node *c = parse_expr(); end_stmt();
      Node *a2 = mk(N_ARM, ln); a2->a = c; a2->b = parse_block(); nv_push(&arms, a2);
    } else { end_stmt(); n->c = parse_block(); break; }
  }
  n->list = arms.p; n->n = arms.n;
  return n;
}

static int assign_binop(int op) {
  switch (op) {
    case P_PLUSEQ: return P_PLUS; case P_MINUSEQ: return P_MINUS; case P_STAREQ: return P_STAR;
    case P_SLASHEQ: return P_SLASH; case P_PCTEQ: return P_PCT; case P_AMPEQ: return P_AMP;
    case P_PIPEEQ: return P_PIPE; case P_CARETEQ: return P_CARET;
  }
  return 0;
}

static Node *parse_stmt(void) {
  Token *t = peek(0); int ln = t->line;
  if (t->kind == T_ID) {
    const char *w = t->s;
    if (ky_streq(w, "lowkey") || ky_streq(w, "highkey")) {
      next();
      Var *v = (Var *)ky_alloc(sizeof(Var));
      v->name = ident("a variable name"); v->mut = ky_streq(w, "highkey");
      Node *n = mk(N_LET, ln); n->var = v;
      if (eat_op(P_COLON)) n->ty = parse_type();
      if (eat_op(P_ASSIGN)) n->a = parse_expr();
      if (!n->ty && !n->a) ky_fail(ln, "need a type or a value for this variable");
      end_stmt();
      return n;
    }
    if (ky_streq(w, "sus")) {
      next();
      Node *n = parse_if_chain(ln);
      expect_id("ong", " to close the sus"); end_stmt();
      return n;
    }
    if (ky_streq(w, "grind")) {
      next();
      Node *n = mk(N_WHILE, ln); n->a = parse_expr(); end_stmt();
      n->b = parse_block(); expect_id("ong", " to close the grind"); end_stmt();
      return n;
    }
    if (ky_streq(w, "mog")) {
      next();
      Node *n = mk(N_FOR, ln);
      Var *v = (Var *)ky_alloc(sizeof(Var)); v->name = ident("a loop variable"); v->kind = 3; n->var = v;
      expect_id("in", "");
      n->a = parse_bin(5);
      if (eat_op(P_DOTDOTEQ)) n->flag = 1; else expect_op(P_DOTDOT);
      n->b = parse_bin(5);
      end_stmt();
      n->c = parse_block(); expect_id("ong", " to close the mog"); end_stmt();
      return n;
    }
    if (ky_streq(w, "locked") && is_id("in", 1)) {
      next(); next(); end_stmt();
      Node *n = mk(N_LOOP, ln); n->b = parse_block();
      expect_id("ong", " to close the locked in"); end_stmt();
      return n;
    }
    if (ky_streq(w, "yeet")) {
      next();
      Node *n = mk(N_RET, ln);
      if (peek(0)->kind != T_NL && peek(0)->kind != T_EOF) n->a = parse_expr();
      end_stmt();
      return n;
    }
    if (ky_streq(w, "ghost")) { next(); end_stmt(); return mk(N_BREAK, ln); }
    if (ky_streq(w, "ratio")) { next(); end_stmt(); return mk(N_CONTINUE, ln); }
    if (ky_streq(w, "later")) {
      next();
      Node *e = parse_expr();
      if (e->kind != N_CALL && e->kind != N_BUILTIN) ky_fail(ln, "`later` needs a function call, like `later evict(p)`");
      end_stmt();
      Node *n = mk(N_DEFER, ln); n->a = e;
      return n;
    }
  }
  Node *e = parse_expr();
  Token *o = peek(0);
  if (o->kind == T_OP && (o->op == P_ASSIGN || assign_binop(o->op))) {
    next(); skip_nl();
    Node *v = parse_expr();
    end_stmt();
    Node *n = mk(N_ASSIGN, ln); n->a = e;
    if (o->op == P_ASSIGN) n->b = v;
    else { Node *b = mk(N_BINARY, ln); b->op = assign_binop(o->op); b->a = e; b->b = v; n->b = b; }
    return n;
  }
  end_stmt();
  Node *n = mk(N_EXPR, ln); n->a = e;
  return n;
}

/* ---------------------------------------------------------------- items */
typedef struct { Var **p; int n, cap; } VV;
static void vv_push(VV *v, Var *x) {
  if (v->n == v->cap) {
    int cap = v->cap ? v->cap * 2 : 8;
    Var **np = (Var **)ky_alloc(sizeof(Var *) * (size_t)cap);
    if (v->p) ky_memcpy_(np, v->p, sizeof(Var *) * (size_t)v->n);
    v->p = np; v->cap = cap;
  }
  v->p[v->n++] = x;
}

static void parse_params(Func *f, int allow_variadic) {
  expect_op(P_LP);
  VV ps = {0};
  while (!is_op(P_RP, 0)) {
    if (allow_variadic && eat_op(P_ELLIPSIS)) { f->variadic = 1; break; }
    Var *v = (Var *)ky_alloc(sizeof(Var)); v->kind = 1; v->mut = 1;
    v->name = ident("a parameter name");
    expect_op(P_COLON);
    v->ty = parse_type();
    vv_push(&ps, v);
    if (!eat_op(P_COMMA)) break;
  }
  expect_op(P_RP);
  f->ret = T_void;
  if (eat_op(P_ARROW)) f->ret = parse_type();
  f->params = ps.p; f->np = ps.n;
}

Program *ky_parse(const char *src, size_t n) {
  sdl = 0;
  init_types();
  T = ky_lex(src, n, &NT); P = 0;
  Program *prog = (Program *)ky_alloc(sizeof(Program));
  StructDecl **sds = 0; int nsd = 0, csd = 0;
  Func **fs = 0; int nf = 0, cf = 0;
  Var **cs = 0; int nc = 0, cc = 0;
#define GROW(arr, cnt, cap, T_) do { if (cnt == cap) { int nc_ = cap ? cap * 2 : 8; T_ *na = (T_ *)ky_alloc(sizeof(T_) * (size_t)nc_); if (arr) ky_memcpy_(na, arr, sizeof(T_) * (size_t)cnt); arr = na; cap = nc_; } } while (0)

  skip_nl();
  if (!(is_id("yo", 0) && is_id("chat", 1))) ky_fail(peek(0)->line, "every kirky file starts with `yo chat`, chat");
  next(); next(); end_stmt();
  for (;;) {
    skip_nl();
    Token *t = peek(0); int ln = t->line;
    if (is_id("touch", 0) && is_id("grass", 1)) { next(); next(); break; }
    if (t->kind == T_EOF) ky_fail(ln, "file never ends with `touch grass`, go outside");
    if (eat_id("fanum")) {
      expect_id("tax", " (fanum tax = import a C function)");
      Func *f = (Func *)ky_alloc(sizeof(Func)); f->line = ln; f->is_extern = 1;
      f->name = ident("an extern function name");
      parse_params(f, 1); end_stmt();
      GROW(fs, nf, cf, Func *); fs[nf++] = f;
    } else if (eat_id("cook")) {
      Func *f = (Func *)ky_alloc(sizeof(Func)); f->line = ln;
      f->name = ident("a function name");
      parse_params(f, 0); end_stmt();
      f->body = parse_block();
      expect_id("ong", " to close the cook"); end_stmt();
      GROW(fs, nf, cf, Func *); fs[nf++] = f;
    } else if (eat_id("drip")) {
      const char *name = ident("a struct name"); end_stmt();
      StructDecl *sd = find_sd(name, 1);
      if (sd->nf >= 0 || sd == SD_yap) ky_fail(ln, "struct `%s` already exists", name);
      const char **fn_ = 0; Type **ft = 0; int k = 0, kc = 0;
      for (;;) {
        skip_nl();
        if (eat_id("ong")) break;
        const char *f = ident("a field name");
        expect_op(P_COLON);
        Type *ty = parse_type();
        if (k == kc) {
          int nk = kc ? kc * 2 : 8;
          const char **a = (const char **)ky_alloc(sizeof(char *) * (size_t)nk);
          Type **b = (Type **)ky_alloc(sizeof(Type *) * (size_t)nk);
          if (fn_) { ky_memcpy_(a, fn_, sizeof(char *) * (size_t)k); ky_memcpy_(b, ft, sizeof(Type *) * (size_t)k); }
          fn_ = a; ft = b; kc = nk;
        }
        for (int q = 0; q < k; q++) if (ky_streq(fn_[q], f)) ky_fail(ln, "field `%s` twice in `%s`", f, name);
        fn_[k] = f; ft[k] = ty; k++;
        end_stmt();
      }
      end_stmt();
      sd->line = ln; sd->nf = k; sd->fname = fn_; sd->ftype = ft;
      GROW(sds, nsd, csd, StructDecl *); sds[nsd++] = sd;
    } else if (eat_id("bussin")) {
      Var *v = (Var *)ky_alloc(sizeof(Var)); v->kind = 2;
      v->name = ident("a constant name");
      expect_op(P_COLON); v->ty = parse_type(); expect_op(P_ASSIGN);
      v->cinit = parse_expr(); end_stmt();
      v->cinit->line = ln;
      GROW(cs, nc, cc, Var *); cs[nc++] = v;
    } else {
      fail("expected `cook`, `drip`, `bussin`, `fanum tax` or `touch grass`");
    }
  }
  skip_nl();
  if (peek(0)->kind != T_EOF) fail("nothing may come after `touch grass`");
  prog->structs = sds; prog->nstructs = nsd; prog->funcs = fs; prog->nfuncs = nf;
  prog->consts = cs; prog->nconsts = nc;
  return prog;
}
