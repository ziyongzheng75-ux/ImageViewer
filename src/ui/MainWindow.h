#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>

class AppConfig;
class ImageProvider;
class DirectoryPanel;
class FileActionController;
class FileOperationController;
class NavigationController;
class PanelHandle;
class UndoManager;
class QSplitter;

/**
 * @brief 顶层主窗口：左面板（源）+ 右面板（目标，可折叠）+ 复制接线
 *
 * - 两个 DirectoryPanel 复用同一套目录浏览/图片浏览逻辑
 * - 右面板放在 QDockWidget 里，可折叠/浮动，状态随窗口持久化
 * - 左面板浏览模式下的 C / Ctrl+I / Ctrl+O 接线到 FileOperationController
 * - 启动时从 AppConfig 恢复两个面板的目录
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(AppConfig *config, QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    /** @brief C 键：复制当前图片 */
    void onCopyRequested();
    /** @brief Ctrl+I：标记区间起点 */
    void onRangeStartRequested();
    /** @brief Ctrl+O：标记区间终点并执行批量复制 */
    void onRangeEndRequested();

    /** @brief 折叠手柄点击：切换右侧面板显示/隐藏 */
    void toggleDestPanel();

private:
    AppConfig *m_config;
    ImageProvider *m_provider;
    DirectoryPanel *m_sourcePanel;
    DirectoryPanel *m_destPanel;
    QSplitter *m_splitter;
    PanelHandle *m_handle;
    UndoManager *m_undo;
    FileOperationController *m_fileOps;
    FileActionController *m_fileActions;  // 右键菜单：剪贴板/粘贴/删除/新建
    NavigationController *m_nav;  // 左面板 ViewerWidget 内部控制器（引用）
};

#endif // MAINWINDOW_H
