#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>

class QTcpServer;
class QTcpSocket;

/// The web site the screens open. It runs inside the test-app, so nothing here
/// needs the internet, and has two names, which an engine takes for two sites.
/// Its pages lie in web/site. Made on request:
///
///   /page/<title>       a page that shows how often the server has sent it
///   /cached/<title>     the same with /kept.png, which the engine may keep for an hour
///   /colour/<rrggbb>    nothing but this colour
///   /headers            the headers of the request
///   /login              sets a cookie that scripts do not see
///   /redirect/<path>    leads to /<path>
///   /never              no answer at all
///   /large-<n>.bin      n MiB, sent slowly, from any byte on
///   /save/<file>        the file as an attachment
class TestSite : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString url READ url CONSTANT)
    Q_PROPERTY(QString otherUrl READ otherUrl CONSTANT)
    /// A site that is down hangs up on every request.
    Q_PROPERTY(bool down MEMBER m_down)

public:
    explicit TestSite(QObject *parent = nullptr);

    QString url() const;
    QString otherUrl() const;

    /// Every request since the start, oldest first: its path and headers.
    QJsonArray requests() const { return m_requests; }

    /// Whether large files take their time.
    void setSlow(bool slow) { m_slow = slow; }

    /// How many large files are on their way.
    int transfers() const { return m_transfers; }

private:
    struct Answer;

    void serve(QTcpSocket *socket);
    Answer answerTo(const QString &path, const QJsonObject &headers);
    void send(QTcpSocket *socket, const Answer &answer, const QString &range);

    QTcpServer *m_server = nullptr;
    QJsonArray m_requests;
    int m_transfers = 0;
    bool m_slow = true;
    bool m_down = false;
};
