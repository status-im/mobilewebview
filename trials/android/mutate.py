"""Breaks one piece of the Android side at a time and names the live tests that notice"""
import pathlib, re, shutil, subprocess, sys

# Parts of the names of the breakages to try; all by default.
asked = sys.argv[1:]

JAVA = 'mobilewebview/android/src/org/mobilewebview/'
CPP = 'mobilewebview/src/android/mobilewebviewbackend_android.cpp'
COMMON = 'mobilewebview/src/common/mobilewebviewbackend.cpp'
JAVA_VIEW = JAVA + 'MobileWebView.java'
MUTATIONS = [
    ('the progress is followed', JAVA_VIEW,
     'nativeOnLoadProgressChanged(ptr, progress));\n        notifyPageOnShow();\n', 'nativeOnLoadProgressChanged(ptr, progress));\n'),
    ('the end of a load is followed', JAVA_VIEW,
     '        notifyPageOnShow();\n        if (mWebView != null) {\n            mDataClear', '        if (mWebView != null) {\n            mDataClear'),
    ('a file that is refused is told of', JAVA_VIEW,
     '                withNativePtr(ptr -> nativeOnPageOnShow(ptr, load, null));\n', ''),
    ('the page is followed after a file that is refused', JAVA_VIEW,
     '                mLoad = load;\n                withNativePtr', '                withNativePtr'),
    ('a load that waits is not on show', JAVA + 'PageOnShow.java',
     'if (name == null || name.equals(mWaitingUrl)) {', 'if (name == null) {'),
    ('a load that WebView names no more does not wait', JAVA + 'PageOnShow.java',
     '        mWaitingUrl = null;\n        // A page of loadHtml()', '        // A page of loadHtml()'),
    ('html of the app has no name of its own', JAVA + 'PageOnShow.java', 'name.equals("about:blank") || ', ''),
    ('a javascript: URL tells no result', CPP, '    giveScript(m_runScriptMethod, script);\n', '    giveScript(m_evaluateJavaScriptMethod, script);\n'),
    ('stop() holds for a file as well', JAVA_VIEW,
     'public void stop() {\n        mLoadGeneration.incrementAndGet();\n', 'public void stop() {\n'),
    ('html of the app has its address', CPP, 'if (url.isEmpty() || url == QLatin1String("about:blank")) {', 'if (url.isEmpty()) {'),
    ('the app may have asked for another page', CPP,
     'if (load < m_awaitedLoad) {', 'if (false) {'),
    ('a load of the same address has a number of its own', CPP,
     '    m_awaitedLoad = ++m_lastLoad;\n    jstring jUrl = env->NewStringUTF(url.toString()',
     '    static QUrl before;\n    if (url != before)\n        ++m_lastLoad;\n    before = url;\n    m_awaitedLoad = m_lastLoad;\n'
     '    jstring jUrl = env->NewStringUTF(url.toString()'),
    ('nothing is asked for after stop()', CPP,
     '    m_awaitedLoad = 0;\n    callSimpleVoidMethod(m_stopMethod);', '    callSimpleVoidMethod(m_stopMethod);'),
    ('stop() goes back by itself', COMMON,
     'say nothing about a load that has not begun.\n    d->loadOpenedNothing();\n', 'say nothing about a load that has not begun.\n'),
    ('a page made by another has its bridge', 'mobilewebview/src/js/bootstrap_bridge_android.js', " || scheme === 'blob:'", ''),
    ('a page made by another gets its messages', JAVA + 'BridgeScriptBuilder.java', " || scheme === 'blob:'", ''),
    ('a page made by another has its origin, in Java', JAVA + 'OriginUtils.java', 'if (url.startsWith(BLOB)) {', 'if (false) {'),
    ('a page made by another has its origin, in C++', 'mobilewebview/src/common/origin_utils.cpp',
     'return isBlob(url) ? QUrl(url.path(QUrl::FullyEncoded)) : url;', 'return url;'),
]
copies = pathlib.Path('build/android-emulator/android-build/src/org/mobilewebview')


def check():
    # The Java sources are copied into the package once: let them be copied again.
    shutil.rmtree(copies, ignore_errors=True)
    build = subprocess.run(['make', 'build', 'TARGET_OS=android-emulator'],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
    if build.returncode:
        return None, build.stdout[-3000:]
    out = subprocess.run(['trials/android/run.sh', '.'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, errors='replace')
    red = [name + (':' + row if row else '')
           for name, row in re.findall(r'^FAIL!\s+: \w+::(\w+)\(([^)]*)\)', out.stdout, re.M)]
    if out.returncode and not red:
        red = ['no end'] if 'no end in sight' in out.stdout else ['exits with %d' % out.returncode]
    return red, out.stdout


red, log = check()
print('as it is: %s' % (red or 'green'), flush=True)
if red or red is None:
    print(log)
for name, path, old, new in MUTATIONS:
    source = pathlib.Path(path).read_text()
    assert source.count(old) == 1, (name, source.count(old))
    if asked and not any(part in name for part in asked):
        continue
    pathlib.Path(path).write_text(source.replace(old, new))
    red, log = check()
    pathlib.Path(path).write_text(source)
    word = 'NO BUILD' if red is None else 'SURVIVED' if not red else \
           'NO END  ' if red[0].startswith(('exits', 'no end')) else 'caught  '
    print('%s  %-50s %s' % (word, name, log if red is None else ', '.join(red)), flush=True)
    if word == 'NO END  ':
        print(log[-6000:])
