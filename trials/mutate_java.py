"""Breaks one rule about origins at a time and names the tests without a view that notice"""
import pathlib, subprocess

JAVA = 'mobilewebview/android/src/org/mobilewebview/'
MUTATIONS = [
    ('the port of https stays on http', JAVA + 'OriginUtils.java', 'port != defaultPort(scheme)', 'port != 80 && port != 443'),
    ('the default port goes', JAVA + 'OriginUtils.java', ' && port != defaultPort(scheme)', ''),
    ('a page made by another has its origin', JAVA + 'OriginUtils.java', 'if (url.startsWith(BLOB)) {', 'if (false) {'),
    ('a page made by another gets its messages', JAVA + 'BridgeScriptBuilder.java', " || scheme === 'blob:'", ''),
    ('a page made by another has its bridge', 'mobilewebview/src/js/bootstrap_bridge_android.js', " || scheme === 'blob:'", ''),
]
TESTS = [('java', ['bash', 'scripts/run_java_android_tests.sh'], '.'), ('js', ['npm', 'test'], 'mobilewebview/tests/js')]


def red():
    return [name for name, command, where in TESTS
            if subprocess.run(command, cwd=where, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode]


print('as it is: %s' % (red() or 'green'), flush=True)
for name, path, old, new in MUTATIONS:
    source = pathlib.Path(path).read_text()
    assert source.count(old) == 1, (name, source.count(old))
    pathlib.Path(path).write_text(source.replace(old, new))
    noticed = red()
    pathlib.Path(path).write_text(source)
    print('%s  %-45s %s' % ('caught  ' if noticed else 'SURVIVED', name, ', '.join(noticed)), flush=True)
