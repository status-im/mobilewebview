"""What the processes of the engine cost with one page on show, and how soon a view comes up."""

import json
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
    "Select-Object ProcessId,ParentProcessId,CommandLine,WorkingSetSize,PrivatePageCount | ConvertTo-Json"
)


def processes() -> list[dict]:
    out = subprocess.run(["powershell", "-NoProfile", "-Command", QUERY], capture_output=True, text=True, check=True)
    found = json.loads(out.stdout)
    return found if isinstance(found, list) else [found]


def show(when: str) -> None:
    rows = []
    for process in processes():
        kind = re.search(r"--type=(\S+)", process["CommandLine"] or "")
        rows.append((kind[1] if kind else "browser", process["PrivatePageCount"] / 2**20, process["WorkingSetSize"] / 2**20))
    renderers = [row for row in rows if row[0] == "renderer"]
    print(
        f"MEMORY {when}: {len(rows)} processes, private {sum(row[1] for row in rows):.0f} MB, "
        f"working set {sum(row[2] for row in rows):.0f} MB; renderers "
        + ", ".join(f"{private:.1f}/{working:.1f}" for _, private, working in sorted(renderers)),
        flush=True,
    )


for number in range(rounds):
    log = results / f"app{number}.log"
    app = App(program, log, in_foreground=True)
    app.open("navigation")
    app.go("/page/One")
    time.sleep(10)
    show(f"round {number}, one page")
    app.kill()
    time.sleep(3)
    print("\n".join(line for line in log.read_text(errors="replace").splitlines() if " READY after" in line), flush=True)
