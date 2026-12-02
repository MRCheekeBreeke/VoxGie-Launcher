#include "zipstage.h"
#include <miniz.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStringDecoder>
#include <limits>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
struct Entry { QString name; mz_uint index; bool directory; qint64 size; };
struct Seen { QString original; bool directory; bool explicitEntry; };
bool reparse(const QString &path) {
#ifdef Q_OS_WIN
    auto attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(path.utf16()));
    return attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    QFileInfo i(path); return !i.exists() || i.isSymLink();
#endif
}
// Check all existing ancestors, including the selected staging parent.
bool safeAncestors(QString path) {
    path = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    while (true) {
        if (reparse(path)) return false;
        const QString parent = QFileInfo(path).absolutePath();
        if (parent == path) return true;
        path = parent;
    }
}
size_t readZip(void *opaque, mz_uint64 offset, void *buffer, size_t bytes) {
    auto *f = static_cast<QFile *>(opaque);
    if (offset > mz_uint64(std::numeric_limits<qint64>::max()) || !f->seek(qint64(offset))) return 0;
    const auto n = f->read(static_cast<char *>(buffer), qint64(bytes));
    return n < 0 ? 0 : size_t(n);
}
struct Sink { QFile *file; QCryptographicHash hash{QCryptographicHash::Sha256}; const std::atomic_bool *cancel; qint64 written = 0; qint64 limit; };
size_t writeZip(void *opaque, mz_uint64 offset, const void *data, size_t bytes) {
    auto *s = static_cast<Sink *>(opaque);
    if ((s->cancel && s->cancel->load()) || offset != mz_uint64(s->written) ||
        bytes > size_t(s->limit - s->written)) return 0;
    const auto written = s->file->write(static_cast<const char *>(data), qint64(bytes));
    if (written != qint64(bytes)) return 0;
    s->hash.addData(QByteArrayView(static_cast<const char *>(data), qsizetype(bytes)));
    s->written += written;
    return bytes;
}
bool validSegment(const QString &s) {
    if (s.isEmpty() || s == "." || s == ".." || s.size() > 200 || s.endsWith('.') || s.endsWith(' ')) return false;
    for (auto c : s) if (c.unicode() < 32 || c.unicode() == 127 || QStringLiteral("<>:\"\\|?*").contains(c)) return false;
    const auto base = s.section('.', 0, 0).trimmed().toUpper();
    static const QRegularExpression reserved(QStringLiteral("^(CON|PRN|AUX|NUL|CONIN[$]|CONOUT[$]|CLOCK[$]|COM[1-9¹²³]|LPT[1-9¹²³])$"));
    return !reserved.match(base).hasMatch();
}
}
bool extractZipToNewStage(const QString &zipPath, const QString &stagePath,
                          QVector<ExtractedFile> *files, QString *error, const ExtractionLimits &limits,
                          const std::atomic_bool *cancel, std::function<void(int, int)> progress, ArchiveKind kind) {
    auto fail = [error](const QString &message) { if (error) *error = message; return false; };
    if (!files || limits.entries <= 0 || limits.archiveBytes <= 0 || limits.fileBytes <= 0 || limits.totalBytes <= 0)
        return fail(QStringLiteral("Некорректные параметры распаковки"));
    QFile input(zipPath);
    if (!input.open(QIODevice::ReadOnly) || input.size() <= 0 || input.size() > limits.archiveBytes)
        return fail(QStringLiteral("Архив недоступен или превышает ограничение размера"));
    mz_zip_archive zip{};
    zip.m_pRead = readZip; zip.m_pIO_opaque = &input;
    if (!mz_zip_reader_init(&zip, mz_uint64(input.size()), 0)) return fail(QStringLiteral("ZIP повреждён или не поддерживается"));
    struct CloseZip { mz_zip_archive *z; ~CloseZip() { mz_zip_reader_end(z); } } close{&zip};
    const auto count = mz_zip_reader_get_num_files(&zip);
    if (count == 0 || count > mz_uint(limits.entries)) return fail(QStringLiteral("Недопустимое число записей ZIP"));
    QVector<Entry> entries;
    QHash<QString, Seen> seen;
    qint64 total = 0; bool hasGame = false;
    for (mz_uint i = 0; i < count; ++i) {
        if (cancel && cancel->load()) return fail(QStringLiteral("Распаковка отменена"));
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st) || !st.m_is_supported || st.m_is_encrypted)
            return fail(QStringLiteral("Неподдерживаемая запись ZIP"));
        const auto len = mz_zip_reader_get_filename(&zip, i, nullptr, 0);
        if (len <= 1 || len > 1024) return fail(QStringLiteral("Недопустимая длина пути в ZIP"));
        QByteArray raw(int(len), '\0');
        if (mz_zip_reader_get_filename(&zip, i, raw.data(), len) != len) return fail(QStringLiteral("Ошибка пути в ZIP"));
        raw.chop(1);
        if (raw.contains('\0')) return fail(QStringLiteral("Нулевой байт в пути ZIP"));
        QStringDecoder decoder(QStringDecoder::Utf8);
        QString name = decoder(raw);
        if (decoder.hasError() || name.startsWith('/') || name.contains('\\') || name.size() > 800)
            return fail(QStringLiteral("Небезопасный путь в ZIP"));
        const bool slash = name.endsWith('/');
        if (slash) name.chop(1);
        const bool dir = st.m_is_directory;
        if (slash != dir || (dir && st.m_uncomp_size != 0)) return fail(QStringLiteral("Некорректный каталог ZIP"));
        const unsigned creator = st.m_version_made_by >> 8;
        const unsigned type = (st.m_external_attr >> 16) & 0170000;
        if ((st.m_external_attr & 0x400) || (creator == 3 && type != 0 && type != (dir ? 0040000u : 0100000u)))
            return fail(QStringLiteral("Ссылки и специальные файлы ZIP запрещены"));
        if (name.compare(QStringLiteral(".launcher-manifest.json"), Qt::CaseInsensitive) == 0)
            return fail(QStringLiteral("Зарезервированное имя в ZIP"));
        const auto parts = name.split('/');
        if (kind == ArchiveKind::Launcher) {
            const auto top = parts.first().toCaseFolded();
            if (top == QStringLiteral("versions") || top == QStringLiteral("worlds") || top == QStringLiteral("profiles") ||
                top == QStringLiteral("backups") || top.startsWith(QStringLiteral(".launcher")))
                return fail(QStringLiteral("Зарезервированный каталог в архиве лаунчера"));
            if (!dir && (name.endsWith(".bat", Qt::CaseInsensitive) || name.endsWith(".cmd", Qt::CaseInsensitive) ||
                         name.endsWith(".ps1", Qt::CaseInsensitive) || name.endsWith(".com", Qt::CaseInsensitive)))
                return fail(QStringLiteral("Скрипты в архиве лаунчера запрещены"));
        }
        QString current;
        for (int part = 0; part < parts.size(); ++part) {
            if (!validSegment(parts[part])) return fail(QStringLiteral("Небезопасное имя в ZIP"));
            if (!current.isEmpty()) current += '/';
            current += parts[part];
            const bool last = part == parts.size() - 1;
            const bool thisDir = !last || dir;
            const auto key = current.normalized(QString::NormalizationForm_C).toCaseFolded();
            auto it = seen.find(key);
            if (it != seen.end()) {
                if (it->original != current || !it->directory || !thisDir || (last && it->explicitEntry))
                    return fail(QStringLiteral("Конфликт или повтор имени в ZIP"));
                if (last) it->explicitEntry = true;
            } else seen.insert(key, {current, thisDir, last});
        }
        if (!dir) {
            if (st.m_uncomp_size > mz_uint64(limits.fileBytes) || st.m_uncomp_size > mz_uint64(limits.totalBytes - total))
                return fail(QStringLiteral("Распакованный ZIP превышает ограничение размера"));
            total += qint64(st.m_uncomp_size);
            if (name.endsWith(".exe", Qt::CaseInsensitive)) {
                if (kind == ArchiveKind::Launcher) {
                    if (name == "VoxGieLauncher.exe") hasGame = true;
                    else return fail(QStringLiteral("Неожиданный исполняемый файл в ZIP лаунчера"));
                } else {
                    if (name == "voxgie_game.exe") hasGame = true;
                    else if (name != "voxgie_server.exe" && name != "voxgie_client.exe" && name != "voxgie_viewer.exe")
                        return fail(QStringLiteral("Неожиданный исполняемый файл в ZIP"));
                }
            }
        }
        entries.push_back({name, i, dir, qint64(st.m_uncomp_size)});
    }
    if (!hasGame) return fail(kind == ArchiveKind::Game ? QStringLiteral("В ZIP отсутствует voxgie_game.exe") : QStringLiteral("В ZIP отсутствует VoxGieLauncher.exe"));
    const QFileInfo stageInfo(stagePath);
    const auto stage = QDir::cleanPath(stageInfo.absoluteFilePath());
    const auto parent = stageInfo.absolutePath();
    if (stageInfo.exists() || stageInfo.isSymLink() || !safeAncestors(parent) || !QDir(parent).mkdir(stageInfo.fileName()))
        return fail(QStringLiteral("Не удалось создать безопасный staging-каталог"));
    struct Cleanup { QString path; bool keep = false; ~Cleanup() { if (!keep) QDir(path).removeRecursively(); } } cleanup{stage};
    QVector<ExtractedFile> result;
    int done = 0;
    for (const auto &entry : entries) {
        if (cancel && cancel->load()) return fail(QStringLiteral("Распаковка отменена"));
        const auto destination = QDir(stage).filePath(entry.name);
        const auto directory = entry.directory ? destination : QFileInfo(destination).absolutePath();
        if (!QDir().mkpath(directory) || !safeAncestors(directory)) return fail(QStringLiteral("Небезопасный каталог или ошибка создания"));
        if (!entry.directory) {
            QFile output(destination);
            if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось создать файл в staging"));
            Sink sink{&output, QCryptographicHash(QCryptographicHash::Sha256), cancel, 0, entry.size};
            if (!mz_zip_reader_extract_to_callback(&zip, entry.index, writeZip, &sink, 0) ||
                sink.written != entry.size || !output.flush())
                return fail(cancel && cancel->load() ? QStringLiteral("Распаковка отменена") : QStringLiteral("Ошибка распаковки, CRC или записи файла"));
            output.close();
            if (reparse(destination)) return fail(QStringLiteral("Обнаружена ссылка в staging"));
            result.push_back({entry.name, sink.hash.result(), sink.written});
        }
        if (progress) progress(++done, entries.size());
    }
    cleanup.keep = true; *files = std::move(result); if (error) error->clear(); return true;
}
