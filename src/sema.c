#include "ky.h"

int ky_nvars;
static Program *PR;
static Func *CF;                       /* current function */
static int loops, bdepth, idc;
static Var *svars[16384]; static int nsv;
static int smark[1024]; static int nsm;

static Type *struct_ty(StructDecl *sd) { Type *t = (Type *)ky_alloc(sizeof(Type)); t->k = TY_STRUCT; t->sd = sd; return t; }
static int compat(Type *a, Type *b) {
  return ty_eq(a, b) || (a->k == TY_PTR && b->k == TY_PTR && (a->elem->k == TY_VOID || b->elem->k == TY_VOID));
}
static void push_scope(void) { smark[nsm++] = nsv; }
static void pop_scope(void) { nsv = smark[--nsm]; }
static void declare(Var *v) {
  if (nsv >= 16384) ky_fail(0, "too many variables in scope");
  v->id = ++idc; svars[nsv++] = v;
}
static Var *lookup(const char *n) {
  for (int i = nsv - 1; i >= 0; i--) if (ky_streq(svars[i]->name, n)) return svars[i];
  for (int i = 0; i < PR->nconsts; i++) if (ky_streq(PR->consts[i]->name, n)) return PR->consts[i];
  return 0;
}
static Func *find_fn(const char *n) {
  for (int i = 0; i < PR->nfuncs; i++) if (ky_streq(PR->funcs[i]->name, n)) return PR->funcs[i];
  return 0;
}
static StructDecl *find_struct(const char *n) {
  if (ky_streq(n, "yap")) return SD_yap;
  for (int i = 0; i < PR->nstructs; i++) if (ky_streq(PR->structs[i]->name, n)) return PR->structs[i];
  return 0;
}

static void check_type(Type *t, int line, int allow_void) {
  if (t->k == TY_STRUCT && t->sd->nf < 0 && t->sd != SD_yap) ky_fail(line, "no struct called `%s`, that type is ohio", t->sd->name);
  if (t->k == TY_PTR) check_type(t->elem, line, 1);
  if (t->k == TY_VOID && !allow_void) ky_fail(line, "`nothin` is not a value type");
}

static void coerce(Type *t, Type *target, int line, const char *what) {
  if (compat(t, target)) return;
  ky_fail(line, "%s is %s but %s was expected, convert it with `glowup %s`", what, ty_name(t), ty_name(target), ty_name(target));
}
static void need_value(Type *t, int line, const char *what) {
  if (t->k == TY_VOID) ky_fail(line, "%s returns `nothin`, there is no value to use", what);
}

static Node *mkn(int kind, int line) { Node *n = (Node *)ky_alloc(sizeof(Node)); n->kind = kind; n->line = line; return n; }
static Node *make_cast(Node *e, Type *to) {
  if (ty_eq(e->ty, to)) return e;
  Node *c = mkn(N_CAST, e->line); c->a = e; c->ty = to;
  return c;
}

static Type *check(Node *e, Type *hint);

static int is_lit(Node *e) {
  if (e->kind == N_INT || e->kind == N_FLOAT) return !(e->kind == N_INT && e->flag);
  if (e->kind == N_UNARY && e->op == P_MINUS) return is_lit(e->a);
  if (e->kind == N_BINARY && e->op != P_EQ && e->op != P_NE && e->op != P_LT && e->op != P_GT &&
      e->op != P_LE && e->op != P_GE && e->op != P_ANDAND && e->op != P_OROR) return is_lit(e->a) && is_lit(e->b);
  return 0;
}
static int is_cmp(int op) { return op == P_EQ || op == P_NE || op == P_LT || op == P_GT || op == P_LE || op == P_GE; }

static int addressable(Node *e) {
  return e->kind == N_NAME || (e->kind == N_UNARY && e->op == P_STAR) || e->kind == N_INDEX || e->kind == N_FIELD;
}

static const char *opstr(int op) {
  switch (op) {
    case P_PLUS: return "+"; case P_MINUS: return "-"; case P_STAR: return "*"; case P_SLASH: return "/";
    case P_PCT: return "%"; case P_AMP: return "&"; case P_PIPE: return "|"; case P_CARET: return "^";
    case P_SHL: return "<<"; case P_SHR: return ">>"; case P_EQ: return "=="; case P_NE: return "!=";
    case P_LT: return "<"; case P_GT: return ">"; case P_LE: return "<="; case P_GE: return ">=";
    case P_ANDAND: return "&&"; case P_OROR: return "||";
  }
  return "?";
}

static void mark_addr(Node *e) {
  if (e->kind == N_NAME && e->var) e->var->addr = 1;
}

static int root_mutable(Node *e) {
  if (e->kind == N_NAME) {
    if (e->var->kind == 2) ky_fail(e->line, "`%s` is bussin (constant), it can not change", e->name);
    return e->var->mut;
  }
  if (e->kind == N_FIELD) return e->flag ? 1 : root_mutable(e->a);
  return 1;
}

/* ---------------------------------------------------------------- expressions */
static Type *check_binary(Node *e, Type *hint) {
  int op = e->op;
  if (op == P_ANDAND || op == P_OROR) {
    Type *tl = check(e->a, 0);
    if (tl->k != TY_BOOL) ky_fail(e->line, "`%s` needs vibes (bools), got %s", opstr(op), ty_name(tl));
    Type *tr = check(e->b, 0);
    if (tr->k != TY_BOOL) ky_fail(e->line, "`%s` needs vibes (bools), got %s", opstr(op), ty_name(tr));
    return T_bool;
  }
  int cmp = is_cmp(op);
  Type *h = cmp ? 0 : hint, *tl, *tr;
  if (is_lit(e->a) && !is_lit(e->b)) {
    tr = check(e->b, h);
    tl = check(e->a, tr);
  } else {
    tl = check(e->a, h);
    tr = check(e->b, (tl->k == TY_PTR && (op == P_PLUS || op == P_MINUS)) ? T_i64 : tl);
  }
  need_value(tl, e->line, "that"); need_value(tr, e->line, "that");
  if (tl->k == TY_PTR && tr->k == TY_INT && (op == P_PLUS || op == P_MINUS)) {
    if (tl->elem->k == TY_VOID) ky_fail(e->line, "can not do math on a pointer to nothin");
    e->b = make_cast(e->b, T_i64);
    e->flag = 1;                       /* pointer arithmetic */
    return tl;
  }
  if ((op == P_SHL || op == P_SHR) && tl->k == TY_INT && tr->k == TY_INT && !ty_eq(tl, tr)) {
    e->b = make_cast(e->b, tl); tr = tl;
  }
  if (!compat(tl, tr))
    ky_fail(e->line, "can not `%s` %s with %s, they are different vibes (use `glowup`)", opstr(op), ty_name(tl), ty_name(tr));
  if (cmp) {
    if (tl->k == TY_INT || tl->k == TY_FLOAT) return T_bool;
    if ((tl->k == TY_BOOL || tl->k == TY_PTR) && (op == P_EQ || op == P_NE)) return T_bool;
    ky_fail(e->line, "can not compare %s with `%s`", ty_name(tl), opstr(op));
  }
  if (tl->k == TY_INT) return tl;
  if (tl->k == TY_FLOAT && (op == P_PLUS || op == P_MINUS || op == P_STAR || op == P_SLASH || op == P_PCT)) return tl;
  if (tl->k == TY_BOOL && (op == P_AMP || op == P_PIPE || op == P_CARET)) return tl;
  ky_fail(e->line, "can not `%s` on %s", opstr(op), ty_name(tl));
  return 0;
}

static Type *check_cast(Node *e) {
  Type *tt = e->ty;
  check_type(tt, e->line, 0);
  Type *ft = check(e->a, (tt->k == TY_INT || tt->k == TY_FLOAT) ? tt : 0);
  need_value(ft, e->line, "that");
  int fk = ft->k, tk = tt->k;
  int ok = (fk == tk && (fk != TY_STRUCT || ty_eq(ft, tt))) ||
           (fk == TY_INT && tk == TY_FLOAT) || (fk == TY_FLOAT && tk == TY_INT) ||
           (fk == TY_BOOL && tk == TY_INT) || (fk == TY_INT && tk == TY_BOOL) ||
           (fk == TY_PTR && tk == TY_INT) || (fk == TY_INT && tk == TY_PTR);
  if (!ok) ky_fail(e->line, "can not glowup %s into %s", ty_name(ft), ty_name(tt));
  return tt;
}

static Type *check_builtin(Node *e, Type *hint) {
  (void)hint;
  switch (e->idx) {
    case B_YAP: case B_MUTTER:
      for (int i = 0; i < e->n; i++) {
        Type *t = check(e->list[i], 0);
        need_value(t, e->list[i]->line, "that");
        if (t->k == TY_STRUCT && t->sd != SD_yap) ky_fail(e->list[i]->line, "yap can not print %s directly, print its fields", ty_name(t));
      }
      return T_void;
    case B_SPIT: {
      if (e->n != 1) ky_fail(e->line, "`spit` takes one npc");
      Type *t = check(e->list[0], T_u8);
      if (!ty_eq(t, T_u8)) ky_fail(e->line, "`spit` prints an npc (byte), got %s", ty_name(t));
      return T_void;
    }
    case B_CHONK: {
      if (e->n != 1 || e->list[0]->kind != N_TYPEARG) ky_fail(e->line, "usage: chonk(Type)");
      check_type(e->list[0]->ty, e->line, 0);
      return T_i64;
    }
    case B_RENT: {
      if (e->n != 2 || e->list[0]->kind != N_TYPEARG) ky_fail(e->line, "usage: rent(Type, count)");
      Type *t = e->list[0]->ty;
      check_type(t, e->line, 0);
      Type *ct = check(e->list[1], T_i64);
      if (ct->k != TY_INT) ky_fail(e->line, "need an int here, got %s", ty_name(ct));
      e->list[1] = make_cast(e->list[1], T_i64);
      return ptr_to(t);
    }
    case B_EVICT: {
      if (e->n != 1) ky_fail(e->line, "usage: evict(pointer)");
      Type *t = check(e->list[0], 0);
      if (t->k != TY_PTR) ky_fail(e->line, "`evict` frees a pointer, got %s", ty_name(t));
      return T_void;
    }
    case B_OHIO: {
      if (e->n != 1) ky_fail(e->line, "usage: ohio(\"message\")");
      Type *t = check(e->list[0], T_yap);
      if (!ty_eq(t, T_yap)) ky_fail(e->line, "`ohio` wants a yap message, got %s", ty_name(t));
      return T_void;
    }
  }
  return T_void;
}

static Type *check_call(Node *e) {
  Func *f = find_fn(e->name);
  if (!f) ky_fail(e->line, "no cook called `%s`, you are cooked", e->name);
  e->fn = f;
  if (e->n < f->np || (e->n > f->np && !f->variadic))
    ky_fail(e->line, "`%s` wants %d args but got %d", e->name, f->np, e->n);
  for (int i = 0; i < e->n; i++) {
    if (i < f->np) {
      Type *t = check(e->list[i], f->params[i]->ty);
      need_value(t, e->list[i]->line, "that");
      Buf b = {0}; bf(&b, "arg %d of `%s`", i + 1, e->name);
      coerce(t, f->params[i]->ty, e->list[i]->line, b.p);
    } else {                           /* C varargs promotions */
      Type *t = check(e->list[i], 0);
      need_value(t, e->list[i]->line, "that");
      if (ty_eq(t, T_yap)) ky_fail(e->list[i]->line, "pass `s.ptr` to C functions, not a whole yap string");
      if (t->k == TY_STRUCT) ky_fail(e->list[i]->line, "can not pass a struct to a C vararg");
      if ((t->k == TY_INT && t->bits < 32) || t->k == TY_BOOL) e->list[i] = make_cast(e->list[i], T_i32);
      else if (t->k == TY_FLOAT && t->bits == 32) e->list[i] = make_cast(e->list[i], T_f64);
    }
  }
  return f->ret;
}

static Type *check(Node *e, Type *hint) {
  Type *t = 0;
  switch (e->kind) {
    case N_INT:
      if (e->flag) { t = T_u8; break; }
      if (hint && hint->k == TY_INT) { t = hint; break; }
      if (hint && hint->k == TY_FLOAT) {          /* int literal in a float spot becomes a float literal */
        Buf b = {0}; bputu(&b, e->u); bputs(&b, ".0");
        e->kind = N_FLOAT; e->f = (double)e->u; e->name = b.p; e->len = (int)b.n;
        t = hint; break;
      }
      t = e->u > 0x7FFFFFFFu ? T_i64 : T_i32; break;
    case N_FLOAT: t = (hint && hint->k == TY_FLOAT) ? hint : T_f64; break;
    case N_STR: t = T_yap; break;
    case N_BOOL: t = T_bool; break;
    case N_NADA: t = (hint && hint->k == TY_PTR) ? hint : ptr_to(T_void); break;
    case N_NAME: {
      Var *v = lookup(e->name);
      if (!v) ky_fail(e->line, "`%s` is not a thing here, no cap", e->name);
      e->var = v; t = v->ty; break;
    }
    case N_UNARY: {
      int op = e->op;
      if (op == P_AMP) {
        Type *a = check(e->a, 0);
        if (!addressable(e->a)) ky_fail(e->line, "that is not something you can point at or assign to");
        mark_addr(e->a);
        t = ptr_to(a); break;
      }
      if (op == P_STAR) {
        Type *a = check(e->a, 0);
        if (a->k != TY_PTR || a->elem->k == TY_VOID) ky_fail(e->line, "can not deref %s, it is not a pointer to something", ty_name(a));
        t = a->elem; break;
      }
      Type *a = check(e->a, (op == P_MINUS || op == P_TILDE) ? hint : 0);
      need_value(a, e->line, "that");
      if (op == P_MINUS) {
        if (a->k != TY_INT && a->k != TY_FLOAT) ky_fail(e->line, "can not negate %s", ty_name(a));
      } else if (op == P_BANG) {
        if (a->k != TY_BOOL) ky_fail(e->line, "`!` needs a vibe (bool), got %s", ty_name(a));
      } else if (a->k != TY_INT) ky_fail(e->line, "`~` needs an int, got %s", ty_name(a));
      t = a; break;
    }
    case N_BINARY: t = check_binary(e, hint); break;
    case N_CALL: t = check_call(e); break;
    case N_BUILTIN: t = check_builtin(e, hint); break;
    case N_TYPEARG: ky_fail(e->line, "a type is not a value here"); break;
    case N_INDEX: {
      Type *bt = check(e->a, 0);
      Type *et;
      if (ty_eq(bt, T_yap)) { e->flag = 1; et = T_u8; }
      else if (bt->k != TY_PTR || bt->elem->k == TY_VOID) ky_fail(e->line, "can not index %s", ty_name(bt));
      else et = bt->elem;
      Type *it = check(e->b, T_i64);
      if (it->k != TY_INT) ky_fail(e->line, "need an int here, got %s", ty_name(it));
      e->b = make_cast(e->b, T_i64);
      t = et; break;
    }
    case N_FIELD: {
      Type *bt = check(e->a, 0);
      StructDecl *sd;
      if (bt->k == TY_PTR && bt->elem->k == TY_STRUCT) { sd = bt->elem->sd; e->flag = 1; }
      else if (bt->k == TY_STRUCT) sd = bt->sd;
      else ky_fail(e->line, "%s has no fields", ty_name(bt));
      int found = -1;
      for (int i = 0; i < sd->nf; i++) if (ky_streq(sd->fname[i], e->name)) { found = i; break; }
      if (found < 0) ky_fail(e->line, "`%s` has no field `%s`", sd->name, e->name);
      e->sd = sd; e->idx = found; t = sd->ftype[found]; break;
    }
    case N_CAST: t = check_cast(e); break;
    case N_STRUCTLIT: {
      StructDecl *sd = find_struct(e->name);
      if (!sd || sd == SD_yap) ky_fail(e->line, "no struct called `%s`, that type is ohio", e->name);
      e->sd = sd; e->ix = (int *)ky_alloc(sizeof(int) * (size_t)(e->n + 1));
      for (int i = 0; i < e->n; i++) {
        for (int q = 0; q < i; q++) if (ky_streq(e->names[q], e->names[i])) ky_fail(e->line, "field `%s` set twice", e->names[i]);
        int found = -1;
        for (int k = 0; k < sd->nf; k++) if (ky_streq(sd->fname[k], e->names[i])) { found = k; break; }
        if (found < 0) ky_fail(e->line, "`%s` has no field `%s`", sd->name, e->names[i]);
        e->ix[i] = found;
        Type *ft = sd->ftype[found];
        Type *vt = check(e->list[i], ft);
        need_value(vt, e->line, "that");
        Buf b = {0}; bf(&b, "field `%s`", e->names[i]);
        coerce(vt, ft, e->line, b.p);
      }
      t = struct_ty(sd); break;
    }
    default: ky_fail(e->line, "internal: bad expression node %d", e->kind);
  }
  e->ty = t;
  return t;
}

/* ---------------------------------------------------------------- statements */
static void check_block(Node *b, int newscope) {
  if (newscope) { push_scope(); bdepth++; }
  for (int i = 0; i < b->n; i++) {
    Node *s = b->list[i];
    switch (s->kind) {
      case N_LET: {
        Var *v = s->var;
        if (s->ty) check_type(s->ty, s->line, 0);
        Type *t;
        if (s->a) {
          t = check(s->a, s->ty);
          need_value(t, s->line, "this call");
          if (s->ty) {
            Buf bb = {0}; bf(&bb, "`%s` initializer", v->name);
            coerce(t, s->ty, s->line, bb.p);
            t = s->ty;
          } else if (t->k == TY_PTR && t->elem->k == TY_VOID) ky_fail(s->line, "`%s` is just `nada`, give it a type like `: *rizz`", v->name);
        } else t = s->ty;
        v->ty = t; s->ty = t;
        declare(v);
        break;
      }
      case N_ASSIGN: {
        Type *tt = check(s->a, 0);
        if (!addressable(s->a)) ky_fail(s->line, "that is not something you can point at or assign to");
        if (!root_mutable(s->a)) {
          Node *nm = s->a;
          while (nm->kind != N_NAME) nm = nm->a;
          ky_fail(s->line, "`%s` is lowkey (immutable), use `highkey` if it needs to change", nm->name);
        }
        Type *t = check(s->b, tt);
        need_value(t, s->line, "this call");
        coerce(t, tt, s->line, "assigned value");
        break;
      }
      case N_IF:
        for (int k = 0; k < s->n; k++) {
          Node *arm = s->list[k];
          Type *ct = check(arm->a, 0);
          if (ct->k != TY_BOOL) ky_fail(arm->a->line, "`sus` needs a vibe (bool) but got %s", ty_name(ct));
          check_block(arm->b, 1);
        }
        if (s->c) check_block(s->c, 1);
        break;
      case N_WHILE: {
        Type *ct = check(s->a, 0);
        if (ct->k != TY_BOOL) ky_fail(s->a->line, "`grind` needs a vibe (bool) but got %s", ty_name(ct));
        loops++; check_block(s->b, 1); loops--;
        break;
      }
      case N_LOOP: loops++; check_block(s->b, 1); loops--; break;
      case N_FOR: {
        Type *lt, *ht;
        if (is_lit(s->a) && !is_lit(s->b)) { ht = check(s->b, 0); lt = check(s->a, ht); }
        else { lt = check(s->a, 0); ht = check(s->b, lt); }
        if (lt->k != TY_INT || !ty_eq(ht, lt))
          ky_fail(s->line, "`mog` range needs two ints of the same type, got %s and %s", ty_name(lt), ty_name(ht));
        push_scope();
        s->var->ty = lt; s->var->mut = 0; declare(s->var);
        loops++; check_block(s->c, 1); loops--;
        pop_scope();
        break;
      }
      case N_BREAK: if (!loops) ky_fail(s->line, "`ghost` only works inside a loop"); break;
      case N_CONTINUE: if (!loops) ky_fail(s->line, "`ratio` only works inside a loop"); break;
      case N_RET: {
        Type *rt = CF->main_void ? T_i32 : CF->ret;
        s->ndefer = CF->ndefers;
        if (!s->a) {
          if (rt->k != TY_VOID && !CF->main_void) ky_fail(s->line, "`yeet` needs a %s here", ty_name(rt));
        } else {
          if (CF->ret->k == TY_VOID) ky_fail(s->line, "this cook returns `nothin`, so `yeet` can not carry a value");
          Type *t = check(s->a, rt);
          coerce(t, rt, s->line, "`yeet` value");
        }
        break;
      }
      case N_DEFER: {
        if (bdepth != 0) ky_fail(s->line, "`later` only works at the top level of a cook, not inside sus/grind/mog");
        check(s->a, 0);
        Node **nd = (Node **)ky_alloc(sizeof(Node *) * (size_t)(CF->ndefers + 1));
        if (CF->ndefers) ky_memcpy_(nd, CF->defers, sizeof(Node *) * (size_t)CF->ndefers);
        nd[CF->ndefers++] = s->a; CF->defers = nd;
        break;
      }
      case N_EXPR: check(s->a, 0); break;
      default: ky_fail(s->line, "internal: bad statement node %d", s->kind);
    }
  }
  if (newscope) { bdepth--; pop_scope(); }
}

static int const_shape(Node *e) {
  if (e->kind == N_INT || e->kind == N_FLOAT || e->kind == N_BOOL || e->kind == N_STR) return 1;
  if (e->kind == N_UNARY && e->op == P_MINUS) return (e->a->kind == N_INT && !e->a->flag) || e->a->kind == N_FLOAT;
  return 0;
}

void ky_sema(Program *p) {
  PR = p; loops = bdepth = idc = nsv = nsm = 0;
  for (int i = 0; i < p->nstructs; i++)
    for (int k = 0; k < p->structs[i]->nf; k++) check_type(p->structs[i]->ftype[k], p->structs[i]->line, 0);
  for (int i = 0; i < p->nfuncs; i++) {
    Func *f = p->funcs[i];
    for (int k = 0; k < i; k++) if (ky_streq(p->funcs[k]->name, f->name)) ky_fail(f->line, "`%s` is already defined", f->name);
    for (int k = 0; k < f->np; k++) check_type(f->params[k]->ty, f->line, 0);
    check_type(f->ret, f->line, 1);
    if (!f->is_extern && ky_streq(f->name, "main")) {
      f->is_main = 1;
      if (f->np) ky_fail(f->line, "`main` takes no params (yet)");
      if (f->ret->k != TY_VOID && !ty_eq(f->ret, T_i32)) ky_fail(f->line, "`main` must return `rizz` or `nothin`");
      f->main_void = f->ret->k == TY_VOID;
    }
  }
  for (int i = 0; i < p->nconsts; i++) {
    Var *v = p->consts[i];
    for (int k = 0; k < i; k++) if (ky_streq(p->consts[k]->name, v->name)) ky_fail(v->cinit->line, "`%s` already bussin", v->name);
    check_type(v->ty, v->cinit->line, 0);
    Type *t = check(v->cinit, v->ty);
    if (!const_shape(v->cinit) || !ty_eq(t, v->ty))
      ky_fail(v->cinit->line, "`bussin %s` needs a plain literal of type %s", v->name, ty_name(v->ty));
    v->id = ++idc;
  }
  Func *m = find_fn("main");
  if (!m || m->is_extern) ky_fail(0, "no `cook main()` found, the vibe has no entry point");
  for (int i = 0; i < p->nfuncs; i++) {
    Func *f = p->funcs[i];
    if (f->is_extern) continue;
    CF = f; loops = bdepth = 0; nsv = nsm = 0;
    push_scope();
    for (int k = 0; k < f->np; k++) declare(f->params[k]);
    check_block(f->body, 0);
    pop_scope();
  }
  ky_nvars = idc;
}
