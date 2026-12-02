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
void GameProcess::releaseLocks() { worldLock_.reset(); verified_.reset(); }
bool GameProcess::start(std::shared_ptr<VerifiedInstall> verified, const QString &world, const QString &settings, QString *error) {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (busy() || verified_ || !verified || verified->executable.isEmpty()) return fail(QStringLiteral("Игра уже запущена или версия не проверена"));
    if (!QDir::isAbsolutePath(world) || !QDir::isAbsolutePath(settings) ||
        !ensureDataDirectory(world) || !ensureDataDirectory(QFileInfo(settings).absolutePath()))
        return fail(QStringLiteral("Небезопасный путь мира или настроек"));
    const QFileInfo settingsInfo(settings);
    if ((settingsInfo.exists() || settingsInfo.isSymLink()) && (!safeExistingDataPath(settings) || !settingsInfo.isFile()))
        return fail(QStringLiteral("Файл настроек недоступен или является ссылкой"));
    const auto canonical = QFileInfo(world).canonicalFilePath();
    if (canonical.isEmpty()) return fail(QStringLiteral("Каталог мира недоступен"));
    auto lock = std::make_unique<QLockFile>(canonical + QStringLiteral(".launcher.lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) return fail(QStringLiteral("Этот мир уже используется другим экземпляром лаунчера"));
    verified_ = std::move(verified); worldLock_ = std::move(lock);
    process_.setWorkingDirectory(QFileInfo(verified_->executable).absolutePath());
    process_.setProgram(verified_->executable);
    process_.setArguments({QStringLiteral("--world"), canonical, QStringLiteral("--settings"), QDir::cleanPath(settings)});
    errorTail_.clear(); process_.setStandardOutputFile(QProcess::nullDevice());
    process_.start();
    if (error) error->clear();
    return true;
}
