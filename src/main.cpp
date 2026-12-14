#include <QApplication>
#include "ui/MainWindow.h"
#include <QDir>
#include <QMessageBox>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const QString root = QDir::currentPath();

    Database db;
    QString err;
    if (!db.open(root + "/db/mes.sqlite", &err)) {
        QMessageBox::critical(nullptr, "БД", "Не открыта БД: " + err);
        return 1;
    }
    ModelStore ms;
    if (!ms.loadDir(root + "/models", &err)) {
        QMessageBox::warning(nullptr, "Модели", "Модели не загружены: " + err);
    }
    MainWindow w(db, ms);
    w.show();
    return app.exec();
}
