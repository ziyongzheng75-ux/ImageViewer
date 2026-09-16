#ifndef EXIFFILESYSTEMMODEL_H
#define EXIFFILESYSTEMMODEL_H

#include <QFileSystemModel>
#include <QHash>
#include <QSet>
#include <QImage>
#include <QPixmap>
#include "MetadataReader.h"

class ImageProvider;

/**
 * @brief 在 QFileSystemModel 基础上扩展 快门/光圈/ISO 三列 + 缩略图图标
 *
 * 前 4 列（Name/Size/Type/Modified）行为与 QFileSystemModel 完全一致；
 * 新增第 4~6 列显示拍摄参数：快门、光圈、ISO。
 * 元数据按需读取 + 缓存（同一文件只读一次），无数据的文件/文件夹显示空。
 *
 * 第 0 列 DecorationRole：文件显示真实缩略图（不再是通用文件图标）。
 * 内嵌预览/Qt 直读在后台线程异步解码（QtConcurrent），完成后 dataChanged
 * 流式刷新，解码期间显示通用文件图标；RAW 无内嵌预览则排队后台解码
 * （rawThumbnailReady 异步更新），加载期间显示灰色占位。
 * 严禁主线程同步解码：QTreeView::updateGeometries 为算滚动条高度会对
 * 每一行取 DecorationRole，全文件夹同步解码会把 UI 冻住数秒。
 */
class ExifFileSystemModel : public QFileSystemModel
{
    Q_OBJECT

public:
    explicit ExifFileSystemModel(QObject *parent = nullptr);

    enum {
        BaseColumnCount = 4,   // Name / Size / Type / Modified
        ExifShutter = 4,       // 快门
        ExifAperture = 5,      // 光圈
        ExifIso = 6,           // ISO
        ExifCamera = 7,        // 相机型号
        ExifLens = 8,          // 镜头
        ExifFocalLength = 9,   // 焦距
        ExifDateTimeOriginal = 10,  // 拍摄时间
        ExifExposureBias = 11,      // 曝光补偿
        ColumnCount = 12
    };

    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    /** 缩略图来源（连接 rawThumbnailReady 异步更新 RAW 解码结果） */
    void setImageProvider(ImageProvider *provider);

    /** 列表图标逻辑尺寸（px）：级别切换只清绘制缓存，源图常驻（纯内存缩放） */
    void setThumbSize(int px);

    /** 切换目录时清空缩略图缓存，避免串图 */
    void clearThumbnailCaches();

    /** 文件被删除后调用：定向移除该路径的缩略图与 EXIF 缓存，
     *  防止同名新文件（其他目录复制进来）串用旧图 */
    void invalidatePath(const QString &path);

private:
    /** 读取并缓存路径的元数据（重复请求不读盘；无 EXIF 返回空结构） */
    const PhotoMetadata &metadataFor(const QString &path) const;

    /** 第 0 列装饰图：缓存命中直接返回；未命中排队后台解码（本次返回空，
     *  走基类通用文件图标）；RAW 无预览解码失败后显示灰色占位；
     *  文件夹返回空（走基类文件夹图标） */
    QPixmap thumbnailFor(const QString &path) const;

    ImageProvider *m_provider = nullptr;
    int m_thumbPx = 16;   // 列表图标逻辑尺寸（3 级：16/40/72）
    mutable QHash<QString, QImage>  m_thumbSrcCache;   // 源图（固定最大尺寸，级别切换常驻）
    mutable QHash<QString, QPixmap> m_thumbDrawCache;  // 按当前级别缩放的绘制图
    mutable QSet<QString> m_thumbMiss;                 // 无内嵌预览的 RAW（避免反复开文件）
    mutable QSet<QString> m_thumbPending;              // 后台解码在途（避免重复排队）

    MetadataReader m_reader;
    mutable QHash<QString, PhotoMetadata> m_metaCache;

private slots:
    /** RAW 后台解码完成 → 更新源图缓存并通知视图重绘该行 */
    void onRawThumbnailReady(const QString &filePath, const QImage &thumb);
};

#endif // EXIFFILESYSTEMMODEL_H
