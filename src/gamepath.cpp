#include "gamepath.h"
#include <QDir>
#include <QFileInfo>
#ifdef Q_OS_WIN
#include <windows.h>
#include <array>
#endif

namespace {
bool ascii(const QString &s) { for (auto c : s) if (c.unicode() > 127) return false; return true; }
}
GamePaths::GamePaths() = default;
GamePaths::~GamePaths() {
#ifdef Q_OS_WIN
    for (auto it = mappings_.rbegin(); it != mappings_.rend(); ++it)
        DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM,
                         reinterpret_cast<LPCWSTR>(it->device.utf16()), reinterpret_cast<LPCWSTR>(it->target.utf16()));
#endif
}
#ifdef Q_OS_WIN
bool GamePaths::mapDirectory(const QString &path, QString *alias, QString *error) {
    // Only map a canonical, existing directory. Never replace an existing drive.
    const auto canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty() || !QFileInfo(canonical).isDir()) {
        if (error) *error = QStringLiteral("Не удалось создать временный путь к каталогу данных."); return false;
    }
    const auto target = canonical.startsWith("//")
        ? QStringLiteral("\\??\\UNC\\") + QDir::toNativeSeparators(canonical.mid(2))
        : QStringLiteral("\\??\\") + QDir::toNativeSeparators(canonical);
    // Serialize reservations by cooperating launchers; a crashed owner is safe to recover.
    struct ReservationMutex {
        HANDLE h = CreateMutexW(nullptr, FALSE, L"Local\\VoxGieLauncherDriveMappings-v1");
        bool locked = false;
        ~ReservationMutex() { if (locked) ReleaseMutex(h); if (h) CloseHandle(h); }
    } mutex;
    if (!mutex.h) { if (error) *error = QStringLiteral("Не удалось занять временный путь к данным."); return false; }
    const auto waited = WaitForSingleObject(mutex.h, 10000);
    mutex.locked = waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED;
    if (!mutex.locked) { if (error) *error = QStringLiteral("Не удалось занять временный путь к данным."); return false; }
    for (QChar letter = 'Z'; letter >= 'D'; letter = QChar(letter.unicode() - 1)) {
        const QString device = QString(letter) + QLatin1Char(':');
        std::array<wchar_t, 32768> buffer{};
        if (QueryDosDeviceW(reinterpret_cast<LPCWSTR>(device.utf16()), buffer.data(), DWORD(buffer.size())) || GetLastError() != ERROR_FILE_NOT_FOUND) continue;
        if (!DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, reinterpret_cast<LPCWSTR>(device.utf16()), reinterpret_cast<LPCWSTR>(target.utf16()))) continue;
        mappings_.push_back({device, target});
        buffer.fill(0);
        const auto count = QueryDosDeviceW(reinterpret_cast<LPCWSTR>(device.utf16()), buffer.data(), DWORD(buffer.size()));
        const auto top = QString::fromWCharArray(buffer.data());
        const auto next = top.size() + 1;
        if (!count || top.compare(target, Qt::CaseInsensitive) != 0 || next >= int(buffer.size()) || buffer[size_t(next)] != L'\0') {
            if (error) *error = QStringLiteral("Буква временного диска была занята; запуск отменён."); return false;
        }
        // Verify the mapping really names the same directory, not another device.
        const auto mapped = device + QLatin1Char('/');
        HANDLE a = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(canonical).utf16()), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        HANDLE b = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(mapped).utf16()), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        BY_HANDLE_FILE_INFORMATION ai{}, bi{};
        const bool same = a != INVALID_HANDLE_VALUE && b != INVALID_HANDLE_VALUE && GetFileInformationByHandle(a, &ai) && GetFileInformationByHandle(b, &bi) && ai.dwVolumeSerialNumber == bi.dwVolumeSerialNumber && ai.nFileIndexHigh == bi.nFileIndexHigh && ai.nFileIndexLow == bi.nFileIndexLow;
        if (a != INVALID_HANDLE_VALUE) CloseHandle(a); if (b != INVALID_HANDLE_VALUE) CloseHandle(b);
        if (!same) { if (error) *error = QStringLiteral("Не удалось проверить временный путь к данным; запуск отменён."); return false; }
        *alias = mapped; return true;
    }
    if (error) *error = QStringLiteral("Нет свободной буквы диска для совместимости с путём данных. Освободите букву диска и повторите запуск.");
    return false;
}
#endif
bool GamePaths::prepare(const QString &world, const QString &settings, QString *gameWorld, QString *gameSettings, QString *error) {
    *gameWorld = world; *gameSettings = settings;
#ifdef Q_OS_WIN
    if (!ascii(world) && !mapDirectory(world, gameWorld, error)) return false;
    if (!ascii(settings)) {
        const auto info = QFileInfo(settings);
        if (!ascii(info.fileName())) { if (error) *error = QStringLiteral("Имя файла настроек должно содержать только ASCII."); return false; }
        QString directory;
        if (!mapDirectory(info.absolutePath(), &directory, error)) return false;
        *gameSettings = QDir(directory).filePath(info.fileName());
    }
#else
    Q_UNUSED(error);
#endif
    return true;
}
