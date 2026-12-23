"""Breaks one piece of the change at a time and names the tests that notice.

  mutate.py native <index> <count>   C++ and Objective-C++, needs build/ configured with tests
  mutate.py scripts                  the page scripts and the Android Java

Exits with 1 when a mutation survives or does not build.
"""
import re, subprocess, sys

C = 'mobilewebview/src/common/mobilewebviewbackend.cpp'
O = 'mobilewebview/src/common/origin_utils.cpp'
U = 'mobilewebview/src/darwin/userscripts.mm'
N = 'mobilewebview/src/darwin/navigationdelegate.mm'
JS = 'mobilewebview/src/js/'
JAVA = 'mobilewebview/android/src/org/mobilewebview/'
FRAME = '''  // The bridge belongs to the page, not to the frames inside it.
  if (window !== window.top) {
    return;
  }

'''

NATIVE = [
    ('message names its recipient (Apple)', U,
     '''            "  if (recipient && recipient !== (web ? self.origin : location.protocol + '//')) return 'other_page';"\n''', ''),
    ('a page outside the web goes by its scheme (Apple)', U, "(web ? self.origin : location.protocol + '//')", '(self.origin)'),
    ('incoming check', C, 'if (!mayUseBridge(origin)) {', 'if (false) {'),
    ('outgoing check', C, '''    if (keepsPagesOut()
        && !isOriginAllowed(origin.isEmpty()''', '''    if (false
        && !isOriginAllowed(origin.isEmpty()'''),
    ('outgoing check knows local pages', C, 'origin.isEmpty() ? locationOrigin(m_pageUrl) : origin', 'origin'),
    ('page known by its message', C, '    m_pageUrl = QUrl(origin);\n', ''),
    ('page known by its load', C, '    m_pageUrl = url;\n', ''),
    ('early list applied with the view', C, '''    if (m_hostListsOrigins) {
        installHostBridge();
        return;
    }

    m_invokeKey''', '    m_invokeKey'),
    ('a page does not replace the list of the host', C, 'if (m_hostListsOrigins || url.isEmpty()) {', 'if (url.isEmpty()) {'),
    ('the channel gets the list', C, '''    m_allowedOrigins.removeDuplicates();

    if (m_transport) {''', '''    m_allowedOrigins.removeDuplicates();

    if (false) {'''),
    ('a new list reaches the native view', C, '''        if (m_bridgeInstalled) {
            installHostBridge();
        }
''', ''),
    ('a download passes before the check', C, '''    if (MobileWebView::tryHandleInlineDownloadMessage(q_ptr, message)) {
        return;
    }
    m_pageUrl''', '''    if (mayUseBridge(origin) && MobileWebView::tryHandleInlineDownloadMessage(q_ptr, message)) {
        return;
    }
    m_pageUrl'''),
    ('the native view hears every web page', C, 'QStringList heard{QStringLiteral("https://*"), QStringLiteral("http://*")};', 'QStringList heard;'),
    ('the native view hears listed pages of an own scheme', C, '            heard.append(origin);\n', ''),
    ('entries are normalised', C, 'm_allowedOrigins += originSpellings(origin);', 'm_allowedOrigins += origin;'),
    ('"*" keeps nobody out', C, 'return m_hostListsOrigins && !m_allowedOrigins.contains(QLatin1String("*"));', 'return m_hostListsOrigins;'),
    ('the recipient is passed on', C, '    return locationOrigin(m_pageUrl);\n', '    return {};\n'),
    ('the script path is kept for later installs', C, '    d->m_webChannelScriptPath = webChannelScriptPath;\n', ''),
    ('a page outside the web goes by its scheme', O, 'if (!https && scheme != QLatin1String("http")) {', 'if (scheme.isEmpty()) {'),
    # Without a list.
    ('a page is known when it begins (Apple)', N, '''            if (backend && currentURL) {
                backend->updateUrlState(QUrl::fromNSURL(currentURL));
            }
''', ''),
    ('the bridge follows the page', C, '    allowOnlyOriginOf(url);\n    if (m_url == url) {', '    if (m_url == url) {'),
    ('the bridge follows the page back to the same url', C, '''    allowOnlyOriginOf(url);
    if (m_url == url) {
        return;
    }
''', '''    if (m_url == url) {
        return;
    }
    allowOnlyOriginOf(url);
'''),
    ('the bridge serves one page at a time', C, 'updateAllowedOrigins({origin.isEmpty() ? locationOrigin(url) : origin});',
     'updateAllowedOrigins(m_allowedOrigins + QStringList{origin.isEmpty() ? locationOrigin(url) : origin});'),
    ('a page without an origin has no bridge', C, 'updateAllowedOrigins({origin.isEmpty() ? locationOrigin(url) : origin});',
     'if (!origin.isEmpty()) updateAllowedOrigins({origin});'),
    ('until the first page anyone is heard', C, 'm_hostListsOrigins ? !keepsPagesOut() : m_allowedOrigins.isEmpty();', 'm_hostListsOrigins && !keepsPagesOut();'),
    ('a late native view follows the page asked for', C, '        openedOrigins(),\n        m_invokeKey', '        QStringList{QStringLiteral("*")},\n        m_invokeKey'),
    ('a page made by another has its origin', O, 'url.scheme() == QLatin1String("blob") ? QUrl(url.path(QUrl::FullyEncoded)) : url', 'url'),
]
SCRIPTS = [
    ('the list is checked', JS + 'bootstrap_bridge_android.js', 'if (origins && !isListed(', 'if (false && !isListed('),
    ('a page outside the web goes by its scheme', JS + 'bootstrap_bridge_android.js',
     "web ? location.origin : location.protocol + '//'", 'location.origin'),
    ('operators only', JS + 'bootstrap_bridge_android.js', 'if (matches(origins[i], origin)) {',
     "if (new RegExp('^' + origins[i].replace(/[.\\/]/g, '\\\\$&').replace(/[*]/g, '.*') + '$').test(origin)) {"),
    ('a frame has no bridge', JS + 'bootstrap_bridge_android.js', FRAME, ''),
    ('a frame has no channel', JS + 'bootstrap_page.js', FRAME, ''),
    ('a frame keeps its downloads', JS + 'inline_download_interceptor.js', 'if (window !== window.top) {', 'if (false) {'),
    ('a media report says what happened', JS + 'media_playback_watcher.js', '(playing ? 1 : 0)', '(playing ? 0 : 1)'),
    ('a media report names its document', JS + 'media_playback_watcher.js', "+ ':' + documentId", "+ ':'"),
    ('the message names its recipient (Java)', JAVA + 'BridgeScriptBuilder.java', 'if (recipient && ', 'if (false && '),
    ('the WebView accepts the rule', JAVA + 'BridgeScriptInjector.java', 'Collections.singleton("*")', 'Collections.singleton("https://*")'),
    ('scripts that start with the page do not run again', JAVA + 'BridgeScriptInjector.java', 'if (!mScriptsStartWithThePage) {\n                    inject', 'if (true) {\n                    inject'),
    ('scripts start with the page only if it is heard', JAVA + 'BridgeScriptInjector.java', 'mHost.hearsPagesFromTheStart()\n            && ', ''),
    ('all scripts or none', JAVA + 'BridgeScriptInjector.java', '            clearDocumentStartScripts();\n            return false;', '            return false;'),
    ('new scripts replace the old', JAVA + 'BridgeScriptInjector.java', '        clearDocumentStartScripts();\n        mScripts', '        mScripts'),
    ('... and the late ones as well', JAVA + 'BridgeScriptInjector.java', '        mLateScripts = ScriptGuard', '        if (mLateScripts.isEmpty()) mLateScripts = ScriptGuard'),
    ('a late script does not come twice', JAVA + 'ScriptGuard.java', ' + "\\n;let " + NAME + i + value + ";"', ''),
    ('scripts start again with a page written anew', JAVA + 'ScriptGuard.java', '"\\n;function " + NAME + i + "(){}"', '"\\n;let " + NAME + i + "=1;"'),
    ('... and so do those for the page alone', JAVA + 'ScriptGuard.java', '"===\'number\')(function(){"', '"===\'never\')(function(){"'),
    ('a frame gets no variables of theirs', JAVA + 'ScriptGuard.java', 'sources.add(once(source, i, "=1"));',
     'sources.add(source + "\\n;function " + NAME + i + "(){}");'),
    ('late scripts are no sign of a page written anew', JAVA + 'ScriptGuard.java',
     'sources.add(once(scripts.get(i).source, i, ""));', 'sources.add(once(scripts.get(i).source, i, "=1"));'),
    ('a page that has the scripts gets no more', JAVA + 'BridgeScriptInjector.java', 'if ("true".equals(missing)) {', 'if (true) {'),
    ('a page without the scripts gets them', JAVA + 'BridgeScriptInjector.java', '                injectIfMissing();\n', ''),
    ('a script for the page stays out of the frames', JAVA + 'ScriptGuard.java', 'if (scripts.get(i).runOnSubFrames) {', 'if (true) {'),
    ('the names are taken before any script', JAVA + 'ScriptGuard.java', 'sources.add(0, ', 'sources.add('),
    ('a frame is not heard', JAVA + 'PageMessageListener.java', ' || !isMainFrame', ''),
    ('media of a frame is', JAVA + 'PageMessageListener.java',
     'text == null || MediaPlaybackTracker.forwardReport(text, mHost) || !isMainFrame',
     'text == null || !isMainFrame || MediaPlaybackTracker.forwardReport(text, mHost)'),
    ('a binary message is left alone', JAVA + 'PageMessageListener.java', ' || message.getType() != WebMessageCompat.TYPE_STRING', ''),
    ('nothing is heard without the native side', JAVA + 'PageMessageListener.java', 'mHost.nativePtr() == 0 || ', ''),
    ('the listener accepts its rule', JAVA + 'PageMessageListener.java', 'Collections.singleton("*")', 'Collections.singleton("https://*")'),
    ('no listener is no failure', JAVA + 'PageMessageListener.java', 'isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)', 'isFeatureSupported(WebViewFeature.DOCUMENT_START_SCRIPT)'),
    ('a page outside the web has its host', JAVA + 'OriginUtils.java', 'named.endsWith("://") && ', 'false && '),
    ('only its own scheme', JAVA + 'OriginUtils.java', ' && pageOrigin.startsWith(named)', ''),
    ('a media report is no message', JAVA + 'MediaPlaybackTracker.java', 'if (!plays && !message.startsWith(STOPPED)) {', 'if (true) {'),
    ('a media report needs a document', JAVA + 'MediaPlaybackTracker.java', 'if (!documentId.isEmpty()) {', 'if (true) {'),
]


def run(*command):
    return subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')


def native():
    build = run('ninja', '-C', 'build')
    if build.returncode:
        return None, build.stdout[-1500:]
    red = []
    for test in ('tst_origin_utils', 'tst_mobilewebviewbackend_common', 'tst_userscripts_manager', 'tst_mobilewebview_e2e'):
        out = run('build/tests/' + test)
        failed = re.findall(r'^FAIL!\s+: \w+::(\w+)\(([^)]*)\)', out.stdout, re.M)
        red += [test[4:] + '.' + name + (':' + row if row else '') for name, row in failed]
        if out.returncode and not failed:
            red.append(test[4:] + ' exits with %d' % out.returncode)
    return red, ''


def scripts():
    red = []
    js = run('sh', '-c', 'cd mobilewebview/tests/js && node --test --test-reporter=spec test/*.test.js')
    if js.returncode:
        red += ['js: ' + name for name in sorted(set(re.findall(r'^\s*✖ (.+?) \(', js.stdout, re.M)))] or ['js exits with %d' % js.returncode]
    java = run('bash', 'scripts/run_java_android_tests.sh')
    if java.returncode:
        red += ['java: ' + line for line in re.findall(r'at org\.mobilewebview\.(\w+Test\.\w+)', java.stdout)[:1]] or ['java']
    return red, ''


kind = sys.argv[1]
check, mutations = (scripts, SCRIPTS) if kind == 'scripts' else (native, NATIVE[int(sys.argv[2])::int(sys.argv[3])])
red, log = check()
if red or red is None:
    sys.exit('Not green to begin with: %s %s' % (red, log))
bad = 0
for name, path, old, new in mutations:
    source = open(path, encoding='utf-8').read()
    assert source.count(old) == 1, (name, source.count(old))
    open(path, 'w', encoding='utf-8').write(source.replace(old, new))
    red, log = check()
    open(path, 'w', encoding='utf-8').write(source)
    if red:
        print('caught    %-52s %s' % (name, ', '.join(red)), flush=True)
    else:
        bad += 1
        print('%s %-52s %s' % ('NO BUILD ' if red is None else 'SURVIVED ', name, log), flush=True)
sys.exit(1 if bad else 0)
