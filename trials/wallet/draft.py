"""The live scenarios with a change of theirs that is not in the pull request yet: as they are, then with a wallet
that comes three seconds late.

draft.py <program>, in a clone of the pull request with the change
"""

import re
import subprocess
import sys
from pathlib import Path

PROGRAM = Path(sys.argv[1]).absolute()
SCRIPT = Path("test-app/js/wallet.js")
NOW = "const connect = () => new QWebChannel(window.qt.webChannelTransport, start);"
LATE = "const connect = () => setTimeout(() => new QWebChannel(window.qt.webChannelTransport, start), 3000);"
faults = 0


def build() -> None:
    subprocess.run(["cmake", "--build", "build", "--config", "Release", "--parallel"], check=True,
                   stdout=subprocess.DEVNULL)


def visit(name: str) -> None:
    global faults
    done = subprocess.run(
        ["uv", "run", "--directory", "test-app/e2e", "pytest", "-v", "--tb=short", "--live", "-m", "live",
         f"--app={PROGRAM}", f"--results={Path('results', name).absolute()}"],
        capture_output=True, text=True, encoding="utf-8", errors="replace")
    print(name, re.findall(r"::(\S+) (PASSED|FAILED|ERROR)", done.stdout),
          re.findall(r"^E   +(\S*Error: .*)", done.stdout, re.MULTILINE), flush=True)
    faults += done.returncode != 0


build()
for turn in range(15):
    visit(f"as-is-{turn}")
text = SCRIPT.read_text(encoding="utf-8")
assert text.count(NOW) == 1
SCRIPT.write_text(text.replace(NOW, LATE), encoding="utf-8", newline="\n")
build()
for turn in range(5):
    visit(f"late-{turn}")
print(f"=== of 20 runs {faults} failed", flush=True)
sys.exit(bool(faults))
