"""Lets the load that opens nothing stay on the site: both pages are on 127.0.0.1 then, in one process of WebKit.
The one test that is on one site already goes to another."""
import pathlib, re

# The tests of this change.
STAYING = ('pageThatStays', 'pageThatFinishes', 'pageThatAsks', 'pageIsStillHeard', 'urlDoesNot', 'urlGoesBack', 'urlStays')
ANOTHER, SAME = 'OriginServer second(QStringLiteral("localhost"));', 'OriginServer second;'

if __name__ == '__main__':
    file = pathlib.Path('mobilewebview/tests/tst_mobilewebview_e2e.mm')
    parts = re.split(r'(?m)^(?=void MobileWebViewE2ETest::)', file.read_text())
    count = 0
    for n, part in enumerate(parts):
        if (re.match(r'void MobileWebViewE2ETest::(%s)\w*(?<!_data)\(\)' % '|'.join(STAYING), part)
                and 'TheFirstLoadOpensNothing' not in part[:80]):
            before, after = (SAME, ANOTHER) if 'ItCannotBeLoadedAgain()' in part[:80] else (ANOTHER, SAME)
            assert part.count(before) == 1, part[:80]
            parts[n] = part.replace(before, after)
            count += 1
    assert count == 11, count
    file.write_text(''.join(parts))
