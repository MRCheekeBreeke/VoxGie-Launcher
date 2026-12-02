#pragma once
#include <QString>
#include <QVector>
#include <atomic>
#include <functional>

struct ExtractedFile { QString path; QByteArray sha256; qint64 size; };
enum class ArchiveKind { Game, Launcher };
struct ExtractionLimits {
    int entries = 10000;
    qint64 archiveBytes = 512LL * 1024 * 1024;
    qint64 fileBytes = 512LL * 1024 * 1024;
    qint64 totalBytes = 2LL * 1024 * 1024 * 1024;
};
// Creates a NEW directory inside an existing, trusted parent. It must not
// exist already. Failure/cancellation removes that directory. No scripts run.
// Caller must not expose staging to other writers while extracting.
bool extractZipToNewStage(const QString &zipPath, const QString &stagePath,
                          QVector<ExtractedFile> *files, QString *error,
                          const ExtractionLimits &limits = {},
                          const std::atomic_bool *cancel = nullptr,
                          std::function<void(int, int)> progress = {},
                          ArchiveKind kind = ArchiveKind::Game);
