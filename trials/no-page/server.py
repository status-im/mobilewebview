# A site whose addresses open no page: server.py, prints its port
import http.server, sys, threading


class Site(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/late":
            threading.Event().wait(60)
            return
        body = b"" if path == "/empty" else b"<title>page</title>page"
        self.send_response(204 if path == "/empty" else 205 if path == "/reset" else 200)
        self.send_header("Content-Type", "text/html")
        if path == "/file":
            self.send_header("Content-Disposition", "attachment")
        if path != "/empty":
            self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


site = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Site)
print(site.server_port, flush=True)
site.serve_forever()
