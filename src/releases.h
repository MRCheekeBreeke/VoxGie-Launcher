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
    QString body;
    bool bodyTruncated = false;
    QDateTime published;
    bool prerelease = false;
    QVector<Asset> assets;
};
// Untrusted API/cache input is accepted only as a whole; incomplete results
// must never be saved as a successful fetch.
bool parseReleases(const QJsonArray &input, QVector<Release> *output, QString *error);

// Retired releases remain in the cache but are not offered in the UI.
bool isVisibleGameRelease(const QString &tag);

// Only versions whose explicit world/settings and world lock have been checked.
bool isSupportedGameTag(const QString &tag);
// These older builds have no world catalog and need their existing direct world path.
bool usesLegacySingleWorld(const QString &tag);
