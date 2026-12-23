"""Breaks one piece of the change at a time and names the tests that notice.

  mutate.py native <index> <count>   C++ and Objective-C++, needs build/ configured with tests
  mutate.py scripts                  the Android bridge script and the Java that delivers messages

Exits with 1 when a mutation survives or does not build.
"""
import re, subprocess, sys

C = 'mobilewebview/src/common/mobilewebviewbackend.cpp'
O = 'mobilewebview/src/common/origin_utils.cpp'
U = 'mobilewebview/src/darwin/userscripts.mm'
J = 'mobilewebview/src/js/bootstrap_bridge_android.js'
B = 'mobilewebview/android/src/org/mobilewebview/BridgeScriptBuilder.java'

NATIVE = [
    ('message names its recipient (Apple)', U,
     '''            "  if (recipient && recipient !== (web ? self.origin : location.protocol + '//')) return 'other_page';"\n''', ''),
    ('a page outside the web goes by its scheme (Apple)', U, "(web ? self.origin : location.protocol + '//')", '(self.origin)'),
    ('incoming check', C, 'if (keepsPagesOut() && !isOriginAllowed(origin, m_allowedOrigins)) {', 'if (false) {'),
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
    ('an opened page does not replace the list', C, 'if (!m_hostListsOrigins && !origin.isEmpty()) {', 'if (!origin.isEmpty()) {'),
    ('a navigation does not extend the list', C, 'if (m_hostListsOrigins || origin.isEmpty() ||', 'if (origin.isEmpty() ||'),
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
    m_pageUrl''', '''    if ((!keepsPagesOut() || isOriginAllowed(origin, m_allowedOrigins))
        && MobileWebView::tryHandleInlineDownloadMessage(q_ptr, message)) {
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
]
SCRIPTS = [
    ('the list is checked', J, 'if (origins && !isListed(', 'if (false && !isListed('),
    ('a page outside the web goes by its scheme', J, "web ? location.origin : location.protocol + '//'", 'location.origin'),
    ('operators only', J, 'if (matches(origins[i], origin)) {',
     "if (new RegExp('^' + origins[i].replace(/[.\\/]/g, '\\\\$&').replace(/[*]/g, '.*') + '$').test(origin)) {"),
    ('the message names its recipient (Java)', B, "if (recipient && ", 'if (false && '),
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
    js = run('sh', '-c', 'cd mobilewebview/tests/js && node --test --test-reporter=spec test/bootstrap_bridge_android.test.js')
    if js.returncode:
        red += ['js: ' + name for name in sorted(set(re.findall(r'^\s*✖ (.+?) \(', js.stdout, re.M)))] or ['js exits with %d' % js.returncode]
    java = run('bash', 'scripts/run_java_android_tests.sh')
    if java.returncode:
        red += ['java: ' + line for line in re.findall(r'at org\.mobilewebview\.(\w+Test)\.main', java.stdout)[:1]] or ['java']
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
