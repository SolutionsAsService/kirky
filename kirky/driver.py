"""kirky command line: build / run / ir."""
import argparse
import glob
import os
import shutil
import subprocess
import sys
import tempfile

from . import __version__
from .codegen import generate
from .lexer import KirkyError
from .parser import parse

WIN = sys.platform == 'win32'


def compile_source(src):
    return generate(parse(src))


def find_clang():
    env = os.environ.get('KIRKY_CLANG')
    if env and os.path.exists(env):
        return env
    home = os.environ.get('LLVM_HOME') or os.environ.get('LLVM_PATH')
    if home:
        c = os.path.join(home, 'bin', 'clang.exe' if WIN else 'clang')
        if os.path.exists(c):
            return c
    c = shutil.which('clang')
    if c:
        return c
    pats = ['C:/Program Files/LLVM/bin/clang.exe', 'D:/LLVM/bin/clang.exe',
            'D:/fixing/llvm/clang+llvm-*/bin/clang.exe'] if WIN else \
           ['/usr/bin/clang', '/usr/local/bin/clang', '/opt/homebrew/opt/llvm/bin/clang',
            '/usr/lib/llvm-*/bin/clang']
    for p in pats:
        hits = sorted(glob.glob(p), reverse=True)
        if hits:
            return hits[0]
    return None


def die(msg):
    print(f'kirky: {msg}', file=sys.stderr)
    return 1


def build(path, out, opt, libs, keep_ir):
    try:
        with open(path, encoding='utf-8') as f:
            src = f.read()
    except OSError as e:
        return None, die(f'can not read {path}: {e}')
    try:
        ir = compile_source(src)
    except KirkyError as e:
        where = f'{path}:{e.line}' if e.line else path
        print(f'{where}: ohio! {e.msg}', file=sys.stderr)
        return None, 1
    stem = os.path.splitext(path)[0]
    if out is None:
        out = stem + ('.exe' if WIN else '')
    if keep_ir:
        ll = stem + '.ll'
        with open(ll, 'w', encoding='utf-8', newline='\n') as f:
            f.write(ir)
        tmp = None
    else:
        tmp = tempfile.mkdtemp(prefix='kirky-')
        ll = os.path.join(tmp, 'out.ll')
        with open(ll, 'w', encoding='utf-8', newline='\n') as f:
            f.write(ir)
    clang = find_clang()
    if not clang:
        return None, die('clang not found. Install LLVM or set KIRKY_CLANG=/path/to/clang')
    cmd = [clang, f'-O{opt}', '-Wno-override-module', ll, '-o', out] + [f'-l{l}' for l in libs]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if tmp:
        shutil.rmtree(tmp, ignore_errors=True)
    if r.returncode != 0:
        sys.stderr.write(r.stderr)
        return None, die('clang rejected the IR (that is a kirky compiler bug, please report it)')
    return out, 0


def main(argv=None):
    ap = argparse.ArgumentParser(prog='kirky', description='kirky: brainrot systems language on LLVM')
    ap.add_argument('--version', action='version', version=f'kirky {__version__}')
    sub = ap.add_subparsers(dest='cmd', required=True)
    for name, help_ in (('build', 'compile to an executable'), ('run', 'compile and run'),
                        ('ir', 'print the LLVM IR')):
        p = sub.add_parser(name, help=help_)
        p.add_argument('file')
        if name != 'ir':
            p.add_argument('-O', dest='opt', default='2', choices=['0', '1', '2', '3', 's'])
            p.add_argument('-l', dest='libs', action='append', default=[], help='link a library')
        if name == 'build':
            p.add_argument('-o', dest='out')
            p.add_argument('--keep-ir', action='store_true', help='also write FILE.ll next to the source')
        if name == 'run':
            p.add_argument('args', nargs='*')
    a = ap.parse_args(argv)
    if a.cmd == 'ir':
        try:
            with open(a.file, encoding='utf-8') as f:
                sys.stdout.write(compile_source(f.read()))
        except KirkyError as e:
            print(f'{a.file}:{e.line}: ohio! {e.msg}', file=sys.stderr)
            return 1
        return 0
    if a.cmd == 'build':
        out, code = build(a.file, a.out, a.opt, a.libs, a.keep_ir)
        if out:
            print(f'kirky: built {out}')
        return code
    tmpdir = tempfile.mkdtemp(prefix='kirky-run-')
    exe = os.path.join(tmpdir, 'prog' + ('.exe' if WIN else ''))
    try:
        out, code = build(a.file, exe, a.opt, a.libs, False)
        if not out:
            return code
        return subprocess.run([out] + a.args).returncode
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
