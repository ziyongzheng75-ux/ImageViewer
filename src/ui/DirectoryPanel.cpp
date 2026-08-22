#include "DirectoryPanel.h"
#include "../model/ImageProvider.h"
#include "../model/AppConfig.h"
#include "../model/FolderBrowserModel.h"
#include "../model/ImageFileModel.h"
#include "../model/ImageFormats.h"
#include "ThumbnailGridView.h"
#include "ViewerWidget.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QStackedWidget>
#include <QToolButton>
#include <QPushButton>
#include <QLabel>
#include <QTreeView>
#include <QFileSystemModel>
#include <QFileDialog>
#include <QDir>

DirectoryPanel::DirectoryPanel(ImageProvider *provider, AppConfig *config,
                               Role role, QWidget *parent)
    : QWidget(parent)
    , m_role(role)
    , m_config(config)
    , m_provider(provider)
{
    m_browseModel = new FolderBrowserModel(this);
    m_imageModel  = new ImageFileModel(this);
    m_viewer      = new ViewerWidget(provider, m_imageModel, this);

    // 文件树模型：只显示图片文件，文件夹保持可见可展开
    m_fsModel = new QFileSystemModel(this);
    m_fsModel->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
    QStringList filters;
    for (const QString &ext : supportedImageExtensions())
        filters << "*" + ext;
    m_fsModel->setNameFilters(filters);
    m_fsModel->setNameFilterDisables(false);

    // === 顶部栏：面包屑 + 视图切换 + 模式切换 ===
    m_breadcrumbLayout = new QHBoxLayout;
    m_breadcrumbLayout->setSpacing(2);
    m_breadcrumbLayout->addStretch(1);

    m_viewToggleBtn = new QToolButton(this);
    m_viewToggleBtn->setText(QStringLiteral("🌐"));
    m_viewToggleBtn->setAutoRaise(true);
    m_viewToggleBtn->setCheckable(true);
    m_viewToggleBtn->setChecked(true);   // 默认图标网格
    m_viewToggleBtn->setToolTip(QStringLiteral("图标 / 文件树视图切换"));
    m_viewToggleBtn->setCursor(Qt::PointingHandCursor);

    m_modeToggleBtn = new QToolButton(this);
    m_modeToggleBtn->setText(QStringLiteral("▶"));
    m_modeToggleBtn->setAutoRaise(true);
    m_modeToggleBtn->setCheckable(true);
    m_modeToggleBtn->setToolTip(QStringLiteral("进入图片浏览模式 (Esc 返回)"));
    m_modeToggleBtn->setCursor(Qt::PointingHandCursor);
    m_modeToggleBtn->setEnabled(false);

    auto *topLayout = new QHBoxLayout;
    topLayout->setContentsMargins(6, 4, 6, 4);
    topLayout->addLayout(m_breadcrumbLayout);
    topLayout->addWidget(m_viewToggleBtn);
    topLayout->addWidget(m_modeToggleBtn);

    // === 空状态页 ===
    m_emptyPage = new QWidget(this);
    m_emptyPage->setStyleSheet(QStringLiteral("background: #2b2b2b;"));
    m_pickFolderBtn = new QPushButton(
        m_role == Role::Source ? QStringLiteral("选择源图片目录")
                               : QStringLiteral("选择目标目录"),
        m_emptyPage);
    auto *emptyLayout = new QVBoxLayout(m_emptyPage);
    emptyLayout->addStretch(1);
    emptyLayout->addWidget(m_pickFolderBtn, 0, Qt::AlignHCenter);
    emptyLayout->addStretch(1);
    connect(m_pickFolderBtn, &QPushButton::clicked, this, [this]() {
        QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择图片目录"), QDir::homePath());
        if (!dir.isEmpty())
            setFolder(dir);
    });

    // === 图标网格页 ===
    m_grid = new ThumbnailGridView(m_provider, this);
    m_grid->setZoom(m_config->iconZoom());   // 恢复上次的缩放级别
    connect(m_grid, &ThumbnailGridView::zoomChanged, this, [this](double z) {
        m_config->setIconZoom(z);            // Ctrl+滚轮缩放后立即持久化
    });
    m_grid->setFolderModel(m_browseModel);
    connect(m_grid, &ThumbnailGridView::imageActivated,
            this, &DirectoryPanel::enterViewerMode);
    connect(m_grid, &ThumbnailGridView::folderActivated,
            this, &DirectoryPanel::setFolder);
    m_gridPage = m_grid;

    // === 文件树页 ===
    m_tree = new QTreeView(this);
    m_tree->setModel(m_fsModel);
    m_tree->hideColumn(2);  // 隐藏"类型"列
    m_tree->setStyleSheet(QStringLiteral(
        "QTreeView { background: #2b2b2b; color: #ddd; }"
        "QHeaderView::section { background: #3a3a3a; color: #ddd; }"));
    connect(m_tree, &QTreeView::doubleClicked, this, [this](const QModelIndex &idx) {
        if (!idx.isValid())
            return;
        QString path = m_fsModel->filePath(idx);
        if (m_fsModel->isDir(idx))
            setFolder(path);
        else
            enterViewerMode(path);
    });
    m_treePage = m_tree;

    // === 图片浏览页 ===
    m_viewerPage = m_viewer;
    connect(m_viewer, &ViewerWidget::browseModeRequested,
            this, &DirectoryPanel::enterBrowseMode);

    // === 页面栈 ===
    m_stack = new QStackedWidget(this);
    m_stack->addWidget(m_emptyPage);
    m_stack->addWidget(m_gridPage);
    m_stack->addWidget(m_treePage);
    m_stack->addWidget(m_viewerPage);
    m_stack->setCurrentWidget(m_emptyPage);

    // === 切换按钮接线 ===
    connect(m_viewToggleBtn, &QToolButton::toggled, this, [this](bool gridMode) {
        if (!m_viewerMode && !m_currentFolder.isEmpty())
            m_stack->setCurrentWidget(gridMode ? m_gridPage : m_treePage);
    });

    connect(m_modeToggleBtn, &QToolButton::toggled, this, [this](bool checked) {
        if (checked && !m_viewerMode) {
            QString path = selectedImagePath();
            if (!path.isEmpty())
                enterViewerMode(path);
            else
                m_modeToggleBtn->setChecked(false);
        } else if (!checked && m_viewerMode) {
            enterBrowseMode();
        }
    });

    // === 整体布局 ===
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(topLayout);
    layout->addWidget(m_stack, 1);
}

// ═══════════════════════════════════════════════════════════
// 公共接口
// ═══════════════════════════════════════════════════════════

void DirectoryPanel::setFolder(const QString &path)
{
    if (path.isEmpty() || !QDir(path).exists())
        return;

    m_currentFolder = QDir::cleanPath(path);
    applyToConfig();

    m_browseModel->setFolder(m_currentFolder);
    m_imageModel->setFolder(m_currentFolder);
    m_fsModel->setRootPath(m_currentFolder);
    m_tree->setRootIndex(m_fsModel->index(m_currentFolder));

    rebuildBreadcrumb();
    m_viewerMode = false;
    m_stack->setCurrentWidget(m_viewToggleBtn->isChecked() ? m_gridPage : m_treePage);
    updateModeButton();

    emit folderChanged(m_currentFolder);
}

void DirectoryPanel::enterViewerMode(const QString &filePath)
{
    int idx = m_imageModel->indexOf(filePath);
    if (idx < 0)
        return;

    m_viewerMode = true;
    m_stack->setCurrentWidget(m_viewerPage);
    m_viewer->showImageAtIndex(idx);
    updateModeButton();
}

void DirectoryPanel::enterBrowseMode()
{
    m_viewerMode = false;
    m_stack->setCurrentWidget(m_viewToggleBtn->isChecked() ? m_gridPage : m_treePage);
    updateModeButton();
}

void DirectoryPanel::refreshBrowse()
{
    m_browseModel->refresh();
    m_imageModel->refresh();
    updateModeButton();
}

// ═══════════════════════════════════════════════════════════
// 私有辅助
// ═══════════════════════════════════════════════════════════

void DirectoryPanel::rebuildBreadcrumb()
{
    // 清空旧按钮和分隔符
    while (QLayoutItem *item = m_breadcrumbLayout->takeAt(0)) {
        if (item->widget())
            delete item->widget();
        delete item;
    }

    const QString clean = QDir::cleanPath(m_currentFolder);

    // 拆分成层级段，home 目录显示为 ~
    QStringList segments;
    QStringList targets;
    if (clean == QLatin1String("/")) {
        segments << QStringLiteral("/");
        targets << QStringLiteral("/");
    } else {
        QString acc;
        const QStringList parts = clean.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            acc += QLatin1Char('/') + part;
            segments << (acc == QDir::homePath() ? QStringLiteral("~") : part);
            targets << acc;
        }
    }

    for (int i = 0; i < segments.size(); ++i) {
        QToolButton *btn = new QToolButton(this);
        btn->setText(segments[i]);
        btn->setAutoRaise(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QStringLiteral("color: #ccc;"));

        if (i == segments.size() - 1) {
            // 当前目录：加粗、不可点击
            QFont f = btn->font();
            f.setBold(true);
            btn->setFont(f);
            btn->setEnabled(false);
        }

        const QString target = targets[i];
        connect(btn, &QToolButton::clicked, this, [this, target]() {
            setFolder(target);
        });
        m_breadcrumbLayout->addWidget(btn);

        if (i < segments.size() - 1) {
            auto *sep = new QLabel(QStringLiteral(">"), this);
            sep->setStyleSheet(QStringLiteral("color: #777;"));
            m_breadcrumbLayout->addWidget(sep);
        }
    }

    m_breadcrumbLayout->addStretch(1);
}

void DirectoryPanel::applyToConfig()
{
    if (m_role == Role::Source)
        m_config->setSourceFolder(m_currentFolder);
    else
        m_config->setTargetFolder(m_currentFolder);
}

void DirectoryPanel::updateModeButton()
{
    m_modeToggleBtn->setChecked(m_viewerMode);
    m_modeToggleBtn->setText(m_viewerMode ? QStringLiteral("◧")
                                          : QStringLiteral("▶"));
    m_modeToggleBtn->setToolTip(m_viewerMode
        ? QStringLiteral("返回目录浏览 (Esc)")
        : QStringLiteral("进入图片浏览模式"));

    // 目录里有图片才能进入浏览模式
    bool hasImages = false;
    for (int i = 0; i < m_browseModel->count() && !hasImages; ++i)
        hasImages = !m_browseModel->isFolderAt(i);
    m_modeToggleBtn->setEnabled(hasImages);
}

QString DirectoryPanel::selectedImagePath() const
{
    // 优先取网格当前选中项（若是图片）
    QModelIndex idx = m_grid->currentIndex();
    if (idx.isValid() && !m_browseModel->isFolderAt(idx.row()))
        return m_browseModel->filePathAt(idx.row());

    // 否则取第一张图片
    for (int i = 0; i < m_browseModel->count(); ++i) {
        if (!m_browseModel->isFolderAt(i))
            return m_browseModel->filePathAt(i);
    }
    return {};
}
