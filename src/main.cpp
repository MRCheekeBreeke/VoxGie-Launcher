#include "window.h"
#include "selfupdate.h"
#include "updatecheck.h"
#include <QApplication>
#include <QIcon>
#include <QFileInfo>
#include <QMessageBox>
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("VoxGie");
    QCoreApplication::setApplicationName("VoxGieLauncher");
    app.setWindowIcon(QIcon(":/art/launcher-icon.png"));
    const auto root = SelfUpdate::rootForExecutable(QCoreApplication::applicationDirPath());
    QString error;
    QString tag; const auto updated = SelfUpdate::currentExecutable(root, &error, &tag);
    Release candidate, newer; candidate.tag = tag; QString compareError;
    const bool newerThanThis = latestStableLauncherUpdate({candidate}, QStringLiteral(VOXGIE_LAUNCHER_VERSION), &newer, &compareError);
    if (!updated.isEmpty() && newerThanThis && QFileInfo(updated).absoluteFilePath() != QFileInfo(QCoreApplication::applicationFilePath()).absoluteFilePath()) {
        if (SelfUpdate::handoff(root, updated, &error)) return 0;
        QString rollbackError; SelfUpdate::rollback(root, updated, &rollbackError);
    }
    Window window(nullptr, true, root); window.show();
    SelfUpdate::acknowledgeHandoff(root, app.arguments());
    if (!error.isEmpty()) QMessageBox::warning(&window, QStringLiteral("Обновление лаунчера"),
        QStringLiteral("Не удалось запустить подготовленное обновление. Продолжаем со старой версией: ") + error);
    return app.exec();
}
