#ifndef THUMBNAILGRIDVIEW_H
#define THUMBNAILGRIDVIEW_H

#include <QListView>
#include <QHash>
#include <QPixmap>
#include "../model/MetadataReader.h"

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

    /**
     * @brief 取按目标绘制尺寸缩放好的缩略图（带 dpr 标记）
     *
     * 源大图（640px 固定）缩放一次后按绘制尺寸缓存，
     * 滚动/重绘零缩放成本；只有缩放级别变化时才重建（纯内存缩放，不重新读取文件）。
     */
    QPixmap scaledThumbnail(const QModelIndex &index, const QSize &target) const;

    /** @brief 供 delegate 悬停提示：该行的拍摄参数（按需读取 + 缓存，无数据返回空结构） */
    const PhotoMetadata &metadataFor(const QModelIndex &index) const;

    /** @brief 当前缩放级别（1.0 = 基准尺寸，范围 0.5~2.0），delegate 布局时读取 */
    double zoomFactor() const { return m_zoom; }

    /** @brief 设置缩放级别（Ctrl+滚轮或启动恢复），自动重排并重载缩略图 */
    void setZoom(double zoom);

signals:
    /** @brief 双击图片 → 请求进入浏览模式并定位到该图 */
    void imageActivated(const QString &filePath);
    /** @brief 双击文件夹 → 请求导航进入该文件夹 */
    void folderActivated(const QString &folderPath);
    /** @brief 缩放级别变化（用于持久化） */
    void zoomChanged(double zoom);
    /** @brief Ctrl+滚轮意图上报（+1 放大 / -1 缩小），由面板决定模式与缩放 */
    void ctrlWheelZoom(int steps);

protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    /** @brief 加载可见范围内的缩略图（滚动/重置模型/首显时触发） */
    void loadVisibleThumbnails();
    /** @brief RAW 缩略图解码完成，替换缓存中的 JPEG 预览 */
    void onRawThumbnailReady(const QString &filePath, const QImage &thumb);

private:
    ImageProvider *m_provider;
    FolderBrowserModel *m_model = nullptr;
    QHash<QString, QPixmap> m_thumbCache;      // 640px 源大图（固定最大尺寸，不随缩放清空）
    mutable QHash<QString, QPixmap> m_drawCache;  // 按当前绘制尺寸缩放的图（缩放级别变化时重建）
    mutable QHash<QString, PhotoMetadata> m_metaCache;  // 悬停提示：路径 → 拍摄参数
    mutable MetadataReader m_reader;
    double m_zoom = 1.0;        // 缩放级别（0.5~2.0），布局与绘制的乘数
    bool m_loading = false;     // 防止 processEvents 重入
    bool m_reloadPending = false;
};

#endif // THUMBNAILGRIDVIEW_H
