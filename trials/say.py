"""Lets the library say what the platform tells it about the loads: say.py apple | android"""
import pathlib, sys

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
    file.write_text(text)
else:
    file = pathlib.Path('mobilewebview/android/src/org/mobilewebview/MobileWebView.java')
    log = 'android.util.Log.i("LIVE", "SAYS " + %s);'
    file.write_text(swap(
        file.read_text(),
        ('contentLength) -> {\n            notifyUrlSettled();',
         'contentLength) -> {\n            ' + log % '"download of " + url' + '\n            notifyUrlSettled();'),
        ('    public void onNavigationStarted(String url) {\n',
         '    public void onNavigationStarted(String url) {\n        ' + log % '"start " + url' + '\n'),
        ('        final String url = mWebView != null ? mWebView.getUrl() : null;\n        if (url != null) {\n',
         '        final String url = mWebView != null ? mWebView.getUrl() : null;\n        ' + log % '"getUrl " + url'
         + '\n        if (url != null) {\n')))
    client = pathlib.Path('mobilewebview/android/src/org/mobilewebview/MobileWebViewClient.java')
    client.write_text(swap(client.read_text(), (
        '        Log.d(TAG, "onPageFinished: " + url);', '        ' + log % '"finish " + url')))
