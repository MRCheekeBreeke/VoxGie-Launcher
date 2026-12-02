// Explicit, network-independent consumer of a real release archive downloaded
// separately by CI. Not registered with CTest; regular tests remain offline.
#include "installstore.h"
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
    if (args.size() != 4) { err << "Usage: real_game_smoke <zip> <sha256:digest> <size>\n"; return 1; }
    bool validSize = false; const auto size = args[3].toLongLong(&validSize);
    if (!validSize) { err << "Invalid size\n"; return 1; }
    QTemporaryDir temp(QDir::temp().filePath("VoxGie Smoke XXXXXX"));
    if (!temp.isValid()) { err << "Cannot create temporary directory\n"; return 1; }
    Release r; r.tag = "0.0.3a"; r.name = "VoxGie 0.0.3a"; r.prerelease = true;
    r.published = QDateTime::currentDateTimeUtc();
    Asset a; a.name = "VoxGie-0.0.3a-windows-x64.zip"; a.size = size; a.digest = args[2];
    a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie/releases/download/0.0.3a/VoxGie-0.0.3a-windows-x64.zip");
    r.assets = {a}; InstallStore store(temp.filePath("data/games")); QString error;
    if (a.digest.isEmpty() || !store.install(r, QFileInfo(args[1]).absoluteFilePath(), &error)) { err << "Installation failed: " << error << '\n'; return 2; }
    auto lease = store.acquireVerified(r.tag, &error);
    if (!lease) { err << "Verification failed: " << error << '\n'; return 3; }
    const auto world = temp.filePath("data/worlds/world with spaces");
    const auto settings = temp.filePath("data/profiles/settings.cfg");
    const auto screenshot = temp.filePath("screen.ppm");
    if (!QDir().mkpath(world) || !QDir().mkpath(QFileInfo(settings).absolutePath())) return 4;
    QFile marker(QDir(world).filePath("sentinel.txt"));
    if (!marker.open(QIODevice::WriteOnly) || marker.write("preserve") != 8) return 4;
    marker.close();
    for (int iteration = 0; iteration < 2; ++iteration) {
        QProcess game; auto env = QProcessEnvironment::systemEnvironment(); env.insert("SDL_VIDEODRIVER", "dummy");
        game.setProcessEnvironment(env); game.setWorkingDirectory(QFileInfo(lease->executable).absolutePath());
        game.start(lease->executable, {"--world", world, "--settings", settings, "--smoke", screenshot, "--smoke-seconds", "5"});
        if (!game.waitForStarted(15000)) { err << "Cannot start game: " << game.errorString() << '\n'; return 5; }
        if (!game.waitForFinished(90000)) { game.kill(); game.waitForFinished(); err << "Game timed out\n"; return 6; }
        if (game.exitStatus() != QProcess::NormalExit || game.exitCode() != 0 || !QFileInfo::exists(screenshot)) {
            err << "Game smoke failed, exit " << game.exitCode() << ": " << game.readAllStandardError() << '\n'; return 7;
        }
        if (!QFileInfo::exists(QDir(world).filePath(".lock"))) { err << "Game did not use the selected world\n"; return 8; }
        if (!marker.open(QIODevice::ReadOnly) || marker.readAll() != "preserve") { err << "World sentinel changed\n"; return 9; }
        marker.close();
    }
    lease.reset(); QString exe;
    if (!store.verify(r.tag, &exe, &error)) { err << "Post-run verification failed: " << error << '\n'; return 10; }
    QTextStream(stdout) << "Real release installation, PE verification and two offline smoke launches passed.\n";
    return 0;
}
