#include <QApplication>
#include "model/AppConfig.h"
#include "ui/MainWindow.h"

#ifdef Q_OS_MACOS
// 激活应用用：需要 ObjC++（本文件即 .mm）
#include <AppKit/AppKit.h>
#endif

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

    // 从终端/后台方式启动时应用不会自动成为前台应用，窗口可能落在别的
    // 窗口后面；强制激活让窗口像 Finder 双击启动一样立刻出现在最前
    window.raise();
#ifdef Q_OS_MACOS
    [NSApp activateIgnoringOtherApps:YES];
#endif
    window.activateWindow();

    return app.exec();
}
