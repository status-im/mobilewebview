"""Hands out files to the stand. How a transfer goes, the stand says first: /mode/whole, /mode/break, /mode/hold."""

import socket
import socketserver
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

SIZE = 400_000
mode = "whole"


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        return

    def answer(self, kind, body, more=()):
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        for name, value in more:
            self.send_header(name, value)
        self.end_headers()

    def do_GET(self):
        global mode
        print(f"{time.time():.2f} {mode} {self.path} {self.headers.get('User-Agent', '')[:30]}", flush=True)
        if self.path.startswith("/mode/"):
            mode = self.path.split("/")[-1]
            self.answer("text/plain", b"ok")
            self.wfile.write(b"ok")
            return
        if not self.path.startswith("/file/"):
            page = b"<!doctype html><title>page</title><h1>page</h1>"
            self.answer("text/html", page)
            self.wfile.write(page)
            return
        body = b"0123456789" * (SIZE // 10)
        self.answer("application/octet-stream", body,
                    [("Content-Disposition", f'attachment; filename="{self.path.split("/")[-1]}"')])
        try:
            self.wfile.write(body[: SIZE // 2])
            self.wfile.flush()
            time.sleep(0.5)
            if mode == "break":
                self.connection.shutdown(socket.SHUT_RDWR)
                self.close_connection = True
                return
            until = time.time() + 60
            while mode == "hold" and time.time() < until:
                time.sleep(0.05)
            self.wfile.write(body[SIZE // 2 :])
        except OSError:
            self.close_connection = True


class Server(ThreadingHTTPServer):
    daemon_threads = True

    def server_bind(self):
        # The parent looks up the name of the machine here, which can take half a minute on a macOS runner.
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]


Server(("0.0.0.0", int(sys.argv[1])), Handler).serve_forever()
