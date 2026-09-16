#include "ViewerWidget.h"
#include "MainPreview.h"
#include "ThumbnailStrip.h"
#include "../model/ImageFileModel.h"
#include "../model/ImageProvider.h"
#include "../controller/NavigationController.h"

#include <QShortcut>
#include <QSplitter>
#include <QTimer>
#include <QSet>
#include <QVBoxLayout>
#include <QShowEvent>

ViewerWidget::ViewerWidget(ImageProvider *provider, ImageFileModel *model, QWidget *parent)
    : QWidget(parent)
    , m_provider(provider)
    , m_model(model)
{
    m_preview = new MainPreview(provider, this);
    m_strip = new ThumbnailStrip(provider, this);
    m_strip->setModel(model);

    // 导航控制器：ViewerWidget 单向推入索引，保证区间标记（Ctrl+I/O）取到当前图
    m_nav = new NavigationController(model, this);

    // === 连接：缩略图点击 → 主预览切换 ===
    connect(m_strip, &ThumbnailStrip::imageSelected, this, [this](int index) {
        setCurrentIndex(index);
    });

    // === 连接：主预览加载完成 → 缩略图同步选中 ===
    connect(m_preview, &MainPreview::imageChanged, this, [this](const QString &filePath) {
        int idx = m_model->indexOf(filePath);
        if (idx >= 0 && idx != m_currentIndex)
            setCurrentIndex(idx);
    });

    // === half-size 大图预加载（优先级队列） ===
    // 翻页时：投递 center ±10 到队列，当前图 priority=0
    connect(m_preview, &MainPreview::imageChanged, this, [this](const QString &filePath) {
        int center = m_model->indexOf(filePath);
        if (center < 0) return;
        int first = qMax(0, center - 10);
        int last  = qMin(m_model->count() - 1, center + 10);
        for (int i = first; i <= last; ++i) {
            int priority = qAbs(i - center);
            m_provider->requestHalfSize(m_model->filePathAt(i), priority);
        }
    });

    // === half-size 缓存滑动窗口：61 张（中心 ±30），200ms 防抖 ===
    m_trimTimer = new QTimer(this);
    m_trimTimer->setSingleShot(true);
    connect(m_trimTimer, &QTimer::timeout, this, [this]() {
        int center = m_trimTimer->property("_center").toInt();
        int first = qMax(0, center - 30);
        int last  = qMin(m_model->count() - 1, center + 30);
        QSet<QString> keep;
        for (int i = first; i <= last; ++i)
            keep.insert(m_model->filePathAt(i));
        m_provider->trimHalfSizeCache(keep);
    });

    // 翻页时重置防抖
    connect(m_preview, &MainPreview::imageChanged, this, [this](const QString &filePath) {
        int center = m_model->indexOf(filePath);
        if (center >= 0) {
            m_trimTimer->stop();
            m_trimTimer->setProperty("_center", center);
            m_trimTimer->start(200);
        }
    });

    // === 连接：完整 RAW 解码后 → 缩略图也更新为同源图 ===
    connect(m_provider, &ImageProvider::fullImageReady, this,
            [this](const QString &filePath, const QImage &fullImage) {
        int idx = m_model->indexOf(filePath);
        if (idx >= 0)
            m_strip->updateThumbnailFromFullImage(idx, fullImage);
    });

    // === 模型换目录 → 重置预览 + 初始预加载 ===
    connect(m_model, &ImageFileModel::folderChanged,
            this, &ViewerWidget::onFolderChanged);

    // === 布局（可拖拽分隔条） ===
    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(m_preview);
    splitter->addWidget(m_strip);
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
    m_splitter = splitter;

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    // === 键盘导航：← → 切换图片 ===
    // 使用 WidgetWithChildrenShortcut：只有本 ViewerWidget（或其子控件）
    // 持有焦点时才响应——两个面板并存时互不干扰
    auto *shortcutLeft = new QShortcut(QKeySequence(Qt::Key_Left), this,
                                       nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutLeft, &QShortcut::activated, this, [this]() {
        int idx = m_currentIndex - 1;
        if (idx >= 0)
            setCurrentIndex(idx);
    });

    auto *shortcutRight = new QShortcut(QKeySequence(Qt::Key_Right), this,
                                        nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutRight, &QShortcut::activated, this, [this]() {
        int idx = m_currentIndex + 1;
        if (idx < m_model->count())
            setCurrentIndex(idx);
    });

    // === Esc：返回目录浏览模式 ===
    auto *shortcutEsc = new QShortcut(QKeySequence(Qt::Key_Escape), this,
                                      nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutEsc, &QShortcut::activated, this, &ViewerWidget::browseModeRequested);

    // === 复制 / 区间标记（信号抛给上层，由 MainWindow 接线 FileOperationController） ===
    auto *shortcutCopy = new QShortcut(QKeySequence(Qt::Key_C), this,
                                       nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutCopy, &QShortcut::activated, this, &ViewerWidget::copyRequested);

    auto *shortcutRangeStart = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_I), this,
                                             nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutRangeStart, &QShortcut::activated, this, &ViewerWidget::rangeStartRequested);

    auto *shortcutRangeEnd = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_O), this,
                                           nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(shortcutRangeEnd, &QShortcut::activated, this, &ViewerWidget::rangeEndRequested);

    // 构造完成后立即同步一次（模型可能在构造前已 setFolder）
    onFolderChanged();
}

void ViewerWidget::showImageAtIndex(int index)
{
    if (index < 0 || index >= m_model->count())
        return;
    setCurrentIndex(index);
}

void ViewerWidget::setCurrentIndex(int index)
{
    if (index < 0 || index >= m_model->count())
        return;

    m_currentIndex = index;
    m_preview->showImage(m_model->filePathAt(index));
    // 缩略图条选中框跟随（selectIndex 不发射信号，无循环风险）
    m_strip->selectIndex(index);

    // 单向同步导航控制器（区间标记依赖当前索引）
    m_nav->goToIndex(index);

    // 焦点保证快捷键（←→/Esc/I/Ctrl+0）在本组件内生效
    m_preview->setFocus();
}

void ViewerWidget::onFolderChanged()
{
    m_currentIndex = -1;
    m_preview->clear();

    // 面板在目录浏览模式时（本组件隐藏）不做初始预加载——
    // 进入浏览模式时 showImageAtIndex 触发的 imageChanged 会投递 center ±10
    if (!isVisible())
        return;

    // 初始预加载：前 11 张（索引 0~10），离 0 越近优先级越高
    for (int i = 0, end = qMin(m_model->count() - 1, 10); i <= end; ++i) {
        m_provider->requestHalfSize(m_model->filePathAt(i), i);
    }
}

void ViewerWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);

    // 首次显示时设定分隔位置：strip 高度为可见高度的 1/8（与旧 main.cpp 一致）
    if (!m_initialSizesSet && height() > 0) {
        m_initialSizesSet = true;
        QList<int> sizes;
        sizes << height() * 7 / 8;  // 主预览
        sizes << height() / 8;      // strip
        m_splitter->setSizes(sizes);
    }
}
