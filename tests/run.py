"""Drives wilbur-debug (address + undefined behaviour checks on) without a window,
against a small local server, and compares what the server and the page saw."""
import http.server, os, random, re, subprocess, sys, tempfile, threading
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(HERE, '..', 'wilbur-debug' + ('.exe' if os.name == 'nt' else ''))
PAGES = os.path.join(HERE, 'pages')
log = []

class Server(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def reply(self, body, ctype='text/html', code=200, extra=()):
        if isinstance(body, str): body = body.encode('latin-1')
        self.send_response(code)
        if ctype: self.send_header('Content-Type', ctype)
        for k, v in extra: self.send_header(k, v)
        self.send_header('Content-Length', str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_POST(self):
        body = self.rfile.read(int(self.headers['Content-Length'] or 0))
        log.append(('POST', self.path, self.headers['Content-Type'], body)); self.reply('<P>posted ok')
    def do_GET(self):
        log.append(('GET', self.path, self.headers.get('Cookie'), self.headers.get('User-Agent')))
        p = self.path.split('?')[0]
        f = os.path.join(HERE if p.startswith('/applets/') else PAGES, p[1:])
        if p in EXTRA: self.reply(*EXTRA[p])
        elif os.path.isfile(f): self.reply(open(f, 'rb').read(), 'image/png' if f.endswith('png') else 'text/html')
        else: self.reply('<H1>none</H1>', code=404)

FORM = '<FORM ACTION=/post METHOD=POST %s><INPUT NAME=a VALUE="x y&z"><TEXTAREA NAME=t>l1\nl2</TEXTAREA>' \
       '<INPUT NAME=e VALUE="caf&eacute;"><INPUT TYPE=submit NAME=no><INPUT TYPE=submit NAME=yes VALUE=go><INPUT VALUE=unnamed></FORM>'
EXTRA = {
    '/post.html': (FORM % '',), '/multi.html': (FORM % 'ENCTYPE="multipart/form-data"',),
    '/utf.html': (FORM % '', 'text/html; charset=utf-8'),
    '/redir': ('', 'text/html', 302, [('Location', '/dir/landed.html'), ('Set-Cookie', 'k=v; path=/')]),
    '/dir/landed.html': ('<TITLE>L</TITLE><P>landed <A HREF="../c.html#there">rel</A>',),
    '/c.html': ('<P>top' + '<P>filler' * 200 + '<P><A NAME=there>there</A>' + '<P>more' * 100,),
    '/evil.html': ('<A HREF="file:///etc/hosts">disk</A><IMG SRC="file:///etc/hosts"><A HREF="javascript:x">js</A>',),
    '/evilredir': ('', 'text/html', 302, [('Location', 'file:///etc/hosts')]),
    '/plain': ('a <B>not bold</B>\n  two', 'text/plain'),
    '/base.html': ('<BASE HREF="http://127.0.0.1:%PORT%/dir/"><A HREF="landed.html">go</A>',),
}
EXTRA['/lang.html'] = ('<BODY><SCRIPT LANGUAGE="JavaScript">' + open(os.path.join(HERE, 'lang.js'), encoding='latin-1').read() + '</SCRIPT>',)
EXTRA['/events.html'] = ('''<SCRIPT><!--
function add(f) { f.sum.value = eval(f.a.value) + 1; }
function ok(f) { if (f.a.value == "") { alert("empty"); return false; } return true; }
var n = 0; function tick() { if (++n < 3) setTimeout("tick()", 50); else document.forms[0].t.value = "ticks" + n; }
// --></SCRIPT><BODY onLoad="tick()"><NOSCRIPT>no scripts</NOSCRIPT>
<FORM ACTION=/post METHOD=POST onSubmit="return ok(this)"><INPUT NAME=a VALUE="6*7"><INPUT NAME=sum><INPUT NAME=t>
<INPUT TYPE=button VALUE=Add onClick="add(this.form)"><INPUT TYPE=submit></FORM>''',)
for how, js in {'loop': 'while (true) ;', 'memory': 'var a = new Array(); while (true) a[a.length] = "x" + a.length;', 'deep': 'function f() { f(); } f();',
                'write': 'while (true) document.write("<B>x");', 'string': 'var s = "x"; while (true) s += s;', 'syntax': 'let x = () => 1;', 'timers': 'function t() { setTimeout("t()", 0); setTimeout("t()", 0); } t();'}.items():
    EXTRA['/js-%s.html' % how] = ('<P>before<SCRIPT>%s</SCRIPT><P>after' % js,)
AP = '<P>before<APPLET CODEBASE=/applets/ CODE=%s WIDTH=280 HEIGHT=180>%s</APPLET><P>after'
EXTRA['/ap-lang.html'] = (AP % ('Lang.class', ''),)
EXTRA['/ap-compiled.html'] = (AP % ('Compiled.class', ''),)
EXTRA['/ap-form.html'] = (AP % ('Form', '<PARAM NAME=PIC VALUE=none.gif><PARAM NAME=GO VALUE="c.html">'),)
EXTRA['/ap-none.html'] = (AP % ('Nowhere.class', '<B>instead</B>'),)
HOWS = 'loop memory small deep throw threads images strings intern copy lock classes status open catch print draw missing negative paint'.split()
for how in HOWS: EXTRA['/ap-%s.html' % how] = (AP % ('Bad', '<PARAM NAME=HOW VALUE=%s>' % how),)
srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Server)
port = srv.server_address[1]; root = 'http://127.0.0.1:%d/' % port
EXTRA['/base.html'] = (EXTRA['/base.html'][0].replace('%PORT%', str(port)),)
threading.Thread(target=srv.serve_forever, daemon=True).start()

env = dict(os.environ, UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1', ASAN_OPTIONS='detect_leaks=0')
def run(*a):
    return subprocess.run([BIN, *a], capture_output=True, env=env, timeout=60)
fails = count = 0
def check(name, ok, info=''):
    global fails, count
    count += 1
    if not ok: fails += 1; print('FAIL', name, info)
def do(page, script):
    log.clear()
    r = run('--do', script, root + page if '://' not in page else page)
    check(page + ' exits cleanly', r.returncode == 0, r.stderr.decode()[-1500:])
    return r.stdout.decode()

# forms
do('form.html', 'ctl 10')
q = next((l[1] for l in log if l[1].startswith('/text.html')), '')
check('GET form', q == '/text.html?name=Tim&pw=secret&c=1&r=a&s=2nd&m=Mosaic&m=Arena&t=Line+one%0D%0ALine+two&f=&h=hid+den&go=Send+%26+go', q)
do('form.html', 'ctl 0;key 14;type Dave;ctl 3;ctl 5;ctl 13')
q = next((l[1] for l in log if l[1].startswith('/text.html')), '')
check('edit, tick, radio, image submit', 'name=Dave' in q and 'c=1&c=2' in q and 'r=b' in q and re.search(r'pic\.x=5&pic\.y=6', q) and 'go=' not in q, q)
do('form.html', 'ctl 0;key 11')
check('Return submits without a button', any(l[1].startswith('/text.html?name=Tim') and 'go=' not in l[1] for l in log), log)
do('form.html', 'ctl 0;key 14;type gone;ctl 12;ctl 10')
check('reset', any('name=Tim' in l[1] for l in log), log)
do('form.html', 'ctl 14;type a b;key 11')
check('isindex', any(l[1] == '/form.html?a+b' for l in log), log)
do('post.html', 'ctl 4')
check('POST urlencoded', ('POST', '/post', 'application/x-www-form-urlencoded', b'a=x+y%26z&t=l1%0D%0Al2&e=caf%E9&yes=go') in log, log)
do('utf.html', 'ctl 4')
check('POST utf-8', any(l[0] == 'POST' and b'e=caf%C3%A9' in l[3] for l in log), log)
do('multi.html', 'ctl 4')
m = next((l for l in log if l[0] == 'POST'), None)
check('POST multipart', m and m[2].startswith('multipart/form-data; boundary=') and b'name="t"\r\n\r\nl1\r\nl2\r\n--' in m[3] and m[3].endswith(m[2].split('=')[1].encode() + b'--\r\n'), m)
# image maps
for x, y, want in ((10, 10, 'left'), (60, 30, 'mid'), (115, 10, 'poly')):
    do('table.html', 'img 6 %d %d' % (x, y)); check('usemap ' + want, any(l[1] == '/text.html?' + want for l in log), log)
do('table.html', 'img 7 12 34'); check('ismap', any(l[1] == '/cgi/map?12,34' for l in log), log)
# navigation
o = do('redir', 'url;link rel;url;size;cmd 2;url;cmd 3;url;size')
ls = o.split('\n')
check('redirect, relative link, back, forward', ls[0] == root + 'dir/landed.html' and ls[1] == root + 'c.html#there' and ls[3] == ls[0] and ls[4] == ls[1] and ls[2] == ls[5] and 'scrolled 0' not in ls[2], o)
check('cookie', any(l[1] == '/c.html' and l[2] == 'k=v' for l in log), log)
check('history does not refetch', sum(l[1] == '/c.html' for l in log) == 1, log)
do('base.html', 'link go'); check('BASE', any(l[1] == '/dir/landed.html' for l in log), log)
o = do('evil.html', 'link disk;status;url;link js;status;url')
check('no access to local files', 'Blocked' in o and 'file:' not in o and 'x is not defined' in o, o)
o = do('evilredir', 'text;url'); check('no redirect to local files', 'localhost' not in o and o.strip().endswith('/evilredir'), o)
check('plain text', 'a <B>not bold</B>\n  two' in do('plain', 'text'))
check('view source', '<TITLE>L</TITLE>' in do('dir/landed.html', 'cmd 6;text'))
check('404 body shown', 'none' in do('nothere', 'text'))
check('unreachable', 'could not be shown' in do('http://127.0.0.1:1/', 'text'))
# tree building
def tree(html):
    with tempfile.NamedTemporaryFile('w', suffix='.html', delete=False) as f: f.write(html)
    r = run('--tree', f.name); os.unlink(f.name)
    return re.sub(r'\s+', ' ', r.stdout.decode())
for html, want in (
    ('<P>a<P>b', 'P "a" P "b"'), ('<UL><LI>a<LI>b</UL>', 'UL LI "a" LI "b"'),
    ('<B><I>x</B>y</I>', 'B I "x" I "y"'), ('a<!-- <B>no</B> -->b', '"a" "b"'),
    ('<TABLE><TR><TD>a<TD>b<TR><TD>c</TABLE>d', 'TR TD "a" TD "b" TR TD "c" "d"'),
    ('<A HREF=a?b=1&copy=2>x</A>', 'A href=a?b=1&copy=2'), ('&#65;&amp;&nosuch;', '"A&&nosuch;"')):
    t = tree(html); check('tree ' + html, want.lower() in t.lower(), t)
# JavaScript. lang.txt is what Node prints for lang.js.
def lines(o): return [' '.join(l.split()) for l in o.split('\n')]
got = ' '.join(do('lang.html', 'wait 0.2;text').split()).split('|')
for want in open(os.path.join(HERE, 'lang.txt'), encoding='utf-8').read().split('\n'):
    if want: check('script ' + want.split('=')[0], want in [g.strip() for g in got], (want, got))
do('events.html', 'wait 0.5;ctl 3;wait 0.1;ctl 4')
check('events and timers', log[-1][0] == 'POST' and log[-1][3] == b'a=6*7&sum=43&t=ticks3', log[-1])
do('events.html', 'wait 0.5;ctl 0;key 10;key 10;key 10;wait 0.1;ctl 4')
check('a script can stop a form', all(l[0] != 'POST' for l in log), log)
# Applets. Lang.txt was compared with a real Java machine: only the wording of some errors differs.
got = lines(do('ap-lang.html', 'wait 1;text'))
for want in open(os.path.join(HERE, 'applets', 'Lang.txt'), encoding='utf-8').read().split('\n'):
    if want: check('java ' + want.split('=')[0], ' '.join(want.split()) in got, (want, got))
got = [l for l in lines(do('ap-compiled.html', 'wait 1;text')) if l]
want = [l for l in lines(open(os.path.join(HERE, 'applets', 'Compiled.txt'), encoding='utf-8').read()) if l] + ['the end']
i = got.index(want[0]) if want[0] in got else 0
check('compiled program', got[i:i + len(want)] == want, [x for x in zip(got[i:], want) if x[0] != x[1]][:5] or len(got))
check('text instead of a missing applet', 'after' in do('ap-none.html', 'wait 0.3;text'))
do('ap-form.html', 'wait 0.5;img 0 140 150;wait 0.5')
check('applet opens a page', any(l[1] == '/c.html' for l in log), log)
# Programs that misbehave are stopped, and the page stays
def bad(p):
    r = run('--do', 'wait 1;text', root + p); return p, r.returncode == 0 and b'after' in r.stdout, r.stderr.decode(errors='replace')[-600:]
with ThreadPoolExecutor(4) as pool:
    for p, ok, why in pool.map(bad, ['js-%s.html' % h for h in 'loop memory deep write string syntax timers'.split()] + ['ap-%s.html' % h for h in HOWS]):
        check(p + ' is contained', ok, why)
check('no local files for programs', not any('passwd' in l[1] for l in log))
def damaged_class(i):
    rnd = random.Random(i); name = rnd.choice(('Lang', 'Form')); b = bytearray(open(os.path.join(HERE, 'applets', name + '.class'), 'rb').read())
    for _ in range(rnd.choice((1, 3, 20))): b[rnd.randrange(10, len(b))] = rnd.choice((0, 1, 255, rnd.randrange(256)))
    EXTRA['/d%d/%s.class' % (i, name)] = (bytes(b), 'application/octet-stream')
    EXTRA['/d%d.html' % i] = ((AP % (name, '')).replace('/applets/', '/d%d/' % i),)
    return bad('d%d.html' % i)
with ThreadPoolExecutor(4) as pool:
    for p, ok, why in pool.map(damaged_class, range(60)): check('damaged applet ' + p, ok, why)
# damaged pages must never crash it
random.seed(32)
seeds = [open(os.path.join(PAGES, p), encoding='latin-1').read() for p in sorted(os.listdir(PAGES)) if p.endswith('.html')]
bits = re.findall(r'<[^>]*>', ''.join(seeds)) + ['<SCRIPT>', '</SCRIPT>', '<SCRIPT>document.write("<TABLE><TD>")</SCRIPT>', '<SCRIPT>document.forms[0].elements[0].value=9;history.go(-1)</SCRIPT>', '<SCRIPT>for(i=0;i<9;i++)document.write("<IMG SRC=x NAME=y>");document.y.src=1</SCRIPT>',
    ' onClick="this.form.reset()" ', '<BODY onLoad="document.write(1)">', '<APPLET CODE=x WIDTH=99999 HEIGHT=99999>', '<PARAM NAME=a VALUE=b>', '</APPLET>', '<TABLE>', '</TABLE>', '<TD COLSPAN=99999 ROWSPAN=99999>', '<TD WIDTH=-5>', '&#99999999;', '&', '<', '<!--', '\0',
    '<IMG WIDTH=999999999 HEIGHT=999999999 ALIGN=left SRC=x>', '<FONT SIZE=+999>', '<HR SIZE=-9 WIDTH=9e9%>', '<OL START=99999999999 TYPE=i>', '<TEXTAREA ROWS=99999 COLS=99999>', '<SELECT SIZE=-4>', '<PRE WIDTH=x>', '\xff\xfe']
n = int(sys.argv[1]) if len(sys.argv) > 1 else 150
def damaged(job):
    i, s, w = job
    f = os.path.join(d, 'f%d.html' % i); open(f, 'w', encoding='latin-1').write(s)
    try:
        r = run('--shot', f + '.png', '-w', str(w), '--do', 'text;ctl 0;type x;key 11;scroll 99999', f)
        ok, why = r.returncode == 0, r.stderr.decode(errors='replace')[:1500]
    except subprocess.TimeoutExpired: ok, why = False, 'too slow'
    if not ok:
        keep = os.path.join(tempfile.gettempdir(), 'wilbur-crash-%d.html' % i); open(keep, 'w', encoding='latin-1').write(s); why = keep + '\n' + why
    return i, ok, why
jobs = []
for i in range(n):
    s = random.choice(seeds)
    for _ in range(random.randint(1, 40)):
        a = random.randrange(len(s) + 1); k = random.random()
        if k < .35: s = s[:a] + s[a + random.randint(1, 60):]
        elif k < .9: s = s[:a] + random.choice(bits) * random.choice((1, 1, 1, 3, 40)) + s[a:]
        else: s = s[:a] + s[random.randrange(len(s) + 1):][:400] + s[a:]
    jobs.append((i, s, random.choice((60, 300, 900))))
with tempfile.TemporaryDirectory() as d, ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 2)) as pool:
    for i, ok, why in pool.map(damaged, jobs): check('damaged page %d' % i, ok, why)
print('%d checks, %d failed' % (count, fails)); sys.exit(fails > 0)
