#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

/// Files on the disk for the Local files screen, copies of resources.
class SampleFiles : public QObject
{
    Q_OBJECT

public:
    explicit SampleFiles(QObject *parent = nullptr);

    Q_INVOKABLE QUrl url(const QString &name) const;

private:
    const QString m_directory;
};
