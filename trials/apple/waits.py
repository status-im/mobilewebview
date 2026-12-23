"""How long did each page wait before WebKit let its process load it? waits.py <log of WebKit>"""
import re, sys

STEP = re.compile(r'\S+ (\d+):(\d+):([\d.]+) .*?\[(\d+):\w+\].*navigationID=(\d+)\] ProvisionalPageProxy::(\w+)')
made, waits, lines = {}, [], 0
for line in open(sys.argv[1], errors='replace'):
    lines += 1
    step = STEP.match(line)
    if not step:
        continue
    now = int(step[1]) * 3600 + int(step[2]) * 60 + float(step[3])
    page = step[4], step[5]
    if step[6] == 'ProvisionalPageProxy':
        made[page] = now
    elif step[6] == 'loadRequest' and page in made:
        waits.append(now - made.pop(page))
long = sorted(wait for wait in waits if wait >= 0.5)
print('WAITS %d pages of another site, %d of them waited for 0.5 s and more: %s (%d lines, %d never loaded)' % (
    len(waits), len(long), ', '.join('%.2f' % wait for wait in long), lines, len(made)))
