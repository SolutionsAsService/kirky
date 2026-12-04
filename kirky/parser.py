"""kirky parser: tokens -> AST (small N nodes; types are plain tuples)."""
from .lexer import KirkyError, lex

# ---- types ---------------------------------------------------------------
VOID = ('void',)
BOOL = ('bool',)
U8 = ('int', 8, False)
I16 = ('int', 16, True)
I32 = ('int', 32, True)
I64 = ('int', 64, True)
U32 = ('int', 32, False)
U64 = ('int', 64, False)
F64 = ('f', 64)
F32 = ('f', 32)
STR = ('struct', 'yap')
TYPES = {'npc': U8, 'mid': I16, 'rizz': I32, 'gyatt': I64, 'sigma': U32,
         'skibidi': U64, 'aura': F64, 'lowaura': F32, 'vibe': BOOL,
         'nothin': VOID, 'yap': STR}

RESERVED = {
    'yo', 'chat', 'touch', 'grass', 'fanum', 'tax', 'cook', 'drip', 'bussin',
    'lowkey', 'highkey', 'sus', 'nah', 'ong', 'grind', 'mog', 'in', 'locked',
    'yeet', 'ghost', 'ratio', 'later', 'glowup', 'nocap', 'cap', 'nada',
    'yap', 'mutter', 'spit', 'rent', 'evict', 'chonk', 'ohio', 'ngl', 'rant', 'tldr',
} | set(TYPES)

PREC = {'||': 1, '&&': 2, '==': 3, '!=': 3, '<': 4, '>': 4, '<=': 4, '>=': 4,
        '|': 5, '^': 6, '&': 7, '<<': 8, '>>': 8, '+': 9, '-': 9,
        '*': 10, '/': 10, '%': 10}
ASSIGN = {'=', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^='}


class N:
    def __init__(self, kind, line, **kw):
        self.kind, self.line = kind, line
        self.__dict__.update(kw)


class Parser:
    def __init__(self, src):
        self.t = lex(src)
        self.p = 0

    # -- token helpers
    def peek(self, k=0):
        return self.t[min(self.p + k, len(self.t) - 1)]

    def next(self):
        tok = self.t[self.p]
        if self.p < len(self.t) - 1:
            self.p += 1
        return tok

    def line(self):
        return self.peek()[2]

    def is_id(self, w, k=0):
        t = self.peek(k)
        return t[0] == 'id' and t[1] == w

    def is_op(self, o, k=0):
        t = self.peek(k)
        return t[0] == 'op' and t[1] == o

    def eat_id(self, w):
        if self.is_id(w):
            self.next()
            return True
        return False

    def eat_op(self, o):
        if self.is_op(o):
            self.next()
            return True
        return False

    def expect_id(self, w, why=''):
        if not self.eat_id(w):
            self.fail(f'expected `{w}`{why}')

    def expect_op(self, o):
        if not self.eat_op(o):
            self.fail(f'expected `{o}`')

    def fail(self, msg):
        t = self.peek()
        got = {'nl': 'end of line', 'eof': 'end of file'}.get(t[0], f'`{t[1]}`')
        raise KirkyError(f'{msg}, but got {got}', t[2])

    def skip_nl(self):
        while self.peek()[0] == 'nl':
            self.next()

    def end_stmt(self):
        if self.peek()[0] == 'nl':
            self.skip_nl()
        elif self.peek()[0] != 'eof':
            self.fail('statement should end the line')

    def ident(self, what='a name'):
        t = self.peek()
        if t[0] != 'id':
            self.fail(f'expected {what}')
        if t[1] in RESERVED:
            raise KirkyError(f'`{t[1]}` is a reserved kirky word, pick another name', t[2])
        self.next()
        return t[1]

    # -- types
    def parse_type(self):
        t = self.peek()
        if self.eat_op('*'):
            return ('ptr', self.parse_type())
        if t[0] != 'id':
            self.fail('expected a type')
        self.next()
        if t[1] in TYPES:
            return TYPES[t[1]]
        if t[1] in RESERVED:
            raise KirkyError(f'`{t[1]}` is not a type', t[2])
        return ('struct', t[1])

    # -- program
    def parse(self):
        self.skip_nl()
        if not (self.is_id('yo') and self.is_id('chat', 1)):
            raise KirkyError('every kirky file starts with `yo chat`, chat', self.line())
        self.next(); self.next(); self.end_stmt()
        items = []
        while True:
            self.skip_nl()
            if self.is_id('touch') and self.is_id('grass', 1):
                self.next(); self.next()
                break
            if self.peek()[0] == 'eof':
                raise KirkyError('file never ends with `touch grass`, go outside', self.line())
            items.append(self.parse_item())
        self.skip_nl()
        if self.peek()[0] != 'eof':
            self.fail('nothing may come after `touch grass`')
        return items

    def parse_params(self, allow_variadic):
        self.expect_op('(')
        params, variadic = [], False
        while not self.is_op(')'):
            if allow_variadic and self.eat_op('...'):
                variadic = True
                break
            name = self.ident('a parameter name')
            self.expect_op(':')
            params.append((name, self.parse_type()))
            if not self.eat_op(','):
                break
        self.expect_op(')')
        ret = VOID
        if self.eat_op('->'):
            ret = self.parse_type()
        return params, ret, variadic

    def parse_item(self):
        ln = self.line()
        if self.eat_id('fanum'):
            self.expect_id('tax', ' (fanum tax = import a C function)')
            name = self.ident('an extern function name')
            params, ret, variadic = self.parse_params(True)
            self.end_stmt()
            return N('extern', ln, name=name, params=params, ret=ret, variadic=variadic)
        if self.eat_id('cook'):
            name = self.ident('a function name')
            params, ret, _ = self.parse_params(False)
            self.end_stmt()
            body = self.parse_block()
            self.expect_id('ong', ' to close the cook')
            self.end_stmt()
            return N('fn', ln, name=name, params=params, ret=ret, body=body)
        if self.eat_id('drip'):
            name = self.ident('a struct name')
            self.end_stmt()
            fields = []
            while True:
                self.skip_nl()
                if self.eat_id('ong'):
                    break
                f = self.ident('a field name')
                self.expect_op(':')
                fields.append((f, self.parse_type()))
                self.end_stmt()
            self.end_stmt()
            return N('struct', ln, name=name, fields=fields)
        if self.eat_id('bussin'):
            name = self.ident('a constant name')
            self.expect_op(':')
            ty = self.parse_type()
            self.expect_op('=')
            e = self.parse_expr()
            self.end_stmt()
            return N('const', ln, name=name, type=ty, expr=e)
        self.fail('expected `cook`, `drip`, `bussin`, `fanum tax` or `touch grass`')

    # -- statements
    def parse_block(self):
        stmts = []
        while True:
            self.skip_nl()
            t = self.peek()
            if t[0] == 'eof':
                raise KirkyError('block never closed, missing `ong`', t[2])
            if t[0] == 'id' and t[1] in ('ong', 'nah'):
                return stmts
            stmts.append(self.parse_stmt())

    def parse_stmt(self):
        t = self.peek()
        ln = t[2]
        if t[0] == 'id':
            w = t[1]
            if w in ('lowkey', 'highkey'):
                self.next()
                name = self.ident('a variable name')
                ty = self.parse_type() if self.eat_op(':') else None
                init = self.parse_expr() if self.eat_op('=') else None
                if ty is None and init is None:
                    raise KirkyError('need a type or a value for this variable', ln)
                self.end_stmt()
                return N('let', ln, name=name, type=ty, init=init, mut=(w == 'highkey'))
            if w == 'sus':
                self.next()
                node = self.parse_if_chain(ln)
                self.expect_id('ong', ' to close the sus')
                self.end_stmt()
                return node
            if w == 'grind':
                self.next()
                cond = self.parse_expr()
                self.end_stmt()
                body = self.parse_block()
                self.expect_id('ong', ' to close the grind')
                self.end_stmt()
                return N('while', ln, cond=cond, body=body)
            if w == 'mog':
                self.next()
                var = self.ident('a loop variable')
                self.expect_id('in')
                lo = self.parse_bin(5)
                if self.eat_op('..='):
                    inclusive = True
                else:
                    self.expect_op('..')
                    inclusive = False
                hi = self.parse_bin(5)
                self.end_stmt()
                body = self.parse_block()
                self.expect_id('ong', ' to close the mog')
                self.end_stmt()
                return N('for', ln, var=var, lo=lo, hi=hi, inclusive=inclusive, body=body)
            if w == 'locked' and self.is_id('in', 1):
                self.next(); self.next()
                self.end_stmt()
                body = self.parse_block()
                self.expect_id('ong', ' to close the locked in')
                self.end_stmt()
                return N('loop', ln, body=body)
            if w == 'yeet':
                self.next()
                e = None if self.peek()[0] in ('nl', 'eof') else self.parse_expr()
                self.end_stmt()
                return N('ret', ln, expr=e)
            if w == 'ghost':
                self.next(); self.end_stmt()
                return N('break', ln)
            if w == 'ratio':
                self.next(); self.end_stmt()
                return N('continue', ln)
            if w == 'later':
                self.next()
                e = self.parse_expr()
                if e.kind != 'call':
                    raise KirkyError('`later` needs a function call, like `later evict(p)`', ln)
                self.end_stmt()
                return N('defer', ln, expr=e)
        e = self.parse_expr()
        if self.peek()[0] == 'op' and self.peek()[1] in ASSIGN:
            op = self.next()[1]
            self.skip_nl()
            v = self.parse_expr()
            self.end_stmt()
            return N('assign', ln, target=e, op=op, value=v)
        self.end_stmt()
        return N('expr', ln, expr=e)

    def parse_if_chain(self, ln):
        cond = self.parse_expr()
        self.end_stmt()
        branches = [(cond, self.parse_block())]
        els = None
        while self.is_id('nah'):
            self.next()
            if self.eat_id('sus'):
                c = self.parse_expr()
                self.end_stmt()
                branches.append((c, self.parse_block()))
            else:
                self.end_stmt()
                els = self.parse_block()
                break
        return N('if', ln, branches=branches, els=els)

    # -- expressions
    def parse_expr(self):
        return self.parse_bin(1)

    def parse_bin(self, minp):
        left = self.parse_unary()
        while True:
            t = self.peek()
            if t[0] == 'op' and t[1] in PREC and PREC[t[1]] >= minp:
                self.next()
                self.skip_nl()
                right = self.parse_bin(PREC[t[1]] + 1)
                left = N('binary', t[2], op=t[1], l=left, r=right)
            else:
                return left

    def parse_unary(self):
        t = self.peek()
        if t[0] == 'op' and t[1] in ('-', '!', '~', '*', '&'):
            self.next()
            return N('unary', t[2], op=t[1], e=self.parse_unary())
        return self.parse_postfix()

    def parse_postfix(self):
        e = self.parse_primary()
        while True:
            ln = self.line()
            if self.eat_op('['):
                i = self.parse_expr()
                self.expect_op(']')
                e = N('index', ln, e=e, i=i)
            elif self.eat_op('.'):
                t = self.peek()
                if t[0] != 'id':
                    self.fail('expected a field name')
                self.next()
                e = N('field', ln, e=e, name=t[1])
            elif self.eat_id('glowup'):
                e = N('cast', ln, e=e, type=self.parse_type())
            else:
                return e

    def parse_primary(self):
        start = self.p
        t = self.next()
        k, v, ln = t
        if k == 'int':
            return N('int', ln, val=v)
        if k == 'float':
            return N('float', ln, val=v)
        if k == 'str':
            return N('str', ln, val=v)
        if k == 'char':
            return N('char', ln, val=v)
        if k == 'op' and v == '(':
            self.skip_nl()
            e = self.parse_expr()
            self.skip_nl()
            self.expect_op(')')
            return e
        if k == 'id':
            if v in ('nocap', 'cap'):
                return N('bool', ln, val=(v == 'nocap'))
            if v == 'nada':
                return N('nada', ln)
            if self.is_op('('):
                self.next()
                args = []
                type_first = v in ('rent', 'chonk')
                self.skip_nl()
                while not self.is_op(')'):
                    if type_first and not args:
                        args.append(N('typearg', self.line(), type=self.parse_type()))
                    else:
                        args.append(self.parse_expr())
                    self.skip_nl()
                    if not self.eat_op(','):
                        break
                    self.skip_nl()
                self.expect_op(')')
                return N('call', ln, name=v, args=args)
            if self.is_op('{') and v not in RESERVED:
                self.next()
                fields = []
                self.skip_nl()
                while not self.is_op('}'):
                    f = self.ident('a field name')
                    self.expect_op(':')
                    fields.append((f, self.parse_expr(), self.line()))
                    self.skip_nl()
                    if not self.eat_op(','):
                        break
                    self.skip_nl()
                self.expect_op('}')
                return N('structlit', ln, name=v, fields=fields)
            if v in RESERVED:
                raise KirkyError(f'`{v}` can not be used as a value here', ln)
            return N('name', ln, name=v)
        self.p = start
        self.fail('expected an expression')


def parse(src):
    return Parser(src).parse()
