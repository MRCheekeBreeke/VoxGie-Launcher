// Explicit, network-independent consumer of a real release archive downloaded
// separately by CI. Not registered with CTest; regular tests remain offline.
#include "installstore.h"
#include "worldbackup.h"
#include "gamepath.h"
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTextStream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream err(stderr);
    const auto args = app.arguments();
    if ((args.size() != 5 && (args.size() != 6 || args[5] != "--install-only")) || !isSupportedGameTag(args[4])) { err << "Usage: real_game_smoke <zip> <sha256:digest> <size> <checked-tag>\n"; return 1; }
    bool validSize = false; const auto size = args[3].toLongLong(&validSize);
    if (!validSize) { err << "Invalid size\n"; return 1; }
    QTemporaryDir temp(QDir::temp().filePath("VoxGie Smoke XXXXXX"));
    if (!temp.isValid()) { err << "Cannot create temporary directory\n"; return 1; }
    Release r; r.tag = args[4]; r.name = "VoxGie " + r.tag; r.prerelease = true;
    r.published = QDateTime::currentDateTimeUtc();
    Asset a; a.name = "VoxGie-" + r.tag + "-windows-x64.zip"; a.size = size; a.digest = args[2];
    a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie/releases/download/" + r.tag + "/" + a.name);
    r.assets = {a}; auto store = InstallStore::portable(temp.filePath("launcher")); QString error;
    if (a.digest.isEmpty() || !store.install(r, QFileInfo(args[1]).absoluteFilePath(), &error)) { err << "Installation failed: " << error << '\n'; return 2; }
    auto lease = store.acquireVerified(r.tag, &error);
    if (!lease) { err << "Verification failed: " << error << '\n'; return 3; }
    if (args.size() == 6) {
        lease.reset();
        if (!store.install(r, QFileInfo(args[1]).absoluteFilePath(), &error) || !store.verify(r.tag, nullptr, &error)) {
            err << "Real release reinstallation failed: " << error << '\n'; return 15;
        }
        QTextStream(stdout) << "Real release archive installation, reinstallation and verification passed; launch not tested.\n"; return 0;
    }
    const auto world = temp.filePath(QString::fromUtf8("данные/worlds/world with spaces"));
    const auto settings = temp.filePath(QString::fromUtf8("данные/profiles/settings.cfg"));
    const auto screenshot = temp.filePath("screen.ppm");
    if (!QDir().mkpath(world) || !QDir().mkpath(QFileInfo(settings).absolutePath())) return 4;
    QFile marker(QDir(world).filePath("sentinel.txt"));
    if (!marker.open(QIODevice::WriteOnly) || marker.write("preserve") != 8) return 4;
    marker.close();
    for (int iteration = 0; iteration < 2; ++iteration) {
        GamePaths paths; QString gameWorld, gameSettings;
        if (!paths.prepare(world, settings, &gameWorld, &gameSettings, &error)) { err << "Cannot map data paths: " << error << '\n'; return 16; }
        QProcess game; auto env = QProcessEnvironment::systemEnvironment(); env.insert("SDL_VIDEODRIVER", "dummy");
        game.setProcessEnvironment(env); game.setWorkingDirectory(QFileInfo(lease->executable).absolutePath());
        game.start(lease->executable, {"--world", gameWorld, "--settings", gameSettings, "--smoke", screenshot, "--smoke-seconds", "5"});
        if (!game.waitForStarted(15000)) { err << "Cannot start game: " << game.errorString() << '\n'; return 5; }
        if (iteration == 0) {
            QByteArray output; QElapsedTimer timer; timer.start();
            while (!output.contains("LOCAL SERVER PORT ") && timer.elapsed() < 60000 && game.state() != QProcess::NotRunning) {
                game.waitForReadyRead(200); output += game.readAllStandardOutput();
            }
            if (!output.contains("LOCAL SERVER PORT ")) {
                const auto state = game.state();
                if (state != QProcess::NotRunning) { game.kill(); game.waitForFinished(); }
                err << "World server did not start: stdout=" << output << " stderr=" << game.readAllStandardError() << " exit=" << game.exitCode() << '\n'; return 11;
            }
            QString created;
            if (backupWorld(world, temp.filePath("data/backups"), &created, &error)) {
                game.kill(); game.waitForFinished(); err << "Backup unexpectedly succeeded while game was using world\n"; return 12;
            }
        }
        if (!game.waitForFinished(90000)) { game.kill(); game.waitForFinished(); err << "Game timed out\n"; return 6; }
        if (game.exitStatus() != QProcess::NormalExit || game.exitCode() != 0 || !QFileInfo::exists(screenshot)) {
            err << "Game smoke failed, exit " << game.exitCode() << ": " << game.readAllStandardError() << '\n'; return 7;
        }
        if (!QFileInfo::exists(QDir(world).filePath(".lock"))) { err << "Game did not use the selected world\n"; return 8; }
        if (!marker.open(QIODevice::ReadOnly) || marker.readAll() != "preserve") { err << "World sentinel changed\n"; return 9; }
        marker.close();
    }
    QString backup;
    if (!backupWorld(world, temp.filePath("data/backups"), &backup, &error)) { err << "Closed-world backup failed: " << error << '\n'; return 13; }
    QFile saved(QDir(backup).filePath("sentinel.txt"));
    if (!saved.open(QIODevice::ReadOnly) || saved.readAll() != "preserve") { err << "Backup content mismatch\n"; return 14; }
    lease.reset(); QString exe;
    if (!store.verify(r.tag, &exe, &error)) { err << "Post-run verification failed: " << error << '\n'; return 10; }
    QTextStream(stdout) << "Real release installation, two offline smoke launches, world lock and backup passed.\n";
    return 0;
}
