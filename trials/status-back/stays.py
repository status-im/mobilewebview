"""What the wallet of a page still did after the page had started to leave: stays.py <visits.json>"""

import json
import sys

rows = {}


def count(kind, what, one):
    row = rows.setdefault((kind, what), {"answered": 0})
    if one and "result" in one:
        row["answered"] += 1
    else:
        why = json.dumps(one["error"]) if one and "error" in one else "silence" if one else "not asked"
        row[why] = row.get(why, 0) + 1


visits = json.load(open(sys.argv[1], encoding="utf-8"))
for visit in visits:
    seen = visit["seen"] or {}
    count(visit["visit"], "the first request", seen.get("early"))
    if visit["visit"] == "a page and a download":
        count(visit["visit"], "a signature asked before the download", seen.get("waiting"))
        count(visit["visit"], "a request after the download", seen.get("stayed"))
        count(visit["visit"], "beforeunload came", {"result": 1} if seen.get("left") else None)
for (kind, what), row in rows.items():
    print(f"{kind:28} {what:40} {row}")
