"""An app that measures who is first, the page's script or the library's: prepare.py <checkout> <api>

  .          the library as it is now
  before     the old one
  interface  the new one with the old way to hear a page, a Java interface
"""
import pathlib, subprocess, sys

root, api = sys.argv[1:]
if root == 'interface':
    listener = pathlib.Path('interface/mobilewebview/android/src/org/mobilewebview/PageMessageListener.java')
    source = listener.read_text()
    asked = 'if (!WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) {'
    assert source.count(asked) == 1
    listener.write_text(source.replace(asked, 'if (true) {'))
subprocess.run([sys.executable, 'trials/android/prepare.py', root, api], check=True)
main = pathlib.Path(root) / 'test-app/main.cpp'
code = main.read_text()
run = 'static int run(QObject &test'
assert code.count(run) == 1
start, end = code.index('    MobileWebViewE2ETest live;'), code.index('    __android_log_print(ANDROID_LOG_INFO, "LIVE", "DONE')
code = code[:start] + """    Race race;
    const int failed = run(race);
""" + code[end:]
race = (pathlib.Path(__file__).parent / 'race.cpp').read_text()
main.write_text(code.replace(run, race + '\n' + run))
