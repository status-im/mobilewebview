"""An app that only counts the first messages its pages miss: prepare.py <checkout> <api>"""
import pathlib, subprocess, sys

root, api = sys.argv[1:]
subprocess.run([sys.executable, 'trials/android/prepare.py', root, api], check=True)
main = pathlib.Path(root) / 'test-app/main.cpp'
code = main.read_text()
start, end = code.index('    MobileWebViewE2ETest live;'), code.index('    __android_log_print(ANDROID_LOG_INFO, "LIVE", "DONE')
main.write_text(code[:start] + """    Extra extra;
    const int failed = run(extra, {QStringLiteral("visits")});
""" + code[end:])
