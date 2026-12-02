#include "assetselection.h"
#include <QRegularExpression>

bool selectWindowsAsset(const Release &r, Asset *out, QString *error) {
    auto fail = [error](const QString &why) { if (error) *error = why; return false; };
    if (!out) return fail(QStringLiteral("Нет приёмника файла"));
    static const QRegularExpression tagPattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    if (!tagPattern.match(r.tag).hasMatch() || r.tag.contains(".."))
        return fail(QStringLiteral("Небезопасный тег версии"));
    const QString name = QStringLiteral("VoxGie-%1-windows-x64.zip").arg(r.tag);
    const Asset *match = nullptr;
    int candidates = 0;
    for (const auto &a : r.assets) {
        if (a.name.endsWith(QStringLiteral("-windows-x64.zip"), Qt::CaseInsensitive)) {
            ++candidates;
            if (a.name == name) match = &a;
        }
    }
    if (candidates != 1 || !match) return fail(QStringLiteral("Не найден единственный подходящий Windows x64 ZIP"));
    const auto &url = match->url;
    const QString expected = QStringLiteral("/MRCheekeBreeke/VoxGie/releases/download/%1/%2").arg(r.tag, name);
    if (!url.isValid() || url.scheme() != "https" || url.host().compare("github.com", Qt::CaseInsensitive) != 0 ||
        url.port() != -1 || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() || url.path() != expected)
        return fail(QStringLiteral("Недопустимый адрес файла релиза"));
    if (match->size <= 0 || match->size > 512LL * 1024 * 1024)
        return fail(QStringLiteral("Размер файла релиза вне допустимых границ"));
    static const QRegularExpression sha(QStringLiteral("^sha256:[0-9a-fA-F]{64}$"));
    if (!match->digest.isEmpty() && !sha.match(match->digest).hasMatch())
        return fail(QStringLiteral("Неподдерживаемая или некорректная контрольная сумма GitHub"));
    *out = *match;
    if (error) error->clear();
    return true;
}

bool selectLauncherAsset(const Release &r, const QString &repository, Asset *out, QString *error) {
    auto fail = [error](const QString &why) { if (error) *error = why; return false; };
    static const QRegularExpression repo(QStringLiteral("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$"));
    static const QRegularExpression tag(QStringLiteral("^v?(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})$"));
    static const QRegularExpression sha(QStringLiteral("^sha256:[0-9a-fA-F]{64}$"));
    if (!out || !repo.match(repository).hasMatch() || !tag.match(r.tag).hasMatch() || r.prerelease)
        return fail(QStringLiteral("Недопустимый релиз лаунчера"));
    const auto name = QStringLiteral("VoxGie-Launcher-%1-windows-x64.zip").arg(r.tag.startsWith('v') ? r.tag.mid(1) : r.tag);
    const Asset *found = nullptr; int count = 0;
    for (const auto &a : r.assets) if (a.name.endsWith("-windows-x64.zip", Qt::CaseInsensitive)) {
        ++count; if (a.name == name) found = &a;
    }
    if (count != 1 || !found) return fail(QStringLiteral("Не найден единственный ZIP обновления лаунчера"));
    const auto url = found->url;
    const auto path = QStringLiteral("/%1/releases/download/%2/%3").arg(repository, r.tag, name);
    if (!url.isValid() || url.scheme() != "https" || url.host().compare("github.com", Qt::CaseInsensitive) != 0 ||
        url.port() != -1 || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() || url.path() != path ||
        found->size <= 0 || found->size > 512LL * 1024 * 1024 || !sha.match(found->digest).hasMatch())
        return fail(QStringLiteral("Некорректный URL, размер или SHA-256 обновления лаунчера"));
    *out = *found; if (error) error->clear(); return true;
}
