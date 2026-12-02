#include "updatecheck.h"
#include <QRegularExpression>
#include <QVersionNumber>
namespace {
QVersionNumber parseVersion(const QString &tag) {
    static const QRegularExpression re(QStringLiteral("^v?(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})$"));
    const auto m = re.match(tag);
    if (!m.hasMatch()) return {};
    return QVersionNumber(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt());
}
}
bool latestStableLauncherUpdate(const QVector<Release> &releases, const QString &current, Release *update, QString *error) {
    const auto installed = parseVersion(current);
    if (installed.isNull() || !update) { if (error) *error = QStringLiteral("Некорректная версия лаунчера"); return false; }
    auto newest = installed; bool found = false;
    for (const auto &r : releases) {
        const auto candidate = parseVersion(r.tag);
        if (!r.prerelease && !candidate.isNull() && QVersionNumber::compare(candidate, newest) > 0) {
            newest = candidate; *update = r; found = true;
        }
    }
    if (error) error->clear();
    return found;
}
