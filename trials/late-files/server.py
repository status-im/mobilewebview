"""Hands out files to the stand, and holds an answer until the stand lets it go.

server.py <port> [all]

/mode/<how>  how the files are answered from now on: whole, slow (a second), half (then it holds), head (it holds at once),
             break (after a half), refuse (503)
/held        how many answers are held
/go/<how>    lets them go on (rest), refuses them (refuse) or hangs up (end), and answers when they are through

The browser's own request for a link gets the whole file, as only the library's one counts. With "all" both count.
"""

import socket
import socketserver
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from content import content

ALL = "all" in sys.argv[2:]
mode = "whole"
lock = threading.Lock()
held = []


class Held:
    def __init__(self):
        self.go, self.through, self.how = threading.Event(), threading.Event(), "end"


def hold() -> Held:
    one = Held()
    with lock:
        held.append(one)
    one.go.wait(58)
    return one


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        return

    def note(self, what):
        print(f"{time.time():.3f} {self.client_address[1]} {what}", flush=True)

    def answer(self, code, kind, length, more=()):
        self.note(f"answers {code}, {length} bytes")
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(length))
        self.send_header("Cache-Control", "no-store")
        for name, value in more:
            self.send_header(name, value)
        self.end_headers()

    def text(self, body):
        self.answer(200, "text/html", len(body))
        self.wfile.write(body.encode())

    def hang_up(self):
        self.note("hangs up")
        self.close_connection = True
        self.connection.shutdown(socket.SHUT_RDWR)

    def do_GET(self):
        global mode
        if self.path.startswith("/file/"):
            self.file()
        elif self.path == "/held":
            self.text(str(len(held)))
        elif self.path.startswith("/mode/"):
            mode = self.path.split("/")[-1]
            self.text(mode)
        elif self.path.startswith("/go/"):
            with lock:
                some, held[:] = held[:], []
            for one in some:
                one.how = self.path.split("/")[-1]
                one.go.set()
            for one in some:
                one.through.wait(10)
            self.note(f"let {len(some)} go: {self.path}")
            self.text(str(len(some)))
        else:
            self.text("<!doctype html><title>page</title><h1>page</h1>")

    def file(self):
        name = self.path.split("/")[-1]
        body = memoryview(content(name))
        asked = self.headers.get("Range")
        browser = "text/html" in self.headers.get("Accept", "") and not ALL
        how = "whole" if browser else mode
        self.note(f"{name} {'browser' if browser else 'library'} {how} {asked or ''}")
        one = None
        try:
            if how == "head":
                one = hold()
                if one.how == "end":
                    self.hang_up()
                    return
                how = "refuse" if one.how == "refuse" else "whole"
            if how == "refuse":
                self.answer(503, "text/plain", 0)
                return
            first = int(asked.removeprefix("bytes=").split("-")[0]) if asked else 0
            if first >= len(body):
                self.answer(416, "text/plain", 0, [("Content-Range", f"bytes */{len(body)}")])
                return
            more = [("Content-Disposition", f'attachment; filename="{name}"'), ("Accept-Ranges", "bytes"), ("ETag", f'"{name}"')]
            if asked:
                more.append(("Content-Range", f"bytes {first}-{len(body) - 1}/{len(body)}"))
            self.answer(206 if asked else 200, "application/octet-stream", len(body) - first, more)
            rest = body[first:]
            if how in ("half", "break"):
                self.wfile.write(rest[: len(rest) // 2])
                self.wfile.flush()
                if how == "break":
                    time.sleep(0.3)
                    self.hang_up()
                    return
                one = hold()
                if one.how != "rest":
                    self.hang_up()
                    return
                rest = rest[len(rest) // 2 :]
            step = len(rest) // 40 + 1 if how == "slow" else len(rest)
            for at in range(0, len(rest), step):
                self.wfile.write(rest[at : at + step])
                self.wfile.flush()
                if how == "slow":
                    time.sleep(0.025)
            self.note(f"{name} is out")
        except OSError as error:
            self.note(f"{name}: {error}")
            self.close_connection = True
        finally:
            if one:
                one.through.set()


class Server(ThreadingHTTPServer):
    daemon_threads = True

    def server_bind(self):
        # The parent looks up the name of the machine here, which can take half a minute on a macOS runner.
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]


content("big.bin")
Server(("0.0.0.0", int(sys.argv[1])), Handler).serve_forever()
