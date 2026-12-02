#include "cache.h"
#include "releases.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

ReleaseCache::ReleaseCache(QString path) : path_(std::move(path)) {}
bool ReleaseCache::save(const QJsonArray &releases, const QDateTime &fetchedAt, QString *error) const {
    QVector<Release> validated;
    if (!fetchedAt.isValid() || !parseReleases(releases, &validated, error)) return false;
    if (!QDir().mkpath(QFileInfo(path_).absolutePath())) { if (error) *error = QStringLiteral("Не удалось создать каталог кэша"); return false; }
    QJsonObject root{{"version", 1}, {"fetched_at", fetchedAt.toUTC().toString(Qt::ISODate)}, {"releases", releases}};
    auto bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (bytes.size() > 20 * 1024 * 1024) { if (error) *error = QStringLiteral("Кэш слишком велик"); return false; }
    QSaveFile f(path_);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (error) *error = QStringLiteral("Не удалось сохранить кэш: ") + f.errorString();
        return false;
    }
    return true;
}
bool ReleaseCache::load(QJsonArray *releases, QDateTime *fetchedAt, QString *error) const {
    if (!releases || !fetchedAt) return false;
    QFile f(path_);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 20 * 1024 * 1024) { if (error) *error = QStringLiteral("Кэш недоступен или слишком велик"); return false; }
    QJsonParseError parseError;
    auto doc = QJsonDocument::fromJson(f.readAll(), &parseError);
    auto o = doc.object();
    if (parseError.error != QJsonParseError::NoError || !doc.isObject() || o.value("version").toInt(-1) != 1 ||
        !o.value("fetched_at").isString() || !o.value("releases").isArray()) {
        if (error) *error = QStringLiteral("Повреждённый или неподдерживаемый кэш");
        return false;
    }
    auto date = QDateTime::fromString(o.value("fetched_at").toString(), Qt::ISODate);
    QVector<Release> validated;
    auto list = o.value("releases").toArray();
    if (!date.isValid() || date.timeSpec() == Qt::LocalTime || !parseReleases(list, &validated, error)) {
        if (error && error->isEmpty()) *error = QStringLiteral("Некорректное время кэша");
        return false;
    }
    *releases = list; *fetchedAt = date.toUTC(); return true;
}
