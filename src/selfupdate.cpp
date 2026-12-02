#include "selfupdate.h"
#include "assetselection.h"
#include "installstore.h"
#include "zipstage.h"
#include "updatecheck.h"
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
#include <QSet>
#include <QUuid>
#include <QProcess>
#include <QThread>
#include <QElapsedTimer>

namespace {
QString hashTag(const QString &tag) { return QString::fromLatin1(QCryptographicHash::hash(tag.toUtf8(), QCryptographicHash::Sha256).toHex()); }
QString updates(const QString &root) { return QDir(root).absoluteFilePath(".launcher-updates"); }
QString releaseDir(const QString &root, const QString &id) { return QDir(updates(root)).filePath("releases/" + id); }
bool hashFile(const QString &path, QByteArray *digest, qint64 *size) {
    if (!safeExistingDataPath(path)) return false;
    QFile f(path); if (!f.open(QIODevice::ReadOnly) || f.size() < 0 || f.size() > 512LL * 1024 * 1024) return false;
    QCryptographicHash h(QCryptographicHash::Sha256); if (!h.addData(&f)) return false;
    *digest = h.result(); *size = f.size(); return true;
}
bool validPath(const QString &path) {
    if (path.isEmpty() || path.size() > 800 || path.startsWith('/') || path.contains('\\') || path.contains(':')) return false;
    for (const auto &s : path.split('/')) if (s.isEmpty() || s == "." || s == "..") return false;
    return true;
}
bool peX64(const QString &path) {
    QFile f(path); if (!f.open(QIODevice::ReadOnly)) return false;
    const auto h = f.read(64); if (h.size() != 64 || h[0] != 'M' || h[1] != 'Z') return false;
    const auto *b = reinterpret_cast<const unsigned char *>(h.constData());
    const quint32 offset = quint32(b[60]) | quint32(b[61]) << 8 | quint32(b[62]) << 16 | quint32(b[63]) << 24;
    if (offset < 64 || offset > 16 * 1024 * 1024 || !f.seek(offset)) return false;
    const auto pe = f.read(6); return pe.size() == 6 && pe[0] == 'P' && pe[1] == 'E' && pe[2] == 0 && pe[3] == 0 && quint8(pe[4]) == 0x64 && quint8(pe[5]) == 0x86;
}
bool verifyDir(const QString &dir, const QString &tag, QString *error) {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    const auto manifest = QDir(dir).filePath(".selfupdate-manifest.json");
    if (!safeExistingDataPath(manifest)) return fail(QStringLiteral("Манифест обновления недоступен"));
    QFile f(manifest); if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return fail(QStringLiteral("Манифест обновления недоступен"));
    QJsonParseError pe; const auto doc = QJsonDocument::fromJson(f.readAll(), &pe); const auto o = doc.object();
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || o.value("version").toInt(-1) != 1 || o.value("tag").toString() != tag || !o.value("files").isArray())
        return fail(QStringLiteral("Манифест обновления повреждён"));
    const auto files = o.value("files").toArray(); if (files.isEmpty() || files.size() > 10000) return fail(QStringLiteral("Неверный список файлов обновления"));
    static const QRegularExpression hex("^[a-f0-9]{64}$"); QSet<QString> known; bool exe = false; qint64 total = 0;
    for (const auto &v : files) {
        if (!v.isObject()) return fail(QStringLiteral("Неверная запись обновления"));
        const auto item = v.toObject(); const auto name = item.value("path").toString(); const auto expected = item.value("sha256").toString();
        const auto key = name.normalized(QString::NormalizationForm_C).toCaseFolded(); const double size = item.value("size").toDouble(-1);
        if (!validPath(name) || name.compare(".selfupdate-manifest.json", Qt::CaseInsensitive) == 0 || known.contains(key) || !hex.match(expected).hasMatch() || size < 0 || size > 512LL * 1024 * 1024 || size != qint64(size))
            return fail(QStringLiteral("Неверная запись обновления"));
        total += qint64(size); if (total > 2LL * 1024 * 1024 * 1024) return fail(QStringLiteral("Обновление слишком велико"));
        known.insert(key); QByteArray digest; qint64 bytes;
        if (!hashFile(QDir(dir).filePath(name), &digest, &bytes) || bytes != qint64(size) || digest.toHex() != expected.toLatin1())
            return fail(QStringLiteral("Файл обновления повреждён: ") + name);
        if (name == "VoxGieLauncher.exe") exe = true;
    }
    QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    int count = 0;
    while (it.hasNext()) {
        const auto path = it.next(); const auto info = it.fileInfo();
        if (!safeExistingDataPath(path)) return fail(QStringLiteral("Ссылка в обновлении"));
        if (info.isFile()) {
            const auto relative = QDir(dir).relativeFilePath(path);
            if (relative == ".selfupdate-manifest.json") continue;
            if (!known.contains(relative.normalized(QString::NormalizationForm_C).toCaseFolded())) return fail(QStringLiteral("Посторонний файл в обновлении"));
            ++count;
        } else if (!info.isDir()) return fail(QStringLiteral("Недопустимый файл обновления"));
    }
    if (!exe || count != files.size() || !peX64(QDir(dir).filePath("VoxGieLauncher.exe"))) return fail(QStringLiteral("Неверный exe обновления Windows x64"));
    if (error) error->clear();
    return true;
}
bool writeJson(const QString &path, const QJsonObject &o, QString *error) {
    QSaveFile file(path); const auto data = QJsonDocument(o).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) { if (error) *error = QStringLiteral("Не удалось атомарно сохранить обновление"); return false; }
    return true;
}
}
namespace SelfUpdate {
QString rootForExecutable(const QString &applicationDirectory) {
    const QDir dir(applicationDirectory); const auto id = dir.dirName();
    const QFileInfo dirInfo(dir.absolutePath()); const QDir releasesDir(dirInfo.absolutePath());
    const QDir updateDir(QFileInfo(releasesDir.absolutePath()).absolutePath());
    static const QRegularExpression hash("^[a-f0-9]{64}$");
    if (hash.match(id).hasMatch() && releasesDir.dirName() == "releases" && updateDir.dirName() == ".launcher-updates" && safeExistingDataPath(dir.absolutePath()))
        return QFileInfo(updateDir.absolutePath()).absolutePath();
    return dir.absolutePath();
}
QString temporaryDirectory(const QString &root) { return QDir(updates(root)).filePath("temporary"); }
bool initialize(const QString &root, QString *error) {
    for (const auto &p : {updates(root), QDir(updates(root)).filePath("releases"), temporaryDirectory(root)})
        if (!ensureDataDirectory(p)) { if (error) *error = QStringLiteral("Каталог обновлений недоступен или содержит ссылки. Распакуйте лаунчер в папку с правом записи."); return false; }
    if (error) error->clear();
    return true;
}
bool install(const QString &root, const Release &release, const QString &archive, QString *error, const std::atomic_bool *cancel) {
    Asset asset; if (!selectLauncherAsset(release, QStringLiteral("MRCheekeBreeke/VoxGie-Launcher"), &asset, error) || !initialize(root, error)) return false;
    QLockFile lock(QDir(updates(root)).filePath("update.lock")); lock.setStaleLockTime(0);
    if (!lock.tryLock()) { if (error) *error = QStringLiteral("Обновление уже выполняется"); return false; }
    QByteArray digest; qint64 size;
    if (!hashFile(archive, &digest, &size) || size != asset.size || digest.toHex() != asset.digest.mid(7).toLatin1().toLower()) {
        if (error) *error = QStringLiteral("Контрольная сумма архива обновления не совпала");
        return false;
    }
    const auto id = hashTag(release.tag); const auto destination = releaseDir(root, id);
    if (!QFileInfo::exists(destination) && !QFileInfo(destination).isSymLink()) {
        const auto stage = QDir(updates(root)).filePath("releases/.stage-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
        QVector<ExtractedFile> files;
        if (!extractZipToNewStage(archive, stage, &files, error, {}, cancel, {}, ArchiveKind::Launcher)) return false;
        struct Cleanup { QString path; ~Cleanup() { if (!path.isEmpty()) QDir(path).removeRecursively(); } } cleanup{stage};
        if (cancel && cancel->load()) { if (error) *error = QStringLiteral("Обновление отменено"); return false; }
        QJsonArray records; for (const auto &f : files) records.append(QJsonObject{{"path", f.path}, {"sha256", QString::fromLatin1(f.sha256.toHex())}, {"size", double(f.size)}});
        if (!writeJson(QDir(stage).filePath(".selfupdate-manifest.json"), {{"version", 1}, {"tag", release.tag}, {"files", records}}, error) ||
            !verifyDir(stage, release.tag, error)) return false;
        if (!QDir().rename(stage, destination)) { if (error) *error = QStringLiteral("Не удалось завершить подготовку обновления"); return false; }
        cleanup.path.clear();
    } else if (!verifyDir(destination, release.tag, error)) return false;
    if (cancel && cancel->load()) { if (error) *error = QStringLiteral("Обновление отменено"); return false; }
    const auto pointer = QDir(updates(root)).filePath("current.json");
    if (QFileInfo(pointer).isSymLink() || (QFileInfo::exists(pointer) && !safeExistingDataPath(pointer))) { if (error) *error = QStringLiteral("Указатель обновления является ссылкой"); return false; }
    QJsonObject previous;
    if (QFileInfo::exists(pointer)) {
        QString priorError; const auto priorExecutable = currentExecutable(root, &priorError);
        if (priorExecutable.isEmpty()) { if (error) *error = priorError; return false; }
        QFile file(pointer); if (!file.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("Не удалось прочитать предыдущую версию"); return false; }
        previous = QJsonDocument::fromJson(file.readAll()).object();
        if (previous.value("id").toString() == id) return true; // Do not lose the earlier rollback target.
        Release current, newer; current.tag = previous.value("tag").toString(); QString compareError;
        if (latestStableLauncherUpdate({current}, release.tag, &newer, &compareError)) return true; // Never downgrade in a race.
        previous.remove("previous");
    }
    return writeJson(pointer, {{"version", 1}, {"tag", release.tag}, {"id", id}, {"previous", previous}}, error);
}
QString currentExecutable(const QString &root, QString *error, QString *tagOut) {
    if (error) error->clear();
    const auto pointer = QDir(updates(root)).filePath("current.json");
    if (!QFileInfo::exists(pointer) && !QFileInfo(pointer).isSymLink()) return {};
    if (!safeExistingDataPath(pointer)) { if (error) *error = QStringLiteral("Небезопасный указатель обновления"); return {}; }
    QFile f(pointer); if (!f.open(QIODevice::ReadOnly) || f.size() > 4096) { if (error) *error = QStringLiteral("Указатель обновления недоступен"); return {}; }
    QJsonParseError e; const auto doc = QJsonDocument::fromJson(f.readAll(), &e); const auto o = doc.object();
    const auto tag = o.value("tag").toString(), id = o.value("id").toString();
    static const QRegularExpression tagRe("^v?(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})$");
    if (e.error != QJsonParseError::NoError || !doc.isObject() || o.value("version").toInt(-1) != 1 || !tagRe.match(tag).hasMatch() || id != hashTag(tag)) {
        if (error) *error = QStringLiteral("Указатель обновления повреждён");
        return {};
    }
    const auto dir = releaseDir(root, id); if (!verifyDir(dir, tag, error)) return {};
    if (tagOut) *tagOut = tag;
    return QDir(dir).filePath("VoxGieLauncher.exe");
}
bool rollback(const QString &root, const QString &failedExecutable, QString *error) {
    if (!initialize(root, error)) return false;
    QLockFile lock(QDir(updates(root)).filePath("update.lock")); lock.setStaleLockTime(0);
    if (!lock.tryLock()) { if (error) *error = QStringLiteral("Обновление занято"); return false; }
    const auto pointer = QDir(updates(root)).filePath("current.json");
    if (!safeExistingDataPath(pointer)) { if (error) *error = QStringLiteral("Небезопасный указатель обновления"); return false; }
    QFile file(pointer); if (!file.open(QIODevice::ReadOnly) || file.size() > 4096) return false;
    const auto obj = QJsonDocument::fromJson(file.readAll()).object(); file.close();
    if (QDir::cleanPath(QDir(releaseDir(root, obj.value("id").toString())).filePath("VoxGieLauncher.exe")) != QDir::cleanPath(failedExecutable))
        return false; // A different update was committed meanwhile.
    const auto previous = obj.value("previous").toObject();
    if (previous.isEmpty()) return QFile::remove(pointer);
    const auto tag = previous.value("tag").toString(), id = previous.value("id").toString();
    if (id != hashTag(tag) || !verifyDir(releaseDir(root, id), tag, error)) return false;
    return writeJson(pointer, previous, error);
}
bool handoff(const QString &root, const QString &executable, QString *error) {
    if (!initialize(root, error)) return false;
    const auto name = QStringLiteral("ready-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto marker = QDir(temporaryDirectory(root)).filePath(name);
    if (!QProcess::startDetached(executable, {QStringLiteral("--update-ready"), name}, QFileInfo(executable).absolutePath())) {
        if (error) *error = QStringLiteral("Не удалось запустить новую версию лаунчера");
        return false;
    }
    QElapsedTimer elapsed; elapsed.start();
    while (elapsed.elapsed() < 15000) {
        if (QFileInfo::exists(marker) && safeExistingDataPath(marker)) {
            QFile f(marker); const bool ok = f.open(QIODevice::ReadOnly) && f.readAll() == "ready"; f.close(); QFile::remove(marker);
            if (ok) return true;
        }
        QThread::msleep(50);
    }
    if (error) *error = QStringLiteral("Новая версия не подтвердила запуск за 15 секунд");
    return false;
}
void acknowledgeHandoff(const QString &root, const QStringList &args) {
    const auto i = args.indexOf(QStringLiteral("--update-ready"));
    if (i < 0 || i + 1 >= args.size()) return;
    static const QRegularExpression nameRe("^ready-[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$");
    const auto name = args[i + 1]; if (!nameRe.match(name).hasMatch() || !safeExistingDataPath(temporaryDirectory(root))) return;
    const auto path = QDir(temporaryDirectory(root)).filePath(name);
    QFile f(path); if (f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { f.write("ready"); f.close(); }
}

}
