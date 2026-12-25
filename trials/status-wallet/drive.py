"""Runs the stand and counts whose wallet its visits have got.

drive.py <folder for results> <command that runs the stand...>
SHOT in the environment: a command that puts a picture of the screen into the file {}.
"""

import json
import os
import re
import subprocess
import sys
import threading
import time
from collections import defaultdict
from pathlib import Path
from statistics import median

SILENCE = 300
results = Path(sys.argv[1])
results.mkdir(parents=True, exist_ok=True)
shot = os.environ.get("SHOT")
app = subprocess.Popen(sys.argv[2:], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
heard = time.monotonic()


def give_up() -> None:
    while app.poll() is None:
        if time.monotonic() - heard > SILENCE:
            print(f"SILENT for {SILENCE} s", flush=True)
            app.kill()
        time.sleep(1)


threading.Thread(target=give_up, daemon=True).start()
visits, done = [], False
with open(results / "stand.log", "wb") as log:
    for line in app.stdout:
        log.write(line)
        log.flush()
        if b"user agent:" in line or b"WebEngine " in line:
            print(line.decode(errors="replace").strip(), flush=True)
        found = re.search(rb"STAND (\{.*\})", line)
        if not found:
            continue
        heard = time.monotonic()
        said = json.loads(found[1])
        if "picture" in said:
            if shot:
                try:
                    subprocess.run(shot.format(results / f"{said['picture']}.png"), shell=True, check=False, timeout=30)
                except subprocess.TimeoutExpired:
                    print("no picture of", said["picture"], flush=True)
        elif "done" in said:
            done = True
            break
        else:
            visits.append(said)
            if len(visits) % 25 == 0:
                print(f"{len(visits)} visits", flush=True)
app.terminate()
(results / "visits.json").write_text(json.dumps(visits, indent=1), encoding="utf-8")

kinds = defaultdict(list)
for visit in visits:
    kinds[visit["visit"]].append(visit)
print(f"\n{'visits':32} {'all':>4} {'lost':>5} {'as Status':>9} {'late for parsed':>15} {'for load':>8} "
      f"{'unfinished':>10} {'1st request':>11} {'asked twice':>11} | medians in ms: {'answer':>7} {'SDK':>6} {'parsed':>7} {'load':>6} "
      f"{'asked':>6} {'got':>6}")
for name, kind in kinds.items():
    pages = [visit["seen"] for visit in kind if visit["seen"]]
    # The page has got the wallet of the dApp itself, and no longer gets ours.
    lost = [page for page in pages if page["owner"] != "Status"]
    # The list of the dApp has "Status", with another wallet behind the name.
    renamed = [page for page in pages if any(who == "Status" != whose for _, who, whose in page["announced"])]
    # What a dApp finds that looks at window.ethereum only once.
    at_parsed = [page for page in pages if page.get("ownerAtParsed") != "Status"]
    at_load = [page for page in pages if page.get("ownerAtLoad") != "Status"]
    unfinished = [visit for visit in kind if not visit["seen"] or "answered" not in visit["seen"]]
    # Our wallet was there, and the request made at that moment got its answer.
    early = [page["early"] for page in pages if "early" in page]
    good = [one for one in early if one.get("result") == "0x1"]

    def middle(values: list) -> str:
        return str(round(median(values))) if values else "-"

    print(f"{name:32} {len(kind):4} {len(lost):5} {len(renamed):9} {len(at_parsed):15} {len(at_load):8} "
          f"{len(unfinished):10} {f'{len(good)}/{len(early)}':>11} "
          f"{f'''{sum(visit['askedTwice'] for visit in kind)}/{sum(visit['asked'] for visit in kind)}''':>11} | {'':15}"
          f"{middle([page['answered'] for page in pages if 'answered' in page]):>7} "
          f"{middle([at for page in pages for at, whose in page['owners'] if whose == 'MetaMask SDK']):>6} "
          f"{middle([page['parsed'] for page in pages if 'parsed' in page]):>7} "
          f"{middle([page['load'] for page in pages if 'load' in page]):>6} "
          f"{middle([one['asked'] for one in early]):>6} {middle([one['got'] for one in good]):>6}")
print()
for visit in visits:
    page = visit["seen"] or {}
    if "frame" in page:
        print(visit["number"], "in a frame:", json.dumps(page["frame"]))
    if "assign" in page:
        print(visit["number"], "assigned by the page:", json.dumps(page["assign"]))
    if visit["visit"] == "link to another site" or page.get("early", {}).get("result", "0x1") != "0x1" \
            or "error" in page.get("early", {}):
        print(visit["number"], visit["visit"], "|", json.dumps(
            {key: page.get(key) for key in ("owner", "answered", "load", "now", "early", "announced", "accounts")}))
print()
for name, kind in kinds.items():
    pages = [visit for visit in kind if visit["seen"]]
    for title, some in (("ran once", [v for v in pages if "ranAgain" not in v["seen"]]),
                        ("ran again", [v for v in pages if "ranAgain" in v["seen"]])):
        first = sum(v["seen"].get("early", {}).get("result") == "0x1" for v in some)
        later = sum(v["seen"].get("later", {}).get("result") == "0x1" for v in some)
        twice = sum(v["askedTwice"] > 0 for v in some)
        print(f"{name:32} scripts {title:9} {len(some):4} | answered: first request {first}, later request {later} "
              f"| a request came twice {twice}")
for visit in visits:
    page = visit["seen"] or {}
    if "ranAgain" in page:
        print(visit["number"], "ran again:", json.dumps(
            {key: page.get(key) for key in ("start", "answered", "ranAgain", "early", "later")}), "twice", visit["askedTwice"])
for visit in visits:
    if visit["pressed"]:
        page = visit["seen"]
        print(visit["number"], visit["visit"], "| behind Status:", page["owner"], "| account on the page before:",
              repr(page.get("accounts")), "|", json.dumps(visit["pressed"]))
lost = [visit for visit in visits if visit["seen"] and visit["seen"]["owner"] != "Status"]
for visit in lost[:3]:
    print("LOST", json.dumps(visit))
if not done:
    sys.exit("the stand did not come to its end")
