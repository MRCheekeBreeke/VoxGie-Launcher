#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QThread>
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 5 || (args[1] != "--world" && args[1] != "--worlds-dir") || args[3] != "--settings") return 2;
    QFile output(args[4]);
    if (!output.open(QIODevice::WriteOnly)) return 3;
    output.write(QJsonDocument(QJsonArray::fromStringList(args.mid(1))).toJson()); output.close();
    QThread::msleep(1200);
    return 17;
}
