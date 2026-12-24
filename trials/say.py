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
    host = pathlib.Path('mobilewebview/android/src/org/mobilewebview/MobileWebView.java')
    say = 'say(%s);'
    host.write_text(swap(
        host.read_text(),
        ('contentLength) -> {\n            notifyUrlSettled();',
         'contentLength) -> {\n            ' + say % '"download " + url' + '\n            notifyUrlSettled();'),
        ('    public void onNavigationStarted(String url) {\n',
         '    public void onNavigationStarted(String url) {\n        ' + say % '"start " + url' + '\n'),
        ('    public void onNavigationFinished() {\n',
         '    public void onNavigationFinished() {\n        ' + say % '"finish"' + '\n'),
        ('    public void onProgressChanged(int progress) {\n',
         '    public void onProgressChanged(int progress) {\n        ' + say % '"progress " + progress' + '\n'),
        ('    /** A load is over, and one that opened no page', '''    private void say(String what) {
        final android.webkit.WebHistoryItem item = mWebView != null ? mWebView.copyBackForwardList().getCurrentItem() : null;
        android.util.Log.i("LIVE", "SAYS " + what + " | getUrl " + (mWebView != null ? mWebView.getUrl() : null)
                + " | progress " + (mWebView != null ? mWebView.getProgress() : -1)
                + " | opened " + (item != null ? item.getUrl() : null));
    }

    /** A load is over, and one that opened no page''')))
