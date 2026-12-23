"""An app that only opens pages in a hurry, with the library as a variant has it: prepare.py <variant> <api>"""
import pathlib, subprocess, sys

here = pathlib.Path(__file__).parent
JAVA = pathlib.Path('mobilewebview/android/src/org/mobilewebview')
NO_NAMES = ('ScriptGuard.java', ' + "\\n;let " + NAME + i + "=1;"', '')
OLD_QUESTION = [('BridgeScriptInjector.java', '!!document.documentElement&&', ''),
                ('BridgeScriptInjector.java', 'if ("true".equals(missing)) {', 'if (!"false".equals(missing)) {')]
VARIANTS = {'final': [], 'first version': None, 'no guard': [NO_NAMES] + OLD_QUESTION,
            'question alone': [NO_NAMES], 'names alone': OLD_QUESTION}

variant, api = sys.argv[1:]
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
code = code[:start] + '    AppInAHurry hurry;\n    const int failed = run(hurry);\n' + code[end:]
main.write_text(code.replace(run, (here / 'doubles.cpp').read_text() + '\n' + run))
