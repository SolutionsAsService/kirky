"""kirky test runner: python tests/run.py

examples/*.ky and tests/*.ky run and must match the sibling .out file (and exit code in .code, default 0).
tests/errors/*.ky must fail to compile with the message substring on the line `ngl expect: ...`.
"""
import glob
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT)
from kirky.driver import compile_source, find_clang  # noqa: E402
from kirky.lexer import KirkyError  # noqa: E402

fails = 0


def check(name, ok, detail=''):
    global fails
    print(('  ok   ' if ok else '  FAIL ') + name)
    if not ok:
        fails += 1
        if detail:
            print('       ' + detail.replace('\n', '\n       '))


clang = find_clang()
if not clang:
    sys.exit('clang not found: set KIRKY_CLANG')
exe_ext = '.exe' if sys.platform == 'win32' else ''
tmp = os.path.join(ROOT, 'tests', '.build')
os.makedirs(tmp, exist_ok=True)

print('run tests')
for f in sorted(glob.glob(f'{ROOT}/examples/*.ky') + glob.glob(f'{ROOT}/tests/*.ky')):
    base = os.path.splitext(f)[0]
    name = os.path.relpath(f, ROOT).replace(os.sep, '/')
    if not os.path.exists(base + '.out'):
        continue
    out = os.path.join(tmp, os.path.basename(base) + exe_ext)
    r = subprocess.run([sys.executable, '-m', 'kirky', 'build', f, '-o', out, '-O2'],
                       cwd=ROOT, capture_output=True, text=True)
    if r.returncode:
        check(name, False, r.stderr)
        continue
    p = subprocess.run([out], capture_output=True)
    got = p.stdout.decode().replace('\r\n', '\n')
    want = open(base + '.out', encoding='utf-8').read().replace('\r\n', '\n')
    code = int(open(base + '.code').read()) if os.path.exists(base + '.code') else 0
    check(name, got == want and p.returncode == code,
          f'exit {p.returncode} (want {code})\n--- got\n{got}\n--- want\n{want}')

print('error tests')
for f in sorted(glob.glob(f'{ROOT}/tests/errors/*.ky')):
    name = os.path.relpath(f, ROOT).replace(os.sep, '/')
    src = open(f, encoding='utf-8').read()
    want = next((l.split('expect:', 1)[1].strip() for l in src.splitlines() if 'expect:' in l), None)
    try:
        compile_source(src)
        check(name, False, 'compiled but should not have')
    except KirkyError as e:
        check(name, want is not None and want in e.msg, f'got: {e.msg}\nwant substring: {want}')

print('FAILED' if fails else 'all W')
sys.exit(1 if fails else 0)
