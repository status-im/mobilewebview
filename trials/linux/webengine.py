"""Shows what Qt WebEngine, the engine of the desktop app today, does on the same machine."""
import pathlib
import sys

from PySide6.QtCore import QTimer
from PySide6.QtWebEngineWidgets import QWebEngineView
from PySide6.QtWidgets import QApplication

ASK = """[navigator.userAgent.match(/Chrome.[0-9]+/)[0], 'H.264: "' +
document.createElement('video').canPlayType('video/mp4; codecs="avc1.42E01E, mp4a.40.2"') + '"'].join(', ')"""


def page_process():
    """How the process of the page is confined. Two pids mean a pid namespace of its own."""
    for status in pathlib.Path("/proc").glob("[0-9]*/status"):
        try:
            if b"--type=renderer" not in status.with_name("cmdline").read_bytes():
                continue
            fields = dict(line.split(":", 1) for line in status.read_text().splitlines())
            return f"pids {fields['NSpid'].split()}, seccomp {fields['Seccomp'].strip()}"
        except OSError:
            continue
    return "not found"


def answered(text):
    print("WebEngine loaded a page:", text, "; page process:", page_process(), flush=True)
    app.exit(0)


app = QApplication(sys.argv)
view = QWebEngineView()
view.loadFinished.connect(lambda ok: view.page().runJavaScript(ASK, answered))
view.setHtml("<p>hello")
view.show()
QTimer.singleShot(30000, lambda: app.exit(3))
sys.exit(app.exec())
