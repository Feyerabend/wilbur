#!/usr/bin/env python3
"""Writes the LaTeX chapters of the book from the history's pages in www/."""
import os, re
from html.parser import HTMLParser

HERE = os.path.dirname(os.path.abspath(__file__))
WWW = os.path.join(HERE, '..', 'www')
CHAPTERS = 'before cern mosaic wars boom web2 mobile trust now'.split()
APPENDICES = 'dates html http sources'.split()

# Sentences that are true of the pages but not of a book.
BOOK = [
    ('Links go to the live Web. ', 'Addresses were last checked at the end of 2026. '),
    ('The pages of this history are written in the version of January 1997.',
     'This book was first a set of pages, written in the version of January 1997.'),
    ('White is in there. Select the table to see it.', ''),
    ('could not be read for this page', 'could not be read for this history'),
    ('Each step of the bars to the right multiplies the number: thirty dots are ten times as many.',
     'On the bars, equal steps to the right multiply the number by the same amount.'),
]
SPECIAL = {'\\': r'\textbackslash{}', '{': r'\{', '}': r'\}', '$': r'\$', '&': r'\&', '#': r'\#', '%': r'\%',
           '_': r'\_', '^': r'\textasciicircum{}', '~': r'\textasciitilde{}', '\xa0': '~', '<': r'\textless{}', '>': r'\textgreater{}'}
STYLE = {'i': r'\emph{', 'em': r'\emph{', 'cite': r'\emph{', 'b': r'\textbf{', 'strong': r'\textbf{', 'tt': r'\code{', 'kbd': r'\code{', 'small': '{'}
VOID = {'img', 'hr', 'br', 'p', 'param'}


def tex(s, code=False):
    s = ''.join(SPECIAL.get(c, c) for c in s)
    if code: return s.replace('-', '{-}')
    s = re.sub(r'(^|[\s(\[])"', r'\1“', s).replace('"', '”').replace("'", '’')
    return re.sub(r'(\d) (January|February|March|April|May|June|July|August|September|October|November|December)\b', r'\1~\2', s)


class Table:
    def __init__(self): self.rows, self.border = [], False


class Page(HTMLParser):
    def __init__(self, name):
        super().__init__(convert_charrefs=True)
        self.name, self.out, self.stack, self.tables = name, [[]], [], []
        self.pre = self.skip = 0
        self.head = True

    def put(self, s): self.out[-1].append(s)
    def text(self): return ''.join(self.out[-1])

    # ---- tags ----
    def handle_starttag(self, t, attrs):
        a = dict(attrs)
        if t in ('title', 'address'): self.skip += 1
        elif t == 'hr': self.head = False
        elif self.head or self.skip: return
        elif t == 'h1': self.out.append([])
        elif t in ('h2', 'h3'): self.put('\n\n' + (r'\section{' if t == 'h2' else r'\subsection*{'))
        elif t == 'p': self.put('\n\n')
        elif t in STYLE: self.put(STYLE[t]); self.stack.append(t)
        elif t == 'font': self.put(r'\swatch{%s}{' % a['color'])
        elif t == 'pre': self.pre = 1; self.out.append([])
        elif t == 'ul': self.put('\n\\begin{itemize}\n')
        elif t == 'li': self.put('\n\\item ')
        elif t == 'dl': self.put('\n\\begin{description}\n')
        elif t == 'dt': self.dt = True; self.put('\n\\item[{')
        elif t == 'dd': self.put('}]\\leavevmode\\\\ ')
        elif t == 'a': self.a_open(a)
        elif t == 'table':
            self.tables.append(Table()); self.tables[-1].border = 'border' in a; self.out.append([])
        elif t == 'tr': self.cell(); self.tables[-1].rows.append([])
        elif t in ('td', 'th'):
            self.cell(); self.tables[-1].rows[-1].append((t, a)); self.out[-1] = []
        elif t == 'img': self.img(a)

    def cell(self):
        r = self.tables[-1].rows
        if r and r[-1] and len(r[-1][-1]) == 2: r[-1][-1] += (self.text().strip(),)

    def handle_endtag(self, t):
        if t in ('title', 'address'): self.skip -= 1
        elif self.head or self.skip: return
        elif t == 'h1':
            title = re.sub(r'^\d+\.\s*', '', self.text2()); self.put('\\chapter{%s}\\label{ch:%s}\n' % (title, self.name))
        elif t == 'h2': self.put('}\n')
        elif t == 'h3': self.put('}\n')
        elif t in STYLE or t == 'font': self.put('}')
        elif t == 'pre':
            self.pre = 0; body = ''.join(self.out.pop()).strip('\n')
            cut = min((len(l) - len(l.lstrip()) for l in body.split('\n') if l.strip()), default=0)
            body = '\n'.join(l[cut:] for l in body.split('\n'))
            self.put('\n\\begin{Verbatim}\n%s\n\\end{Verbatim}\n' % body)
        elif t == 'ul': self.put('\n\\end{itemize}\n')
        elif t == 'dl': self.put('\n\\end{description}\n')
        elif t == 'a' and self.a_close is None:                                # between chapters: print needs a number
            words = self.text2(); self.put(r'\hyperref[ch:%s]{%s}' % (self.chapter, words))
            if not words.isdigit(): self.put(r' (%s~\ref{ch:%s})' % ('chapter' if self.chapter in CHAPTERS else 'appendix', self.chapter))
        elif t == 'a': self.put(self.a_close)
        elif t == 'table':
            self.cell(); self.out.pop(); self.put(self.table(self.tables.pop()))

    def text2(self): return ''.join(self.out.pop()).strip()

    def a_open(self, a):
        h = a.get('href', '')
        self.a_close = ''
        if re.match('https?:', h):
            u = re.sub(r'([%#&_])', r'\\\1', h)
            self.put(r'\href{%s}{' % u)
            self.a_close = '} \\address{%s}' % u if self.name == 'sources' else '}\\footnote{\\url{%s}}' % u
        elif h.endswith('.html') and '/' not in h and h[:-5] in CHAPTERS + APPENDICES:
            self.chapter = h[:-5]; self.out.append([]); self.a_close = None
        elif h.startswith('dates.html#'): self.chapter = 'dates'; self.out.append([]); self.a_close = None

    def img(self, a):
        if a['src'] == 'bar.png': self.put(r'\sitebar{%s}' % a['width'])
        else: self.put(r'\shot{%s}{%s}' % (a['src'], '.6' if int(a['width']) > 400 else '.98'))

    def handle_data(self, d):
        if self.head or self.skip: return
        if self.pre: self.put(d)
        else: self.put(tex(re.sub(r'[ \t\r\n]+', ' ', d), 'tt' in self.stack[-1:] and self.in_code()))

    def in_code(self):
        t = self.text(); i = t.rfind(r'\code{')
        return i >= 0 and t[i:].count('{') > t[i:].count('}')

    # ---- tables ----
    def table(self, t):
        rows = [[c + ('',) * (3 - len(c)) for c in r] for r in t.rows if r]
        flat = [c for r in rows for c in r]
        if any(r'\shot' in c[2] for c in flat):
            pics = [c[2] for c in flat if r'\shot' in c[2]]; caps = [c[2].strip('{}') for c in flat if r'\shot' not in c[2]]
            if len(pics) == 1: return '\n\n\\begin{figure}[H]\\centering\n%s\n\\caption*{%s}\n\\end{figure}\n\n' % (pics[0], caps[0])
            return '\n\n\\begin{figure}[H]\\centering\n%s\n\\end{figure}\n\n' % '\\hfill\n'.join(
                '\\begin{minipage}[t]{.48\\linewidth}\\centering\\vspace{0pt}%s\\caption*{%s}\\end{minipage}' % (p, c) for p, c in zip(pics, caps))
        if len(flat) == 1:
            return '\n' + flat[0][2] + '\n'
        if self.name == 'html' and any(r'\swatch' in c[2] for c in flat): spec = 'l' * len(rows[0])
        elif any(r'\sitebar' in c[2] for c in flat): spec = 'lrl'
        elif len(rows[0]) == 2: spec = 'lL{.72}' if t.border else 'rL{.78}'
        else: spec = 'llL{.6}'
        if any('METHOD' in c[2] for c in flat): spec = 'L{.36}L{.54}'
        body = []
        for i, r in enumerate(rows):
            cells = [r'\textbf{%s}' % c[2] if c[0] == 'th' and c[2] else c[2] for c in r]
            body.append(' & '.join(cells) + r' \\' + ('\\midrule\\endhead' if i == 0 and all(c[0] == 'th' for c in r) else ''))
        if len(body) <= 16:                                                    # short tables stay on one page
            body[0] = body[0].replace('\\endhead', '')
            return '\n\n\\begin{center}\\small\\begin{tabular}{@{}%s@{}}\n\\toprule\n%s\n\\bottomrule\n\\end{tabular}\\end{center}\n\n' % (spec, '\n'.join(body))
        return '\n\n{\\small\\begin{longtable}{@{}%s@{}}\n\\toprule\n%s\n\\bottomrule\n\\end{longtable}}\n\n' % (spec, '\n'.join(body))


def convert(name):
    s = open(os.path.join(WWW, name + '.html'), encoding='latin-1').read()
    s = re.sub(r'(?is)<HR>\s*<TABLE WIDTH="100%">.*?</TABLE>', '', s)      # Back and Next
    for old, new in BOOK: s = re.sub(re.escape(old).replace(r'\ ', r'\s+'), new, s)
    p = Page(name); p.feed(s); p.close()
    t = ''.join(p.out[0])
    if name in CHAPTERS:                                                      # the years stand under the title
        t = re.sub(r'(\\chapter\{.*?\}\\label\{.*?\})\s*\\emph\{(.*?)\}', r'\1\n\\years{\2}', t, count=1)
    t = re.sub(r'[ \t]+\n', '\n', t)
    t = re.sub(r'\n{3,}', '\n\n', t).strip() + '\n'
    return wrap(t)


def wrap(t):
    import textwrap
    out, verb = [], False
    for l in t.split('\n'):
        verb = verb and not l.startswith(r'\end{Verb') or l.startswith(r'\begin{Verb')
        out.append(l if verb or len(l) < 100 or ' & ' in l else textwrap.fill(l, 100, break_long_words=False, break_on_hyphens=False))
    return '\n'.join(out)


if __name__ == '__main__':
    os.makedirs(os.path.join(HERE, 'chapters'), exist_ok=True)
    for n in CHAPTERS + APPENDICES:
        with open(os.path.join(HERE, 'chapters', n + '.tex'), 'w', encoding='utf-8') as f:
            f.write('%% Made from www/%s.html by chapters.py: change the page, not this file.\n' % n + convert(n))
