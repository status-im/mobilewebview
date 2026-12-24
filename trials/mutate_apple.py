"""Breaks one piece of the Apple side at a time and names the tests that notice"""
import pathlib, re, subprocess

COMMON = 'mobilewebview/src/common/mobilewebviewbackend.cpp'
DELEGATE = 'mobilewebview/src/darwin/navigationdelegate.mm'
VIEW = 'mobilewebview/src/darwin/mobilewebviewbackend_darwin.mm'
MUTATIONS = [
    ('a load that failed is told of', DELEGATE, 'if (navigation == self.askedLoad) {', 'if (false) {'),
    ('only the newest load counts', DELEGATE, 'if (navigation == self.askedLoad) {', 'if (true) {'),
    ('the page may have moved', DELEGATE, 'if (webView.URL && !webView.loading) {', 'if (false) {'),
    ('something else may load by then', DELEGATE, 'if (webView.URL && !webView.loading) {', 'if (webView.URL) {'),
    ('a finished page is not the next one', DELEGATE, 'if (currentURL && !wv.loading) {', 'if (currentURL) {'),
    ('the newest load is known', VIEW, 'delegate.askedLoad = [webView loadRequest:request];', '[webView loadRequest:request];'),
    ('stop() goes back by itself', COMMON, 'has not begun.\n    d->loadOpenedNothing();\n', 'has not begun.\n'),
    ('a new native view shows nothing', COMMON, '    m_bridgeInstalled = false;\n    m_shownUrl.clear();\n', '    m_bridgeInstalled = false;\n'),
    ('a lost renderer shows nothing', COMMON, '    m_shownUrl.clear();\n    setLoading(false);\n', '    setLoading(false);\n'),
    ('the first load keeps its url', COMMON, 'if (m_shownUrl.isEmpty()) {', 'if (false) {'),
    ('a part of the page on show is on show', COMMON,
     'updateUrlState(m_url.matches(m_shownUrl, QUrl::RemoveFragment) ? m_url : m_shownUrl);', 'updateUrlState(m_shownUrl);'),
    ('the way back to a file is a file load', COMMON,
     'm_hasLastFileUrl = isLocalPreviewUrl(url) && !m_lastFileUrl.isEmpty();', 'm_hasLastFileUrl = m_hasLastFileUrl && isLocalPreviewUrl(url);'),
]
LIVE = ['pageThatStaysIsStillHeard', 'pageThatFinishesMeanwhileIsStillHeard', 'pageThatAsksAsWellIsStillHeard',
        'pageIsStillHeardWhenALoadIsStoppedAtOnce', 'pageIsStillHeardWhenAnotherCannotBeReached',
        'urlDoesNotGoBackWhileANewerLoadIsUnderWay', 'urlGoesBackToWhereThePageHasMoved', 'urlStaysWhenTheFirstLoadOpensNothing']


def check():
    build = subprocess.run(['cmake', '--build', 'build', '--parallel', '--target', 'tst_mobilewebview_e2e',
                            'tst_mobilewebviewbackend_common'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if build.returncode:
        return None, build.stdout[-3000:]
    red = []
    for command in (['build/tests/tst_mobilewebviewbackend_common'], ['build/tests/tst_mobilewebview_e2e', *LIVE]):
        out = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace').stdout
        red += [name + (':' + row if row else '') for name, row in re.findall(r'^FAIL!\s+: \w+::(\w+)\(([^)]*)\)', out, re.M)]
        if 'Totals:' not in out:
            red.append('no end: ' + out[-500:])
    return red, ''


red, log = check()
print('as it is: %s %s' % (red or 'green', log), flush=True)
for name, path, old, new in MUTATIONS:
    source = pathlib.Path(path).read_text()
    assert source.count(old) == 1, (name, source.count(old))
    pathlib.Path(path).write_text(source.replace(old, new))
    red, log = check()
    pathlib.Path(path).write_text(source)
    word = 'NO BUILD' if red is None else 'caught  ' if red else 'SURVIVED'
    print('%s  %-40s %s' % (word, name, log if red is None else ', '.join(red)), flush=True)
