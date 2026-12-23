"""What the old code is asked: do the pages of a view work at all?

  neutral.py <tests of the live file>   prepares the file, prints the functions to run
"""
import pathlib, re, sys

ASKED = ('pageOpenedBy', 'everyPage', 'siteSeen', 'pagesInAHurry', 'frames')


def functions(live):
    return [name for name in re.findall(r'^    void (\w+)\(\);$', live, re.M) if not name.endswith('_data')]


def swap(text, *pairs):
    for before, after in pairs:
        assert text.count(before) == 1, (text.count(before), before)
        text = text.replace(before, after)
    return text


def neutral(live):
    live = swap(live, ('''        if (!m_backend.url().toString().startsWith(origin + QLatin1Char('/')))
            wrong.append(QStringLiteral("%1 called at %2").arg(origin, m_backend.url().toString()));
''', ''))
    return live, [name for name in functions(live) if name.startswith(ASKED)]


if __name__ == '__main__':
    file = pathlib.Path(sys.argv[1])
    live, asked = neutral(file.read_text())
    file.write_text(live)
    print(' '.join(asked))
