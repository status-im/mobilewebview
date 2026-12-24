"""Breaks one piece of the Android side at a time and names the live tests that notice"""
import pathlib, re, shutil, subprocess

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
     '                notifyPageOnShow();\n                withNativePtr(ptr -> nativeOnNavigationFailed(ptr));',
     '                withNativePtr(ptr -> nativeOnNavigationFailed(ptr));'),
    ('a load that waits is not on show', JAVA_VIEW,
     'if (url != null && !url.equals(mWaitingUrl)) {', 'if (url != null) {'),
    ('a load that is over does not wait', JAVA_VIEW,
     'if (mWaitingUrl != null && mWaitingUrl.equals(url)) {', 'if (false) {'),
    ('a page that has begun does not wait', JAVA_VIEW,
     '        mWaitingUrl = null;\n        withNativePtr(ptr -> nativeOnNavigationStarted', '        withNativePtr(ptr -> nativeOnNavigationStarted'),
    ('stop() holds for a file as well', JAVA_VIEW,
     'public void stop() {\n        mLoadGeneration.incrementAndGet();\n', 'public void stop() {\n'),
    ('html of the app has its address', CPP, 'if (url == QLatin1String("about:blank")) {', 'if (false) {'),
    ('the app may have asked for another page', CPP,
     'if (!m_askedUrl.isEmpty() && askedUrl != m_askedUrl) {', 'if (false) {'),
    ('nothing is asked for after stop()', CPP,
     '    m_askedUrl.clear();\n    callSimpleVoidMethod(m_stopMethod);', '    callSimpleVoidMethod(m_stopMethod);'),
    ('stop() goes back by itself', COMMON,
     'say nothing about a load that has not begun.\n    d->loadOpenedNothing();\n', 'say nothing about a load that has not begun.\n'),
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
    pathlib.Path(path).write_text(source.replace(old, new))
    red, log = check()
    pathlib.Path(path).write_text(source)
    word = 'NO BUILD' if red is None else 'SURVIVED' if not red else \
           'NO END  ' if red[0].startswith(('exits', 'no end')) else 'caught  '
    print('%s  %-50s %s' % (word, name, log if red is None else ', '.join(red)), flush=True)
    if word == 'NO END  ':
        print(log[-6000:])
