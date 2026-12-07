#include "dataconfig.h"
#include "installstore.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QRegularExpression>
#include <QTemporaryFile>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace {
bool invalidLink(const QString &path) {
#ifdef Q_OS_WIN
    auto a = GetFileAttributesW(reinterpret_cast<LPCWSTR>(path.utf16()));
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return QFileInfo(path).isSymLink();
#endif
}
bool validTheme(const QString &theme) { return theme == "meadow" || theme == "dusk" || theme == "night" || theme == "winter" || theme == "cave" || theme == "coast" || theme == "forest" || theme == "desert"; }
bool validNotes(const QString &version) {
    static const QRegularExpression re(QStringLiteral("^(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})$"));
    return version.isEmpty() || re.match(version).hasMatch();
}
bool validRoot(const QString &root) { return !root.isEmpty() && QDir::isAbsolutePath(root) && root.size() <= 16000; }
}
DataConfig::DataConfig(QString path) : path_(std::move(path)) {}
bool DataConfig::load(const QString &fallback, QString *dataRoot, QString *error, QString *theme, QString *seenNotes, bool *darkTheme, bool *showChangelog, QStringList *hiddenPrompts) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!dataRoot || !validRoot(fallback)) return fail(QStringLiteral("Недоступен стандартный каталог данных"));
    QFileInfo info(path_);
    if (invalidLink(path_)) return fail(QStringLiteral("Конфигурация является ссылкой"));
    if (!info.exists()) { *dataRoot = QDir::cleanPath(fallback); if (theme) *theme = QStringLiteral("meadow"); if (seenNotes) seenNotes->clear(); if (darkTheme) *darkTheme = true; if (showChangelog) *showChangelog = true; if (hiddenPrompts) hiddenPrompts->clear(); if (error) error->clear(); return true; }
    QFile f(path_); if (!safeExistingDataPath(path_) || !info.isFile() || !f.open(QIODevice::ReadOnly) || f.size() > 65536) return fail(QStringLiteral("Конфигурация недоступна"));
    QJsonParseError pe; auto doc = QJsonDocument::fromJson(f.readAll(), &pe); auto o = doc.object();
    const auto root = o.value("data_root").toString();
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || o.value("version").toInt(-1) != 1 || !o.value("data_root").isString() || !validRoot(root))
        return fail(QStringLiteral("Конфигурация повреждена или её версия не поддерживается. Она не будет перезаписана; восстановите файл или сохраните его копию и удалите вручную."));
    const auto value = o.value("theme");
    if (!value.isUndefined() && (!value.isString() || !validTheme(value.toString())))
        return fail(QStringLiteral("Неизвестная тема в конфигурации. Файл не будет перезаписан."));
    const auto notes = o.value("seen_notes");
    if (!notes.isUndefined() && (!notes.isString() || !validNotes(notes.toString())))
        return fail(QStringLiteral("Некорректная версия заметок в конфигурации. Файл не будет перезаписан."));
    const auto dark = o.value("dark_theme"), changelog = o.value("show_changelog");
    if ((!dark.isUndefined() && !dark.isBool()) || (!changelog.isUndefined() && !changelog.isBool()))
        return fail(QStringLiteral("Некорректные настройки оформления. Файл не будет перезаписан."));
    const auto hidden = o.value("hidden_prompts"); QStringList prompts;
    if (!hidden.isUndefined()) {
        if (!hidden.isArray() || hidden.toArray().size() > 256) return fail(QStringLiteral("Некорректные настройки предупреждений. Файл не будет перезаписан."));
        static const QRegularExpression keyRe(QStringLiteral("^[a-z0-9_.-]{1,100}$"));
        for (const auto &v : hidden.toArray()) {
            if (!v.isString() || !keyRe.match(v.toString()).hasMatch() || prompts.contains(v.toString())) return fail(QStringLiteral("Некорректные настройки предупреждений. Файл не будет перезаписан."));
            prompts.append(v.toString());
        }
    }
    if (hiddenPrompts) *hiddenPrompts = prompts;
    if (darkTheme) *darkTheme = dark.isUndefined() ? true : dark.toBool();
    if (showChangelog) *showChangelog = changelog.isUndefined() ? true : changelog.toBool();
    if (seenNotes) *seenNotes = notes.toString();
    *dataRoot = QDir::cleanPath(root); if (theme) *theme = value.isUndefined() ? QStringLiteral("meadow") : value.toString();
    if (error) error->clear();
    return true;
}
bool DataConfig::save(const QString &root, QString *error) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!validRoot(root)) return fail(QStringLiteral("Недопустимый каталог данных"));
    QString previous, theme, seenNotes; QStringList hidden; bool dark = true, show = true;
    if (!load(root, &previous, error, &theme, &seenNotes, &dark, &show, &hidden)) return false; // never overwrite newly corrupted config
    if (!ensureDataDirectory(root)) return fail(QStringLiteral("Недопустимый каталог данных"));
    QTemporaryFile test(QDir(root).filePath(".write-test-XXXXXX"));
    if (!test.open()) return fail(QStringLiteral("Нет доступа к записи в каталог данных"));
    test.close(); test.remove();
    return write(root, theme, seenNotes, dark, show, hidden, error);
}
bool DataConfig::saveAppearance(const QString &fallback, bool dark, bool show, QString *error) const {
    QString root, theme, seenNotes; QStringList hidden;
    if (!load(fallback, &root, error, &theme, &seenNotes, nullptr, nullptr, &hidden)) return false;
    return write(root, theme, seenNotes, dark, show, hidden, error);
}
bool DataConfig::saveTheme(const QString &fallback, const QString &theme, QString *error) const {
    if (!validTheme(theme)) { if (error) *error = QStringLiteral("Неизвестная тема"); return false; }
    QString root, seenNotes; QStringList hidden; bool dark = true, show = true;
    if (!load(fallback, &root, error, nullptr, &seenNotes, &dark, &show, &hidden)) return false;
    return write(root, theme, seenNotes, dark, show, hidden, error);
}
bool DataConfig::saveSeenNotes(const QString &fallback, const QString &version, QString *error) const {
    if (version.isEmpty() || !validNotes(version)) { if (error) *error = QStringLiteral("Некорректная версия заметок"); return false; }
    QString root, theme; QStringList hidden; bool dark = true, show = true;
    if (!load(fallback, &root, error, &theme, nullptr, &dark, &show, &hidden)) return false;
    return write(root, theme, version, dark, show, hidden, error);
}
bool DataConfig::saveHiddenPrompts(const QString &fallback, const QStringList &hidden, QString *error) const {
    static const QRegularExpression re(QStringLiteral("^[a-z0-9_.-]{1,100}$"));
    if (hidden.size() > 256) { if (error) *error = QStringLiteral("Слишком много скрытых предупреждений"); return false; }
    QStringList seen;
    for (const auto &key : hidden) { if (!re.match(key).hasMatch() || seen.contains(key)) { if (error) *error = QStringLiteral("Некорректный ключ предупреждения"); return false; } seen.append(key); }
    QString root, theme, notes; bool dark, show;
    if (!load(fallback, &root, error, &theme, &notes, &dark, &show)) return false;
    return write(root, theme, notes, dark, show, hidden, error);
}
bool DataConfig::write(const QString &root, const QString &theme, const QString &seenNotes, bool dark, bool show, const QStringList &hidden, QString *error) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!ensureDataDirectory(QFileInfo(path_).absolutePath()) || invalidLink(path_)) return fail(QStringLiteral("Небезопасный путь конфигурации"));
    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"data_root", QDir::cleanPath(root)}, {"theme", theme}, {"seen_notes", seenNotes}, {"dark_theme", dark}, {"show_changelog", show}, {"hidden_prompts", QJsonArray::fromStringList(hidden)}}).toJson(QJsonDocument::Compact);
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) return fail(QStringLiteral("Не удалось сохранить конфигурацию"));
    if (error) error->clear();
    return true;
}
