"""Checks the Java compiler: python3 tests/java.py [n]. n: how many damaged programs to try."""
import os, random, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
BIN = os.path.join(ROOT, 'wjavac-debug' + ('.exe' if os.name == 'nt' else '')); fails = count = 0
env = dict(os.environ, UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1', ASAN_OPTIONS='detect_leaks=0')
def check(name, ok, info=''):
    global fails, count
    count += 1
    if not ok: fails += 1; print('FAIL', name, info)
def compile(d, *files):
    try: return subprocess.run([BIN, *files], cwd=d, capture_output=True, env=env, timeout=10)
    except subprocess.TimeoutExpired: return subprocess.CompletedProcess(files, 99, b'', b'never ends')
def write(p, b):
    with open(p, 'wb') as f: f.write(b)

ls = open(os.path.join(HERE, 'java-errors.txt'), encoding='utf-8').read().split('\n')[1:-1]
def error(job):
    code, want = job
    with tempfile.TemporaryDirectory() as d:
        write(d + '/A.java', ('class A {\n    %s\n}\n' % code).encode()); r = compile(d, 'A.java')
        m = re.match(r'A\.java:2: (.*)', r.stderr.decode()); got = m.group(1) if m else r.stderr.decode()
        return code, got == want and r.returncode == bool(want) and os.path.exists(d + '/A.class') == (not want), got
# damaged programs, and damaged class files that a program uses
srcs = [open(os.path.join(p, f), 'rb').read() for p in (HERE + '/applets', ROOT + '/www/applets') for f in sorted(os.listdir(p)) if f.endswith('.java')]
lib = os.path.join(ROOT, 'java/lib/java')
srcs += [open(os.path.join(p, f), 'rb').read() for p, _, fs in sorted(os.walk(lib)) for f in sorted(fs)]
bits = [t for s in srcs for t in re.findall(rb'\w+|"[^"\n]*"|[^\w\s]', s)] + [b'\\u0', b'\\uuuu0022', b'"', b"'", b'/*', b'{', b'}', b'(', b')', b'\0', b'\xff', b'0x', b'1e999', b'(' * 3000, b'{' * 3000, b'-' * 3000, b'[]' * 300, b'new int' + b'[1]' * 300, b'interface', b'extends', b'final', b'static', b'finally{continue;}']
use = b'class U extends Sq { U() { super(1); } double f(Shape0 a) throws MyEx { s = a.K; new Lang().init(); return a.area() + new Ci(2).r; } }'
def damaged(i):
    rnd = random.Random(i)
    with tempfile.TemporaryDirectory() as d:
        if i % 5 == 4:
            write(d + '/U.java', use)
            for n in ('Sq', 'Shape0', 'MyEx', 'Ci', 'Lang'):
                b = bytearray(open(os.path.join(HERE, 'applets', n + '.class'), 'rb').read())
                for _ in range(rnd.choice((0, 1, 3, 20))): b[rnd.randrange(8, len(b))] = rnd.choice((0, 1, 255, rnd.randrange(256)))
                write(d + '/%s.class' % n, bytes(b[:rnd.randrange(len(b))] if rnd.random() < .1 else b))
            r = compile(d, 'U.java')
        else:
            s = rnd.choice(srcs)
            for _ in range(rnd.choice((1, 1, 2, 5, 30))):
                a = rnd.randrange(len(s) + 1); how = rnd.randrange(4)
                if how == 0: s = s[:a] + b' ' + rnd.choice(bits) + b' ' + s[a:]
                elif how == 1: s = s[:a] + s[a + rnd.randrange(30):]
                elif how == 2: t = rnd.choice(srcs); x = rnd.randrange(len(t)); s = s[:a] + t[x:x + rnd.randrange(300)] + s[a:]
                else:
                    ws = list(re.finditer(rb'\w+|[^\w\s]', s))
                    if ws: w = rnd.choice(ws); s = s[:w.start()] + rnd.choice(bits) + s[w.end():]
            write(d + '/X.java', s); r = compile(d, 'X.java')
        e = r.stderr.decode(errors='replace')
        return 'damaged program %d' % i, r.returncode in (0, 1) and 'Internal error: ' not in e and 'Sanitizer' not in e and 'runtime error' not in e, e[-1500:]
n = int(sys.argv[1]) if len(sys.argv) > 1 else 300
with ThreadPoolExecutor(4) as pool:
    for r in pool.map(error, zip(ls[::2], [l.strip() for l in ls[1::2]])): check(*r)
    for r in pool.map(damaged, range(n)): check(*r)
print('%d checks of the compiler, %d failed' % (count, fails))
sys.exit(fails > 0)
