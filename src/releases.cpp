#include "releases.h"
#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace {
bool textOk(const QString &s, int maximum) {
    if (s.isEmpty() || s.size() > maximum) return false;
    for (const QChar c : s) if (c.unicode() < 0x20 || c.unicode() == 0x7f) return false;
    return true;
}
bool fail(QString *error, const QString &message) { if (error) *error = message; return false; }
}
bool parseReleases(const QJsonArray &input, QVector<Release> *output, QString *error) {
    if (!output) return fail(error, QStringLiteral("Нет приёмника данных"));
    QVector<Release> result;
    QSet<QString> tags;
    if (input.size() > 5000) return fail(error, QStringLiteral("Слишком много релизов"));
    for (const auto &v : input) {
        if (!v.isObject()) return fail(error, QStringLiteral("Релиз не является объектом"));
        const auto o = v.toObject();
        if (!o.value("tag_name").isString() || !o.value("prerelease").isBool() ||
            !o.value("published_at").isString() || !o.value("assets").isArray())
            return fail(error, QStringLiteral("Неполные данные релиза"));
        Release r;
        r.tag = o.value("tag_name").toString();
        if (!textOk(r.tag, 200) || tags.contains(r.tag))
            return fail(error, QStringLiteral("Некорректный или повторный тег"));
        tags.insert(r.tag);
        if (!o.value("name").isNull() && !o.value("name").isUndefined() && !o.value("name").isString())
            return fail(error, QStringLiteral("Некорректное имя релиза"));
        r.name = o.value("name").toString();
        if (r.name.isEmpty()) r.name = r.tag;
        if (!textOk(r.name, 300)) return fail(error, QStringLiteral("Некорректное имя релиза"));
        const auto body = o.value("body");
        if (!body.isUndefined() && !body.isNull() && !body.isString())
            return fail(error, QStringLiteral("Некорректное описание релиза"));
        // Descriptions are untrusted, and must not make the UI allocate indefinitely.
        constexpr qsizetype maxBody = 128 * 1024;
        r.body = body.toString();
        r.bodyTruncated = r.body.size() > maxBody;
        if (r.bodyTruncated) r.body.truncate(maxBody);
        r.published = QDateTime::fromString(o.value("published_at").toString(), Qt::ISODate);
        if (!r.published.isValid() || r.published.timeSpec() == Qt::LocalTime)
            return fail(error, QStringLiteral("Некорректная дата релиза"));
        r.published = r.published.toUTC();
        r.prerelease = o.value("prerelease").toBool();
        const auto assets = o.value("assets").toArray();
        if (assets.size() > 1000) return fail(error, QStringLiteral("Слишком много файлов релиза"));
        for (const auto &av : assets) {
            if (!av.isObject()) return fail(error, QStringLiteral("Некорректный файл релиза"));
            auto a = av.toObject();
            if (!a.value("name").isString() || !a.value("browser_download_url").isString() || !a.value("size").isDouble())
                return fail(error, QStringLiteral("Неполные данные файла релиза"));
            Asset asset;
            asset.name = a.value("name").toString();
            double size = a.value("size").toDouble(-1);
            asset.url = QUrl(a.value("browser_download_url").toString(), QUrl::StrictMode);
            if (!textOk(asset.name, 255) || size < 0 || size > 1e12 || std::floor(size) != size ||
                !asset.url.isValid() || asset.url.scheme() != "https" || asset.url.host().isEmpty() ||
                !asset.url.userInfo().isEmpty())
                return fail(error, QStringLiteral("Некорректные данные файла релиза"));
            if (!a.value("digest").isUndefined() && !a.value("digest").isNull() && !a.value("digest").isString())
                return fail(error, QStringLiteral("Некорректная контрольная сумма"));
            asset.digest = a.value("digest").toString();
            asset.size = static_cast<qint64>(size);
            r.assets.push_back(asset);
        }
        result.push_back(r);
    }
    std::sort(result.begin(), result.end(), [](const Release &a, const Release &b) {
        return a.published != b.published ? a.published > b.published : a.tag < b.tag;
    });
    *output = std::move(result);
    if (error) error->clear();
    return true;
}

bool isVisibleGameRelease(const QString &tag) { return tag != QStringLiteral("0.0.1"); }

bool usesLegacySingleWorld(const QString &tag) {
    return tag == "0.0.2" || tag == "0.0.3" || tag == "0.0.3a" || tag == "0.0.4" || tag == "0.0.4a" || tag == "0.0.5" || tag == "0.0.6";
}
bool isSupportedGameTag(const QString &tag) { return usesLegacySingleWorld(tag) || tag == "0.0.7"; }
