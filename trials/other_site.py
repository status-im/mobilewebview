"""Lets the load that opens nothing go to another site: 127.0.0.1 is on show, localhost is asked for"""
import pathlib, re

file = pathlib.Path('mobilewebview/tests/tst_mobilewebview_e2e.mm')
parts = re.split(r'(?m)^(?=void MobileWebViewE2ETest::)', file.read_text())
count = 0
for n, part in enumerate(parts):
    if re.match(r'void MobileWebViewE2ETest::(pageThatStays|pageIsStillHeard|urlDoesNot)\w*(?<!_data)\(\)', part):
        assert part.count('OriginServer second;') == 1, part[:80]
        parts[n] = part.replace('OriginServer second;', 'OriginServer second(QStringLiteral("localhost"));')
        count += 1
assert count == 4, count
file.write_text(''.join(parts))
