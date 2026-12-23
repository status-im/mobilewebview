"""An app that measures who is first, the page's script or the library's: prepare.py <checkout> <api>

  .        the late scripts are put together for every page
  before   the old library
  ahead    ... put together in advance
  sooner   ... and run before anything else is done about the new page
"""
import pathlib, subprocess, sys

root, api = sys.argv[1:]
if root in ('ahead', 'sooner'):
    subprocess.run(['git', 'apply', '--verbose', str(pathlib.Path('trials/oldviews/ahead.patch').resolve())], cwd=root, check=True)
if root == 'sooner':
    client = pathlib.Path('sooner/mobilewebview/android/src/org/mobilewebview/MobileWebViewClient.java')
    first = '        mHost.onNavigationStarted(url);\n'
    then = '        mHost.onNavigationLifecycle(view, true, ScriptInjectionPhase.ON_PAGE_STARTED);\n'
    source = client.read_text()
    assert source.count(first + then) == 1
    client.write_text(source.replace(first + then, then + first))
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
