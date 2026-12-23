"""Lets the live tests wait in one event loop, as an app runs, not in one of 10 ms after another: one_loop.py <tests>"""
import pathlib, sys

file = pathlib.Path(sys.argv[1])
text = file.read_text()
old = """    const QDeadlineTimer deadline(timeout);
    while (!done()) {
        if (deadline.hasExpired())
            return false;
        QTestEventLoop().enterLoopMSecs(10);
    }
    return true;
"""
new = """    const QDeadlineTimer deadline(timeout);
    bool isDone = false;
    QEventLoop loop;
    QTimer look;
    look.setSingleShot(true);
    QObject::connect(&look, &QTimer::timeout, &loop, [&]() {
        isDone = done();
        if (isDone || deadline.hasExpired())
            loop.quit();
        else
            look.start(10);
    });
    look.start(0);
    loop.exec();
    return isDone;
"""
assert text.count(old) == 1
file.write_text('#include <QEventLoop>\n#include <QTimer>\n' + text.replace(old, new))
