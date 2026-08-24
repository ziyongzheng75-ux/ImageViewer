#include <QApplication>
#include "model/AppConfig.h"
#include "ui/MainWindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // 全局样式：按钮带一点圆角，去掉尖角
    app.setStyleSheet(QStringLiteral(
        "QToolButton, QPushButton { border-radius: 5px; }"
    ));

    AppConfig config;
    MainWindow window(&config);
    window.show();

    return app.exec();
}
