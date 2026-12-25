"""The wallet of the test-app: which scenarios its old code fails, whether the new code passes them all,
and whether they notice when something in it breaks. Then the sites of others.

Runs in a clone of the code: run.py <the program of the test-app, from the clone>
"""

import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).parent
PROGRAM = Path(sys.argv[1]).absolute()
RESULTS = Path("results").absolute()
SCRIPT = Path("test-app/js/wallet.js")
SCREEN = Path("test-app/qml/screens/WalletScreen.qml")

BREAKAGES = [
    ("on() forgets the listener", SCRIPT, "listeners.set(event, [...listenersOf(event), listener]);", ""),
    ("removeListener() does nothing", SCRIPT, "(one, index) => index !== place", "() => true"),
    ("removeListener() takes away all of a kind", SCRIPT, "(one, index) => index !== place", "(one) => one !== listener"),
    ("the event never comes", SCREEN, "wallet.accountsChanged([root.account])", ""),
    ("the event comes with every approval", SCREEN, "!root.connectedSites.includes(request.site)", "true"),
    ("signs for any address", SCREEN, "String(request.params[1]).toLowerCase() === root.account", "true"),
    ("capitals in an address matter", SCREEN, "String(request.params[1]).toLowerCase()", "String(request.params[1])"),
    ("no signature is one of its own", SCREEN, "signature && signature === ", "signature === "),
    ("knows no signature at all", SCREEN, "signature && signature === root", "!signature && signature === root"),
]


def say(text: str) -> None:
    print(text, flush=True)


def build() -> None:
    subprocess.run(["cmake", "--build", "build", "--config", "Release", "--parallel"], check=True,
                   stdout=subprocess.DEVNULL)


def scenarios(name: str, *options: str) -> dict[str, str]:
    """Runs them and gives the verdict on each."""
    command = ["uv", "run", "--directory", "test-app/e2e", "pytest", "-v", "--tb=short", *options,
               f"--app={PROGRAM}", f"--results={RESULTS / name}"]
    done = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace")
    verdicts = dict(re.findall(r"^\S*::(\S+) (PASSED|FAILED|ERROR|SKIPPED)", done.stdout, re.MULTILINE))
    reasons = re.findall(r"^E   +AssertionError: (.*)", done.stdout, re.MULTILINE)
    say(f"{name}: {verdicts} {reasons}")
    if not verdicts:
        say(done.stdout + done.stderr)
    return verdicts


def red(verdicts: dict[str, str]) -> list[str]:
    return [test for test, verdict in verdicts.items() if verdict in ("FAILED", "ERROR")]


faults = []
ours = ["test_wallet.py", "-m", "not live"]

say("=== the old wallet, the new scenarios")
build()
expected = ["test_dapp_hears_when_it_gets_the_account", "test_wallet_speaks_for_its_own_account_only"]
if red(scenarios("old", *ours)) != expected:
    faults.append("the old wallet fails something else")

say("=== the new wallet")
subprocess.run(["git", "apply", HERE / "wallet.patch"], check=True)
build()
for turn in range(6):
    verdicts = scenarios(f"new-{turn}", *ours)
    if red(verdicts) or list(verdicts.values()).count("PASSED") != 3:
        faults.append(f"the new wallet, turn {turn}")

say("=== sites of others")
for turn in range(3):
    verdicts = scenarios(f"live-{turn}", "--live", "-m", "live")
    if red(verdicts) or list(verdicts.values()).count("PASSED") != 2:
        faults.append(f"sites of others, turn {turn}")

say("=== broken on purpose")
helper = Path("test-app/e2e/testapp.py")
patient = helper.read_text(encoding="utf-8")
assert "TIMEOUT = 60.0" in patient
helper.write_text(patient.replace("TIMEOUT = 60.0", "TIMEOUT = 20.0", 1), encoding="utf-8", newline="\n")
for number, (name, path, good, bad) in enumerate(BREAKAGES):
    whole = path.read_text(encoding="utf-8")
    assert whole.count(good) == 1, f"{name}: {whole.count(good)} places"
    path.write_text(whole.replace(good, bad), encoding="utf-8", newline="\n")
    build()
    noticed = red(scenarios(f"broken-{number}", *ours))
    say(f"{'noticed' if noticed else 'NOT NOTICED'}: {name}: {noticed}")
    if not noticed:
        faults.append(name)
    path.write_text(whole, encoding="utf-8", newline="\n")

say(f"=== faults: {faults}")
sys.exit(bool(faults))
