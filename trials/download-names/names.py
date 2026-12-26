"""Runs the stand and shows the names that its downloads have got.

names.py <folder for results> <command that runs the stand...>
"""

import json
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

SILENCE = 150
results = Path(sys.argv[1])
results.mkdir(parents=True, exist_ok=True)
app = subprocess.Popen(sys.argv[2:], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
heard = time.monotonic()


def give_up() -> None:
    while app.poll() is None:
        if time.monotonic() - heard > SILENCE:
            print(f"SILENT for {SILENCE} s", flush=True)
            app.kill()
        time.sleep(1)


threading.Thread(target=give_up, daemon=True).start()
seen, asked, files, done = {"before": [], "after": []}, [], {}, False
with open(results / "stand.log", "wb") as log:
    for line in app.stdout:
        log.write(line)
        log.flush()
        found = re.search(rb"STAND (\{.*\})", line)
        if not found:
            continue
        heard = time.monotonic()
        said = json.loads(found[1])
        if "done" in said:
            done = True
            break
        if "error" in said:
            print("ERROR", said, flush=True)
            break
        if "files" in said:
            files[said["version"]] = said["files"]
        else:
            (seen[said["version"]] if "what" in said else asked).append(said)
app.terminate()
(results / "names.json").write_text(json.dumps({"seen": seen, "asked": asked, "files": files}, indent=1), encoding="utf-8")

print(f"{'':24} {'before the repair':36} after it")
for old, new in zip(seen["before"], seen["after"]):
    def cell(one: dict) -> str:
        return f"{one['name'].split('-', 1)[-1]}, {one['state']}{', on disk' if one['onDisk'] else ''}{' LATE' if one['late'] else ''}"
    print(f"{old['what']:24} {cell(old):36} {cell(new)}")
print("\nIn the folder at the end, with the sizes (a whole file has 400000 bytes):")
for version, found in files.items():
    print(f"  {version:6} {found}")
print("\nWhat the library suggested, and what the app chose:")
for one in asked:
    print(f"  {one['version']:6} {'retry' if one['retry'] else 'link ':5} {one['suggested']} -> {one['chosen']}")

if not done or any(one["late"] for some in seen.values() for one in some):
    sys.exit("the stand did not come to its end")
