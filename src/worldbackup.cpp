#include "worldbackup.h"
#include "installstore.h"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QUuid>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
namespace {
class GameWorldLock {
public:
    explicit GameWorldLock(const QString &file) {
#ifdef Q_OS_WIN
        handle_ = CreateFileW(reinterpret_cast<LPCWSTR>(file.utf16()), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED ov{}; locked_ = LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov);
        }
#else
        fd_ = ::open(QFile::encodeName(file).constData(), O_RDWR | O_NOFOLLOW);
        if (fd_ >= 0) locked_ = (::flock(fd_, LOCK_EX | LOCK_NB) == 0);
#endif
    }
    ~GameWorldLock() {
#ifdef Q_OS_WIN
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
#else
        if (fd_ >= 0) ::close(fd_);
#endif
    }
    bool locked() const { return locked_; }
private:
    bool locked_ = false;
#ifdef Q_OS_WIN
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};
}
bool backupWorld(const QString &world, const QString &backupParent, QString *created, QString *error, const std::atomic_bool *cancel) {
    auto fail = [error](const QString &e) { if (error) *error = e; return false; };
    if (!QDir::isAbsolutePath(world) || !safeExistingDataPath(world) || !QFileInfo(world).isDir())
        return fail(QStringLiteral("Мир отсутствует или является ссылкой"));
    const auto source = QFileInfo(world).canonicalFilePath();
    if (!QDir::isAbsolutePath(backupParent)) return fail(QStringLiteral("Каталог резервных копий недоступен"));
    const auto requested = QDir::cleanPath(QFileInfo(backupParent).absoluteFilePath());
#ifdef Q_OS_WIN
    const auto sensitivity = Qt::CaseInsensitive;
#else
    const auto sensitivity = Qt::CaseSensitive;
#endif
    if (requested.compare(source, sensitivity) == 0 || requested.startsWith(source + '/', sensitivity))
        return fail(QStringLiteral("Резервная копия не может находиться внутри мира"));
    if (!ensureDataDirectory(requested)) return fail(QStringLiteral("Каталог резервных копий недоступен"));
    const auto parent = QFileInfo(requested).canonicalFilePath();
    if (parent.compare(source, sensitivity) == 0 || parent.startsWith(source + '/', sensitivity))
        return fail(QStringLiteral("Резервная копия не может находиться внутри мира"));
    QLockFile launcherLock(source + ".launcher.lock"); launcherLock.setStaleLockTime(0);
    if (!launcherLock.tryLock()) return fail(QStringLiteral("Мир уже используется лаунчером"));
    // Never create .lock in the source: 0.0.3a uses its existence to distinguish
    // old worlds from new ones. A world without it has not been opened by the game.
    const auto lockPath = QDir(source).filePath(".lock");
    if (!safeExistingDataPath(lockPath) || !QFileInfo(lockPath).isFile()) return fail(QStringLiteral("Нет файла блокировки игры; копирование отменено"));
    GameWorldLock native(lockPath);
    if (!native.locked()) return fail(QStringLiteral("Мир занят игрой или сервером"));
    const auto uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto stage = QDir(parent).filePath(".partial-" + uuid);
    const auto destination = QDir(parent).filePath(QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss") + "-" + uuid);
    if (!QDir(parent).mkdir(QFileInfo(stage).fileName())) return fail(QStringLiteral("Не удалось создать каталог копии"));
    struct Cleanup { QString path; bool keep = false; ~Cleanup() { if (!keep) QDir(path).removeRecursively(); } } cleanup{stage};
    QDirIterator it(source, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    qint64 total = 0; int count = 0;
    while (it.hasNext()) {
        if (cancel && cancel->load()) return fail(QStringLiteral("Резервное копирование отменено"));
        const auto path = it.next(); const auto info = it.fileInfo();
        if (!safeExistingDataPath(path) || ++count > 100000) return fail(QStringLiteral("Ссылка или слишком много файлов в мире"));
        const auto relative = QDir(source).relativeFilePath(path);
        const auto dest = QDir(stage).filePath(relative);
        if (info.isDir()) { if (!ensureDataDirectory(dest)) return fail(QStringLiteral("Ошибка создания каталога копии")); continue; }
        if (!info.isFile() || info.size() < 0 || info.size() > 100LL * 1024 * 1024 * 1024 - total)
            return fail(QStringLiteral("Недопустимый файл или слишком большой мир"));
        total += info.size();
        if (!ensureDataDirectory(QFileInfo(dest).absolutePath())) return fail(QStringLiteral("Ошибка создания каталога копии"));
        QFile out(dest); if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось создать файл копии"));
        if (relative == ".lock") { out.close(); continue; }
        QFile in(path); if (!in.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Не удалось прочитать файл мира"));
        qint64 copied = 0;
        while (!in.atEnd()) {
            if (cancel && cancel->load()) return fail(QStringLiteral("Резервное копирование отменено"));
            auto data = in.read(128 * 1024);
            if (data.isEmpty() && in.error() != QFile::NoError) return fail(QStringLiteral("Ошибка чтения мира"));
            if (out.write(data) != data.size()) return fail(QStringLiteral("Ошибка записи копии"));
            copied += data.size(); if (copied > info.size()) return fail(QStringLiteral("Файл мира изменился во время копирования"));
        }
        if (copied != info.size() || !out.flush()) return fail(QStringLiteral("Неполная резервная копия"));
    }
    if (cancel && cancel->load()) return fail(QStringLiteral("Резервное копирование отменено"));
    if (!QDir().rename(stage, destination)) return fail(QStringLiteral("Не удалось завершить резервную копию"));
    cleanup.keep = true; if (created) *created = destination; if (error) error->clear(); return true;
}
