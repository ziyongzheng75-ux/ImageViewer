#include "MainWindow.h"
#include "../model/AppConfig.h"
#include "../model/ImageProvider.h"
#include "../controller/FileOperationController.h"
#include "../controller/NavigationController.h"
#include "DirectoryPanel.h"
#include "ViewerWidget.h"
#include "PanelHandle.h"

#include <QSplitter>
#include <QHBoxLayout>
#include <QStatusBar>
#include <QDir>
#include <QFileInfo>

MainWindow::MainWindow(AppConfig *config, QWidget *parent)
    : QMainWindow(parent)
    , m_config(config)
{
    setWindowTitle(QStringLiteral("ImageViewer"));

    // === Provider（两个面板共享，缓存按路径 key，内存只付一份） ===
    m_provider = new ImageProvider(this);

    // === 左面板：源 ===
    m_sourcePanel = new DirectoryPanel(m_provider, config,
                                       DirectoryPanel::Role::Source, this);

    // === 文件操作控制器：绑定左面板的图片模型 ===
    m_fileOps = new FileOperationController(m_sourcePanel->imageModel(), config, this);
    m_nav = m_sourcePanel->viewer()->navigation();

    // === 右面板：目标 ===
    m_destPanel = new DirectoryPanel(m_provider, config,
                                     DirectoryPanel::Role::Destination, this);

    // === 布局：QSplitter（左 | 右，分界 bar 拖拽调宽）+ 最右折叠手柄条 ===
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->addWidget(m_sourcePanel);
    m_splitter->addWidget(m_destPanel);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(5);
    // 分界 bar 与折叠手柄条同色：收起时两者连成一条边缘条（不再手动隐藏 handle）
    m_splitter->setStyleSheet(QStringLiteral(
        "QSplitter::handle {"
        "  background: #2e2e2e;"
        "  border: none;"
        "}"
    ));

    m_handle = new PanelHandle(this);
    connect(m_handle, &PanelHandle::clicked, this, [this]() {
        toggleDestPanel();
    });

    auto *central = new QWidget(this);
    auto *layout = new QHBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_splitter, 1);
    layout->addWidget(m_handle);
    setCentralWidget(central);

    // === 复制接线（左面板浏览模式） ===
    ViewerWidget *leftViewer = m_sourcePanel->viewer();
    connect(leftViewer, &ViewerWidget::copyRequested,
            this, &MainWindow::onCopyRequested);
    connect(leftViewer, &ViewerWidget::rangeStartRequested,
            this, &MainWindow::onRangeStartRequested);
    connect(leftViewer, &ViewerWidget::rangeEndRequested,
            this, &MainWindow::onRangeEndRequested);

    // 复制目标跟随右面板导航
    connect(m_destPanel, &DirectoryPanel::folderChanged,
            this, [this](const QString &path) {
        m_fileOps->setTargetFolder(path);
    });

    // 复制结果反馈 + 右面板刷新
    connect(m_fileOps, &FileOperationController::fileCopied, this,
            [this](const QString &sourcePath, const QString &destPath) {
        statusBar()->showMessage(
            QStringLiteral("已复制 %1 → %2")
                .arg(QFileInfo(sourcePath).fileName(), destPath), 3000);
        m_destPanel->refreshBrowse();
    });
    connect(m_fileOps, &FileOperationController::copyFailed, this,
            [this](const QString &sourcePath, const QString &error) {
        statusBar()->showMessage(
            QStringLiteral("复制失败 %1：%2")
                .arg(QFileInfo(sourcePath).fileName(), error), 5000);
    });
    connect(m_fileOps, &FileOperationController::batchCopyFinished, this,
            [this](int succeeded, int failed) {
        statusBar()->showMessage(
            QStringLiteral("批量复制完成：成功 %1 张，失败 %2 张")
                .arg(succeeded).arg(failed), 5000);
        if (succeeded > 0)
            m_destPanel->refreshBrowse();
    });

    // === 启动恢复：上次的面板目录 ===
    const QString src = m_config->sourceFolder();
    if (!src.isEmpty() && QDir(src).exists())
        m_sourcePanel->setFolder(src);

    const QString dst = m_config->targetFolder();
    if (!dst.isEmpty() && QDir(dst).exists())
        m_destPanel->setFolder(dst);

    // === 恢复分栏尺寸与折叠状态 ===
    const QByteArray ss = m_config->splitterState();
    if (!ss.isEmpty())
        m_splitter->restoreState(ss);
    else {
        resize(1400, 900);
        m_splitter->setSizes({1000, 400});
    }

    if (m_config->rightPanelCollapsed())
        toggleDestPanel();

    // === 窗口几何 ===
    restoreGeometry(m_config->windowGeometry());
}

MainWindow::~MainWindow()
{
    m_config->setWindowGeometry(saveGeometry());
    m_config->setSplitterState(m_splitter->saveState());
    m_config->setRightPanelCollapsed(!m_destPanel->isVisible());
}

// ═══════════════════════════════════════════════════════════
// 折叠手柄
// ═══════════════════════════════════════════════════════════

void MainWindow::toggleDestPanel()
{
    const bool show = !m_destPanel->isVisible();
    m_destPanel->setVisible(show);
    m_handle->setExpanded(show);
    if (show)
        m_destPanel->setFocus();
}

// ═══════════════════════════════════════════════════════════
// 复制操作
// ═══════════════════════════════════════════════════════════

void MainWindow::onCopyRequested()
{
    if (m_destPanel->folderPath().isEmpty()) {
        statusBar()->showMessage(QStringLiteral("请先在右侧选择目标目录"), 5000);
        return;
    }
    m_fileOps->copySingle(m_nav->currentIndex());
}

void MainWindow::onRangeStartRequested()
{
    m_nav->markRangeStart();
    statusBar()->showMessage(
        QStringLiteral("区间起点：第 %1 张").arg(m_nav->currentIndex() + 1), 3000);
}

void MainWindow::onRangeEndRequested()
{
    m_nav->markRangeEnd();
    if (!m_nav->hasRange())
        return;

    if (m_destPanel->folderPath().isEmpty()) {
        statusBar()->showMessage(QStringLiteral("请先在右侧选择目标目录"), 5000);
        m_nav->clearRange();
        return;
    }

    const int start = m_nav->rangeStart();
    const int end = m_nav->rangeEnd();
    m_nav->clearRange();
    m_fileOps->copyRange(start, end);
}
