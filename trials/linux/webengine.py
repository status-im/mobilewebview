"""Shows what Qt WebEngine, the engine of the desktop app today, does on the same machine."""
import sys

from PySide6.QtCore import QTimer
from PySide6.QtWebEngineWidgets import QWebEngineView
from PySide6.QtWidgets import QApplication

ASK = """[navigator.userAgent.match(/Chrome.[0-9]+/)[0], 'H.264: "' +
document.createElement('video').canPlayType('video/mp4; codecs="avc1.42E01E, mp4a.40.2"') + '"'].join(', ')"""

app = QApplication(sys.argv)
view = QWebEngineView()


def answered(text):
    print("WebEngine loaded a page:", text, flush=True)
    app.exit(0)


view.loadFinished.connect(lambda ok: view.page().runJavaScript(ASK, answered))
view.setHtml("<p>hello")
view.show()
QTimer.singleShot(30000, lambda: app.exit(3))
sys.exit(app.exec())
