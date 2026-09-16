#include "DirectoryPanel.h"
#include "../model/ImageProvider.h"
#include "../model/AppConfig.h"
#include "../model/FolderBrowserModel.h"
#include "../model/ImageFileModel.h"
#include "../model/ImageFormats.h"
#include "../model/ExifFileSystemModel.h"
#include "ThumbnailGridView.h"
#include "ViewerWidget.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QStackedWidget>
#include <QToolButton>
#include <QPushButton>
#include <QLabel>
#include <QTreeView>
#include <QHeaderView>
#include <QFileSystemModel>
#include <QFileDialog>
#include <QDir>
#include <QStorageInfo>
#include <QWheelEvent>
#include <QMenu>
#include <QInputDialog>
#include <QLineEdit>
#include <QItemSelectionModel>

namespace {
// 系统盘在面包屑中的显示名：跟随实际卷名（macOS 默认 "Macintosh HD"）
QString rootVolumeName()
{
    const QString name = QStorageInfo(QStringLiteral("/")).displayName();
    return name.isEmpty() ? QStringLiteral("Macintosh HD") : name;
}
} // namespace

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

    // 文件树模型：只显示图片文件，文件夹保持可见可展开；
    // 在 QFileSystemModel 基础上扩展 快门/光圈/ISO 三列（EXIF）+ 缩略图图标
    m_fsModel = new ExifFileSystemModel(this);
    m_fsModel->setImageProvider(m_provider);   // 列表缩略图来源（含 RAW 异步解码）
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

    m_modeToggleBtn = new QToolButton(this);
    m_modeToggleBtn->setText(QStringLiteral("▶"));
    // 文本图标按钮：默认字号太小，单独放大（与 ☰ 统一字号保证等高）
    QFont modeFont = font();
    modeFont.setPointSize(22);
    m_modeToggleBtn->setFont(modeFont);
    m_modeToggleBtn->setAutoRaise(true);
    m_modeToggleBtn->setCheckable(true);
    m_modeToggleBtn->setToolTip(QStringLiteral("进入图片浏览模式 (Esc 返回)"));
    m_modeToggleBtn->setCursor(Qt::PointingHandCursor);
    m_modeToggleBtn->setEnabled(false);

    // 「＋」新建文件夹：网格满铺时没有空白可落脚右键，这是常驻入口
    m_newFolderBtn = new QToolButton(this);
    m_newFolderBtn->setText(QStringLiteral("＋"));
    m_newFolderBtn->setFont(modeFont);
    m_newFolderBtn->setAutoRaise(true);
    m_newFolderBtn->setToolTip(QStringLiteral("新建文件夹"));
    m_newFolderBtn->setCursor(Qt::PointingHandCursor);
    m_newFolderBtn->setEnabled(false);
    connect(m_newFolderBtn, &QToolButton::clicked, this, [this]() { promptNewFolder(); });

    auto *topLayout = new QHBoxLayout;
    topLayout->setContentsMargins(6, 4, 6, 4);
    topLayout->addLayout(m_breadcrumbLayout);
    topLayout->addWidget(m_newFolderBtn);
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
    // 网格 Ctrl+滚轮 → 面板跨模式缩放阶梯（缩小到下限进入列表模式）
    connect(m_grid, &ThumbnailGridView::ctrlWheelZoom,
            this, &DirectoryPanel::adjustZoom);
    m_grid->setFolderModel(m_browseModel);
    connect(m_grid, &ThumbnailGridView::imageActivated,
            this, &DirectoryPanel::enterViewerMode);
    connect(m_grid, &ThumbnailGridView::folderActivated,
            this, &DirectoryPanel::setFolder);
    // 右键菜单（pos 为 viewport 坐标，可直接喂给 indexAt）
    m_grid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_grid, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        showContextMenu(pos, false);
    });
    m_gridPage = m_grid;

    // === 文件树页 ===
    m_tree = new QTreeView(this);
    m_tree->setModel(m_fsModel);
    // 行高统一（图标尺寸固定 + 单行文本）：滚动条高度 O(1) 计算，不再逐行取
    // DecorationRole —— 否则 QTreeView::updateGeometries 为算滚动条会对全文件夹
    // 每一行取图标，触发主线程同步解码冻 UI
    m_tree->setUniformRowHeights(true);
    m_tree->hideColumn(2);  // 隐藏"类型"列
    m_tree->hideColumn(3);  // 隐藏"修改时间"列（EXIF 拍摄时间已足够）
    m_tree->setAlternatingRowColors(true);   // 相邻行轻微色差，便于扫读

    // 列显示顺序（隐藏 Type/Modified 后）：
    // Name、快门、光圈、ISO、相机、镜头、焦距、曝光补偿、拍摄时间、Size
    // 模型列：0 Name, 1 Size, 2 Type(隐藏), 3 Modified(隐藏), 4 快门, 5 光圈, 6 ISO,
    //        7 相机, 8 镜头, 9 焦距, 10 拍摄时间, 11 曝光补偿
    QHeaderView *header = m_tree->header();
    header->moveSection(1, 6);    // Size → 临时挪后，随后被新列推到最末
    header->moveSection(11, 10);  // 曝光补偿 → 拍摄时间之前
    header->moveSection(1, 11);   // Size → 最末
    m_tree->setStyleSheet(QStringLiteral(
        "QTreeView { background: #2b2b2b; color: #ddd;"
        "            alternate-background-color: #2f2f2f; }"
        "QHeaderView::section { background: #3a3a3a; color: #ddd; }"
        "QTreeView::item:selected { background: #3e5882; color: #fff; }"));
    // 列表模式的 Ctrl/Option+滚轮：面板拦截 → 缩放阶梯（普通滚轮滚动放行）。
    // 注意：滚轮事件投递给 viewport() 而非 QTreeView 本身，过滤器必须装在 viewport 上
    m_tree->viewport()->installEventFilter(this);
    connect(m_tree, &QTreeView::doubleClicked, this, [this](const QModelIndex &idx) {
        if (!idx.isValid())
            return;
        QString path = m_fsModel->filePath(idx);
        if (m_fsModel->isDir(idx))
            setFolder(path);
        else
            enterViewerMode(path);
    });
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        showContextMenu(pos, true);
    });
    // 列默认宽度：Name = 内容宽度 × 2，快门/光圈/ISO 固定默认。
    // QFileSystemModel 是异步扫描：setFolder 同步期数据未就绪取不到内容宽度，
    // 必须等 directoryLoaded（目录扫描完成）再适配；
    // 同一目录只设置一次 —— 用户拖动后的宽度保留，进入新目录时恢复默认。
    // 注意：只在列表模式做（resizeColumnToContents 会同步解码全目录缩略图，
    // 网格模式下树隐藏，纯属浪费启动时间 —— 见 applyDefaultColumnWidths 注释）
    connect(m_fsModel, &QFileSystemModel::directoryLoaded, this, [this](const QString &path) {
        if (path != m_currentFolder)
            return;
        m_folderScanDone = true;
        if (m_nameWidthApplied || m_browseMode != BrowseMode::List)
            return;
        applyDefaultColumnWidths(path);
    });
    m_treePage = m_tree;

    // 恢复浏览模式与列表级别（网格缩放已在网格创建处恢复；
    // 必须在 m_tree 创建之后 —— applyListLevel 会调 m_tree->setIconSize）
    m_browseMode = m_config->browseModeIsGrid() ? BrowseMode::Grid : BrowseMode::List;
    applyListLevel(m_config->listZoomLevel());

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
    m_fsModel->clearThumbnailCaches();   // 换目录：清缩略图缓存，避免串图
    m_nameWidthApplied = false;   // 进入新目录 → 恢复默认列宽（本目录内用户拖动后保留）
    m_folderScanDone = false;

    rebuildBreadcrumb();
    m_viewerMode = false;
    m_stack->setCurrentWidget(currentBrowsePage());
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
    m_stack->setCurrentWidget(currentBrowsePage());
    updateModeButton();
}

void DirectoryPanel::refreshBrowse()
{
    m_browseModel->refresh();
    m_imageModel->refresh();
    updateModeButton();
}

void DirectoryPanel::invalidatePath(const QString &path)
{
    m_fsModel->invalidatePath(path);
}

void DirectoryPanel::setClipboardAvailable(bool available)
{
    m_clipboardAvailable = available;   // 下次右键时生效（菜单是即时构建的）
}

// ═══════════════════════════════════════════════════════════
// 右键菜单：复制 / 剪切 / 粘贴 / 删除 / 新建文件夹
// ═══════════════════════════════════════════════════════════

void DirectoryPanel::showContextMenu(const QPoint &pos, bool fromTree)
{
    if (m_viewerMode || m_currentFolder.isEmpty())
        return;

    // 命中的项与选中集：点在未选中项上 → 先把它变成唯一选中（文件管理器惯例），
    // 点在已选中项上 → 保留多选，整批操作
    bool hitItem = false;
    bool hitFolder = false;
    QString hitFolderPath;
    QStringList selected;

    if (fromTree) {
        const QModelIndex idx = m_tree->indexAt(pos);
        if (idx.isValid()) {
            hitItem = true;
            hitFolder = m_fsModel->isDir(idx);
            hitFolderPath = m_fsModel->filePath(idx);
            if (!m_tree->selectionModel()->isSelected(idx))
                m_tree->setCurrentIndex(idx);   // 清空多选，只选这一项
        }
        selected = treeSelectedPaths();
    } else {
        const QModelIndex idx = m_grid->indexAt(pos);
        if (idx.isValid()) {
            hitItem = true;
            hitFolder = m_browseModel->isFolderAt(idx.row());
            hitFolderPath = m_browseModel->filePathAt(idx.row());
            if (!m_grid->selectionModel()->isSelected(idx))
                m_grid->setCurrentIndex(idx);
        }
        selected = gridSelectedPaths();
    }

    QMenu menu(this);

    if (hitItem) {
        QAction *copyAct = menu.addAction(QStringLiteral("复制"));
        QAction *cutAct  = menu.addAction(QStringLiteral("剪切"));
        if (hitFolder && m_clipboardAvailable) {
            menu.addSeparator();
            QAction *pasteIntoAct =
                menu.addAction(QStringLiteral("粘贴到此文件夹"));
            connect(pasteIntoAct, &QAction::triggered, this, [this, hitFolderPath]() {
                emit pasteRequested(hitFolderPath);
            });
        }
        menu.addSeparator();
        QAction *deleteAct = menu.addAction(QStringLiteral("删除"));

        connect(copyAct, &QAction::triggered, this, [this, selected]() {
            emit copyPathsRequested(selected);
        });
        connect(cutAct, &QAction::triggered, this, [this, selected]() {
            emit cutPathsRequested(selected);
        });
        connect(deleteAct, &QAction::triggered, this, [this, selected]() {
            emit deletePathsRequested(selected);
        });
        copyAct->setEnabled(!selected.isEmpty());
        cutAct->setEnabled(!selected.isEmpty());
        deleteAct->setEnabled(!selected.isEmpty());
    } else {
        // 空白处：新建文件夹 + 粘贴到当前目录
        QAction *newAct = menu.addAction(QStringLiteral("新建文件夹"));
        connect(newAct, &QAction::triggered, this, [this]() { promptNewFolder(); });

        if (m_clipboardAvailable) {
            menu.addSeparator();
            QAction *pasteAct = menu.addAction(QStringLiteral("粘贴到当前目录"));
            const QString target = m_currentFolder;
            connect(pasteAct, &QAction::triggered, this, [this, target]() {
                emit pasteRequested(target);
            });
        }
    }

    // pos 是 viewport 坐标，弹菜单要换算成全局坐标
    auto *view = fromTree ? static_cast<QAbstractScrollArea *>(m_tree)
                          : static_cast<QAbstractScrollArea *>(m_grid);
    menu.exec(view->viewport()->mapToGlobal(pos));
}

QStringList DirectoryPanel::gridSelectedPaths() const
{
    QStringList paths;
    const QModelIndexList rows = m_grid->selectionModel()->selectedIndexes();
    for (const QModelIndex &idx : rows) {
        const QString path = m_browseModel->filePathAt(idx.row());
        if (!path.isEmpty() && !paths.contains(path))
            paths << path;
    }
    return paths;
}

QStringList DirectoryPanel::treeSelectedPaths() const
{
    QStringList paths;
    const QModelIndexList rows = m_tree->selectionModel()->selectedRows(0);
    for (const QModelIndex &idx : rows) {
        const QString path = m_fsModel->filePath(idx);
        if (!path.isEmpty() && !paths.contains(path))
            paths << path;
    }
    return paths;
}

void DirectoryPanel::promptNewFolder()
{
    if (m_currentFolder.isEmpty())
        return;

    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("新建文件夹"), QStringLiteral("文件夹名称："),
        QLineEdit::Normal, QStringLiteral("未命名文件夹"), &ok);
    if (ok && !name.trimmed().isEmpty())
        emit createFolderRequested(m_currentFolder, name.trimmed());
}

// ═══════════════════════════════════════════════════════════
// 缩放阶梯（Ctrl+滚轮）：网格 ↔ 列表 无缝过渡
// ═══════════════════════════════════════════════════════════

void DirectoryPanel::adjustZoom(int steps)
{
    if (m_viewerMode || m_currentFolder.isEmpty())
        return;

    if (m_browseMode == BrowseMode::Grid) {
        // 网格：缩到下限再向下 → 进入列表（从最大级别开始，衔接缩小方向）
        if (steps < 0 && m_grid->zoomFactor() <= 0.5 + 1e-6) {
            setBrowseMode(BrowseMode::List);
            applyListLevel(3);
        } else {
            m_grid->setZoom(m_grid->zoomFactor() + 0.1 * steps);
        }
    } else {
        // 列表：放大到上限再向上 → 进入网格（网格保持离开时的缩放级别）
        if (steps > 0 && m_listLevel >= 3) {
            setBrowseMode(BrowseMode::Grid);
        } else {
            applyListLevel(m_listLevel + steps);
        }
    }
}

void DirectoryPanel::setBrowseMode(BrowseMode mode)
{
    if (m_browseMode == mode)
        return;
    m_browseMode = mode;
    m_config->setBrowseModeIsGrid(mode == BrowseMode::Grid);
    if (!m_viewerMode && !m_currentFolder.isEmpty())
        m_stack->setCurrentWidget(currentBrowsePage());

    // 切入列表模式：若目录扫描已完成且列宽还没适配过（启动时在网格模式
    // 跳过了），现在补做；扫描未完成则由 directoryLoaded 的连接兜底
    if (mode == BrowseMode::List && m_folderScanDone
        && !m_nameWidthApplied && !m_currentFolder.isEmpty())
        applyDefaultColumnWidths(m_currentFolder);
}

void DirectoryPanel::applyDefaultColumnWidths(const QString &path)
{
    if (m_nameWidthApplied || path != m_currentFolder)
        return;

    m_tree->resizeColumnToContents(0);
    const int contentW = m_tree->columnWidth(0);
    if (contentW > 0)
        m_tree->setColumnWidth(0, qRound(contentW * 1.2));  // 内容宽 ×1.2（原 ×2 缩小 2/5）
    m_tree->setColumnWidth(ExifFileSystemModel::ExifShutter, 70);
    m_tree->setColumnWidth(ExifFileSystemModel::ExifAperture, 60);
    m_tree->setColumnWidth(ExifFileSystemModel::ExifIso, 60);
    m_tree->setColumnWidth(ExifFileSystemModel::ExifCamera, 90);
    m_tree->setColumnWidth(ExifFileSystemModel::ExifLens, 150);
    m_tree->setColumnWidth(ExifFileSystemModel::ExifFocalLength, 65);
    m_tree->setColumnWidth(ExifFileSystemModel::ExifExposureBias, 70);
    m_tree->setColumnWidth(ExifFileSystemModel::ExifDateTimeOriginal, 145);
    m_nameWidthApplied = true;
}

QWidget *DirectoryPanel::currentBrowsePage() const
{
    // 根目录 "/" 强制网格页：列表树（QFileSystemModel）在根目录只能列出
    // 4 个 firmlink 目录（Qt 6.4.2 / macOS 26 枚举缺陷，无法外部注入修复）；
    // 网格的 FolderBrowserModel 用原生 readdir 补全了全部条目（含 Volumes）。
    // 进入任意子目录后恢复原模式页面。
    if (m_currentFolder == QLatin1String("/"))
        return m_gridPage;
    return m_browseMode == BrowseMode::Grid ? m_gridPage : m_treePage;
}

void DirectoryPanel::applyListLevel(int level)
{
    m_listLevel = qBound(1, level, 3);

    // 3 级图标尺寸：16 / 40 / 72（L1 与原来列表的行距一致）
    static const int kListIconSizes[] = { 16, 40, 72 };
    const int px = kListIconSizes[m_listLevel - 1];
    m_fsModel->setThumbSize(px);
    m_tree->setIconSize(QSize(px, px));
    m_config->setListZoomLevel(m_listLevel);
}

bool DirectoryPanel::eventFilter(QObject *watched, QEvent *event)
{
    // 列表模式：Ctrl/Option(Alt)+滚轮 → 缩放阶梯；普通滚轮交给 QTreeView 正常滚动
    if (watched == m_tree->viewport() && event->type() == QEvent::Wheel) {
        auto *we = static_cast<QWheelEvent *>(event);
        if (we->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
            const int delta = we->angleDelta().y();
            if (delta != 0) {
                adjustZoom(delta > 0 ? 1 : -1);
                return true;   // 消费事件，阻止默认滚动
            }
        }
    }
    return QWidget::eventFilter(watched, event);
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

    // 拆分成层级段，home 目录显示为 ~。
    // 磁盘根目录固定作为第一段（Finder 式）：
    // 外接盘挂在 /Volumes 下，没有这一段的入口就永远到不了 "/"
    QStringList segments;
    QStringList targets;
    segments << rootVolumeName();
    targets << QStringLiteral("/");
    if (clean != QLatin1String("/")) {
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

    // 新建文件夹：只要在浏览某个目录即可用（空目录也该能建）
    m_newFolderBtn->setEnabled(!m_viewerMode && !m_currentFolder.isEmpty());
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
