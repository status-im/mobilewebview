"""What closed incognito views leave in memory and on disk while the engine goes on."""

import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "test-app" / "e2e"))

from testapp import App

program, results, rounds = Path(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3])
results.mkdir(parents=True, exist_ok=True)
QUERY = (
    "Get-CimInstance Win32_Process -Filter \"Name='msedgewebview2.exe'\" | "
    "Select-Object ProcessId,ParentProcessId,CommandLine,WorkingSetSize,PrivatePageCount,HandleCount | ConvertTo-Json"
)


def show(when: str) -> None:
    out = subprocess.run(["powershell", "-NoProfile", "-Command", QUERY], capture_output=True, text=True, check=True).stdout
    found = json.loads(out) if out.strip() else []
    found = found if isinstance(found, list) else [found]
    kinds: dict[str, list[float]] = {}
    handles = 0
    for process in found:
        line = process["CommandLine"] or ""
        kind = re.search(r"--type=(\S+)", line)
        sub = re.search(r"--utility-sub-type=(\S+)", line)
        name = sub[1].split(".")[0] if sub else kind[1] if kind else "browser"
        kinds.setdefault(name, []).append(process["PrivatePageCount"] / 2**20)
        if name == "browser":
            handles = process["HandleCount"]
    folders = [f for f in Path(os.environ["LOCALAPPDATA"]).glob("*/WebView2/EBWebView/WV2Profile_otr-*") if f.is_dir()]
    sizes = [sum(e.stat().st_size for e in f.rglob("*") if e.is_file()) for f in folders]
    print(
        f"PRIVATE {when}: " + ", ".join(f"{k} {'+'.join(f'{v:.0f}' for v in vs)} MB" for k, vs in sorted(kinds.items()))
        + f"; browser handles {handles}; folders {len(folders)}, {sum(sizes) / 2**20:.1f} MB",
        flush=True,
    )


app = App(program, results / "app.log", in_foreground=True)
for number in range(rounds + 1):
    app.open("downloads")
    if number % 40 == 0:
        time.sleep(3)
        show(f"after {number} incognito views")
        if number == rounds:
            break
    app.load("invoke", action="set_incognito")
    app.load("invoke", action="load_page")
    app.call("go_home")
app.call("go_home")
time.sleep(25)
show("25 s after the last view")
app.quit()
time.sleep(5)
show("after the app")
