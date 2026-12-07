#include "zipstage.h"
#include "assetselection.h"
#include "installstore.h"
#include "dataconfig.h"
#include "worldbackup.h"
#include "selfupdate.h"
#include <QLockFile>
#include <miniz.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <atomic>
#include <cstdlib>
#include <future>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

static QByteArray makeZip(const QList<QPair<QByteArray, QByteArray>> &entries) {
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) return {};
    for (const auto &entry : entries) {
        if (!mz_zip_writer_add_mem(&zip, entry.first.constData(), entry.second.constData(), size_t(entry.second.size()), MZ_NO_COMPRESSION)) {
            mz_zip_writer_end(&zip); return {};
        }
    }
    void *buf = nullptr; size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &buf, &size)) { mz_zip_writer_end(&zip); return {}; }
    QByteArray result(static_cast<const char *>(buf), qsizetype(size));
    mz_free(buf); mz_zip_writer_end(&zip); return result;
}
static bool writeBytes(const QString &name, const QByteArray &bytes) {
    QFile f(name); return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}
class Tests : public QObject {
    Q_OBJECT
private slots:
    void assetSelection() {
        Release r; r.tag = "0.0.3a";
        Asset a; a.name = "VoxGie-0.0.3a-windows-x64.zip";
        a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie/releases/download/0.0.3a/VoxGie-0.0.3a-windows-x64.zip");
        a.size = 1496715; a.digest = "sha256:bb0f4b3ca58b68de6492f14b6edea814b92231cd153848f7a2f686d08b5c804e";
        r.assets = {a}; Asset selected; QString error;
        QVERIFY2(selectWindowsAsset(r, &selected, &error), qPrintable(error)); QCOMPARE(selected.digest, a.digest);
        r.assets.append(a); QVERIFY(!selectWindowsAsset(r, &selected, &error));
        r.assets = {a}; r.tag = "../bad"; QVERIFY(!selectWindowsAsset(r, &selected, &error));
        r.tag = "0.0.3a"; r.assets[0].url = QUrl("https://example.com/evil.zip"); QVERIFY(!selectWindowsAsset(r, &selected, &error));
        r.assets = {a}; r.assets[0].digest = "sha256:bad"; QVERIFY(!selectWindowsAsset(r, &selected, &error));
        r.assets[0].digest.clear(); QVERIFY(selectWindowsAsset(r, &selected, &error));
    }
    void extract() {
        QTemporaryDir temp; QVERIFY(temp.isValid());
        auto zip = makeZip({{"voxgie_game.exe", "not-real-game"}, {"dir/file.txt", "hello"}, {"PLAY.bat", "ignored"}});
        QVERIFY(!zip.isEmpty()); const auto path = temp.filePath(QString::fromUtf8("архив с пробелами.zip"));
        QVERIFY(writeBytes(path, zip)); QVector<ExtractedFile> files; QString error;
        const auto stage = temp.filePath(QString::fromUtf8("новый каталог"));
        QVERIFY2(extractZipToNewStage(path, stage, &files, &error), qPrintable(error)); QCOMPARE(files.size(), 3);
        QFile f(QDir(stage).filePath("dir/file.txt")); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("hello"));
        QCOMPARE(files[1].sha256, QCryptographicHash::hash("hello", QCryptographicHash::Sha256));
        QVERIFY(!extractZipToNewStage(path, stage, &files, &error));
    }
    void paths_data() {
        QTest::addColumn<QByteArray>("name");
        for (const QByteArray name : {"../escape", "/absolute", "C:/escape", "//host/share", "dir/../x", "dir\\evil", "NUL.txt", "dir/file.", "file:ads", "trailing /a", "evil.exe"})
            QTest::newRow(name.constData()) << name;
    }
    void paths() {
        QFETCH(QByteArray, name); QTemporaryDir temp; QVERIFY(temp.isValid());
        QVERIFY(writeBytes(temp.filePath("a.zip"), makeZip({{"voxgie_game.exe", "game"}, {name, "x"}})));
        QVector<ExtractedFile> files; QString error;
        QVERIFY(!extractZipToNewStage(temp.filePath("a.zip"), temp.filePath("stage"), &files, &error));
        QVERIFY(!QFileInfo::exists(temp.filePath("stage")));
    }
    void collisions() {
        QTemporaryDir temp; QVector<ExtractedFile> files; QString error;
        for (const auto &pair : {QPair<QByteArray, QByteArray>{"DATA/a.txt", "data/B.txt"}, {"file", "file/sub"}, {"same", "same"}}) {
            QVERIFY(writeBytes(temp.filePath("a.zip"), makeZip({{"voxgie_game.exe", "x"}, {pair.first, "x"}, {pair.second, "x"}})));
            QVERIFY(!extractZipToNewStage(temp.filePath("a.zip"), temp.filePath("stage"), &files, &error));
        }
    }
    void symlinkEntry() {
        QTemporaryDir temp; QVector<ExtractedFile> files; QString error;
        auto data = makeZip({{"voxgie_game.exe", "x"}, {"link", "target"}});
        // Change the second central directory record to Unix symlink mode.
        auto first = data.indexOf(QByteArray("PK\x01\x02", 4));
        auto second = data.indexOf(QByteArray("PK\x01\x02", 4), first + 4); QVERIFY(second >= 0);
        data[second + 5] = 3; // version-made-by host = Unix
        const quint32 attributes = quint32(0120777) << 16;
        for (int i = 0; i < 4; ++i) data[second + 38 + i] = char(attributes >> (8 * i));
        QVERIFY(writeBytes(temp.filePath("a.zip"), data));
        QVERIFY(!extractZipToNewStage(temp.filePath("a.zip"), temp.filePath("stage"), &files, &error));
    }
    void installTransactions() {
        QTemporaryDir temp; QVERIFY(temp.isValid());
        QByteArray exe(256, '\0'); exe[0] = 'M'; exe[1] = 'Z'; exe[60] = char(128);
        exe[128] = 'P'; exe[129] = 'E'; exe[132] = char(0x64); exe[133] = char(0x86);
        const auto data = makeZip({{"voxgie_game.exe", exe}, {"file.txt", "original"}});
        const auto path = temp.filePath("download.zip"); QVERIFY(writeBytes(path, data));
        Release r; r.tag = "0.0.3a"; r.name = "test"; r.published = QDateTime::currentDateTimeUtc();
        Asset a; a.name = "VoxGie-0.0.3a-windows-x64.zip";
        a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie/releases/download/0.0.3a/VoxGie-0.0.3a-windows-x64.zip");
        a.size = data.size(); a.digest = "sha256:" + QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(); r.assets = {a};
        InstallStore store(temp.filePath(QString::fromUtf8("данные с пробелами"))); QString error, actual;
        QVERIFY2(store.install(r, path, &error), qPrintable(error)); QVERIFY2(store.verify(r.tag, &actual, &error), qPrintable(error));
        QVERIFY(actual.endsWith("voxgie_game.exe"));
        const auto version = store.versionPath(r.tag); const auto filePath = QDir(version).filePath("file.txt");
        // Failed reinstall must preserve the old tree.
        auto wrong = r; wrong.assets[0].digest = "sha256:" + QString(64, '0');
        QVERIFY(!store.install(wrong, path, &error)); QVERIFY(store.verify(r.tag, &actual, &error));
        std::atomic_bool cancelled{true}; QVERIFY(!store.install(r, path, &error, &cancelled)); QVERIFY(store.verify(r.tag, &actual, &error));
        QVERIFY(writeBytes(filePath, "changed")); QVERIFY(!store.verify(r.tag, &actual, &error));
        QVERIFY2(store.install(r, path, &error), qPrintable(error)); QVERIFY(store.verify(r.tag, &actual, &error));
        QVERIFY(writeBytes(QDir(version).filePath("injected.dll"), "x")); QVERIFY(!store.verify(r.tag, &actual, &error));
        QVERIFY(!store.removeVersion(r.tag, &error)); QVERIFY(!store.install(r, path, &error));
        QVERIFY(QFileInfo::exists(QDir(version).filePath("injected.dll")));
        QVERIFY(QFile::remove(QDir(version).filePath("injected.dll")));
        const auto unexpectedWorld = QDir(version).filePath("worlds/default/world.dat");
        QVERIFY(QDir().mkpath(QFileInfo(unexpectedWorld).absolutePath())); QVERIFY(writeBytes(unexpectedWorld, "precious"));
        QVERIFY(!store.removeVersion(r.tag, &error)); QVERIFY(!store.install(r, path, &error));
        QFile preserved(unexpectedWorld); QVERIFY(preserved.open(QIODevice::ReadOnly)); QCOMPARE(preserved.readAll(), QByteArray("precious")); preserved.close();
        QVERIFY(QFile::remove(unexpectedWorld)); QVERIFY(QDir(QDir(version).filePath("worlds")).removeRecursively());
        // Simulate interruption after moving the existing version to backup.
        const auto id = QFileInfo(version).fileName();
        const auto backup = temp.filePath(QString::fromUtf8("данные с пробелами/backup/")) + id;
        QVERIFY(QDir().rename(version, backup)); QVERIFY2(store.install(r, path, &error), qPrintable(error)); QVERIFY(store.verify(r.tag, &actual, &error));
        QLockFile lock(temp.filePath(QString::fromUtf8("данные с пробелами/locks/")) + id + ".lock");
        QVERIFY(lock.tryLock()); QVERIFY(!store.install(r, path, &error)); lock.unlock();
        // A separate release coexists without touching the first.
        auto second = r; second.tag = "0.0.3"; second.assets[0].name = "VoxGie-0.0.3-windows-x64.zip";
        second.assets[0].url = QUrl("https://github.com/MRCheekeBreeke/VoxGie/releases/download/0.0.3/VoxGie-0.0.3-windows-x64.zip");
        QVERIFY2(store.install(second, path, &error), qPrintable(error));
        QVERIFY(store.verify(second.tag, &actual, &error)); QVERIFY(store.verify(r.tag, &actual, &error));
        InstallStore concurrent(temp.filePath("fresh-concurrent"));
        auto one = std::async(std::launch::async, [&] { QString e; return concurrent.install(r, path, &e); });
        auto two = std::async(std::launch::async, [&] { QString e; return concurrent.install(second, path, &e); });
        QVERIFY(one.get()); QVERIFY(two.get());
        QVERIFY(concurrent.verify(r.tag, &actual, &error)); QVERIFY(concurrent.verify(second.tag, &actual, &error));
        QCOMPARE(store.localReleases().size(), 2);
        // Portable and legacy trees coexist without migrating or deleting either.
        const auto launcher = temp.filePath("launcher");
        const auto dataRoot = temp.filePath("legacy-data");
        InstallStore legacy(QDir(dataRoot).filePath("games"));
        auto portable = InstallStore::portable(launcher);
        QVERIFY2(legacy.install(r, path, &error), qPrintable(error));
        QCOMPARE(InstallStore::forExisting(launcher, dataRoot, r.tag).versionPath(r.tag), legacy.versionPath(r.tag));
        QVERIFY2(portable.install(r, path, &error), qPrintable(error));
        QCOMPARE(InstallStore::forExisting(launcher, dataRoot, r.tag).versionPath(r.tag), portable.versionPath(r.tag));
        QCOMPARE(QFileInfo(portable.versionPath(r.tag)).absolutePath(), QDir(launcher).filePath("versions"));
        QVERIFY(portable.temporaryPath().startsWith(QDir(launcher).filePath("versions/.launcher/")));
        QVERIFY(portable.verify(r.tag, &actual, &error)); QVERIFY(legacy.verify(r.tag, &actual, &error));
        QVERIFY2(portable.removeVersion(r.tag, &error), qPrintable(error));
        QCOMPARE(InstallStore::forExisting(launcher, dataRoot, r.tag).versionPath(r.tag), legacy.versionPath(r.tag));
        QVERIFY(legacy.verify(r.tag, &actual, &error));

        const auto world = temp.filePath(QString::fromUtf8("данные с пробелами/worlds/world/save"));
        QVERIFY(QDir().mkpath(QFileInfo(world).absolutePath())); QVERIFY(writeBytes(world, "saved world"));
        auto lease = store.acquireVerified(r.tag, &error); QVERIFY(lease); QVERIFY(!store.removeVersion(r.tag, &error));
        lease.reset(); QVERIFY2(store.removeVersion(r.tag, &error), qPrintable(error));
        QFile saved(world); QVERIFY(saved.open(QIODevice::ReadOnly)); QCOMPARE(saved.readAll(), QByteArray("saved world"));
        QVERIFY(store.verify(second.tag, &actual, &error)); QVERIFY(!store.verify(r.tag, &actual, &error));
    }
    void launcherUpdate() {
        QTemporaryDir temp; QVERIFY(temp.isValid()); QString error;
        QByteArray exe(256, '\0'); exe[0] = 'M'; exe[1] = 'Z'; exe[60] = char(128);
        exe[128] = 'P'; exe[129] = 'E'; exe[132] = char(0x64); exe[133] = char(0x86);
        const auto data = makeZip({{"VoxGieLauncher.exe", exe}, {"Qt6Core.dll", "core"}, {"platforms/qwindows.dll", "plugin"}});
        const auto zip = temp.filePath("launcher.zip"); QVERIFY(writeBytes(zip, data));
        Release r; r.tag = "0.1.4"; Asset a; a.name = "VoxGie-Launcher-0.1.4-windows-x64.zip";
        a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie-Launcher/releases/download/0.1.4/VoxGie-Launcher-0.1.4-windows-x64.zip");
        a.size = data.size(); a.digest = "sha256:" + QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(); r.assets = {a};
        Asset found; QVERIFY2(selectLauncherAsset(r, "MRCheekeBreeke/VoxGie-Launcher", &found, &error), qPrintable(error));
        auto bad = r; bad.assets[0].digest.clear(); QVERIFY(!selectLauncherAsset(bad, "MRCheekeBreeke/VoxGie-Launcher", &found, &error));
        bad = r; bad.assets[0].url = QUrl("https://evil.example/launcher.zip"); QVERIFY(!selectLauncherAsset(bad, "MRCheekeBreeke/VoxGie-Launcher", &found, &error));
        const auto root = temp.filePath("launcher"); QVERIFY(QDir().mkpath(root));
        const auto game = QDir(root).filePath("versions/keep"); QVERIFY(QDir().mkpath(game)); QVERIFY(writeBytes(QDir(game).filePath("save"), "untouched"));
        QVERIFY2(SelfUpdate::install(root, r, zip, &error), qPrintable(error));
        const auto current = SelfUpdate::currentExecutable(root, &error); QVERIFY2(!current.isEmpty(), qPrintable(error));
        QCOMPARE(SelfUpdate::rootForExecutable(QFileInfo(current).absolutePath()), root);
        QVERIFY(QFileInfo::exists(QDir(game).filePath("save")));
        bad = r; bad.tag = "0.1.5"; bad.assets[0].name = "VoxGie-Launcher-0.1.5-windows-x64.zip";
        bad.assets[0].url = QUrl("https://github.com/MRCheekeBreeke/VoxGie-Launcher/releases/download/0.1.5/VoxGie-Launcher-0.1.5-windows-x64.zip");
        bad.assets[0].digest = "sha256:" + QString(64, '0');
        QVERIFY(!SelfUpdate::install(root, bad, zip, &error)); QCOMPARE(SelfUpdate::currentExecutable(root, &error), current);
        bad.assets[0].digest = a.digest;
        QVERIFY2(SelfUpdate::install(root, bad, zip, &error), qPrintable(error));
        const auto newer = SelfUpdate::currentExecutable(root, &error); QVERIFY(!newer.isEmpty()); QVERIFY(newer != current);
        QVERIFY2(SelfUpdate::rollback(root, newer, &error), qPrintable(error)); QCOMPARE(SelfUpdate::currentExecutable(root, &error), current);
        QVERIFY(writeBytes(QDir(QFileInfo(current).absolutePath()).filePath("Qt6Core.dll"), "damaged"));
        QVERIFY(SelfUpdate::currentExecutable(root, &error).isEmpty()); QVERIFY(!error.isEmpty());
        QVERIFY(QFileInfo::exists(QDir(game).filePath("save")));
        QVector<ExtractedFile> files; const auto evil = makeZip({{"VoxGieLauncher.exe", exe}, {"versions/erase.txt", "x"}});
        QVERIFY(writeBytes(temp.filePath("evil.zip"), evil));
        QVERIFY(!extractZipToNewStage(temp.filePath("evil.zip"), temp.filePath("evil-stage"), &files, &error, {}, nullptr, {}, ArchiveKind::Launcher));
        QVERIFY(!QFileInfo::exists(temp.filePath("evil-stage")));
    }
    void backup() {
        QTemporaryDir temp; const auto world = temp.filePath("world"), backups = temp.filePath("backups");
        QVERIFY(QDir().mkpath(world)); QVERIFY(writeBytes(QDir(world).filePath("generator.txt"), "leafy-3"));
        QString result, error;
        QVERIFY(!backupWorld(world, backups, &result, &error)); // no creation of .lock in source
        QVERIFY(!QFileInfo::exists(QDir(world).filePath(".lock")));
        QVERIFY(writeBytes(QDir(world).filePath(".lock"), "")); QVERIFY(writeBytes(QDir(world).filePath("chunk.vgc"), "existing data"));
        std::atomic_bool cancelled{true}; QVERIFY(!backupWorld(world, backups, &result, &error, &cancelled));
#ifdef Q_OS_WIN
        auto lockPath = QDir(world).filePath(".lock");
        HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(lockPath.utf16()), GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(handle != INVALID_HANDLE_VALUE); OVERLAPPED ov{};
        QVERIFY(LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov));
        QVERIFY(!backupWorld(world, backups, &result, &error)); CloseHandle(handle);
#else
        int fd = ::open(QFile::encodeName(QDir(world).filePath(".lock")).constData(), O_RDWR); QVERIFY(fd >= 0); QCOMPARE(::flock(fd, LOCK_EX | LOCK_NB), 0);
        QVERIFY(!backupWorld(world, backups, &result, &error)); ::close(fd);
#endif
        QVERIFY2(backupWorld(world, backups, &result, &error), qPrintable(error));
        QVERIFY(result.startsWith(backups)); QFile saved(QDir(result).filePath("chunk.vgc")); QVERIFY(saved.open(QIODevice::ReadOnly)); QCOMPARE(saved.readAll(), QByteArray("existing data"));
        QVERIFY(QFileInfo::exists(QDir(result).filePath(".lock")));
        QFile original(QDir(world).filePath("generator.txt")); QVERIFY(original.open(QIODevice::ReadOnly)); QCOMPARE(original.readAll(), QByteArray("leafy-3"));
        QVERIFY(!backupWorld(world, QDir(world).filePath("nested"), &result, &error));
        QVERIFY(!QFileInfo::exists(QDir(world).filePath("nested")));
    }
    void config() {
        QTemporaryDir temp; QVERIFY(temp.isValid()); QString root, error;
        DataConfig config(temp.filePath("config/launcher.json")); auto fallback = temp.filePath("default");
        QString theme, seenNotes; bool dark = false, show = false;
        QVERIFY(config.load(fallback, &root, &error, &theme, &seenNotes, &dark, &show)); QVERIFY(dark); QVERIFY(show); QCOMPARE(root, fallback); QCOMPARE(theme, QString("meadow")); QVERIFY(seenNotes.isEmpty());
        QVERIFY(!config.saveSeenNotes(fallback, "1.0.0/../unsafe", &error));
        QVERIFY(config.saveSeenNotes(fallback, "0.1.4", &error));
        QVERIFY(config.saveHiddenPrompts(fallback, {"play-picker", "backup"}, &error));
        QVERIFY(!config.saveHiddenPrompts(fallback, {"invalid/key"}, &error));
        QVERIFY(config.saveTheme(fallback, "night", &error));
        QVERIFY(config.saveAppearance(fallback, false, false, &error));
        QVERIFY(config.saveSeenNotes(fallback, "0.1.4", &error));
        QVERIFY(config.load(fallback, &root, &error, &theme, &seenNotes, &dark, &show)); QVERIFY(!dark); QVERIFY(!show);
        QVERIFY(config.load(fallback, &root, &error, &theme)); QCOMPARE(root, fallback); QCOMPARE(theme, QString("night"));
        QVERIFY(!config.saveTheme(fallback, "untrusted", &error));
        for (const QString &next : {QString("winter"), QString("cave"), QString("coast"), QString("forest"), QString("desert"), QString("night")}) {
            QVERIFY(config.saveTheme(fallback, next, &error));
            QVERIFY(config.load(fallback, &root, &error, &theme)); QCOMPARE(theme, next);
        }
        const auto selected = temp.filePath(QString::fromUtf8("данные с пробелами"));
        QVERIFY2(config.save(selected, &error), qPrintable(error)); QVERIFY(config.load(fallback, &root, &error, &theme, &seenNotes)); QCOMPARE(root, selected); QCOMPARE(theme, QString("night")); QCOMPARE(seenNotes, QString("0.1.4"));
        QVERIFY(config.load(fallback, &root, &error, &theme, &seenNotes, &dark, &show)); QVERIFY(!dark); QVERIFY(!show);
        QStringList hidden; QVERIFY(config.load(fallback, &root, &error, nullptr, nullptr, nullptr, nullptr, &hidden));
        QCOMPARE(hidden, (QStringList{"play-picker", "backup"}));
        QVERIFY(config.saveHiddenPrompts(fallback, {}, &error)); QVERIFY(config.load(fallback, &root, &error, nullptr, nullptr, nullptr, nullptr, &hidden)); QVERIFY(hidden.isEmpty());
        const auto path = temp.filePath("config/launcher.json");
        // Existing pre-appearance configurations default to visible changelog and dark mode.
        QVERIFY(writeBytes(path, R"({"version":1,"data_root":"/valid","theme":"dusk"})"));
        QVERIFY(config.load(fallback, &root, &error, &theme, &seenNotes, &dark, &show)); QVERIFY(dark); QVERIFY(show); QCOMPARE(theme, QString("dusk"));
        QVERIFY(writeBytes(path, R"({"version":1,"data_root":"/valid","dark_theme":"yes"})"));
        QVERIFY(!config.load(fallback, &root, &error)); QVERIFY(!config.saveAppearance(fallback, true, true, &error));
        QVERIFY(writeBytes(path, R"({"version":1,"data_root":"/valid","show_changelog":null})"));
        QVERIFY(!config.load(fallback, &root, &error)); QVERIFY(!config.saveAppearance(fallback, true, true, &error));
        QVERIFY(writeBytes(path, R"({"version":1,"data_root":"/valid","hidden_prompts":["bad/key"]})"));
        QVERIFY(!config.load(fallback, &root, &error)); QVERIFY(!config.saveHiddenPrompts(fallback, {}, &error));
        QVERIFY(writeBytes(path, R"({"version":1,"data_root":"/valid","seen_notes":false})"));
        QVERIFY(!config.load(fallback, &root, &error));
        QVERIFY(!config.saveSeenNotes(fallback, "0.1.4", &error));
        QVERIFY(writeBytes(path, "not-json"));
        QVERIFY(!config.load(fallback, &root, &error));
        QVERIFY(!config.save(selected, &error));
        QFile f(path); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("not-json"));
    }
    void boundsCancellationAndCorruption() {
        QTemporaryDir temp; QVector<ExtractedFile> files; QString error;
        auto data = makeZip({{"voxgie_game.exe", "abcdefgh"}, {"file", "hi"}});
        const auto path = temp.filePath("a.zip"), stage = temp.filePath("stage");
        QVERIFY(writeBytes(path, data)); ExtractionLimits lim; lim.totalBytes = 3;
        QVERIFY(!extractZipToNewStage(path, stage, &files, &error, lim)); QVERIFY(!QFileInfo::exists(stage));
        std::atomic_bool cancelled{true}; QVERIFY(!extractZipToNewStage(path, stage, &files, &error, {}, &cancelled));
        auto i = data.indexOf("abcdefgh"); QVERIFY(i >= 0); data[i] = 'z'; QVERIFY(writeBytes(path, data));
        QVERIFY(!extractZipToNewStage(path, stage, &files, &error)); QVERIFY(!QFileInfo::exists(stage));
        QVERIFY(writeBytes(path, "not a zip")); QVERIFY(!extractZipToNewStage(path, stage, &files, &error));
    }
};
QTEST_GUILESS_MAIN(Tests)
#include "test_archive.moc"
