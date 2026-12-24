"""Lets the load that opens nothing stay on the site: both pages are on 127.0.0.1 then, in one process of WebKit"""
import pathlib, re

# The tests of this change.
STAYING = ('pageThatStays', 'pageThatFinishes', 'pageThatAsks', 'pageIsStillHeard', 'urlDoesNot', 'urlGoesBack', 'urlStays')

if __name__ == '__main__':
    file = pathlib.Path('mobilewebview/tests/tst_mobilewebview_e2e.mm')
    parts = re.split(r'(?m)^(?=void MobileWebViewE2ETest::)', file.read_text())
    count = 0
    for n, part in enumerate(parts):
        if re.match(r'void MobileWebViewE2ETest::(%s)\w*(?<!_data)\(\)' % '|'.join(STAYING[:-1]), part):
            assert part.count('OriginServer second(QStringLiteral("localhost"));') == 1, part[:80]
            parts[n] = part.replace('OriginServer second(QStringLiteral("localhost"));', 'OriginServer second;')
            count += 1
    assert count == 7, count
    file.write_text(''.join(parts))
