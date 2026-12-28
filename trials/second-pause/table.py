"""table.py <results folder> <names...>: for every way and mode what each system asked for and what came out."""

import pathlib
import re
import sys

OUT = pathlib.Path(sys.argv[1])
NAMES = sys.argv[2:]
rows = {}
for name in NAMES:
    way = None
    for line in (OUT / (name + ".txt")).read_text(errors="replace").splitlines():
        if line.startswith("== "):
            way = line[3:].strip()
            rows.setdefault(way, {})[name] = {"asked": [], "end": "?", "pauses": []}
            continue
        if way is None:
            continue
        row = rows[way][name]
        found = re.search(r"pause at (-?\d+) bytes, progress (-?\d+) of (-?\d+)", line)
        if found:
            row["pauses"].append(found.group(1) + " (" + found.group(2) + ")")
        found = re.search(r"resume data: (\w+)", line)
        if found and found.group(1) == "NO":
            row["pauses"].append("no data")
        found = re.search(r"(FINISHED|FAILED|TIMEOUT)(.*)", line)
        if found:
            size = re.search(r"file (\d+) bytes, \w+ inode, old version right up to (\d+)", line)
            progress = re.search(r"progress (-?\d+ of -?\d+)", line)
            what = found.group(1)
            if what == "FAILED":
                what += " " + " ".join(found.group(2).split()[:2])
            row["end"] = f"{what} {'size ' + size.group(1) + ' right to ' + size.group(2) if size else 'no file'} progress {progress.group(1) if progress else '-'}"
            row["good"] = bool(size and size.group(1) == size.group(2) == "400000" and found.group(1) == "FINISHED")
    for line in (OUT / (name + ".server.log")).read_text(errors="replace").splitlines():
        found = re.search(r" /f/(.*)/\d+ request (\d+) range=(\S+) if-range=(\S+)", line)
        if found and found.group(1) in rows and name in rows[found.group(1)]:
            asked = found.group(3).replace("bytes=", "")
            rows[found.group(1)][name]["asked"].append(asked + ("" if found.group(4) == "None" or asked == "None" else " if " + found.group(4)[:4]))

print("WHOLE FILES")
modes = []
for way in rows:
    mode = way.split("/")[-1]
    if mode not in modes:
        modes.append(mode)
for mode in modes:
    mine = [way for way in rows if way.endswith("/" + mode) and "/dump/" not in way]
    for name in NAMES:
        good = [way for way in mine if rows[way].get(name, {}).get("good")]
        bad = [way.rsplit("/", 2)[0] for way in mine if way not in good]
        print(f"  {mode:7} {name:28} {len(good):2} of {len(mine)}   not: {', '.join(bad)}")
print()
for way in rows:
    print(way)
    seen = {}
    for name in NAMES:
        row = rows[way].get(name)
        if row:
            text = f"asked {' | '.join(row['asked'])}   pauses {', '.join(row['pauses'])}   {row['end']}"
            seen.setdefault(text, []).append(name)
    for text, names in seen.items():
        print("   ", text)
        print("       ", ", ".join(names))
