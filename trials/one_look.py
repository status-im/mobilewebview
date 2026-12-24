"""Takes the second look at the page on show out of the Apple side"""
import pathlib

from neutral import swap

file = pathlib.Path('mobilewebview/src/darwin/navigationdelegate.mm')
file.write_text(swap(file.read_text(), ('''                    if (webView.URL && !webView.loading) {
                        backend->updateUrlState(QUrl::fromNSURL(webView.URL));
                    }
''', '')))
