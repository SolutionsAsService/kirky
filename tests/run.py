"""kirky test runner: python tests/run.py [--target llvm|js|c|wasm|all]

examples/*.ky and tests/*.ky with a sibling .out file are compiled with every target and
must print the same output (and exit with .code, default 0).
tests/errors/*.ky must fail to compile with the substring after `expect:` on their first line.
"""
import glob
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, 'kirky.exe' if sys.platform == 'win32' else 'kirky')
targets = ['llvm', 'c', 'js', 'wasm']
if '--target' in sys.argv:
    t = sys.argv[sys.argv.index('--target') + 1]
    targets = targets if t == 'all' else [t]
fails = 0


def check(name, ok, detail=''):
    global fails
    print(('  ok   ' if ok else '  FAIL ') + name)
    if not ok:
        fails += 1
        if detail:
            print('       ' + detail.replace('\n', '\n       '))


if not os.path.exists(EXE):
    sys.exit('build the compiler first: see README (make or build.cmd)')

for tgt in targets:
    print(f'run tests [{tgt}]')
    for f in sorted(glob.glob(f'{ROOT}/examples/*.ky') + glob.glob(f'{ROOT}/tests/*.ky')):
        base = os.path.splitext(f)[0]
        if not os.path.exists(base + '.out'):
            continue
        name = os.path.relpath(f, ROOT).replace(os.sep, '/')
        p = subprocess.run([EXE, 'run', f, '--target', tgt], capture_output=True, cwd=ROOT)
        got = p.stdout.decode().replace('\r\n', '\n')
        want = open(base + '.out', encoding='utf-8').read().replace('\r\n', '\n')
        code = int(open(base + '.code').read()) if os.path.exists(base + '.code') else 0
        check(name, got == want and p.returncode == code,
              f'exit {p.returncode} (want {code})\n--- got\n{got}\n--- want\n{want}\n--- stderr\n{p.stderr.decode()[:600]}')

print('error tests')
for f in sorted(glob.glob(f'{ROOT}/tests/errors/*.ky')):
    name = os.path.relpath(f, ROOT).replace(os.sep, '/')
    src = open(f, encoding='utf-8').read()
    want = next((l.split('expect:', 1)[1].strip() for l in src.splitlines() if 'expect:' in l), None)
    p = subprocess.run([EXE, 'emit', f], capture_output=True, cwd=ROOT)
    err = p.stderr.decode()
    check(name, p.returncode != 0 and want is not None and want in err, f'got: {err}\nwant substring: {want}')

print('FAILED' if fails else 'all W')
sys.exit(1 if fails else 0)
