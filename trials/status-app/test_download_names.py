"""The issue 23851 of status-app: under which names does the browser save its downloads?"""

import itertools
import json
import logging
import os
import socket
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import driver
from driver.obj import bounds
from gui.objects_map import names
from scripts.utils.failure_screenshot import save_failure_screenshot
from scripts.utils.system_path import SystemPath

LOG = logging.getLogger(__name__)
RESULTS = SystemPath(os.environ.get("TRIAL_RESULTS") or Path(__file__).resolve().parents[2] / "local_run_results/names")
STRIP = {"container": names.statusDesktop_mainWindow, "type": "DownloadPillStrip", "visible": True}
PILL = {"container": names.statusDesktop_mainWindow, "objectName": "downloadPill", "visible": True}
CANCEL = {**PILL, "objectName": "downloadPillCancelButton"}
OPTIONS = {**PILL, "objectName": "downloadPillOptionsButton"}
RETRY = {"container": names.statusDesktop_mainWindow_overlay, "type": "StatusMenuItem", "text": "Retry", "visible": True}
STATES = ["requested", "in progress", "completed", "cancelled", "interrupted", "paused"]
SIZE = 600_000


class Files:
    """Hands out files. Can break a transfer in the middle or hold it. Every body says which request it is for."""

    def __init__(self):
        self.numbers, self.gate, self.broken, self.asked = itertools.count(1), threading.Event(), set(), []
        site = self

        class Handler(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *args):
                return

            def do_GET(self):
                kind, _, name = self.path.strip("/").partition("/")
                if not name:
                    self.send_error(404)
                    return
                number = next(site.numbers)
                body = (f"request {number:04d}\n".encode() * (SIZE // 13 + 1))[:SIZE]
                site.asked.append(name)
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Disposition", f'attachment; filename="{name}"')
                self.send_header("Content-Length", str(SIZE))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                try:
                    self.wfile.write(body[: SIZE // 2])
                    self.wfile.flush()
                    if name in site.broken:
                        self.connection.shutdown(socket.SHUT_RDWR)
                        self.close_connection = True
                        return
                    if kind == "slow":
                        site.gate.wait(60)
                    self.wfile.write(body[SIZE // 2 :])
                except OSError:
                    self.close_connection = True

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.daemon_threads = True
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def url(self, kind, name):
        return f"http://127.0.0.1:{self.server.server_address[1]}/{kind}/{name}"


def records():
    """The downloads in the bar, the newest first."""
    if not driver.exists(STRIP):
        return []
    strip = driver.wait_exists(STRIP)
    found = json.loads(strip._inspector.evaluate("""JSON.stringify((downloadsModel || []).map(function (r) {
        return { name: r.fileName, folder: r.downloadDirectory, state: r.state } }))""", strip._id))
    return [{**record, "state": STATES[record["state"]]} for record in found]


def on_disk(folder, beginning):
    """The files whose names begin so, and the request whose body each of them has."""
    found = {}
    for path in sorted(Path(folder).iterdir()):
        if path.is_file() and path.name.startswith(beginning):
            data = path.read_bytes()
            whole = len(data) == SIZE and data == (data[:13] * (SIZE // 13 + 1))[:SIZE]
            found[path.name] = data[:12].decode(errors="replace") if whole else f"{len(data)} bytes"
    return found


def of_the_newest(what):
    """The newest download is the first one in the bar."""
    return min(driver.find_all(what), key=lambda found: bounds(found).x)


def test_download_names(main_screen, user_account):
    RESULTS.mkdir(parents=True, exist_ok=True)
    files, seen = Files(), []

    def note(what, value):
        seen.append([what, value])
        LOG.info("SEEN %s: %s", what, json.dumps(value))
        (RESULTS / "names.json").write_text(json.dumps(seen, indent=1), encoding="utf-8")

    def newest(state, count, timeout=20_000):
        there = driver.wait_until(lambda: len(records()) == count and records()[0]["state"] == state, timeout)
        assert there, records()
        return records()[0]

    browser = main_screen.left_panel.open_browser()

    for count in range(1, 4):
        browser.open_url(files.url("get", "report.zip"))
        folder = newest("completed", count)["folder"]
    note("the folder", folder)
    note("report.zip, three times", on_disk(folder, "report"))
    save_failure_screenshot(RESULTS / "names-1-three-times.png")

    # The transfer breaks each time until the person has pressed the pill twice
    files.broken.add("broken.zip")
    browser.open_url(files.url("get", "broken.zip"))
    tries = []
    for number in range(2):
        tries.append(newest("interrupted", 4, 60_000)["name"])
        if number == 1:
            files.broken.clear()
        asked = len(files.asked)
        driver.click(of_the_newest(PILL), 100, 22)
        assert driver.wait_until(lambda: len(files.asked) > asked, 20_000)
        driver.wait_until(lambda: records()[0]["state"] != "interrupted", 3_000)
    tries.append(newest("completed", 4)["name"])
    note("broken.zip, broken twice and retried twice", {"names": tries, "disk": on_disk(folder, "broken")})

    # Two at a time, neither file is there yet
    browser.open_url(files.url("slow", "pair.zip"))
    newest("in progress", 5)
    browser.open_url(files.url("slow", "pair.zip"))
    newest("in progress", 6)
    files.gate.set()
    assert driver.wait_until(lambda: [r["state"] for r in records()[:2]] == ["completed"] * 2, 20_000), records()
    note("pair.zip, twice at the same time", on_disk(folder, "pair"))

    # A file of that name that did not come from here
    (Path(folder) / "notes.zip").write_text("my own notes")
    browser.open_url(files.url("get", "notes.zip"))
    newest("completed", 7)
    note("notes.zip, there was one", on_disk(folder, "notes"))

    # The person cancels a download and takes "Retry" in the menu of its pill. The server lets go of both later
    files.gate.clear()
    browser.open_url(files.url("slow", "stopped.zip"))
    newest("in progress", 8)
    driver.click(of_the_newest(CANCEL))
    tries, asked = [newest("cancelled", 8)["name"]], len(files.asked)
    driver.click(of_the_newest(OPTIONS))
    driver.click(RETRY)
    assert driver.wait_until(lambda: len(files.asked) > asked, 20_000), records()
    files.gate.set()
    tries.append(newest("completed", 8)["name"])
    time.sleep(2)
    note("stopped.zip, cancelled and retried", {"names": tries, "disk": on_disk(folder, "stopped")})

    # The steps of the issue
    for count in (9, 10):
        browser.open_url("https://github.com/status-im/mobilewebview/archive/refs/heads/master.zip")
        newest("completed", count, 60_000)
    note("the archive of the issue, twice", on_disk(folder, "mobilewebview-master"))
    save_failure_screenshot(RESULTS / "names-2-end.png")
