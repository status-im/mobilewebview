"""What the repairs change on one iOS: the same tests with them and without them."""

import re
import sys
from pathlib import Path

LINE = re.compile(r"^(PASS|FAIL!|XPASS|XFAIL|SKIP)\s*: (\w+::\w+\(.*?\))", re.M)


def read(path: Path) -> tuple[dict[str, str], bool]:
    text = path.read_text(errors="replace") if path.exists() else ""
    results: dict[str, str] = {}
    for kind, name in LINE.findall(text):
        if results.get(name) != "FAIL!":
            results[name] = kind
    return results, "Totals:" in text


results, version = Path(sys.argv[1]), sys.argv[2]
worse, repaired, red, ends = [], [], [], []
passed = 0
for after_file in sorted(results.glob(f"{version}-after-*.txt")):
    test = after_file.stem.split("-after-")[1]
    before_file = results / f"{version}-before-{test}.txt"
    after, after_ended = read(after_file)
    before, before_ended = read(before_file)
    if not after_ended:
        ends.append(f"{test}: did not end with the repairs (without them: {'ended' if before_ended else 'did not end'})")
    for name, kind in after.items():
        passed += kind == "PASS"
        if kind == "FAIL!":
            (worse if before.get(name) == "PASS" else red).append(f"{name} (before: {before.get(name)})")
        elif kind == "PASS" and before.get(name) != "PASS":
            repaired.append(f"{name} (before: {before.get(name)})")
print(f"### {version}: {passed} passed with the repairs")
for title, names in (("REPAIRED", repaired), ("RED IN BOTH", red), ("WORSE", worse), ("DID NOT END", ends)):
    print(f"{title}: {len(names)}")
    for name in names:
        print("   ", name)
sys.exit(bool(worse or ends))
