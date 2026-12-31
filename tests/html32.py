"""Checks the pages in www/ against the elements and attributes of the HTML 3.2 DTD, and their links.
then/1996-js.html, then/2004.html and then/2015.html go beyond it on purpose: only their links are checked."""
import os, sys
from html.parser import HTMLParser
A = {k: set(v.split()) for k, v in {
 'html': 'version', 'head': '', 'title': '', 'base': 'href', 'meta': 'http-equiv name content', 'link': 'href rel rev title', 'isindex': 'prompt',
 'body': 'background bgcolor text link vlink alink', 'p': 'align', 'div': 'align', 'center': '', 'address': '', 'blockquote': '', 'pre': 'width',
 'hr': 'align noshade size width', 'ul': 'type compact', 'ol': 'type start compact', 'dl': 'compact', 'li': 'type value', 'dt': '', 'dd': '',
 'table': 'align width border cellspacing cellpadding', 'caption': 'align', 'tr': 'align valign', 'form': 'action method enctype',
 'input': 'type name value checked size maxlength src align', 'select': 'name size multiple', 'option': 'selected value', 'textarea': 'name rows cols',
 'a': 'name href rel rev title', 'img': 'src alt align height width border hspace vspace usemap ismap', 'map': 'name', 'area': 'shape coords href nohref alt',
 'font': 'size color', 'basefont': 'size', 'br': 'clear',
 'applet': 'codebase code name alt align width height hspace vspace', 'param': 'name value'}.items()}
A['td'] = A['th'] = set('rowspan colspan align valign nowrap width height'.split())
for h in '123456': A['h' + h] = {'align'}
for t in 'tt i b u strike big small sub sup em strong dfn code samp kbd var cite'.split(): A[t] = set()
EMPTY = {'param', 'base', 'meta', 'link', 'isindex', 'hr', 'input', 'img', 'area', 'br', 'basefont'}
OPT = {'p', 'li', 'dt', 'dd', 'tr', 'td', 'th', 'option', 'html', 'head', 'body'}
NEW = {'then/1996-js.html', 'then/2004.html', 'then/2015.html'}
bad = []; names = {}; links = []
class P(HTMLParser):
    def handle_starttag(s, t, at):
        if s.f in NEW:
            links.extend((s.f, v) for k, v in at if k in ('href', 'src') and '://' not in v); return
        if t not in A: bad.append((s.f, s.getpos(), 'element ' + t)); return
        for k, v in at:
            if k not in A[t]: bad.append((s.f, s.getpos(), t + ' ' + k))
            if k in ('href', 'src', 'action', 'usemap') and '://' not in v: links.append((s.f, v))
        if t in ('a', 'map') and dict(at).get('name'): names[s.f].add(dict(at)['name'])
        if t not in EMPTY: s.st.append(t)
    def handle_endtag(s, t):
        if s.f in NEW: return
        while s.st and s.st[-1] != t and s.st[-1] in OPT: s.st.pop()
        if s.st and s.st[-1] == t: s.st.pop()
        else: bad.append((s.f, s.getpos(), 'stray end of ' + t))
W = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'www')
for f in sorted(os.listdir(W)) + sorted('then/' + n for n in os.listdir(os.path.join(W, 'then'))):
    if f.endswith('.html'):
        p = P(); p.f = f; p.st = []; names[f] = set(); p.feed(open(os.path.join(W, f), encoding='utf-8').read())
for f, v in links:
    path, _, frag = v.partition('#'); path = os.path.normpath(os.path.join(os.path.dirname(f), path)) if path else f
    if not os.path.exists(os.path.join(W, path)) or (frag and frag not in names.get(path, ())): bad.append((f, v, 'broken link'))
for b in bad: print(*b)
print(len(names), 'pages,', len(bad), 'problems'); sys.exit(bool(bad))
