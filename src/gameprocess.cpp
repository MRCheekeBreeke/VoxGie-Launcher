#include "gameprocess.h"
#include <QDir>
#include <QFileInfo>
GameProcess::GameProcess(QObject *parent) : QObject(parent) {
    connect(&process_, &QProcess::started, this, &GameProcess::started);
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        errorTail_ += process_.readAllStandardError();
        if (errorTail_.size() > 4096) errorTail_ = errorTail_.right(4096);
    });
    connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, QProcess::ExitStatus status) {
        errorTail_ += process_.readAllStandardError();
        if (errorTail_.size() > 4096) errorTail_ = errorTail_.right(4096);
        const auto details = QString::fromLocal8Bit(errorTail_).trimmed();
        releaseLocks(); emit finished(code, status == QProcess::CrashExit, details);
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) { const auto message = process_.errorString(); releaseLocks(); emit failed(message); }
    });
}
void GameProcess::releaseLocks() { paths_.reset(); worldLock_.reset(); verified_.reset(); }
bool GameProcess::start(std::shared_ptr<VerifiedInstall> verified, const QString &worldsRoot, const QString &settings, QString *error) {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (busy() || verified_ || !verified || verified->executable.isEmpty()) return fail(QStringLiteral("Игра уже запущена или версия не проверена"));
    const bool legacy = usesLegacySingleWorld(verified->tag);
    const auto world = legacy ? QDir(worldsRoot).filePath(QStringLiteral("default")) : worldsRoot;
    if (!QDir::isAbsolutePath(worldsRoot) || !QDir::isAbsolutePath(settings) ||
        !ensureDataDirectory(world) || !ensureDataDirectory(QFileInfo(settings).absolutePath()))
        return fail(QStringLiteral("Небезопасный путь мира или настроек"));
    const QFileInfo settingsInfo(settings);
    if ((settingsInfo.exists() || settingsInfo.isSymLink()) && (!safeExistingDataPath(settings) || !settingsInfo.isFile()))
        return fail(QStringLiteral("Файл настроек недоступен или является ссылкой"));
    const auto canonical = QFileInfo(world).canonicalFilePath();
    if (canonical.isEmpty()) return fail(QStringLiteral("Каталог мира недоступен"));
    auto lock = std::make_unique<QLockFile>(canonical + QStringLiteral(".launcher.lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) return fail(QStringLiteral("Мир или каталог миров уже используется другим экземпляром лаунчера"));
    auto paths = std::make_unique<GamePaths>(); QString gameWorld, gameSettings;
    if (!paths->prepare(canonical, QDir::cleanPath(settings), &gameWorld, &gameSettings, error)) return false;
    verified_ = std::move(verified); worldLock_ = std::move(lock); paths_ = std::move(paths);
    process_.setWorkingDirectory(QFileInfo(verified_->executable).absolutePath());
    process_.setProgram(verified_->executable);
    // 0.0.7's manager needs the parent catalog, not --world, which skips its picker.
    // Unverified future versions use the same non-forcing contract with a warning.
    process_.setArguments({legacy ? QStringLiteral("--world") : QStringLiteral("--worlds-dir"), gameWorld,
                           QStringLiteral("--settings"), gameSettings});
    errorTail_.clear(); process_.setStandardOutputFile(QProcess::nullDevice());
    process_.start();
    if (error) error->clear();
    return true;
}
