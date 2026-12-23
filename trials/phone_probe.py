"""Starts the test-app on a phone, opens every screen and says what its page did."""

import json
import os
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

system, start, results = sys.argv[1], sys.argv[2], Path(sys.argv[3])
results.mkdir(parents=True, exist_ok=True)
PORT = 17321
SHOT = {
    "ios": "xcrun simctl io booted screenshot '{}'",
    "android": "adb exec-out screencap -p > '{}'",
}[system]


def ask(path, body=None):
    request = urllib.request.Request(
        f"http://127.0.0.1:{PORT}{path}",
        data=None if body is None else json.dumps(body).encode(),
        headers={"content-type": "application/json"},
    )
    with urllib.request.urlopen(request, timeout=120) as response:
        return json.load(response)


def rpc(method, **params):
    try:
        return ask("/rpc", {"method": method, "params": params})
    except Exception as error:
        return {"ok": False, "error": repr(error)}


log = open(results / "app.log", "wb")
app = subprocess.Popen(["bash", start], env=os.environ | {"MWV_AGENT_PORT": str(PORT)}, stdout=log, stderr=log)
# The first start on a fresh simulator can take minutes.
started = time.monotonic()
deadline = started + 600
while True:
    try:
        print(ask("/health"), f"after {time.monotonic() - started:.0f} s", flush=True)
        break
    except Exception as error:
        assert app.poll() is None and time.monotonic() < deadline, (app.poll(), error)
        time.sleep(1)

print(json.dumps(rpc("capabilities")), flush=True)
bad = []
# The emulator of Android may not live through the clip.
for screen in sorted(rpc("list_screens")["result"]["screens"], key=lambda screen: screen["id"] == "media"):
    name = screen["id"]
    opened = rpc("open_screen", id=name)
    state = rpc("state").get("result", {})
    loaded = rpc("wait_loaded", timeoutMs=60000) if state.get("webView") else {"ok": True}
    time.sleep(1)
    state = rpc("state").get("result", {})
    view = state.get("webView") or {}
    ok = bool(opened.get("ok") and loaded.get("ok"))
    if not ok:
        bad.append(name)
    print(
        f"{name:18} {'ok ' if ok else 'BAD'} loaded={view.get('loaded')} url={view.get('url')} title={view.get('title')!r}"
        f" status={state.get('statusText')!r} {opened.get('error', '')} {loaded.get('error', '')}",
        flush=True,
    )
    subprocess.run(SHOT.format(results / f"{name}.png"), shell=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    rpc("go_home")

app.terminate()
print("BAD SCREENS:", bad)
sys.exit(bool(bad))
