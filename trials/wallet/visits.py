"""Visits in turns: the old wallet, the new one, and the new one picked from the list of the dApp.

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
VARIANTS = {"old": ("old", "test_as_now"), "new": ("code", "test_as_now"), "picked": ("code", "test_picked")}
passed, reasons = Counter(), []

for clone in ("old", "code"):
    e2e = Path(clone) / "test-app/e2e"
    shutil.copy(HERE / "test_visits.py", e2e)
    helper = (e2e / "testapp.py").read_text(encoding="utf-8")
    (e2e / "testapp.py").write_text(helper.replace("TIMEOUT = 60.0", "TIMEOUT = 25.0", 1), encoding="utf-8")

for turn in range(ROUNDS):
    for name, (clone, scenario) in VARIANTS.items():
        done = subprocess.run(
            ["uv", "run", "--directory", f"{clone}/test-app/e2e", "pytest", "-v", "--tb=short",
             f"test_visits.py::{scenario}", f"--app={Path(clone, sys.argv[2]).absolute()}",
             f"--results={Path('results', f'{turn}-{name}').absolute()}"],
            capture_output=True, text=True, encoding="utf-8", errors="replace")
        passed[name] += done.returncode == 0
        if done.returncode:
            why = re.findall(r"^E   +(\S*Error: .*)", done.stdout, re.MULTILINE)
            reasons.append((turn, name, why[-1:] or done.stdout[-1500:]))
            print("FAILED", reasons[-1], flush=True)
    print(f"round {turn}: {dict(passed)}", flush=True)

print(f"=== of {ROUNDS} visits each came through: {dict(passed)}", flush=True)
