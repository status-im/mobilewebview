"""Breaks one piece of the Apple side at a time and names the tests that notice:
mutate_apple.py [how many times to run the live tests at most] [part of a breakage's name]..."""
import collections, pathlib, re, subprocess, sys

times = int(sys.argv[1]) if len(sys.argv) > 1 else 1
asked = sys.argv[2:]

COMMON = 'mobilewebview/src/common/mobilewebviewbackend.cpp'
DELEGATE = 'mobilewebview/src/darwin/navigationdelegate.mm'
VIEW = 'mobilewebview/src/darwin/mobilewebviewbackend_darwin.mm'
SCRIPTS = 'mobilewebview/src/darwin/userscripts.mm'
ORIGIN = 'mobilewebview/src/common/origin_utils.cpp'
MUTATIONS = [
    ('the end of a load is followed', VIEW, 'if (!webView.loading && webView.URL) {', 'if (false) {'),
    ('a load under way is not on show', VIEW, 'if (!webView.loading && webView.URL) {', 'if (webView.URL) {'),
    ('the end of a load is not queued', VIEW, '            backend->updateUrlState(QUrl::fromNSURL(webView.URL));\n',
     '            const QUrl url = QUrl::fromNSURL(webView.URL);\n'
     '            QMetaObject::invokeMethod(backend, [backend, url]() { backend->updateUrlState(url); }, Qt::QueuedConnection);\n'),
    ('a finished page is not the next one', DELEGATE, 'NSURL *currentURL = wv.URL;\n',
     'NSURL *currentURL = wv.URL;\n                if (currentURL) backend->updateUrlState(QUrl::fromNSURL(currentURL));\n'),
    ('a script opens no page', COMMON, 'if (url.scheme() != QLatin1String("javascript")) {', 'if (true) {'),
    ('a script is no load of WebKit', COMMON, 'evaluateInPageWorld(QUrl::fromPercentEncoding(url.toEncoded(QUrl::RemoveScheme)));',
     'loadUrlImpl(url);'),
    ('a script runs among those of the page', VIEW, '        [webView evaluateJavaScript:source completionHandler:nil];\n',
     '        (void)webView; (void)source; evaluateJavaScript(script);\n'),
    ('stop() goes back by itself', COMMON, 'has not begun.\n    d->loadOpenedNothing();\n', 'has not begun.\n'),
    ('a new native view shows nothing', COMMON, '    m_bridgeInstalled = false;\n    m_shownUrl.clear();\n', '    m_bridgeInstalled = false;\n'),
    ('a lost renderer shows nothing', COMMON, '    m_shownUrl.clear();\n    setLoading(false);\n', '    setLoading(false);\n'),
    ('the first load keeps its url', COMMON, 'if (m_shownUrl.isEmpty()) {', 'if (false) {'),
    ('a part of the page on show is on show', COMMON,
     'updateUrlState(m_url.matches(m_shownUrl, QUrl::RemoveFragment) ? m_url : m_shownUrl);', 'updateUrlState(m_shownUrl);'),
    ('the way back to a file is a file load', COMMON,
     'm_hasLastFileUrl = isLocalPreviewUrl(url) && !m_lastFileUrl.isEmpty();', 'm_hasLastFileUrl = m_hasLastFileUrl && isLocalPreviewUrl(url);'),
    ('a file goes back to its own grant', COMMON, 'm_fileLoads.value(file, {url.toString(QUrl::FullyEncoded), m_lastFileReadAccessUrl});',
     'std::pair<QString, QString>{url.toString(QUrl::FullyEncoded), m_lastFileReadAccessUrl};'),
    ('the grant given last holds', COMMON, '    d->m_fileLoads.insert(fileUrl.adjusted(QUrl::RemoveFragment), {fileUrlText, readAccessDirUrl});\n',
     '    if (!d->m_fileLoads.contains(fileUrl.adjusted(QUrl::RemoveFragment)))\n'
     '        d->m_fileLoads.insert(fileUrl.adjusted(QUrl::RemoveFragment), {fileUrlText, readAccessDirUrl});\n'),
    ('only the default port of the scheme goes', ORIGIN, 'if ((port == 443 && scheme == QLatin1String("https"))\n'
     '        || (port == 80 && scheme == QLatin1String("http"))) {', 'if (port == 443 || port == 80) {'),
    ('the default port goes', ORIGIN, '        origin.setPort(-1);\n', ''),
    ('an IPv6 address keeps its brackets', ORIGIN, '    return originUrl(page).toString();\n',
     '    const int port = originUrl(page).port();\n'
     '    return page.scheme() + QStringLiteral("://") + page.host()\n'
     '        + (port == -1 ? QString() : QLatin1Char(\':\') + QString::number(port));\n'),
    ('a page made by another has its origin', ORIGIN, 'return isBlob(url) ? QUrl(url.path(QUrl::FullyEncoded)) : url;', 'return url;'),
    ('a page made by one without an origin has a name', ORIGIN, 'return isBlob(url) ? QStringLiteral("null") : QString();', 'return QString();'),
    ('a page made by another gets its messages', SCRIPTS,
     '|| scheme === \'blob:\';"\n            "  if (recipient && recipient !== (web ? self.origin', ';"\n            "  if (recipient && recipient !== (web ? self.origin'),
]
LIVE = ['pageThatStaysIsStillHeard', 'pageThatFinishesMeanwhileIsStillHeard', 'pageThatAsksAsWellIsStillHeard',
        'pageThatMovesMeanwhileIsStillHeard', 'pageIsStillHeardWhenALoadIsStoppedAtOnce', 'pageIsStillHeardWhenAnotherCannotBeReached',
        'pageIsStillHeardWhenItCannotBeLoadedAgain',
        'urlDoesNotGoBackWhileANewerLoadIsUnderWay', 'urlDoesNotGoBackOnceANewerLoadIsAskedFor',
        'urlDoesNotGoBackWhenTheHostGoesOnAtOnce', 'urlGoesBackToWhereThePageHasMoved', 'urlStaysWhenTheFirstLoadOpensNothing',
        'urlStaysWhenAScriptRunsMeanwhile', 'listedLocalPagesHaveTheBridge']
WITHOUT_A_PAGE = ['tst_origin_utils', 'tst_userscripts_manager', 'tst_mobilewebviewbackend_common']

TELL = re.findall(r'^    void (what\w+)\(\);$', pathlib.Path('mobilewebview/tests/tst_mobilewebview_e2e.mm').read_text(), re.M)


def check(until_red=False):
    build = subprocess.run(['cmake', '--build', 'build', '--parallel', '--target', 'tst_mobilewebview_e2e',
                            *WITHOUT_A_PAGE], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if build.returncode:
        return None, build.stdout[-3000:]
    red, said = collections.Counter(), []
    for command in [['build/tests/' + name] for name in WITHOUT_A_PAGE] + [['build/tests/tst_mobilewebview_e2e', *LIVE]] * times \
            + [['build/tests/tst_mobilewebview_e2e', name] for name in TELL]:
        out = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace').stdout
        red.update(name + (':' + row if row else '')
                   for name, row in re.findall(r'^FAIL!\s+: \w+::(\w+)\(([^)]*)\)', out, re.M))
        if 'Totals:' not in out:
            red['no end: ' + out[-500:]] += 1
        said += re.findall(r'TELLS.*', out) + re.findall(r'^(?:FAIL!|   (?:Actual|Expected)).*', out, re.M)
        if red and until_red:
            break
    return [name if times == 1 else '%s x%d' % (name, count) for name, count in red.items()], '\n'.join(said)


red, log = check()
print('as it is: %s\n%s' % (red or 'green', log), flush=True)
for name, path, old, new in MUTATIONS:
    source = pathlib.Path(path).read_text()
    assert source.count(old) == 1, (name, source.count(old))
    if asked and not any(part in name for part in asked):
        continue
    pathlib.Path(path).write_text(source.replace(old, new))
    red, log = check(until_red=not TELL)
    pathlib.Path(path).write_text(source)
    word = 'NO BUILD' if red is None else 'caught  ' if red else 'SURVIVED'
    print('%s  %-40s %s' % (word, name, ', '.join(red or [])), flush=True)
    if log:
        print(log, flush=True)
