#include "window.h"
#include <QApplication>
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("VoxGie");
    QCoreApplication::setApplicationName("VoxGieLauncher");
    Window window; window.show();
    return app.exec();
}
