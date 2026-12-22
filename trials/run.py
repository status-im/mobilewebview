"""Serves the trial pages and starts a trial program with several settings.

usage: run.py PROGRAM OUTPUT_DIR [RUN...]
"""
import http.server
import os
import pathlib
import re
import subprocess
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
CLIP = (HERE / "clip.mp4").read_bytes()

RUNS = {
    "scale-1": {},
    "scale-1.5": {"QT_SCALE_FACTOR": "1.5"},
    "no-sandbox": {"TRIAL_SANDBOX": "off"},
    "sandbox-if-allowed": {"TRIAL_SANDBOX": "if-allowed"},
    "window-first": {"TRIAL_CLOSE": "window-first"},
}

PLAIN = """<!doctype html><title>plain</title>
<body style="margin:0;background:#00c800">
<input id=i style="position:absolute;left:20px;top:20px;width:200px;height:30px">
<script>
window.events = [];
for (const kind of ['pointerdown', 'mousedown', 'focusin', 'keydown'])
  addEventListener(kind, e => events.push(kind + '=' + (e.key || e.target.id || e.target.nodeName)), true);
const kinds = () => [typeof window.__isolated, typeof window.qtbridge,
  typeof (window.webkit && webkit.messageHandlers && webkit.messageHandlers.qtbridge)].join();
const early = kinds();
let trapped = false;
const error = new Error('x');
Object.defineProperty(error, 'stack', { get() { trapped = true; return ''; } });
console.debug(error);
document.addEventListener('__push__', e => { window.pushed = String(e.detail); });
document.dispatchEvent(new CustomEvent('__sq_req__', { detail: 'from the page' }));
window.seen = () => early + ' ' + kinds();
window.inspected = () => trapped;
</script>"""
CSP = "<!doctype html><title>csp</title><body style='background:#00c800'>strict"
FRAMES = """<!doctype html><title>frames</title>
<script>window.notes = []; addEventListener('message', e => notes.push(e.origin + '=' + e.data));</script>
<iframe src="/inner"></iframe><iframe src="http://localhost:%d/inner"></iframe>"""
INNER = "<!doctype html><title>inner</title><script>parent.postMessage(typeof window.__userScript, '*')</script>"
VIDEO = "<!doctype html><title>video</title><video id=v src=/clip.mp4 width=320 playsinline></video>"
SET = "<!doctype html><title>set</title><script>localStorage.k = 'v'</script>"
ECHO = "<!doctype html><title>echo</title><script>window.sent = '%s'</script>"




def brown_pdf():
    drawing = b"0.4 0.2 0 rg 0 0 600 400 re f"  # not a colour of the clip
    objects = [b"<</Type/Catalog/Pages 2 0 R>>", b"<</Type/Pages/Kids[3 0 R]/Count 1>>",
               b"<</Type/Page/Parent 2 0 R/MediaBox[0 0 600 400]/Resources<<>>/Contents 4 0 R>>",
               b"<</Length %d>>\nstream\n%s\nendstream" % (len(drawing), drawing)]
    data, places = b"%PDF-1.4\n", []
    for number, body in enumerate(objects, 1):
        places.append(len(data))
        data += b"%d 0 obj\n%s\nendobj\n" % (number, body)
    table = b"".join(b"%010d 00000 n \n" % place for place in places)
    return data + (b"xref\n0 5\n0000000000 65535 f \n%strailer\n<</Size 5/Root 1 0 R>>\nstartxref\n%d\n%%%%EOF\n"
                   % (table, len(data)))


class Pages(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def reply(self, body, kind="text/html; charset=utf-8", status=200, headers=()):
        body = body.encode() if isinstance(body, str) else body
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        for name, value in headers:
            self.send_header(name, value)
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionError):
            pass

    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/csp":
            self.reply(CSP, headers=[("Content-Security-Policy",
                                      "default-src 'none'; script-src 'none'; style-src 'unsafe-inline'")])
        elif path == "/frames":
            self.reply(FRAMES % self.server.server_address[1])
        elif path == "/inner":
            self.reply(INNER)
        elif path == "/video":
            self.reply(VIDEO)
        elif path == "/clip.mp4":
            self.clip()
        elif path == "/brown.pdf":
            self.reply(brown_pdf(), "application/pdf")
        elif path == "/set":
            self.reply(SET, headers=[("Set-Cookie", "hid=1; HttpOnly; Path=/; Max-Age=9999")])
        elif path == "/echo":
            self.reply(ECHO % (self.headers.get("Cookie") or "none"))
        elif path == "/plain":
            self.reply(PLAIN)
        else:
            self.reply("", status=404)

    def clip(self):
        wanted = re.match(r"bytes=(\d+)-(\d*)", self.headers.get("Range") or "")
        if not wanted:
            self.reply(CLIP, "video/mp4", headers=[("Accept-Ranges", "bytes")])
            return
        first = int(wanted[1])
        last = min(int(wanted[2] or len(CLIP) - 1), len(CLIP) - 1)
        self.reply(CLIP[first:last + 1], "video/mp4", 206,
                   [("Accept-Ranges", "bytes"), ("Content-Range", f"bytes {first}-{last}/{len(CLIP)}")])


def run(program, base, out, settings, limit=240):
    """Returns the printed lines and the exit code, None when it had to be stopped."""
    out.mkdir(parents=True, exist_ok=True)
    process = subprocess.Popen([str(pathlib.Path(program).resolve()), base, str(out)], env={**os.environ, **settings},
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    lines = []

    def read():
        for raw in process.stdout:
            text = raw.decode("utf-8", "replace").rstrip()
            lines.append(text)
            print("  " + text, flush=True)

    reader = threading.Thread(target=read, daemon=True)
    reader.start()
    try:
        code = process.wait(limit)
    except subprocess.TimeoutExpired:
        process.kill()
        code = None
    reader.join(5)
    (out / "log.txt").write_text("\n".join(lines), encoding="utf-8")
    return lines, code


def main():
    program, out = sys.argv[1], pathlib.Path(sys.argv[2])
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Pages)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_address[1]}"

    summary, failed = [], 0
    for name in sys.argv[3:] or RUNS:
        settings = RUNS[name]
        print(f"== {name} {settings or ''}", flush=True)
        started = time.time()
        lines, code = run(program, base, out / name, settings)
        found = [m for m in (re.match(r"(PASS|FAIL|INFO) ([\w-]+): ?(.*)", text) for text in lines) if m]
        bad = sum(m[1] == "FAIL" for m in found)
        ended = code is not None and code == min(bad, 100)
        failed += bad + (not ended)
        print(f"== {name}: {bad} failed, exit code {code}, {time.time() - started:.0f} s", flush=True)
        summary += [f"### {name}: {'ended well' if ended else f'ended with {code}'}, {bad} failed", "",
                    "| | check | seen |", "|---|---|---|"]
        summary += [f"| {m[1]} | {m[2]} | {m[3].replace('|', '/')} |" for m in found] + [""]

    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as target:
            target.write("\n".join(summary) + "\n")
    return 1 if failed else 0


sys.exit(main())
