#include "dataconfig.h"
#include "installstore.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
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
bool validTheme(const QString &theme) { return theme == "meadow" || theme == "dusk" || theme == "night"; }
bool validRoot(const QString &root) { return !root.isEmpty() && QDir::isAbsolutePath(root) && root.size() <= 16000; }
}
DataConfig::DataConfig(QString path) : path_(std::move(path)) {}
bool DataConfig::load(const QString &fallback, QString *dataRoot, QString *error, QString *theme) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!dataRoot || !validRoot(fallback)) return fail(QStringLiteral("Недоступен стандартный каталог данных"));
    QFileInfo info(path_);
    if (invalidLink(path_)) return fail(QStringLiteral("Конфигурация является ссылкой"));
    if (!info.exists()) { *dataRoot = QDir::cleanPath(fallback); if (theme) *theme = QStringLiteral("meadow"); if (error) error->clear(); return true; }
    QFile f(path_); if (!safeExistingDataPath(path_) || !info.isFile() || !f.open(QIODevice::ReadOnly) || f.size() > 65536) return fail(QStringLiteral("Конфигурация недоступна"));
    QJsonParseError pe; auto doc = QJsonDocument::fromJson(f.readAll(), &pe); auto o = doc.object();
    const auto root = o.value("data_root").toString();
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || o.value("version").toInt(-1) != 1 || !o.value("data_root").isString() || !validRoot(root))
        return fail(QStringLiteral("Конфигурация повреждена или её версия не поддерживается. Она не будет перезаписана; восстановите файл или сохраните его копию и удалите вручную."));
    const auto value = o.value("theme");
    if (!value.isUndefined() && (!value.isString() || !validTheme(value.toString())))
        return fail(QStringLiteral("Неизвестная тема в конфигурации. Файл не будет перезаписан."));
    *dataRoot = QDir::cleanPath(root); if (theme) *theme = value.isUndefined() ? QStringLiteral("meadow") : value.toString();
    if (error) error->clear();
    return true;
}
bool DataConfig::save(const QString &root, QString *error) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!validRoot(root)) return fail(QStringLiteral("Недопустимый каталог данных"));
    QString previous, theme;
    if (!load(root, &previous, error, &theme)) return false; // never overwrite newly corrupted config
    if (!ensureDataDirectory(root)) return fail(QStringLiteral("Недопустимый каталог данных"));
    QTemporaryFile test(QDir(root).filePath(".write-test-XXXXXX"));
    if (!test.open()) return fail(QStringLiteral("Нет доступа к записи в каталог данных"));
    test.close(); test.remove();
    return write(root, theme, error);
}
bool DataConfig::saveTheme(const QString &fallback, const QString &theme, QString *error) const {
    if (!validTheme(theme)) { if (error) *error = QStringLiteral("Неизвестная тема"); return false; }
    QString root;
    if (!load(fallback, &root, error)) return false;
    return write(root, theme, error);
}
bool DataConfig::write(const QString &root, const QString &theme, QString *error) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!ensureDataDirectory(QFileInfo(path_).absolutePath()) || invalidLink(path_)) return fail(QStringLiteral("Небезопасный путь конфигурации"));
    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"data_root", QDir::cleanPath(root)}, {"theme", theme}}).toJson(QJsonDocument::Compact);
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) return fail(QStringLiteral("Не удалось сохранить конфигурацию"));
    if (error) error->clear();
    return true;
}
