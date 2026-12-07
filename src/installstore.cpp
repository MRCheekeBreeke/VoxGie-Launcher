#include "installstore.h"
#include "assetselection.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace {
QString idFor(const QString &tag) { return QString::fromLatin1(QCryptographicHash::hash(tag.toUtf8(), QCryptographicHash::Sha256).toHex()); }
bool badLink(const QString &p) {
#ifdef Q_OS_WIN
    auto a = GetFileAttributesW(reinterpret_cast<LPCWSTR>(p.utf16()));
    return a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    QFileInfo f(p); return !f.exists() || f.isSymLink();
#endif
}
bool noLinks(QString p) {
    p = QDir::cleanPath(QFileInfo(p).absoluteFilePath());
    while (true) {
        if (badLink(p)) return false;
        auto parent = QFileInfo(p).absolutePath();
        if (parent == p) return true;
        p = parent;
    }
}
bool validTag(const QString &tag) {
    static QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    return re.match(tag).hasMatch() && !tag.contains("..");
}
bool hashFile(const QString &path, qint64 limit, QByteArray *hash, qint64 *size, const std::atomic_bool *cancel = nullptr) {
    if (!noLinks(path)) return false;
    QFile f(path); if (!f.open(QIODevice::ReadOnly) || f.size() < 0 || f.size() > limit) return false;
    QCryptographicHash h(QCryptographicHash::Sha256); qint64 n = 0;
    while (!f.atEnd()) {
        if (cancel && cancel->load()) return false;
        auto data = f.read(128 * 1024); if (data.isEmpty() && f.error() != QFile::NoError) return false;
        n += data.size(); if (n > limit) return false;
        h.addData(data);
    }
    *hash = h.result(); *size = n; return true;
}
bool windowsExe(const QString &path) {
    QFile f(path); if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray hdr = f.read(64);
    if (hdr.size() != 64 || hdr[0] != 'M' || hdr[1] != 'Z') return false;
    auto b = reinterpret_cast<const unsigned char *>(hdr.constData());
    quint32 offset = quint32(b[60]) | quint32(b[61]) << 8 | quint32(b[62]) << 16 | quint32(b[63]) << 24;
    if (offset < 64 || offset > 16 * 1024 * 1024 || !f.seek(offset)) return false;
    auto pe = f.read(6);
    return pe.size() == 6 && pe[0] == 'P' && pe[1] == 'E' && pe[2] == 0 && pe[3] == 0 &&
           quint8(pe[4]) == 0x64 && quint8(pe[5]) == 0x86;
}
bool safeRelative(const QString &path) {
    if (path.isEmpty() || path.startsWith('/') || path.contains('\\') || path.contains(':') || path.size() > 800) return false;
    for (const auto &part : path.split('/')) if (part.isEmpty() || part == "." || part == ".." || part.endsWith('.') || part.endsWith(' ')) return false;
    return true;
}
bool safeMkpath(QString path) {
    path = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QStringList missing;
    while (!QFileInfo::exists(path)) {
        if (QFileInfo(path).isSymLink()) return false;
        auto info = QFileInfo(path); const auto parent = info.absolutePath();
        if (parent == path) return false;
        missing.prepend(info.fileName()); path = parent;
    }
    if (!QFileInfo(path).isDir() || !noLinks(path)) return false;
    for (const auto &part : missing) {
        const auto child = QDir(path).filePath(part);
        if (!QDir(path).mkdir(part) && !QFileInfo(child).isDir()) return false;
        path = child;
        if (!noLinks(path)) return false;
    }
    return true;
}
bool prepareRoot(const QString &root, const QString &versions) {
    if (!safeMkpath(versions) || !safeMkpath(root)) return false;
    for (const auto &dir : {"staging", "backup", "locks", "temporary", "trash"}) {
        auto path = QDir(root).filePath(QString::fromLatin1(dir));
        if (!safeMkpath(path)) return false;
    }
    return true;
}
// Replacing/removing a version must not erase files the game may have created,
// especially when an unverified release ignores the requested world directory.
bool onlyManagedFiles(const QString &dir, const QString &tag, QString *error) {
    auto fail = [error](const QString &why) { if (error) *error = why; return false; };
    if (!noLinks(dir)) return fail(QStringLiteral("Каталог версии недоступен или содержит ссылку"));
    const auto manifestPath = QDir(dir).filePath(".launcher-manifest.json");
    QFile file(manifestPath);
    if (!noLinks(manifestPath) || !file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
        return fail(QStringLiteral("Манифест недоступен; удаление или переустановка отменены"));
    QJsonParseError pe; const auto doc = QJsonDocument::fromJson(file.readAll(), &pe); const auto root = doc.object();
    const auto entries = root.value("files").toArray();
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || root.value("version").toInt(-1) != 1 ||
        root.value("tag").toString() != tag || !root.value("files").isArray() || entries.isEmpty() || entries.size() > 10000)
        return fail(QStringLiteral("Повреждён манифест; удаление или переустановка отменены"));
    QSet<QString> files, directories;
    for (const auto &entry : entries) {
        if (!entry.isObject() || !entry.toObject().value("path").isString()) return fail(QStringLiteral("Повреждён манифест"));
        const auto name = entry.toObject().value("path").toString();
        const auto key = name.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (!safeRelative(name) || key == QStringLiteral(".launcher-manifest.json") || files.contains(key)) return fail(QStringLiteral("Повреждён манифест"));
        files.insert(key);
        auto parent = name.lastIndexOf('/');
        while (parent > 0) { directories.insert(name.left(parent).normalized(QString::NormalizationForm_C).toCaseFolded()); parent = name.lastIndexOf('/', parent - 1); }
    }
    QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    int count = 0;
    while (it.hasNext()) {
        const auto path = it.next(); const auto info = it.fileInfo();
        const auto relative = QDir(dir).relativeFilePath(path);
        const auto key = relative.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (++count > 20000 || badLink(path)) return fail(QStringLiteral("Ссылка или слишком много файлов в версии; данные сохранены"));
        if (relative == QStringLiteral(".launcher-manifest.json")) continue;
        if ((info.isFile() && files.contains(key)) || (info.isDir() && directories.contains(key))) continue;
        return fail(QStringLiteral("В папке версии есть дополнительные данные: %1. Удаление или переустановка отменены; сохраните данные отдельно.").arg(relative));
    }
    return true;
}
bool verifyDir(const QString &dir, const QString &tag, QString *exe, QString *error) {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!noLinks(dir)) return fail(QStringLiteral("Каталог версии отсутствует или содержит ссылку"));
    QFile manifest(QDir(dir).filePath(".launcher-manifest.json"));
    if (!noLinks(manifest.fileName()) || !manifest.open(QIODevice::ReadOnly) || manifest.size() > 4 * 1024 * 1024)
        return fail(QStringLiteral("Манифест установки недоступен"));
    QJsonParseError pe; auto doc = QJsonDocument::fromJson(manifest.readAll(), &pe); auto root = doc.object();
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || root.value("version").toInt(-1) != 1 || root.value("tag").toString() != tag || !root.value("files").isArray())
        return fail(QStringLiteral("Повреждён манифест установки"));
    auto entries = root.value("files").toArray();
    if (entries.isEmpty() || entries.size() > 10000) return fail(QStringLiteral("Некорректный список файлов"));
    QSet<QString> paths; bool game = false; qint64 total = 0;
    static const QRegularExpression hex(QStringLiteral("^[a-f0-9]{64}$"));
    for (const auto &v : entries) {
        if (!v.isObject()) return fail(QStringLiteral("Повреждён манифест файла"));
        auto o = v.toObject(); auto name = o.value("path").toString(); auto expected = o.value("sha256").toString();
        const auto sizeValue = o.value("size"); double sz = sizeValue.toDouble(-1);
        auto key = name.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (!safeRelative(name) || name.compare(".launcher-manifest.json", Qt::CaseInsensitive) == 0 || paths.contains(key) ||
            !hex.match(expected).hasMatch() || !sizeValue.isDouble() || sz < 0 || sz > 512LL*1024*1024 || sz != qint64(sz))
            return fail(QStringLiteral("Некорректная запись манифеста"));
        total += qint64(sz); if (total > 2LL*1024*1024*1024) return fail(QStringLiteral("Превышен размер установки"));
        paths.insert(key);
        auto path = QDir(dir).filePath(name); QByteArray hash; qint64 actual = 0;
        if (!hashFile(path, 512LL*1024*1024, &hash, &actual) || actual != qint64(sz) || hash.toHex() != expected.toLatin1())
            return fail(QStringLiteral("Повреждён или отсутствует файл: ") + name);
        if (name == "voxgie_game.exe") game = true;
    }
    // Reject injected files (including DLLs) and links, not just missing files.
    QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    int actualFiles = 0;
    while (it.hasNext()) {
        const auto path = it.next(); auto info = it.fileInfo();
        if (badLink(path)) return fail(QStringLiteral("Ссылка в каталоге установки"));
        if (info.isFile()) {
            auto relative = QDir(dir).relativeFilePath(path);
            if (relative == ".launcher-manifest.json") continue;
            if (!paths.contains(relative.normalized(QString::NormalizationForm_C).toCaseFolded())) return fail(QStringLiteral("Посторонний файл в установке"));
            ++actualFiles;
        } else if (!info.isDir()) return fail(QStringLiteral("Недопустимый файл в установке"));
    }
    auto gamePath = QDir(dir).filePath("voxgie_game.exe");
    if (actualFiles != entries.size() || !game || !windowsExe(gamePath)) return fail(QStringLiteral("Неверный исполняемый файл Windows x64"));
    if (exe) *exe = gamePath;
    if (error) error->clear();
    return true;
}
}
bool ensureDataDirectory(const QString &path) { return safeMkpath(path); }
bool safeExistingDataPath(const QString &path) { return noLinks(path); }
InstallStore::InstallStore(QString root) : InstallStore(root, QDir(root).filePath("versions")) {}
InstallStore::InstallStore(QString root, QString versions)
    : root_(QDir::cleanPath(QFileInfo(root).absoluteFilePath())),
      versions_(QDir::cleanPath(QFileInfo(versions).absoluteFilePath())) {}
InstallStore InstallStore::portable(const QString &launcherDir) {
    const auto versions = QDir(launcherDir).absoluteFilePath("versions");
    return InstallStore(QDir(versions).filePath(".launcher"), versions);
}
InstallStore InstallStore::forExisting(const QString &launcherDir, const QString &dataRoot, const QString &tag) {
    const auto portableStore = portable(launcherDir);
    const InstallStore legacyStore(QDir(dataRoot).filePath("games"));
    const QFileInfo portablePath(portableStore.versionPath(tag)), legacyPath(legacyStore.versionPath(tag));
    if (!portablePath.exists() && !portablePath.isSymLink() && (legacyPath.exists() || legacyPath.isSymLink())) return legacyStore;
    return portableStore;
}
QString InstallStore::temporaryPath() const { return QDir(root_).filePath("temporary"); }
bool InstallStore::initialize(QString *error) const {
    if (!prepareRoot(root_, versions_)) { if (error) *error = QStringLiteral("Небезопасный или недоступный каталог данных"); return false; }
    if (error) error->clear();
    return true;
}
QString InstallStore::versionPath(const QString &tag) const { return QDir(versions_).filePath(idFor(tag)); }
std::shared_ptr<VerifiedInstall> InstallStore::acquireVerified(const QString &tag, QString *error) const {
    if (!validTag(tag) || !prepareRoot(root_, versions_)) { if (error) *error = QStringLiteral("Небезопасный каталог или тег"); return {}; }
    auto lease = std::make_shared<VerifiedInstall>();
    lease->tag = tag;
    lease->lock = std::make_unique<QLockFile>(QDir(root_).filePath("locks/" + idFor(tag) + ".lock"));
    lease->lock->setStaleLockTime(0);
    if (!lease->lock->tryLock()) { if (error) *error = QStringLiteral("Версия занята другой операцией"); return {}; }
    if (!verifyDir(versionPath(tag), tag, &lease->executable, error)) return {};
    return lease;
}
bool InstallStore::verify(const QString &tag, QString *exe, QString *error) const {
    auto lease = acquireVerified(tag, error);
    if (!lease) return false;
    if (exe) *exe = lease->executable;
    return true;
}
bool InstallStore::install(const Release &release, const QString &archive, QString *error, const std::atomic_bool *cancel, std::function<void(int,int)> progress) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    Asset asset; if (!selectWindowsAsset(release, &asset, error)) return false;
    if (!prepareRoot(root_, versions_)) return fail(QStringLiteral("Небезопасный или недоступный каталог данных"));
    const auto id = idFor(release.tag); const auto target = versionPath(release.tag);
    const auto stage = QDir(root_).filePath("staging/" + id);
    const auto backup = QDir(root_).filePath("backup/" + id);
    QLockFile lock(QDir(root_).filePath("locks/" + id + ".lock")); lock.setStaleLockTime(0);
    if (!lock.tryLock()) return fail(QStringLiteral("Версия занята другой операцией"));
    if (QFileInfo::exists(backup)) {
        if (QFileInfo::exists(target)) return fail(QStringLiteral("Обнаружено незавершённое обновление; сохранены обе копии. Требуется ручное восстановление"));
        if (!noLinks(backup) || !QDir().rename(backup, target)) return fail(QStringLiteral("Не удалось восстановить предыдущую версию"));
    }
    if (QFileInfo::exists(stage)) {
        if (!noLinks(stage) || !QDir(stage).removeRecursively()) return fail(QStringLiteral("Не удалось очистить предыдущий staging"));
    }
    QByteArray archiveHash; qint64 archiveSize = 0;
    if (!hashFile(archive, 512LL*1024*1024, &archiveHash, &archiveSize, cancel) || archiveSize != asset.size)
        return fail(QStringLiteral("Архив недоступен, неполон или операция отменена"));
    if (!asset.digest.isEmpty() && archiveHash.toHex() != asset.digest.mid(7).toLatin1().toLower()) return fail(QStringLiteral("SHA-256 архива не совпадает"));
    QVector<ExtractedFile> files;
    if (!extractZipToNewStage(archive, stage, &files, error, {}, cancel, std::move(progress))) return false;
    struct Cleanup { QString path; bool done = false; ~Cleanup() { if (!done) QDir(path).removeRecursively(); } } cleanup{stage};
    if (cancel && cancel->load()) return fail(QStringLiteral("Установка отменена"));
    if (!windowsExe(QDir(stage).filePath("voxgie_game.exe"))) return fail(QStringLiteral("Исполняемый файл не является PE x64"));
    QJsonArray jsonFiles;
    for (const auto &f : files) jsonFiles.append(QJsonObject{{"path", f.path}, {"sha256", QString::fromLatin1(f.sha256.toHex())}, {"size", double(f.size)}});
    QJsonObject manifest{{"version", 1}, {"tag", release.tag}, {"name", release.name}, {"prerelease", release.prerelease}, {"published_at", release.published.toUTC().toString(Qt::ISODate)},
                         {"archive_sha256", QString::fromLatin1(archiveHash.toHex())}, {"github_digest_checked", !asset.digest.isEmpty()}, {"files", jsonFiles}};
    QSaveFile file(QDir(stage).filePath(".launcher-manifest.json")); auto data = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) return fail(QStringLiteral("Не удалось записать манифест"));
    QString check; if (!verifyDir(stage, release.tag, nullptr, &check)) return fail(QStringLiteral("Ошибка проверки staging: ") + check);
    if (cancel && cancel->load()) return fail(QStringLiteral("Установка отменена"));
    const bool hadOld = QFileInfo::exists(target);
    if (hadOld && !onlyManagedFiles(target, release.tag, error)) return false;
    if (hadOld && (!noLinks(target) || !QDir().rename(target, backup))) return fail(QStringLiteral("Не удалось сохранить старую версию; возможно, файлы заняты"));
    if (!QDir().rename(stage, target)) {
        if (hadOld && !QDir().rename(backup, target)) return fail(QStringLiteral("Не удалось заменить версию. Старые файлы сохранены в backup; требуется восстановление"));
        return fail(QStringLiteral("Не удалось установить версию; предыдущая сохранена"));
    }
    cleanup.done = true;
    if (hadOld && !QDir(backup).removeRecursively()) return fail(QStringLiteral("Новая версия установлена, но удалить резервную копию не удалось; требуется ручная проверка"));
    if (error) error->clear();
    return true;
}

bool InstallStore::removeVersion(const QString &tag, QString *error) const {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!validTag(tag) || !prepareRoot(root_, versions_)) return fail(QStringLiteral("Небезопасный каталог или тег"));
    const auto id = idFor(tag), target = versionPath(tag), trash = QDir(root_).filePath("trash/" + id);
    QLockFile lock(QDir(root_).filePath("locks/" + id + ".lock")); lock.setStaleLockTime(0);
    if (!lock.tryLock()) return fail(QStringLiteral("Версия используется"));
    if (QFileInfo::exists(QDir(root_).filePath("backup/" + id)) || QFileInfo::exists(trash))
        return fail(QStringLiteral("Есть незавершённая операция; требуется ручное восстановление"));
    if (!QFileInfo(target).isDir() || !onlyManagedFiles(target, tag, error)) return false;
    if (!QDir().rename(target, trash)) return fail(QStringLiteral("Не удалось переместить версию для удаления"));
    if (!QDir(trash).removeRecursively()) return fail(QStringLiteral("Версия частично удалена; оставшиеся файлы находятся в games/trash"));
    if (error) error->clear();
    return true;
}
QVector<Release> InstallStore::localReleases() const {
    QVector<Release> result; const auto versions = versions_;
    if (!QFileInfo::exists(versions) || !noLinks(versions)) return result;
    const auto names = QDir(versions).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    if (names.size() > 5000) return result;
    for (const auto &id : names) {
        const auto directory = QDir(versions).filePath(id); const auto manifest = QDir(directory).filePath(".launcher-manifest.json");
        if (!noLinks(manifest)) continue;
        QFile f(manifest); if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) continue;
        QJsonParseError e; auto doc = QJsonDocument::fromJson(f.readAll(), &e); auto o = doc.object();
        if (e.error != QJsonParseError::NoError || !doc.isObject() || o.value("version").toInt(-1) != 1 || !o.value("prerelease").isBool()) continue;
        Release r; r.tag = o.value("tag").toString(); r.name = o.value("name").toString();
        r.published = QDateTime::fromString(o.value("published_at").toString(), Qt::ISODate); r.prerelease = o.value("prerelease").toBool();
        if (!validTag(r.tag) || id != idFor(r.tag) || r.name.isEmpty() || r.name.size() > 300 || !r.published.isValid()) continue;
        result.push_back(r);
    }
    return result;
}
