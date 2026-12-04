"""kirky code generator: AST -> textual LLVM IR (opaque pointers, LLVM 15+)."""
import struct as _struct
import sys

from .lexer import KirkyError
from .parser import (BOOL, F32, F64, I32, I64, STR, TYPES, U8, VOID, N)

PTR_U8 = ('ptr', U8)
PTR_VOID = ('ptr', VOID)
WIN = sys.platform == 'win32'

REV = {v: k for k, v in TYPES.items()}
CMP_I = {'==': 'eq', '!=': 'ne', '<': 'lt', '>': 'gt', '<=': 'le', '>=': 'ge'}
CMP_F = {'==': 'oeq', '!=': 'une', '<': 'olt', '>': 'ogt', '<=': 'ole', '>=': 'oge'}
ARITH = {'+', '-', '*', '/', '%', '&', '|', '^', '<<', '>>'}


def tname(t):
    if t in REV:
        return REV[t]
    if t[0] == 'ptr':
        return '*' + tname(t[1])
    if t[0] == 'struct':
        return t[1]
    return str(t)


def llt(t):
    k = t[0]
    if k == 'int':
        return f'i{t[1]}'
    if k == 'f':
        return 'double' if t[1] == 64 else 'float'
    if k == 'bool':
        return 'i1'
    if k == 'void':
        return 'void'
    if k == 'ptr':
        return 'ptr'
    return '%yap' if t[1] == 'yap' else f'%ky.{t[1]}'


def zero(t):
    k = t[0]
    return {'int': '0', 'f': '0.0', 'bool': 'false', 'ptr': 'null'}.get(k, 'zeroinitializer')


def fconst(v, bits):
    if bits == 32:
        v = _struct.unpack('>f', _struct.pack('>f', v))[0]
    return '0x%016X' % _struct.unpack('>Q', _struct.pack('>d', v))[0]


def cbytes(b):
    return ''.join(chr(c) if 32 <= c < 127 and c not in (34, 92) else '\\%02X' % c for c in b)


def compat(a, b):
    return a == b or (a[0] == 'ptr' and b[0] == 'ptr' and (a[1] == VOID or b[1] == VOID))


def is_lit(e):
    if e.kind in ('int', 'float'):
        return True
    if e.kind == 'unary' and e.op == '-':
        return is_lit(e.e)
    if e.kind == 'binary' and e.op in ARITH:
        return is_lit(e.l) and is_lit(e.r)
    return False


class Gen:
    def __init__(self, items):
        self.items = items
        self.structs = {'yap': [('ptr', PTR_U8), ('len', I64)]}
        self.funcs = {}          # name -> (params[types], ret, variadic, llname, is_extern)
        self.consts = {}         # name -> type
        self.glob = []
        self.strs = {}
        self.rt = {}             # runtime declares
        self.user_decl = set()
        self.defs = []

    def err(self, line, msg):
        raise KirkyError(msg, line)

    # ------------------------------------------------------------ module
    def generate(self):
        for it in self.items:
            if it.kind == 'struct':
                if it.name in self.structs or it.name in TYPES:
                    self.err(it.line, f'struct `{it.name}` already exists')
                self.structs[it.name] = it.fields
        for name, fields in self.structs.items():
            seen = set()
            for f, ft in fields:
                if f in seen:
                    self.err(0, f'field `{f}` twice in `{name}`')
                seen.add(f)
                self.check_type(ft, 0)
        for it in self.items:
            if it.kind in ('extern', 'fn'):
                if it.name in self.funcs:
                    self.err(it.line, f'`{it.name}` is already defined')
                for pn, pt in it.params:
                    self.check_type(pt, it.line, allow_void=False)
                self.check_type(it.ret, it.line)
                if it.kind == 'extern':
                    self.user_decl.add(it.name)
                    self.funcs[it.name] = ([p[1] for p in it.params], it.ret, it.variadic, it.name, True)
                else:
                    ll = 'main' if it.name == 'main' else f'ky.{it.name}'
                    ret = it.ret
                    if it.name == 'main':
                        if it.params:
                            self.err(it.line, '`main` takes no params (yet)')
                        if ret not in (VOID, I32):
                            self.err(it.line, '`main` must return `rizz` or `nothin`')
                    self.funcs[it.name] = ([p[1] for p in it.params], ret, False, ll, False)
            elif it.kind == 'const':
                self.gen_const(it)
        if 'main' not in self.funcs or self.funcs['main'][4]:
            self.err(0, 'no `cook main()` found, the vibe has no entry point')
        for it in self.items:
            if it.kind == 'fn':
                self.gen_fn(it)
        return self.module_text()

    def module_text(self):
        out = ['; kirky -> LLVM IR', '']
        for name, fields in self.structs.items():
            if name != 'yap':
                out.append(f'%ky.{name} = type {{ {", ".join(llt(t) for _, t in fields)} }}')
        out.append('%yap = type { ptr, i64 }')
        out.append('')
        out += self.glob
        out.append('')
        for it in self.items:
            if it.kind == 'extern':
                ps = [llt(p[1]) for p in it.params] + (['...'] if it.variadic else [])
                out.append(f'declare {llt(it.ret)} @{it.name}({", ".join(ps)})')
        out += [d for n, d in self.rt.items() if n not in self.user_decl]
        out.append('')
        out += self.defs
        return '\n'.join(out) + '\n'

    def need(self, name, decl):
        self.rt.setdefault(name, decl)

    def check_type(self, t, line, allow_void=True):
        if t[0] == 'struct' and t[1] not in self.structs:
            self.err(line, f'no struct called `{t[1]}`, that type is ohio')
        if t[0] == 'ptr':
            self.check_type(t[1], line)
        if t == VOID and not allow_void:
            self.err(line, '`nothin` is not a value type')

    def str_global(self, b, name=None):
        if b not in self.strs:
            nm = f'@.str.{len(self.strs)}'
            self.strs[b] = nm
            self.glob.append(f'{nm} = private unnamed_addr constant [{len(b) + 1} x i8] c"{cbytes(b)}\\00"')
        return self.strs[b]

    def str_const(self, b):
        return f'{{ ptr {self.str_global(b)}, i64 {len(b)} }}'

    def gen_const(self, it):
        self.check_type(it.type, it.line, allow_void=False)
        e = it.expr
        neg = False
        if e.kind == 'unary' and e.op == '-':
            neg, e = True, e.e
        t = it.type
        if e.kind == 'int' and t[0] == 'int':
            v = str(-e.val if neg else e.val)
        elif e.kind in ('int', 'float') and t[0] == 'f':
            v = fconst(float(-e.val if neg else e.val), t[1])
        elif e.kind == 'bool' and t == BOOL and not neg:
            v = 'true' if e.val else 'false'
        elif e.kind == 'str' and t == STR and not neg:
            v = self.str_const(e.val)
        elif e.kind == 'char' and t == U8 and not neg:
            v = str(e.val)
        else:
            self.err(it.line, f'`bussin {it.name}` needs a plain literal of type {tname(t)}')
        if it.name in self.consts:
            self.err(it.line, f'`{it.name}` already bussin')
        self.consts[it.name] = t
        self.glob.append(f'@ky.k.{it.name} = internal constant {llt(t)} {v}')

    # ------------------------------------------------------------ function state
    def tmp(self):
        self.n += 1
        return f'%t{self.n}'

    def lbl(self, base='L'):
        self.n += 1
        return f'{base}{self.n}'

    def emit(self, s):
        if self.term:
            self.place(self.lbl('dead'))
        self.body.append('  ' + s)

    def emit_term(self, s):
        self.emit(s)
        self.term = True

    def place(self, label):
        self.body.append(f'{label}:')
        self.term = False
        self.cur = label

    def start(self, label):
        if not self.term:
            self.emit_term(f'br label %{label}')
        self.place(label)

    def alloca(self, t, name='tmp'):
        self.n += 1
        nm = f'%v{self.n}.{name}'
        self.allocas.append(f'  {nm} = alloca {llt(t)}')
        return nm

    def push_scope(self):
        self.scopes.append({})

    def pop_scope(self):
        self.scopes.pop()

    def lookup(self, name):
        for s in reversed(self.scopes):
            if name in s:
                return s[name]
        return None

    def gen_fn(self, fn):
        params, ret, _, ll, _ = self.funcs[fn.name]
        self.n, self.body, self.allocas, self.term = 0, [], [], False
        self.scopes, self.loops, self.defers, self.depth = [{}], [], [], 0
        self.fn = fn
        self.main_void = (fn.name == 'main' and ret == VOID)
        self.ret = I32 if self.main_void else ret
        self.place('L0')
        self.push_scope()
        sig = []
        for i, (pn, pt) in enumerate(fn.params):
            sig.append(f'{llt(pt)} %arg.{i}')
            a = self.alloca(pt, pn)
            self.emit(f'store {llt(pt)} %arg.{i}, ptr {a}')
            self.scopes[-1][pn] = (pt, a, True)
        self.gen_block(fn.body, new_scope=False)
        if not self.term:
            self.run_defers()
            self.emit_ret_default()
        self.pop_scope()
        head = f'define {llt(self.ret)} @{ll}({", ".join(sig)}) {{'
        self.defs += [head, 'entry:'] + self.allocas + ['  br label %L0'] + self.body + ['}', '']

    def emit_ret_default(self):
        if self.ret == VOID:
            self.emit_term('ret void')
        else:
            self.emit_term(f'ret {llt(self.ret)} {zero(self.ret)}')

    def run_defers(self):
        for d in reversed(self.defers):
            self.gen_expr(d.expr)

    # ------------------------------------------------------------ statements
    def gen_block(self, stmts, new_scope=True):
        if new_scope:
            self.push_scope()
            self.depth += 1
        for s in stmts:
            getattr(self, 's_' + s.kind)(s)
        if new_scope:
            self.depth -= 1
            self.pop_scope()

    def need_value(self, t, line, what='that'):
        if t == VOID:
            self.err(line, f'{what} returns `nothin`, there is no value to use')

    def coerce(self, t, v, target, line, what='value'):
        if compat(t, target):
            return v
        self.err(line, f'{what} is {tname(t)} but {tname(target)} was expected, '
                       f'convert it with `glowup {tname(target)}`')

    def s_let(self, s):
        if s.type is not None:
            self.check_type(s.type, s.line, allow_void=False)
        if s.init is not None:
            t, v = self.gen_expr(s.init, s.type)
            self.need_value(t, s.line, 'this call')
            if s.type is not None:
                v = self.coerce(t, v, s.type, s.line, f'`{s.name}` initializer')
                t = s.type
            elif t == PTR_VOID:
                self.err(s.line, f'`{s.name}` is just `nada`, give it a type like `: *rizz`')
        else:
            t, v = s.type, zero(s.type)
        a = self.alloca(t, s.name)
        self.emit(f'store {llt(t)} {v}, ptr {a}')
        self.scopes[-1][s.name] = (t, a, s.mut)

    def root_mutable(self, e):
        if e.kind == 'name':
            sym = self.lookup(e.name)
            if sym is None:
                if e.name in self.consts:
                    self.err(e.line, f'`{e.name}` is bussin (constant), it can not change')
                self.err(e.line, f'`{e.name}` is not a thing here, no cap')
            return sym[2]
        if e.kind == 'field':
            bt = self.type_of_ptr_base(e.e)
            return True if bt else self.root_mutable(e.e)
        return True

    def type_of_ptr_base(self, e):
        """True if e evaluates to a pointer (field access auto-derefs)."""
        saved = (list(self.body), list(self.allocas), self.n, self.term, self.cur)
        try:
            t, _ = self.gen_expr(e)
        finally:
            self.body[:], self.allocas[:], self.n, self.term, self.cur = saved[0], saved[1], saved[2], saved[3], saved[4]
        return t[0] == 'ptr'

    def s_assign(self, s):
        if not self.root_mutable(s.target):
            nm = s.target
            while nm.kind != 'name':
                nm = nm.e
            self.err(s.line, f'`{nm.name}` is lowkey (immutable), use `highkey` if it needs to change')
        tt, addr = self.gen_addr(s.target)
        if s.op == '=':
            t, v = self.gen_expr(s.value, tt)
        else:
            e = N('binary', s.line, op=s.op[:-1], l=s.target, r=s.value)
            t, v = self.gen_expr(e, tt)
        self.need_value(t, s.line, 'this call')
        v = self.coerce(t, v, tt, s.line, 'assigned value')
        self.emit(f'store {llt(tt)} {v}, ptr {addr}')

    def cond(self, e, what):
        t, v = self.gen_expr(e)
        if t != BOOL:
            self.err(e.line, f'`{what}` needs a vibe (bool) but got {tname(t)}')
        return v

    def s_if(self, s):
        end = self.lbl('endif')
        for c, blk in s.branches:
            v = self.cond(c, 'sus')
            yes, no = self.lbl('yes'), self.lbl('no')
            self.emit_term(f'br i1 {v}, label %{yes}, label %{no}')
            self.place(yes)
            self.gen_block(blk)
            if not self.term:
                self.emit_term(f'br label %{end}')
            self.place(no)
        if s.els is not None:
            self.gen_block(s.els)
        if not self.term:
            self.emit_term(f'br label %{end}')
        self.place(end)

    def s_while(self, s):
        head, body, end = self.lbl('wh'), self.lbl('wb'), self.lbl('we')
        self.start(head)
        v = self.cond(s.cond, 'grind')
        self.emit_term(f'br i1 {v}, label %{body}, label %{end}')
        self.place(body)
        self.loops.append((end, head))
        self.gen_block(s.body)
        self.loops.pop()
        if not self.term:
            self.emit_term(f'br label %{head}')
        self.place(end)

    def s_loop(self, s):
        head, end = self.lbl('lk'), self.lbl('le')
        self.start(head)
        self.loops.append((end, head))
        self.gen_block(s.body)
        self.loops.pop()
        if not self.term:
            self.emit_term(f'br label %{head}')
        self.place(end)

    def s_for(self, s):
        if is_lit(s.lo) and not is_lit(s.hi):
            ht, hv = self.gen_expr(s.hi)
            lt, lv = self.gen_expr(s.lo, ht)
        else:
            lt, lv = self.gen_expr(s.lo)
            ht, hv = self.gen_expr(s.hi, lt)
        if lt[0] != 'int' or ht != lt:
            self.err(s.line, f'`mog` range needs two ints of the same type, got {tname(lt)} and {tname(ht)}')
        self.push_scope()
        a = self.alloca(lt, s.var)
        self.emit(f'store {llt(lt)} {lv}, ptr {a}')
        self.scopes[-1][s.var] = (lt, a, False)
        head, body, step, end = self.lbl('fh'), self.lbl('fb'), self.lbl('fs'), self.lbl('fe')
        self.start(head)
        cur = self.tmp()
        self.emit(f'{cur} = load {llt(lt)}, ptr {a}')
        c = self.tmp()
        sg = 's' if lt[2] else 'u'
        rel = ('le' if s.inclusive else 'lt')
        self.emit(f'{c} = icmp {sg}{rel} {llt(lt)} {cur}, {hv}')
        self.emit_term(f'br i1 {c}, label %{body}, label %{end}')
        self.place(body)
        self.loops.append((end, step))
        self.gen_block(s.body)
        self.loops.pop()
        self.start(step)
        cur = self.tmp()
        self.emit(f'{cur} = load {llt(lt)}, ptr {a}')
        nx = self.tmp()
        self.emit(f'{nx} = add {llt(lt)} {cur}, 1')
        self.emit(f'store {llt(lt)} {nx}, ptr {a}')
        self.emit_term(f'br label %{head}')
        self.place(end)
        self.pop_scope()

    def s_break(self, s):
        if not self.loops:
            self.err(s.line, '`ghost` only works inside a loop')
        self.emit_term(f'br label %{self.loops[-1][0]}')

    def s_continue(self, s):
        if not self.loops:
            self.err(s.line, '`ratio` only works inside a loop')
        self.emit_term(f'br label %{self.loops[-1][1]}')

    def s_ret(self, s):
        if s.expr is None:
            if self.ret != VOID and not self.main_void:
                self.err(s.line, f'`yeet` needs a {tname(self.ret)} here')
            self.run_defers()
            if self.main_void:
                self.emit_term('ret i32 0')
            else:
                self.emit_term('ret void')
            return
        if self.ret == VOID:
            self.err(s.line, 'this cook returns `nothin`, so `yeet` can not carry a value')
        t, v = self.gen_expr(s.expr, self.ret)
        v = self.coerce(t, v, self.ret, s.line, '`yeet` value')
        self.run_defers()
        self.emit_term(f'ret {llt(self.ret)} {v}')

    def s_defer(self, s):
        if self.depth != 0:
            self.err(s.line, '`later` only works at the top level of a cook, not inside sus/grind/mog')
        self.defers.append(s)

    def s_expr(self, s):
        self.gen_expr(s.expr)

    # ------------------------------------------------------------ lvalues
    def gen_addr(self, e):
        k = e.kind
        if k == 'name':
            sym = self.lookup(e.name)
            if sym:
                return sym[0], sym[1]
            if e.name in self.consts:
                return self.consts[e.name], f'@ky.k.{e.name}'
            self.err(e.line, f'`{e.name}` is not a thing here, no cap')
        if k == 'unary' and e.op == '*':
            t, v = self.gen_expr(e.e)
            if t[0] != 'ptr' or t[1] == VOID:
                self.err(e.line, f'can not deref {tname(t)}, it is not a pointer to something')
            return t[1], v
        if k == 'index':
            bt, bv = self.gen_expr(e.e)
            if bt == STR:
                bt, bv = PTR_U8, self.extract(bt, bv, 0)
            if bt[0] != 'ptr' or bt[1] == VOID:
                self.err(e.line, f'can not index {tname(bt)}')
            it, iv = self.gen_expr(e.i, I64)
            iv = self.to_i64(it, iv, e.line)
            g = self.tmp()
            self.emit(f'{g} = getelementptr {llt(bt[1])}, ptr {bv}, i64 {iv}')
            return bt[1], g
        if k == 'field':
            return self.field_addr(e)
        self.err(e.line, 'that is not something you can point at or assign to')

    def extract(self, t, v, idx):
        r = self.tmp()
        self.emit(f'{r} = extractvalue {llt(t)} {v}, {idx}')
        return r

    def field_index(self, st, name, line):
        for i, (f, ft) in enumerate(self.structs[st]):
            if f == name:
                return i, ft
        self.err(line, f'`{st}` has no field `{name}`')

    def field_addr(self, e):
        bt = self.expr_type_quiet(e.e)
        if bt[0] == 'ptr' and bt[1][0] == 'struct':
            _, base = self.gen_expr(e.e)
            st = bt[1][1]
        elif bt[0] == 'struct':
            _, base = self.gen_addr(e.e)
            st = bt[1]
        else:
            self.err(e.line, f'{tname(bt)} has no fields')
        i, ft = self.field_index(st, e.name, e.line)
        g = self.tmp()
        self.emit(f'{g} = getelementptr {llt(("struct", st))}, ptr {base}, i32 0, i32 {i}')
        return ft, g

    def expr_type_quiet(self, e):
        """type of e without leaving any code behind"""
        saved = (list(self.body), list(self.allocas), self.n, self.term, self.cur)
        try:
            t, _ = self.gen_expr(e)
        finally:
            self.body[:], self.allocas[:], self.n, self.term, self.cur = saved[0], saved[1], saved[2], saved[3], saved[4]
        return t

    def addressable(self, e):
        if e.kind == 'name':
            return True
        if e.kind == 'unary':
            return e.op == '*'
        if e.kind == 'index':
            return True
        if e.kind == 'field':
            return True
        return False

    # ------------------------------------------------------------ expressions
    def gen_expr(self, e, hint=None):
        return getattr(self, 'x_' + e.kind)(e, hint)

    def x_int(self, e, hint):
        if hint and hint[0] == 'int':
            return hint, str(e.val)
        if hint and hint[0] == 'f':
            return hint, fconst(float(e.val), hint[1])
        if e.val > 0x7FFFFFFF:
            return I64, str(e.val)
        return I32, str(e.val)

    def x_float(self, e, hint):
        t = hint if hint and hint[0] == 'f' else F64
        return t, fconst(e.val, t[1])

    def x_char(self, e, hint):
        return U8, str(e.val)

    def x_bool(self, e, hint):
        return BOOL, 'true' if e.val else 'false'

    def x_nada(self, e, hint):
        return (hint if hint and hint[0] == 'ptr' else PTR_VOID), 'null'

    def x_str(self, e, hint):
        return STR, self.str_const(e.val)

    def x_name(self, e, hint):
        t, a = self.gen_addr(e)
        r = self.tmp()
        self.emit(f'{r} = load {llt(t)}, ptr {a}')
        return t, r

    def x_typearg(self, e, hint):
        self.err(e.line, 'a type is not a value here')

    def x_index(self, e, hint):
        t, a = self.gen_addr(e)
        r = self.tmp()
        self.emit(f'{r} = load {llt(t)}, ptr {a}')
        return t, r

    def x_field(self, e, hint):
        bt = self.expr_type_quiet(e.e)
        if (bt[0] == 'struct' and not self.addressable(e.e)) or bt == STR and e.e.kind == 'str':
            t, v = self.gen_expr(e.e)
            i, ft = self.field_index(t[1], e.name, e.line)
            return ft, self.extract(t, v, i)
        t, a = self.field_addr(e)
        r = self.tmp()
        self.emit(f'{r} = load {llt(t)}, ptr {a}')
        return t, r

    def x_structlit(self, e, hint):
        if e.name not in self.structs or e.name == 'yap':
            self.err(e.line, f'no struct called `{e.name}`, that type is ohio')
        st = ('struct', e.name)
        a = self.alloca(st, e.name)
        self.emit(f'store {llt(st)} zeroinitializer, ptr {a}')
        seen = set()
        for f, fe, ln in e.fields:
            if f in seen:
                self.err(ln, f'field `{f}` set twice')
            seen.add(f)
            i, ft = self.field_index(e.name, f, ln)
            t, v = self.gen_expr(fe, ft)
            v = self.coerce(t, v, ft, ln, f'field `{f}`')
            g = self.tmp()
            self.emit(f'{g} = getelementptr {llt(st)}, ptr {a}, i32 0, i32 {i}')
            self.emit(f'store {llt(ft)} {v}, ptr {g}')
        r = self.tmp()
        self.emit(f'{r} = load {llt(st)}, ptr {a}')
        return st, r

    def x_unary(self, e, hint):
        op = e.op
        if op == '&':
            t, a = self.gen_addr(e.e)
            return ('ptr', t), a
        if op == '*':
            t, a = self.gen_addr(e)
            r = self.tmp()
            self.emit(f'{r} = load {llt(t)}, ptr {a}')
            return t, r
        t, v = self.gen_expr(e.e, hint if op in '-~' else None)
        self.need_value(t, e.line)
        r = self.tmp()
        if op == '-':
            if t[0] == 'int':
                self.emit(f'{r} = sub {llt(t)} 0, {v}')
            elif t[0] == 'f':
                self.emit(f'{r} = fneg {llt(t)} {v}')
            else:
                self.err(e.line, f'can not negate {tname(t)}')
        elif op == '!':
            if t != BOOL:
                self.err(e.line, f'`!` needs a vibe (bool), got {tname(t)}')
            self.emit(f'{r} = xor i1 {v}, true')
        else:
            if t[0] != 'int':
                self.err(e.line, f'`~` needs an int, got {tname(t)}')
            self.emit(f'{r} = xor {llt(t)} {v}, -1')
        return t, r

    def to_i64(self, t, v, line):
        if t[0] != 'int':
            self.err(line, f'need an int here, got {tname(t)}')
        if t[1] == 64:
            return v
        r = self.tmp()
        self.emit(f'{r} = {"sext" if t[2] else "zext"} {llt(t)} {v} to i64')
        return r

    def x_binary(self, e, hint):
        op = e.op
        if op in ('&&', '||'):
            return self.short_circuit(e)
        cmp_ = op in CMP_I
        h = None if cmp_ else hint
        if is_lit(e.l) and not is_lit(e.r):
            tr, vr = self.gen_expr(e.r, h)
            tl, vl = self.gen_expr(e.l, tr)
        else:
            tl, vl = self.gen_expr(e.l, h)
            tr, vr = self.gen_expr(e.r, tl if not (tl[0] == 'ptr' and op in '+-') else I64)
        self.need_value(tl, e.line)
        self.need_value(tr, e.line)
        r = self.tmp()
        if tl[0] == 'ptr' and tr[0] == 'int' and op in ('+', '-'):
            if tl[1] == VOID:
                self.err(e.line, 'can not do math on a pointer to nothin')
            iv = self.to_i64(tr, vr, e.line)
            if op == '-':
                n = self.tmp()
                self.emit(f'{n} = sub i64 0, {iv}')
                iv = n
            self.emit(f'{r} = getelementptr {llt(tl[1])}, ptr {vl}, i64 {iv}')
            return tl, r
        if op in ('<<', '>>') and tl[0] == 'int' and tr[0] == 'int' and tl != tr:
            vr = self.int_cast(tr, vr, tl)
            tr = tl
        if not compat(tl, tr):
            self.err(e.line, f'can not `{op}` {tname(tl)} with {tname(tr)}, they are different vibes '
                             f'(use `glowup`)')
        t = tl
        if cmp_:
            if t[0] == 'int':
                pre = 'icmp ' + ('' if op in ('==', '!=') else ('s' if t[2] else 'u')) + CMP_I[op]
            elif t[0] == 'f':
                pre = 'fcmp ' + CMP_F[op]
            elif t[0] in ('bool', 'ptr') and op in ('==', '!='):
                pre = 'icmp ' + CMP_I[op]
            else:
                self.err(e.line, f'can not compare {tname(t)} with `{op}`')
            self.emit(f'{r} = {pre} {llt(t)} {vl}, {vr}')
            return BOOL, r
        if t[0] == 'int':
            sg = t[2]
            ins = {'+': 'add', '-': 'sub', '*': 'mul', '/': 'sdiv' if sg else 'udiv',
                   '%': 'srem' if sg else 'urem', '&': 'and', '|': 'or', '^': 'xor',
                   '<<': 'shl', '>>': 'ashr' if sg else 'lshr'}[op]
        elif t[0] == 'f' and op in '+-*/%':
            ins = {'+': 'fadd', '-': 'fsub', '*': 'fmul', '/': 'fdiv', '%': 'frem'}[op]
        elif t == BOOL and op in ('&', '|', '^'):
            ins = {'&': 'and', '|': 'or', '^': 'xor'}[op]
        else:
            self.err(e.line, f'can not `{op}` on {tname(t)}')
        self.emit(f'{r} = {ins} {llt(t)} {vl}, {vr}')
        return t, r

    def short_circuit(self, e):
        tl, vl = self.gen_expr(e.l)
        if tl != BOOL:
            self.err(e.line, f'`{e.op}` needs vibes (bools), got {tname(tl)}')
        lhs_end = self.cur
        rhs, end = self.lbl('rhs'), self.lbl('sc')
        if e.op == '&&':
            self.emit_term(f'br i1 {vl}, label %{rhs}, label %{end}')
            short = 'false'
        else:
            self.emit_term(f'br i1 {vl}, label %{end}, label %{rhs}')
            short = 'true'
        self.place(rhs)
        tr, vr = self.gen_expr(e.r)
        if tr != BOOL:
            self.err(e.line, f'`{e.op}` needs vibes (bools), got {tname(tr)}')
        rhs_end = self.cur
        self.emit_term(f'br label %{end}')
        self.place(end)
        r = self.tmp()
        self.emit(f'{r} = phi i1 [ {short}, %{lhs_end} ], [ {vr}, %{rhs_end} ]')
        return BOOL, r

    # ------------------------------------------------------------ casts
    def int_cast(self, ft, v, tt):
        if ft[1] == tt[1]:
            return v
        r = self.tmp()
        if ft[1] > tt[1]:
            self.emit(f'{r} = trunc {llt(ft)} {v} to {llt(tt)}')
        else:
            self.emit(f'{r} = {"sext" if ft[2] else "zext"} {llt(ft)} {v} to {llt(tt)}')
        return r

    def x_cast(self, e, hint):
        tt = e.type
        self.check_type(tt, e.line, allow_void=False)
        ft, v = self.gen_expr(e.e, tt if tt[0] in ('int', 'f') else None)
        self.need_value(ft, e.line)
        if ft == tt or (ft[0] == 'ptr' and tt[0] == 'ptr'):
            return tt, v
        r = self.tmp()
        fk, tk = ft[0], tt[0]
        if fk == 'int' and tk == 'int':
            return tt, self.int_cast(ft, v, tt)
        if fk == 'int' and tk == 'f':
            self.emit(f'{r} = {"sitofp" if ft[2] else "uitofp"} {llt(ft)} {v} to {llt(tt)}')
        elif fk == 'f' and tk == 'int':
            self.emit(f'{r} = {"fptosi" if tt[2] else "fptoui"} {llt(ft)} {v} to {llt(tt)}')
        elif fk == 'f' and tk == 'f':
            self.emit(f'{r} = {"fpext" if tt[1] > ft[1] else "fptrunc"} {llt(ft)} {v} to {llt(tt)}')
        elif fk == 'bool' and tk == 'int':
            self.emit(f'{r} = zext i1 {v} to {llt(tt)}')
        elif fk == 'int' and tk == 'bool':
            self.emit(f'{r} = icmp ne {llt(ft)} {v}, 0')
        elif fk == 'ptr' and tk == 'int':
            self.emit(f'{r} = ptrtoint ptr {v} to i64')
            return tt, self.int_cast(I64, r, tt) if tt[1] != 64 else r
        elif fk == 'int' and tk == 'ptr':
            w = self.to_i64(ft, v, e.line)
            self.emit(f'{r} = inttoptr i64 {w} to ptr')
        else:
            self.err(e.line, f'can not glowup {tname(ft)} into {tname(tt)}')
        return tt, r

    # ------------------------------------------------------------ calls
    def x_call(self, e, hint):
        name = e.name
        b = getattr(self, 'b_' + name, None)
        if b and name in ('yap', 'mutter', 'spit', 'rent', 'evict', 'chonk', 'ohio'):
            return b(e, hint)
        if name not in self.funcs:
            self.err(e.line, f'no cook called `{name}`, you are cooked')
        ptypes, ret, variadic, ll, _ = self.funcs[name]
        if len(e.args) < len(ptypes) or (len(e.args) > len(ptypes) and not variadic):
            self.err(e.line, f'`{name}` wants {len(ptypes)} args but got {len(e.args)}')
        args = []
        for i, a in enumerate(e.args):
            if i < len(ptypes):
                t, v = self.gen_expr(a, ptypes[i])
                v = self.coerce(t, v, ptypes[i], a.line, f'arg {i + 1} of `{name}`')
                args.append(f'{llt(ptypes[i])} {v}')
            else:                                           # C varargs promotions
                t, v = self.gen_expr(a, None)
                if t == STR:
                    self.err(a.line, 'pass `s.ptr` to C functions, not a whole yap string')
                if t[0] == 'int' and t[1] < 32:
                    v = self.int_cast(t, v, I32)
                    t = I32
                elif t == BOOL:
                    r = self.tmp()
                    self.emit(f'{r} = zext i1 {v} to i32')
                    v, t = r, I32
                elif t == F32:
                    r = self.tmp()
                    self.emit(f'{r} = fpext float {v} to double')
                    v, t = r, F64
                args.append(f'{llt(t)} {v}')
        fty = f'{llt(ret)} ({", ".join(llt(p) for p in ptypes)}, ...)' if variadic else llt(ret)
        if variadic and not ptypes:
            fty = f'{llt(ret)} (...)'
        if ret == VOID:
            self.emit(f'call {fty} @{ll}({", ".join(args)})')
            return VOID, None
        r = self.tmp()
        self.emit(f'{r} = call {fty} @{ll}({", ".join(args)})')
        return ret, r

    def rt_call(self, ret, name, sig, args):
        decl = f'declare {ret} @{name}({sig})'
        self.need(name, decl)
        fty = f'{ret} ({sig})' if '...' in sig else ret
        if ret == 'void':
            self.emit(f'call {fty} @{name}({args})')
            return None
        r = self.tmp()
        self.emit(f'{r} = call {fty} @{name}({args})')
        return r

    def print_args(self, e, newline):
        fmt, vals = [], []
        for a in e.args:
            t, v = self.gen_expr(a)
            self.need_value(t, a.line)
            k = t[0]
            if t == STR:
                ln = self.tmp()
                self.emit(f'{ln} = extractvalue %yap {v}, 1')
                tr = self.tmp()
                self.emit(f'{tr} = trunc i64 {ln} to i32')
                p = self.extract(STR, v, 0)
                fmt.append('%.*s')
                vals += [f'i32 {tr}', f'ptr {p}']
            elif k == 'int':
                bits, sg = t[1], t[2]
                if bits < 32:
                    v = self.int_cast(t, v, I32)
                    bits = 32
                    sg = True if sg else False
                if bits == 32:
                    fmt.append('%d' if sg else '%u')
                    vals.append(f'i32 {v}')
                else:
                    fmt.append('%lld' if sg else '%llu')
                    vals.append(f'i64 {v}')
            elif k == 'f':
                if t[1] == 32:
                    r = self.tmp()
                    self.emit(f'{r} = fpext float {v} to double')
                    v = r
                fmt.append('%g')
                vals.append(f'double {v}')
            elif t == BOOL:
                nc, c = self.str_global(b'nocap'), self.str_global(b'cap')
                r = self.tmp()
                self.emit(f'{r} = select i1 {v}, ptr {nc}, ptr {c}')
                fmt.append('%s')
                vals.append(f'ptr {r}')
            elif k == 'ptr':
                fmt.append('%p')
                vals.append(f'ptr {v}')
            else:
                self.err(a.line, f'yap can not print {tname(t)} directly, print its fields')
        f = ' '.join(fmt) + ('\n' if newline else '')
        fp = self.str_global(f.encode())
        self.rt_call('i32', 'printf', 'ptr, ...', ', '.join([f'ptr {fp}'] + vals))
        return VOID, None

    def b_yap(self, e, hint):
        return self.print_args(e, True)

    def b_mutter(self, e, hint):
        return self.print_args(e, False)

    def b_spit(self, e, hint):
        if len(e.args) != 1:
            self.err(e.line, '`spit` takes one npc')
        t, v = self.gen_expr(e.args[0], U8)
        if t != U8:
            self.err(e.line, f'`spit` prints an npc (byte), got {tname(t)}')
        w = self.int_cast(U8, v, I32)
        self.rt_call('i32', 'putchar', 'i32', f'i32 {w}')
        return VOID, None

    def b_chonk(self, e, hint):
        if len(e.args) != 1 or e.args[0].kind != 'typearg':
            self.err(e.line, 'usage: chonk(Type)')
        t = e.args[0].type
        self.check_type(t, e.line, allow_void=False)
        return I64, f'ptrtoint (ptr getelementptr ({llt(t)}, ptr null, i32 1) to i64)'

    def b_rent(self, e, hint):
        if len(e.args) != 2 or e.args[0].kind != 'typearg':
            self.err(e.line, 'usage: rent(Type, count)')
        t = e.args[0].type
        self.check_type(t, e.line, allow_void=False)
        ct, cv = self.gen_expr(e.args[1], I64)
        cv = self.to_i64(ct, cv, e.line)
        sz = f'ptrtoint (ptr getelementptr ({llt(t)}, ptr null, i32 1) to i64)'
        r = self.rt_call('ptr', 'calloc', 'i64, i64', f'i64 {cv}, i64 {sz}')
        return ('ptr', t), r

    def b_evict(self, e, hint):
        if len(e.args) != 1:
            self.err(e.line, 'usage: evict(pointer)')
        t, v = self.gen_expr(e.args[0])
        if t[0] != 'ptr':
            self.err(e.line, f'`evict` frees a pointer, got {tname(t)}')
        self.rt_call('void', 'free', 'ptr', f'ptr {v}')
        return VOID, None

    def b_ohio(self, e, hint):
        if len(e.args) != 1:
            self.err(e.line, 'usage: ohio("message")')
        t, v = self.gen_expr(e.args[0], STR)
        if t != STR:
            self.err(e.line, f'`ohio` wants a yap message, got {tname(t)}')
        wr = ('_write', 'i32', 'i32') if WIN else ('write', 'i64', 'i64')
        pre = self.str_global(b'ohio: ')
        nl = self.str_global(b'\n')

        def w(ptr, n):
            sig = f'i32, ptr, {wr[2]}'
            self.rt_call(wr[1], wr[0], sig, f'i32 2, ptr {ptr}, {wr[2]} {n}')
        w(pre, 6)
        ln = self.extract(STR, v, 1)
        if WIN:
            n = self.tmp()
            self.emit(f'{n} = trunc i64 {ln} to i32')
            ln = n
        w(self.extract(STR, v, 0), ln)
        w(nl, 1)
        self.rt_call('void', 'exit', 'i32', 'i32 1')
        self.emit_term('unreachable')
        return VOID, None


def generate(items):
    return Gen(items).generate()
