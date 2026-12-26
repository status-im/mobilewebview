"""Runs the stand and shows what became of the files.

late.py <folder for results> <command that runs the stand...>
"""

import json
import os
import re
import shlex
import subprocess
import sys
import threading
import time
from collections import Counter
from pathlib import Path

from content import content

SILENCE = 100
phone = os.environ.get("PHONE_APP")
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


def read(file: str) -> bytes | None:
    if not phone:
        return Path(file).read_bytes() if Path(file).exists() else None
    there = subprocess.run(["adb", "exec-out", "run-as", phone, "ls", shlex.quote(file)], capture_output=True).stdout.strip()
    if there != file.encode():
        return None
    return subprocess.run(["adb", "exec-out", "run-as", phone, "cat", shlex.quote(file)], capture_output=True, check=True).stdout


threading.Thread(target=give_up, daemon=True).start()
seen, folder, done = [], "", False
with open(results / "stand.log", "wb") as log:
    for line in app.stdout:
        log.write(line)
        log.flush()
        found = re.search(rb"STAND (\{.*\})", line)
        if not found:
            continue
        heard = time.monotonic()
        said = json.loads(found[1])
        if "error" in said and "what" not in said:
            print("ERROR", said, flush=True)
            break
        if "folder" in said:
            folder = said["folder"]
        elif "done" in said:
            done = True
            break
        else:
            seen.append(said)

for one in seen:
    is_, name = [], one["files"][0] + ".bin"
    chosen = one.get("chosen") or name
    found = read(f"{folder}/{chosen}")
    if found is None:
        is_.append("no file")
    elif found == content(name):
        is_.append("whole")
    else:
        same = next((i for i, (a, b) in enumerate(zip(found, content(name))) if a != b), min(len(found), len(content(name))))
        is_.append(f"WRONG FILE: {len(found)} bytes, right up to {same}")
    # Told as completed and whole, or neither.
    right = is_[0] == ("whole" if one["wanted"] == "whole" else "no file") and not one["late"] and not one["left"]
    right = right and (one.get("state") == "completed") == (one["wanted"] == "whole")
    one["is"] = is_[0] + f", {one.get('state')}" + (f" ({one['error']})" if one.get("error") else "") + (", LATE" if one["late"] else "")
    one["is"] += ", LEFT after the cancel" if one["left"] else ""
    one["is"] += f", as {chosen}" if chosen != name else ""
    one["right"] = right
app.terminate()
(results / "late.json").write_text(json.dumps(seen, indent=1), encoding="utf-8")

groups = {}
for one in seen:
    groups.setdefault(one["what"], []).append(one)
for what, some in groups.items():
    print(f"{'ok ' if all(one['right'] for one in some) else 'BAD'} {what}")
    for is_, count in Counter(one["is"] for one in some).items():
        print(f"      {f'{count} x ' if len(some) > 1 else ''}{is_}")
wrong = sum(not one["right"] for one in seen)
print(f"\n{wrong} of {len(seen)} wrong" + ("" if done else ", and the stand did not come to its end"))
sys.exit(1 if wrong or not done else 0)
