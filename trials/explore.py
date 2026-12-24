"""Adds the cases of explore.cpp to the live tests"""
import pathlib, re

from neutral import swap

cases = (pathlib.Path(__file__).parent / 'explore.cpp').read_text()
names = re.findall(r'^void CLASS::(\w+)\(\)', cases, re.M)
file = pathlib.Path('mobilewebview/tests/tst_mobilewebview_e2e.mm')
file.write_text(swap(
    file.read_text(),
    ('    void utf8PlainTextFileReadsAsUtf8();\n};\n',
     '    void utf8PlainTextFileReadsAsUtf8();\n' + ''.join('    void %s();\n' % name for name in names) + '};\n'),
    ('\nQTEST_MAIN(', cases.replace('CLASS', 'MobileWebViewE2ETest') + '\nQTEST_MAIN(')))
