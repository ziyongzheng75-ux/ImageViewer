#ifndef THUMBNAILGRIDVIEW_H
#define THUMBNAILGRIDVIEW_H

#include <QListView>
#include <QHash>
#include <QPixmap>

class ImageProvider;
class FolderBrowserModel;

/**
 * @brief 目录图标网格（Finder 式）
 *
 * 显示文件夹图标 + 图片缩略图：
 * - JPEG/内嵌预览：quickThumbnail 同步秒出（只加载可见范围，每 10 张 processEvents 一次）
 * - RAW 升级：requestRawThumbnail 优先级队列（优先级 = 到可见窗口中心的距离）
 * - 单击选中，双击文件夹请求进入 / 双击图片请求浏览模式
 *
 * 缩略图缓存保存全分辨率 QPixmap，绘制时按需缩小（与 ThumbnailStrip 同策略，保持清晰）。
 */
class ThumbnailGridView : public QListView
{
    Q_OBJECT

public:
    explicit ThumbnailGridView(ImageProvider *provider, QWidget *parent = nullptr);

    /** @brief 设置目录浏览模型（会清空缩略图缓存） */
    void setFolderModel(FolderBrowserModel *model);

    /** @brief 供 delegate 调用：取该行的缩略图（未加载返回空） */
    QPixmap thumbnailFor(const QModelIndex &index) const;

signals:
    /** @brief 双击图片 → 请求进入浏览模式并定位到该图 */
    void imageActivated(const QString &filePath);
    /** @brief 双击文件夹 → 请求导航进入该文件夹 */
    void folderActivated(const QString &folderPath);

protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    /** @brief 加载可见范围内的缩略图（滚动/重置模型/首显时触发） */
    void loadVisibleThumbnails();
    /** @brief RAW 缩略图解码完成，替换缓存中的 JPEG 预览 */
    void onRawThumbnailReady(const QString &filePath, const QImage &thumb);

private:
    ImageProvider *m_provider;
    FolderBrowserModel *m_model = nullptr;
    QHash<QString, QPixmap> m_thumbCache;
    int m_thumbMaxSize = 320;   // 传给 provider 的缩略图尺寸（约 2x 显示尺寸）
    bool m_loading = false;     // 防止 processEvents 重入
    bool m_reloadPending = false;
};

#endif // THUMBNAILGRIDVIEW_H
