"""kirky lexer: turns source text into (kind, value, line) tokens.

kinds: id int float str char op nl eof
Newlines (and top-level commas) end statements; inside ( [ { they are ignored.
"""
import re


class KirkyError(Exception):
    def __init__(self, msg, line=0):
        super().__init__(msg)
        self.msg = msg
        self.line = line


OPS = ['...', '..=', '..', '==', '!=', '<=', '>=', '&&', '||', '<<', '>>', '->',
       '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=',
       '+', '-', '*', '/', '%', '&', '|', '^', '~', '!', '<', '>', '=',
       '(', ')', '{', '}', '[', ']', ',', ':', '.']

ESC = {'n': 10, 't': 9, 'r': 13, '0': 0, '\\': 92, '"': 34, "'": 39}
IDENT = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')
NUM = re.compile(r'0[xX][0-9a-fA-F_]+|0[bB][01_]+|\d[\d_]*(?:\.\d[\d_]*)?(?:[eE][+-]?\d+)?')


def lex(src):
    toks = []
    i, n, line, depth = 0, len(src), 1, 0

    def push(kind, val):
        toks.append((kind, val, line))

    def newline():
        if depth == 0 and toks and toks[-1][0] != 'nl':
            push('nl', '\n')

    def escape(j):
        """src[j] is the char after a backslash; returns (bytevalue, nextindex)."""
        c = src[j]
        if c == 'x':
            h = src[j + 1:j + 3]
            if len(h) != 2 or any(ch not in '0123456789abcdefABCDEF' for ch in h):
                raise KirkyError('bad \\x escape, that is cooked', line)
            return int(h, 16), j + 3
        if c in ESC:
            return ESC[c], j + 1
        raise KirkyError(f'unknown escape \\{c}, no cap', line)

    while i < n:
        c = src[i]
        if c == '\n':
            newline()
            line += 1
            i += 1
        elif c in ' \t\r':
            i += 1
        elif c.isalpha() or c == '_':
            m = IDENT.match(src, i)
            w = m.group()
            i = m.end()
            if w == 'ngl':                       # line comment
                while i < n and src[i] != '\n':
                    i += 1
            elif w == 'rant':                    # block comment, ends at `tldr`
                m2 = re.compile(r'\btldr\b').search(src, i)
                if not m2:
                    raise KirkyError('`rant` never hit its `tldr`', line)
                line += src.count('\n', i, m2.end())
                i = m2.end()
            else:
                push('id', w)
        elif c.isdigit():
            m = NUM.match(src, i)
            t = m.group().replace('_', '')
            i = m.end()
            if t[:2] in ('0x', '0X'):
                push('int', int(t, 16))
            elif t[:2] in ('0b', '0B'):
                push('int', int(t, 2))
            elif '.' in t or 'e' in t or 'E' in t:
                push('float', float(t))
            else:
                push('int', int(t))
        elif c == '"':
            j, out = i + 1, bytearray()
            while True:
                if j >= n or src[j] == '\n':
                    raise KirkyError('unterminated yap string, finish your sentence', line)
                if src[j] == '"':
                    break
                if src[j] == '\\':
                    b, j = escape(j + 1)
                    out.append(b)
                else:
                    out += src[j].encode('utf-8')
                    j += 1
            push('str', bytes(out))
            i = j + 1
        elif c == "'":
            j = i + 1
            if j < n and src[j] == '\\':
                b, j = escape(j + 1)
            elif j < n and src[j] not in "'\n":
                b, j = ord(src[j]), j + 1
                if b > 255:
                    raise KirkyError('char literal must fit in one npc byte', line)
            else:
                raise KirkyError('empty char literal', line)
            if j >= n or src[j] != "'":
                raise KirkyError("char literal needs a closing '", line)
            push('char', b)
            i = j + 1
        else:
            for op in OPS:
                if src.startswith(op, i):
                    break
            else:
                raise KirkyError(f'what is `{c}` doing here, that is not kirky', line)
            i += len(op)
            if op in '([{':
                depth += 1
            elif op in ')]}':
                depth = max(0, depth - 1)
            if op == ',' and depth == 0:
                newline()                         # a top-level comma ends a statement
            else:
                push('op', op)
    newline()
    push('eof', None)
    return toks
