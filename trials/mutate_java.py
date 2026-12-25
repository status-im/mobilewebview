"""Breaks one rule about origins at a time and names the tests without a view that notice"""
import pathlib, subprocess

JAVA = 'mobilewebview/android/src/org/mobilewebview/'
MUTATIONS = [
    ('the port of https stays on http', JAVA + 'OriginUtils.java', 'port != defaultPort(scheme)', 'port != 80 && port != 443'),
    ('the default port goes', JAVA + 'OriginUtils.java', ' && port != defaultPort(scheme)', ''),
    ('a page made by another has its origin', JAVA + 'OriginUtils.java', 'if (url.startsWith(BLOB)) {', 'if (false) {'),
    ('a page made by another gets its messages', JAVA + 'BridgeScriptBuilder.java', " || scheme === 'blob:'", ''),
    ('a page made by another has its bridge', 'mobilewebview/src/js/bootstrap_bridge_android.js', " || scheme === 'blob:'", ''),
    ('a page of another site waits for its start', JAVA + 'PageOnShow.java', '|| beforePath(name).equals(beforePath(mStartedUrl))', '|| true'),
    ('a page is followed within its site', JAVA + 'PageOnShow.java', '|| beforePath(name).equals(beforePath(mStartedUrl))', '|| name.equals(mStartedUrl)'),
    ('a load under way is not on show', JAVA + 'PageOnShow.java', 'name == null || name.equals(mWaitingUrl)', 'name == null'),
    ('a load that opened nothing does not wait', JAVA + 'PageOnShow.java', '        mWaitingUrl = null;\n        // A page', '        // A page'),
    ('html of the host has no name of its own', JAVA + 'PageOnShow.java', 'name.equals("about:blank") || ', ''),
    ('the page on show is heard at once', JAVA + 'MessageOrder.java', 'if (ofPageOnShow && mWaiting == 0) {', 'if (false) {'),
    ('a message waits for the start of its page', JAVA + 'MessageOrder.java', 'if (ofPageOnShow && mWaiting == 0) {', 'if (mWaiting == 0) {'),
    ('no message overtakes another', JAVA + 'MessageOrder.java', 'if (ofPageOnShow && mWaiting == 0) {', 'if (ofPageOnShow) {'),
    ('a message that was told waits no more', JAVA + 'MessageOrder.java', '            --mWaiting;\n', ''),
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
