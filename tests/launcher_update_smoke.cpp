// Windows CI: exercise the real packaged EXE, full ZIP extraction, bootstrap
// handoff and preservation of adjacent game data. Not part of offline CTest.
#include "selfupdate.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTextStream>
#include <iterator>
#include <windows.h>
#include <tlhelp32.h>

static DWORD findProcess(const QString &path) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W item{}; item.dwSize = sizeof(item); DWORD found = 0;
    if (Process32FirstW(snapshot, &item)) do {
        if (_wcsicmp(item.szExeFile, L"VoxGieLauncher.exe") != 0) continue;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, item.th32ProcessID);
        if (!h) continue;
        wchar_t name[32768]; DWORD len = DWORD(std::size(name));
        if (QueryFullProcessImageNameW(h, 0, name, &len) &&
            QDir::cleanPath(QString::fromWCharArray(name, int(len))).compare(QDir::cleanPath(path), Qt::CaseInsensitive) == 0)
            found = item.th32ProcessID;
        CloseHandle(h); if (found) break;
    } while (Process32NextW(snapshot, &item));
    CloseHandle(snapshot); return found;
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv); QTextStream out(stderr);
    auto args = app.arguments(); if (args.size() != 4) { out << "Usage: zip package-root sha256\n"; return 1; }
    const auto zip = QFileInfo(args[1]).absoluteFilePath(), root = QFileInfo(args[2]).absoluteFilePath();
    QFile input(zip); if (!input.open(QIODevice::ReadOnly)) return 2;
    const auto bytes = input.size(); input.close();
    Release r; r.tag = "99.0.0"; Asset a; a.name = "VoxGie-Launcher-99.0.0-windows-x64.zip";
    a.url = QUrl("https://github.com/MRCheekeBreeke/VoxGie-Launcher/releases/download/99.0.0/" + a.name);
    a.size = bytes; a.digest = "sha256:" + args[3]; r.assets = {a};
    const auto sentinel = QDir(root).filePath("versions/keep/world.dat");
    if (!QDir().mkpath(QFileInfo(sentinel).absolutePath())) return 3;
    QFile world(sentinel); if (!world.open(QIODevice::WriteOnly) || world.write("untouched") != 9) return 3; world.close();
    QString error; if (!SelfUpdate::install(root, r, zip, &error)) { out << "Install: " << error << '\n'; return 4; }
    const auto newExe = SelfUpdate::currentExecutable(root, &error);
    if (newExe.isEmpty()) { out << "Verify: " << error << '\n'; return 5; }
    QTemporaryDir data; if (!data.isValid()) return 6;
    QProcess original; auto env = QProcessEnvironment::systemEnvironment(); env.insert("LOCALAPPDATA", data.path()); original.setProcessEnvironment(env);
    original.setWorkingDirectory(root); original.start(QDir(root).filePath("VoxGieLauncher.exe"));
    if (!original.waitForStarted(15000) || !original.waitForFinished(45000) || original.exitStatus() != QProcess::NormalExit || original.exitCode() != 0) {
        original.kill(); original.waitForFinished(); out << "Original launcher did not hand off cleanly\n"; return 7;
    }
    const DWORD child = findProcess(newExe);
    if (!child) { out << "Updated launcher process was not found\n"; return 8; }
    HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, child);
    if (!h) return 9;
    TerminateProcess(h, 0); WaitForSingleObject(h, 10000); CloseHandle(h);
    if (!world.open(QIODevice::ReadOnly) || world.readAll() != "untouched") return 10;
    if (!SelfUpdate::rollback(root, newExe, &error) || !SelfUpdate::currentExecutable(root, &error).isEmpty()) return 11;
    QTextStream(stdout) << "Real packaged launcher update and bootstrap passed; game data preserved.\n";
    return 0;
}
