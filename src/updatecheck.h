#pragma once
#include "releases.h"
#include <QString>
// Only numeric stable versions [v]MAJOR.MINOR.PATCH are comparable.
bool latestStableLauncherUpdate(const QVector<Release> &releases, const QString &current,
                                Release *update, QString *error);
