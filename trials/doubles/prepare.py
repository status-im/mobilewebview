"""An app with the library as a variant has it: prepare.py <variant> <mode> <api>

  opens   the app opens pages in a hurry, and every page counts how many times the scripts ran
  live    the live tests in which the first version doubled messages now and then, again and again
"""
import pathlib, subprocess, sys

here = pathlib.Path(__file__).parent
JAVA = pathlib.Path('mobilewebview/android/src/org/mobilewebview')
NO_NAMES = ('ScriptGuard.java', ' + "\\n;let " + NAME + i + value + ";"', '')
# One more copy of the scripts for every page, once it is drawn or as soon as it is there.
LATE = ('BridgeScriptInjector.java', 'if ("true".equals(missing)) {', 'if (true) {')
EARLY = ('BridgeScriptInjector.java', 'if (!mScriptsStartWithThePage) {\n                    inject',
         'if (true) {\n                    inject')
VARIANTS = {'final': [], 'first version': None,
            'late copies': [LATE], 'late copies, no names': [LATE, NO_NAMES],
            'early copies': [EARLY], 'early copies, no names': [EARLY, NO_NAMES]}

variant, mode, api = sys.argv[1:]
changes = VARIANTS[variant]
if changes is None:
    # The one that doubled messages now and then.
    subprocess.run(['git', 'checkout', 'cc89786', '--', 'mobilewebview/android', 'mobilewebview/src'], check=True)
for name, old, new in changes or []:
    source = (JAVA / name).read_text()
    assert source.count(old) == 1, (name, source.count(old), old)
    (JAVA / name).write_text(source.replace(old, new))
subprocess.run([sys.executable, 'trials/android/prepare.py', '.', api], check=True)

main = pathlib.Path('test-app/main.cpp')
code = main.read_text()
run = 'static int run(QObject &test'
start, end = code.index('    MobileWebViewE2ETest live;'), code.index('    __android_log_print(ANDROID_LOG_INFO, "LIVE", "DONE')
assert code.count(run) == 1
code = code[:start] + {'opens': """    AppInAHurry hurry;
    const int failed = run(hurry);
""", 'live': """    int failed = 0;
    for (int pass = 0; pass < 25; ++pass) {
        MobileWebViewE2ETest live;
        failed += run(live, {QStringLiteral("everyPageIsHeardFromItsFirstCall"), QStringLiteral("siteSeenBeforeIsHeardAgain")});
    }
"""}[mode] + code[end:]
main.write_text(code.replace(run, (here / 'doubles.cpp').read_text() + '\n' + run))
