#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QString>
#include <QUrl>
#include <QVector>

struct Asset {
    QString name;
    QUrl url;
    qint64 size = 0;
    QString digest;
};
struct Release {
    QString tag;
    QString name;
    QDateTime published;
    bool prerelease = false;
    QVector<Asset> assets;
};
// Untrusted API/cache input is accepted only as a whole; incomplete results
// must never be saved as a successful fetch.
bool parseReleases(const QJsonArray &input, QVector<Release> *output, QString *error);
