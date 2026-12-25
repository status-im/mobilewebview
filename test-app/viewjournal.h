#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>

/// What the Web Views have signalled since the start, a line for each signal
/// with its time in milliseconds. The lines go to the log as well.
class ViewJournal : public QObject
{
    Q_OBJECT

public:
    explicit ViewJournal(QObject *parent = nullptr);

    /// Writes down every signal of this view from now on, under this name.
    Q_INVOKABLE void watch(QObject *view, const QString &name);

    void add(const QString &line);
    QStringList lines() const { return m_lines; }

private:
    QElapsedTimer m_clock;
    QStringList m_lines;
};
