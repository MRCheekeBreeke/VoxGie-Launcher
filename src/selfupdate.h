#pragma once
#include "releases.h"
#include <QString>
#include <QStringList>
#include <atomic>

// Versioned launcher packages never overwrite the original installation or the
// adjacent game versions. A published pointer is changed atomically only after
// extraction and verification. These functions never execute archive scripts.
namespace SelfUpdate {
QString rootForExecutable(const QString &applicationDirectory);
QString temporaryDirectory(const QString &root);
bool initialize(const QString &root, QString *error);
bool install(const QString &root, const Release &release, const QString &archive, QString *error,
             const std::atomic_bool *cancel = nullptr);
// An absent pointer is normal; invalid or corrupted updates return an error.
QString currentExecutable(const QString &root, QString *error, QString *tag = nullptr);
// Undo only the pointer that still identifies failedExecutable; never remove game data.
bool rollback(const QString &root, const QString &failedExecutable, QString *error);
// Spawn a new launcher and wait for its window to acknowledge startup.
bool handoff(const QString &root, const QString &executable, QString *error);
void acknowledgeHandoff(const QString &root, const QStringList &arguments);
}
