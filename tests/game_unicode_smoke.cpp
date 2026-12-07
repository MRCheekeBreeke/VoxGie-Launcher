// Run separately with the 0.0.7 headless game fixture built from pinned sources.
#include "gamepath.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTextStream>
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv); QTextStream err(stderr);
    if (app.arguments().size() != 2) return 1;
    QTemporaryDir temp; if (!temp.isValid()) return 2;
    const auto root = temp.filePath(QString::fromUtf8("данные игрока"));
    const auto world = QDir(root).filePath("worlds"), profile = QDir(root).filePath("profiles");
    if (!QDir().mkpath(QDir(world).filePath("default")) || !QDir().mkpath(profile)) return 3;
    QFile sentinel(QDir(world).filePath("default/sentinel")); if (!sentinel.open(QIODevice::WriteOnly) || sentinel.write("untouched") != 9) return 4; sentinel.close();
    QString gw, gs, error; GamePaths paths;
    if (!paths.prepare(world, QDir(profile).filePath("settings.cfg"), &gw, &gs, &error)) { err << error << '\n'; return 5; }
    QProcess game; auto env = QProcessEnvironment::systemEnvironment(); env.insert("SDL_VIDEODRIVER", "dummy"); game.setProcessEnvironment(env);
    game.setWorkingDirectory(QFileInfo(app.arguments()[1]).absolutePath());
    game.start(app.arguments()[1], {"--no-session-log", "--worlds-dir", gw, "--settings", gs,
        "--worlds-smoke", "--smoke-seconds", "3", "--smoke", QDir(QFileInfo(gs).absolutePath()).filePath("screen.ppm")});
    if (!game.waitForStarted(15000) || !game.waitForFinished(90000)) { game.kill(); game.waitForFinished(); err << "Game timed out or failed to start: " << game.errorString() << '\n'; return 6; }
    const auto output = game.readAllStandardOutput();
    if (game.exitStatus() != QProcess::NormalExit || game.exitCode() != 0 || !output.contains("WORLDS SMOKE OK")) { err << "Game failed: " << output << '\n' << game.readAllStandardError() << '\n'; return 7; }
    if (!QFileInfo::exists(QDir(profile).filePath("settings.cfg")) || !QFileInfo::exists(QDir(profile).filePath("screen.ppm"))) { err << "Missing profile or screenshot in original path\n"; return 8; }
    const auto dirs = QDir(world).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    bool created = false; for (const auto &dir : dirs) if (dir != "default" && QFileInfo::exists(QDir(world).filePath(dir + "/world.cfg"))) created = true;
    if (!created || !sentinel.open(QIODevice::ReadOnly) || sentinel.readAll() != "untouched") { err << "Missing created world or original altered\n"; return 9; }
    QTextStream(stdout) << "0.0.7 headless menu created a world in Unicode directory and preserved the old one.\n";
    return 0;
}
