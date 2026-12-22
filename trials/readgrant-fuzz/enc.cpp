// Writes each raw text the way loadFileUrl() hands it over.
#include <QCoreApplication>
#include <QFile>
#include <QUrl>
#include <cstdio>
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QFile in(app.arguments().at(1));
    if (!in.open(QIODevice::ReadOnly)) return 1;
    while (!in.atEnd()) {
        const QByteArray line = in.readLine();
        const QByteArray units = QByteArray::fromBase64(line.left(line.indexOf('\t')));
        const QUrl url(QString::fromUtf16(reinterpret_cast<const char16_t *>(units.constData()), units.size() / 2));
        if (!url.isValid() || !url.isLocalFile()) continue;
        const QByteArray text = url.toString(QUrl::FullyEncoded).toUtf8();
        if (text.contains('\n')) { fprintf(stderr, "raw line break: %s\n", text.constData()); continue; }
        printf("%s\n", text.constData());
    }
}
