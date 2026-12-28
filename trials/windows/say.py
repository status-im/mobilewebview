"""Makes the engine tell what WebView2 says about its navigations."""
import sys

path = sys.argv[1]
text = open(path, encoding="utf-8").read()
for old, new in [
    ("""    m_navigation = navigation;
    m_address = address;
""", """    qInfo() << "STARTING" << navigation << address.right(40);
    m_navigation = navigation;
    m_address = address;
"""),
    ("""        args->put_Cancel(TRUE);
        if (!m_navigation)""", """        args->put_Cancel(TRUE);
        qInfo() << "REFUSED" << navigation << address.right(40);
        if (!m_navigation)"""),
    ("""    if (navigation == m_document) {
        ComPtr<ICoreWebView2NavigationCompletedEventArgs2> more;""", """    COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
    args->get_WebErrorStatus(&status);
    qInfo() << "COMPLETED" << navigation << "document" << m_document << "awaited" << m_navigation
            << "success" << bool(valueOf(args, &ICoreWebView2NavigationCompletedEventArgs::get_IsSuccess)) << "status" << int(status);
    if (navigation == m_document) {
        ComPtr<ICoreWebView2NavigationCompletedEventArgs2> more;"""),
    ("#include <QJsonArray>\n", "#include <QDebug>\n#include <QJsonArray>\n"),
]:
    assert text.count(old) == 1, old
    text = text.replace(old, new)
open(path, "w", encoding="utf-8", newline="\n").write(text)
