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
    ('a script for the page stays out of the frames', JAVA + 'ScriptGuard.java',
     'if (scripts.get(i).runOnSubFrames) {', 'if (true) {'),
    ('a page runs a script once', JAVA + 'ScriptGuard.java', ' + "\\n;let " + NAME + i + value + ";"', '',
     JAVA + 'BridgeScriptInjector.java', '!!document.documentElement&&', '',
     JAVA + 'BridgeScriptInjector.java', 'if ("true".equals(missing)) {', 'if (!"false".equals(missing)) {'),
    ('... or by the names alone (may survive)', JAVA + 'BridgeScriptInjector.java', '!!document.documentElement&&', '',
     JAVA + 'BridgeScriptInjector.java', 'if ("true".equals(missing)) {', 'if (!"false".equals(missing)) {'),
    ('scripts start again with a page written anew', JAVA + 'ScriptGuard.java',
     '"\\n;function " + NAME + i + "(){}"', '"\\n;let " + NAME + i + "=1;"'),
    ('... and so do those for the page alone', JAVA + 'ScriptGuard.java',
     '"===\'number\')(function(){"', '"===\'never\')(function(){"'),
    ('a frame gets no variables of theirs', JAVA + 'ScriptGuard.java',
     'sources.add(once(source, i, "=1"));', 'sources.add(source + "\\n;function " + NAME + i + "(){}");'),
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
for name, *changes in MUTATIONS:
    intact = {path: pathlib.Path(path).read_text() for path in changes[::3]}
    for path, old, new in zip(*[iter(changes)] * 3):
        source = pathlib.Path(path).read_text()
        assert source.count(old) == 1, (name, source.count(old))
        pathlib.Path(path).write_text(source.replace(old, new))
    red, log = check()
    for path, source in intact.items():
        pathlib.Path(path).write_text(source)
    word = 'NO BUILD' if red is None else 'SURVIVED' if not red else \
           'NO END  ' if red[0].startswith(('exits', 'no end')) else 'caught  '
    print('%s  %-46s %s' % (word, name, log if red is None else ', '.join(red)), flush=True)
    if word == 'NO END  ':
        print(log[-6000:])
