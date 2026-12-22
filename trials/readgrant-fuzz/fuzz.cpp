// Lines "base64(UTF-16LE raw) TAB href". Counts texts for which covers() is true while the engine opens a path outside the grant.
#include "engine.h"
#include "readgrant.h"
#include <QCoreApplication>
#include <QHash>
#include <QUrl>
#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QFile in(app.arguments().at(1));
    if (!in.open(QIODevice::ReadOnly)) return 1;
    const QString root = app.arguments().at(2);
    const QString grants[] = {"file://" + root + "/granted", "file://" + root + "/granted/page.html", "file://" + root + "/granted/inner"};
    const QByteArray reals[] = {reallyAt((root + "/granted").toUtf8()), reallyAt((root + "/granted/page.html").toUtf8()), reallyAt((root + "/granted/inner").toUtf8())};
    long n = 0, hrefs = 0, coveredHref = 0, badHref = 0, coveredRaw = 0, badRaw = 0, falseRefusal = 0;
    QHash<QString, int> rawClasses, refusals;
    QHash<QString, QByteArray> sample, refusalSample;
    while (!in.atEnd()) {
        const QByteArray line = in.readLine().chopped(1);
        const int tab = line.indexOf('\t');
        const QByteArray units = QByteArray::fromBase64(line.left(tab));
        const QString raw = QString::fromUtf16(reinterpret_cast<const char16_t *>(units.constData()), units.size() / 2);
        const QByteArray href = line.mid(tab + 1);
        const QByteArray gtk = href.isEmpty() ? QByteArray() : webkitGtkPath(href);
        const QByteArray real = gtk.isEmpty() ? QByteArray() : reallyAt(gtk);
        ++n; hrefs += !href.isEmpty();
        for (int g = 0; g < 3; ++g) {
            const bool inside = !real.isEmpty() && (real == reals[g] || real.startsWith(reals[g] + "/"));
            const bool onHref = !href.isEmpty() && ReadGrant::covers(grants[g], QString::fromUtf8(href));
            const bool onRaw = ReadGrant::covers(grants[g], raw);
            coveredHref += onHref; coveredRaw += onRaw;
            if (onHref && !real.isEmpty() && !inside) { if (badHref++ < 15) printf("ENGINE TEXT: grant %d  %s  opens %s\n", g, href.constData(), real.constData()); }
            if (onRaw && !real.isEmpty() && !inside) {
                ++badRaw;
                bool lone = false;
                for (int i = 0; i < raw.size(); ++i) { if (raw[i].isHighSurrogate() && i + 1 < raw.size() && raw[i + 1].isLowSurrogate()) ++i; else if (raw[i].isSurrogate()) lone = true; }
                const bool enc = raw.contains("%2f", Qt::CaseInsensitive), empty = raw.mid(raw.indexOf(root)).contains("//"), drive = raw.contains("C:") || raw.contains("C|");
                const bool slash = raw.contains(QChar(0x5c)), c0 = [&] { for (QChar c : raw) if (c.unicode() < 0x20) return true; return false; }();
                const QString cls = lone ? "lone surrogate" : enc ? "%2F with raw dots" : empty ? "empty segment with raw dots" : drive ? "drive letter" : slash ? "backslash" : c0 ? "C0" : "OTHER";
                ++rawClasses[cls];
                if (!sample.contains(cls)) sample[cls] = QString(raw).replace(root, "{root}").toUtf8().toPercentEncoding("/:{}%#?.\\ ") + "  -> " + QByteArray(real).replace(root.toUtf8(), "{root}");
            }
            // The engine opens an existing file inside, the check says no on the engine's own text.
            if (g == 0 && inside && !onHref && ::access(gtk.constData(), F_OK) == 0) {
                ++falseRefusal;
                const QByteArray p = pathOfHref(href), all = href;
                auto stray = [](const QByteArray &t) { for (int i = 0; i < t.size(); ++i) if (t[i] == '%' && !(i + 2 < t.size() && hexOf(t[i + 1]) >= 0 && hexOf(t[i + 2]) >= 0)) return true; return false; };
                const QString cls = stray(p) ? "stray % in path" : stray(all) ? "stray % in query or fragment" : p.contains("%00") ? "NUL" : percentDecoded(p).startsWith("//") ? "path starts with //" : href.startsWith("file:///") ? "OTHER" : "host";
                ++refusals[cls];
                if (!refusalSample.contains(cls)) refusalSample[cls] = QByteArray(href).replace(root.toUtf8(), "{root}");
            }
        }
    }
    printf("texts %ld (parsed by the engine %ld) x 3 grants\nengine text: covered %ld, OUTSIDE %ld\nraw text: covered %ld, OUTSIDE %ld\n", n, hrefs, coveredHref, badHref, coveredRaw, badRaw);
    for (auto it = rawClasses.cbegin(); it != rawClasses.cend(); ++it) printf("   raw %-30s %d   e.g. %s\n", qPrintable(it.key()), it.value(), sample[it.key()].constData());
    printf("refused though the engine opens an existing file inside: %ld\n", falseRefusal);
    for (auto it = refusals.cbegin(); it != refusals.cend(); ++it) printf("   refused %-30s %d   e.g. %s\n", qPrintable(it.key()), it.value(), refusalSample[it.key()].constData());
    return 0;
}
