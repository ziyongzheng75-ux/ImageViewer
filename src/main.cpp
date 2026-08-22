#include <QApplication>
#include <QMainWindow>
#include <QSplitter>
#include <QShortcut>
#include <QTimer>
#include <QSet>
#include <QDir>
#include "model/ImageFileModel.h"
#include "model/ImageProvider.h"
#include "ui/ThumbnailStrip.h"
#include "ui/MainPreview.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QString testFolder = QDir::homePath() + "/Desktop/test_NEF_folder";

    // === Model ===
    auto *model = new ImageFileModel();
    model->setFolder(testFolder);
    qDebug() << "找到" << model->count() << "张图片";

    if (model->count() == 0) {
        qDebug() << "没有找到图片";
        return 0;
    }

    // === Provider ===
    auto *provider = new ImageProvider();

    // === UI ===
    auto *mainPreview = new MainPreview(provider);
    auto *thumbStrip  = new ThumbnailStrip(provider);
    thumbStrip->setModel(model);

    // === 连接：缩略图点击 → 主预览切换 ===
    QObject::connect(thumbStrip, &ThumbnailStrip::imageSelected,
        [=](int index) {
            QString path = model->filePathAt(index);
            mainPreview->showImage(path);
        });

    // === 连接：主预览成功加载 → 缩略图同步选中 ===
    QObject::connect(mainPreview, &MainPreview::imageChanged,
        [=](const QString &filePath) {
            int idx = model->indexOf(filePath);
            if (idx >= 0) {
                thumbStrip->selectIndex(idx);
            }
        });

    // === half-size 大图预加载（优先级队列） ===
    // 翻页时：投递 center ±10 到队列，当前图 priority=0
    QObject::connect(mainPreview, &MainPreview::imageChanged,
        [=](const QString &filePath) {
            int center = model->indexOf(filePath);
            if (center < 0) return;
            int first = qMax(0, center - 10);
            int last  = qMin(model->count() - 1, center + 10);
            for (int i = first; i <= last; ++i) {
                int priority = qAbs(i - center);
                provider->requestHalfSize(model->filePathAt(i), priority);
            }
        });

    // 初始预加载：前 11 张（索引 0~10）
    for (int i = 0, end = qMin(model->count() - 1, 10); i <= end; ++i) {
        provider->requestHalfSize(model->filePathAt(i), i);
    }

    // === half-size 缓存滑动窗口：61 张（中心 ±30），200ms 防抖 ===
    QTimer *trimTimer = new QTimer();
    trimTimer->setSingleShot(true);
    QObject::connect(trimTimer, &QTimer::timeout, [=]() {
        int center = trimTimer->property("_center").toInt();
        int first = qMax(0, center - 30);
        int last  = qMin(model->count() - 1, center + 30);
        QSet<QString> keep;
        for (int i = first; i <= last; ++i)
            keep.insert(model->filePathAt(i));
        provider->trimHalfSizeCache(keep);
    });

    // 翻页时重置防抖
    QObject::connect(mainPreview, &MainPreview::imageChanged,
        [=](const QString &filePath) {
            int center = model->indexOf(filePath);
            if (center >= 0) {
                trimTimer->stop();
                trimTimer->setProperty("_center", center);
                trimTimer->start(200);
            }
        });

    // === 连接：完整 RAW 解码后 → 缩略图也更新为同源图 ===
    QObject::connect(provider, &ImageProvider::fullImageReady,
        [=](const QString &filePath, const QImage &fullImage) {
            int idx = model->indexOf(filePath);
            if (idx >= 0) {
                thumbStrip->updateThumbnailFromFullImage(idx, fullImage);
            }
        });

    // === 布局（可拖拽分隔条） ===
    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->addWidget(mainPreview);
    splitter->addWidget(thumbStrip);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(6);
    splitter->setStyleSheet(QStringLiteral(
        "QSplitter::handle {"
        "  background: #3a3a3a;"
        "  border: none;"
        "}"
        "QSplitter::handle:vertical {"
        "  height: 5px;"
        "  margin: 0;"
        "}"
    ));
    // 分隔条很小不显眼，但鼠标悬停时变为 resize cursor，拖拽功能正常

    QMainWindow window;
    window.setCentralWidget(splitter);
    window.setWindowTitle("ImageViewer");
    window.resize(1400, 900);
    window.show();

    // 初始分隔位置：strip 高度为窗口的 1/8
    QList<int> sizes;
    sizes << window.height() * 7 / 8;  // 主预览
    sizes << window.height() / 8;      // strip
    splitter->setSizes(sizes);

    // === 键盘导航：← → 切换图片 ===
    auto *shortcutLeft = new QShortcut(QKeySequence(Qt::Key_Left), &window, nullptr, nullptr, Qt::WindowShortcut);
    QObject::connect(shortcutLeft, &QShortcut::activated, [=]() {
        int idx = thumbStrip->currentIndex() - 1;
        if (idx >= 0) {
            mainPreview->showImage(model->filePathAt(idx));
            // 缩略图同步由 imageChanged 信号自动处理
        }
    });
    auto *shortcutRight = new QShortcut(QKeySequence(Qt::Key_Right), &window, nullptr, nullptr, Qt::WindowShortcut);
    QObject::connect(shortcutRight, &QShortcut::activated, [=]() {
        int idx = thumbStrip->currentIndex() + 1;
        if (idx < model->count()) {
            mainPreview->showImage(model->filePathAt(idx));
        }
    });

    // === 显示第一张 ===
    QString firstFile = model->filePathAt(0);
    mainPreview->showImage(firstFile);
    thumbStrip->selectIndex(0);

    return app.exec();
}
