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
