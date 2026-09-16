#include "MainWindow.h"
#include "../model/AppConfig.h"
#include "../model/ImageProvider.h"
#include "../controller/FileOperationController.h"
#include "../controller/FileActionController.h"
#include "../controller/NavigationController.h"
#include "../controller/UndoManager.h"
#include "DirectoryPanel.h"
#include "ViewerWidget.h"
#include "PanelHandle.h"

#include <QSplitter>
#include <QHBoxLayout>
#include <QStatusBar>
#include <QShortcut>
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
    // 撤销栈先于 controller 创建（复制成功时由 controller 记录入栈）
    m_undo = new UndoManager(this);
    m_fileOps = new FileOperationController(m_sourcePanel->imageModel(), config,
                                            m_undo, this);
    m_nav = m_sourcePanel->viewer()->navigation();

    // === 右键菜单文件操作：剪贴板 / 粘贴 / 删除到废纸篓 / 新建文件夹 ===
    // 与 FileOperationController 共用同一个撤销栈（⌘Z 一次撤一步）
    m_fileActions = new FileActionController(m_undo, this);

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

    // === 右键菜单接线（左右面板共用同一套操作意图信号） ===
    for (DirectoryPanel *panel : { m_sourcePanel, m_destPanel }) {
        connect(panel, &DirectoryPanel::copyPathsRequested, this,
                [this](const QStringList &paths) {
            m_fileActions->setClipboardCopy(paths);
            statusBar()->showMessage(
                QStringLiteral("已复制 %1 项到剪贴板（右键空白处粘贴）")
                    .arg(paths.size()), 3000);
        });
        connect(panel, &DirectoryPanel::cutPathsRequested, this,
                [this](const QStringList &paths) {
            m_fileActions->setClipboardCut(paths);
            statusBar()->showMessage(
                QStringLiteral("已剪切 %1 项到剪贴板（右键空白处粘贴）")
                    .arg(paths.size()), 3000);
        });
        connect(panel, &DirectoryPanel::deletePathsRequested,
                m_fileActions, &FileActionController::deleteToTrash);
        connect(panel, &DirectoryPanel::pasteRequested,
                m_fileActions, &FileActionController::paste);
        connect(panel, &DirectoryPanel::createFolderRequested,
                m_fileActions, &FileActionController::createFolder);
    }

    // 剪贴板状态 → 两个面板的「粘贴」菜单项显隐
    connect(m_fileActions, &FileActionController::clipboardChanged, this,
            [this](bool hasClipboard) {
        m_sourcePanel->setClipboardAvailable(hasClipboard);
        m_destPanel->setClipboardAvailable(hasClipboard);
    });

    // 路径消失（剪切源 / 进废纸篓）→ 定向失效缓存 + 两侧刷新
    connect(m_fileActions, &FileActionController::pathsRemoved, this,
            [this](const QStringList &paths) {
        for (const QString &path : paths) {
            m_provider->invalidatePath(path);
            m_sourcePanel->invalidatePath(path);
            m_destPanel->invalidatePath(path);
        }
        m_sourcePanel->refreshBrowse();
        m_destPanel->refreshBrowse();
    });

    // 新内容出现（粘贴目标 / 新建文件夹）→ 两侧刷新
    connect(m_fileActions, &FileActionController::pathsAdded, this,
            [this](const QString &) {
        m_sourcePanel->refreshBrowse();
        m_destPanel->refreshBrowse();
    });

    connect(m_fileActions, &FileActionController::opMessage, this,
            [this](const QString &text, int timeoutMs) {
        statusBar()->showMessage(text, timeoutMs);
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

    // === 撤销：Cmd/Ctrl+Z（macOS 上 Qt::CTRL 即 ⌘ 键） ===
    // WindowShortcut：焦点在任意面板（含右面板 viewer）都能撤回最近一步复制
    auto *undoShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Z), this,
                                       nullptr, nullptr, Qt::WindowShortcut);
    connect(undoShortcut, &QShortcut::activated, this, [this]() {
        if (m_undo->canUndo())
            m_undo->undo();
        else
            statusBar()->showMessage(QStringLiteral("没有可撤销的操作"), 3000);
    });

    connect(m_undo, &UndoManager::undoPerformed, this,
            [this](const QStringList &changed, const QStringList &failed) {
        // 定向失效被改动路径的缓存：撤销既可能删除文件（粘贴/新建），
        // 也可能把文件移回原位（剪切/废纸篓），两者都只涉及具体路径；
        // 不清空全部缓存 —— 另一个面板正在浏览的图片不必重新解码
        for (const QString &path : changed) {
            m_provider->invalidatePath(path);
            m_sourcePanel->invalidatePath(path);
            m_destPanel->invalidatePath(path);
        }
        if (!changed.isEmpty()) {
            m_sourcePanel->refreshBrowse();
            m_destPanel->refreshBrowse();
        }
        statusBar()->showMessage(
            QStringLiteral("已撤销：%1 项%2")
                .arg(changed.size())
                .arg(failed.isEmpty() ? QString()
                    : QStringLiteral("，%1 项失败").arg(failed.size())), 4000);
    });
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
