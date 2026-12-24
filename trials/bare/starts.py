"""Starts the bare program over and over and tells which step of a slow start is slow.

starts.py <program> <minutes> <ways|options of the engine>..."""

import http.server
import os
import statistics
import subprocess
import sys
import threading
import time

import psutil


class Page(http.server.BaseHTTPRequestHandler):
    def do_GET(self) -> None:
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(b"<title>page</title>")

    def log_message(self, *_args: object) -> None:
        pass


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Page)
threading.Thread(target=server.serve_forever, daemon=True).start()
address = f"http://127.0.0.1:{server.server_port}/"

program, minutes = os.path.abspath(sys.argv[1]), float(sys.argv[2])
for number, case in enumerate(sys.argv[3:]):
    ways, _, options = case.partition("|")
    folder = os.path.join(os.environ["LOCALAPPDATA"], f"bare-{number}")
    env = os.environ | {"BARE": ways, "WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS": options}
    rounds: list[dict[str, int]] = []
    bad = 0
    deadline = time.monotonic() + 60 * minutes
    while time.monotonic() < deadline:
        done = subprocess.run([program, folder, address], env=env, stdout=subprocess.PIPE, text=True, timeout=120)
        steps = dict((line.split()[0], int(line.split()[1])) for line in done.stdout.splitlines() if len(line.split()) == 2)
        engine = [p for p in psutil.process_iter(["name"]) if p.info["name"] == "msedgewebview2.exe"]
        psutil.wait_procs(engine, timeout=30)
        if done.returncode or "page" not in steps:
            bad += 1
            continue
        rounds.append({"environment": steps["environment"], "controller": steps["controller"] - steps["environment"],
                       "page": steps["page"] - steps["controller"], "all": steps["page"]})
    rounds = rounds[1:]
    slow = [r for r in rounds if r["all"] > 2500]
    usual = [r for r in rounds if r["all"] <= 2500]
    print(f"BARE [{case or 'plain'}]: {len(slow)} slow of {len(rounds)}, {bad} bad; usual "
          + ", ".join(f"{k} {statistics.median(r[k] for r in usual)}" for k in rounds[0])
          + ("; slow " + ", ".join(f"{k} {statistics.median(r[k] for r in slow)}" for k in rounds[0]) if slow else ""), flush=True)
