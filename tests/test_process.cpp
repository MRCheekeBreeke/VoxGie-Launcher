#include "gameprocess.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
class ProcessTests : public QObject {
    Q_OBJECT
private slots:
    void exactArgumentsAndLock() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto bin = root.filePath(QString::fromUtf8("test bin/игра")); QVERIFY(QDir().mkpath(QFileInfo(bin).absolutePath()));
#ifdef Q_OS_WIN
        const auto exe = bin + ".exe";
#else
        const auto exe = bin;
#endif
        QVERIFY(QFile::copy(QStringLiteral(FAKE_GAME_PATH), exe));
#ifndef Q_OS_WIN
        QVERIFY(QFile::setPermissions(exe, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
#endif
        auto lease = std::make_shared<VerifiedInstall>(); lease->executable = exe; lease->tag = "0.0.6";
        const auto worlds = root.filePath(QString::fromUtf8("worlds/мой каталог"));
        const auto world = QDir(worlds).filePath("default");
        const auto settings = root.filePath(QString::fromUtf8("профили/settings.cfg"));
        QVERIFY(QDir().mkpath(world)); QFile sentinel(QDir(world).filePath("sentinel")); QVERIFY(sentinel.open(QIODevice::WriteOnly)); sentinel.write("preserve"); sentinel.close();
        GameProcess first, second; QSignalSpy started(&first, &GameProcess::started); QSignalSpy finished(&first, &GameProcess::finished); QSignalSpy failed(&first, &GameProcess::failed);
        QString error; QVERIFY2(first.start(lease, worlds, settings, &error), qPrintable(error));
        QTRY_COMPARE(started.size(), 1); QVERIFY(!second.start(lease, worlds, settings, &error)); QVERIFY(error.contains(QStringLiteral("мир")));
        QTRY_VERIFY(QFileInfo::exists(settings)); QFile result(settings); QVERIFY(result.open(QIODevice::ReadOnly));
        auto args = QJsonDocument::fromJson(result.readAll()).array(); QCOMPARE(args.size(), 4);
        QCOMPARE(args[0].toString(), QString("--world")); QCOMPARE(args[2].toString(), QString("--settings"));
#ifdef Q_OS_WIN
        const auto mappedWorld = args[1].toString(); const auto mappedSettings = args[3].toString();
        for (const auto &arg : {mappedWorld, mappedSettings}) for (auto c : arg) QVERIFY(c.unicode() < 128);
        QFile mappedSentinel(QDir(mappedWorld).filePath("sentinel")); QVERIFY(mappedSentinel.open(QIODevice::ReadOnly)); QCOMPARE(mappedSentinel.readAll(), QByteArray("preserve")); mappedSentinel.close();
        QVERIFY(QFileInfo::exists(mappedSettings));
#else
        QCOMPARE(args[1].toString(), QFileInfo(world).canonicalFilePath()); QCOMPARE(args[3].toString(), QDir::cleanPath(settings));
#endif
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000); QCOMPARE(finished[0][0].toInt(), 17); QVERIFY(!finished[0][1].toBool()); QCOMPARE(failed.size(), 0);
#ifdef Q_OS_WIN
        QVERIFY(!QFileInfo::exists(mappedWorld));
#endif
        QVERIFY(sentinel.open(QIODevice::ReadOnly)); QCOMPARE(sentinel.readAll(), QByteArray("preserve"));
    }
    void worldPickerArgumentsAndPreservation() {
        QTemporaryDir root; QVERIFY(root.isValid());
#ifdef Q_OS_WIN
        const auto exe = root.filePath("fake.exe");
#else
        const auto exe = root.filePath("fake");
#endif
        QVERIFY(QFile::copy(QStringLiteral(FAKE_GAME_PATH), exe));
#ifndef Q_OS_WIN
        QVERIFY(QFile::setPermissions(exe, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
#endif
        const auto catalog = root.filePath(QString::fromUtf8("миры/version"));
        const auto original = QDir(catalog).filePath("default/sentinel");
        const auto other = QDir(catalog).filePath("my-world/sentinel");
        QVERIFY(QDir().mkpath(QFileInfo(original).absolutePath())); QVERIFY(QDir().mkpath(QFileInfo(other).absolutePath()));
        for (const auto &path : {original, other}) { QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly)); QCOMPARE(f.write("untouched"), 9); }
        for (const auto &tag : {QStringLiteral("0.0.7"), QStringLiteral("0.0.8")}) {
            auto lease = std::make_shared<VerifiedInstall>(); lease->executable = exe; lease->tag = tag;
            const auto settings = root.filePath("settings/" + tag); GameProcess game; QSignalSpy finished(&game, &GameProcess::finished); QString error;
            QVERIFY2(game.start(lease, catalog, settings, &error), qPrintable(error));
            QTRY_VERIFY(QFileInfo::exists(settings)); QFile output(settings); QVERIFY(output.open(QIODevice::ReadOnly));
            const auto args = QJsonDocument::fromJson(output.readAll()).array(); QCOMPARE(args.size(), 4);
            QCOMPARE(args[0].toString(), QString("--worlds-dir"));
#ifdef Q_OS_WIN
            for (auto c : args[1].toString()) QVERIFY(c.unicode() < 128);
            QFile mapped(QDir(args[1].toString()).filePath("default/sentinel")); QVERIFY(mapped.open(QIODevice::ReadOnly)); QCOMPARE(mapped.readAll(), QByteArray("untouched"));
#else
            QCOMPARE(args[1].toString(), QFileInfo(catalog).canonicalFilePath());
#endif
            QCOMPARE(args[2].toString(), QString("--settings")); QVERIFY(!args.contains("--world"));
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000); QCOMPARE(finished[0][0].toInt(), 17);
        }
        for (const auto &path : {original, other}) { QFile f(path); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("untouched")); }
    }
    void failedStart() {
        QTemporaryDir root; auto lease = std::make_shared<VerifiedInstall>(); lease->executable = root.filePath("missing.exe");
        GameProcess game; QSignalSpy failed(&game, &GameProcess::failed); QString error;
        QVERIFY(game.start(lease, root.filePath("world"), root.filePath("settings/config"), &error)); QTRY_COMPARE(failed.size(), 1);
    }
};
QTEST_GUILESS_MAIN(ProcessTests)
#include "test_process.moc"
