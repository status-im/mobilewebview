"""Takes out of the copied tests what the old library cannot compile"""
import pathlib, re

file = pathlib.Path('mobilewebview/tests/tst_mobilewebviewbackend_common.mm')
text = file.read_text()
name = 'loadThatMakesWayForANewerOneLeavesTheUrlToIt'
text, declared = re.subn(r'    void %s\(\);\n' % name, '', text)
text, defined = re.subn(r'(?ms)^void MobileWebViewBackendCommonTest::%s\(\)\n\{.*?^\}\n\n' % name, '', text)
assert (declared, defined) == (1, 1), (declared, defined)
file.write_text(text)
