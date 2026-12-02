#include "window.h"
#include <QApplication>
#include <QIcon>
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("VoxGie");
    QCoreApplication::setApplicationName("VoxGieLauncher");
    app.setWindowIcon(QIcon(":/art/launcher-icon.png"));
    Window window; window.show();
    return app.exec();
}
