"""What a pause loses on macOS: the file on disk against what the server is asked for next."""

import sys
import time
from pathlib import Path
from string import ascii_lowercase

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "test-app" / "e2e"))
from testapp import App, wait_until  # noqa: E402

MIB = 1024 * 1024
ALPHABET = ascii_lowercase.encode()


def breaks(data):
    """Where the alphabet jumps, and by how many letters."""
    found, shift, at = [], 0, 0
    pattern = ALPHABET * (len(data) // 26 + 4)
    while at < len(data):
        rest, expected = data[at:], pattern[(at + shift) % 26:]
        step = 1 << 20
        i = 0
        while i < len(rest) and rest[i:i + step] == expected[i:i + step][:len(rest) - i]:
            i += step
        if i >= len(rest):
            break
        while rest[i] == expected[i]:
            i += 1
        at += i
        shift_new = (data[at] - ord("a") - at) % 26
        found.append((at, (shift_new - shift) % 26))
        shift = shift_new
    return found


def latest(app):
    return app.screen["downloads"][-1] if app.screen["downloads"] else {"state": "none"}


def run(program, pause, rounds, mode):
    log = Path("pause_probe.log")
    app = App(Path(program).absolute(), log, in_foreground=True)
    try:
        app.open("downloads")
        if mode == "incognito":
            app.load("invoke", action="set_incognito")
        app.set(largeUrl=f"{app.site}/save/large-8.bin")
        app.invoke("download_large")
        wait_until(lambda: latest(app)["state"] == "InProgress", "a start")
        wait_until(lambda: latest(app)["receivedBytes"] > 300000, "some bytes")
        path = Path(latest(app)["path"])
        for i in range(rounds):
            if latest(app)["state"] != "InProgress":
                break
            before = latest(app)["receivedBytes"]
            app.invoke("pause_latest")
            sizes = []
            for _ in range(6):
                sizes.append(path.stat().st_size if path.exists() else -1)
                time.sleep(pause / 6)
            reported = latest(app)["receivedBytes"]
            asked = len(app.requests("/save/large-8.bin"))
            app.invoke("resume_latest")
            try:
                wait_until(lambda: len(app.requests("/save/large-8.bin")) > asked, "another request", timeout=10)
                request = app.requests("/save/large-8.bin")[-1]["headers"].get("range")
            except AssertionError:
                request = "no request"
            print(f"  round {i}: reported {before} -> {reported}, on disk {sizes}, asked {request}", flush=True)
            time.sleep(0.4)
        wait_until(lambda: latest(app)["state"] not in ("InProgress", "Paused"), "the end", timeout=40)
        data = path.read_bytes()
        end = latest(app)
        print(f"  {end['state']} {end['error']!r}: {len(data)} of {8 * MIB}, lost {8 * MIB - len(data)}, breaks {breaks(data)}", flush=True)
    except Exception as error:  # noqa: BLE001
        print("  FAILED", repr(error)[:300], flush=True)
    finally:
        app.kill()


for mode in ("standard", "incognito"):
    for pause, rounds in ((1, 1), (1, 3), (1, 5), (3, 3), (3, 5)):
        for again in range(2):
            print(f"{mode}, {rounds} pauses of {pause} s", flush=True)
            run(sys.argv[1], pause, rounds, mode)
