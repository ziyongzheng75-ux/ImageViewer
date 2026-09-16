#ifndef DIRECTORYPANEL_H
#define DIRECTORYPANEL_H

#include <QWidget>
#include <QHBoxLayout>
#include <QStringList>

class ImageProvider;
class AppConfig;
class FolderBrowserModel;
class ImageFileModel;
class ExifFileSystemModel;
class ViewerWidget;
class ThumbnailGridView;
class QTreeView;
class QStackedWidget;
class QToolButton;
class QPushButton;
class QEvent;

/**
 * @brief 单侧目录面板：面包屑 + 目录浏览（图标网格/文件树）+ 图片浏览模式
 *
 * 左面板（源）和右面板（目标）复用同一个类，仅 Role 不同——
 * Role 决定目录持久化到 AppConfig 的哪个字段。
 *
 * 页面栈：空状态 / 图标网格 / 文件树 / 图片浏览。
 * 目录导航即时持久化，下次启动原样恢复。
 */
class DirectoryPanel : public QWidget
{
    Q_OBJECT

public:
    enum class Role { Source, Destination };

    DirectoryPanel(ImageProvider *provider, AppConfig *config, Role role,
                   QWidget *parent = nullptr);

    /** @brief 导航到指定目录（面包屑点击 / 双击文件夹 / 启动恢复都走这里） */
    void setFolder(const QString &path);

    QString folderPath() const { return m_currentFolder; }

    /** @brief 进入图片浏览模式并定位到指定图片 */
    void enterViewerMode(const QString &filePath);

    /** @brief 返回目录浏览模式（Esc / 切换键） */
    void enterBrowseMode();

    /** @brief 复制完成后刷新目录列表（网格 + 浏览模式的图片模型） */
    void refreshBrowse();

    /** @brief 文件被删除后调用：定向失效该路径的缩略图/EXIF 缓存（转发给列表模型） */
    void invalidatePath(const QString &path);

    /** @brief 剪贴板是否有内容（决定右键菜单里「粘贴」项的显隐） */
    void setClipboardAvailable(bool available);

    // MainWindow 接线用
    ViewerWidget *viewer() const { return m_viewer; }
    ImageFileModel *imageModel() const { return m_imageModel; }

signals:
    /** @brief 当前目录变化（右面板 → 更新复制目标文件夹） */
    void folderChanged(const QString &path);

    // === 右键菜单 / 「＋」按钮发出的操作意图（面板自身不做文件系统操作）===
    /** @brief 请求复制这些路径到剪贴板 */
    void copyPathsRequested(const QStringList &paths);
    /** @brief 请求剪切这些路径到剪贴板 */
    void cutPathsRequested(const QStringList &paths);
    /** @brief 请求删除这些路径（移到废纸篓） */
    void deletePathsRequested(const QStringList &paths);
    /** @brief 请求把剪贴板内容粘贴到 targetDir */
    void pasteRequested(const QString &targetDir);
    /** @brief 请求在 parentDir 下新建名为 name 的文件夹 */
    void createFolderRequested(const QString &parentDir, const QString &name);

private:
    /** @brief 重建面包屑按钮（~ > Desktop > ...） */
    void rebuildBreadcrumb();

    /** @brief 当前目录写入 AppConfig */
    void applyToConfig();

    /** @brief 同步模式切换按钮的文本/可用状态 */
    void updateModeButton();

    /** @brief 当前选中的图片路径（网格选中项或第一张图片） */
    QString selectedImagePath() const;

    /** @brief 浏览模式：图标网格 / 列表（Ctrl+滚轮缩放过渡切换） */
    enum class BrowseMode { Grid, List };

    /**
     * @brief Ctrl+滚轮：跨模式缩放阶梯（steps = +1 放大 / -1 缩小）
     *
     * 网格 0.5~2.0 连续缩放；缩到下限再向下 → 列表 L3；
     * 列表 L1~L3（行距/图标由细到粗），放大到上限再向上 → 网格（缩放保持原值）。
     */
    void adjustZoom(int steps);

    /** @brief 切换浏览模式（切页 + 持久化；切入列表时补做列宽适配） */
    void setBrowseMode(BrowseMode mode);

    /** @brief 设置列表缩放级别 1~3（图标尺寸/行距 + 持久化） */
    void applyListLevel(int level);

    /**
     * @brief 应用当前目录的默认列宽（名称列 = 内容宽 × 1.2，EXIF 列固定值）
     *
     * 只在列表模式调用：resizeColumnToContents 会触发全行 sizeHint →
     * 同步解码整个目录的缩略图（106 张 NEF ≈ 2.2s），网格模式下树隐藏，
     * 做这份工作是白费 —— 曾把启动拖慢到 ~3s。切到列表模式时树可见，
     * 用户能看到列宽适配过程；且此时网格分块加载大概率已把缩略图
     * 写入 ImageProvider 共享缓存，解码零成本。
     */
    void applyDefaultColumnWidths(const QString &path);

    /** @brief 当前浏览模式应显示的页面（根目录强制网格，见实现注释） */
    QWidget *currentBrowsePage() const;

    /**
     * @brief 弹出右键菜单（网格与文件树共用一份逻辑）
     * @param pos      视图坐标（indexAt 直接用）
     * @param fromTree true = 文件树，false = 图标网格
     *
     * 命中文件/文件夹 → 复制 / 剪切 / 删除（文件夹额外「粘贴到此文件夹」）；
     * 命中空白处 → 新建文件夹 / 粘贴到当前目录。
     */
    void showContextMenu(const QPoint &pos, bool fromTree);

    /** @brief 收集两个视图当前选中的路径（供右键菜单操作对象） */
    QStringList gridSelectedPaths() const;
    QStringList treeSelectedPaths() const;

    /** @brief 弹出输入框，请求新建文件夹（「＋」按钮与右键菜单共用） */
    void promptNewFolder();

    bool eventFilter(QObject *watched, QEvent *event) override;

    Role m_role;
    AppConfig *m_config;
    ImageProvider *m_provider;
    QString m_currentFolder;
    bool m_viewerMode = false;
    BrowseMode m_browseMode = BrowseMode::Grid;
    int m_listLevel = 1;   // 列表缩放级别 1~3（1 = 最细行距，即原列表行距）

    FolderBrowserModel *m_browseModel;
    ImageFileModel *m_imageModel;
    ExifFileSystemModel *m_fsModel;
    ViewerWidget *m_viewer;

    bool m_nameWidthApplied = false;  // 当前目录是否已设置过默认列宽（用户拖动后保留）
    bool m_folderScanDone = false;    // 当前目录是否已 directoryLoaded（列宽适配的前提）
    bool m_clipboardAvailable = false;  // 剪贴板非空 → 右键菜单显示「粘贴」

    QHBoxLayout *m_breadcrumbLayout;
    QToolButton *m_newFolderBtn;    // 顶栏「＋」：新建文件夹
    QToolButton *m_modeToggleBtn;   // 目录浏览 ↔ 图片浏览
    QStackedWidget *m_stack;
    QWidget *m_emptyPage;
    QWidget *m_gridPage;
    QWidget *m_treePage;
    QWidget *m_viewerPage;
    ThumbnailGridView *m_grid;
    QTreeView *m_tree;
    QPushButton *m_pickFolderBtn;
};

#endif // DIRECTORYPANEL_H
