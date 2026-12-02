#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QString>

class ReleaseCache {
public:
    explicit ReleaseCache(QString path);
    bool save(const QJsonArray &releases, const QDateTime &fetchedAt, QString *error) const;
    bool load(QJsonArray *releases, QDateTime *fetchedAt, QString *error) const;
private:
    QString path_;
};
