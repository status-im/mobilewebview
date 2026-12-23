"""Breaks one piece of the Android side at a time and names the live tests that notice"""
import pathlib, re, shutil, subprocess, sys

JAVA = 'mobilewebview/android/src/org/mobilewebview/'
CPP = 'mobilewebview/src/android/mobilewebviewbackend_android.cpp'
MUTATIONS = [
    ('the scripts start with the page', JAVA + 'BridgeScriptInjector.java',
     'Collections.singleton("*")', 'Collections.singleton("https://*")'),
    ('a message waits for its page', JAVA + 'MobileWebView.java',
     'mMainHandler.post(() -> withNativePtr(ptr -> nativeOnWebMessageReceived(ptr, message,\n'
     '                OriginUtils.ofSender(origin, mCurrentMainFrameOrigin), isMainFrame)));',
     'withNativePtr(ptr -> nativeOnWebMessageReceived(ptr, message,\n'
     '                OriginUtils.ofSender(origin, mCurrentMainFrameOrigin), isMainFrame));'),
    ('a page outside the web has its host', JAVA + 'OriginUtils.java',
     'return named.endsWith("://") && pageOrigin.startsWith(named) ? pageOrigin : named;', 'return named;'),
    ('a frame has no bridge', JAVA + 'PageMessageListener.java', ' || !isMainFrame', ''),
    ('a script for the page stays out of the frames', JAVA + 'MainFrameOnly.java',
     'return source + "\\n;let " + NAME + index + ";";', 'return source;'),
    ('a page that stays keeps its address', CPP,
     'if (extractOrigin(QUrl(url)) == extractOrigin(m_startedPage)) {', 'if (true) {'),
    ('hosts are spelled as in url', CPP, 'const QString sender = extractOrigin(QUrl(origin));', 'const QString sender = origin;'),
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
    file = pathlib.Path(path)
    source = file.read_text()
    assert source.count(old) == 1, (name, source.count(old))
    file.write_text(source.replace(old, new))
    red, log = check()
    file.write_text(source)
    word = 'NO BUILD' if red is None else 'caught  ' if red else 'SURVIVED'
    print('%s  %-46s %s' % (word, name, log if red is None else ', '.join(red)), flush=True)
