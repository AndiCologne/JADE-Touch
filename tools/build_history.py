#!/usr/bin/env python3
"""Builds history/fallback.txt for the page "Heute vor 25 / 50 / 100 Jahren" of JADE Touch.

The page loads the events of the day from the German Wikipedia once a day (Wikimedia "On this day" feed, the same
source as here). Without internet it reads this file from the microSD card instead: copy it to /history/fallback.txt.

One line per event, sorted by date and then by year (JADE Touch searches the file by date, the order matters):
    MM-DD|Jahr|Text
for all 366 days (29 February included). Years before Christ are negative. Python 3, no extra packages:
    python3 tools/build_history.py                  # writes history/fallback.txt next to the tools folder
    python3 tools/build_history.py -o /Volumes/SD/history/fallback.txt
The downloads are cached (HISTORY_CACHE, default /tmp/history-cache), so a second run takes seconds.
"""
import argparse, concurrent.futures as cf, datetime, gzip, json, os, sys, time, urllib.error, urllib.request

UA = 'JADE-Touch-build/1.7 (https://github.com/AndiCologne/JADE-Touch)'  # Wikimedia asks for a telling user agent
URL = 'https://api.wikimedia.org/feed/v1/wikipedia/de/onthisday/events/{:02d}/{:02d}'
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
CACHE = os.path.join(os.environ.get('HISTORY_CACHE', '/tmp'), 'history-cache')


def get(url, tries=5):
    for t in range(tries):
        try:
            r = urllib.request.Request(url, headers={'User-Agent': UA, 'Accept': 'application/json', 'Accept-Encoding': 'gzip'})
            with urllib.request.urlopen(r, timeout=90) as f:
                b = f.read()
                if f.headers.get('Content-Encoding') == 'gzip': b = gzip.decompress(b)
                return json.loads(b)
        except urllib.error.HTTPError as e:
            if e.code == 404: return None
            time.sleep(2 + 5 * t)
        except Exception:
            time.sleep(2 + 5 * t)
    raise RuntimeError('nicht erreichbar: ' + url)


def events(m, d):
    """[(year, text), ...] of one day, from the cache or Wikipedia"""
    p = os.path.join(CACHE, f'{m:02d}-{d:02d}.json')
    if os.path.exists(p):
        return [tuple(e) for e in json.load(open(p, encoding='utf-8'))]
    data = get(URL.format(m, d)) or {}
    out = []
    for e in data.get('events', []):
        year, text = e.get('year'), ' '.join(str(e.get('text', '')).split())  # one line, single spaces
        if isinstance(year, int) and text:
            out.append((year, text.replace('|', '/')))  # "|" separates the fields
    json.dump(out, open(p, 'w', encoding='utf-8'), ensure_ascii=False)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('-o', '--out', default=os.path.join(ROOT, 'history', 'fallback.txt'), help='output file')
    ap.add_argument('--since', type=int, default=None,
                    help='only events from this year on (smaller file), e.g. 1900; JADE Touch needs the years 22 to 103 years back')
    ap.add_argument('-j', '--jobs', type=int, default=4, help='parallel downloads (be nice to Wikimedia, default 4)')
    a = ap.parse_args()
    os.makedirs(CACHE, exist_ok=True)
    days = [(dt.month, dt.day) for dt in (datetime.date(2024, 1, 1) + datetime.timedelta(n) for n in range(366))]  # 2024: leap year
    found = {}
    with cf.ThreadPoolExecutor(a.jobs) as ex:
        futs = {ex.submit(events, m, d): (m, d) for m, d in days}
        for i, f in enumerate(cf.as_completed(futs), 1):
            found[futs[f]] = f.result()
            print(f'\r{i}/366 Tage', end='', file=sys.stderr, flush=True)
    print(file=sys.stderr)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    n = 0
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        for m, d in days:
            for year, text in sorted(found[(m, d)], key=lambda e: (e[0], e[1])):
                if a.since is not None and year < a.since: continue
                f.write(f'{m:02d}-{d:02d}|{year}|{text}\n')
                n += 1
    empty = [f'{m:02d}-{d:02d}' for m, d in days if not found[(m, d)]]
    print(f'{n} Ereignisse in {a.out} ({os.path.getsize(a.out) / 1048576:.1f} MB)' + (f', ohne Ereignisse: {", ".join(empty)}' if empty else ''),
          file=sys.stderr)


if __name__ == '__main__':
    main()
