import re, sys
rows = {}
files = sys.argv[1:]
for f in files:
    name = None
    for line in open(f, encoding='utf-8', errors='replace'):
        if line.startswith('== '):
            name = line[3:].strip()
            rows.setdefault(name, {})[f] = {}
            continue
        if name is None:
            continue
        r = rows[name][f]
        m = re.search(r'asks for the path .*expected (-?\d+)', line)
        if m: r['expected'] = m.group(1)
        m = re.search(r'pause at (-?\d+) bytes, progress (-?\d+ of -?\d+)', line)
        if m: r['pause'] = m.group(1); r['total'] = m.group(2).split(' of ')[1]
        m = re.search(r'resume data: (\w+)', line)
        if m: r['data'] = m.group(1)
        m = re.search(r'(FINISHED|FAILED|TIMEOUT)(.*?)(?:\(progress (-?\d+ of -?\d+), \d+ times\), )?(?:file (\d+) bytes, (same|other) inode, old version right up to (\d+), new one up to (\d+)|no file)', line)
        if m: r['end'] = m.group(1) + (' ' + ' '.join(m.group(2).split()[:2]) if m.group(1) == 'FAILED' else ''); r['prog'] = m.group(3); r['size'] = m.group(4); r['inode'] = m.group(5); r['old'] = m.group(6); r['new'] = m.group(7)
for name in rows:
    out = []
    for f in files:
        r = rows[name].get(f)
        if not r:
            out.append('-'); continue
        out.append(f"exp {r.get('expected')} tot {r.get('total')} data {r.get('data')} | {r.get('end')} {r.get('size')} ({r.get('prog')}) {r.get('inode')} old {r.get('old')} new {r.get('new')}")
    same = len(set(out)) == 1
    print(name + ':')
    for f, o in zip(files, out) if not same else [('all', out[0])]:
        print('   ', f.split('/')[-1].ljust(14), o)
