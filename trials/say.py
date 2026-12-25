"""Lets the library say what the platform tells it about the loads: say.py apple | android"""
import pathlib, re, sys

from neutral import swap

if sys.argv[1] == 'apple':
    file = pathlib.Path('mobilewebview/src/darwin/navigationdelegate.mm')
    text = file.read_text()
    say = '    NSLog(@"SAYS %s %%p url %%@ loading %%d %%@", navigation, webView.URL, webView.loading, %s);\n'
    for head, word, more in (
            ('didStartProvisionalNavigation:(WKNavigation *)navigation {\n', 'start ', '@""'),
            ('didCommitNavigation:(WKNavigation *)navigation {\n', 'commit', '@""'),
            ('didFinishNavigation:(WKNavigation *)navigation {\n', 'finish', '@""'),
            ('didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error {\n', 'fail after commit', 'error.localizedDescription'),
            ('didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error {\n', 'fail  ', 'error.localizedDescription')):
        text = swap(text, (head, head + say % (word, more)))
    # Stands for the user who turns back at a warning.
    text = re.sub(r'(decidePolicyForNavigationAction:.*?\n\{\n)', lambda found: found.group() + '''    if ([navigationAction.request.URL.path isEqualToString:@"/refused"]) {
        NSLog(@"SAYS refuse url %@ loading %d", webView.URL, webView.loading);
        decisionHandler(WKNavigationActionPolicyCancel);
        return;
    }
''', text, count=1, flags=re.S)
    assert '/refused' in text
    file.write_text(text)
    file = pathlib.Path('mobilewebview/src/darwin/mobilewebviewbackend_darwin.mm')
    text = file.read_text()
    head = '    if ([keyPath isEqualToString:@"loading"]) {\n'
    if head in text:
        file.write_text(swap(text, (head, head + '        NSLog(@"SAYS loading %d url %@", webView.loading, webView.URL);\n')))
else:
    native = pathlib.Path('mobilewebview/src/android/mobilewebviewbackend_android.cpp')
    text = native.read_text()
    first = re.search(r'^#include ', text, re.M).group()
    text = text.replace(first, '#include <android/log.h>\n' + first, 1)
    native.write_text(swap(
        text,
        ('    const QString sender = extractOrigin(QUrl(origin));\n', '    const QString sender = extractOrigin(QUrl(origin));\n'
         '    __android_log_print(ANDROID_LOG_INFO, "LIVE", "SAYS C++ message of %s %s | url %s", qPrintable(sender), qPrintable(message.left(60)), qPrintable(m_url.toString()));\n'),
        ('void AndroidWebViewPrivate::onNavigationStarted(const QString &url)\n{\n', 'void AndroidWebViewPrivate::onNavigationStarted(const QString &url)\n{\n'
         '    __android_log_print(ANDROID_LOG_INFO, "LIVE", "SAYS C++ start of %s", qPrintable(url));\n')))
    host = pathlib.Path('mobilewebview/android/src/org/mobilewebview/MobileWebView.java')
    text = host.read_text()
    text = swap(text, ('    public void onWebMessage(String message, String origin, boolean isMainFrame) {\n',
                       '    public void onWebMessage(String message, String origin, boolean isMainFrame) {\n'
                       '        android.util.Log.i("LIVE", "SAYS heard " + origin + " " + message + " | started " + mCurrentMainFrameOrigin);\n'))
    finished = re.search(r'    public void onNavigationFinished\(.*\) \{\n', text).group()
    host.write_text(swap(
        text,
        ('contentLength) -> {\n', 'contentLength) -> {\n            say("download " + url);\n'),
        ('    public void onNavigationStarted(String url) {\n',
         '    public void onNavigationStarted(String url) {\n        say("start " + url);\n'),
        (finished, finished + ('        say("finish " + url);\n' if 'String url' in finished else '        say("finish");\n')),
        *([('        mWaitingUrl = mWebView.getUrl();\n', '        mWaitingUrl = mWebView.getUrl();\n        say("asked " + load);\n')]
          if 'mWaitingUrl = mWebView.getUrl();' in text else []),
        ('    public void onProgressChanged(int progress) {\n',
         '    public void onProgressChanged(int progress) {\n        say("progress " + progress);\n'),
        ('    @Override\n    public void onMainFrameError() {', '''    private void say(String what) {
        final android.webkit.WebHistoryItem item = mWebView != null ? mWebView.copyBackForwardList().getCurrentItem() : null;
        android.util.Log.i("LIVE", "SAYS " + what + " | getUrl " + (mWebView != null ? mWebView.getUrl() : null)
                + " | progress " + (mWebView != null ? mWebView.getProgress() : -1)
                + " | opened " + (item != null ? item.getUrl() : null));
    }

    @Override
    public void onMainFrameError() {''')))
