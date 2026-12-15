#!/usr/bin/env python3
"""Builds JADE_Touch/promis.h: for every day of the year the best-known living people born on that day.

Source: the births list of the German Wikipedia ("15. Dezember" etc., via the Wikimedia "On this day" feed), Wikidata
(living? picture?) and the page views of the German articles over the last 12 months (who is well known here).
Only people with a picture on Wikimedia Commons are taken; the 250 px thumbnail must be a baseline JPEG (the decoder
on the ESP32 cannot read progressive JPEGs). Run it once a year or so: python3 tools/promis.py
"""
import concurrent.futures as cf, datetime, gzip, io, json, os, re, sys, time, unicodedata, urllib.parse, urllib.request

UA = 'JADE-Touch-build/1.3 (https://github.com/AndiCologne/JADE-Touch)'
PER_DAY, KEEP, CANDIDATES = 5, 8, 40  # KEEP: stored per day, so blocked names can be replaced
# not celebrated on this display: dictators, terrorists, people convicted of serious crimes, and a few personal choices
# (names exactly as in the list)
BLOCK = {
    # dictators and autocratic rulers
    'Kim Jong-un', 'Aljaksandr Lukaschenka', 'Baschar al-Assad', 'Xi Jinping', 'Modschtaba Chamenei', 'Miguel Díaz-Canel', 'Raúl Castro',
    # convicted war criminals, terrorists
    'Radovan Karadžić', 'Hashim Thaçi', 'Christian Klar',
    # murderers
    'Dennis Rader', 'Mark David Chapman', 'Marc Dutroux',
    # convicted of sexual crimes
    'Harvey Weinstein', 'R. Kelly', 'Sean Combs', 'Gérard Depardieu', 'Mike Tyson',
    # chosen by the owner of this JADE Touch
    'Donald Trump', 'Uli Hoeneß', 'Recep Tayyip Erdoğan', 'Viktor Orbán', 'Bill Cosby', 'Sebastian Hoeneß',
    'Donald Trump Jr.', 'Melania Trump', 'Ivanka Trump', 'Eric Trump', 'Barron Trump', 'Tiffany Trump', 'Lara Trump', 'Jared Kushner',
}
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'JADE_Touch', 'promis.h')
CACHE = os.path.join(os.environ.get('PROMIS_CACHE', '/tmp'), 'promis-cache')
os.makedirs(CACHE, exist_ok=True)


def get(url, data=None, accept='application/json', tries=5):
    for t in range(tries):
        try:
            r = urllib.request.Request(url, data=data, headers={'User-Agent': UA, 'Accept': accept, 'Accept-Encoding': 'gzip'})
            with urllib.request.urlopen(r, timeout=90) as f:
                b = f.read()
                if f.headers.get('Content-Encoding') == 'gzip': b = gzip.decompress(b)
                return b, f.geturl()
        except urllib.error.HTTPError as e:
            if e.code == 404: return None, url
            time.sleep(2 + 5 * t)
        except Exception:
            time.sleep(2 + 5 * t)
    return None, url


def cached(name, fn):
    p = os.path.join(CACHE, name)
    if os.path.exists(p): return json.load(open(p))
    v = fn()
    json.dump(v, open(p, 'w'))
    return v


def births(m, d):
    b, _ = get(f'https://api.wikimedia.org/feed/v1/wikipedia/de/onthisday/births/{m:02d}/{d:02d}')
    out = []
    for e in json.loads(b)['births']:
        p = (e.get('pages') or [None])[0]
        if p and p.get('wikibase_item') and e.get('year', 0) >= 1920:
            out.append({'y': e['year'], 'q': p['wikibase_item'], 't': p['title'], 'n': p.get('normalizedtitle', p['title']),
                        'd': p.get('description', '')})
    return out


def wikidata(qids):
    vals = ' '.join('wd:' + q for q in qids)
    sp = f'''SELECT ?p ?sl ?img ?dead WHERE {{ VALUES ?p {{ {vals} }} ?p wdt:P31 wd:Q5; wikibase:sitelinks ?sl .
      OPTIONAL {{ ?p wdt:P18 ?img }} OPTIONAL {{ ?p wdt:P570 ?dead }} }}'''
    b, _ = get('https://query.wikidata.org/sparql', urllib.parse.urlencode({'query': sp}).encode(), 'application/sparql-results+json')
    res = {}
    for r in json.loads(b)['results']['bindings']:
        q = r['p']['value'].rsplit('/', 1)[1]
        e = res.setdefault(q, {'sl': int(r['sl']['value']), 'img': None, 'dead': False})
        if 'dead' in r: e['dead'] = True
        if 'img' in r and not e['img']: e['img'] = urllib.parse.unquote(r['img']['value'].rsplit('/', 1)[1])
    return res


END = datetime.date.today().replace(day=1) - datetime.timedelta(days=1)
START = (END - datetime.timedelta(days=364)).replace(day=1)


def views(title):
    t = urllib.parse.quote(title.replace(' ', '_'), safe='')
    b, _ = get(f'https://wikimedia.org/api/rest_v1/metrics/pageviews/per-article/de.wikipedia/all-access/user/{t}/monthly/'
               f'{START:%Y%m%d}00/{END:%Y%m%d}00')
    return sum(i['views'] for i in json.loads(b)['items']) if b else 0


def thumb(img):  # path of the 250 px thumbnail below /wikipedia/commons/thumb/, or None if the ESP32 cannot show it
    b, url = get('https://commons.wikimedia.org/wiki/Special:FilePath/' + urllib.parse.quote(img) + '?width=250', accept='image/*')
    if not b or b[:2] != b'\xff\xd8': return None
    i = 2
    while i + 9 < len(b):
        if b[i] != 0xFF: return None
        m, L = b[i + 1], b[i + 2] << 8 | b[i + 3]
        if m in (0xC0, 0xC1): break      # baseline
        if 0xC2 <= m <= 0xCF and m not in (0xC4, 0xC8, 0xCC): return None  # progressive, lossless ...
        i += 2 + L
    else:
        return None
    m = re.search(r'/wikipedia/commons/thumb/(.+?)(\?|$)', url)
    return m.group(1) if m else None


def short(desc, n=90):
    desc = re.sub(r'\s+', ' ', desc).strip()
    if len(desc) <= n: return desc
    cut = desc[:n].rsplit(' ', 1)[0].rstrip(',;')
    return cut + ' ...'


def day(m, d):
    def work():
        b = births(m, d)
        wd = {}
        for i in range(0, len(b), 150): wd.update(wikidata([x['q'] for x in b[i:i + 150]]))
        alive = [x for x in b if x['q'] in wd and not wd[x['q']]['dead'] and wd[x['q']]['img']]
        # page views are many requests: only for the most linked people and the German-speaking ones
        alive.sort(key=lambda x: -wd[x['q']]['sl'])
        pick = alive[:CANDIDATES] + [x for x in alive[CANDIDATES:] if re.search(r'deutsch|österreich|schweiz', x['d'])][:20]
        with cf.ThreadPoolExecutor(8) as ex:
            for x, v in zip(pick, ex.map(lambda x: views(x['t']), pick)): x['v'] = v
        pick.sort(key=lambda x: -x['v'])
        out = []
        for x in pick:
            if len(out) >= KEEP: break
            th = thumb(wd[x['q']]['img'])
            if th: out.append({'y': x['y'], 'n': x['n'], 'd': short(x['d']), 'i': th, 'v': x['v']})
        return out
    return cached(f'{m:02d}{d:02d}.json', work)


TYPO = {'„': '"', '“': '"', '”': '"', '‚': "'", '‘': "'", '’': "'", '–': '-', '—': '-', '…': '...', '\u00a0': ' '}


def latin1(s):  # the display fonts have Latin-1 only: typography to ASCII, other letters without their accents (Š -> S)
    out = ''
    for ch in s:
        ch = TYPO.get(ch, ch)
        if all(ord(c) < 256 for c in ch): out += ch
        else: out += ''.join(c for c in unicodedata.normalize('NFKD', ch) if ord(c) < 256 and not unicodedata.combining(c))
    return out


def cstr(s):
    s = latin1(s)
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def main():
    days = [(m, d) for m in range(1, 13) for d in range(1, 32) if d <= [31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][m - 1]]
    res = {}
    with cf.ThreadPoolExecutor(4) as ex:  # four days at a time
        for (m, d), r in zip(days, ex.map(lambda md: day(*md), days)):
            res[(m, d)] = [p for p in r if p['n'] not in BLOCK][:PER_DAY]
            print(f'{d:02d}.{m:02d}. ' + ', '.join(f"{p['n']} ({p['v']})" for p in res[(m, d)]), flush=True)
    with open(OUT, 'w') as f:
        f.write('#pragma once\n// Generated by tools/promis.py from Wikipedia/Wikidata (CC BY-SA / CC0) - do not edit.\n')
        f.write(f'// Best-known living people per birthday (page views of the German Wikipedia {START:%m/%Y}-{END:%m/%Y}).\n')
        f.write('// Entry: "year|name|description|path of the 250 px thumbnail below https://upload.wikimedia.org/wikipedia/commons/thumb/"\n')
        f.write('const char *const PROMIS[] PROGMEM = {\n')
        idx, n = [], 0
        for (m, d) in days:
            idx.append(n)
            for p in res[(m, d)]:
                f.write('  ' + cstr(f"{p['y']}|{p['n']}|{p['d']}|{p['i']}") + ',\n')
                n += 1
        f.write('};\n')
        f.write(f'const int PROMI_N = {n};\n')
        f.write('// first entry per day of the year (index 0 = 1 January, 59 = 29 February), PROMI_DAY[366] = end\n')
        f.write('const uint16_t PROMI_DAY[367] = {' + ', '.join(map(str, idx + [n])) + '};\n')
    print('->', OUT, n, 'Einträge')


if __name__ == '__main__':
    main()
