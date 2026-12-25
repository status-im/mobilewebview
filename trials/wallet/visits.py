"""Visits to the test dApp of MetaMask with the old wallet and the new one, in turns that change their order.
Then the same with a wallet that comes three seconds late, also picked from the list of the dApp.

visits.py <rounds> <program, from each of the clones "old" and "code">
"""

import re
import shutil
import subprocess
import sys
from collections import Counter
from pathlib import Path

HERE = Path(__file__).parent
ROUNDS = int(sys.argv[1])
CLONES = {"old": "old", "new": "code"}


def visit(name: str, wallet: str, scenario: str) -> bool:
    clone = CLONES[wallet]
    done = subprocess.run(
        ["uv", "run", "--directory", f"{clone}/test-app/e2e", "pytest", "-v", "--tb=short",
         f"test_visits.py::{scenario}", f"--app={Path(clone, sys.argv[2]).absolute()}",
         f"--results={Path('results', name).absolute()}"],
        capture_output=True, text=True, encoding="utf-8", errors="replace")
    if done.returncode:
        why = re.findall(r"^E   +(\S*Error: .*)", done.stdout, re.MULTILINE)
        print("FAILED", name, why[-1:] or done.stdout[-1500:], flush=True)
    return done.returncode == 0


for clone in CLONES.values():
    e2e = Path(clone) / "test-app/e2e"
    shutil.copy(HERE / "test_visits.py", e2e)
    helper = (e2e / "testapp.py").read_text(encoding="utf-8")
    (e2e / "testapp.py").write_text(helper.replace("TIMEOUT = 60.0", "TIMEOUT = 25.0", 1), encoding="utf-8")

passed = Counter()
for turn in range(ROUNDS):
    for wallet in ("old", "new") if turn % 2 else ("new", "old"):
        passed[wallet] += visit(f"{turn}-{wallet}", wallet, "test_as_now")
print(f"=== of {ROUNDS} visits each came through: {dict(passed)}", flush=True)

for clone in CLONES.values():
    script = Path(clone) / "test-app/js/wallet.js"
    text = script.read_text(encoding="utf-8")
    now = "const connect = () => new QWebChannel(window.qt.webChannelTransport, start);"
    late = "const connect = () => setTimeout(() => new QWebChannel(window.qt.webChannelTransport, start), 3000);"
    assert text.count(now) == 1
    script.write_text(text.replace(now, late), encoding="utf-8", newline="\n")
    subprocess.run(["cmake", "--build", f"{clone}/build", "--config", "Release", "--parallel"], check=True,
                   stdout=subprocess.DEVNULL)
late = Counter()
for turn in range(5):
    for wallet in CLONES:
        late[wallet] += visit(f"late-{turn}-{wallet}", wallet, "test_as_now")
        late[f"{wallet}, picked"] += visit(f"late-{turn}-{wallet}-picked", wallet, "test_picked")
print(f"=== a late wallet, of 5 visits each came through: {dict(late)}", flush=True)
