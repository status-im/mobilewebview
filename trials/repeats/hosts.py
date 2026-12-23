"""Prints the hosts that a net log of Chromium names, with one address of each."""
import collections
import re
import sys

text = open(sys.argv[1], encoding="utf-8", errors="replace").read()
print("size of the log:", len(text))
seen = collections.Counter()
first = {}
for address, host in re.findall(r'"url":"((?:https?|wss?)://([^/"?]+)[^"]*)"', text):
    seen[host] += 1
    first.setdefault(host, address[:200])
for host, count in seen.most_common():
    print(f"HOST {host} x{count} {first[host]}")
names = sorted(set(re.findall(r'"host":"([^"]+)"', text)))
print("NAMES looked up:", ", ".join(names[:80]))
