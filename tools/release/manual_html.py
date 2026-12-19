#!/usr/bin/env python3
"""manual_html.py <in.md> <out.html> [style-from.html]: the manual's Markdown as the download's HTML page (the head and
style are taken from an existing HTML manual)."""
import re, sys, html

src, out = sys.argv[1], sys.argv[2]
head = None
if len(sys.argv) > 3:
    t = open(sys.argv[3], encoding='utf-8').read()
    i = t.find('<body>')
    head = t[:i + len('<body>')]

def slug(text):
    t = re.sub(r'<[^>]+>', '', text).lower()
    t = re.sub(r'[^\w\- ]', '', t, flags=re.UNICODE)
    return t.replace(' ', '-')

def inline(t):
    codes = []
    def keep(m):
        codes.append('<code>' + html.escape(m.group(1), quote=False) + '</code>')
        return '\x00%d\x00' % (len(codes) - 1)
    t = re.sub(r'`([^`]+)`', keep, t)
    t = html.escape(t, quote=False)
    t = re.sub(r'!\[([^\]]*)\]\(([^)]+)\)', r'<img alt="\1" src="\2">', t)
    t = re.sub(r'\[([^\]]+)\]\(([^)]+)\)', r'<a href="\2">\1</a>', t)
    t = re.sub(r'\*\*(.+?)\*\*', r'<strong>\1</strong>', t, flags=re.S)
    t = re.sub(r'(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])', r'<em>\1</em>', t, flags=re.S)
    t = re.sub(r'\x00(\d+)\x00', lambda m: codes[int(m.group(1))], t)
    return t


LI = r'^(\s*)([-*]|\d+\.)\s+(.*)$'
def render_list(block):
    m = re.match(LI, block[0]); base = len(m.group(1))
    tag = 'ol' if m.group(2)[0].isdigit() else 'ul'
    items = []
    for l in block:
        m2 = re.match(LI, l)
        if m2 and len(m2.group(1)) <= base: items.append([m2.group(3)])
        else: items[-1].append(l)
    out = ['<%s>' % tag]
    for it in items:
        text, sub = [it[0]], []
        for l in it[1:]:
            m3 = re.match(LI, l)
            if sub or (m3 and len(m3.group(1)) > base): sub.append(l)
            else: text.append(l.strip())
        out.append('<li>' + inline('\n'.join(text)) + (render_list(sub) + '\n</li>' if sub else '</li>'))
    out.append('</%s>' % tag)
    return '\n'.join(out)

lines = open(src, encoding='utf-8').read().split('\n')
o = []
i = 0
para = []
def flush():
    global para
    if para:
        o.append('<p>' + inline('\n'.join(para)) + '</p>')
        para = []

while i < len(lines):
    l = lines[i]
    if not l.strip():
        flush(); i += 1; continue
    m = re.match(r'^(#{1,6})\s+(.*)$', l)
    if m:
        flush()
        n = len(m.group(1)); txt = inline(m.group(2))
        o.append('<h%d id="%s">%s</h%d>' % (n, slug(txt), txt, n)); i += 1; continue
    if re.match(r'^(---|\*\*\*)\s*$', l):
        flush(); o.append('<hr>'); i += 1; continue
    if l.startswith('|') and i + 1 < len(lines) and re.match(r'^\|[\s:\-|]+\|\s*$', lines[i + 1]):
        flush()
        cells = lambda r: [c.strip() for c in r.strip().strip('|').split('|')]
        o.append('<table>\n<thead>\n<tr>\n' + ''.join('<th>%s</th>\n' % inline(c) for c in cells(l)) + '</tr>\n</thead>\n<tbody>')
        i += 2
        while i < len(lines) and lines[i].startswith('|'):
            o.append('<tr>\n' + ''.join('<td>%s</td>\n' % inline(c) for c in cells(lines[i])) + '</tr>')
            i += 1
        o.append('</tbody>\n</table>'); continue
    m = re.match(LI, l)
    if m:
        flush()
        base = len(m.group(1)); block = []
        while i < len(lines) and lines[i].strip():
            l2 = lines[i]; m2 = re.match(LI, l2)
            if not (m2 or l2.startswith(' ') or l2.startswith('\t')): break
            if m2 and len(m2.group(1)) < base: break
            block.append(l2); i += 1
        o.append(render_list(block)); continue
    para.append(l); i += 1
flush()
body = '\n'.join(o)
open(out, 'w', encoding='utf-8').write((head or "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Hedron manual</title></head><body>") + '\n' + body + '\n</body></html>\n')
