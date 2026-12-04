/* kirky -> JavaScript backend.
   Scalars are JS numbers (i64/u64 are BigInt). Pointers are byte offsets into one linear
   memory (like wasm), structs live in memory and are passed around by address. */
#include "ky.h"

extern int ky_nvars;
static const char PRELUDE[] = {
#embed "prelude.js"
, 0 };

#define PS 4

/* ---------------------------------------------------------------- layout */
void ty_layout(Type *t, int ps, int *size, int *align) {
  switch (t->k) {
    case TY_INT: *size = *align = t->bits / 8; return;
    case TY_FLOAT: *size = *align = t->bits / 8; return;
    case TY_BOOL: *size = *align = 1; return;
    case TY_PTR: *size = *align = ps; return;
    case TY_STRUCT: {
      int off = 0, ma = 1;
      for (int i = 0; i < t->sd->nf; i++) {
        int s, a; ty_layout(t->sd->ftype[i], ps, &s, &a);
        off = (off + a - 1) / a * a; off += s; if (a > ma) ma = a;
      }
      off = (off + ma - 1) / ma * ma;
      *size = off ? off : 1; *align = ma; return;
    }
    default: *size = 0; *align = 1;
  }
}
int field_offset(StructDecl *sd, int idx, int ps) {
  int off = 0;
  for (int i = 0; i <= idx; i++) {
    int s, a; ty_layout(sd->ftype[i], ps, &s, &a);
    off = (off + a - 1) / a * a;
    if (i == idx) return off;
    off += s;
  }
  return off;
}
static int sz_of(Type *t) { int s, a; ty_layout(t, PS, &s, &a); return s; }

/* ---------------------------------------------------------------- state */
static Program *PR;
static Func *CF;
static Buf out_data;
static int data_off, fsize;
static int *voff; static char **vname;
static int depth;
typedef struct { const char *p; int len, addr, yaddr; } StrEnt;
static StrEnt strs[4096]; static int nstr;

static char *fm(const char *fmt, ...) {
  Buf b = {0};
  va_list ap; va_start(ap, fmt);
  for (const char *f = fmt; *f; f++) {
    if (*f != '%') { bputc(&b, *f); continue; }
    f++;
    switch (*f) {
      case 's': bputs(&b, va_arg(ap, const char *)); break;
      case 'd': bputi(&b, va_arg(ap, int)); break;
      case 'l': bputi(&b, va_arg(ap, int64_t)); break;
      case 'u': bputu(&b, va_arg(ap, uint64_t)); break;
      default: bputc(&b, *f); break;
    }
  }
  va_end(ap);
  return b.p ? b.p : "";
}

static char *J(Node *e);
static char *JA(Node *e);
static void jstmt(Node *s);

static int is_mem(Var *v) { return v->ty->k == TY_STRUCT || v->addr; }
static int addressable(Node *e) {
  return e->kind == N_NAME || (e->kind == N_UNARY && e->op == P_STAR) || e->kind == N_INDEX || e->kind == N_FIELD;
}
static int big(Type *t) { return t->k == TY_INT && t->bits == 64; }

static void jstr_lit(Buf *b, const char *s, int n) {
  bputc(b, '"');
  for (int i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c >= 32 && c < 127 && c != '"' && c != '\\') bputc(b, (char)c);
    else { bputs(b, "\\x"); bputc(b, "0123456789abcdef"[c >> 4]); bputc(b, "0123456789abcdef"[c & 15]); }
  }
  bputc(b, '"');
}

/* static data: returns the address of a yap struct for these bytes */
static int static_yap(const char *s, int n) {
  for (int i = 0; i < nstr; i++) if (strs[i].len == n && ky_memeq(strs[i].p, s, (size_t)n)) return strs[i].yaddr;
  if (nstr >= 4096) ky_fail(0, "too many string literals");
  int saddr = data_off; data_off += n + 1;
  data_off = (data_off + 7) & ~7;
  int yaddr = data_off; data_off += 16;
  bf(&out_data, "$S(%d,", saddr); jstr_lit(&out_data, s, n); bf(&out_data, "); $Y(%d,%d,%d);\n", yaddr, saddr, n);
  strs[nstr].p = s; strs[nstr].len = n; strs[nstr].addr = saddr; strs[nstr].yaddr = yaddr; nstr++;
  return yaddr;
}

static int frame_alloc(int size, int align) {
  if (align < 1) align = 1;
  fsize = (fsize + align - 1) / align * align;
  int o = fsize; fsize += size ? size : 1;
  return o;
}
static char *fp_at(int off) { return off ? fm("($fp+%d)", off) : "$fp"; }

/* ---------------------------------------------------------------- scalars */
static char *norm(Type *t, const char *x) {
  if (t->k != TY_INT) return (char *)x;
  switch (t->bits) {
    case 8: return t->sign ? fm("((%s)<<24>>24)", x) : fm("((%s)&255)", x);
    case 16: return t->sign ? fm("((%s)<<16>>16)", x) : fm("((%s)&65535)", x);
    case 32: return t->sign ? fm("((%s)|0)", x) : fm("((%s)>>>0)", x);
    default: return t->sign ? fm("BigInt.asIntN(64,%s)", x) : fm("BigInt.asUintN(64,%s)", x);
  }
}

static char *load(Type *t, const char *a) {
  switch (t->k) {
    case TY_INT:
      if (t->bits == 8) return t->sign ? fm("$dv.getInt8(%s)", a) : fm("$u8[%s]", a);
      if (t->bits == 16) return fm("$dv.get%s16(%s,true)", t->sign ? "Int" : "Uint", a);
      if (t->bits == 32) return fm("$dv.get%s32(%s,true)", t->sign ? "Int" : "Uint", a);
      return fm("$dv.getBig%s64(%s,true)", t->sign ? "Int" : "Uint", a);
    case TY_FLOAT: return fm("$dv.getFloat%d(%s,true)", t->bits, a);
    case TY_BOOL: return fm("($u8[%s]!==0)", a);
    case TY_PTR: return fm("$dv.getUint32(%s,true)", a);
    default: return (char *)a;
  }
}
static char *store(Type *t, const char *a, const char *v) {
  switch (t->k) {
    case TY_INT:
      if (t->bits == 8) return t->sign ? fm("$dv.setInt8(%s,%s)", a, v) : fm("($u8[%s]=%s)", a, v);
      if (t->bits == 16) return fm("$dv.set%s16(%s,%s,true)", t->sign ? "Int" : "Uint", a, v);
      if (t->bits == 32) return fm("$dv.set%s32(%s,%s,true)", t->sign ? "Int" : "Uint", a, v);
      return fm("$dv.setBig%s64(%s,%s,true)", t->sign ? "Int" : "Uint", a, v);
    case TY_FLOAT: return fm("$dv.setFloat%d(%s,%s,true)", t->bits, a, v);
    case TY_BOOL: return fm("($u8[%s]=(%s)?1:0)", a, v);
    case TY_PTR: return fm("$dv.setUint32(%s,%s,true)", a, v);
    default: return fm("$cp(%s,%s,%d)", a, v, sz_of(t));
  }
}
static char *zero_v(Type *t) {
  switch (t->k) {
    case TY_INT: return big(t) ? "0n" : "0";
    case TY_FLOAT: return "0"; case TY_BOOL: return "false"; case TY_PTR: return "0";
    default: return "0";
  }
}
static char *as_number(Node *i) {           /* an i64-typed index/count as a JS number */
  if (i->kind == N_CAST && i->a->ty->k == TY_INT && i->a->ty->bits <= 32) return J(i->a);
  if (i->kind == N_INT) return fm("%u", i->u);
  return fm("Number(%s)", J(i));
}
static char *scaled(Node *i, int size) {
  char *n = as_number(i);
  return size == 1 ? n : fm("%s*%d", n, size);
}

static char *cast(Type *ft, Type *tt, const char *x) {
  if (ty_eq(ft, tt) || (ft->k == TY_PTR && tt->k == TY_PTR)) return (char *)x;
  int fk = ft->k, tk = tt->k;
  if (fk == TY_INT && tk == TY_INT) {
    if (!big(ft) && !big(tt)) return norm(tt, x);
    if (!big(ft) && big(tt)) return fm("BigInt.as%sN(64,BigInt(%s))", tt->sign ? "Int" : "Uint", x);
    if (big(ft) && !big(tt)) return norm(tt, fm("Number(BigInt.asIntN(32,%s))", x));
    return fm("BigInt.as%sN(64,%s)", tt->sign ? "Int" : "Uint", x);
  }
  if (fk == TY_INT && tk == TY_FLOAT) return tt->bits == 32 ? fm("Math.fround(Number(%s))", x) : fm("Number(%s)", x);
  if (fk == TY_FLOAT && tk == TY_INT) return big(tt) ? fm("BigInt.as%sN(64,$f2b(%s))", tt->sign ? "Int" : "Uint", x) : norm(tt, fm("Math.trunc(%s)", x));
  if (fk == TY_FLOAT && tk == TY_FLOAT) return tt->bits == 32 ? fm("Math.fround(%s)", x) : (char *)x;
  if (fk == TY_BOOL && tk == TY_INT) return big(tt) ? fm("((%s)?1n:0n)", x) : fm("((%s)?1:0)", x);
  if (fk == TY_INT && tk == TY_BOOL) return fm("(%s!==%s)", x, big(ft) ? "0n" : "0");
  if (fk == TY_PTR && tk == TY_INT) return big(tt) ? fm("BigInt(%s)", x) : norm(tt, x);
  if (fk == TY_INT && tk == TY_PTR) return big(ft) ? fm("Number(BigInt.asUintN(32,%s))", x) : fm("(%s>>>0)", x);
  ky_fail(0, "internal: js cast");
  return 0;
}

static char *binop(Node *e) {
  int op = e->op;
  Type *t = e->a->ty;
  char *a = J(e->a), *b = J(e->b);
  if (op == P_ANDAND) return fm("(%s&&%s)", a, b);
  if (op == P_OROR) return fm("(%s||%s)", a, b);
  if (op == P_EQ) return fm("(%s===%s)", a, b);
  if (op == P_NE) return fm("(%s!==%s)", a, b);
  if (op == P_LT || op == P_GT || op == P_LE || op == P_GE) {
    const char *s = op == P_LT ? "<" : op == P_GT ? ">" : op == P_LE ? "<=" : ">=";
    return fm("(%s%s%s)", a, s, b);
  }
  if (e->flag) {                                        /* ptr +/- int */
    char *n = scaled(e->b, sz_of(t->elem));
    return fm("((%s%s%s)>>>0)", a, op == P_PLUS ? "+" : "-", n);
  }
  if (t->k == TY_FLOAT) {
    const char *s = op == P_PLUS ? "+" : op == P_MINUS ? "-" : op == P_STAR ? "*" : op == P_SLASH ? "/" : "%";
    char *r = fm("(%s%s%s)", a, s, b);
    return t->bits == 32 ? fm("Math.fround%s", r) : r;
  }
  if (t->k == TY_BOOL) return fm("(%s%s%s)", a, op == P_AMP ? "&&" : op == P_PIPE ? "||" : "!==", b);
  /* integers */
  if (big(t)) {
    const char *x = t->sign ? "Int" : "Uint";
    switch (op) {
      case P_PLUS: return fm("BigInt.as%sN(64,%s+%s)", x, a, b);
      case P_MINUS: return fm("BigInt.as%sN(64,%s-%s)", x, a, b);
      case P_STAR: return fm("BigInt.as%sN(64,%s*%s)", x, a, b);
      case P_SLASH: return fm("BigInt.as%sN(64,%s/%s)", x, a, b);
      case P_PCT: return fm("(%s%%%s)", a, b);
      case P_AMP: return fm("(%s&%s)", a, b);
      case P_PIPE: return fm("(%s|%s)", a, b);
      case P_CARET: return fm("(%s^%s)", a, b);
      case P_SHL: return fm("BigInt.as%sN(64,%s<<(%s&63n))", x, a, b);
      case P_SHR: return fm("(%s>>(%s&63n))", a, b);
    }
  }
  switch (op) {
    case P_PLUS: return norm(t, fm("%s+%s", a, b));
    case P_MINUS: return norm(t, fm("%s-%s", a, b));
    case P_STAR: return norm(t, fm("Math.imul(%s,%s)", a, b));
    case P_SLASH: return t->sign ? norm(t, fm("%s/%s", a, b)) : norm(t, fm("Math.floor(%s/%s)", a, b));
    case P_PCT: return norm(t, fm("%s%%%s", a, b));
    case P_AMP: return norm(t, fm("%s&%s", a, b));
    case P_PIPE: return norm(t, fm("%s|%s", a, b));
    case P_CARET: return norm(t, fm("%s^%s", a, b));
    case P_SHL: return norm(t, fm("%s<<%s", a, b));
    case P_SHR: return (t->bits == 32 && !t->sign) ? fm("(%s>>>%s)", a, b) : fm("(%s>>%s)", a, b);
  }
  return "0";
}

/* ---------------------------------------------------------------- expressions */
static char *field_base(Node *e) {                 /* address of the struct a field belongs to */
  if (e->flag) return J(e->a);
  if (addressable(e->a)) return JA(e->a);
  return J(e->a);                                  /* rvalue struct: J already is an address */
}
static char *add_off(const char *base, int off) { return off ? fm("(%s+%d)", base, off) : (char *)base; }

static char *JA(Node *e) {
  switch (e->kind) {
    case N_NAME: {
      Var *v = e->var;
      if (v->kind == 2) return fm("%d", static_yap(v->cinit->name, v->cinit->len));
      if (voff[v->id] < 0) ky_fail(e->line, "internal: address of register var `%s`", v->name);
      return fp_at(voff[v->id]);
    }
    case N_UNARY: return J(e->a);
    case N_INDEX: {
      char *base = e->flag ? fm("$dv.getUint32(%s,true)", J(e->a)) : J(e->a);
      return fm("(%s+%s)", base, scaled(e->b, sz_of(e->ty)));
    }
    case N_FIELD: return add_off(field_base(e), field_offset(e->sd, e->idx, PS));
  }
  ky_fail(e->line, "internal: js address of node %d", e->kind);
  return 0;
}

static char *call_args(Node *e) {
  Buf b = {0};
  for (int i = 0; i < e->n; i++) { if (i) bputc(&b, ','); bputs(&b, J(e->list[i])); }
  return b.p ? b.p : "";
}

static void js_flush_lit(Buf *b, Buf *lit, int *first) {
  if (!lit->n) return;
  if (!*first) bputc(b, '+');
  *first = 0;
  bputc(b, '"');
  for (size_t i = 0; i < lit->n; i++) {
    char c = lit->p[i];
    if (c == 10) bputs(b, "\\n");
    else if (c == '"' || c == 92) { bputc(b, 92); bputc(b, c); }
    else bputc(b, c);
  }
  bputc(b, '"');
  lit->n = 0; if (lit->p) lit->p[0] = 0;
}

static char *jprint(Node *e, int nl) {
  Buf b = {0}, lit = {0}; int first = 1;
  bputs(&b, "$w(");
  for (int i = 0; i < e->n; i++) {
    Node *a = e->list[i]; Type *t = a->ty;
    if (i) bputc(&lit, ' ');
    if (a->kind == N_STR && ky_printable(a->name, a->len)) { bputn(&lit, a->name, (size_t)a->len); continue; }
    js_flush_lit(&b, &lit, &first);
    char *v = J(a);
    if (!first) bputc(&b, '+');
    first = 0;
    if (ty_eq(t, T_yap)) bf(&b, "$ys(%s)", v);
    else if (t->k == TY_INT) bf(&b, "String(%s)", v);
    else if (t->k == TY_FLOAT) bf(&b, "$g(%s)", v);
    else if (t->k == TY_BOOL) bf(&b, "(%s?\"nocap\":\"cap\")", v);
    else bf(&b, "(\"0x\"+%s.toString(16))", v);
  }
  if (nl) bputc(&lit, 10);
  js_flush_lit(&b, &lit, &first);
  if (first) bputs(&b, "\"\"");
  bputc(&b, ')');
  return b.p;
}

static char *J(Node *e) {
  Type *t = e->ty;
  switch (e->kind) {
    case N_INT: {
      if (big(t)) {
        if (t->sign && e->u > 0x7FFFFFFFFFFFFFFFull) return fm("BigInt.asIntN(64,%un)", e->u);
        return fm("%un", e->u);
      }
      uint64_t mx = t->sign ? ((1ull << (t->bits - 1)) - 1) : ((1ull << t->bits) - 1);
      if (t->k == TY_INT && e->u > mx) return norm(t, fm("%u", e->u));
      return fm("%u", e->u);
    }
    case N_FLOAT: {
      Buf b = {0}; bputn(&b, e->name, (size_t)e->len);
      return t->bits == 32 ? fm("Math.fround(%s)", b.p) : b.p;
    }
    case N_BOOL: return e->u ? "true" : "false";
    case N_NADA: return "0";
    case N_STR: return fm("%d", static_yap(e->name, e->len));
    case N_NAME: {
      Var *v = e->var;
      if (v->kind == 2) {
        Node *c = v->cinit; int neg = c->kind == N_UNARY; Node *l = neg ? c->a : c;
        if (t->k == TY_STRUCT) return fm("%d", static_yap(l->name, l->len));
        if (t->k == TY_BOOL) return l->u ? "true" : "false";
        if (t->k == TY_FLOAT) { Buf b = {0}; bputn(&b, l->name, (size_t)l->len); return fm("%s%s", neg ? "-" : "", b.p); }
        return big(t) ? fm("%s%un", neg ? "-" : "", l->u) : fm("%s%u", neg ? "-" : "", l->u);
      }
      if (voff[v->id] < 0) return vname[v->id];
      return t->k == TY_STRUCT ? JA(e) : load(t, JA(e));
    }
    case N_INDEX: case N_FIELD:
      return t->k == TY_STRUCT ? JA(e) : load(t, JA(e));
    case N_STRUCTLIT: {
      int sz = sz_of(t), s, a; ty_layout(t, PS, &s, &a);
      int off = frame_alloc(sz, a); char *at = fp_at(off);
      Buf b = {0};
      bf(&b, "($z(%s,%d)", at, sz);
      for (int i = 0; i < e->n; i++) {
        Type *ft = e->sd->ftype[e->ix[i]];
        char *fa = add_off(at, field_offset(e->sd, e->ix[i], PS));
        bf(&b, ",%s", store(ft, fa, J(e->list[i])));
      }
      bf(&b, ",%s)", at);
      return b.p;
    }
    case N_UNARY: {
      if (e->op == P_AMP) return JA(e->a);
      if (e->op == P_STAR) { char *p = J(e->a); return t->k == TY_STRUCT ? p : load(t, p); }
      char *a = J(e->a);
      if (e->op == P_BANG) return fm("(!%s)", a);
      if (e->op == P_MINUS) {
        if (t->k == TY_FLOAT) return fm("(-%s)", a);
        return big(t) ? norm(t, fm("-%s", a)) : norm(t, fm("-%s", a));
      }
      return big(t) ? norm(t, fm("~%s", a)) : norm(t, fm("~%s", a));
    }
    case N_BINARY: return binop(e);
    case N_CAST: return cast(e->a->ty, t, J(e->a));
    case N_CALL: {
      Func *f = e->fn;
      char *args = call_args(e), *c;
      if (f->is_extern) {
        c = fm("$x_%s(%s)", f->name, args);
        if (t->k == TY_INT) c = big(t) ? fm("BigInt.as%sN(64,BigInt(%s))", t->sign ? "Int" : "Uint", c) : norm(t, fm("Number(%s)", c));
        else if (t->k == TY_PTR) c = fm("(Number(%s)>>>0)", c);
      } else c = fm("ky_%s(%s)", f->name, args);
      if (t->k == TY_STRUCT) {
        int s, a; ty_layout(t, PS, &s, &a);
        return fm("$cp(%s,%s,%d)", fp_at(frame_alloc(s, a)), c, s);
      }
      return c;
    }
    case N_BUILTIN:
      switch (e->idx) {
        case B_YAP: return jprint(e, 1);
        case B_MUTTER: return jprint(e, 0);
        case B_SPIT: return fm("$w(String.fromCharCode(%s))", J(e->list[0]));
        case B_CHONK: return fm("%dn", sz_of(e->list[0]->ty));
        case B_RENT: return fm("$alloc(%s)", scaled(e->list[1], sz_of(e->list[0]->ty)));
        case B_EVICT: return fm("$free(%s)", J(e->list[0]));
        case B_OHIO: return fm("$ohio(%s)", J(e->list[0]));
      }
  }
  ky_fail(e->line, "internal: js cannot gen expression %d", e->kind);
  return 0;
}

/* ---------------------------------------------------------------- statements */
static void ind(Buf *b) { for (int i = 0; i < depth; i++) bputs(b, "  "); }
static Buf *OB;
static void line(const char *s) { ind(OB); bputs(OB, s); bputc(OB, '\n'); }
static void jblock(Node *b) { depth++; for (int i = 0; i < b->n; i++) jstmt(b->list[i]); depth--; }
static void run_defers(int n) { for (int i = n - 1; i >= 0; i--) line(fm("%s;", J(CF->defers[i]))); }

static char *jname(Var *v) { return fm("%s_%d", v->name, v->id); }

static void declare_var(Var *v) {
  vname[v->id] = jname(v);
  voff[v->id] = -1;
  if (is_mem(v)) {
    int s, a; ty_layout(v->ty, PS, &s, &a);
    voff[v->id] = frame_alloc(s, a);
  }
}

static void jstmt(Node *s) {
  switch (s->kind) {
    case N_LET: {
      Var *v = s->var; Type *t = s->ty;
      char *init = s->a ? J(s->a) : 0;
      declare_var(v);
      if (voff[v->id] < 0) line(fm("let %s=%s;", vname[v->id], init ? init : zero_v(t)));
      else if (t->k == TY_STRUCT) line(init ? fm("%s;", store(t, fp_at(voff[v->id]), init)) : fm("$z(%s,%d);", fp_at(voff[v->id]), sz_of(t)));
      else line(fm("%s;", store(t, fp_at(voff[v->id]), init ? init : zero_v(t))));
      break;
    }
    case N_ASSIGN: {
      Node *a = s->a;
      char *v = J(s->b);
      if (a->kind == N_NAME && voff[a->var->id] < 0) line(fm("%s=%s;", vname[a->var->id], v));
      else line(fm("%s;", store(a->ty, JA(a), v)));
      break;
    }
    case N_IF:
      for (int i = 0; i < s->n; i++) {
        line(fm("%sif(%s){", i ? "}else " : "", J(s->list[i]->a)));
        jblock(s->list[i]->b);
      }
      if (s->c) { line("}else{"); jblock(s->c); }
      line("}");
      break;
    case N_WHILE: line(fm("while(%s){", J(s->a))); jblock(s->b); line("}"); break;
    case N_LOOP: line("for(;;){"); jblock(s->b); line("}"); break;
    case N_FOR: {
      Var *v = s->var; declare_var(v);
      char *lo = J(s->a), *hi = J(s->b);
      char *it = voff[v->id] < 0 ? vname[v->id] : fm("$i_%d", v->id);
      line(fm("for(let %s=%s,$h_%d=%s;%s%s$h_%d;%s++){", it, lo, v->id, hi, it, s->flag ? "<=" : "<", v->id, it));
      depth++;
      if (voff[v->id] >= 0) line(fm("%s;", store(v->ty, fp_at(voff[v->id]), it)));
      depth--;
      jblock(s->c);
      line("}");
      break;
    }
    case N_BREAK: line("break;"); break;
    case N_CONTINUE: line("continue;"); break;
    case N_RET: {
      if (!s->a) {
        line("{");
        depth++; run_defers(s->ndefer); line("$sp=$fp;"); line(CF->main_void ? "return 0;" : "return;"); depth--;
        line("}");
      } else {
        line(fm("{const $r=%s;", J(s->a)));
        depth++; run_defers(s->ndefer); line("$sp=$fp;"); line("return $r;"); depth--;
        line("}");
      }
      break;
    }
    case N_DEFER: break;
    case N_EXPR: line(fm("%s;", J(s->a))); break;
  }
}

static void jfn(Func *f, Buf *o) {
  CF = f; fsize = 0; depth = 1;
  Buf body = {0}; OB = &body;
  Buf sig = {0}, pro = {0};
  for (int i = 0; i < f->np; i++) {
    Var *v = f->params[i];
    if (i) bputc(&sig, ',');
    char *pn = jname(v);
    bputs(&sig, pn);
    declare_var(v);
    if (voff[v->id] >= 0) {
      bf(&pro, "  %s;\n", store(v->ty, fp_at(voff[v->id]), pn));
      vname[v->id] = pn;
    } else vname[v->id] = pn;
  }
  for (int i = 0; i < f->body->n; i++) jstmt(f->body->list[i]);
  run_defers(f->ndefers);
  line("$sp=$fp;");
  if (f->main_void) line("return 0;");
  else if (f->ret->k != TY_VOID) line(fm("return %s;", zero_v(f->ret)));
  bf(o, "function ky_%s(%s){\n  const $fp=$sp; if(($sp=$fp+%d)>$SE)$ovf();\n", f->name, sig.p ? sig.p : "", (fsize + 15) & ~15);
  if (pro.p) bputs(o, pro.p);
  bputs(o, body.p ? body.p : "");
  bputs(o, "}\n\n");
}

void gen_js(Program *p, Buf *out) {
  PR = p; nstr = 0; data_off = 1024; out_data = (Buf){0};
  voff = (int *)ky_alloc(sizeof(int) * (size_t)(ky_nvars + 2));
  vname = (char **)ky_alloc(sizeof(char *) * (size_t)(ky_nvars + 2));
  Buf fns = {0};
  for (int i = 0; i < p->nfuncs; i++) if (!p->funcs[i]->is_extern) jfn(p->funcs[i], &fns);
  bputs(out, "// kirky " KY_VERSION " -> JavaScript. Runs in node and in browsers (set globalThis.kyWrite to capture output).\n");
  bputs(out, PRELUDE);
  bputs(out, "\n// ---- program ----\n");
  if (out_data.p) bputs(out, out_data.p);
  bf(out, "$init(%d);\n", data_off);
  for (int i = 0; i < p->nfuncs; i++)
    if (p->funcs[i]->is_extern) bf(out, "const $x_%s = $X(\"%s\");\n", p->funcs[i]->name, p->funcs[i]->name);
  bputc(out, '\n');
  bputs(out, fns.p ? fns.p : "");
  bputs(out,
    "(function () {\n  let code = 0;\n  try { code = ky_main(); }\n"
    "  catch (e) { if (e && e.$exit !== undefined) code = e.$exit; else { $flush(); throw e; } }\n"
    "  $flush();\n  if (typeof process !== \"undefined\") process.exitCode = code; else globalThis.kyExit = code;\n})();\n");
}
