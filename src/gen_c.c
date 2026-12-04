/* kirky -> C99 backend */
#include "ky.h"

#ifdef _WIN32
#define WIN 1
#else
#define WIN 0
#endif

static Buf *O;
static Func *CF;
static int depth;

static const char *ct(Type *t);
static void cexpr(Node *e);

static void ind(void) { for (int i = 0; i < depth; i++) bputs(O, "  "); }
static const char *csd(StructDecl *sd) { return sd == SD_yap ? "ky_yap" : (const char *)0; }

static const char *ct(Type *t) {
  switch (t->k) {
    case TY_INT:
      if (t->bits == 8) return t->sign ? "int8_t" : "uint8_t";
      if (t->bits == 16) return t->sign ? "int16_t" : "uint16_t";
      if (t->bits == 32) return t->sign ? "int32_t" : "uint32_t";
      return t->sign ? "int64_t" : "uint64_t";
    case TY_FLOAT: return t->bits == 64 ? "double" : "float";
    case TY_BOOL: return "_Bool";
    case TY_VOID: return "void";
    case TY_PTR: { Buf b = {0}; bputs(&b, ct(t->elem)); bputc(&b, '*'); return b.p; }
    default: {
      if (t->sd == SD_yap) return csd(SD_yap);
      Buf b = {0}; bf(&b, "struct ky_%s", t->sd->name); return b.p;
    }
  }
}

static const char *fld(StructDecl *sd, int idx) {
  if (sd == SD_yap) return sd->fname[idx];
  Buf b = {0}; bf(&b, "k_%s", sd->fname[idx]); return b.p;
}

static void var_name(Buf *b, Var *v) {
  if (v->kind == 2) bf(b, "ky_k_%s", v->name);
  else bf(b, "%s_%d", v->name, v->id);
}

static void cstr_lit(Buf *b, const char *s, int n) {
  bputc(b, '"');
  for (int i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c >= 32 && c < 127 && c != '"' && c != '\\' && c != '?') bputc(b, (char)c);
    else if (c == 10) { bputc(b, 92); bputc(b, 'n'); }
    else if (c == 9) { bputc(b, 92); bputc(b, 't'); }
    else { bputc(b, '\\'); bputc(b, (char)('0' + (c >> 6))); bputc(b, (char)('0' + ((c >> 3) & 7))); bputc(b, (char)('0' + (c & 7))); }
  }
  bputc(b, '"');
}
static void yap_lit(Buf *b, const char *s, int n) {
  bputs(b, "{(uint8_t*)"); cstr_lit(b, s, n); bf(b, ", %d}", n);
}

static const char *binop(int op) {
  switch (op) {
    case P_PLUS: return "+"; case P_MINUS: return "-"; case P_STAR: return "*"; case P_SLASH: return "/";
    case P_PCT: return "%"; case P_AMP: return "&"; case P_PIPE: return "|"; case P_CARET: return "^";
    case P_SHL: return "<<"; case P_SHR: return ">>"; case P_EQ: return "=="; case P_NE: return "!=";
    case P_LT: return "<"; case P_GT: return ">"; case P_LE: return "<="; case P_GE: return ">=";
    case P_ANDAND: return "&&"; case P_OROR: return "||";
  }
  return "?";
}

static void print_call(Node *e, int newline) {
  Buf *save = O; Buf fmt = {0}, vals = {0};
  for (int i = 0; i < e->n; i++) {
    Node *a = e->list[i]; Type *t = a->ty;
    if (i) bputc(&fmt, ' ');
    if (a->kind == N_STR && ky_printable(a->name, a->len)) {
      for (int k = 0; k < a->len; k++) { if (a->name[k] == '%') bputc(&fmt, '%'); bputc(&fmt, a->name[k]); }
      continue;
    }
    Buf *v = &vals;
    if (ty_eq(t, T_yap)) {
      bputs(&fmt, "%.*s"); bputs(v, ", (int)("); O = v; cexpr(a); bputs(v, ").len, (");
      cexpr(a); bputs(v, ").ptr");
    } else if (t->k == TY_INT) {
      const char *c, *spec;
      if (t->bits == 64) { c = t->sign ? "long long" : "unsigned long long"; spec = t->sign ? "%lld" : "%llu"; }
      else { c = t->sign ? "int" : "unsigned"; spec = t->sign ? "%d" : "%u"; }
      bputs(&fmt, spec); bf(v, ", (%s)(", c); O = v; cexpr(a); bputc(v, ')');
    } else if (t->k == TY_FLOAT) {
      bputs(&fmt, "%g"); bputs(v, ", (double)("); O = v; cexpr(a); bputc(v, ')');
    } else if (t->k == TY_BOOL) {
      bputs(&fmt, "%s"); bputs(v, ", ("); O = v; cexpr(a); bputs(v, ") ? \"nocap\" : \"cap\"");
    } else {
      bputs(&fmt, "%p"); bputs(v, ", (void*)("); O = v; cexpr(a); bputc(v, ')');
    }
  }
  if (newline) bputc(&fmt, '\n');
  O = save;
  bputs(O, "ky_printf(");
  cstr_lit(O, fmt.p ? fmt.p : "", (int)fmt.n);
  if (vals.p) bputs(O, vals.p);
  bputc(O, ')');
}
static void cexpr(Node *e) {
  Type *t = e->ty;
  switch (e->kind) {
    case N_INT:
      if (t->k == TY_INT && t->bits == 64) bf(O, "((%s)%uULL)", ct(t), e->u);
      else bf(O, "((%s)%uU)", ct(t), e->u);
      break;
    case N_FLOAT: bputc(O, '('); bputn(O, e->name, (size_t)e->len); bputs(O, t->bits == 32 ? "f)" : ")"); break;
    case N_BOOL: bputs(O, e->u ? "1" : "0"); break;
    case N_NADA: bf(O, "((%s)0)", ct(t)); break;
    case N_STR: bputs(O, "((ky_yap)"); yap_lit(O, e->name, e->len); bputc(O, ')'); break;
    case N_NAME: var_name(O, e->var); break;
    case N_UNARY:
      if (e->op == P_AMP) { bputs(O, "(&"); cexpr(e->a); bputc(O, ')'); }
      else if (e->op == P_STAR) { bputs(O, "(*"); cexpr(e->a); bputc(O, ')'); }
      else if (e->op == P_BANG) { bputs(O, "(!"); cexpr(e->a); bputc(O, ')'); }
      else { bf(O, "((%s)(%s", ct(t), e->op == P_MINUS ? "-" : "~"); cexpr(e->a); bputs(O, "))"); }
      break;
    case N_BINARY: {
      int op = e->op;
      int cmp = op == P_EQ || op == P_NE || op == P_LT || op == P_GT || op == P_LE || op == P_GE;
      if (e->flag || cmp || op == P_ANDAND || op == P_OROR) {
        bputc(O, '('); cexpr(e->a); bf(O, " %s ", binop(op)); cexpr(e->b); bputc(O, ')');
      } else {
        bf(O, "((%s)(", ct(t)); cexpr(e->a); bf(O, " %s ", binop(op)); cexpr(e->b); bputs(O, "))");
      }
      break;
    }
    case N_INDEX:
      bputc(O, '('); cexpr(e->a); bputc(O, ')');
      if (e->flag) bputs(O, ".ptr");
      bputc(O, '['); cexpr(e->b); bputc(O, ']');
      break;
    case N_FIELD:
      bputc(O, '('); cexpr(e->a); bputs(O, e->flag ? ")->" : ").");
      bputs(O, fld(e->sd, e->idx));
      break;
    case N_CAST: {
      Type *ft = e->a->ty;
      if (t->k == TY_BOOL && ft->k == TY_INT) { bputc(O, '('); cexpr(e->a); bputs(O, " != 0)"); }
      else if (t->k == TY_PTR && ft->k == TY_INT) { bf(O, "((%s)(uintptr_t)", ct(t)); cexpr(e->a); bputc(O, ')'); }
      else if (t->k == TY_INT && ft->k == TY_PTR) { bf(O, "((%s)(uintptr_t)", ct(t)); cexpr(e->a); bputc(O, ')'); }
      else { bf(O, "((%s)", ct(t)); cexpr(e->a); bputc(O, ')'); }
      break;
    }
    case N_STRUCTLIT:
      bf(O, "((%s){", ct(t));
      for (int i = 0; i < e->n; i++) {
        if (i) bputs(O, ", ");
        bf(O, ".%s = ", fld(e->sd, e->ix[i])); cexpr(e->list[i]);
      }
      if (!e->n) bputs(O, "0");
      bputs(O, "})");
      break;
    case N_CALL: {
      Func *f = e->fn;
      if (f->is_extern) bf(O, "ky_x_%s(", f->name);
      else if (f->is_main) bputs(O, "main(");
      else bf(O, "ky_%s(", f->name);
      for (int i = 0; i < e->n; i++) { if (i) bputs(O, ", "); cexpr(e->list[i]); }
      bputc(O, ')');
      break;
    }
    case N_BUILTIN:
      switch (e->idx) {
        case B_YAP: print_call(e, 1); break;
        case B_MUTTER: print_call(e, 0); break;
        case B_SPIT: bputs(O, "ky_putchar((int)"); cexpr(e->list[0]); bputc(O, ')'); break;
        case B_CHONK: bf(O, "((int64_t)sizeof(%s))", ct(e->list[0]->ty)); break;
        case B_RENT: bf(O, "((%s*)ky_calloc((unsigned long long)", ct(e->list[0]->ty)); cexpr(e->list[1]); bf(O, ", sizeof(%s)))", ct(e->list[0]->ty)); break;
        case B_EVICT: bputs(O, "ky_free("); cexpr(e->list[0]); bputc(O, ')'); break;
        case B_OHIO: bputs(O, "ky_ohio("); cexpr(e->list[0]); bputc(O, ')'); break;
      }
      break;
  }
}

static void cstmt(Node *s);
static void cblock(Node *b) { depth++; for (int i = 0; i < b->n; i++) cstmt(b->list[i]); depth--; }

static void run_defers(int count) {
  for (int i = count - 1; i >= 0; i--) { ind(); cexpr(CF->defers[i]); bputs(O, ";\n"); }
}

static void cstmt(Node *s) {
  switch (s->kind) {
    case N_LET:
      ind(); bf(O, "%s ", ct(s->ty)); var_name(O, s->var); bputs(O, " = ");
      if (s->a) cexpr(s->a); else bputs(O, "{0}");
      bputs(O, ";\n");
      break;
    case N_ASSIGN: ind(); cexpr(s->a); bputs(O, " = "); cexpr(s->b); bputs(O, ";\n"); break;
    case N_IF:
      for (int i = 0; i < s->n; i++) {
        ind(); bputs(O, i ? "else if (" : "if (");
        cexpr(s->list[i]->a); bputs(O, ") {\n");
        cblock(s->list[i]->b); ind(); bputs(O, "}\n");
      }
      if (s->c) { ind(); bputs(O, "else {\n"); cblock(s->c); ind(); bputs(O, "}\n"); }
      break;
    case N_WHILE: ind(); bputs(O, "while ("); cexpr(s->a); bputs(O, ") {\n"); cblock(s->b); ind(); bputs(O, "}\n"); break;
    case N_LOOP: ind(); bputs(O, "for (;;) {\n"); cblock(s->b); ind(); bputs(O, "}\n"); break;
    case N_FOR: {
      Var *v = s->var; const char *T = ct(v->ty);
      ind(); bputs(O, "{\n"); depth++;
      ind(); bf(O, "%s hi_%d = ", T, v->id); cexpr(s->b); bputs(O, ";\n");
      ind(); bf(O, "for (%s ", T); var_name(O, v); bputs(O, " = "); cexpr(s->a); bputs(O, "; ");
      var_name(O, v); bf(O, " %s hi_%d; ", s->flag ? "<=" : "<", v->id);
      var_name(O, v); bputs(O, "++) {\n");
      cblock(s->c);
      ind(); bputs(O, "}\n");
      depth--; ind(); bputs(O, "}\n");
      break;
    }
    case N_BREAK: ind(); bputs(O, "break;\n"); break;
    case N_CONTINUE: ind(); bputs(O, "continue;\n"); break;
    case N_RET: {
      Type *rt = CF->main_void ? T_i32 : CF->ret;
      if (!s->a) {
        ind(); bputs(O, "{\n"); depth++;
        run_defers(s->ndefer);
        ind(); bputs(O, CF->main_void ? "return 0;\n" : "return;\n");
        depth--; ind(); bputs(O, "}\n");
      } else {
        ind(); bputs(O, "{\n"); depth++;
        ind(); bf(O, "%s ky_r = ", ct(rt)); cexpr(s->a); bputs(O, ";\n");
        run_defers(s->ndefer);
        ind(); bputs(O, "return ky_r;\n");
        depth--; ind(); bputs(O, "}\n");
      }
      break;
    }
    case N_DEFER: break;
    case N_EXPR: ind(); cexpr(s->a); bputs(O, ";\n"); break;
  }
}

static void fn_sig(Func *f, int proto) {
  if (f->is_extern) {
    bf(O, "%s ky_x_%s(", ct(f->ret), f->name);
  } else if (f->is_main) bputs(O, "int main(");
  else bf(O, "static %s ky_%s(", ct(f->ret), f->name);
  for (int i = 0; i < f->np; i++) {
    if (i) bputs(O, ", ");
    bputs(O, ct(f->params[i]->ty));
    if (!proto) { bputc(O, ' '); var_name(O, f->params[i]); }
  }
  if (f->variadic) bputs(O, f->np ? ", ..." : "...");
  else if (!f->np) bputs(O, "void");
  bputc(O, ')');
}

void gen_c(Program *p, Buf *out) {
  O = out;
  bputs(O, "/* kirky -> C99 (build with: clang -fwrapv) */\n#include <stdint.h>\n\n");
  bputs(O, "typedef struct { uint8_t *ptr; int64_t len; } ky_yap;\n");
  bputs(O, "int ky_printf(const char *, ...) __asm__(\"printf\");\n");
  bputs(O, "void *ky_calloc(unsigned long long, unsigned long long) __asm__(\"calloc\");\n");
  bputs(O, "void ky_free(void *) __asm__(\"free\");\n");
  bputs(O, "void ky_exit(int) __asm__(\"exit\") __attribute__((noreturn));\n");
  bputs(O, "int ky_putchar(int) __asm__(\"putchar\");\n");
  if (WIN) bputs(O, "int ky_write(int, const void *, unsigned) __asm__(\"_write\");\n");
  else bputs(O, "long ky_write(int, const void *, unsigned long) __asm__(\"write\");\n");
  bputs(O, "static void ky_ohio(ky_yap m) {\n  ky_write(2, \"ohio: \", 6);\n  ky_write(2, m.ptr, (unsigned)m.len);\n  ky_write(2, \"\\n\", 1);\n  ky_exit(1);\n}\n\n");
  for (int i = 0; i < p->nstructs; i++) bf(O, "struct ky_%s;\n", p->structs[i]->name);
  for (int i = 0; i < p->nstructs; i++) {
    StructDecl *sd = p->structs[i];
    bf(O, "struct ky_%s {", sd->name);
    for (int k = 0; k < sd->nf; k++) bf(O, " %s k_%s;", ct(sd->ftype[k]), sd->fname[k]);
    bputs(O, " };\n");
  }
  for (int i = 0; i < p->nconsts; i++) {
    Var *v = p->consts[i]; Node *c = v->cinit; int neg = c->kind == N_UNARY; Node *l = neg ? c->a : c;
    bf(O, "static const %s ky_k_%s = ", ct(v->ty), v->name);
    if (v->ty->k == TY_INT) { if (neg) bputc(O, '-'); bf(O, "%uULL", l->u); }
    else if (v->ty->k == TY_FLOAT) { if (neg) bputc(O, '-'); bputn(O, l->name, (size_t)l->len); }
    else if (v->ty->k == TY_BOOL) bputs(O, l->u ? "1" : "0");
    else yap_lit(O, l->name, l->len);
    bputs(O, ";\n");
  }
  bputc(O, '\n');
  for (int i = 0; i < p->nfuncs; i++) { fn_sig(p->funcs[i], 1); if (p->funcs[i]->is_extern) { bf(O, " __asm__(\"%s\");\n", p->funcs[i]->name); } else bputs(O, ";\n"); }
  bputc(O, '\n');
  for (int i = 0; i < p->nfuncs; i++) {
    Func *f = p->funcs[i];
    if (f->is_extern) continue;
    CF = f; depth = 0;
    fn_sig(f, 0); bputs(O, " {\n"); depth = 1;
    for (int k = 0; k < f->body->n; k++) cstmt(f->body->list[k]);
    run_defers(f->ndefers);
    ind();
    if (f->main_void) bputs(O, "return 0;\n");
    else if (f->ret->k == TY_VOID) bputs(O, "return;\n");
    else { bf(O, "{ %s z = {0}; return z; }\n", ct(f->ret)); }
    bputs(O, "}\n\n");
  }
}
