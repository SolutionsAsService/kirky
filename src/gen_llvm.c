#include "ky.h"

#ifdef _WIN32
#define WIN_HOST 1
#else
#define WIN_HOST 0
#endif
extern int ky_for_wasm;
#define WIN (WIN_HOST && !ky_for_wasm)

extern int ky_nvars;

static Program *PR;
static Buf glob, rtd, defs, body, allocas;
static int nn, term, curlbl, nstr;
static char **slot;
static Func *CF;
static int main_void;
typedef struct { int brk, cont; } Loop;
static Loop loopst[256]; static int nloop;
typedef struct { const char *p; int len; } StrEnt;
static StrEnt strs[4096];
static const char *rt_names[32]; static int nrt;

static char *fm(const char *fmt, ...);
static const char *llt(Type *t);

static char *tmpn(void) { return fm("%%t%d", ++nn); }

static char *fm(const char *fmt, ...) {
  /* tiny wrapper over bf for arena strings, supports the same % codes */
  Buf b = {0};
  va_list ap; va_start(ap, fmt);
  for (const char *f = fmt; *f; f++) {
    if (*f != '%') { bputc(&b, *f); continue; }
    f++;
    switch (*f) {
      case 's': { const char *s = va_arg(ap, const char *); bputs(&b, s); break; }
      case 'd': bputi(&b, va_arg(ap, int)); break;
      case 'l': bputi(&b, va_arg(ap, int64_t)); break;
      case 'u': bputu(&b, va_arg(ap, uint64_t)); break;
      case 'c': bputc(&b, (char)va_arg(ap, int)); break;
      default: bputc(&b, *f); break;
    }
  }
  va_end(ap);
  return b.p ? b.p : "";
}

static const char *llsd(StructDecl *sd) { return sd == SD_yap ? "%yap" : fm("%%ky.%s", sd->name); }
static const char *llt(Type *t) {
  switch (t->k) {
    case TY_INT: return t->bits == 8 ? "i8" : t->bits == 16 ? "i16" : t->bits == 32 ? "i32" : "i64";
    case TY_FLOAT: return t->bits == 64 ? "double" : "float";
    case TY_BOOL: return "i1";
    case TY_VOID: return "void";
    case TY_PTR: return "ptr";
    default: return llsd(t->sd);
  }
}
static const char *zero(Type *t) {
  switch (t->k) {
    case TY_INT: return "0"; case TY_FLOAT: return "0.0"; case TY_BOOL: return "false";
    case TY_PTR: return "null"; default: return "zeroinitializer";
  }
}
static char *fconst(double v, int bits) {
  Buf b = {0};
  bputhex64(&b, ky_double_bits(bits == 32 ? ky_float_round(v) : v));
  return b.p;
}

static void emit(const char *fmt, ...);
static void place(int id) { bf(&body, "L%d:\n", id); term = 0; curlbl = id; }
static void emit_raw(const char *s) {
  if (term) place(++nn);
  bputs(&body, "  "); bputs(&body, s); bputc(&body, '\n');
}
#define EMIT(...) emit_raw(fm(__VA_ARGS__))
#define EMIT_T(...) do { emit_raw(fm(__VA_ARGS__)); term = 1; } while (0)
static void start(int id) { if (!term) EMIT_T("br label %%L%d", id); place(id); }

static char *alloca_(Type *t, const char *name) {
  char *nm = fm("%%v%d.%s", ++nn, name);
  bf(&allocas, "  %s = alloca %s\n", nm, llt(t));
  return nm;
}

static void need_rt(const char *name, const char *decl) {
  for (int i = 0; i < nrt; i++) if (ky_streq(rt_names[i], name)) return;
  for (int i = 0; i < PR->nfuncs; i++) if (PR->funcs[i]->is_extern && ky_streq(PR->funcs[i]->name, name)) return;
  rt_names[nrt++] = name;
  bf(&rtd, "%s\n", decl);
}

static void cbytes(Buf *b, const char *s, int n) {
  for (int i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c >= 32 && c < 127 && c != '"' && c != '\\') bputc(b, (char)c);
    else { bputc(b, '\\'); bputc(b, "0123456789ABCDEF"[c >> 4]); bputc(b, "0123456789ABCDEF"[c & 15]); }
  }
}
static char *str_global(const char *s, int len) {
  for (int i = 0; i < nstr; i++)
    if (strs[i].len == len && ky_memeq(strs[i].p, s, (size_t)len)) return fm("@.str.%d", i);
  if (nstr >= 4096) ky_fail(0, "too many string literals");
  strs[nstr].p = s; strs[nstr].len = len;
  bf(&glob, "@.str.%d = private unnamed_addr constant [%d x i8] c\"", nstr, len + 1);
  cbytes(&glob, s, len);
  bputs(&glob, "\\00\"\n");
  return fm("@.str.%d", nstr++);
}
static char *str_const(const char *s, int len) { return fm("{ ptr %s, i64 %d }", str_global(s, len), len); }

static char *gen_expr(Node *e);
static char *gen_addr(Node *e);
static void gen_block(Node *b);

static int addressable(Node *e) {
  return e->kind == N_NAME || (e->kind == N_UNARY && e->op == P_STAR) || e->kind == N_INDEX || e->kind == N_FIELD;
}

static char *extract(Type *t, const char *v, int idx) {
  char *r = tmpn();
  EMIT("%s = extractvalue %s %s, %d", r, llt(t), v, idx);
  return r;
}

static char *int_cast(Type *ft, const char *v, Type *tt) {
  if (ft->bits == tt->bits) return (char *)v;
  char *r = tmpn();
  if (ft->bits > tt->bits) EMIT("%s = trunc %s %s to %s", r, llt(ft), v, llt(tt));
  else EMIT("%s = %s %s %s to %s", r, ft->sign ? "sext" : "zext", llt(ft), v, llt(tt));
  return r;
}

static char *field_addr(Node *e) {
  char *base;
  if (e->flag) base = gen_expr(e->a);
  else if (addressable(e->a)) base = gen_addr(e->a);
  else {                                     /* spill an rvalue struct */
    char *v = gen_expr(e->a);
    base = alloca_(e->a->ty, "spill");
    EMIT("store %s %s, ptr %s", llt(e->a->ty), v, base);
  }
  char *g = tmpn();
  EMIT("%s = getelementptr %s, ptr %s, i32 0, i32 %d", g, llsd(e->sd), base, e->idx);
  return g;
}

static char *gen_addr(Node *e) {
  switch (e->kind) {
    case N_NAME:
      if (e->var->kind == 2) return fm("@ky.k.%s", e->var->name);
      return slot[e->var->id];
    case N_UNARY: return gen_expr(e->a);               /* *p */
    case N_INDEX: {
      char *bv = gen_expr(e->a);
      if (e->flag) bv = extract(e->a->ty, bv, 0);
      char *iv = gen_expr(e->b);
      char *g = tmpn();
      EMIT("%s = getelementptr %s, ptr %s, i64 %s", g, llt(e->ty), bv, iv);
      return g;
    }
    case N_FIELD: return field_addr(e);
  }
  ky_fail(e->line, "that is not something you can point at or assign to");
  return 0;
}

static char *short_circuit(Node *e) {
  char *vl = gen_expr(e->a);
  int lhs_end = curlbl, rhs = ++nn, end = ++nn;
  const char *sh;
  if (e->op == P_ANDAND) { EMIT_T("br i1 %s, label %%L%d, label %%L%d", vl, rhs, end); sh = "false"; }
  else { EMIT_T("br i1 %s, label %%L%d, label %%L%d", vl, end, rhs); sh = "true"; }
  place(rhs);
  char *vr = gen_expr(e->b);
  int rhs_end = curlbl;
  EMIT_T("br label %%L%d", end);
  place(end);
  char *r = tmpn();
  EMIT("%s = phi i1 [ %s, %%L%d ], [ %s, %%L%d ]", r, sh, lhs_end, vr, rhs_end);
  return r;
}

static char *gen_binary(Node *e) {
  int op = e->op;
  if (op == P_ANDAND || op == P_OROR) return short_circuit(e);
  Type *tl = e->a->ty;
  char *vl, *vr;
  vl = gen_expr(e->a); vr = gen_expr(e->b);
  char *r = tmpn();
  if (e->flag) {                              /* ptr +/- int */
    if (op == P_MINUS) { char *n = tmpn(); EMIT("%s = sub i64 0, %s", n, vr); vr = n; }
    EMIT("%s = getelementptr %s, ptr %s, i64 %s", r, llt(tl->elem), vl, vr);
    return r;
  }
  if (op == P_EQ || op == P_NE || op == P_LT || op == P_GT || op == P_LE || op == P_GE) {
    const char *rel = op == P_EQ ? "eq" : op == P_NE ? "ne" : op == P_LT ? "lt" : op == P_GT ? "gt" : op == P_LE ? "le" : "ge";
    if (tl->k == TY_INT) {
      const char *pre = (op == P_EQ || op == P_NE) ? "" : (tl->sign ? "s" : "u");
      EMIT("%s = icmp %s%s %s %s, %s", r, pre, rel, llt(tl), vl, vr);
    } else if (tl->k == TY_FLOAT) {
      const char *f = op == P_EQ ? "oeq" : op == P_NE ? "une" : op == P_LT ? "olt" : op == P_GT ? "ogt" : op == P_LE ? "ole" : "oge";
      EMIT("%s = fcmp %s %s %s, %s", r, f, llt(tl), vl, vr);
    } else EMIT("%s = icmp %s %s %s, %s", r, rel, llt(tl), vl, vr);
    return r;
  }
  const char *ins = 0;
  if (tl->k == TY_INT) {
    int sg = tl->sign;
    switch (op) {
      case P_PLUS: ins = "add"; break; case P_MINUS: ins = "sub"; break; case P_STAR: ins = "mul"; break;
      case P_SLASH: ins = sg ? "sdiv" : "udiv"; break; case P_PCT: ins = sg ? "srem" : "urem"; break;
      case P_AMP: ins = "and"; break; case P_PIPE: ins = "or"; break; case P_CARET: ins = "xor"; break;
      case P_SHL: ins = "shl"; break; case P_SHR: ins = sg ? "ashr" : "lshr"; break;
    }
  } else if (tl->k == TY_FLOAT) {
    switch (op) {
      case P_PLUS: ins = "fadd"; break; case P_MINUS: ins = "fsub"; break; case P_STAR: ins = "fmul"; break;
      case P_SLASH: ins = "fdiv"; break; case P_PCT: ins = "frem"; break;
    }
  } else {
    ins = op == P_AMP ? "and" : op == P_PIPE ? "or" : "xor";
  }
  EMIT("%s = %s %s %s, %s", r, ins, llt(tl), vl, vr);
  return r;
}

static char *gen_cast(Node *e) {
  Type *tt = e->ty, *ft = e->a->ty;
  char *v = gen_expr(e->a);
  if (ty_eq(ft, tt) || (ft->k == TY_PTR && tt->k == TY_PTR)) return v;
  char *r = tmpn();
  int fk = ft->k, tk = tt->k;
  if (fk == TY_INT && tk == TY_INT) return int_cast(ft, v, tt);
  if (fk == TY_INT && tk == TY_FLOAT) EMIT("%s = %s %s %s to %s", r, ft->sign ? "sitofp" : "uitofp", llt(ft), v, llt(tt));
  else if (fk == TY_FLOAT && tk == TY_INT) EMIT("%s = %s %s %s to %s", r, tt->sign ? "fptosi" : "fptoui", llt(ft), v, llt(tt));
  else if (fk == TY_FLOAT && tk == TY_FLOAT) EMIT("%s = %s %s %s to %s", r, tt->bits > ft->bits ? "fpext" : "fptrunc", llt(ft), v, llt(tt));
  else if (fk == TY_BOOL && tk == TY_INT) EMIT("%s = zext i1 %s to %s", r, v, llt(tt));
  else if (fk == TY_INT && tk == TY_BOOL) EMIT("%s = icmp ne %s %s, 0", r, llt(ft), v);
  else if (fk == TY_PTR && tk == TY_INT) {
    EMIT("%s = ptrtoint ptr %s to i64", r, v);
    return tt->bits == 64 ? r : int_cast(T_i64, r, tt);
  } else if (fk == TY_INT && tk == TY_PTR) {
    char *w = int_cast(ft, v, T_i64);
    EMIT("%s = inttoptr i64 %s to ptr", r, w);
  } else ky_fail(e->line, "can not glowup %s into %s", ty_name(ft), ty_name(tt));
  return r;
}

static char *sizeof_c(Type *t) { return fm("ptrtoint (ptr getelementptr (%s, ptr null, i32 1) to i64)", llt(t)); }

static char *rt_call(const char *ret, const char *name, const char *sig, const char *args) {
  need_rt(name, fm("declare %s @%s(%s)", ret, name, sig));
  int var = 0;
  for (const char *c = sig; *c; c++) if (*c == '.') var = 1;
  const char *fty = var ? fm("%s (%s)", ret, sig) : ret;
  if (ky_streq(ret, "void")) { EMIT("call %s @%s(%s)", fty, name, args); return 0; }
  char *r = tmpn();
  EMIT("%s = call %s @%s(%s)", r, fty, name, args);
  return r;
}

static void gen_print(Node *e, int newline) {
  Buf fmtb = {0}, vals = {0};
  for (int i = 0; i < e->n; i++) {
    Node *a = e->list[i];
    Type *t = a->ty;
    if (i) bputc(&fmtb, ' ');
    if (a->kind == N_STR && ky_printable(a->name, a->len)) {      /* fold literal into the format */
      for (int k = 0; k < a->len; k++) { if (a->name[k] == '%') bputc(&fmtb, '%'); bputc(&fmtb, a->name[k]); }
      continue;
    }
    char *v = gen_expr(a);
    if (ty_eq(t, T_yap)) {
      char *ln = extract(t, v, 1);
      char *tr = tmpn(); EMIT("%s = trunc i64 %s to i32", tr, ln);
      char *p = extract(t, v, 0);
      bputs(&fmtb, "%.*s"); bf(&vals, ", i32 %s, ptr %s", tr, p);
    } else if (t->k == TY_INT) {
      int bits = t->bits, sg = t->sign;
      if (bits < 32) { v = int_cast(t, v, T_i32); bits = 32; }
      if (bits == 32) { bputs(&fmtb, sg ? "%d" : "%u"); bf(&vals, ", i32 %s", v); }
      else { bputs(&fmtb, sg ? "%lld" : "%llu"); bf(&vals, ", i64 %s", v); }
    } else if (t->k == TY_FLOAT) {
      if (t->bits == 32) { char *r = tmpn(); EMIT("%s = fpext float %s to double", r, v); v = r; }
      bputs(&fmtb, "%g"); bf(&vals, ", double %s", v);
    } else if (t->k == TY_BOOL) {
      char *nc = str_global("nocap", 5), *c = str_global("cap", 3);
      char *r = tmpn(); EMIT("%s = select i1 %s, ptr %s, ptr %s", r, v, nc, c);
      bputs(&fmtb, "%s"); bf(&vals, ", ptr %s", r);
    } else {
      bputs(&fmtb, "%p"); bf(&vals, ", ptr %s", v);
    }
  }
  if (newline) bputc(&fmtb, '\n');
  char *fp = str_global(fmtb.p ? fmtb.p : "", (int)fmtb.n);
  rt_call("i32", "printf", "ptr, ...", fm("ptr %s%s", fp, vals.p ? vals.p : ""));
}

static void write_stderr(const char *ptr, const char *n) {
  if (WIN) rt_call("i32", "_write", "i32, ptr, i32", fm("i32 2, ptr %s, i32 %s", ptr, n));
  else rt_call("i64", "write", "i32, ptr, i64", fm("i32 2, ptr %s, i64 %s", ptr, n));
}

static char *gen_builtin(Node *e) {
  switch (e->idx) {
    case B_YAP: gen_print(e, 1); return 0;
    case B_MUTTER: gen_print(e, 0); return 0;
    case B_SPIT: {
      char *v = gen_expr(e->list[0]);
      char *r = tmpn();
      EMIT("%s = zext i8 %s to i32", r, v);
      rt_call("i32", "putchar", "i32", fm("i32 %s", r));
      return 0;
    }
    case B_CHONK: return sizeof_c(e->list[0]->ty);
    case B_RENT: {
      Type *t = e->list[0]->ty;
      char *cv = gen_expr(e->list[1]);
      return rt_call("ptr", "calloc", "i64, i64", fm("i64 %s, i64 %s", cv, sizeof_c(t)));
    }
    case B_EVICT: {
      char *v = gen_expr(e->list[0]);
      rt_call("void", "free", "ptr", fm("ptr %s", v));
      return 0;
    }
    case B_OHIO: {
      char *v = gen_expr(e->list[0]);
      write_stderr(str_global("ohio: ", 6), "6");
      char *ln = extract(T_yap, v, 1);
      if (WIN) { char *n = tmpn(); EMIT("%s = trunc i64 %s to i32", n, ln); ln = n; }
      write_stderr(extract(T_yap, v, 0), ln);
      write_stderr(str_global("\n", 1), "1");
      rt_call("void", "exit", "i32", "i32 1");
      EMIT_T("unreachable");
      return 0;
    }
  }
  return 0;
}

static char *gen_call(Node *e) {
  Func *f = e->fn;
  Buf args = {0};
  for (int i = 0; i < e->n; i++) {
    char *v = gen_expr(e->list[i]);
    if (i) bputs(&args, ", ");
    bf(&args, "%s %s", llt(e->list[i]->ty), v);
  }
  Buf fty = {0};
  bputs(&fty, llt(f->ret));
  if (f->variadic) {
    bputs(&fty, " (");
    for (int i = 0; i < f->np; i++) { if (i) bputs(&fty, ", "); bputs(&fty, llt(f->params[i]->ty)); }
    bputs(&fty, f->np ? ", ...)" : "...)");
  }
  const char *ll = f->is_extern ? f->name : f->is_main ? "main" : fm("ky.%s", f->name);
  if (f->ret->k == TY_VOID) { EMIT("call %s @%s(%s)", fty.p, ll, args.p ? args.p : ""); return 0; }
  char *r = tmpn();
  EMIT("%s = call %s @%s(%s)", r, fty.p, ll, args.p ? args.p : "");
  return r;
}

static char *gen_expr(Node *e) {
  Type *t = e->ty;
  switch (e->kind) {
    case N_INT: return fm("%u", e->u);
    case N_FLOAT: return fconst(e->f, t->bits);
    case N_BOOL: return e->u ? "true" : "false";
    case N_NADA: return "null";
    case N_STR: return str_const(e->name, e->len);
    case N_NAME: case N_INDEX: {
      char *a = gen_addr(e);
      char *r = tmpn();
      EMIT("%s = load %s, ptr %s", r, llt(t), a);
      return r;
    }
    case N_FIELD: {
      if (!e->flag && !addressable(e->a)) {
        char *v = gen_expr(e->a);
        return extract(e->a->ty, v, e->idx);
      }
      char *a = field_addr(e);
      char *r = tmpn();
      EMIT("%s = load %s, ptr %s", r, llt(t), a);
      return r;
    }
    case N_STRUCTLIT: {
      char *a = alloca_(t, e->name);
      EMIT("store %s zeroinitializer, ptr %s", llt(t), a);
      for (int i = 0; i < e->n; i++) {
        char *v = gen_expr(e->list[i]);
        char *g = tmpn();
        EMIT("%s = getelementptr %s, ptr %s, i32 0, i32 %d", g, llt(t), a, e->ix[i]);
        EMIT("store %s %s, ptr %s", llt(e->sd->ftype[e->ix[i]]), v, g);
      }
      char *r = tmpn();
      EMIT("%s = load %s, ptr %s", r, llt(t), a);
      return r;
    }
    case N_UNARY: {
      if (e->op == P_AMP) return gen_addr(e->a);
      if (e->op == P_STAR) {
        char *p = gen_expr(e->a);
        char *r = tmpn();
        EMIT("%s = load %s, ptr %s", r, llt(t), p);
        return r;
      }
      char *v = gen_expr(e->a);
      char *r = tmpn();
      if (e->op == P_MINUS) {
        if (t->k == TY_INT) EMIT("%s = sub %s 0, %s", r, llt(t), v);
        else EMIT("%s = fneg %s %s", r, llt(t), v);
      } else if (e->op == P_BANG) EMIT("%s = xor i1 %s, true", r, v);
      else EMIT("%s = xor %s %s, -1", r, llt(t), v);
      return r;
    }
    case N_BINARY: return gen_binary(e);
    case N_CAST: return gen_cast(e);
    case N_CALL: return gen_call(e);
    case N_BUILTIN: return gen_builtin(e);
  }
  ky_fail(e->line, "internal: llvm cannot gen expression %d", e->kind);
  return 0;
}

/* ---------------------------------------------------------------- statements */
static void run_defers(int count) {
  for (int i = count - 1; i >= 0; i--) gen_expr(CF->defers[i]);
}
static void ret_default(void) {
  Type *rt = main_void ? T_i32 : CF->ret;
  if (rt->k == TY_VOID) EMIT_T("ret void");
  else EMIT_T("ret %s %s", llt(rt), zero(rt));
}

static void gen_stmt(Node *s) {
  switch (s->kind) {
    case N_LET: {
      Type *t = s->ty;
      char *v = s->a ? gen_expr(s->a) : (char *)zero(t);
      char *a = alloca_(t, s->var->name);
      EMIT("store %s %s, ptr %s", llt(t), v, a);
      slot[s->var->id] = a;
      break;
    }
    case N_ASSIGN: {
      char *addr = gen_addr(s->a);
      char *v = gen_expr(s->b);
      EMIT("store %s %s, ptr %s", llt(s->a->ty), v, addr);
      break;
    }
    case N_IF: {
      int end = ++nn;
      for (int i = 0; i < s->n; i++) {
        char *v = gen_expr(s->list[i]->a);
        int yes = ++nn, no = ++nn;
        EMIT_T("br i1 %s, label %%L%d, label %%L%d", v, yes, no);
        place(yes);
        gen_block(s->list[i]->b);
        if (!term) EMIT_T("br label %%L%d", end);
        place(no);
      }
      if (s->c) gen_block(s->c);
      if (!term) EMIT_T("br label %%L%d", end);
      place(end);
      break;
    }
    case N_WHILE: {
      int head = ++nn, bd = ++nn, end = ++nn;
      start(head);
      char *v = gen_expr(s->a);
      EMIT_T("br i1 %s, label %%L%d, label %%L%d", v, bd, end);
      place(bd);
      loopst[nloop].brk = end; loopst[nloop++].cont = head;
      gen_block(s->b);
      nloop--;
      if (!term) EMIT_T("br label %%L%d", head);
      place(end);
      break;
    }
    case N_LOOP: {
      int head = ++nn, end = ++nn;
      start(head);
      loopst[nloop].brk = end; loopst[nloop++].cont = head;
      gen_block(s->b);
      nloop--;
      if (!term) EMIT_T("br label %%L%d", head);
      place(end);
      break;
    }
    case N_FOR: {
      Type *lt = s->var->ty;
      char *hv, *lv;
      lv = gen_expr(s->a); hv = gen_expr(s->b);
      char *a = alloca_(lt, s->var->name);
      EMIT("store %s %s, ptr %s", llt(lt), lv, a);
      slot[s->var->id] = a;
      int head = ++nn, bd = ++nn, step = ++nn, end = ++nn;
      start(head);
      char *cur = tmpn(); EMIT("%s = load %s, ptr %s", cur, llt(lt), a);
      char *c = tmpn();
      EMIT("%s = icmp %c%s %s %s, %s", c, lt->sign ? 's' : 'u', s->flag ? "le" : "lt", llt(lt), cur, hv);
      EMIT_T("br i1 %s, label %%L%d, label %%L%d", c, bd, end);
      place(bd);
      loopst[nloop].brk = end; loopst[nloop++].cont = step;
      gen_block(s->c);
      nloop--;
      start(step);
      cur = tmpn(); EMIT("%s = load %s, ptr %s", cur, llt(lt), a);
      char *nx = tmpn(); EMIT("%s = add %s %s, 1", nx, llt(lt), cur);
      EMIT("store %s %s, ptr %s", llt(lt), nx, a);
      EMIT_T("br label %%L%d", head);
      place(end);
      break;
    }
    case N_BREAK: EMIT_T("br label %%L%d", loopst[nloop - 1].brk); break;
    case N_CONTINUE: EMIT_T("br label %%L%d", loopst[nloop - 1].cont); break;
    case N_RET: {
      Type *rt = main_void ? T_i32 : CF->ret;
      if (!s->a) {
        run_defers(s->ndefer);
        if (main_void) EMIT_T("ret i32 0");
        else EMIT_T("ret void");
        break;
      }
      char *v = gen_expr(s->a);
      run_defers(s->ndefer);
      EMIT_T("ret %s %s", llt(rt), v);
      break;
    }
    case N_DEFER: break;
    case N_EXPR: gen_expr(s->a); break;
  }
}

static void gen_block(Node *b) { for (int i = 0; i < b->n; i++) gen_stmt(b->list[i]); }

static void gen_fn(Func *f) {
  CF = f; nn = 0; term = 0; nloop = 0;
  body = (Buf){0}; allocas = (Buf){0};
  main_void = f->main_void;
  Type *rt = main_void ? T_i32 : f->ret;
  place(0);
  Buf sig = {0};
  for (int i = 0; i < f->np; i++) {
    if (i) bputs(&sig, ", ");
    bf(&sig, "%s %%arg.%d", llt(f->params[i]->ty), i);
    char *a = alloca_(f->params[i]->ty, f->params[i]->name);
    EMIT("store %s %%arg.%d, ptr %s", llt(f->params[i]->ty), i, a);
    slot[f->params[i]->id] = a;
  }
  gen_block(f->body);
  if (!term) { run_defers(f->ndefers); ret_default(); }
  bf(&defs, "define %s @%s(%s) {\nentry:\n", llt(rt), f->is_main ? "main" : fm("ky.%s", f->name), sig.p ? sig.p : "");
  if (allocas.p) bputs(&defs, allocas.p);
  bputs(&defs, "  br label %L0\n");
  bputs(&defs, body.p);
  bputs(&defs, "}\n\n");
}

void gen_llvm(Program *p, Buf *out) {
  PR = p; glob = (Buf){0}; rtd = (Buf){0}; defs = (Buf){0}; nstr = 0; nrt = 0;
  slot = (char **)ky_alloc(sizeof(char *) * (size_t)(ky_nvars + 2));
  for (int i = 0; i < p->nconsts; i++) {
    Var *v = p->consts[i]; Node *c = v->cinit;
    const char *val;
    int neg = c->kind == N_UNARY; Node *l = neg ? c->a : c;
    if (v->ty->k == TY_INT) val = l->kind == N_INT ? fm("%s%u", neg ? "-" : "", l->u) : "0";
    else if (v->ty->k == TY_FLOAT) val = fconst(neg ? -l->f : l->f, v->ty->bits);
    else if (v->ty->k == TY_BOOL) val = l->u ? "true" : "false";
    else val = str_const(l->name, l->len);
    bf(&glob, "@ky.k.%s = internal constant %s %s\n", v->name, llt(v->ty), val);
  }
  for (int i = 0; i < p->nfuncs; i++) if (!p->funcs[i]->is_extern) gen_fn(p->funcs[i]);
  bputs(out, "; kirky -> LLVM IR\n\n");
  for (int i = 0; i < p->nstructs; i++) {
    StructDecl *sd = p->structs[i];
    bf(out, "%%ky.%s = type { ", sd->name);
    for (int k = 0; k < sd->nf; k++) { if (k) bputs(out, ", "); bputs(out, llt(sd->ftype[k])); }
    bputs(out, " }\n");
  }
  bputs(out, "%yap = type { ptr, i64 }\n\n");
  if (glob.p) bputs(out, glob.p);
  bputc(out, '\n');
  for (int i = 0; i < p->nfuncs; i++) {
    Func *f = p->funcs[i];
    if (!f->is_extern) continue;
    bf(out, "declare %s @%s(", llt(f->ret), f->name);
    for (int k = 0; k < f->np; k++) { if (k) bputs(out, ", "); bputs(out, llt(f->params[k]->ty)); }
    if (f->variadic) bputs(out, f->np ? ", ..." : "...");
    bputs(out, ")\n");
  }
  if (rtd.p) bputs(out, rtd.p);
  bputc(out, '\n');
  if (defs.p) bputs(out, defs.p);
}
