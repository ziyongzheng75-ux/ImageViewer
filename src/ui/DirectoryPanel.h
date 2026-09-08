#ifndef DIRECTORYPANEL_H
#define DIRECTORYPANEL_H

#include <QWidget>
#include <QHBoxLayout>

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

    // MainWindow 接线用
    ViewerWidget *viewer() const { return m_viewer; }
    ImageFileModel *imageModel() const { return m_imageModel; }

signals:
    /** @brief 当前目录变化（右面板 → 更新复制目标文件夹） */
    void folderChanged(const QString &path);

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

    /** @brief 切换浏览模式（切页 + 持久化） */
    void setBrowseMode(BrowseMode mode);

    /** @brief 设置列表缩放级别 1~3（图标尺寸/行距 + 持久化） */
    void applyListLevel(int level);

    /** @brief 当前浏览模式应显示的页面（根目录强制网格，见实现注释） */
    QWidget *currentBrowsePage() const;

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

    QHBoxLayout *m_breadcrumbLayout;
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
