"""Answers the resume of a paused download in different ways.

server.py <port>

/f/<first>/<second>/<anything>: how the first request is answered (half of the file, then it holds) and how the next one is.
"""

import gzip
import socketserver
import sys
import threading
import time

TOTAL = 400000
HALF = TOTAL // 2
OLD = bytes(65 + ((i * 2654435761 & 0xFFFFFFFF) >> 13) % 26 for i in range(TOTAL))
NEW = bytes(97 + ((i * 2654435761 & 0xFFFFFFFF) >> 13) % 26 for i in range(TOTAL + 50000))
PAGE = b"<h1>Link expired</h1>"
seen = {}
lock = threading.Lock()


class Handler(socketserver.StreamRequestHandler):
    def note(self, what):
        print(f"{time.time():.3f} {what}", flush=True)

    def head(self, status, *lines):
        self.wfile.write(("HTTP/1.1 " + status + "\r\n" + "".join(l + "\r\n" for l in lines) + "\r\n").encode())

    def page(self, status, body, *lines):
        self.head(status, "Content-Type: text/html", f"Content-Length: {len(body)}", *lines)
        self.wfile.write(body)

    def hold(self):
        self.wfile.flush()
        self.connection.settimeout(60)
        try:
            self.connection.recv(1)
        except OSError:
            pass

    def handle(self):
        while True:
            line = self.rfile.readline().decode("latin-1").strip()
            if not line:
                return
            headers = {}
            while True:
                h = self.rfile.readline().decode("latin-1").strip()
                if not h:
                    break
                k, _, v = h.partition(":")
                headers[k.lower()] = v.strip()
            path = line.split(" ")[1]
            try:
                if not self.answer(path, headers):
                    return
            except OSError as e:
                self.note(f"{path}: {e}")
                return

    def answer(self, path, headers):
        parts = path.strip("/").split("/")
        if parts[0] == "page":
            self.page("200 OK", b"page")
            return True
        if parts[0] == "expired":
            self.page("403 Forbidden", PAGE)
            return True
        if parts[0] == "login":
            self.page("200 OK", b"<h1>Log in</h1>")
            return True
        if parts[0] != "f":
            self.page("404 Not Found", b"")
            return True
        with lock:
            n = seen[path] = seen.get(path, 0) + 1
        asked = headers.get("range")
        self.note(f"{path} request {n} range={asked} if-range={headers.get('if-range')} encoding={headers.get('accept-encoding')}")
        same = ("Content-Type: application/octet-stream", 'Content-Disposition: attachment; filename="file.bin"',
                "Accept-Ranges: bytes", 'ETag: "1"')
        if n == 1:
            how = parts[1]
            if how == "len":
                self.head("200 OK", *same, f"Content-Length: {TOTAL}")
                self.wfile.write(OLD[:HALF])
                self.hold()
            elif how == "none":
                self.head("200 OK", *same, f"Content-Length: {TOTAL}")
                self.hold()
            elif how == "tiny":
                self.head("200 OK", *same, f"Content-Length: {TOTAL}")
                self.wfile.write(OLD[:1000])
                self.hold()
            elif how in ("etag", "modified", "neither"):
                more = {"etag": ['ETag: "1"'], "modified": ["Last-Modified: Mon, 01 Dec 2025 10:00:00 GMT"], "neither": []}[how]
                self.head("200 OK", *same[:2], *more, f"Content-Length: {TOTAL}")
                self.wfile.write(OLD[:HALF])
                self.hold()
            elif how == "chunked":
                self.head("200 OK", *same, "Transfer-Encoding: chunked")
                self.wfile.write(f"{HALF:x}\r\n".encode() + OLD[:HALF] + b"\r\n")
                self.hold()
            elif how == "close":
                self.head("200 OK", *same, "Connection: close")
                self.wfile.write(OLD[:HALF])
                self.hold()
            elif how == "gzip":
                body = gzip.compress(OLD, 1)
                self.note(f"gzip body {len(body)}")
                self.head("200 OK", *same, "Content-Encoding: gzip", f"Content-Length: {len(body)}")
                self.wfile.write(body[: len(body) // 2])
                self.hold()
            elif how == "e403":
                self.page("403 Forbidden", PAGE)
                return True
            elif how == "e403attached":
                self.page("403 Forbidden", PAGE, 'Content-Disposition: attachment; filename="file.bin"')
                return True
            elif how == "e503":
                self.page("503 Service Unavailable", b"")
                return True
            elif how == "whole":
                self.head("200 OK", *same, f"Content-Length: {TOTAL}")
                self.wfile.write(OLD)
                return True
            return False
        start = int(asked.removeprefix("bytes=").split("-")[0]) if asked else 0
        rest = OLD[start:]
        hows = parts[2].split("+")
        how = hows[min(n - 2, len(hows) - 1)]
        ranged = f"Content-Range: bytes {start}-{TOTAL - 1}/{TOTAL}"
        if how == "rest":
            self.head("206 Partial Content", *same, ranged, f"Content-Length: {len(rest)}")
            self.wfile.write(rest)
        elif how == "part":
            self.head("206 Partial Content", *same, ranged, f"Content-Length: {len(rest)}")
            self.wfile.write(rest[: len(rest) // 2])
            self.hold()
            return False
        elif how == "silent":
            self.hold()
            return False
        elif how == "hold":
            self.head("206 Partial Content", *same, ranged, f"Content-Length: {len(rest)}")
            self.hold()
            return False
        elif how == "slow403":
            self.head("403 Forbidden", "Content-Type: text/html", 'ETag: "9"', "Accept-Ranges: bytes", "Content-Length: 50000")
            self.wfile.write(b"x" * 20000)
            self.hold()
            return False
        elif how == "wholepart":
            self.head("200 OK", *same, f"Content-Length: {TOTAL}")
            self.wfile.write(OLD[:100000])
            self.hold()
            return False
        elif how == "p403":
            self.page("403 Forbidden", PAGE)
        elif how == "big403":
            self.page("403 Forbidden", b"x" * (HALF + 1000))
        elif how == "same403":
            self.page("403 Forbidden", b"x" * TOTAL)
        elif how == "e503":
            self.page("503 Service Unavailable", b"")
        elif how == "chunk404":
            self.head("404 Not Found", "Content-Type: text/html", "Transfer-Encoding: chunked")
            self.wfile.write(f"{len(PAGE):x}\r\n".encode() + PAGE + b"\r\n0\r\n\r\n")
        elif how == "whole":
            self.head("200 OK", *same, f"Content-Length: {TOTAL}")
            self.wfile.write(OLD)
        elif how == "new":
            self.head("200 OK", *same[:3], 'ETag: "2"', f"Content-Length: {len(NEW)}")
            self.wfile.write(NEW)
        elif how == "r403":
            self.page("302 Found", b"", "Location: /expired")
        elif how == "r200":
            self.page("302 Found", b"", "Location: /login")
        elif how == "e416":
            self.page("416 Range Not Satisfiable", b"", f"Content-Range: bytes */{TOTAL}")
        elif how == "wrongstart":
            self.head("206 Partial Content", *same, f"Content-Range: bytes 0-{TOTAL - 1}/{TOTAL}", f"Content-Length: {TOTAL}")
            self.wfile.write(OLD)
        elif how == "othertotal":
            body = NEW[start:]
            self.head("206 Partial Content", *same[:3], 'ETag: "2"', f"Content-Range: bytes {start}-{len(NEW) - 1}/{len(NEW)}",
                      f"Content-Length: {len(body)}")
            self.wfile.write(body)
        elif how == "e401":
            self.page("401 Unauthorized", b"<h1>Who?</h1>", 'WWW-Authenticate: Basic realm="x"')
        elif how == "drop":
            return False
        elif how == "e204":
            self.head("204 No Content")
        elif how == "short":
            self.head("206 Partial Content", *same, ranged, f"Content-Length: {len(rest)}")
            self.wfile.write(rest[: len(rest) // 2])
            self.wfile.flush()
            time.sleep(0.3)
            return False
        elif how == "shortclose":
            self.head("206 Partial Content", *same, ranged, "Connection: close")
            self.wfile.write(rest[: len(rest) // 2])
            self.wfile.flush()
            time.sleep(0.3)
            return False
        self.wfile.flush()
        return True


class Server(socketserver.ThreadingTCPServer):
    daemon_threads = True
    allow_reuse_address = True


Server(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
