"""Answers for the user, who stays on a page that asks whether to leave it"""
import pathlib, sys

sys.path.insert(0, str(pathlib.Path(__file__).parent.parent))
from neutral import swap

file = pathlib.Path('mobilewebview/android/src/org/mobilewebview/MobileWebChromeClient.java')
file.write_text(swap(file.read_text(), ('    @Override\n    public void onReceivedTitle(', '''    @Override
    public boolean onJsBeforeUnload(WebView view, String url, String message, android.webkit.JsResult result) {
        android.util.Log.i("LIVE", "SAYS the page asks to stay");
        result.cancel();
        return true;
    }

    @Override
    public void onReceivedTitle(''')))
