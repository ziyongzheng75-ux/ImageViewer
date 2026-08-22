#include <QApplication>
#include "model/AppConfig.h"
#include "ui/MainWindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    AppConfig config;
    MainWindow window(&config);
    window.show();

    return app.exec();
}
