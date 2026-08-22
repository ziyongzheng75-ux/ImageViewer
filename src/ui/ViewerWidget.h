#ifndef VIEWERWIDGET_H
#define VIEWERWIDGET_H

#include <QWidget>

class ImageProvider;
class ImageFileModel;
class MainPreview;
class ThumbnailStrip;
class NavigationController;
class QTimer;
class QSplitter;

/**
 * @brief 图片浏览模块：主预览 + 底部缩略图条 + 导航快捷键
 *
 * 封装 MainPreview 与 ThumbnailStrip 的完整协作逻辑：
 * - 缩略图点击 ↔ 主预览切换（双向同步）
 * - half-size 大图预加载（优先级队列，center ±10，当前图最高优先级）
 * - half-size 缓存滑动窗口（61 张 = 中心 ±30，200ms 防抖）
 * - ← → 导航、Esc 返回目录浏览、C 复制、Ctrl+I/O 区间标记
 *
 * 每个 DirectoryPanel 持有一个实例，共用同一个 ImageProvider（缓存按路径 key）。
 * 导航状态同步进 NavigationController（仅单向推入），区间标记和复制由
 * 上层 MainWindow 通过信号接线到 FileOperationController。
 */
class ViewerWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ViewerWidget(ImageProvider *provider, ImageFileModel *model,
                           QWidget *parent = nullptr);

    /** @brief 显示第 index 张（进入浏览模式时由 DirectoryPanel 调用） */
    void showImageAtIndex(int index);

    /** @brief 当前图片索引 */
    int currentIndex() const { return m_currentIndex; }

    /** @brief 内部导航控制器（MainWindow 接线区间复制用） */
    NavigationController *navigation() const { return m_nav; }

signals:
    /** @brief 用户按 Esc，请求返回目录浏览模式 */
    void browseModeRequested();

    /** @brief 用户按 C，请求复制当前图片（仅左面板会被接线） */
    void copyRequested();

    /** @brief 用户按 Ctrl+I，标记区间起点 */
    void rangeStartRequested();

    /** @brief 用户按 Ctrl+O，标记区间终点 */
    void rangeEndRequested();

protected:
    void showEvent(QShowEvent *event) override;

private:
    /** @brief 模型换目录后的重置：清空预览 + 初始 half-size 预加载 */
    void onFolderChanged();

    /** @brief 切换当前索引（内部统一入口，同步 NavigationController） */
    void setCurrentIndex(int index);

    MainPreview *m_preview = nullptr;
    ThumbnailStrip *m_strip = nullptr;
    ImageProvider *m_provider = nullptr;
    ImageFileModel *m_model = nullptr;
    NavigationController *m_nav = nullptr;
    QTimer *m_trimTimer = nullptr;
    QSplitter *m_splitter = nullptr;
    int m_currentIndex = -1;
    bool m_initialSizesSet = false;
};

#endif // VIEWERWIDGET_H
