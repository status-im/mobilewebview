"""An app that measures who is first, the page's script or the library's: prepare.py <checkout> <api>

  .        the late scripts run before anything else is done about the new page
  before   the old library
  after    the late scripts run after the rest
"""
import pathlib, subprocess, sys

root, api = sys.argv[1:]
if root == 'after':
    subprocess.run(['git', 'apply', '--verbose', str(pathlib.Path('trials/oldviews/after-the-rest.patch').resolve())], cwd=root, check=True)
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
