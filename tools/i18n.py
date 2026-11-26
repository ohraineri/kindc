#!/usr/bin/env python3
import argparse
import datetime
import os
import re
import sys

KEYWORDS = {
    '_': ('id',),
    'N_': ('id',),
    'tr': ('id',),
    'trc': ('ctx', 'id'),
    'trn': ('id', 'plural'),
    'trnf': (None, None, 'id', 'plural'),
    'KINDC_TR': (None, 'id'),
    'KINDC_TRN': (None, 'id', 'plural'),
    'KINDC_N': ('id',),
}

PLURALS = {
    'pt_BR': 'nplurals=2; plural=(n > 1);',
    'pt': 'nplurals=2; plural=(n != 1);',
    'fr': 'nplurals=2; plural=(n > 1);',
    'ja': 'nplurals=1; plural=0;',
    'zh': 'nplurals=1; plural=0;',
    'ko': 'nplurals=1; plural=0;',
    'tr': 'nplurals=2; plural=(n != 1);',
    'ru': 'nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);',
    'uk': 'nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);',
    'pl': 'nplurals=3; plural=(n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);',
    'cs': 'nplurals=3; plural=(n==1) ? 0 : (n>=2 && n<=4) ? 1 : 2;',
    'ar': 'nplurals=6; plural=(n==0 ? 0 : n==1 ? 1 : n==2 ? 2 : n%100>=3 && n%100<=10 ? 3 : n%100>=11 ? 4 : 5);',
}


def decode_c(body):
    out = bytearray()
    i = 0
    raw = body.encode('utf-8')
    while i < len(raw):
        c = raw[i]
        if c != 0x5C:
            out.append(c)
            i += 1
            continue
        i += 1
        e = chr(raw[i])
        simple = {'n': 10, 't': 9, 'r': 13, 'a': 7, 'b': 8, 'f': 12, 'v': 11, '\\': 92, '"': 34, "'": 39, '?': 63}
        if e in simple:
            out.append(simple[e])
            i += 1
        elif e == 'x':
            j = i + 1
            while j < len(raw) and chr(raw[j]) in '0123456789abcdefABCDEF':
                j += 1
            out.append(int(raw[i + 1:j], 16) & 0xFF)
            i = j
        elif e in '01234567':
            j = i
            while j < len(raw) and j < i + 3 and chr(raw[j]) in '01234567':
                j += 1
            out.append(int(raw[i:j], 8) & 0xFF)
            i = j
        else:
            out.append(raw[i])
            i += 1
    return out.decode('utf-8', errors='replace')


def strip_comments(src):
    out = []
    i = 0
    n = len(src)
    while i < n:
        if src.startswith('//', i):
            j = src.find('\n', i)
            i = n if j < 0 else j
        elif src.startswith('/*', i):
            j = src.find('*/', i + 2)
            seg = src[i:(n if j < 0 else j + 2)]
            out.append('\n' * seg.count('\n'))
            i = n if j < 0 else j + 2
        elif src[i] == '"':
            j = i + 1
            while j < n and src[j] != '"':
                j += 2 if src[j] == '\\' else 1
            out.append(src[i:j + 1])
            i = j + 1
        elif src[i] == "'":
            j = i + 1
            while j < n and src[j] != "'":
                j += 2 if src[j] == '\\' else 1
            out.append(src[i:j + 1])
            i = j + 1
        else:
            out.append(src[i])
            i += 1
    return ''.join(out)


def split_args(src, i):
    depth = 1
    args = []
    start = i
    n = len(src)
    while i < n and depth:
        c = src[i]
        if c == '"':
            i += 1
            while src[i] != '"':
                i += 2 if src[i] == '\\' else 1
        elif c == "'":
            i += 1
            while src[i] != "'":
                i += 2 if src[i] == '\\' else 1
        elif c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
            if depth == 0:
                args.append((start, i))
                break
        elif c == ',' and depth == 1:
            args.append((start, i))
            start = i + 1
        i += 1
    return args


LITERAL = re.compile(r'\s*((?:"(?:[^"\\\n]|\\.)*"\s*)+)\s*$', re.S)


def literal(text):
    m = LITERAL.fullmatch(text)
    if not m:
        return None
    return decode_c(''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1), re.S)))


def extract_file(path, rel, entries, order):
    src = strip_comments(open(path, encoding='utf-8').read())
    pat = re.compile(r'(?<![A-Za-z0-9_])(' + '|'.join(map(re.escape, sorted(KEYWORDS, key=len, reverse=True))) + r')\s*\(')
    for m in pat.finditer(src):
        before = src[max(0, m.start() - 12):m.start()]
        if re.search(r'(define\s+|\*\s*)$', before) or re.search(r'(const char \*|char \*)\s*$', before):
            continue
        spec = KEYWORDS[m.group(1)]
        args = split_args(src, m.end())
        if len(args) < len([s for s in spec if s]):
            continue
        vals = {}
        ok = True
        for role, (a, b) in zip(spec, args):
            if role is None:
                continue
            v = literal(src[a:b])
            if v is None:
                ok = False
                break
            vals[role] = v
        if not ok or not vals.get('id'):
            continue
        key = (vals.get('ctx'), vals['id'])
        line = src.count('\n', 0, m.start()) + 1
        if key not in entries:
            entries[key] = {'ctx': vals.get('ctx'), 'id': vals['id'], 'plural': vals.get('plural'), 'refs': []}
            order.append(key)
        elif vals.get('plural') and not entries[key]['plural']:
            entries[key]['plural'] = vals['plural']
        entries[key]['refs'].append('%s:%d' % (rel, line))


def extract(src_dirs, base):
    entries = {}
    order = []
    for d in src_dirs:
        for root, _, files in sorted(os.walk(d)):
            for f in sorted(files):
                if f.endswith(('.c', '.h')):
                    p = os.path.join(root, f)
                    extract_file(p, os.path.relpath(p, base), entries, order)
    return [entries[k] for k in order]


def po_quote(s):
    s = s.replace('\\', '\\\\').replace('"', '\\"').replace('\t', '\\t').replace('\r', '\\r')
    parts = s.split('\n')
    lines = [p + '\\n' for p in parts[:-1]] + ([parts[-1]] if parts[-1] else [])
    if len(lines) <= 1:
        return '"%s"' % (lines[0] if lines else '')
    return '""\n' + '\n'.join('"%s"' % l for l in lines)


CONV = re.compile(r'%(?:(\d+)\$)?[-+ #0\']*(\d+|\*)?(?:\.(\d+|\*))?(hh|h|ll|l|L|q|j|z|t)?([diouxXcfeEgGaAFspn%])')


def conversions(s):
    out = []
    seq = 0
    for m in CONV.finditer(s):
        if m.group(5) == '%':
            continue
        pos = int(m.group(1)) if m.group(1) else None
        if pos is None:
            seq += 1
            pos = seq
        c = m.group(5)
        cls = 'i' if c in 'diouxXc' else 'f' if c in 'feEgGaAF' else c
        out.append((pos, (m.group(4) or '') + cls))
    return out


def is_c_format(s):
    return bool(conversions(s))


def compatible(src, tr):
    a = conversions(src)
    b = conversions(tr)
    if not a:
        return not b
    sa = set(a)
    return all(x in sa for x in b)


def parse_po(path):
    entries = []
    cur = None
    field = None
    header_comments = []

    def unq(s):
        s = s.strip()
        if not (s.startswith('"') and s.endswith('"')):
            return ''
        return decode_c(s[1:-1])

    def flush():
        nonlocal cur
        if cur and cur.get('id') is not None:
            entries.append(cur)
        cur = None

    for raw in open(path, encoding='utf-8'):
        line = raw.rstrip('\n')
        s = line.strip()
        if not s:
            flush()
            field = None
            continue
        if s.startswith('#~'):
            continue
        if s.startswith('#'):
            if cur and cur.get('id') is not None:
                flush()
            if cur is None:
                cur = {'comments': [], 'flags': set(), 'forms': {}}
            if s.startswith('#,'):
                cur['flags'] |= {f.strip() for f in s[2:].split(',') if f.strip()}
            elif s.startswith('#.') or s.startswith('# ') or s == '#':
                cur['comments'].append(line)
            continue
        if cur is None:
            cur = {'comments': [], 'flags': set(), 'forms': {}}
        if s.startswith('msgctxt'):
            if cur.get('id') is not None:
                flush()
                cur = {'comments': [], 'flags': set(), 'forms': {}}
            cur['ctx'] = unq(s[7:])
            field = ('ctx',)
        elif s.startswith('msgid_plural'):
            cur['plural'] = unq(s[12:])
            field = ('plural',)
        elif s.startswith('msgid'):
            if cur.get('id') is not None:
                flush()
                cur = {'comments': [], 'flags': set(), 'forms': {}}
            cur['id'] = unq(s[5:])
            field = ('id',)
        elif s.startswith('msgstr['):
            k = int(s[7:s.index(']')])
            cur['forms'][k] = unq(s[s.index(']') + 1:])
            field = ('form', k)
        elif s.startswith('msgstr'):
            cur['forms'][0] = unq(s[6:])
            field = ('form', 0)
        elif s.startswith('"') and field:
            if field[0] == 'form':
                cur['forms'][field[1]] += unq(s)
            else:
                cur[field[0]] = cur.get(field[0], '') + unq(s)
    flush()
    return entries


def header_of(entries):
    for e in entries:
        if e['id'] == '' and not e.get('ctx'):
            return e
    return None


def header_text(lang, name, plural):
    now = datetime.datetime.now().strftime('%Y-%m-%d %H:%M%z') or ''
    return ('Project-Id-Version: kindc\n'
            'Report-Msgid-Bugs-To: \n'
            'POT-Creation-Date: %s\n'
            'Language: %s\n'
            'X-Language-Name: %s\n'
            'MIME-Version: 1.0\n'
            'Content-Type: text/plain; charset=UTF-8\n'
            'Content-Transfer-Encoding: 8bit\n'
            'Plural-Forms: %s\n') % (now, lang, name, plural)


def write_po(path, header, items, translations=None, nplurals=2, comments=None):
    translations = translations or {}
    comments = comments or {}
    with open(path, 'w', encoding='utf-8') as f:
        f.write('msgid ""\nmsgstr %s\n' % po_quote(header))
        for e in items:
            key = (e.get('ctx'), e['id'])
            f.write('\n')
            for c in comments.get(key, []):
                f.write(c + '\n')
            if e.get('refs'):
                refs = ' '.join(e['refs'])
                while len(refs) > 76:
                    cut = refs.rfind(' ', 0, 76)
                    if cut <= 0:
                        break
                    f.write('#: %s\n' % refs[:cut])
                    refs = refs[cut + 1:]
                f.write('#: %s\n' % refs)
            text = e['id'] + (e.get('plural') or '')
            flags = []
            if key in translations and translations[key].get('fuzzy'):
                flags.append('fuzzy')
            if is_c_format(text):
                flags.append('c-format')
            if flags:
                f.write('#, %s\n' % ', '.join(flags))
            if e.get('ctx') is not None:
                f.write('msgctxt %s\n' % po_quote(e['ctx']))
            f.write('msgid %s\n' % po_quote(e['id']))
            tr = translations.get(key, {}).get('forms', {})
            if e.get('plural'):
                f.write('msgid_plural %s\n' % po_quote(e['plural']))
                for k in range(nplurals):
                    f.write('msgstr[%d] %s\n' % (k, po_quote(tr.get(k, ''))))
            else:
                f.write('msgstr %s\n' % po_quote(tr.get(0, '')))


def nplurals_of(header):
    m = re.search(r'nplurals\s*=\s*(\d+)', header or '')
    return int(m.group(1)) if m else 2


def header_field(header, name):
    m = re.search(r'^%s:\s*(.*)$' % re.escape(name), header or '', re.M)
    return m.group(1).strip() if m else ''


def cmd_extract(a):
    items = extract(a.src, a.base)
    os.makedirs(a.po, exist_ok=True)
    pot = os.path.join(a.po, a.domain + '.pot')
    write_po(pot, header_text('', '', 'nplurals=INTEGER; plural=EXPRESSION;'), items)
    print('%s: %d messages' % (pot, len(items)))
    return items


def po_files(a):
    return sorted(os.path.join(a.po, f) for f in os.listdir(a.po) if f.endswith('.po')) if os.path.isdir(a.po) else []


def cmd_update(a):
    items = cmd_extract(a)
    for path in po_files(a):
        old = parse_po(path)
        hdr = header_of(old)
        header = hdr['forms'].get(0, '') if hdr else header_text(os.path.basename(path)[:-3], '', 'nplurals=2; plural=(n != 1);')
        tr = {(e.get('ctx'), e['id']): {'forms': e['forms'], 'fuzzy': 'fuzzy' in e['flags']} for e in old if e['id']}
        comments = {(e.get('ctx'), e['id']): e['comments'] for e in old if e['id'] and e['comments']}
        write_po(path, header, items, tr, nplurals_of(header), comments)
        print('%s: updated' % path)


def cmd_check(a):
    bad = 0
    for path in po_files(a):
        entries = parse_po(path)
        hdr = header_of(entries)
        header = hdr['forms'].get(0, '') if hdr else ''
        n = nplurals_of(header)
        total = done = fuzzy = 0
        for e in entries:
            if not e['id']:
                continue
            total += 1
            if 'fuzzy' in e['flags']:
                fuzzy += 1
                continue
            forms = e['forms']
            if not any(forms.values()):
                continue
            done += 1
            for k, v in forms.items():
                if not v:
                    continue
                src = e['plural'] if e.get('plural') and k > 0 else e['id']
                if e.get('plural') and k == 0 and not compatible(e['id'], v):
                    src = e['plural']
                if not compatible(src, v):
                    bad += 1
                    print('%s: incompatible format in %r -> %r' % (path, e['id'], v))
            if e.get('plural') and len([v for v in forms.values() if v]) < n:
                print('%s: missing plural forms in %r' % (path, e['id']))
        pct = 100.0 * done / total if total else 100.0
        print('%-24s %-22s %4d/%-4d translated (%.0f%%)%s' % (os.path.basename(path), header_field(header, 'X-Language-Name'),
                                                          done, total, pct, ', %d fuzzy' % fuzzy if fuzzy else ''))
    return 1 if bad else 0


def cmd_init(a):
    items = cmd_extract(a)
    path = os.path.join(a.po, a.lang + '.po')
    if os.path.exists(path):
        print('%s already exists; use update' % path)
        return 1
    plural = PLURALS.get(a.lang) or PLURALS.get(a.lang.split('_')[0]) or 'nplurals=2; plural=(n != 1);'
    write_po(path, header_text(a.lang, a.name or a.lang, plural), items, {}, nplurals_of(plural))
    print('%s created. Translate the msgstr entries and run: make po-check && make' % path)
    return 0


def main():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description='Kindc translation tools')
    ap.add_argument('--src', action='append', help='source folder (default: src)')
    ap.add_argument('--po', help='folder with the .po files (default: po)')
    ap.add_argument('--domain', default='kindc', help='name of the .pot file')
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('extract')
    sub.add_parser('update')
    sub.add_parser('check')
    ini = sub.add_parser('init')
    ini.add_argument('lang')
    ini.add_argument('name', nargs='?')
    a = ap.parse_args()
    a.base = here
    a.src = [os.path.abspath(s) for s in (a.src or [os.path.join(here, 'src')])]
    a.po = os.path.abspath(a.po or os.path.join(here, 'po'))
    if a.cmd == 'extract':
        cmd_extract(a)
        return 0
    if a.cmd == 'update':
        cmd_update(a)
        return 0
    if a.cmd == 'check':
        return cmd_check(a)
    return cmd_init(a)


if __name__ == '__main__':
    sys.exit(main())
