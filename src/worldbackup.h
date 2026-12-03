#pragma once
#include <QString>
#include <atomic>
// Copies a closed world to a new directory, while holding the same native
// .lock as VoxGie 0.0.2/0.0.3/0.0.3a/0.0.4/0.0.4a. No files in the source are modified.
bool backupWorld(const QString &world, const QString &backupParent, QString *created,
                 QString *error, const std::atomic_bool *cancel = nullptr);
