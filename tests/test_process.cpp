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
        auto lease = std::make_shared<VerifiedInstall>(); lease->executable = exe; lease->tag = "test";
        const auto world = root.filePath(QString::fromUtf8("worlds/мой мир"));
        const auto settings = root.filePath(QString::fromUtf8("profiles/настройки.json"));
        QVERIFY(QDir().mkpath(world)); QFile sentinel(QDir(world).filePath("sentinel")); QVERIFY(sentinel.open(QIODevice::WriteOnly)); sentinel.write("preserve"); sentinel.close();
        GameProcess first, second; QSignalSpy started(&first, &GameProcess::started); QSignalSpy finished(&first, &GameProcess::finished); QSignalSpy failed(&first, &GameProcess::failed);
        QString error; QVERIFY2(first.start(lease, world, settings, &error), qPrintable(error));
        QTRY_COMPARE(started.size(), 1); QVERIFY(!second.start(lease, world, settings, &error)); QVERIFY(error.contains(QStringLiteral("мир")));
        QTRY_VERIFY(QFileInfo::exists(settings)); QFile result(settings); QVERIFY(result.open(QIODevice::ReadOnly));
        auto args = QJsonDocument::fromJson(result.readAll()).array(); QCOMPARE(args.size(), 4);
        QCOMPARE(args[0].toString(), QString("--world")); QCOMPARE(args[1].toString(), QFileInfo(world).canonicalFilePath());
        QCOMPARE(args[2].toString(), QString("--settings")); QCOMPARE(args[3].toString(), QDir::cleanPath(settings));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000); QCOMPARE(finished[0][0].toInt(), 17); QVERIFY(!finished[0][1].toBool()); QCOMPARE(failed.size(), 0);
        QVERIFY(sentinel.open(QIODevice::ReadOnly)); QCOMPARE(sentinel.readAll(), QByteArray("preserve"));
    }
    void failedStart() {
        QTemporaryDir root; auto lease = std::make_shared<VerifiedInstall>(); lease->executable = root.filePath("missing.exe");
        GameProcess game; QSignalSpy failed(&game, &GameProcess::failed); QString error;
        QVERIFY(game.start(lease, root.filePath("world"), root.filePath("settings/config"), &error)); QTRY_COMPARE(failed.size(), 1);
    }
};
QTEST_GUILESS_MAIN(ProcessTests)
#include "test_process.moc"
