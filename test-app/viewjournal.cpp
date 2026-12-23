#include "viewjournal.h"

#include "MobileWebView/mobilewebviewbackend.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaMethod>
#include <QMetaProperty>

namespace {

constexpr int kLongestLine = 400;

QString textOf(const QVariant &value)
{
    if (const auto *download = value.value<MobileWebViewDownload *>())
        return download->url().toString();
    const QByteArray json = QJsonDocument(QJsonArray{QJsonValue::fromVariant(value)}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json).chopped(1).mid(1);
}

// Listens to all signals of a view, the way QSignalSpy does to one: slots with
// the numbers of the signals, answered in qt_metacall().
class Listener : public QObject
{
public:
    Listener(QObject *view, const QString &name, ViewJournal *journal)
        : QObject(view)
        , m_name(name)
        , m_journal(journal)
    {
        const QMetaObject &type = MobileWebViewBackend::staticMetaObject;
        for (int i = type.methodOffset(); i < type.methodCount(); ++i) {
            if (type.method(i).methodType() == QMetaMethod::Signal)
                QMetaObject::connect(view, i, this, QObject::staticMetaObject.methodCount() + i, Qt::DirectConnection);
        }
    }

    int qt_metacall(QMetaObject::Call call, int id, void **arguments) override
    {
        id = QObject::qt_metacall(call, id, arguments);
        if (id < 0 || call != QMetaObject::InvokeMetaMethod)
            return id;
        m_journal->add(m_name + QLatin1Char(' ') + describe(id, arguments));
        return -1;
    }

private:
    QString describe(int signal, void **arguments) const
    {
        const QMetaObject &type = MobileWebViewBackend::staticMetaObject;
        for (int i = type.propertyOffset(); i < type.propertyCount(); ++i) {
            const QMetaProperty property = type.property(i);
            if (property.notifySignalIndex() == signal)
                return QLatin1String(property.name()) + QLatin1String(" = ") + textOf(property.read(parent()));
        }
        const QMetaMethod method = type.method(signal);
        QStringList values;
        for (int i = 0; i < method.parameterCount(); ++i) {
            const QMetaType parameter = method.parameterMetaType(i);
            values.append(textOf(parameter == QMetaType::fromType<QVariant>()
                                     ? *static_cast<const QVariant *>(arguments[i + 1])
                                     : QVariant(parameter, arguments[i + 1])));
        }
        return QString::fromLatin1(method.name()) + QLatin1Char('(') + values.join(QLatin1String(", ")) + QLatin1Char(')');
    }

    const QString m_name;
    ViewJournal *const m_journal;
};

} // namespace

ViewJournal::ViewJournal(QObject *parent)
    : QObject(parent)
{
    m_clock.start();
}

void ViewJournal::watch(QObject *view, const QString &name)
{
    if (qobject_cast<MobileWebViewBackend *>(view))
        new Listener(view, name, this);
}

void ViewJournal::add(const QString &line)
{
    m_lines.append(QString::number(m_clock.elapsed()) + QLatin1Char(' ') + line.left(kLongestLine));
    qInfo("%s", qPrintable(m_lines.constLast()));
}
